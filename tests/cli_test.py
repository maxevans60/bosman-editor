#!/usr/bin/env python3
"""Tests of the command line with small made-up saves and databases.

Usage:
    python3 tests/cli_test.py <bosman-editor-cli> <schema.json>

The script builds each file in a temporary folder from the record layouts of the schema file, with its own writer of
the save container (header, 1000 entries, run-length compression, merged parts), so it does not use the app's code.
Then it runs the app and checks its output and exit code. Exit code 0 when every check passes, else 1.
"""
import json
import os
import shutil
import struct
import subprocess
import sys
import tempfile

HEADER = 12 + 1000 * 268
ROWS = 3   # records in each save part

failures = []


def check(name, ok, detail=""):
    print(("ok    " if ok else "FAIL  ") + name + ("" if ok else f": {detail}"))
    if not ok:
        failures.append(name)


def encode(data):
    out, i = bytearray(), 0
    while i < len(data):
        b, j = data[i], i + 1
        while j < len(data) and data[j] == b and j - i < 0x7F:
            j += 1
        if j - i < 2 and b < 0x81:
            out.append(b)
        else:
            out += bytes([j - i + 0x80, b])
        i = j
    return bytes(out)


def container(members, version=4):
    """members: [(name, bytes)]. Version 2 and 4 compress each member."""
    header = bytearray(HEADER)
    struct.pack_into("<3i", header, 0, version, 0, len(members))
    body = bytearray()
    for k, (name, data) in enumerate(members):
        raw = encode(data) if version in (2, 4) else data
        o = 12 + k * 268
        struct.pack_into("<II", header, o, HEADER + len(body), len(data))
        header[o + 8:o + 8 + len(name)] = name.encode("latin-1")
        body += raw
    return bytes(header + body)


def merged(files):
    out = bytearray(b"BEPARTS1" + struct.pack("<I", len(files)))
    for name, data in files:
        out += struct.pack("<I", len(name)) + name.encode("latin-1") + struct.pack("<I", len(data)) + data
    return bytes(out)


def put(rec, data, at, field, value):
    f = next(f for f in rec["fields"] if f["name"] == field)
    o = at + f["offset"]
    if f["type"] == "text":
        b = value.encode("cp1252")[:f["size"]]
        data[o:o + f["size"]] = b + bytes(f["size"] - len(b))
    elif f["type"] == "date":
        struct.pack_into("<hHI", data, o, *value)
    else:
        fmt = {"s8": "<b", "u8": "<B", "s16": "<h", "u16": "<H", "s32": "<i", "u32": "<I", "link": "<i",
               "f64": "<d", "s64": "<q", "f32": "<f"}[f["type"]]
        struct.pack_into(fmt, data, o, value)


def save_parts(schema):
    """The parts of a made-up save: ROWS records a part, id = row of the table, names "<table> <row>"."""
    parts = []
    for name, t in schema["tables"].items():
        if not t.get("save"):
            continue
        rec = schema["records"][t["save"]["record"]]
        first = 0
        for part in t["save"]["parts"]:
            data = bytearray(rec["size"] * ROWS)
            for r in range(ROWS):
                at = r * rec["size"]
                names = {f["name"] for f in rec["fields"]}
                if "id" in names:
                    put(rec, data, at, "id", first + r)
                if "name" in names:
                    put(rec, data, at, "name", f"{name} {first + r}")
                for f in rec["fields"]:
                    if f["type"] == "link":
                        for k in range(f["count"]):
                            struct.pack_into("<i", data, at + f["offset"] + 4 * k, -1)
            parts.append((part, data))
            first += ROWS
    by = dict(parts)
    club, staff = schema["records"]["club"], schema["records"]["staff"]
    put(club, by["club.dat"], club["size"], "nation", 2)            # club 1: nation row 2
    put(club, by["club.dat"], club["size"], "stadium", 99)          # a value past the stadium rows
    put(club, by["club.dat"], club["size"], "name", "Café™€\tB\r\n\\")   # e9 99 80 in windows-1252
    put(club, by["club.dat"], club["size"], "stadium_06e", ROWS)     # one past the last stadium row
    put(club, by["club.dat"], 2 * club["size"], "short_name", "X" * 26)   # a text with no 0 byte
    put(staff, by["staff.dat"], staff["size"], "born", (31, 1984, 1))     # day 31 of 1984: 1 February
    put(staff, by["staff.dat"], staff["size"], "contract_end", (59, 2008, 1))   # 29 February 2008
    put(staff, by["staff.dat"], staff["size"], "d29", (400, 2001, 0))   # a day 2001 does not have
    put(staff, by["staff.dat"], staff["size"], "first_name", 1)
    put(staff, by["staff.dat"], staff["size"], "second_name", 2)
    put(staff, by["staff.dat"], staff["size"], "prefs", 7)     # past the preferences rows of the save
    # finance row 1: club 1 (club.dat); row 4: club 4, a national team (nat_club.dat), so most of its bytes are old.
    if "finance.dat" in by:
        fin = schema["records"]["finance"]
        by["finance.dat"] += bytearray(fin["size"] * ROWS)     # one row for each club row: club.dat, nat_club.dat
        # Row 1 links to a national team (club 4) and row 4 to a club (club 1), so the rule must read the link, not the
        # row. Row 2 links to the last row of club.dat, the edge of the part.
        for r, club_row in ((1, 4), (4, 1), (2, 2)):
            put(fin, by["finance.dat"], r * fin["size"], "club", club_row)
            put(fin, by["finance.dat"], r * fin["size"], "balance", -5000000000)
            put(fin, by["finance.dat"], r * fin["size"], "season_ticket_ratio", 0.5)
            put(fin, by["finance.dat"], r * fin["size"], "weekly_wage_bill", 1234)
    return [(p, bytes(by[p])) for p, _ in parts]


