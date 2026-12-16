#!/usr/bin/env python3
"""Tests of person names in a database on the command line (--database with --set staff <row> first_name=...,
second_name=... and common_name=..., full editor spec slice 5) with a small made-up database.

Usage:
    python3 tests/names_test.py <bosman-editor-cli> <schema.json of game 0.8.4>

The database comes from the builder of cli_test.py. The test gives it name tables with runs of rows by nation (the
game indexes the names of each nation as one run, database_build_nation_name_index 0x539750) and four people. Then:
    - a name that the nation holds is reused: the person links to its row, the old row's count goes down by one and
      the new row's count up by one, and no file changes size
    - a new name goes in right after the last row of the person's nation, with the nation and the count 1. Every
      later row moves up one: its own id and every link to it in every file, and the index count grows by one
    - a nation with no rows in the table gets its new row after the last row of a nation; a person with no nation
      gets it at the end
    - an empty first or common name links to the table's first blank row; a person keeps a second or a common name
    - text the game cannot hold is refused (more than 50 bytes, a character outside windows-1252, a control
      character, a space at either end), and so is a name in a save
    - several changes in one run, --check (writes nothing), and the database itself never changes
    - the whole database check finds no fault in the new folder
The script reads every folder with its own reader of index.dat. Exit code 0 when every check passes.
"""
import json
import os
import shutil
import struct
import sys
import tempfile

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import cli_test as ct  # noqa: E402
import database_check_test as dct  # noqa: E402

check = ct.check
run = dct.run
TABLES = {"first_name": 13, "second_name": 14, "common_name": 15}

# (text, nation) rows of each name table. Nation -2 is the blank row of the game's data (no nation).
NAMES = {
    "first_name": [("", -2), ("Anna", 0), ("Bert", 0), ("Carl", 1), ("Dora", 1)],
    "second_name": [("Alpha", 0), ("Beta", 0), ("", 1), ("Gamma", 1)],
    "common_name": [("", -2), ("Zico", 1)],
}
# Bert has the highest count the app writes. Gamma has the count 1 and three users (two people and an official).
COUNTS = {"first_name": [9, 1, 100, 2, 1], "second_name": [1, 1, 0, 1], "common_name": [7, 1]}
# Staff rows: nation, first, second, common.
PEOPLE = [(0, 1, 0, 0), (1, 3, 3, 1), (1, 4, 3, 0), (-1, 2, 1, 0)]


class Names(dct.Db):
    def rows(self, table):
        """[(text, id, nation, count)] of a name table."""
        rec = self.schema["records"]["name"]
        _, fname, _, count, offset, _ = self.entry(TABLES[table])
        data = self.files[fname]
        out = []
        for r in range(count):
            at = offset + r * rec["size"]
            text = bytes(data[at:at + 51]).split(b"\0")[0].decode("cp1252")
            out.append((text, struct.unpack_from("<i", data, at + 51)[0], struct.unpack_from("<i", data, at + 55)[0],
                        data[at + 59]))
        return out

    def person(self, row):
        """(first, second, common) texts of a staff row."""
        out = []
        for table in TABLES:
            link = self.get("staff", row, table, record="staff_file")
            rows = self.rows(table)
            out.append(rows[link][0] if 0 <= link < len(rows) else None)
        return tuple(out)


