#!/usr/bin/env python3
"""Tests of the delete of people and clubs in a database on the command line (--delete staff|club <row>, full editor
spec slice 3, Q671).

Usage:
    python3 tests/delete_test.py <bosman-editor-cli> <schema.json with named records (game main after G1)>
        [<schema.json of game 0.8.4>]

The database is made up here: a few rows a table, the staff, non-player and player tables in one file as the game's
Data folder holds them, an empty entry, bytes after the last table, links drawn at random (some to no record, some past
their table, as real data has them) and a manager row at the end of the staff table. This script holds its own model of
the delete, from the schema:
    - staff X goes with his player row, his non-player row and every staff_history row of his; club X goes alone
    - every link (each field of type link, each s32 field named <table>_id, read through the last named record of a
      table when the schema lists one) that points to a deleted row gets -1, a link to a later row of the table goes
      down by the deleted rows before it, and a link below 0 or past its table stays
    - the id of each row that moves, when it was its row, becomes its new row
    - the names of a deleted person lose one count each (not below 0, a blank name keeps its count)
    - index.dat: the counts of the entries go down, and later entries of the same file move by the bytes taken out
The app's new folder must equal the model byte for byte, the database must stay as it was, the whole database check
must find no fault the database did not have, and each refused delete must write nothing. Exit code 0 when every check
passes.
"""
import bisect
import hashlib
import json
import os
import random
import shutil
import struct
import subprocess
import sys
import tempfile

failures = []


def check(name, ok, detail=""):
    print(("ok    " if ok else "FAIL  ") + name + ("" if ok else f": {detail}"))
    if not ok:
        failures.append(name)


def run(app, *args):
    r = subprocess.run([app, *args], capture_output=True)
    return r.returncode, r.stdout.decode("utf-8", "replace"), r.stderr.decode("utf-8", "replace")


def folder_md5(folder):
    h = hashlib.md5()
    for n in sorted(os.listdir(folder)):
        h.update(n.encode() + b"\0" + open(os.path.join(folder, n), "rb").read())
    return h.hexdigest()


# ---- The schema ----

class Schema:
    def __init__(self, path):
        self.j = json.load(open(path))
        db = self.j["database"]
        self.db = db
        self.ef = {f["name"]: f["offset"] for f in db["index_entry"]["fields"]}
        self.tables = {t: v["database"] for t, v in self.j["tables"].items() if "database" in v}
        self.tid_table = {x["table_id"]: x["table"] for x in db["table_ids"]}
        self.tid_record = {x["table_id"]: self.j["records"][x["record"]] for x in db["table_ids"]}

    def link_record(self, table, rec):
        """The record a table's links are read through: its last named record when it has one of the same size."""
        names = self.j.get("named_records", {}).get(table)
        if names:
            named = self.j["records"][names[-1]]
            if named["size"] == rec["size"]:
                return named
        return rec

    def links(self, rec):
        """[(field, target table, items)] of a record."""
        out = []
        for f in rec["fields"]:
            if f["type"] == "link" and f.get("target") in self.tables:
                out.append((f, f["target"], f["count"]))
            elif f["type"] == "s32" and f["count"] == 1 and f["name"].endswith("_id") and \
                    f["name"][:-3] in self.tables:
                out.append((f, f["name"][:-3], 1))
        return out


def fld(rec, name):
    return next(f for f in rec["fields"] if f["name"] == name)


def s32(data, at):
    return struct.unpack_from("<i", data, at)[0]


# ---- The made-up database ----

ROWS = {0: 6, 1: 2, 2: 3, 3: 2, 4: 3, 5: 3, 6: 12, 7: 2, 8: 0, 9: 4, 10: 7, 11: 2, 12: 3, 13: 5, 14: 6, 15: 4,
        16: 2, 17: 14, 18: 5, 19: 6, 20: 2, 21: 3}
# staff row -> (player row, non-player row); staff 11 is the manager row (manager_rows 1)
PEOPLE = {0: (0, -1), 1: (1, -1), 2: (2, -1), 3: (3, -1), 4: (4, -1), 5: (5, -1), 6: (6, -1), 7: (-1, 0),
          8: (-1, 1), 9: (-1, 2), 10: (-1, 3), 11: (-1, -1)}
