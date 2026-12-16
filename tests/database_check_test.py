#!/usr/bin/env python3
"""Tests of the whole database check and fix on the command line (--check-database and --fix-database, spec slice 2 of
the full editor, Q677) with small made-up databases.

Usage:
    python3 tests/database_check_test.py <bosman-editor-cli> <schema.json of game 0.8.4>

The databases come from the builder of cli_test.py (two records a table id). A clean one reports no fault. One with
planted faults reports each of them, and no fault where the data is only unusual (negative ids other than -1, ids of
tables that nothing links to, whole records after the listed ones, a gap between two tables of one file). The fix
writes a new folder in which the index counts and the ids that point to nothing are mended and every other byte is
the same, and leaves the database as it was. An Update Team form (staff in the 110-byte form, format 2, and the
preferences rows as table id 22) reads and checks. The script reads every folder with its own reader of index.dat.
Exit code 0 when every check passes.
"""
import hashlib
import json
import os
import shutil
import struct
import subprocess
import sys
import tempfile

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import cli_test as ct  # noqa: E402

check = ct.check


def run(app, *args):
    r = subprocess.run([app, *args], capture_output=True, timeout=300)
    return r.returncode, r.stdout.decode("utf-8", "replace"), r.stderr.decode("utf-8", "replace")


def files_of(folder):
    return {n: open(os.path.join(folder, n), "rb").read() for n in sorted(os.listdir(folder))
            if os.path.isfile(os.path.join(folder, n))}


def digest(folder):
    h = hashlib.md5()
    for n, d in files_of(folder).items():
        h.update(n.encode() + b"\0" + d)
    return h.hexdigest()


class Db:
    """A database folder in memory: index entries and file bytes, read and written with the schema's layouts."""

    def __init__(self, schema, folder):
        self.schema, self.folder = schema, folder
        self.db = schema["database"]
        self.files = {n: bytearray(d) for n, d in files_of(folder).items()}
        self.ef = {f["name"]: f["offset"] for f in self.db["index_entry"]["fields"]}

    def entry_at(self, k):
        return self.db["index_header"]["size"] + k * self.db["index_entry"]["size"]

    def entries(self):
        out = []
        index = self.files[self.db["index_file"]]
        for k in range(self.db["index_entries"]):
            at = self.entry_at(k)
            name = bytes(index[at:at + 51]).split(b"\0")[0].decode("latin-1")
            tid, count, offset, fmt = (struct.unpack_from("<i", index, at + self.ef[n])[0]
                                       for n in ("table_id", "count", "offset", "format"))
            out.append((k, name, tid, count, offset, fmt))
        return out

    def entry(self, tid):
        return next(e for e in self.entries() if e[2] == tid)

    def set_entry(self, tid, name, value):
        k = self.entry(tid)[0]
        struct.pack_into("<i", self.files[self.db["index_file"]], self.entry_at(k) + self.ef[name], value)

    def set_header(self, name, value):
        f = next(f for f in self.db["index_header"]["fields"] if f["name"] == name)
        struct.pack_into("<i", self.files[self.db["index_file"]], f["offset"], value)

    def place(self, table, row, record=None):
        t = self.schema["tables"][table]
        rec = self.schema["records"][record or t["database"]["record"]]
        for tid in t["database"]["table_ids"] if table in self.schema["tables"] and "database" in t else [22]:
            _, name, _, count, offset, _ = self.entry(tid)
            if row < count:
                return name, offset + row * rec["size"], rec
            row -= count
        raise KeyError((table, row))

    def field(self, rec, name):
        return next(f for f in rec["fields"] if f["name"] == name)

    def set(self, table, row, name, value, k=0, record=None):
        fname, at, rec = self.place(table, row, record)
        f = self.field(rec, name)
        fmt = {"s8": "<b", "u8": "<B", "s16": "<h", "u16": "<H", "s32": "<i", "u32": "<I", "link": "<i"}[f["type"]]
        struct.pack_into(fmt, self.files[fname], at + f["offset"] + k * struct.calcsize(fmt), value)

    def get(self, table, row, name, k=0, record=None):
        fname, at, rec = self.place(table, row, record)
        f = self.field(rec, name)
        fmt = {"s8": "<b", "u8": "<B", "s16": "<h", "u16": "<H", "s32": "<i", "u32": "<I", "link": "<i"}[f["type"]]
        return struct.unpack_from(fmt, self.files[fname], at + f["offset"] + k * struct.calcsize(fmt))[0]

    def write(self):
        for n, d in self.files.items():
            with open(os.path.join(self.folder, n), "wb") as f:
                f.write(d)