def database(schema, folder, reserve=0):
    """A made-up Data folder: 2 records a table id, names "<table> <row>", index.dat from the schema layout."""
    db = schema["database"]
    os.makedirs(folder)
    entries, files = [], {}
    rows_before = {}
    for tid in db["table_ids"]:
        rec = schema["records"][tid["record"]]
        n = 2 + (reserve if tid["table_id"] == 16 else 0)
        first = rows_before.get(tid["table"], 0)
        data = bytearray(rec["size"] * n)
        for r in range(n):
            at = r * rec["size"]
            names = {f["name"] for f in rec["fields"]}
            if "id" in names:
                put(rec, data, at, "id", first + r)
            if "name" in names:
                put(rec, data, at, "name", f"{tid['table']} {first + r}")
        rows_before[tid["table"]] = first + 2
        fname = f"t{tid['table_id']}.dat"
        if tid["table_id"] == 9:    # two table ids in one file: table id 9 after 4 spare bytes in t7.dat
            fname = "t7.dat"
        offset = len(files.get(fname, b"")) + (4 if tid["table_id"] == 9 else 0)
        files[fname] = files.get(fname, b"") + (bytes(4) if tid["table_id"] == 9 else b"") + bytes(data)
        entries.append((fname, tid["table_id"], 2, offset, tid["formats"][0]))
    for fname, data in files.items():
        with open(os.path.join(folder, fname), "wb") as f:
            f.write(data)
    index = bytearray(db["index_header"]["size"] + db["index_entries"] * db["index_entry"]["size"])
    struct.pack_into("<ii", index, 0, reserve, 0)
    ef = {f["name"]: f["offset"] for f in db["index_entry"]["fields"]}
    for k, (fname, tid, count, offset, fmt) in enumerate(entries):
        at = db["index_header"]["size"] + k * db["index_entry"]["size"]
        index[at:at + len(fname)] = fname.encode()
        struct.pack_into("<i", index, at + ef["table_id"], tid)
        struct.pack_into("<i", index, at + ef["count"], count)
        struct.pack_into("<i", index, at + ef["offset"], offset)
        struct.pack_into("<i", index, at + ef["format"], fmt)
    with open(os.path.join(folder, db["index_file"]), "wb") as f:
        f.write(index)


def run(app, *args):
    r = subprocess.run([app, *args], capture_output=True)
    return r.returncode, r.stdout.decode("utf-8", "replace"), r.stderr.decode("utf-8", "replace")


def fields(out):
    """{(table, row): {field: value}} of a tsv dump."""
    got, key = {}, None
    for line in out.splitlines():
        if line.startswith("# "):
            t, r = line[2:].split(" ")
            key = (t, int(r))
            got[key] = {}
        elif line:
            f, _, v = line.partition("\t")
            got[key][f] = v
    return got


def main(argv):
    if len(argv) != 3:
        print(__doc__)
        return 2
    app, schema_path = argv[1], argv[2]
    schema = json.load(open(schema_path))
    work = tempfile.mkdtemp(prefix="bosman-cli-test-")
    try:
        tests(app, schema_path, schema, work)
    finally:
        shutil.rmtree(work, ignore_errors=True)
    print("PASS" if not failures else f"FAIL: {len(failures)} checks")
    return 0 if not failures else 1


def write(path, data):
    with open(path, "wb") as f:
        f.write(data)
    return path