# the files of the table ids: staff, its non-player and player rows in one file as in the Data folder
FILES = {6: "staff.dat", 8: "staff.dat", 9: "staff.dat", 10: "staff.dat", 0: "club.dat", 1: "nat_club.dat",
         12: "club_comp.dat", 16: "nation_comp.dat", 19: "club_comp_history.dat", 20: "nation_comp_history.dat"}
TRAILER = b"after the last table" + bytes(13)


def make(sc, folder, seed=7, reserve=0):
    """reserve: that many reserve nation comps after the records of table id 16 (the index header)."""
    rnd = random.Random(seed)
    rows = {}
    for tid, n in ROWS.items():
        if tid not in sc.tid_table:
            continue
        t = sc.tid_table[tid]
        rows[t] = rows.get(t, 0) + n
    data = {tid: bytearray(sc.tid_record[tid]["size"] * n) for tid, n in ROWS.items() if tid in sc.tid_record}
    first = {}
    for tid in sorted(data):
        t = sc.tid_table[tid]
        rec = sc.tid_record[tid]
        lrec = sc.link_record(t, rec)
        start = first.get(t, 0)
        first[t] = start + ROWS[tid]
        for r in range(ROWS[tid]):
            at = r * rec["size"]
            row = start + r
            d = data[tid]
            names = {f["name"] for f in rec["fields"]}
            if "id" in names:
                struct.pack_into("<i", d, at + fld(rec, "id")["offset"], row)
            for f, target, items in sc.links(lrec):
                for k in range(items):
                    x = rnd.random()
                    v = -1 if x < 0.35 else rows[target] + rnd.randrange(1, 4) if x < 0.4 else \
                        -2 if x < 0.42 else rnd.randrange(rows[target]) if rows[target] else -1
                    struct.pack_into("<i", d, at + f["offset"] + 4 * k, v)
            if t == "staff":
                pl, np_ = PEOPLE[row]
                struct.pack_into("<i", d, at + fld(rec, "player")["offset"], pl)
                struct.pack_into("<i", d, at + fld(rec, "non_player")["offset"], np_)
            if t == "club":
                b = f"Club {row}".encode()
                o = fld(rec, "name")["offset"]
                d[at + o:at + o + len(b)] = b
            if rec is sc.j["records"]["name"]:
                text = "" if r == 0 else f"{t} {row}"
                b = text.encode()
                o = fld(rec, "name")["offset"]
                d[at + o:at + o + len(b)] = b
                d[at + fld(rec, "count")["offset"]] = rnd.choice([0, 1, 2, 3, 255]) if r else 4
    # staff 3 and 4 share a common name; staff 3 has blank first name row 0; the staff_history rows of staff 3
    srec = sc.tid_record[6]
    for row, (fn, sn, cn) in {3: (0, 2, 1), 4: (1, 2, 1), 7: (2, 3, 0), 0: (3, 1, 0)}.items():
        at = row * srec["size"]
        for name, v in (("first_name", fn), ("second_name", sn), ("common_name", cn)):
            struct.pack_into("<i", data[6], at + fld(srec, name)["offset"], v)
    hrec = sc.tid_record[17]
    for h, staff in ((0, 3), (5, 3), (9, 3), (2, 7)):
        struct.pack_into("<i", data[17], h * hrec["size"] + fld(hrec, "staff")["offset"], staff)
    for h, club in ((1, 4), (6, 1)):
        struct.pack_into("<i", data[17], h * hrec["size"] + fld(hrec, "club")["offset"], club)
    # club 1: staff 3 in its squad and as its manager; a staff_comp_history winner and runner-up
    crec = sc.tid_record[0]
    struct.pack_into("<i", data[0], 1 * crec["size"] + fld(crec, "squad")["offset"] + 8, 3)
    struct.pack_into("<i", data[0], 1 * crec["size"] + fld(crec, "manager")["offset"], 3)
    named = sc.link_record("staff_comp_history", sc.tid_record[18])
    struct.pack_into("<i", data[18], 2 * named["size"] + fld(named, "winner")["offset"], 3)
    struct.pack_into("<i", data[18], 2 * named["size"] + fld(named, "winner_first_name")["offset"], 2)
    struct.pack_into("<i", data[18], 3 * named["size"] + fld(named, "runner_up")["offset"], 7)

    os.makedirs(folder)
    files, entries = {}, []
    formats = {x["table_id"]: x["formats"][0] for x in sc.db["table_ids"]}
    for tid in sorted(ROWS):
        fname = FILES.get(tid, f"t{tid}.dat")
        offset = len(files.get(fname, b""))
        files[fname] = files.get(fname, b"") + bytes(data.get(tid, b""))
        entries.append((fname, tid, ROWS[tid], offset, formats.get(tid, 1)))
    files["nation_comp.dat"] += bytes(sc.tid_record[16]["size"] * reserve)
    files["staff.dat"] += TRAILER
    for fname, d in files.items():
        open(os.path.join(folder, fname), "wb").write(d)
    open(os.path.join(folder, "readme.txt"), "w").write("not a database file\n")
    index = bytearray(sc.db["index_header"]["size"] + sc.db["index_entries"] * sc.db["index_entry"]["size"])
    struct.pack_into("<ii", index, 0, reserve, 1)
    for k, (fname, tid, count, offset, fmt) in enumerate(entries):
        at = sc.db["index_header"]["size"] + k * sc.db["index_entry"]["size"]
        index[at:at + len(fname)] = fname.encode()
        struct.pack_into("<i", index, at + sc.ef["table_id"], tid)
        struct.pack_into("<i", index, at + sc.ef["count"], count)
        struct.pack_into("<i", index, at + sc.ef["offset"], offset)
        struct.pack_into("<i", index, at + sc.ef["format"], fmt)
    open(os.path.join(folder, sc.db["index_file"]), "wb").write(index)


