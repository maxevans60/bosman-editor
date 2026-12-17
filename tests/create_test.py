#!/usr/bin/env python3
"""Tests of --create in a database (full editor spec slice 4): new players, staff and clubs, from the blank form or
from a copy of a row, on a small made-up database.

Usage:
    python3 tests/create_test.py <bosman-editor-cli> <schema.json of game 0.8.4>

The database comes from the builder of cli_test.py, with staff, non-players and players in one file, staff.dat, as
in the game's data (so a new staff row moves the two tables after it), and links into the national teams (so a new
club moves them). The script reads each new folder with its own reader of index.dat. The database itself never
changes, a refused create writes no folder, and the whole database check finds no fault in a new folder that the
database did not have. Exit code 0 when every check passes.
"""
import collections
import json
import os
import shutil
import struct
import subprocess
import sys
import tempfile

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import cli_test as ct  # noqa: E402
import database_edit_test as dt  # noqa: E402

check, put = ct.check, ct.put


def entries(schema, folder):
    """[(file, table id, count, offset)] of index.dat, in its order."""
    db = schema["database"]
    data = open(os.path.join(folder, db["index_file"]), "rb").read()
    ef = {f["name"]: f for f in db["index_entry"]["fields"]}
    out = []
    for k in range(db["index_entries"]):
        at = db["index_header"]["size"] + k * db["index_entry"]["size"]
        name = data[at:at + ef["file"]["size"]].split(b"\0")[0].decode("latin-1")
        tid, count, offset = (struct.unpack_from("<i", data, at + ef[n]["offset"])[0]
                              for n in ("table_id", "count", "offset"))
        out.append((name, tid, count, offset))
    return out


def write_index(schema, folder, rows):
    db = schema["database"]
    path = os.path.join(folder, db["index_file"])
    data = bytearray(open(path, "rb").read())
    ef = {f["name"]: f for f in db["index_entry"]["fields"]}
    for k, (name, tid, count, offset) in enumerate(rows):
        at = db["index_header"]["size"] + k * db["index_entry"]["size"]
        data[at:at + ef["file"]["size"]] = name.encode().ljust(ef["file"]["size"], b"\0")
        struct.pack_into("<i", data, at + ef["table_id"]["offset"], tid)
        struct.pack_into("<i", data, at + ef["count"]["offset"], count)
        struct.pack_into("<i", data, at + ef["offset"]["offset"], offset)
    open(path, "wb").write(data)


def rows_of(schema, folder, table):
    """The records of a table, in row order, as bytes."""
    t = schema["tables"][table]["database"]
    rec = schema["records"][t["record"]]
    idx = {tid: (n, o, c) for n, tid, c, o in entries(schema, folder) if c > 0}
    out = []
    for tid in t["table_ids"]:
        if tid in idx:
            n, o, c = idx[tid]
            data = open(os.path.join(folder, n), "rb").read()
            out += [data[o + k * rec["size"]:o + (k + 1) * rec["size"]] for k in range(c)]
    return out, rec