def make(schema, folder):
    """The made-up database with the name tables and people above: two nations, staff rows 0 to 3."""
    ct.database(schema, folder)
    d = dct.Db(schema, folder)
    rec = schema["records"]["name"]
    for table, rows in NAMES.items():
        _, fname, _, _, _, _ = d.entry(TABLES[table])
        data = bytearray(rec["size"] * len(rows))
        for r, (text, nation) in enumerate(rows):
            at = r * rec["size"]
            ct.put(rec, data, at, "name", text)
            ct.put(rec, data, at, "id", r)
            ct.put(rec, data, at, "nation_id", nation)
            ct.put(rec, data, at, "count", COUNTS[table][r])
        d.files[fname] = data
        d.set_entry(TABLES[table], "count", len(rows))
        d.set_entry(TABLES[table], "offset", 0)
    # The colour table (table id 2) after the common names in their file: a new common name row moves it.
    _, cfile, _, _, _, _ = d.entry(TABLES["common_name"])
    _, colfile, _, _, coloff, _ = d.entry(2)
    colours = bytes(d.files[colfile])
    d.set_entry(2, "offset", len(d.files[cfile]))
    d.files[cfile] = d.files[cfile] + colours
    del d.files[colfile]
    os.remove(os.path.join(folder, colfile))
    k = d.entry(2)[0]
    index = d.files[schema["database"]["index_file"]]
    index[d.entry_at(k):d.entry_at(k) + 51] = cfile.encode() + bytes(51 - len(cfile))
    # Four staff rows in the file form.
    srec = schema["records"]["staff_file"]
    _, fname, _, _, offset, _ = d.entry(6)
    data = d.files[fname]
    one = bytes(data[offset:offset + srec["size"]])
    rows = bytearray()
    for r, (nation, first, second, common) in enumerate(PEOPLE):
        rec_bytes = bytearray(one)
        ct.put(srec, rec_bytes, 0, "id", r)
        for name, value in (("nation", nation), ("first_name", first), ("second_name", second),
                            ("common_name", common)):
            ct.put(srec, rec_bytes, 0, name, value)
        rows += rec_bytes
    d.files[fname] = data[:offset] + rows + data[offset + 2 * srec["size"]:]
    d.set_entry(6, "count", len(PEOPLE))
    # An official links to names too: Dora (first name row 4) Gamma (second name row 3).
    d.set("official", 0, "first_name", 4)
    d.set("official", 0, "second_name", 3)
    # The entries after staff in the same file move by the two added rows.
    for k2, f2, tid, _, off2, _ in d.entries():
        if tid != 6 and f2 == fname and off2 > offset:
            d.set_entry(tid, "offset", off2 + 2 * srec["size"])
    d.write()


def edit(app, schema_path, db, out, *sets, check_only=False):
    args = ["--schema", schema_path, "--database", db]
    for row, field in sets:
        args += ["--set", "staff", str(row), field]
    if check_only:
        args.append("--check")
    else:
        args += ["--out", out]
    return run(app, *args)