# ---- The model of the delete ----

class Db:
    def __init__(self, sc, folder):
        self.sc = sc
        self.files = {n: bytearray(open(os.path.join(folder, n), "rb").read()) for n in os.listdir(folder)
                      if n.lower().endswith(".dat")}
        ix = self.files[sc.db["index_file"]]
        self.entries = []
        for k in range(sc.db["index_entries"]):
            at = sc.db["index_header"]["size"] + k * sc.db["index_entry"]["size"]
            e = {"k": k, "at": at, "file": bytes(ix[at:at + 51]).split(b"\0")[0].decode(),
                 "tid": s32(ix, at + sc.ef["table_id"]), "count": s32(ix, at + sc.ef["count"]),
                 "offset": s32(ix, at + sc.ef["offset"])}
            self.entries.append(e)

    def spans(self, table):
        out, first = [], 0
        for tid in self.sc.tables[table]["table_ids"]:
            e = next((e for e in self.entries if e["tid"] == tid and e["count"] > 0), None)
            if e:
                out.append((e, first))
                first += e["count"]
        return out

    def rows(self, table):
        return sum(e["count"] for e, _ in self.spans(table))

    def where(self, table, row):
        for e, first in self.spans(table):
            if first <= row < first + e["count"]:
                rec = self.sc.tid_record[e["tid"]]
                return e["file"], e["offset"] + (row - first) * rec["size"], rec
        raise KeyError((table, row))

    def get(self, table, row, field, k=0):
        fname, at, rec = self.where(table, row)
        rec = self.sc.link_record(table, rec)
        return s32(self.files[fname], at + fld(rec, field)["offset"] + 4 * k)