def clean(schema, folder):
    """The made-up database with no fault: every link of it points to row 0, and each name row has the count 1 (a
    person uses each name row 0, and a used name with the count 0 gets a note)."""
    ct.database(schema, folder)
    d = Db(schema, folder)
    for table in ("first_name", "second_name", "common_name"):
        for row in range(2):
            d.set(table, row, "count", 1)
    d.write()
    return d


def faults(out):
    """The fault lines of a --format tsv report: [(kind, table, row, field, value, fix)]."""
    got = []
    for line in out.splitlines():
        if not line or line.startswith("#") or line.startswith("note\t"):
            continue
        p = line.split("\t")
        got.append((p[0], p[1], int(p[2]), p[3], int(p[4]), p[5]))
    return got


def tests(app, schema_path, schema, work):
    # A clean database: no fault, exit 0, and the folder is unchanged.
    db = os.path.join(work, "clean")
    clean(schema, db)
    before = digest(db)
    code, out, err = run(app, "--schema", schema_path, "--check-database", db)
    check("clean: exit 0", code == 0, (code, out, err))
    check("clean: says no fault", "No fault" in out, out)
    code, out, err = run(app, "--schema", schema_path, "--check-database", db, "--format", "tsv")
    check("clean: no fault line", code == 0 and faults(out) == [], out)
    check("clean: database unchanged by the check", digest(db) == before)
    # The fix of a clean database writes nothing.
    out_db = os.path.join(work, "clean fixed")
    code, out, err = run(app, "--schema", schema_path, "--fix-database", db, "--out", out_db)
    check("clean fix: exit 0", code == 0, (code, out, err))
    check("clean fix: no folder", not os.path.exists(out_db), out)
    check("clean fix: says nothing to fix", "Nothing to fix" in out, out)

    # Planted faults.
    db = os.path.join(work, "planted")
    d = clean(schema, db)
    staff_rows = 2
    # Index counts: colour lists 5 records and its file holds 2; table id 7 runs into table id 9 of the same file
    # (the 4 spare bytes between them are no fault: 3 records need 129 bytes, the room is 90); continent has -1.
    d.set_entry(2, "count", 5)
    d.set_entry(7, "count", 3)
    d.set_entry(3, "count", -1)
    # Not a fault: whole records after the listed ones (the Update Team files have them), and a part record.
    name13 = d.entry(13)[1]
    d.files[name13] += bytes(60 * 3 + 7)
    # The index header: 17 manager rows (the load adds 16 less this many), and 200 reserve nation comps.
    d.set_header("manager_rows", 17)
    d.set_header("reserve_nation_comps", 200)
    # Ids that point to nothing (each a row past its table), with last_division and stadium_48, whose pair fields
    # (comp_060, city) the game clears when the id is past its table and keeps when it is -1.
    d.set("club", 0, "manager", 99)
    d.set("club", 1, "squad", 1000, k=3)
    d.set("staff", 0, "club", 7)
    d.set("staff_history", 1, "staff", staff_rows)
    d.set("comp_history", 0, "clubs", 5, k=2)
    d.set("nation", 0, "rivals", 2, k=1)
    d.set("non_player", 0, "staff", 3, k=7)
    d.set("club", 1, "last_division", 50)
    d.set("stadium", 0, "stadium_48", 9)
    # Not faults: negative ids other than -1 are no record to the game and to the app.
    d.set("club", 0, "division", -2)
    d.set("staff", 1, "nation2", -917500)
    # Own ids: a staff row whose id is not its row (people link to staff rows); a staff history row with another id
    # (no record links to staff history, and the Update Team data has such rows).
    d.set("staff", 1, "id", 5)
    d.set("staff_history", 0, "id", 77)
    # Names: a nation id past the nations, a used name with the count 0 (a note), an unused name with the count 0.
    d.set("first_name", 1, "nation_id", 3)
    d.set("second_name", 0, "nation_id", -2)
    d.set("second_name", 0, "count", 0)
    d.set("common_name", 1, "count", 0)
    d.write()
    before = digest(db)
    code, out, err = run(app, "--schema", schema_path, "--check-database", db, "--format", "tsv")
    check("planted: exit 3", code == 3, (code, err))
    got = faults(out)
    want = {
        ("index_count", "index.dat", d.entry(2)[0], "count", 5, "2"),
        ("index_count", "index.dat", d.entry(7)[0], "count", 3, "2"),
        ("index_count", "index.dat", d.entry(3)[0], "count", -1, "2"),
        ("index_header", "index.dat", -1, "manager_rows", 17, "-"),
        ("index_header", "index.dat", -1, "reserve_nation_comps", 200, "-"),
        ("link", "club", 0, "manager", 99, "-1"),
        ("link", "club", 1, "squad[3]", 1000, "-1"),
        ("link", "staff", 0, "club", 7, "-1"),
        ("link", "staff_history", 1, "staff", staff_rows, "-1"),
        ("link", "comp_history", 0, "clubs[2]", 5, "-1"),
        ("link", "nation", 0, "rivals[1]", 2, "-1"),
        ("link", "non_player", 0, "staff[7]", 3, "-1"),
        ("link", "club", 1, "last_division", 50, "-1"),
        ("link", "stadium", 0, "stadium_48", 9, "-1"),
        ("id", "staff", 1, "id", 5, "-"),
        ("name_nation", "first_name", 1, "nation_id", 3, "-1"),
    }
    for w in sorted(want):
        check(f"planted: reports {w[0]} {w[1]} {w[2]} {w[3]}", w in got, [g for g in got if g[1] == w[1]])
    extra = [g for g in got if g not in want]
    check("planted: no other fault (negative ids, staff history ids, spare records, gaps, unused names)",
          not extra, extra)
    check("planted: each fault once", len(got) == len(set(got)), got)
    # A used name with the count 0 is a note, not a fault: the count is the weight of the game's random name picks.
    check("planted: a note on the used name with the count 0",
          any(ln.startswith("note\t1 second_name rows") and "row 0" in ln for ln in out.splitlines()), out)
    check("planted: no note on the unused name with the count 0", "common_name rows" not in out, out)
    check("planted: summary counts", f"# {len(want)} faults" in out, out.splitlines()[-3:])
    code, text, err = run(app, "--schema", schema_path, "--check-database", db)
    check("planted: text report names each fault", code == 3 and text.count("\n") >= len(want), text)
    check("planted: database unchanged by the check", digest(db) == before)

    # The fix: a new folder with the counts and the ids mended, every other byte as it was, the source unchanged.
    out_db = os.path.join(work, "planted fixed")
    code, out, err = run(app, "--schema", schema_path, "--fix-database", db, "--out", out_db)
    check("fix: exit 3 (faults left to fix by hand)", code == 3, (code, out, err))
    # Under Wine the app gives the Windows form of the path (Z:\\tmp\\...), so look for the folder name.
    check("fix: says where it wrote", "Fixed database written to" in out and os.path.basename(out_db) in out, out)
    check("fix: source unchanged", digest(db) == before)
    check("fix: new folder", os.path.isdir(out_db), err)
    if os.path.isdir(out_db):
        f = Db(schema, out_db)
        check("fix: colour count 2", f.entry(2)[3] == 2, f.entry(2))
        check("fix: table id 7 count 2", f.entry(7)[3] == 2, f.entry(7))
        check("fix: continent count 2", f.entry(3)[3] == 2, f.entry(3))
        for table, row, name, k in (("club", 0, "manager", 0), ("club", 1, "squad", 3), ("staff", 0, "club", 0),
                                    ("staff_history", 1, "staff", 0), ("comp_history", 0, "clubs", 2),
                                    ("nation", 0, "rivals", 1), ("non_player", 0, "staff", 7),
                                    ("club", 1, "last_division", 0), ("stadium", 0, "stadium_48", 0),
                                    ("first_name", 1, "nation_id", 0)):
            check(f"fix: {table} {row} {name}[{k}] is -1", f.get(table, row, name, k) == -1)
        # With last_division and stadium_48 at -1 the game keeps comp_060 and city, so the fix keeps them.
        check("fix: club 1 comp_060 kept", f.get("club", 1, "comp_060") == 0)
        check("fix: stadium 0 city kept", f.get("stadium", 0, "city") == 0)
        note = open(os.path.join(out_db, "bosman_fixed.txt"), encoding="utf-8").read()
        check("fix: the note lists each fix", note.count(" to ") == sum(1 for w in want if w[5] != "-") and
              "club 1 last_division: 50 to -1\n" in note, note)
        check("fix: other links stay", f.get("club", 0, "squad", 3) == 0 and f.get("club", 0, "comp_060") == 0
              and f.get("stadium", 1, "city") == 0)
        check("fix: negative ids stay", f.get("club", 0, "division") == -2 and
              f.get("staff", 1, "nation2") == -917500)
        check("fix: faults by hand stay", f.get("staff", 1, "id") == 5 and f.get("second_name", 0, "count") == 0)
        # Every byte that the fix does not mend is as it was.
        src, new = files_of(db), files_of(out_db)
        mended = set()
        for table, row, name, k in (("club", 0, "manager", 0), ("club", 1, "squad", 3), ("staff", 0, "club", 0),
                                    ("staff_history", 1, "staff", 0), ("comp_history", 0, "clubs", 2),
                                    ("nation", 0, "rivals", 1), ("non_player", 0, "staff", 7),
                                    ("club", 1, "last_division", 0), ("stadium", 0, "stadium_48", 0),
                                    ("first_name", 1, "nation_id", 0)):
            fname, at, rec = f.place(table, row)
            fo = f.field(rec, name)["offset"] + 4 * k
            mended |= {(fname, at + fo + i) for i in range(4)}
        for tid in (2, 7, 3):
            at = f.entry_at(f.entry(tid)[0]) + f.ef["count"]
            mended |= {(schema["database"]["index_file"], at + i) for i in range(4)}
        same = set(new) - {"bosman_fixed.txt"} == set(src)
        diff = [(n, i) for n in src for i in range(len(src[n])) if n in new and
                (i >= len(new[n]) or src[n][i] != new[n][i]) and (n, i) not in mended]
        check("fix: the same files, and a note", same and "bosman_fixed.txt" in new, sorted(new))
        check("fix: only the mended bytes differ", not diff and all(len(src[n]) == len(new[n]) for n in src if n in new),
              diff[:10])
        code, out, err = run(app, "--schema", schema_path, "--check-database", out_db, "--format", "tsv")
        left = faults(out)
        check("fix: the new folder holds only the faults by hand",
              code == 3 and sorted(left) == sorted(w for w in want if w[5] == "-"), left)
    # The fix never writes over a folder, nor into the database.
    code, out, err = run(app, "--schema", schema_path, "--fix-database", db, "--out", out_db)
    check("fix: refuses a folder that is there", code == 1 and "there already" in err, (code, err))
    inside = os.path.join(db, "fixed")
    code, out, err = run(app, "--schema", schema_path, "--fix-database", db, "--out", inside)
    check("fix: refuses a folder inside the database", code == 1 and not os.path.exists(inside), (code, err))
    check("fix: source still unchanged", digest(db) == before)
    check("fix: no part folder left", not [n for n in os.listdir(work) if ".bosman-" in n] and
          not [n for n in os.listdir(db) if ".bosman-" in n], os.listdir(work))
    # Without --out the new folder is "<database> (fixed)" in the folder Databases that holds the database (a copy
    # in a Databases folder of the test, so that the fix never writes to the app's own Databases folder).
    home = os.path.join(work, "Databases")
    os.makedirs(home)
    copy = os.path.join(home, "planted")
    shutil.copytree(db, copy)
    code, out, err = run(app, "--schema", schema_path, "--fix-database", copy)
    default = os.path.join(home, "planted (fixed)")
    check("fix: default name", code == 3 and os.path.isdir(default) and "planted (fixed)" in out, (code, out, err))
    check("fix: source unchanged by the default fix", digest(copy) == before)
    # In tsv every line of the fix is a fault line, a note line, or a line after "#".
    out_db = os.path.join(work, "planted tsv")
    code, out, err = run(app, "--schema", schema_path, "--fix-database", db, "--out", out_db, "--format", "tsv")
    bad = [ln for ln in out.splitlines() if ln and not ln.startswith("#") and not ln.startswith("note\t") and
           len(ln.split("\t")) != 7]
    check("fix tsv: every line is a row or after #", code == 3 and not bad and "# with these fixes:" in out, bad[:5])

    # The reserve nation comps follow the records of table id 16: a too high count leaves room for them.
    db = os.path.join(work, "reserve")
    d = clean(schema, db)
    d.set_header("reserve_nation_comps", 1)
    d.set_entry(16, "count", 5)
    d.write()
    code, out, err = run(app, "--schema", schema_path, "--check-database", db, "--format", "tsv")
    got = faults(out)
    check("reserve: the count fix leaves the reserve row",
          code == 3 and got == [("index_count", "index.dat", d.entry(16)[0], "count", 5, "1")], got)

    # A negative count of table id 16 also leaves room for the reserve rows; with no records of table id 16 the
    # reserve rows have nothing to follow.
    db = os.path.join(work, "reserve negative")
    d = clean(schema, db)
    d.set_header("reserve_nation_comps", 1)
    d.set_entry(16, "count", -1)
    d.write()
    code, out, err = run(app, "--schema", schema_path, "--check-database", db, "--format", "tsv")
    got = faults(out)
    check("reserve: a negative count also leaves the reserve row",
          code == 3 and got == [("index_count", "index.dat", d.entry(16)[0], "count", -1, "1")], got)
    db = os.path.join(work, "reserve alone")
    d = clean(schema, db)
    d.set_header("reserve_nation_comps", 200)
    d.set_entry(16, "count", 0)
    d.write()
    code, out, err = run(app, "--schema", schema_path, "--check-database", db, "--format", "tsv")
    got = faults(out)
    check("reserve: reserve rows with no records of table id 16 are a fault",
          code == 3 and ("index_header", "index.dat", -1, "reserve_nation_comps", 200, "-") in got, got)

    # A count that the fix sets to 0 (the file holds nothing from the offset): the links into the table stay, with
    # one fault by hand.
    db = os.path.join(work, "no room")
    d = clean(schema, db)
    name4 = d.entry(4)[1]
    d.set_entry(4, "offset", len(d.files[name4]))
    d.write()
    code, out, err = run(app, "--schema", schema_path, "--check-database", db, "--format", "tsv")
    got = faults(out)
    check("no room: the count and one index fault, no link fault",
          code == 3 and ("index_count", "index.dat", d.entry(4)[0], "count", 2, "0") in got and
          any(g[:4] == ("index", "index.dat", -1, "nation") for g in got) and
          not any(g[0] in ("link", "name_nation") for g in got), got)
    out_db = os.path.join(work, "no room fixed")
    code, out, err = run(app, "--schema", schema_path, "--fix-database", db, "--out", out_db)
    check("no room: fix exit 3", code == 3, (code, out, err))
    if os.path.isdir(out_db):
        f = Db(schema, out_db)
        check("no room: the count is 0 and the links stay", f.entry(4)[3] == 0 and f.get("club", 0, "nation") == 0 and
              f.get("staff", 1, "nation") == 0)

    # A table id listed twice: a fault by hand, and no link into its table is checked or fixed.
    db = os.path.join(work, "twice")
    d = clean(schema, db)
    k, name, tid, count, offset, fmt = d.entry(4)
    at = d.entry_at(len(schema["database"]["table_ids"]))
    index = d.files[schema["database"]["index_file"]]
    index[at:at + 51] = name.encode() + bytes(51 - len(name))
    for field, value in (("table_id", 4), ("count", count), ("offset", offset), ("format", fmt)):
        struct.pack_into("<i", index, at + d.ef[field], value)
    d.set("club", 0, "nation", 3)
    d.write()
    code, out, err = run(app, "--schema", schema_path, "--check-database", db, "--format", "tsv")
    got = faults(out)
    check("twice: one index fault, no link fault into the table",
          code == 3 and [g[:4] for g in got] == [("index", "index.dat", len(schema["database"]["table_ids"]), "table_id")],
          got)
    check("twice: a note that the table is not checked", "note\t" in out and "listed twice" in out, out)

    # A table that the index lists no records of, and that records link into: one fault by hand, no link faults,
    # and the fix changes nothing.
    db = os.path.join(work, "empty")
    d = clean(schema, db)
    d.set_entry(4, "count", 0)
    d.write()
    before = digest(db)
    code, out, err = run(app, "--schema", schema_path, "--check-database", db, "--format", "tsv")
    got = faults(out)
    check("empty: one index fault for the nation table",
          code == 3 and len(got) == 1 and got[0][:4] == ("index", "index.dat", -1, "nation") and got[0][5] == "-", got)
    out_db = os.path.join(work, "empty fixed")
    code, out, err = run(app, "--schema", schema_path, "--fix-database", db, "--out", out_db)
    check("empty: nothing to fix", code == 3 and "Nothing to fix" in out and not os.path.exists(out_db), (code, out))
    check("empty: database unchanged", digest(db) == before)

    # Every fault is reported, with no cap: 2000 squad places past the staff.
    db = os.path.join(work, "many")
    d = clean(schema, db)
    for row in range(2):
        for k in range(50):
            d.set("club", row, "squad", 100 + k, k=k)
        for k in range(20):
            d.set("club", row, "team", 200 + k, k=k)
    d.write()
    code, out, err = run(app, "--schema", schema_path, "--check-database", db, "--format", "tsv")
    check("many: 140 faults", code == 3 and len(faults(out)) == 140, len(faults(out)))

    # A file that index.dat lists and the folder lacks, and an unknown table id with records: reported, and the
    # links into the table that cannot be read are not checked (a note says so).
    db = os.path.join(work, "missing")
    d = clean(schema, db)
    os.remove(os.path.join(db, d.entry(5)[1]))
    code, out, err = run(app, "--schema", schema_path, "--check-database", db, "--format", "tsv")
    got = faults(out)
    check("missing: the file is a fault", code == 3 and any(g[0] == "index" and g[3] == "file" for g in got), got)
    check("missing: a note on what is not checked", "note\t" in out and "stadium" in out, out)
    check("missing: no false link fault into the lost table", not any(g[0] == "link" for g in got), got)

    # The Update Team form: staff in the 110-byte form (format 2), the preferences rows as table id 22.
    db = os.path.join(work, "update team")
    ut(schema, db)
    code, out, err = run(app, "--schema", schema_path, "--check-database", db, "--format", "tsv")
    check("update team: no fault", code == 0 and faults(out) == [], (code, out, err))
    check("update team: a note on the form", "note\t" in out and "format 2" in out, out)
    d = Db(schema, db)
    d.set("staff", 1, "prefs", 9, record="staff")
    d.set("staff", 0, "first_name", 2, record="staff")
    d.write()
    code, out, err = run(app, "--schema", schema_path, "--check-database", db, "--format", "tsv")
    got = faults(out)
    check("update team: the staff links are checked", code == 3 and
          ("link", "staff", 1, "prefs", 9, "-1") in got and ("link", "staff", 0, "first_name", 2, "-1") in got, got)
    out_db = os.path.join(work, "update team fixed")
    code, out, err = run(app, "--schema", schema_path, "--fix-database", db, "--out", out_db)
    check("update team: fix exit 0", code == 0, (code, out, err))
    if os.path.isdir(out_db):
        f = Db(schema, out_db)
        check("update team: fixed links", f.get("staff", 1, "prefs", record="staff") == -1 and
              f.get("staff", 0, "first_name", record="staff") == -1)
        code, out, err = run(app, "--schema", schema_path, "--check-database", out_db)
        check("update team: fixed copy has no fault", code == 0, out)

    # Usage.
    code, out, err = run(app, "--schema", schema_path, "--check-database", os.path.join(work, "none"))
    check("no folder: exit 1", code == 1 and "index.dat" in err, (code, err))
    code, out, err = run(app, "--schema", schema_path, "--check-database", db, "--set", "club", "0", "reputation=1")
    check("check with --set: usage", code == 2, (code, err))
    code, out, err = run(app, "--schema", schema_path, "--check-database", db, "--out", os.path.join(work, "x"))
    check("check with --out: usage", code == 2 and not os.path.exists(os.path.join(work, "x")), (code, err))
    code, out, err = run(app, "--schema", schema_path, "--fix-database", db, "--format", "csv")
    check("fix with csv: usage", code == 2, (code, err))


