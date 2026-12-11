#!/usr/bin/env python3
"""Tests of the database editor on the command line (--database with --set, spec slice 11) with a small made-up
database.

Usage:
    python3 tests/database_edit_test.py <bosman-editor-cli> <schema.json of game 0.8.4>

The database comes from the builder of cli_test.py (two records a table id, one file shared by two table ids), with
values set so that each rule has a case. The script reads each new folder with its own reader of index.dat: every
file is byte for byte as in the database, except the bytes of the changes, and the database itself never changes. A
refused edit writes no folder. Exit code 0 when every check passes.
"""
import hashlib
import json
import os
import re
import shutil
import struct
import subprocess
import sys
import tempfile

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import cli_test as ct  # noqa: E402

check, put = ct.check, ct.put


def run(app, *args, env=None, cwd=None):
    r = subprocess.run([app, *args], capture_output=True, env=env, cwd=cwd)
    return r.returncode, r.stdout.decode("utf-8", "replace"), r.stderr.decode("utf-8", "replace")


def names(text, path):
    """Whether text names the folder path. Under Wine the program prints it as a Windows path (Z:\\tmp\\...)."""
    real = os.path.realpath(path)
    if real in text:
        return True
    return os.environ.get("BOSMAN_TEST_SYSTEM") == "windows" and \
        "\\".join(real.split("/")[-2:]) in text.replace("/", "\\")


def index_of(schema, folder):
    """{table id: (file, offset, count)} from the index.dat of a folder."""
    db = schema["database"]
    data = open(os.path.join(folder, db["index_file"]), "rb").read()
    ef = {f["name"]: f for f in db["index_entry"]["fields"]}
    out = {}
    for k in range(db["index_entries"]):
        at = db["index_header"]["size"] + k * db["index_entry"]["size"]
        name = data[at:at + ef["file"]["size"]].split(b"\0")[0].decode("latin-1")
        tid, count, offset = (struct.unpack_from("<i", data, at + ef[n]["offset"])[0]
                              for n in ("table_id", "count", "offset"))
        if count > 0:
            out[tid] = (name, offset, count)
    return out


def where(schema, folder, table, row):
    """(file, byte offset, record layout) of a row of a table of the database."""
    t = schema["tables"][table]["database"]
    rec = schema["records"][t["record"]]
    idx = index_of(schema, folder)
    for tid in t["table_ids"]:
        if tid not in idx:
            continue
        name, offset, count = idx[tid]
        if row < count:
            return name, offset + row * rec["size"], rec
        row -= count
    raise KeyError((table, row))


def field(rec, name):
    return next(f for f in rec["fields"] if f["name"] == name)


def files_of(folder):
    return {n: open(os.path.join(folder, n), "rb").read() for n in sorted(os.listdir(folder))
            if os.path.isfile(os.path.join(folder, n))}


def digest(folder):
    h = hashlib.md5()
    for n, d in files_of(folder).items():
        h.update(n.encode() + b"\0" + d)
    return h.hexdigest()