def model_delete(sc, folder, staff_rows, club_rows):
    db = Db(sc, folder)
    gone = {t: set() for t in sc.tables}
    for x in staff_rows:
        gone["staff"].add(x)
        for t in ("player", "non_player"):
            v = db.get("staff", x, t)
            if 0 <= v < db.rows(t):
                gone[t].add(v)
    hist = sc.link_record("staff_history", sc.tid_record[17])
    at_staff = fld(hist, "staff")["offset"]
    for e, first in db.spans("staff_history"):
        d = db.files[e["file"]]
        for r in range(e["count"]):
            if s32(d, e["offset"] + r * hist["size"] + at_staff) in gone["staff"]:
                gone["staff_history"].add(first + r)
    gone["club"] |= set(club_rows)
    old_rows = {t: db.rows(t) for t in sc.tables}

    order = {t: sorted(g) for t, g in gone.items()}

    def new_of(t, v):
        if v < 0 or v >= old_rows[t]:
            return v
        if v in gone[t]:
            return -1
        return v - bisect.bisect_left(order[t], v)

    # names lose a count
    name_rec = sc.j["records"]["name"]
    for x in staff_rows:
        for t in ("first_name", "second_name", "common_name"):
            v = db.get("staff", x, t)
            if 0 <= v < old_rows[t]:
                fname, at, rec = db.where(t, v)
                text = bytes(db.files[fname][at:at + 51]).split(b"\0")[0]
                c = at + fld(name_rec, "count")["offset"]
                if text and db.files[fname][c] > 0:
                    db.files[fname][c] -= 1
    # links and ids, row by row
    for t in sc.tables:
        for e, first in db.spans(t):
            rec = sc.tid_record[e["tid"]]
            lrec = sc.link_record(t, rec)
            d = db.files[e["file"]]
            for r in range(e["count"]):
                at = e["offset"] + r * rec["size"]
                for f, target, items in sc.links(lrec):
                    if not gone[target]:
                        continue
                    for k in range(items):
                        o = at + f["offset"] + 4 * k
                        struct.pack_into("<i", d, o, new_of(target, s32(d, o)))
                if gone[t] and any(f["name"] == "id" for f in rec["fields"]):
                    o = at + fld(rec, "id")["offset"]
                    if s32(d, o) == first + r and first + r not in gone[t]:
                        struct.pack_into("<i", d, o, new_of(t, first + r))
    # take the rows out, last first, and move the index
    cut = []  # (file, at, size, entry)
    for t in sc.tables:
        for e, first in db.spans(t):
            size = sc.tid_record[e["tid"]]["size"]
            for r in range(e["count"]):
                if first + r in gone[t]:
                    cut.append((e["file"], e["offset"] + r * size, size, e))
    for fname, at, size, e in sorted(cut, key=lambda c: -c[1]):
        del db.files[fname][at:at + size]
        e["count"] -= 1
        for o in db.entries:
            if o["file"] == fname and o["offset"] >= at + size:
                o["offset"] -= size
    ix = db.files[sc.db["index_file"]]
    for e in db.entries:
        struct.pack_into("<i", ix, e["at"] + sc.ef["count"], e["count"])
        struct.pack_into("<i", ix, e["at"] + sc.ef["offset"], e["offset"])
    return db, gone


# ---- The tests ----

def faults(app, schema_path, folder):
    rc, out, err = run(app, "--schema", schema_path, "--check-database", folder, "--format", "tsv")
    groups = {}
    for line in out.splitlines():
        if line and not line.startswith("#") and not line.startswith("note\t"):
            p = line.split("\t")
            groups[(p[0], p[1], p[3].split("[")[0])] = groups.get((p[0], p[1], p[3].split("[")[0]), 0) + 1
    return rc, groups


def compare(sc, name, out, model):
    if not os.path.isdir(out):
        check(name, False, "no folder written")
        return
    got = {n: open(os.path.join(out, n), "rb").read() for n in os.listdir(out) if n.lower().endswith(".dat")}
    want = {n: bytes(d) for n, d in model.files.items()}
    diff = [n for n in sorted(set(got) | set(want)) if got.get(n) != want.get(n)]
    detail = ""
    if diff:
        n = diff[0]
        a, b = got.get(n, b""), want.get(n, b"")
        at = next((i for i in range(min(len(a), len(b))) if a[i] != b[i]), min(len(a), len(b)))
        detail = f"{diff} differ, first {n} at byte {at} (got {len(a)} bytes, want {len(b)})"
    check(name, not diff, detail)