def tests(app, schema_path, schema, work):
    db = os.path.join(work, "Names")
    make(schema, db)
    before = dct.digest(db)
    src = Names(schema, db)
    check("made-up: people", src.person(0) == ("Anna", "Alpha", "") and src.person(1) == ("Carl", "Gamma", "Zico"),
          (src.person(0), src.person(1)))
    code, out, err = run(app, "--schema", schema_path, "--check-database", db)
    check("made-up: no fault", code == 0, out + err)

    # Reuse: Anna to Bert, both of nation 0.
    o = os.path.join(work, "reuse")
    code, out, err = edit(app, schema_path, db, o, (0, "first_name=Bert"))
    check("reuse: exit 0", code == 0, (code, out, err))
    if code == 0:
        n = Names(schema, o)
        rows = n.rows("first_name")
        check("reuse: person", n.person(0) == ("Bert", "Alpha", ""), n.person(0))
        check("reuse: same rows", [r[0] for r in rows] == [t for t, _ in NAMES["first_name"]], rows)
        check("reuse: counts (Bert stays at the cap 100)", [r[3] for r in rows] == [9, 0, 100, 2, 1], rows)
        sizes = {k: len(v) for k, v in n.files.items() if k != "bosman_edited.txt"}
        check("reuse: no file changes size", sizes == {k: len(v) for k, v in src.files.items()}, sizes)
        check("reuse: link", n.get("staff", 0, "first_name", record="staff_file") == 2)
        check("reuse: note", "Anna" in out and "Bert" in out, out)

    # New name of nation 0 goes after Bert (row 3); Carl and Dora move to 4 and 5.
    o = os.path.join(work, "insert")
    code, out, err = edit(app, schema_path, db, o, (0, "first_name=Émile"))
    check("insert: exit 0", code == 0, (code, out, err))
    if code == 0:
        n = Names(schema, o)
        rows = n.rows("first_name")
        check("insert: rows", [(r[0], r[2]) for r in rows] ==
              [("", -2), ("Anna", 0), ("Bert", 0), ("Émile", 0), ("Carl", 1), ("Dora", 1)], rows)
        check("insert: ids are rows", [r[1] for r in rows] == list(range(6)), rows)
        check("insert: counts", [r[3] for r in rows] == [9, 0, 100, 1, 2, 1], rows)
        check("insert: index count", n.entry(13)[3] == 6, n.entry(13))
        check("insert: people", [n.person(r) for r in range(4)] ==
              [("Émile", "Alpha", ""), ("Carl", "Gamma", "Zico"), ("Dora", "Gamma", ""), ("Bert", "Beta", "")],
              [n.person(r) for r in range(4)])
        check("insert: links moved", [n.get("staff", r, "first_name", record="staff_file") for r in range(4)] ==
              [3, 4, 5, 2])
        check("insert: the official's link moved", n.get("official", 0, "first_name") == 5 and
              n.rows("first_name")[5][0] == "Dora", n.get("official", 0, "first_name"))
        check("insert: windows-1252 bytes", b"\xc9mile\0" in bytes(n.files[n.entry(13)[1]]))
        code2, out2, err2 = run(app, "--schema", schema_path, "--check-database", o)
        check("insert: check finds no fault", code2 == 0, out2 + err2)
        code2, out2, err2 = run(app, "--schema", schema_path, "--database", o, "--search", "staff",
                                "--where", "name~Émile")
        check("insert: search finds him", code2 == 0 and "Émile" in out2, out2 + err2)

    # Nation 1 has no second name "Alpha" (nation 0 has): a new row after Gamma. Common name for nation 0, which has
    # no common names: after Zico, the last row of a nation. Clear Carl's common name: the first blank row.
    o = os.path.join(work, "many")
    code, out, err = edit(app, schema_path, db, o, (1, "second_name=Alpha"), (0, "common_name=Pelé"),
                          (1, "common_name="), (3, "second_name=Delta"))
    check("many: exit 0", code == 0, (code, out, err))
    if code == 0:
        n = Names(schema, o)
        second = n.rows("second_name")
        check("many: second rows", [(r[0], r[2], r[3]) for r in second] ==
              [("Alpha", 0, 1), ("Beta", 0, 0), ("", 1, 0), ("Gamma", 1, 1), ("Alpha", 1, 1), ("Delta", -1, 1)],
              second)
        _, cfile, _, _, _, _ = n.entry(TABLES["common_name"])
        _, colfile, _, ccount, coloff, _ = n.entry(2)
        crec = schema["records"]["colour"]["size"]
        check("many: the colours after the common names moved with them", colfile == cfile and
              coloff == 3 * 60 and bytes(n.files[cfile][coloff:coloff + ccount * crec]) ==
              bytes(src.files[cfile][2 * 60:2 * 60 + ccount * crec]), (colfile, coloff))
        common = n.rows("common_name")
        check("many: common rows", [(r[0], r[2], r[3]) for r in common] ==
              [("", -2, 7), ("Zico", 1, 0), ("Pelé", 0, 1)], common)
        check("many: people", [n.person(r) for r in range(4)] ==
              [("Anna", "Alpha", "Pelé"), ("Carl", "Alpha", ""), ("Dora", "Gamma", ""), ("Bert", "Delta", "")],
              [n.person(r) for r in range(4)])
        check("many: ids are rows", all(r[1] == k for t in TABLES for k, r in enumerate(n.rows(t))))
        code2, out2, err2 = run(app, "--schema", schema_path, "--check-database", o)
        check("many: check finds no fault", code2 == 0, out2 + err2)

    # A nation in two runs: the new row goes after its last run, the one the game's index keeps.
    db2 = os.path.join(work, "Runs")
    shutil.copytree(db, db2)
    d = Names(schema, db2)
    rec = schema["records"]["name"]
    _, fname, _, count, _, _ = d.entry(13)
    extra = bytearray(rec["size"])
    ct.put(rec, extra, 0, "name", "Ola")
    ct.put(rec, extra, 0, "id", count)
    ct.put(rec, extra, 0, "nation_id", 0)
    ct.put(rec, extra, 0, "count", 1)
    d.files[fname] = d.files[fname] + extra
    d.set_entry(13, "count", count + 1)
    d.write()
    o = os.path.join(work, "two-runs-out")
    code, out, err = edit(app, schema_path, db2, o, (0, "first_name=Ines"))
    check("two runs: exit 0", code == 0, (code, out, err))
    if code == 0:
        rows = Names(schema, o).rows("first_name")
        check("two runs: after the last run", [r[0] for r in rows][-2:] == ["Ola", "Ines"], rows)

    # Refusals: nothing is written.
    bad = [((0, "first_name=" + "x" * 51), "50"), ((0, "first_name=Łukasz"), "windows-1252"),
           ((0, "first_name=A\tB"), "control"), ((0, "first_name= Anna"), "space"),
           ((0, "first_name=Anna "), "space"), ((2, "second_name="), "second"), ((9, "first_name=Anna"), "row"),
           ((0, "first_name=" + "é" * 51), "50"), ((0, "first_name=\u00a0Anna"), "space"),
           ((0, 'first_name=Mc"Anna'), '"')]
    for k, (change, word) in enumerate(bad):
        o = os.path.join(work, f"bad{k}")
        code, out, err = edit(app, schema_path, db, o, change)
        check(f"refused {change[1][:20]!r}", code != 0 and not os.path.exists(o) and word in err, (code, out, err))
    o = os.path.join(work, "fifty")
    code, out, err = edit(app, schema_path, db, o, (0, "first_name=" + "y" * 50))
    check("50 bytes: written", code == 0 and Names(schema, o).person(0)[0] == "y" * 50, (code, err))
    code, out, err = run(app, "--schema", schema_path, "--database", db, "--set", "player", "0", "first_name=Anna",
                         "--out", os.path.join(work, "player"))
    check("names: a staff field only", code != 0 and "staff" in err, (code, err))

    # --check writes nothing and prints what the write would print.
    # (in a Databases folder of its own, so that the place of the default new folder is in the temp folder)
    checked = os.path.join(work, "Databases", "Names")
    shutil.copytree(db, checked)
    code, out, err = edit(app, schema_path, checked, None, (0, "first_name=Émile"), check_only=True)
    check("--check: exit 0 and note", code == 0 and "Émile" in out and os.listdir(os.path.dirname(checked)) ==
          ["Names"], (code, out, err))
    # The same name again keeps the row.
    o = os.path.join(work, "same")
    code, out, err = edit(app, schema_path, db, o, (0, "first_name=Anna"))
    if code == 0:
        n = Names(schema, o)
        check("same name: counts kept", [r[3] for r in n.rows("first_name")] == COUNTS["first_name"],
              n.rows("first_name"))
    else:
        check("same name: exit 0", False, (code, err))

    # The same field twice: only the last change is made, and no row is left for the first.
    o = os.path.join(work, "twice")
    code, out, err = edit(app, schema_path, db, o, (0, "first_name=Qwrt"), (0, "first_name=Qwrs"))
    if code == 0:
        rows = [r[0] for r in Names(schema, o).rows("first_name")]
        check("twice: the last wins, one new row", Names(schema, o).person(0)[0] == "Qwrs" and "Qwrt" not in rows and
              len(rows) == 6, rows)
    else:
        check("twice: exit 0", False, (code, err))
    # Dora leaves Gamma, which others still use: its count 1 stays.
    o = os.path.join(work, "floor")
    code, out, err = edit(app, schema_path, db, o, (2, "second_name=Beta"))
    if code == 0:
        check("count floor: Gamma keeps 1", Names(schema, o).rows("second_name")[3][3] == 1,
              Names(schema, o).rows("second_name"))
    else:
        check("count floor: exit 0", False, (code, err))

    # A name in the data that a new name may not be (a " in it): the same text again keeps it.
    db3 = os.path.join(work, "Quoted")
    shutil.copytree(db, db3)
    d = Names(schema, db3)
    _, fname, _, _, offset, _ = d.entry(13)
    d.files[fname][offset + 60:offset + 60 + 51] = b'Anna "A"' + bytes(51 - 8)
    d.write()
    o = os.path.join(work, "quoted-out")
    code, out, err = edit(app, schema_path, db3, o, (0, 'first_name=Anna "A"'), (1, "first_name=Bert"))
    check("same text with a quote: kept, and the other change made", code == 0 and "keeps" in out and
          Names(schema, o).person(0)[0] == 'Anna "A"' and Names(schema, o).person(1)[0] == "Bert", (code, out, err))

    check("the database never changes", dct.digest(db) == before)


def save_refused(app, schema_path, schema, work):
    path = os.path.join(work, "names.sav")
    with open(path, "wb") as f:
        f.write(ct.container(ct.save_parts(schema)))
    code, out, err = run(app, "--schema", schema_path, "--save", path, "--set", "staff", "0", "first_name=Anna",
                         "--out", os.path.join(work, "out.sav"))
    check("save: names refused", code != 0 and "database" in err and not os.path.exists(os.path.join(work, "out.sav")),
          (code, err))


def main(argv):
    if len(argv) != 3:
        print(__doc__)
        return 2
    app, schema_path = argv[1], argv[2]
    schema = json.load(open(schema_path))
    work = tempfile.mkdtemp(prefix="bosman-names-test-")
    try:
        tests(app, schema_path, schema, work)
        save_refused(app, schema_path, schema, work)
    finally:
        shutil.rmtree(work, ignore_errors=True)
    print(f"{len(ct.failures)} failures" if ct.failures else "all passed")
    return 1 if ct.failures else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