def make(schema, folder):
    """The made-up database with the values the rules need."""
    ct.database(schema, folder)
    data = files_of(folder)

    def setv(table, row, name, value):
        fname, at, rec = where(schema, folder, table, row)
        buf = bytearray(data[fname])
        put(rec, buf, at, name, value)
        data[fname] = bytes(buf)

    # Staff 0 plays for club 0, joined on 1 July 2002 (day 181), and his contract ends on 30 June 2004. Staff 1 has
    # no club. Staff 2 and 3 do not exist: the made-up database has two rows a table id.
    setv("staff", 0, "club", 0)
    setv("staff", 0, "date_joined", (181, 2002, 0))
    setv("staff", 0, "contract_end", (181, 2004, 1))
    setv("staff", 0, "wage", 500)
    setv("staff", 0, "player", 0)
    setv("staff", 1, "club", -1)
    setv("staff", 1, "date_joined", (31, 1900, 0))
    setv("staff", 1, "contract_end", (31, 1900, 0))
    # Player 0: current 100, potential 150. Player 1: a potential the game draws at random (-2), current 0.
    for name, value in (("current_ability", 100), ("potential_ability", 150), ("pace", 12), ("goalkeeper", 1),
                        ("home_reputation", 80), ("current_reputation", 10)):
        setv("player", 0, name, value)
    setv("player", 1, "potential_ability", -2)
    setv("non_player", 0, "current_ability", 90)
    setv("non_player", 0, "potential_ability", 120)
    setv("club", 0, "reputation", 6000)
    setv("club", 0, "unknown_07f", 12)
    for n, d in data.items():
        with open(os.path.join(folder, n), "wb") as f:
            f.write(d)
    # A .dat file the index does not list (the game folder's Data holds some) and a file of another kind.
    with open(os.path.join(folder, "extra.dat"), "wb") as f:
        f.write(b"extra")
    with open(os.path.join(folder, "notes.txt"), "w") as f:
        f.write("not a database file")
    os.makedirs(os.path.join(folder, "pictures"))
    more_staff(schema, folder)


def more_staff(schema, folder):
    """198 more staff rows, so that the year of the database has a shape: 150 people with a club joined it on the filler
    date 2 January 1996, 47 in 2002 and one in 2009 (under 1 %). The year is 2002, not 1996 (the most common) and not
    2009 (the latest)."""
    db = schema["database"]
    rec = schema["records"]["staff_file"]
    fname, offset, count = index_of(schema, folder)[6]
    data = bytearray(open(os.path.join(folder, fname), "rb").read())
    assert offset == 0 and len(data) == count * rec["size"]
    for k in range(198):
        row = bytearray(rec["size"])
        put(rec, row, 0, "id", count + k)
        for link in ("player", "non_player", "nation", "first_name", "second_name", "common_name"):
            put(rec, row, 0, link, -1)
        put(rec, row, 0, "club", 1)
        if k == 0:
            put(rec, row, 0, "player", 1)   # staff 2: a player of club 1 whose current reputation is random (0)
        put(rec, row, 0, "date_joined", (1, 1996, 1) if k < 150 else (100, 2009, 0) if k == 197 else (200, 2002, 0))
        put(rec, row, 0, "contract_end", (31, 1900, 0))
        data += row
    with open(os.path.join(folder, fname), "wb") as f:
        f.write(data)
    index = bytearray(open(os.path.join(folder, db["index_file"]), "rb").read())
    ef = {f["name"]: f for f in db["index_entry"]["fields"]}
    for k in range(db["index_entries"]):
        at = db["index_header"]["size"] + k * db["index_entry"]["size"]
        if struct.unpack_from("<i", index, at + ef["table_id"]["offset"])[0] == 6:
            struct.pack_into("<i", index, at + ef["count"]["offset"], count + 198)
    with open(os.path.join(folder, db["index_file"]), "wb") as f:
        f.write(index)


def value(schema, folder, table, row, name):
    fname, at, rec = where(schema, folder, table, row)
    f = field(rec, name)
    data = open(os.path.join(folder, fname), "rb").read()
    if f["type"] == "date":
        return struct.unpack_from("<hH", data, at + f["offset"])
    fmt = {"s8": "<b", "u8": "<B", "s16": "<h", "s32": "<i", "link": "<i"}[f["type"]]
    return struct.unpack_from(fmt, data, at + f["offset"])[0]


def changed_bytes(a, b):
    return [i for i in range(max(len(a), len(b))) if i >= len(a) or i >= len(b) or a[i] != b[i]]