def tests(app, schema_path, sc, work, old_schema):
    src = os.path.join(work, "Databases", "Made Up")
    make(sc, src)
    before = folder_md5(src)
    rc0, faults0 = faults(app, schema_path, src)
    base = ["--schema", schema_path, "--database", src]

    # One person: his player row, his three history rows, his names, the squad, manager and award links to him.
    out = os.path.join(work, "one")
    rc, o, e = run(app, *base, "--delete", "staff", "3", "--out", out)
    check("delete staff 3: exit 0", rc == 0, o + e)
    model, gone = model_delete(sc, src, [3], [])
    compare(sc, "delete staff 3: the new folder equals the model byte for byte", out, model)
    src_db = Db(sc, src)
    his = {h for h in range(src_db.rows("staff_history")) if src_db.get("staff_history", h, "staff") == 3}
    check("delete staff 3: he goes with his player row and his staff_history rows (0, 5, 9 and any drawn)",
          gone["player"] == {3} and gone["staff_history"] == his and {0, 5, 9} <= his, str(gone))
    if os.path.isdir(out):
        got = Db(sc, out)
        old = Db(sc, src)
        check("staff 3: the staff table has one row less, the player table too",
              got.rows("staff") == old.rows("staff") - 1 and got.rows("player") == old.rows("player") - 1)
        check("staff 3: his club's squad place and manager are no one (-1)",
              got.get("club", 1, "squad", 2) == -1 and got.get("club", 1, "manager") == -1)
        check("staff 3: the award he won names no winner, and keeps the winner's name",
              got.get("staff_comp_history", 2, "winner") == -1 and
              got.get("staff_comp_history", 2, "winner_first_name") == 2)
        check("staff 3: staff 4 is now row 3 with the id 3", got.get("staff", 3, "id") == 3)
        check("staff 3: the note file says what went",
              os.path.isfile(os.path.join(out, "bosman_edited.txt")) and
              "staff 3" in open(os.path.join(out, "bosman_edited.txt"), encoding="utf-8").read())
        check("staff 3: the file that is no database file stays out", not os.path.exists(os.path.join(out, "readme.txt")))
        check("staff 3: the bytes after the last table stay", got.files["staff.dat"].endswith(TRAILER))
        rc1, faults1 = faults(app, schema_path, out)
        check("staff 3: the check finds no fault the database did not have",
              all(faults1[g] <= faults0.get(g, 0) for g in faults1), f"{faults0} then {faults1}")
    check("staff 3: the database is unchanged byte for byte", folder_md5(src) == before)

    # Many at once: people with player and non-player rows, clubs (one the squad of a deleted person), the last club.
    out = os.path.join(work, "many")
    people, clubs = [0, 7, 3, 10, 5], [1, 4, 5]
    args = []
    for p in people:
        args += ["--delete", "staff", str(p)]
    for c in clubs:
        args += ["--delete", "club", str(c)]
    rc, o, e = run(app, *base, *args, "--out", out)
    check("5 people and 3 clubs: exit 0", rc == 0, o + e)
    model, gone = model_delete(sc, src, people, clubs)
    compare(sc, "5 people and 3 clubs: the new folder equals the model byte for byte", out, model)
    if os.path.isdir(out):
        rc1, faults1 = faults(app, schema_path, out)
        check("5 people and 3 clubs: the check finds no fault the database did not have",
              all(faults1[g] <= faults0.get(g, 0) for g in faults1), f"{faults0} then {faults1}")
        got = Db(sc, out)
        check("5 people and 3 clubs: the national clubs stay at the end of the club table",
              got.rows("club") == 5 and [e["count"] for e in got.entries if e["tid"] == 1] == [2])
    check("5 people and 3 clubs: the database is unchanged byte for byte", folder_md5(src) == before)

    # Given twice is one delete; the order does not matter.
    out2 = os.path.join(work, "again")
    args = []
    for p in reversed(people + [7]):
        args += ["--delete", "staff", str(p)]
    for c in clubs:
        args += ["--delete", "club", str(c)]
    rc, o, e = run(app, *base, *args, "--out", out2)
    check("the same deletes in another order, one twice: the same bytes", rc == 0 and os.path.isdir(out2) and
          all(open(os.path.join(out, n), "rb").read() == open(os.path.join(out2, n), "rb").read()
              for n in os.listdir(out) if n.endswith(".dat")), o + e)

    # --check: every check, the lines of the write, and no folder.
    rc, o, e = run(app, *base, "--delete", "staff", "3", "--check")
    check("--check: exit 0, prints the delete, writes nothing", rc == 0 and "staff 3" in o and
          sorted(os.listdir(os.path.join(work, "Databases"))) == ["Made Up"], o + e)

    # The default folder: "<name> (edited)" beside it.
    rc, o, e = run(app, *base, "--delete", "club", "0")
    check("no --out: the new folder is \"Made Up (edited)\" beside the database",
          rc == 0 and os.path.isdir(os.path.join(work, "Databases", "Made Up (edited)")),
          f"exit {rc} {o} {e} {os.listdir(os.path.join(work, 'Databases'))}")

    # Refused: each writes nothing.
    refused = [
        (["--delete", "staff", "11"], "the manager row"),
        (["--delete", "club", "6"], "a national team"),
        (["--delete", "club", "7"], "a national team"),
        (["--delete", "staff", "12"], "past the staff table"),
        (["--delete", "club", "-1"], "below 0"),
        (["--delete", "player", "1"], "not staff or club"),
        (["--delete", "staff", "x"], "not a row"),
        (["--delete", "staff", "1", "--set", "club", "0", "reputation=10"], "with --set"),
    ]
    for extra, why in refused:
        dest = os.path.join(work, "refused")
        rc, o, e = run(app, *base, *extra, "--out", dest)
        check(f"refused, {why}: exit not 0, a message, no folder", rc != 0 and e.strip() and not os.path.exists(dest),
              f"exit {rc} {o} {e}")
    rc, o, e = run(app, "--schema", schema_path, "--save", os.path.join(src, "club.dat"), "--delete", "staff", "1")
    check("refused: --delete in a save", rc != 0 and "--database" in e, o + e)
    check("refused deletes: the database is unchanged byte for byte", folder_md5(src) == before)

    # A person whose player row another person uses: the database is broken there, so the app refuses.
    shared = os.path.join(work, "Databases", "Shared")
    shutil.copytree(src, shared)
    d = Db(sc, shared)
    fname, at, rec = d.where("staff", 2)
    struct.pack_into("<i", d.files[fname], at + fld(rec, "player")["offset"], 1)
    open(os.path.join(shared, fname), "wb").write(d.files[fname])
    rc, o, e = run(app, "--schema", schema_path, "--database", shared, "--delete", "staff", "1", "--out",
                   os.path.join(work, "shared-out"))
    check("refused: a player row two people use", rc != 0 and "player" in e and
          not os.path.exists(os.path.join(work, "shared-out")), o + e)

    # A table id the schema does not describe: the app cannot renumber what it cannot read.
    odd = os.path.join(work, "Databases", "Odd")
    shutil.copytree(src, odd)
    d = Db(sc, odd)
    ix = d.files[sc.db["index_file"]]
    empty = next(e for e in d.entries if e["count"] == 0 and e["tid"] == 8)
    struct.pack_into("<i", ix, empty["at"] + sc.ef["table_id"], 23)
    struct.pack_into("<i", ix, empty["at"] + sc.ef["count"], 1)
    open(os.path.join(odd, sc.db["index_file"]), "wb").write(ix)
    rc, o, e = run(app, "--schema", schema_path, "--database", odd, "--delete", "staff", "1", "--out",
                   os.path.join(work, "odd-out"))
    check("refused: a table id the schema does not describe", rc != 0 and "23" in e and
          not os.path.exists(os.path.join(work, "odd-out")), o + e)

    # A schema with no named records (as that of game 0.8.4): the award links are bytes it does not know, so they
    # stay. Delete needs needed_names (game 0.8.10), so the test schema is the old one with those of this schema.
    if old_schema:
        old = json.load(open(old_schema, encoding="utf-8"))
        old["needed_names"] = json.load(open(schema_path, encoding="utf-8"))["needed_names"]
        old_path = os.path.join(work, "schema-0.8.4-needed.json")
        json.dump(old, open(old_path, "w"))
        out = os.path.join(work, "old")
        rc, o, e = run(app, "--schema", old_path, "--database", src, "--delete", "staff", "3", "--out", out)
        check("schema 0.8.4: exit 0", rc == 0, o + e)
        if os.path.isdir(out):
            got = Db(sc, out)
            check("schema 0.8.4: the award winner link stays as it was (the schema does not name it)",
                  got.get("staff_comp_history", 2, "winner") == 3)
            check("schema 0.8.4: the squad place is no one", got.get("club", 1, "squad", 2) == -1)