def tests(app, schema_path, schema, work):
    parts = save_parts(schema)
    tmp = [("Friendly.tmp", b"abc"), ("Cup_7.tmp", bytes(300))]
    stored = write(os.path.join(work, "stored.sav"), container(parts + [("fixtures.parts", merged(tmp))], 3))
    packed = write(os.path.join(work, "packed.sav"), container(parts + [("fixtures.parts", merged(tmp))], 4))
    dumps = ["--dump", "club", "1", "--dump", "club", "2", "--dump", "club", "3", "--dump", "staff", "1",
             "--dump", "club_comp", "3", "--dump", "finance", "1", "--dump", "finance", "2", "--dump", "finance", "4"]

    # Stored and compressed saves give the same dump, with the values put in the save.
    c1, o1, e1 = run(app, "--schema", schema_path, "--save", stored, "--format", "tsv", *dumps)
    c2, o2, e2 = run(app, "--schema", schema_path, "--save", packed, "--format", "tsv", *dumps)
    check("stored save dumps", c1 == 0, e1)
    check("compressed save dumps", c2 == 0, e2)
    check("stored and compressed dumps are equal", o1 == o2, o1[:300] + " / " + o2[:300])
    got = fields(o2)
    club1, club2, staff1 = got.get(("club", 1), {}), got.get(("club", 2), {}), got.get(("staff", 1), {})
    check("text in windows-1252 with escapes", club1.get("name") == "Café™€\\tB\\r\\n\\\\", club1.get("name"))
    check("text with no 0 byte fills its field", club2.get("short_name") == "X" * 26, club2.get("short_name"))
    check("link to a row", club1.get("nation") == "2", club1.get("nation"))
    check("link -1 is none", club1.get("division") == "none", club1.get("division"))
    check("link past the target's rows", club1.get("stadium") == "out:99", club1.get("stadium"))
    check("link one past the last row", club1.get("stadium_06e") == f"out:{ROWS}", club1.get("stadium_06e"))
    check("id", club1.get("id") == "1", club1.get("id"))
    check("second part follows the first", got.get(("club", 3), {}).get("name") == "club 3",
          got.get(("club", 3)))
    check("nation comps after the club comps", got.get(("club_comp", 3), {}).get("name") == "club_comp 3",
          got.get(("club_comp", 3)))
    check("date", staff1.get("born") == "1984-02-01", staff1.get("born"))
    check("29 February in a leap year", staff1.get("contract_end") == "2008-02-29", staff1.get("contract_end"))
    check("a day the year does not have", staff1.get("d29") == "day=400 year=2001", staff1.get("d29"))
    check("all-0 date is none", staff1.get("d31") == "none", staff1.get("d31"))
    check("link past the rows of a save table", staff1.get("prefs") == "out:7", staff1.get("prefs"))
    check("u8 field of count 20", club1.get("unknown_230") == " ".join(["0"] * 20), club1.get("unknown_230"))

    # The text form names the target of a link.
    c, o, e = run(app, "--schema", schema_path, "--save", packed, "--dump", "staff", "1")
    check("text form shows names of links", c == 0 and "first_name 1" in o and "second_name 2" in o, o[:600] + e)
    c, o, e = run(app, "--schema", schema_path, "--save", packed, "--dump", "club", "1")
    check("text form shows the target table", c == 0 and "nation 2" in o and "(nation 2)" in o, o[:600] + e)

    # The parts list holds the files of a merged part.
    c, o, e = run(app, "--schema", schema_path, "--save", packed, "--parts")
    check("parts list", c == 0 and "club.dat" in o and "Cup_7.tmp" in o and "fixtures.parts" in o, o[-600:] + e)
    c, o, e = run(app, "--schema", schema_path, "--save", packed, "--parts", "--format", "tsv")
    check("parts list gives the files of a merged part with their sizes",
          c == 0 and "Cup_7.tmp\t300\tfixtures.parts\n" in o and "Friendly.tmp\t3\tfixtures.parts\n" in o, o[-300:] + e)
    c, o, e = run(app, "--schema", schema_path, "--save", packed, "--tables")
    check("tables list", c == 0 and any(l.split() [:2] == ["club", str(2 * ROWS)] for l in o.splitlines()),
          o[:800] + e)

    # A game folder without schema.json (user story 17).
    old = os.path.join(work, "game-0.8.2")
    os.makedirs(old)
    c, o, e = run(app, "--schema", old, "--save", packed, "--tables")
    check("game folder with no schema.json is refused", c == 1 and "no schema.json" in e
          and "Update the game to 0.8.3 or later" in e, e)
    c, o, e = run(app, "--schema", os.path.join(work, "nothing.json"), "--save", packed, "--tables")
    check("missing schema file is refused", c == 1 and "Update the game to 0.8.3 or later" in e, e)
    game = os.path.join(work, "game-0.8.3")
    os.makedirs(game)
    shutil.copyfile(schema_path, os.path.join(game, "schema.json"))
    c, o, e = run(app, "--schema", game, "--save", packed, "--format", "tsv", *dumps)
    check("game folder with schema.json", c == 0 and o == o2, e)

    # A newer schema version (user story 18).
    v2 = dict(schema, schema_version=2)
    p = write(os.path.join(work, "v2.json"), json.dumps(v2).encode())
    c, o, e = run(app, "--schema", p, "--save", packed, "--tables")
    check("schema version 2 is refused", c == 1 and "schema version 2" in e and "reads schema version 1" in e
          and "github.com/maxevans60/bosman-editor/releases" in e, e)
    v2["editor_version"] = "0.3.0"
    p = write(os.path.join(work, "v2b.json"), json.dumps(v2).encode())
    c, o, e = run(app, "--schema", p, "--save", packed, "--tables")
    check("schema version 2 names the app version", c == 1 and "Bosman Editor 0.3.0 or later" in e, e)
    p = write(os.path.join(work, "v0.json"), json.dumps(dict(schema, schema_version=0)).encode())
    c, o, e = run(app, "--schema", p, "--save", packed, "--tables")
    check("schema version 0 is refused", c == 1 and "schema" in e, e)
    p = write(os.path.join(work, "bad.json"), b'{"schema_version": 1, "records": [')
    c, o, e = run(app, "--schema", p, "--save", packed, "--tables")
    check("broken schema file is refused", c == 1 and "line 1" in e, e)

    # A save version the app does not know.
    p = write(os.path.join(work, "v5.sav"), container(parts, 5))
    c, o, e = run(app, "--schema", schema_path, "--save", p, "--tables")
    check("save container version 5 is refused", c == 1 and "container version 5" in e
          and "lists container versions 1, 3, 2, 4" in e and "github.com/maxevans60/bosman-editor/releases" in e, e)
    p = write(os.path.join(work, "short.sav"), b"\4\0\0\0hello")
    c, o, e = run(app, "--schema", schema_path, "--save", p, "--tables")
    check("short file is refused", c == 1 and "not a saved game" in e, e)

    # A save that does not fit the schema.
    # A part that a later game release adds (growth of schema version 1): a save without it opens, and the table
    # holds the rows of the parts before it.
    p = write(os.path.join(work, "nonat.sav"), container([m for m in parts if m[0] != "nat_club.dat"]))
    c, o, e = run(app, "--schema", schema_path, "--save", p, "--tables", "--format", "tsv")
    check("save without a later part opens", c == 0 and f"club\t{ROWS}\tclub\tclub.dat nat_club.dat (this save has "
          "no nat_club.dat)\n" in o, o[:400] + e)
    c, o, e = run(app, "--schema", schema_path, "--save", p, "--dump", "club", str(ROWS))
    check("a row of the missing part names the part", c == 1 and "has no part nat_club.dat" in e, e)
    ghost = json.loads(json.dumps(schema))
    ghost["tables"]["club"]["save"]["parts"] = ["club.dat", "ghost.dat", "nat_club.dat"]
    g = write(os.path.join(work, "ghost.json"), json.dumps(ghost).encode())
    c, o, e = run(app, "--schema", g, "--save", packed, "--tables")
    check("a part missing before a part the save holds is refused", c == 1 and "has the part nat_club.dat but not "
          "ghost.dat" in e, e)
    p = write(os.path.join(work, "noprefs.sav"), container([m for m in parts if m[0] != "Preferences.dat"]))
    c, o, e = run(app, "--schema", schema_path, "--save", p, "--tables", "--format", "tsv",
                  "--dump", "staff", "1")
    check("save without a later table's part opens with no rows", c == 0 and "\npreferences\t0\t" in o
          and "prefs\tout:7" in o, o[-600:] + e)
    odd = [(n, d + b"\0" if n == "city.dat" else d) for n, d in parts]
    p = write(os.path.join(work, "odd.sav"), container(odd))
    c, o, e = run(app, "--schema", schema_path, "--save", p, "--tables")
    check("part that is not whole records is refused", c == 1 and "city.dat" in e, e)
    blob = bytearray(container(parts, 4))
    last = struct.unpack_from("<I", blob, 12 + (len(parts) - 1) * 268)[0]
    p = write(os.path.join(work, "cut.sav"), bytes(blob[:last + 3]))
    c, o, e = run(app, "--schema", schema_path, "--save", p, "--dump", "city", "0")
    check("compressed part that ends early is refused", c == 1 and "ends early" in e, e)
    bad = bytearray(blob)
    struct.pack_into("<I", bad, 12, len(bad) + 10)
    p = write(os.path.join(work, "offset.sav"), bytes(bad))
    c, o, e = run(app, "--schema", schema_path, "--save", p, "--tables")
    check("part offset past the end is refused", c == 1 and "past the end" in e, e)
    p = write(os.path.join(work, "badmerge.sav"), container(parts + [("x.parts", b"BEPARTS1\x05\0\0\0")]))
    c, o, e = run(app, "--schema", schema_path, "--save", p, "--parts")
    check("broken merged part is refused", c == 1 and "x.parts" in e, e)

    # Rows and tables that do not exist.
    c, o, e = run(app, "--schema", schema_path, "--save", packed, "--dump", "club", str(2 * ROWS))
    check("row past the end", c == 1 and "has 6 rows" in e, e)
    c, o, e = run(app, "--schema", schema_path, "--save", packed, "--dump", "player", "-1")
    check("negative row", c == 1, e)
    c, o, e = run(app, "--schema", schema_path, "--save", packed, "--dump", "boots", "0")
    check("unknown table", c == 1 and "boots" in e, e)
    noprefs = json.loads(json.dumps(schema))
    del noprefs["tables"]["preferences"]["save"]
    p = write(os.path.join(work, "noprefs.json"), json.dumps(noprefs).encode())
    c, o, e = run(app, "--schema", p, "--save", packed, "--dump", "preferences", "0")
    check("table with no records in a save", c == 1 and "preferences" in e, e)
    c, o, e = run(app, "--schema", p, "--save", packed, "--format", "tsv", "--dump", "staff", "1")
    check("link to a table with no records prints as it is", c == 0 and "prefs\t7\n" in o, o[-300:] + e)

    # s64, f32 and old bytes (finance: a national team's row holds values only in fields_set).
    fin1, fin2, fin4 = (got.get(("finance", r), {}) for r in (1, 2, 4))
    check("s64", fin4.get("balance") == "-5000000000", fin4.get("balance"))
    check("f32", fin4.get("season_ticket_ratio") == "0.5", fin4.get("season_ticket_ratio"))
    check("old bytes: fields_set hold values", fin1.get("balance") == "-5000000000"
          and fin1.get("weekly_wage_bill") == "1234" and fin1.get("club") == "4", fin1)
    check("old bytes: other fields print old", fin1.get("season_ticket_ratio") == "old", fin1)
    check("old bytes: the last club of club.dat is not old", fin2.get("season_ticket_ratio") == "0.5", fin2)

    # A schema of version 1 from a later game release: keys this app does not know, at every level the growth rule
    # lets grow, are ignored, and the dumps stay the same.
    grown = json.loads(json.dumps(schema))
    grown["new_top_key"] = {"anything": [1, 2]}
    grown["save"]["new_save_key"] = "x"
    grown["save"].setdefault("sectioned_parts", {})["future.dat"] = {"note": "n", "sections": [], "later": 1}
    grown["types"]["money"] = {"size": 8, "note": "a later type"}
    grown["records"]["future"] = {"size": 12, "note": "n", "later_key": True,
                                 "fields": [{"name": "id", "offset": 0, "size": 4, "type": "s32", "count": 1},
                                            {"name": "cash", "offset": 4, "size": 8, "type": "money", "count": 1}]}
    grown["tables"]["future"] = {"note": "a table whose layout is known later",
                                 "save": {"record": "future", "parts": ["future.dat"], "later_key": 3}}
    grown["tables"]["notyet"] = {"note": "a table with no known layout"}
    grown["tables"]["club"]["save"]["parts"].append("later_club.dat")
    grown["database"]["new_db_key"] = 7
    p = write(os.path.join(work, "grown.json"), json.dumps(grown).encode())
    c, o, e = run(app, "--schema", p, "--save", packed, "--format", "tsv", *dumps)
    check("schema with later keys: the same dumps", c == 0 and o == o2, e)
    c, o, e = run(app, "--schema", p, "--save", packed, "--tables", "--format", "tsv")
    check("schema with later keys: the later parts are missing from the save", c == 0
          and "\nfuture\t0\tfuture\tfuture.dat (this save has no future.dat)\n" in o
          and "(this save has no later_club.dat)" in o, o[-500:] + e)
    args = ["--search", "team", "--columns", "row,name,nation,reputation,stadium", "--format", "tsv"]
    c, o, e = run(app, "--schema", p, "--save", packed, *args)
    c0, o0, e0 = run(app, "--schema", schema_path, "--save", packed, *args)
    check("schema with later keys: the same search", c == 0 and c0 == 0 and o == o0 and o.count("\n") > 1, o + e)

    # A field type that a later schema adds within version 1 prints as bytes.
    v1b = json.loads(json.dumps(schema))
    v1b["records"]["club"]["fields"][2]["type"] = "money"
    p = write(os.path.join(work, "newtype.json"), json.dumps(v1b).encode())
    c, o, e = run(app, "--schema", p, "--save", packed, "--format", "tsv", "--dump", "club", "0")
    check("unknown field type prints as hex", c == 0 and "unknown_037\t00" in o, o[:300] + e)

    # Hostile files (review of 9 December): a field count whose size overflows, a part that claims more bytes than
    # its code gives, a folder given as a save.
    for kind, count in (("date", 536870913), ("s32", 1073741825), ("f64", 536870913)):
        bad = json.loads(json.dumps(schema))
        f = bad["records"]["club"]["fields"][2]
        f["type"], f["size"], f["count"] = kind, {"date": 8, "s32": 4, "f64": 8}[kind], count
        p = write(os.path.join(work, f"overflow-{kind}.json"), json.dumps(bad).encode())
        c, o, e = run(app, "--schema", p, "--save", packed, "--dump", "club", "0")
        check(f"{kind} field of count {count} is refused", c == 1 and "unknown_037" in e, e)
    big = bytearray(container(parts, 4))
    struct.pack_into("<I", big, 12 + 4, 0xFFFFFFF0)      # first part: size 0xfffffff0
    p = write(os.path.join(work, "big.sav"), bytes(big))
    c, o, e = run(app, "--schema", schema_path, "--save", p, "--tables")
    check("part size past its code is refused at open", c == 1 and "ends early" in e, e)
    stored_big = bytearray(container(parts, 3))
    struct.pack_into("<I", stored_big, 12 + 4, 0xFFFFFFF0)
    p = write(os.path.join(work, "big3.sav"), bytes(stored_big))
    c, o, e = run(app, "--schema", schema_path, "--save", p, "--tables")
    check("stored part size past the file is refused at open", c == 1 and "ends early" in e, e)
    c, o, e = run(app, "--schema", schema_path, "--save", work, "--tables")
    check("folder given as a save", c == 1 and "folder" in e, e)
    c, o, e = run(app, "--schema", game + os.sep, "--save", packed, "--tables")
    check("game folder with a slash at its end", c == 0, e)

    # Paths outside ASCII (on Windows they need the wide calls).
    uni = os.path.join(work, "Jos\u00e9 \u00d8degaard \u65e5\u672c")
    os.makedirs(uni)
    shutil.copyfile(schema_path, os.path.join(uni, "schema.json"))
    shutil.copyfile(packed, os.path.join(uni, "Bol\u00edvar.sav"))
    c, o, e = run(app, "--schema", uni, "--save", os.path.join(uni, "Bol\u00edvar.sav"), "--format", "tsv", *dumps)
    check("paths outside ASCII", c == 0 and o == o2, e)

    # Databases.
    data = os.path.join(work, "Data")
    database(schema, data, reserve=1)
    c, o, e = run(app, "--schema", schema_path, "--database", data, "--format", "tsv", "--dump", "club", "2",
                  "--dump", "club_comp", "3", "--dump", "club_comp", "4", "--dump", "non_player", "1",
                  "--dump", "staff", "1", "--tables")
    got = fields(o.split("\ntable\t")[0])
    check("database dumps", c == 0, e)
    check("database: second table id follows the first", got.get(("club", 2), {}).get("name") == "club 2",
          got.get(("club", 2)))
    check("database: nation comps after club comps", got.get(("club_comp", 3), {}).get("name") == "club_comp 3",
          got.get(("club_comp", 3)))
    check("database: reserve nation comp row", got.get(("club_comp", 4), {}).get("id") == "4",
          got.get(("club_comp", 4)))
    check("database: entry at an offset in a shared file", got.get(("non_player", 1), {}).get("id") == "1",
          got.get(("non_player", 1)))
    check("database: staff in the file form", "preferences_clubs" in got.get(("staff", 1), {}),
          got.get(("staff", 1)))
    c, o, e = run(app, "--schema", schema_path, "--database", os.path.join(work, "nowhere"), "--tables")
    check("missing database folder", c == 1 and "index.dat" in e, e)
    db2 = os.path.join(work, "Data2")
    database(schema, db2)
    idx = bytearray(open(os.path.join(db2, "index.dat"), "rb").read())
    struct.pack_into("<i", idx, 8 + 51, 99)    # first entry: table id 99
    write(os.path.join(db2, "index.dat"), bytes(idx))
    c, o, e = run(app, "--schema", schema_path, "--database", db2, "--tables")
    check("database table id the schema does not know", c == 1 and "table id 99" in e, e)
    db3 = os.path.join(work, "Data3")
    database(schema, db3)
    os.remove(os.path.join(db3, "t2.dat"))
    c, o, e = run(app, "--schema", schema_path, "--database", db3, "--tables")
    check("database file missing", c == 1 and "t2.dat" in e, e)

    # A table id that a later release adds to a table (growth): this Data folder does not hold it.
    grown_db = json.loads(json.dumps(grown))
    grown_db["tables"]["club"]["database"]["table_ids"].append(40)
    grown_db["database"]["table_ids"].append({"table_id": 40, "table": "club", "record": "club", "formats": [1]})
    p = write(os.path.join(work, "grown-db.json"), json.dumps(grown_db).encode())
    db_args = ["--format", "tsv", "--dump", "club", "2", "--dump", "nation", "1", "--search", "team",
               "--columns", "row,name"]
    c, o, e = run(app, "--schema", p, "--database", data, *db_args)
    c0, o0, e0 = run(app, "--schema", schema_path, "--database", data, *db_args)
    check("schema with later keys: the same database dumps and search", c == 0 and c0 == 0 and o == o0, o[-400:] + e)
    c, o, e = run(app, "--schema", p, "--database", data, "--tables", "--format", "tsv")
    check("schema with later keys: a later table id the folder lacks", c == 0
          and "club\t4\tclub\ttable id 0, table id 1, table id 40\n" in o, o[:300] + e)
    search_tests(app, schema_path, schema, work, parts, data)

    # Usage.
    c, o, e = run(app, "--schema", schema_path, "--dump", "club", "0")
    check("dump without a save or database", c == 2, e)
    c, o, e = run(app, "--schema", schema_path, "--save", packed, "--database", data, "--tables")
    check("save and database together", c == 2, e)
    c, o, e = run(app, "--version")
    check("version", c == 0 and o.startswith("Bosman Editor "), o + e)
    c, o, e = run(app, "--schema", schema_path)
    check("schema alone", c == 0 and "schema version 1" in o, o + e)


