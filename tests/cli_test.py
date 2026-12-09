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
               "f64": "<d"}[f["type"]]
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
    put(staff, by["staff.dat"], staff["size"], "prefs", 7)     # preferences has no records in a save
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
             "--dump", "club_comp", "3"]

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
    check("link to a table with no records prints as it is", staff1.get("prefs") == "7", staff1.get("prefs"))
    check("u8 field of count 8", staff1.get("unknown_56") == "0 0 0 0 0 0 0 0", staff1.get("unknown_56"))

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
    p = write(os.path.join(work, "noclub.sav"), container([m for m in parts if m[0] != "club.dat"]))
    c, o, e = run(app, "--schema", schema_path, "--save", p, "--tables")
    check("save with a missing part is refused", c == 1 and "has no part club.dat" in e, e)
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
    c, o, e = run(app, "--schema", schema_path, "--save", packed, "--dump", "preferences", "0")
    check("table with no rows in a save", c == 1 and "preferences" in e, e)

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

    # Usage.
    c, o, e = run(app, "--schema", schema_path, "--dump", "club", "0")
    check("dump without a save or database", c == 2, e)
    c, o, e = run(app, "--schema", schema_path, "--save", packed, "--database", data, "--tables")
    check("save and database together", c == 2, e)
    c, o, e = run(app, "--version")
    check("version", c == 0 and o.startswith("Bosman Editor "), o + e)
    c, o, e = run(app, "--schema", schema_path)
    check("schema alone", c == 0 and "schema version 1" in o, o + e)


if __name__ == "__main__":
    sys.exit(main(sys.argv))