def name_hash(text):
    """The hash of needed_names: SHA-256 of the windows-1252 bytes with only A to Z folded to a to z, 16 hex digits."""
    return hashlib.sha256(bytes(c + 32 if 65 <= c <= 90 else c for c in text.encode("cp1252"))).hexdigest()[:16]


def needed(app, schema_path, sc, work):
    """needed_names (game slice G8): a club whose name the game needs is refused when no row that stays has one of the
    names of its entry. A made-up schema lists made-up club names; the real one lists Southampton."""
    j = json.loads(json.dumps(sc.j))
    check("the schema lists Southampton and not Grimsby Town in needed_names",
          any(name_hash("Southampton") in e["names"] for e in j["needed_names"]["tables"]["club"]) and
          not any(name_hash("Grimsby Town") in e["names"] for e in j["needed_names"]["tables"]["club"]))
    j["needed_names"]["tables"]["club"] = [
        {"key": "0x1", "names": [name_hash("club 1")], "why": ["load"]},             # one name, folded case
        {"key": "0x2", "names": [name_hash("Club 2"), name_hash("Club 4")], "why": ["load", "code"]},
        {"key": "0x3", "names": [name_hash("Club 6")], "why": ["load"]}]          # a national team
    path = os.path.join(work, "schema-needed.json")
    json.dump(j, open(path, "w"))
    src = os.path.join(work, "Databases", "Needed")
    make(sc, src)
    before = folder_md5(src)
    reasons = j["needed_names"]["reasons"]
    plain = lambda text: "0x" not in text and ".cpp" not in text
    for clubs, ok, why in (([1], False, "club 1, the one name of its entry"),
                           ([2], True, "club 2, club 4 has the other name of its entry"),
                           ([4, 2], False, "clubs 2 and 4 together, no name of the entry left"),
                           ([3], True, "club 3, in no entry"),
                           ([0, 3, 5], True, "clubs in no entry"),
                           ([1, 0], False, "club 1 in a batch")):
        out = os.path.join(work, "needed-out")
        shutil.rmtree(out, ignore_errors=True)
        args = []
        for c in clubs:
            args += ["--delete", "club", str(c)]
        rc, o, e = run(app, "--schema", path, "--database", src, *args, "--out", out)
        if ok:
            check(f"needed names: {why}: deleted", rc == 0 and os.path.isdir(out), o + e)
        else:
            named = "Club 1" if 1 in clubs else "Club 2"
            check(f"needed names: {why}: refused, names the club and the reason, writes nothing",
                  rc != 0 and f"{named} cannot be deleted. The game looks up this club by its name when it loads" in e and
                  plain(e) and not os.path.exists(out), f"exit {rc} {o} {e}")
    rc, o, e = run(app, "--schema", path, "--database", src, "--delete", "club", "2", "--delete", "club", "4",
                   "--check")
    check("needed names: --check refuses too, in plain words with no key and no source line",
          rc != 0 and "Club 2 cannot be deleted" in e and "give its name to another club first" in e and plain(e) and
          reasons["load"] not in e and "0x2" not in e, o + e)
    check("needed names: the database is unchanged byte for byte", folder_md5(src) == before)
    # A needed_names the app cannot read refuses every delete, also of a table it does not list (review G8).
    good = j["needed_names"]
    for bad, why in (({**good, "reasons": list(good["reasons"].values())}, "reasons is an array"),
                     ({**good, "tables": {"club": {"a": 1}}}, "the club list is an object"),
                     ({**good, "tables": {"club": [{"key": "0x1", "names": [name_hash("club 1")], "why": [5]}]}},
                      "a reason that is not text"),
                     ({**good, "tables": {"club": [{"key": "0x1", "names": [name_hash("club 1")], "why": ["zzz"]}]}},
                      "an unknown reason code")):
        j["needed_names"] = bad
        path3 = os.path.join(work, "schema-bad-needed.json")
        json.dump(j, open(path3, "w"))
        for kind, row in (("club", "1"), ("staff", "1")):
            out = os.path.join(work, "bad-needed-out")
            shutil.rmtree(out, ignore_errors=True)
            rc, o, e = run(app, "--schema", path3, "--database", src, "--delete", kind, row, "--out", out)
            check(f"needed names cannot be read ({why}): {kind} {row} refused, nothing written",
                  rc != 0 and "needed_names cannot be read" in e and not os.path.exists(out), f"exit {rc} {o} {e}")
    j["needed_names"] = good
    # A schema with no needed_names is of a game before 0.8.10 (G8 and the .lng refit at equal counts): every delete
    # is refused, a person and a club, with --check too, in a sentence that names the game release it needs.
    del j["needed_names"]
    path2 = os.path.join(work, "schema-no-needed.json")
    json.dump(j, open(path2, "w"))
    for kind, row in (("club", "1"), ("staff", "1")):
        for extra in ((), ("--check",)):
            out = os.path.join(work, "no-needed-out")
            given = extra or ("--out", out)
            rc, o, e = run(app, "--schema", path2, "--database", src, "--delete", kind, row, *given)
            check(f"no needed_names: --delete {kind} {row} {' '.join(given)}: refused, names game 0.8.10, writes nothing",
                  rc != 0 and "Delete needs Bosman Edition 0.8.10 or later" in e and "needed_names" not in e and
                  not os.path.exists(out), f"exit {rc} {o} {e}")
    check("no needed_names: the database is unchanged byte for byte", folder_md5(src) == before)