def rows_of(out):
    """The rows of a search printed with --columns row --format tsv."""
    lines = out.splitlines()
    return [int(x) for x in lines[1:]] if lines and lines[0] == "row" else None


def search_save(schema, parts):
    """The made-up save with three players and a staff member, for the search checks."""
    by = {n: bytearray(d) for n, d in parts}
    staff, player, np_, club = (schema["records"][k] for k in ("staff", "player", "non_player", "club"))
    S, P = staff["size"], player["size"]
    for r, (pl, nonp, age, nation) in enumerate(((0, -1, 25, 1), (1, -1, 31, 2), (2, 0, 52, 1))):
        put(staff, by["staff.dat"], r * S, "player", pl)
        put(staff, by["staff.dat"], r * S, "non_player", nonp)
        put(staff, by["staff.dat"], r * S, "age", age)
        put(staff, by["staff.dat"], r * S, "nation", nation)
        put(staff, by["staff.dat"], r * S, "club", r % 2)
        put(staff, by["staff.dat"], r * S, "second_name", r)
        put(staff, by["staff.dat"], r * S, "wage", 1000 * (r + 1))
    put(staff, by["staff.dat"], 0, "born", (31, 1984, 1))
    # Player 0: outfield, ability 150. Player 1: goalkeeper (rating 20), ability 150. Player 2: ability 200 and 0.
    for r, (ca, keeper, finishing, handling, passing) in enumerate(((150, 1, -10, 0, 127), (150, 20, -10, 0, -128),
                                                                    (200, 15, 127, 0, -128))):
        put(player, by["player.dat"], r * P, "current_ability", ca)
        put(player, by["player.dat"], r * P, "goalkeeper", keeper)
        for name, raw in (("finishing", finishing), ("handling", handling), ("passing", passing)):
            struct.pack_into("<b", by["player.dat"], r * P + next(f for f in player["fields"] if f["name"] == name)
                             ["offset"], raw)
        put(player, by["player.dat"], r * P, "pace", 7 + r)
    put(player, by["player.dat"], 2 * P, "current_ability", 0)
    put(np_, by["nonplayer.dat"], 0, "current_ability", 140)
    put(club, by["club.dat"], 0, "name", 'Ünited, "A"')
    put(club, by["club.dat"], 0, "reputation", 9000)
    put(club, by["club.dat"], club["size"], "reputation", 500)
    put(club, by["club.dat"], club["size"], "name", "=SUM(A1)")
    return [(n, bytes(by[n])) for n, _ in parts]