def tests(app, schema_path, schema, work):
    src = os.path.join(work, "Data")
    make(schema, src)
    before = digest(src)
    before_files = files_of(src)

    def edit(out, *sets, extra=(), env=None):
        args = ["--schema", schema_path, "--database", src]
        if out:
            args += ["--out", out]
        for s in sets:
            args += ["--set", *s.split(" ")]
        return run(app, *args, *extra, env=env)

    def refused(name, sets, text, out_name="refused"):
        out = os.path.join(work, out_name)
        rc, o, e = edit(out, *sets)
        check("refused: " + name, rc == 1 and text in e and "No folder was written" in e and not os.path.exists(out)
              and digest(src) == before, f"rc {rc} {o} {e}")

    # One run with an edit of each kind, in three files (the staff, the players, and the file of the officials and
    # non-players).
    out = os.path.join(work, "Edited")
    rc, o, e = edit(out, "player 0 pace=17", "player 0 goalkeeper=20", "player 0 current_ability=140",
                    "player 0 potential_ability=180", "player 0 home_reputation=150", "player 0 world_reputation=1",
                    "non_player 0 current_ability=110", "non_player 0 potential_ability=130",
                    "non_player 0 current_reputation=200", "player 0 current_reputation=20", "staff 0 determination=20",
                    "staff 0 wage=12000", "staff 0 contract_end=2007-06-30", "club 0 reputation=9500",
                    "club 0 unknown_07f=20")
    check("an edit of each kind is written", rc == 0 and "Edited database written to" in o and names(o, out), o + e)
    check("the database is unchanged", digest(src) == before)
    want = {("player", 0, "pace"): 17, ("player", 0, "goalkeeper"): 20, ("player", 0, "current_ability"): 140,
            ("player", 0, "potential_ability"): 180, ("player", 0, "home_reputation"): 150,
            ("player", 0, "world_reputation"): 1, ("non_player", 0, "current_ability"): 110,
            ("non_player", 0, "potential_ability"): 130, ("non_player", 0, "current_reputation"): 200,
            ("player", 0, "current_reputation"): 20, ("staff", 0, "determination"): 20, ("staff", 0, "wage"): 12000,
            ("staff", 0, "contract_end"): (180, 2007), ("club", 0, "reputation"): 9500,
            ("club", 0, "unknown_07f"): 20}
    for (table, row, name), v in want.items():
        got = value(schema, out, table, row, name) if os.path.isdir(out) else None
        check(f"written: {table} {row} {name}", got == v, f"{got} != {v}")
    # The attribute byte of a database is the rating itself: the editor writes 17, not a byte relative to the ability.
    after = files_of(out) if os.path.isdir(out) else {}
    allowed = {}
    for (table, row, name) in want:
        fname, at, rec = where(schema, src, table, row)
        f = field(rec, name)
        size = 8 if f["type"] == "date" else {"s8": 1, "u8": 1, "s16": 2, "s32": 4, "link": 4}[f["type"]]
        allowed.setdefault(fname, set()).update(range(at + f["offset"], at + f["offset"] + size))
    copied = {n for n in before_files if n.lower().endswith(".dat")}
    check("the folder holds the .dat files of the database and the note of the edits",
          set(after) == copied | {"bosman_edited.txt"}, sorted(after))
    for n in sorted(copied):
        diff = changed_bytes(before_files[n], after.get(n, b""))
        check(f"{n}: only the bytes of the changes differ", set(diff) <= allowed.get(n, set()), diff[:20])
    for n in ("t6.dat", "t10.dat", "t7.dat", "t0.dat"):
        check(f"{n} changed", after.get(n) != before_files[n])
    note = after.get("bosman_edited.txt", b"").decode("utf-8", "replace")
    check("the note names the app, the database and each change", "Bosman Editor" in note and names(note, src) and
          "player 0" in note and "pace: 12 -> 17" in note and "club 0" in note, note)
    rc, o2, e2 = run(app, "--schema", schema_path, "--database", out, "--dump", "player", "0", "--format", "tsv")
    rows = ct.fields(o2)
    check("the new folder opens as a database and shows the change", rc == 0 and
          rows.get(("player", 0), {}).get("pace") == "17", o2[:300] + e2)
    check("the output lists each change", "pace: 12 -> 17" in o and "contract_end:" in o and "2007-06-30" in o, o)

    # Default places: next to the database when it is a folder of Databases, else in the game's Databases folder.
    dbs = os.path.join(work, "Databases")
    os.makedirs(dbs)
    mine = os.path.join(dbs, "May 2026")
    shutil.copytree(src, mine)
    rc, o, e = run(app, "--schema", schema_path, "--database", mine, "--set", "club", "0", "reputation=100")
    first = os.path.join(dbs, "May 2026 (edited)")
    check("default: a folder of Databases gets a new folder beside it", rc == 0 and os.path.isdir(first) and
          value(schema, first, "club", 0, "reputation") == 100, o + e)
    rc, o, e = run(app, "--schema", schema_path, "--database", mine, "--set", "club", "0", "reputation=200")
    second = os.path.join(dbs, "May 2026 (edited 2)")
    check("default: the next free name", rc == 0 and os.path.isdir(second) and
          value(schema, first, "club", 0, "reputation") == 100 and
          value(schema, second, "club", 0, "reputation") == 200, o + e)
    deep = os.path.join(dbs, "Feb 08", "Feb 08")
    shutil.copytree(src, deep)
    rc, o, e = run(app, "--schema", schema_path, "--database", deep, "--set", "club", "0", "reputation=300")
    check("default: a database one level below a folder of Databases", rc == 0 and
          os.path.isdir(os.path.join(dbs, "Feb 08 (edited)")), o + e)
    home = os.path.join(work, "home")
    os.makedirs(home)
    env = dict(os.environ, HOME=home, XDG_DATA_HOME=os.path.join(home, "xdg"), APPDATA=os.path.join(home, "appdata"))
    windows = os.environ.get("BOSMAN_TEST_SYSTEM") == "windows"
    if not windows:
        rc, o, e = run(app, "--schema", schema_path, "--database", src, "--set", "club", "0", "reputation=400", env=env)
        made = [r for r, ds, _ in os.walk(home) if "Databases" in ds or "cm0102" in ds]
        check("refused: no game user folder, so no Databases folder is made", rc == 1 and "Start the game once" in e
              and made == [], f"{o}{e} {made} {os.listdir(home)}")
    users = [os.path.join(home, "Library", "Application Support", "cm0102"), os.path.join(home, "xdg", "cm0102")]
    if windows and os.environ.get("WINEPREFIX"):
        # Under Wine the program takes APPDATA from Wine's own profile.
        import getpass
        profile = os.path.join(os.environ["WINEPREFIX"], "drive_c", "users", getpass.getuser())
        users = [os.path.join(profile, "AppData", "Roaming", "cm0102"),          # newer Wine
                 os.path.join(profile, "Application Data", "cm0102")]            # older Wine
    for u in users:
        os.makedirs(u, exist_ok=True)
    rc, o, e = run(app, "--schema", schema_path, "--database", src, "--set", "club", "0", "reputation=400", env=env)
    if os.environ.get("BOSMAN_TEST_SYSTEM") == "windows":
        # Under Wine the program takes APPDATA from Wine's own profile, not from this environment.
        check("default: another folder goes to the game's Databases folder", rc == 0 and
              re.search(r"cm0102\\Databases\\Data \(edited( \d+)?\)$", o.rstrip()) is not None, o + e)
    else:
        game_dbs = [os.path.join(home, "Library", "Application Support", "cm0102", "Databases"),
                    os.path.join(home, "xdg", "cm0102", "Databases")]
        made = [d for d in game_dbs if os.path.isdir(os.path.join(d, "Data (edited)"))]
        check("default: another folder goes to the game's Databases folder", rc == 0 and len(made) == 1 and
              value(schema, os.path.join(made[0], "Data (edited)"), "club", 0, "reputation") == 400, o + e)
    check("the database is still unchanged", digest(src) == before)

    # Refusals: no folder, and the database as it was.
    refused("a value above the database range of a reputation", ["player 0 home_reputation=201"], "1 to 200")
    refused("a reputation of 0", ["non_player 0 world_reputation=0"], "1 to 200")
    refused("an attribute of 21", ["player 0 pace=21"], "1 to 20")
    refused("an attribute of 0, the random value", ["player 0 pace=0"], "1 to 20")
    refused("a position of 0", ["player 0 defender=0"], "1 to 20")
    refused("a current ability above 200", ["player 0 current_ability=201"], "1 to 200")
    refused("current above potential", ["player 0 current_ability=160"], "above the potential")
    refused("a current ability with a random potential", ["player 1 current_ability=50"], "at random")
    refused("a mental value of 21", ["staff 0 determination=21"], "1 to 20")
    refused("a wage above the limit", ["staff 0 wage=2000001"], "0 to 2000000")
    refused("a wage for a person with no club", ["staff 1 wage=100"], "no club")
    refused("a wage above 750 times the player's current reputation (10)", ["staff 0 wage=7501"], "750 times")
    refused("a wage of a player whose current reputation is random", ["staff 2 wage=100"], "at random")
    refused("a staff value, which a new game works out again", ["staff 0 value=1000"], "works out the value")
    wage = os.path.join(work, "wage")
    rc, o, e = edit(wage, "staff 0 wage=7500")
    check("a wage of 750 times the current reputation is written", rc == 0 and
          value(schema, wage, "staff", 0, "wage") == 7500, o + e)
    wage2 = os.path.join(work, "wage2")
    rc, o, e = edit(wage2, "staff 0 wage=15000", "player 0 current_reputation=20")
    check("the wage rule takes the current reputation of the same command", rc == 0, o + e)
    refused("a contract end for a person with no club", ["staff 1 contract_end=2004-06-30"], "no club")
    refused("a contract end before the day he joined", ["staff 0 contract_end=2002-06-30"], "before he joined")
    refused("a contract end after the window a new game keeps (2002 to 2010: the year is 2002, not 1996 or 2009)",
            ["staff 0 contract_end=2011-01-01"], "from 2002 to 2010")
    refused("a contract end before the database's year", ["staff 0 contract_end=2001-12-31"], "from 2002 to 2010")
    refused("a contract end that is not a date", ["staff 0 contract_end=2007-02-30"], "not a date")
    refused("training facilities of 21", ["club 0 unknown_07f=21"], "1 to 20")
    refused("training facilities of 0, which a new game replaces", ["club 0 unknown_07f=0"], "1 to 20")
    refused("the training facilities of a national team", ["club 3 unknown_07f=5"], "national team")
    refused("the reputation of a national team", ["club 2 reputation=5000"], "national team")
    refused("a club reputation of 0", ["club 0 reputation=0"], "1 to 10000")
    refused("a table the database does not hold", ["finance 0 balance=5"], "no table finance")
    refused("a contract table", ["contract.dat/contracts 0 wage=5"], "no table contract.dat/contracts")
    refused("a row past the end", ["player 9 pace=5"], "no row 9")
    refused("a field Edit mode does not change", ["staff 0 club=1"], "does not change staff club")
    refused("all or none: a good change and a bad one", ["player 0 pace=15", "player 0 pace=25"], "1 to 20")
    # The last day of the window, and a handling of 20: in a save at ability 100 the relative rating rule could not
    # reach every value, in a database 20 is the byte 20.
    last = os.path.join(work, "last")
    rc, o, e = edit(last, "staff 0 contract_end=2010-12-31", "player 1 handling=20")
    check("the last day of the window and a database rating are written", rc == 0 and
          value(schema, last, "staff", 0, "contract_end") == (364, 2010) and
          value(schema, last, "player", 1, "handling") == 20, o + e)
    exists = os.path.join(work, "exists")
    os.makedirs(exists)
    open(os.path.join(exists, "keep.txt"), "w").write("keep")
    rc, o, e = edit(exists, "player 0 pace=15")
    check("refused: --out names a folder that is there", rc == 1 and "never writes over" in e and
          os.listdir(exists) == ["keep.txt"], e)
    rc, o, e = edit(src, "player 0 pace=15")
    check("refused: --out names the database itself", rc == 1 and digest(src) == before, e)
    empty = os.path.join(work, "empty")
    os.makedirs(empty)
    rc, o, e = edit(empty, "player 0 pace=15")
    check("refused: --out names an empty folder that is there", rc == 1 and "never writes over" in e and
          os.listdir(empty) == [], e)
    rc, o, e = edit(os.path.join(src, "inside"), "player 0 pace=15")
    check("refused: --out inside the database", rc == 1 and "inside the database" in e and digest(src) == before
          and not os.path.exists(os.path.join(src, "inside")), e)
    rc, o, e = run(app, "--schema", schema_path, "--database", ".", "--out", "inside", "--set", "player", "0", "pace=15",
                   cwd=src)
    check("refused: --out inside the database, both relative", rc == 1 and "inside the database" in e and
          digest(src) == before, e)
    rc, o, e = edit(os.path.join(work, "nowhere", "new"), "player 0 pace=15")
    check("refused: --out in a folder that is not there", rc == 1 and "is not there" in e and
          not os.path.exists(os.path.join(work, "nowhere")), e)
    rc, o, e = run(app, "--schema", schema_path, "--database", "May 2026/", "--set", "club", "0", "reputation=500",
                   cwd=dbs)
    check("default: a relative database in Databases gets a folder beside it", rc == 0 and
          os.path.isdir(os.path.join(dbs, "May 2026 (edited 3)")), o + e)
    rc, o, e = run(app, "--schema", schema_path, "--database", ".", "--set", "club", "0", "reputation=600", cwd=mine)
    check("default: the database given as . gets its own name", rc == 0 and
          os.path.isdir(os.path.join(dbs, "May 2026 (edited 4)")), o + e)
    note4 = open(os.path.join(dbs, "May 2026 (edited 4)", "bosman_edited.txt"), encoding="utf-8").read() \
        if rc == 0 else ""
    check("the note names the database by its whole path", names(note4, mine) and "\n.\n" not in note4, note4[:200])
    leftovers = [n for n in os.listdir(work) if ".part" in n or "bosman-" in n]
    check("no temporary folder is left", leftovers == [], leftovers)

    # Wrong commands: exit code 2.
    rc, o, e = run(app, "--schema", schema_path, "--database", src, "--move", "0", "0")
    check("usage: --move with --database", rc == 2 and "--move" in e and "save" in e, e)
    rc, o, e = run(app, "--schema", schema_path, "--database", src, "--out", os.path.join(work, "x"))
    check("usage: --out without --set", rc == 2, e)
    rc, o, e = run(app, "--schema", schema_path, "--database", src, "--set", "player", "0", "pace=5", "--tables")
    check("usage: --set with --tables", rc == 2, e)
    rc, o, e = run(app, "--schema", schema_path, "--list-edits")
    check("--list-edits names the database fields", rc == 0 and "In a database" in o and
          "contract_end" in o.split("In a database")[-1] and "1 to 200" in o.split("In a database")[-1], o[-800:])
    check("the database is unchanged at the end", digest(src) == before)


def main(argv):
    if len(argv) != 3:
        print(__doc__)
        return 2
    app, schema_path = os.path.abspath(argv[1]) if os.path.exists(argv[1]) else argv[1], os.path.abspath(argv[2])
    schema = json.load(open(schema_path, encoding="utf-8"))
    work = tempfile.mkdtemp(prefix="bosman-dbedit-")
    try:
        tests(app, schema_path, schema, work)
    finally:
        shutil.rmtree(work, ignore_errors=True)
    print(f"{len(ct.failures)} failed" if ct.failures else "all passed")
    return 1 if ct.failures else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