def other_seed(app, schema_path, sc, work):
    """A second database drawn with another seed, with reserve nation comps: the same deletes equal the model."""
    src = os.path.join(work, "Databases", "Seed 11")
    make(sc, src, seed=11, reserve=2)
    before = folder_md5(src)
    out = os.path.join(work, "seed11")
    people, clubs = [1, 2, 8, 9, 6], [0, 3]
    args = []
    for p in people:
        args += ["--delete", "staff", str(p)]
    for c in clubs:
        args += ["--delete", "club", str(c)]
    rc, o, e = run(app, "--schema", schema_path, "--database", src, *args, "--out", out)
    check("seed 11, reserve nation comps: exit 0", rc == 0, o + e)
    model, gone = model_delete(sc, src, people, clubs)
    compare(sc, "seed 11, reserve nation comps: the new folder equals the model byte for byte", out, model)
    check("seed 11: the database is unchanged byte for byte", folder_md5(src) == before)


def main(argv):
    if len(argv) not in (3, 4):
        print(__doc__)
        return 2
    app, schema_path = argv[1], argv[2]
    old_schema = argv[3] if len(argv) == 4 else None
    sc = Schema(schema_path)
    work = tempfile.mkdtemp(prefix="bosman-delete-test-")
    try:
        tests(app, schema_path, sc, work, old_schema)
        other_seed(app, schema_path, sc, work)
        needed(app, schema_path, sc, work)
    finally:
        shutil.rmtree(work, ignore_errors=True)
    print("PASS" if not failures else f"FAIL: {len(failures)} checks")
    return 0 if not failures else 1


if __name__ == "__main__":
    sys.exit(main(sys.argv))