def search_tests(app, schema_path, schema, work, parts, data):
    sv = write(os.path.join(work, "search.sav"), container(search_save(schema, parts), 4))
    base = ["--schema", schema_path, "--save", sv]

    # Ratings of attributes that a save holds relative to the current ability (schema "ratings").
    c, o, e = run(app, *base, "--search", "player", "--columns", "row,finishing,handling,passing,pace,current_ability",
                  "--format", "tsv")
    want = ("row\tfinishing\thandling\tpassing\tpace\tcurrent_ability\n"
            "0\t15\t7\t20\t7\t150\n"      # outfield: finishing full ability; handling scaled (keeper below 15)
            "1\t6\t16\t2\t8\t150\n"       # keeper 20: finishing scaled; handling full; passing -128 gives 2.8
            "2\t20\t7\t1\t9\t0\n")        # ability 0; keeper 15: handling full; passing -128 clamps to 1
    check("search: ratings in a save", c == 0 and o == want, repr(o) + e)
    c, o, e = run(app, *base, "--search", "player", "--where", "finishing>=15", "--columns", "row", "--format", "tsv")
    check("search: filter on a rating", c == 0 and rows_of(o) == [0, 2], o + e)

    # Kinds: players have a player row, staff a non-player row, teams a name.
    c, o, e = run(app, *base, "--search", "staff", "--columns", "row,current_ability", "--format", "tsv")
    check("search: staff", c == 0 and o == "row\tcurrent_ability\n2\t140\n", repr(o) + e)
    c, o, e = run(app, *base, "--search", "team", "--where", "name~united", "--columns", "row,name,reputation",
                  "--format", "csv")
    check("search: team, accent folded, CSV quotes", c == 0 and o == '\ufeffrow,name,reputation\r\n'
          '0,"Ünited, ""A""",9000\r\n', repr(o) + e)

    # Filters.
    for where, rows in ((["age>30"], [1, 2]), (["age=25"], [0]), (["age!=25"], [1, 2]), (["age<=25"], [0]),
                        (["nation=nation 1"], [0, 2]), (["nation=NATION 2|nation 1"], [0, 1, 2]),
                        (["club.reputation>=9000"], [0, 2]), (["born>=1984-01-01"], [0, 1]), (["born<1984-01-01"], []),
                        (["nation2!=x"], [0, 1, 2]), (["nation2=x"], []), (["name~second_name 1"], [1]),
                        (["wage>=2000", "age<40"], [1])):
        args = [x for w in where for x in ("--where", w)]
        c, o, e = run(app, *base, "--search", "player", *args, "--columns", "row", "--format", "tsv")
        check(f"search: filter {where}", c == 0 and rows_of(o) == rows, o + e)

    # Sort and limit.
    for sort, rows in (("age", [0, 1, 2]), ("-age", [2, 1, 0]), ("-current_ability,row", [0, 1, 2]),
                       ("-current_ability,-row", [1, 0, 2]), ("nation2,-age", [2, 1, 0])):
        c, o, e = run(app, *base, "--search", "player", "--sort", sort, "--columns", "row", "--format", "tsv")
        check(f"search: sort {sort}", c == 0 and rows_of(o) == rows, o + e)
    c, o, e = run(app, *base, "--search", "player", "--sort", "-age", "--limit", "1")
    check("search: limit and count line", c == 0 and "3 found of 3 player rows, 1 shown" in o, o + e)

    # Columns.
    c, o, e = run(app, *base, "--search", "player", "--list-columns", "--format", "tsv")
    check("search: list of columns", c == 0 and "finishing\trating\n" in o and "pace\tu8\n" in o
          and "player.id" not in o and "unknown_04" not in o and "club\tlink\n" in o, o[:400] + e)
    c, o, e = run(app, *base, "--search", "player", "--columns", "+determination", "--format", "tsv", "--limit", "0")
    check("search: + adds to the default columns", c == 0 and o.startswith("row\tname\tage\t")
          and o.rstrip().endswith("\tdetermination"), o + e)

    # Compare.
    c, o, e = run(app, *base, "--search", "player", "--compare", "0", "1", "--columns", "age,finishing,nation",
                  "--format", "tsv")
    check("search: compare", c == 0 and o.splitlines()[1:] == ["age\t25\t31\t+6", "finishing\t15\t6\t-9",
                                                               "nation\tnation 1\tnation 2\t"], o + e)
    c, o, e = run(app, *base, "--search", "player", "--compare", "0", "5")
    check("search: compare a row that is not a player", c == 2 and "not a player" in e, e)
    cmp_csv = os.path.join(work, "compare.csv")
    c, o, e = run(app, *base, "--search", "player", "--compare", "0", "5", "--csv", cmp_csv)
    check("search: a wrong compare row writes no CSV", c == 2 and not os.path.exists(cmp_csv), e)

    # CSV file.
    out = os.path.join(work, "Résultat.csv")
    c, o, e = run(app, *base, "--search", "player", "--columns", "row,name", "--csv", out)
    raw = open(out, "rb").read() if os.path.exists(out) else b""
    check("search: CSV file", c == 0 and raw.startswith(b"\xef\xbb\xbfrow,name\r\n0,") and raw.count(b"\r\n") == 4
          and "3 rows written to" in o, repr(raw[:80]) + o + e)
    before = open(sv, "rb").read()
    c, o, e = run(app, *base, "--search", "player", "--csv", sv)
    check("search: CSV over the save is refused", c == 2 and "ends in .csv" in e
          and open(sv, "rb").read() == before, e)
    plain = write(os.path.join(work, "game"), open(sv, "rb").read())   # a save with no extension (review)
    c, o, e = run(app, "--schema", schema_path, "--save", plain, "--search", "team", "--csv",
                  os.path.join(work, ".", "game"))
    check("search: CSV name with no .csv is refused", c == 2 and open(plain, "rb").read() == before, e)
    link = os.path.join(work, "link.csv")
    if hasattr(os, "symlink") and os.name != "nt":
        os.symlink(sv, link)
        c, o, e = run(app, *base, "--search", "team", "--csv", link)
        check("search: CSV through a link to the save is refused", c == 2 and open(sv, "rb").read() == before, e)
    hard = os.path.join(work, "hard.csv")
    os.link(sv, hard)
    c, o, e = run(app, *base, "--search", "team", "--csv", hard)
    check("search: CSV through a hard link to the save is refused", c == 2 and open(sv, "rb").read() == before, e)
    c, o, e = run(app, *base, "--search", "team", "--where", "reputation=500", "--columns", "name,reputation",
                  "--format", "csv")
    check("search: a formula text gets a quote mark", c == 0 and "\r\n'=SUM(A1),500\r\n" in o, repr(o) + e)
    c, o, e = run(app, *base, "--search", "player", "--compare", "0", "1", "--columns", "age", "--format", "csv")
    check("search: a negative number in a CSV stays a number", c == 0 and o.endswith("age,25,31,+6\r\n"), repr(o))
    c, o, e = run(app, *base, "--search", "player", "--csv", os.path.join(work, "no folder", "x.csv"))
    check("search: CSV in a missing folder", c == 1 and "cannot be written" in e, e)

    # Mistakes.
    for args, text in ((["--where", "agee>3"], "has no field agee"), (["--where", "age~3"], "is a number"),
                       (["--where", "age>x"], "is a number"), (["--where", "age"], "not a column"),
                       (["--where", "club.name.x=1"], "not a link"), (["--columns", "row,bogus"], "no field bogus"),
                       (["--sort", "bogus"], "no field bogus"), (["--sort", "age,-age"], "twice")):
        c, o, e = run(app, *base, "--search", "player", *args)
        check(f"search: mistake {args}", c == 2 and text in e, e)
    c, o, e = run(app, *base, "--where", "age>3")
    check("search: --where needs --search", c == 2 and "need --search" in e, e)
    c, o, e = run(app, *base, "--search", "coach")
    check("search: unknown kind", c == 2 and "player, staff or team" in e, e)

    # A schema whose ratings name a field the record does not have is refused.
    bad = json.loads(json.dumps(schema))
    bad["tables"]["player"]["save"]["ratings"]["fields"][0]["name"] = "kicking"
    p = write(os.path.join(work, "badratings.json"), json.dumps(bad).encode())
    c, o, e = run(app, "--schema", p, "--save", sv, "--search", "player")
    check("search: schema with a bad rating is refused", c == 1 and "rating" in e, e)
    bad = json.loads(json.dumps(schema))
    bad["tables"]["player"]["save"]["ratings"]["fields"][1]["scaled_when"] = {"above": 3}
    p = write(os.path.join(work, "badratings2.json"), json.dumps(bad).encode())
    c, o, e = run(app, "--schema", p, "--save", sv, "--search", "player")
    check("search: schema with an unknown scaled_when is refused", c == 1 and "scaled_when" in e, e)

    # A database: its attribute bytes are the ratings themselves.
    c, o, e = run(app, "--schema", schema_path, "--database", data, "--search", "player", "--list-columns",
                  "--format", "tsv")
    check("search: database columns have no ratings", c == 0 and "finishing\tu8\n" in o, o[:300] + e)
    c, o, e = run(app, "--schema", schema_path, "--database", data, "--search", "player", "--format", "tsv",
                  "--limit", "0")
    check("search: a database shows born in place of age", c == 0 and o.startswith("row\tname\tborn\tnation\t"),
          o + e)
    c, o, e = run(app, "--schema", schema_path, "--database", data, "--search", "team", "--columns", "row,name",
                  "--format", "tsv")
    check("search: teams of a database", c == 0 and o == "row\tname\n0\tclub 0\n1\tclub 1\n2\tclub 2\n3\tclub 3\n",
          repr(o) + e)


if __name__ == "__main__":
    sys.exit(main(sys.argv))