def ut(schema, folder):
    """The made-up database with staff in the in-memory form of the Update Team databases: table id 6 in format 2
    with the 110-byte record (the save record of staff), and table id 22, the preferences rows, after the player
    rows in the same file."""
    clean(schema, folder)
    d = Db(schema, folder)
    srec = schema["records"]["staff"]
    prec = schema["records"]["preferences"]
    fname = d.entry(6)[1]
    data = bytearray(srec["size"] * 2)
    for r in range(2):
        struct.pack_into("<i", data, r * srec["size"], r)
        for f in srec["fields"]:
            if f["type"] == "link":
                struct.pack_into("<i", data, r * srec["size"] + f["offset"], r if f["name"] == "prefs" else 0)
                for k in range(1, f["count"]):
                    struct.pack_into("<i", data, r * srec["size"] + f["offset"] + 4 * k, -1)
    prefs = bytearray(prec["size"] * 2)
    for r in range(2):
        struct.pack_into("<i", prefs, r * prec["size"], r)
        for f in prec["fields"]:
            if f["type"] == "link":
                for k in range(f["count"]):
                    struct.pack_into("<i", prefs, r * prec["size"] + f["offset"] + 4 * k, -1)
    d.files[fname] = data + prefs
    d.set_entry(6, "format", 2)
    # The builder fills one entry for each table id of the schema; table id 22 takes the free entry after them.
    at = d.entry_at(len(schema["database"]["table_ids"]))
    index = d.files[schema["database"]["index_file"]]
    index[at:at + 51] = fname.encode() + bytes(51 - len(fname))
    for name, value in (("table_id", 22), ("count", 2), ("offset", len(data)), ("format", 1)):
        struct.pack_into("<i", index, at + d.ef[name], value)
    d.write()


def main(argv):
    if len(argv) != 3:
        print(__doc__)
        return 2
    app, schema_path = argv[1], argv[2]
    schema = json.load(open(schema_path))
    work = tempfile.mkdtemp(prefix="bosman-dbcheck-test-")
    try:
        tests(app, schema_path, schema, work)
    finally:
        shutil.rmtree(work, ignore_errors=True)
    print(f"{len(ct.failures)} failures" if ct.failures else "all passed")
    return 1 if ct.failures else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