def get(rec, row, name, k=0):
    f = dt.field(rec, name)
    o = f["offset"] + k * (f["size"] // f.get("count", 1) if f["type"] != "text" else 0)
    if f["type"] == "text":
        return row[o:o + f["size"]].split(b"\0")[0].decode("cp1252")
    if f["type"] == "date":
        return struct.unpack_from("<hH", row, o)
    fmt = {"s8": "<b", "u8": "<B", "s16": "<h", "s32": "<i", "link": "<i"}[f["type"]]
    return struct.unpack_from(fmt, row, o)[0]


def items(rec, row, name):
    f = dt.field(rec, name)
    return [struct.unpack_from("<i", row, f["offset"] + 4 * k)[0] for k in range(f.get("count", 1))]


def name_of(schema, folder, table, row):
    rows, rec = rows_of(schema, folder, table)
    return get(rec, rows[row], "name"), get(rec, rows[row], "nation_id"), get(rec, rows[row], "count")


def make(schema, folder):
    """The made-up database: staff, non-players and players in staff.dat, two clubs and two national teams, a coach,
    a player, links into the national teams, a blank row in each name table."""
    ct.database(schema, folder)
    recs = {t: schema["records"][schema["tables"][t]["database"]["record"]] for t in
            ("staff", "non_player", "player", "club", "club_comp", "staff_history", "comp_history", "first_name",
             "second_name", "common_name", "stadium", "nation")}

    def load(table):
        rows, _ = rows_of(schema, folder, table)
        return [bytearray(r) for r in rows]

    t = {n: load(n) for n in recs}

    def setv(table, row, name, value, k=None):
        rec = recs[table]
        if k is None:
            put(rec, t[table][row], 0, name, value)
        else:
            f = dt.field(rec, name)
            struct.pack_into("<i", t[table][row], f["offset"] + 4 * k, value)

    for r in range(2):
        for link in ("player", "non_player", "nation2", "national_club"):
            setv("staff", r, link, -1)
        for k in range(6):
            setv("staff", r, "preferences_clubs", -1, k)
            setv("staff", r, "preferences_staff", -1, k)
        for name in ("first_name", "second_name", "common_name"):
            setv("staff", r, name, 1)
        setv("staff", r, "nation", 0)
        for k in range(8):
            setv("non_player", r, "staff", -1, k)
    for name in ("first_name", "second_name", "common_name"):
        setv(name, 0, "nation_id", 0)
        setv(name, 0, "count", 3)
        setv(name, 1, "name", "")
        setv(name, 1, "nation_id", -2)
        setv(name, 1, "count", 0)
    # Staff 0: player 0 of club 0, in the national team 2, with names of row 0. Staff 1: non-player 0, a coach of
    # club 1, who would like to join the national team 2.
    setv("staff", 0, "player", 0)
    setv("staff", 0, "club", 0)
    setv("staff", 0, "club_job", 11)
    setv("staff", 0, "national_club", 2)
    setv("staff", 0, "national_job", 11)
    setv("staff", 0, "first_name", 0)
    setv("staff", 0, "second_name", 0)
    setv("staff", 0, "born", (100, 1978, 0))
    setv("staff", 0, "date_joined", (181, 2002, 0))
    setv("staff", 0, "contract_end", (181, 2004, 1))
    setv("staff", 1, "non_player", 0)
    setv("staff", 1, "club", 1)
    setv("staff", 1, "club_job", 8)
    setv("staff", 1, "born", (10, 1960, 1))
    setv("staff", 1, "date_joined", (200, 2002, 0))
    setv("staff", 1, "contract_end", (180, 2003, 0))
    setv("staff", 1, "preferences_clubs", 2, 0)
    setv("player", 0, "current_ability", 120)
    setv("player", 0, "potential_ability", 140)
    setv("player", 0, "current_reputation", 50)
    setv("player", 1, "current_ability", 80)
    setv("player", 1, "potential_ability", 90)
    setv("non_player", 0, "current_ability", 90)
    setv("non_player", 0, "potential_ability", 100)
    for r in range(4):
        for name in ("chairman", "manager", "assistant", "division", "last_division", "comp_060", "stadium_06e"):
            setv("club", r, name, -1)
        for name, n in (("directors", 3), ("squad", 50), ("coaches", 5), ("scouts", 7), ("physios", 3), ("team", 20),
                        ("staff_09b", 6), ("clubs_0b3", 3)):
            for k in range(n):
                setv("club", r, name, -1, k)
        setv("club", r, "nation", r % 2)
        setv("club", r, "stadium", 0)
        setv("club", r, "reputation", 4000 + r)
    setv("club", 0, "division", 0)
    setv("club", 0, "last_division", 0)
    setv("club", 1, "division", 3)
    setv("club", 1, "last_division", 3)
    setv("club", 1, "nation", 0)
    setv("club", 0, "squad", 0, 0)
    setv("club", 1, "coaches", 1, 0)
    setv("club", 0, "clubs_0b3", 3, 0)
    for r in range(4):
        setv("club_comp", r, "nation", 0 if r != 1 else 1)
        setv("club_comp", r, "continent", 0)
    setv("staff_history", 0, "staff", 0)
    setv("staff_history", 0, "club", 3)
    setv("staff_history", 1, "staff", 1)
    setv("staff_history", 1, "club", 1)
    setv("comp_history", 0, "comp", 0)
    for k in range(4):
        setv("comp_history", 0, "clubs", -1, k)
        setv("comp_history", 1, "clubs", -1, k)
    setv("comp_history", 0, "clubs", 2, 0)
    # Back into the files: staff, non-players and players in one file, staff.dat.
    rows = entries(schema, folder)
    files = {}
    for n, tid, c, o in rows:
        if n:
            files.setdefault(n, bytearray(open(os.path.join(folder, n), "rb").read()))
    new_rows = []
    staff_dat = b"".join(t["staff"]) + b"".join(t["non_player"]) + b"".join(t["player"])
    for n, tid, c, o in rows:
        if not n:
            new_rows.append((n, tid, c, o))
            continue
        table = next(k for k in schema["database"]["table_ids"] if k["table_id"] == tid)["table"]
        if table in ("staff", "non_player", "player"):
            offset = {"staff": 0, "non_player": len(b"".join(t["staff"])),
                      "player": len(b"".join(t["staff"])) + len(b"".join(t["non_player"]))}[table]
            new_rows.append(("staff.dat", tid, c, offset))
            continue
        if table in t:
            rec = recs[table]
            ids = [k["table_id"] for k in schema["database"]["table_ids"] if k["table"] == table]
            first = sum(next(x[2] for x in rows if x[1] == i) for i in ids[:ids.index(tid)])
            for k in range(c):
                files[n][o + k * rec["size"]:o + (k + 1) * rec["size"]] = t[table][first + k]
        new_rows.append((n, tid, c, o))
    for n, d in files.items():
        if n not in ("t6.dat", "t10.dat"):
            open(os.path.join(folder, n), "wb").write(d)
    os.remove(os.path.join(folder, "t6.dat"))
    os.remove(os.path.join(folder, "t10.dat"))
    open(os.path.join(folder, "staff.dat"), "wb").write(staff_dat)
    write_index(schema, folder, new_rows)


def faults(app, schema_path, folder):
    rc, o, e = dt.run(app, "--schema", schema_path, "--check-database", folder, "--format", "tsv")
    c = collections.Counter()
    for line in o.splitlines():
        if line and not line.startswith("#") and not line.startswith("note\t"):
            k = line.split("\t")
            c[(k[0], k[1], k[3])] += 1
    return rc, c, o + e


def tests(app, schema_path, schema, work):
    src = os.path.join(work, "Data")
    make(schema, src)
    before = dt.digest(src)
    rc, base_faults, text = faults(app, schema_path, src)
    check("the made-up database opens and the check reads it", rc in (0, 3), text)
    counter = [0]

    def create(*args, out=True):
        counter[0] += 1
        o = os.path.join(work, f"out{counter[0]}")
        a = ["--schema", schema_path, "--database", src] + (["--out", o] if out else []) + list(args)
        rc, so, se = dt.run(app, *a)
        return rc, so, se, o

    def sets(*pairs):
        out = []
        for p in pairs:
            out += ["--set", *p.split(" ", 2)]
        return out

    def no_new_faults(name, folder):
        rc, got, text = faults(app, schema_path, folder)
        extra = {k: v for k, v in got.items() if v > base_faults.get(k, 0)}
        check(name + ": the whole database check finds no new fault", rc in (0, 3) and not extra, f"{extra} {text}")

    # A player from the blank form, at club 0.
    rc, o, e, out = create("--create", "player", *sets(
        "staff new first_name=Ádám", "staff new second_name=second_name 0", "staff new common_name=",
        "staff new born=1984-02-01", "staff new nation=0", "staff new club=0",
        "staff new contract_end=2005-06-30", "player new current_ability=100", "player new potential_ability=150",
        "player new pace=15", "player new attacker=20"))
    check("blank player: written", rc == 0 and os.path.isdir(out), o + e)
    check("the database is unchanged", dt.digest(src) == before)
    if rc == 0:
        staff, srec = rows_of(schema, out, "staff")
        players, prec = rows_of(schema, out, "player")
        nps, nrec = rows_of(schema, out, "non_player")
        clubs, crec = rows_of(schema, out, "club")
        idx = {tid: (n, c, o) for n, tid, c, o in entries(schema, out) if n}
        check("blank player: staff and player tables have one more row", len(staff) == 3 and len(players) == 3 and
              len(nps) == 2, f"{len(staff)} {len(players)} {len(nps)}")
        check("blank player: the tables after staff in staff.dat moved", idx[9][2] == 3 * srec["size"] and
              idx[10][2] == 3 * srec["size"] + 2 * nrec["size"], str(idx))
        check("blank player: staff.dat holds exactly the three tables",
              os.path.getsize(os.path.join(out, "staff.dat")) == 3 * srec["size"] + 2 * nrec["size"] +
              3 * prec["size"])
        s = staff[2]
        check("blank player: his staff row, joined on 1 July 2001 (the start year, not the 2002 of the joins)", get(srec, s, "id") == 2 and get(srec, s, "player") == 2 and
              get(srec, s, "non_player") == -1 and get(srec, s, "club") == 0 and get(srec, s, "club_job") == 11 and
              get(srec, s, "nation") == 0 and get(srec, s, "born") == (31, 1984) and
              get(srec, s, "contract_end") == (180, 2005) and get(srec, s, "national_club") == -1 and
              get(srec, s, "date_joined") == (181, 2001),
              str({f["name"]: get(srec, s, f["name"]) for f in srec["fields"] if f.get("count", 1) == 1}))
        p = players[2]
        check("blank player: his player row", get(prec, p, "id") == 2 and get(prec, p, "current_ability") == 100 and
              get(prec, p, "potential_ability") == 150 and get(prec, p, "pace") == 15)
        check("blank player: the position given, 1 in the others, and the centre with no side given",
              [get(prec, p, f) for f in ("attacker", "goalkeeper", "defender", "centre", "left_side")] ==
              [20, 1, 1, 20, 1])
        check("blank player: in the squad of club 0", items(crec, clubs[0], "squad")[:2] == [0, 2])
        first = name_of(schema, out, "first_name", get(srec, s, "first_name"))
        second = name_of(schema, out, "second_name", get(srec, s, "second_name"))
        common = name_of(schema, out, "common_name", get(srec, s, "common_name"))
        check("blank player: a new first name with his nation and the count 1", first == ("Ádám", 0, 1), str(first))
        check("blank player: the second name that the database holds, one more use", second == ("second_name 0", 0, 4),
              str(second))
        check("blank player: no common name is the blank row", common[0] == "", str(common))
        no_new_faults("blank player", out)
        note = open(os.path.join(out, "bosman_edited.txt"), encoding="utf-8").read()
        check("blank player: the note names the new rows", "staff 2" in note and "player 2" in note, note)

    # A free agent from the blank form.
    rc, o, e, out = create("--create", "player", *sets(
        "staff new second_name=Free", "staff new born=1985-12-31", "staff new nation=1", "staff new club=none",
        "player new current_ability=60", "player new potential_ability=120", "player new midfielder=20"))
    check("free agent: written", rc == 0, o + e)
    if rc == 0:
        staff, srec = rows_of(schema, out, "staff")
        clubs, crec = rows_of(schema, out, "club")
        check("free agent: no club, in no squad", get(srec, staff[2], "club") == -1 and
              all(2 not in items(crec, c, "squad") for c in clubs))
        no_new_faults("free agent", out)
        check("free agent: the line says a new game may leave him out", "a free agent. A new game may leave him out"
              in o + e and "load_all_players = on" in o + e, o + e)

    # A non-player from the blank form, a scout of club 1.
    rc, o, e, out = create("--create", "staff", *sets(
        "staff new second_name=Scout", "staff new born=1955-05-05", "staff new nation=0", "staff new club=1",
        "staff new club_job=9", "staff new contract_end=2004-06-30", "non_player new current_ability=70",
        "non_player new potential_ability=80"))
    check("blank non-player: written", rc == 0, o + e)
    if rc == 0:
        staff, srec = rows_of(schema, out, "staff")
        nps, nrec = rows_of(schema, out, "non_player")
        clubs, crec = rows_of(schema, out, "club")
        idx = {tid: (n, c, o) for n, tid, c, o in entries(schema, out) if n}
        check("blank non-player: his rows", len(nps) == 3 and get(srec, staff[2], "non_player") == 2 and
              get(srec, staff[2], "player") == -1 and get(srec, staff[2], "club_job") == 9 and
              get(nrec, nps[2], "id") == 2 and get(nrec, nps[2], "current_ability") == 70)
        check("blank non-player: the player table moved by a staff and a non-player row",
              idx[10][2] == 3 * srec["size"] + 3 * nrec["size"], str(idx))
        check("blank non-player: a scout of club 1", items(crec, clubs[1], "scouts")[0] == 2)
        no_new_faults("blank non-player", out)

    # A club from the blank form, and a player at it. The national teams move up one row.
    rc, o, e, out = create("--create", "club", *sets(
        "club new name=New Town", "club new short_name=New Town", "club new nation=0", "club new division=0",
        "club new stadium=1", "club new reputation=3000", "club 0 division=none"), "--create", "player", *sets(
        "staff new second_name=Newtowner", "staff new born=1985-01-01", "staff new nation=0", "staff new club=new",
        "staff new contract_end=2004-06-30", "player new current_ability=50", "player new potential_ability=60",
        "player new goalkeeper=20"))
    check("blank club: written", rc == 0, o + e)
    if rc == 0:
        clubs, crec = rows_of(schema, out, "club")
        staff, srec = rows_of(schema, out, "staff")
        hist, hrec = rows_of(schema, out, "staff_history")
        comp, mrec = rows_of(schema, out, "comp_history")
        idx = {tid: (n, c, o) for n, tid, c, o in entries(schema, out) if n}
        c = clubs[2]
        check("blank club: club.dat has 3 clubs, the national teams follow", idx[0][1] == 3 and idx[1][1] == 2 and
              len(clubs) == 5, str(idx))
        check("blank club: its row", get(crec, c, "id") == 2 and get(crec, c, "name") == "New Town" and
              get(crec, c, "nation") == 0 and get(crec, c, "division") == 0 and get(crec, c, "last_division") == 0
              and get(crec, c, "stadium") == 1 and get(crec, c, "reputation") == 3000)
        check("blank club: club 0 left the division to make room", get(crec, clubs[0], "division") == -2)
        check("blank club: the national teams take ids 3 and 4", [get(crec, clubs[r], "id") for r in (3, 4)] == [3, 4])
        check("blank club: every link to a national team moved", get(srec, staff[0], "national_club") == 3 and
              items(srec, staff[1], "preferences_clubs")[0] == 3 and get(hrec, hist[0], "club") == 4 and
              get(hrec, hist[1], "club") == 1 and items(mrec, comp[0], "clubs")[0] == 3 and
              items(crec, clubs[0], "clubs_0b3")[0] == 4)
        check("blank club: the new player plays for it", get(srec, staff[2], "club") == 2 and
              items(crec, c, "squad")[0] == 2 and items(crec, c, "squad")[1:] == [-1] * 49)
        check("blank club: its other lists are empty", all(v == -1 for n in ("coaches", "scouts", "physios",
                                                                              "directors", "team")
                                                           for v in items(crec, c, n)))
        no_new_faults("blank club", out)

    # Copies.
    rc, o, e, out = create("--create", "player", "--from", "0")
    check("copy of a player: written", rc == 0, o + e)
    if rc == 0:
        staff, srec = rows_of(schema, out, "staff")
        players, prec = rows_of(schema, out, "player")
        clubs, crec = rows_of(schema, out, "club")
        s = staff[2]
        check("copy of a player: his rows copy staff 0 and player 0", get(srec, s, "born") == (100, 1978) and
              get(srec, s, "player") == 2 and get(prec, players[2], "current_ability") == 120 and
              get(srec, s, "national_club") == -1 and get(srec, s, "club") == 0)
        check("copy of a player: in the squad of club 0", items(crec, clubs[0], "squad")[:2] == [0, 2])
        check("copy of a player: his names count one more use", name_of(schema, out, "first_name", 0)[2] == 4)
        no_new_faults("copy of a player", out)
    rc, o, e, out = create("--create", "club", "--from", "0",
                           *sets("club new name=Copy United", "club 0 division=none"))
    check("copy of a club: written", rc == 0, o + e)
    if rc == 0:
        clubs, crec = rows_of(schema, out, "club")
        c = clubs[2]
        check("copy of a club: its name, division and empty lists", get(crec, c, "name") == "Copy United" and
              get(crec, c, "division") == 0 and items(crec, c, "squad") == [-1] * 50 and
              get(crec, c, "reputation") == 4000)
        no_new_faults("copy of a club", out)

    # A club changes division (to make room in a league for a new club).
    rc, o, e, out = create(*sets("club 1 division=0", "club 1 last_division=0", "club 0 division=3"))
    check("division: two clubs change leagues", rc == 0, o + e)
    if rc == 0:
        clubs, crec = rows_of(schema, out, "club")
        check("division: the new divisions in the folder", [get(crec, clubs[r], "division") for r in (0, 1)] == [3, 0]
              and get(crec, clubs[1], "last_division") == 0 and get(crec, clubs[0], "last_division") == 0)
        no_new_faults("division", out)

    # --check writes nothing.
    # --check takes no --out. A database in a folder named Databases has its default new folder next to it, on
    # every system, so the check finds a place without the game's user folder.
    dbs = os.path.join(work, "Databases")
    shutil.copytree(src, os.path.join(dbs, "Check"))
    rc, o, e = dt.run(app, "--schema", schema_path, "--database", os.path.join(dbs, "Check"), "--create", "player",
                      "--from", "0", "--check")
    check("--check with --create: passes and writes nothing", rc == 0 and sorted(os.listdir(dbs)) == ["Check"] and
          "created staff" in o, o + e)

    # Refused, with no folder.
    for name, args, words in (
            ("blank player with no birth date", ["--create", "player"] + sets(
                "staff new second_name=X", "staff new nation=0", "staff new club=none",
                "player new current_ability=50", "player new potential_ability=60"), "born"),
            ("a nation past the nations", ["--create", "player"] + sets(
                "staff new second_name=X", "staff new born=1980-01-01", "staff new nation=9", "staff new club=none",
                "player new current_ability=50", "player new potential_ability=60"), "a row of the nation table"),
            ("a national team as club", ["--create", "player", "--from", "0"] + sets("staff new club=2"),
             "national team"),
            ("a player job for a non-player", ["--create", "staff"] + sets(
                "staff new second_name=X", "staff new born=1980-01-01", "staff new nation=0", "staff new club=1",
                "staff new club_job=11", "non_player new current_ability=50", "non_player new potential_ability=60"),
             "a staff member's job is"),
            ("a name of 51 bytes", ["--create", "player", "--from", "0"] + sets("staff new second_name=" + "x" * 51),
             "at most 50 characters"),
            ("a letter windows-1252 does not have", ["--create", "player", "--from", "0"] +
             sets("staff new second_name=Ō"), "windows-1252"),
            ("a club name that the database holds", ["--create", "club", "--from", "0"] + sets("club new name=club 1"),
             "already"),
            ("a copy of a club with its own name", ["--create", "club", "--from", "0"], "give the new club a name"),
            ("a copy of a non-player as a player", ["--create", "player", "--from", "1"], "is a non-player"),
            ("a row to copy past the table", ["--create", "player", "--from", "99"], "has 2 staff rows"),
            ("a division of another nation", sets("club 0 division=1"), "a league of its own nation"),
            ("new with no --create", sets("staff new second_name=X"), "--create"),
            ("a league with one club more", sets("club 1 division=0"), "is full: it holds 1 club in the database"),
            ("a league with one club less", sets("club 0 division=none"), "Put a club in the division"),
            ("a new club with no room in its league", ["--create", "club", "--from", "0"] +
             sets("club new name=Copy United"), "Move a club out of the division first"),
            ("a blank player with no position", ["--create", "player"] + sets(
                "staff new second_name=X", "staff new born=1980-01-01", "staff new nation=0", "staff new club=none",
                "player new current_ability=50", "player new potential_ability=60", "player new goalkeeper=1",
                "player new left_side=1"), "needs a position"),
            ("a last division that no club plays", sets("club 1 last_division=2"), "no league"),
            ("a copy of a club of this edit", ["--create", "club", "--from", "0"] +
             sets("club new name=A", "club 0 division=none") + ["--create", "club", "--from", "2"] +
             sets("club new name=B"), "a club of this edit"),
            ("a copy of a person of this edit", ["--create", "player", "--from", "0", "--create", "player", "--from",
                                                 "2"], "Copy a person of the database"),
            ("a short name a club of the nation holds", ["--create", "club", "--from", "0"] +
             sets("club new name=One", "club new short_name=Same") + ["--create", "club", "--from", "0"] +
             sets("club new name=Two", "club new short_name=same"), "short name"),
            ("a name in the player table", ["--create", "player", "--from", "0"] + sets("player new first_name=Bob"),
             "fields of staff"),
    ):
        rc, o, e, out = create(*args)
        check("refused: " + name, rc in (1, 2) and words in e and not os.path.exists(out) and
              dt.digest(src) == before, f"rc {rc} {o} {e}")
    # A schema with no needed_names is of a game before 0.8.10: create is refused, with --check too, in a sentence
    # that names the game release it needs. (--set alone on the 0.8.4 schema: tests/database_edit_test.py.)
    if "needed_names" in schema:
        old = dict(schema)
        del old["needed_names"]
        old_path = os.path.join(work, "schema-no-needed.json")
        json.dump(old, open(old_path, "w"))
        for args in (["--create", "player"], ["--create", "club", "--from", "0"], ["--create", "staff", "--check"]):
            o2 = os.path.join(work, "old-game-out")
            out_arg = [] if "--check" in args else ["--out", o2]
            rc, o, e = dt.run(app, "--schema", old_path, "--database", src, *out_arg, *args)
            check(f"no needed_names: {' '.join(args)} refused, names game 0.8.10, writes nothing",
                  rc == 1 and "Create needs Bosman Edition 0.8.10 or later" in e and not os.path.exists(o2) and
                  dt.digest(src) == before, f"rc {rc} {o} {e}")
    else:
        check("the test schema has needed_names (game 0.8.10), which create needs", False)
    # A full squad.
    full = os.path.join(work, "Full")
    shutil.copytree(src, full)
    path = os.path.join(full, "t0.dat")
    data = bytearray(open(path, "rb").read())
    crec = schema["records"]["club"]
    f = dt.field(crec, "squad")
    for k in range(50):
        struct.pack_into("<i", data, f["offset"] + 4 * k, 0)
    open(path, "wb").write(data)
    o2 = os.path.join(work, "full-out")
    rc, o, e = dt.run(app, "--schema", schema_path, "--database", full, "--out", o2, "--create", "player", "--from",
                      "0")
    check("refused: a club with a full squad", rc == 1 and "squad" in e and not os.path.exists(o2), o + e)
    rc, o, e = dt.run(app, "--schema", schema_path, "--save", os.path.join(work, "x.sav"), "--create", "player")
    check("refused: --create in a save", rc == 2 and "--database" in e, o + e)


def main(argv):
    if len(argv) != 3:
        print(__doc__)
        return 2
    app = os.path.abspath(argv[1]) if os.path.exists(argv[1]) else argv[1]
    schema_path = os.path.abspath(argv[2])
    schema = json.load(open(schema_path, encoding="utf-8"))
    work = tempfile.mkdtemp(prefix="bosman-create-")
    try:
        tests(app, schema_path, schema, work)
    finally:
        shutil.rmtree(work, ignore_errors=True)
    print(f"{len(ct.failures)} failed" if ct.failures else "all passed")
    return 1 if ct.failures else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
