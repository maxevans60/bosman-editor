#!/usr/bin/env python3
"""Tests of the screens of full editor slice 7: the database check, create, delete and person names in the window.
The window runs a script (BOSMAN_UI_SCRIPT, see src/ui/tour.cpp) with the code that its clicks and typing run. Its
check report, its notes before a write and its new database folders must equal, byte for byte, what the command line
prints and writes for the same work (--check-database, --fix-database, --create, --delete and --set of a name). What
the command line refuses, the window refuses with the same words and writes nothing.

Usage:
    python3 tests/ui_screens_test.py <bosman-editor> <bosman-editor-cli> <schema.json of game 0.8.4>
        <schema.json with needed_names (tests/data/schema-v1-g8.json)>
    BOSMAN_TEST_SYSTEM=windows python3 tests/ui_screens_test.py <bosman-editor.exe> <a script that runs the .exe of
        the command line under Wine> <schema.json> <schema.json with needed_names>   (under Xvfb)

No screen is needed: the window draws with SDL's dummy video driver. Exit code 0 when every check passes.
"""
import filecmp
import json
import os
import shutil
import sys
import tempfile

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import cli_test as ct  # noqa: E402
import create_test as crt  # noqa: E402
import database_check_test as dct  # noqa: E402
import delete_test as delt  # noqa: E402
from ui_edit_test import same_path, window  # noqa: E402

check, run = ct.check, ct.run


def same_folder(a, b):
    """The two folders hold the same files with the same bytes. Returns the names that differ, or None when equal."""
    if not (os.path.isdir(a) and os.path.isdir(b)):
        return ["(no folder)"]
    if sorted(os.listdir(a)) != sorted(os.listdir(b)):
        return [f"files {sorted(os.listdir(a))} and {sorted(os.listdir(b))}"]
    diff = [n for n in sorted(os.listdir(a)) if not filecmp.cmp(os.path.join(a, n), os.path.join(b, n), shallow=False)]
    return diff or None


def lines_of(lines, tag):
    """The text after "<tag> " of each line of the window's .out file with that tag."""
    return [line[len(tag) + 1:] for line in lines if line.startswith(tag + " ")]


def cli_lines(out):
    """The lines of the command line's --check output, without its last line (the one that says nothing was
    written), as the window shows them before a write."""
    return [line for line in out.splitlines()][:-1]


def first_line(err):
    return err.splitlines()[0] if err else ""


def written(lines, path):
    return any(line.startswith("written ") and same_path(line[8:], path) for line in lines)


def check_tests(app, cli, schema_path, schema, work):
    """The whole database check and its fix."""
    db = os.path.join(work, "Planted")
    d = dct.clean(schema, db)
    d.set("club", 0, "manager", 99)
    d.set("staff", 0, "club", 7)
    d.write()
    before = dct.digest(db)
    win, cli_out = os.path.join(work, "Fixed window"), os.path.join(work, "Fixed cli")
    rc, lines = window(app, work, "dbcheck", [
        f"open {schema_path} database {db}",
        "dbcheck",
        f"fix {win}",
    ])
    rc2, out, err = run(cli, "--schema", schema_path, "--check-database", db)
    check("the window runs the check script", rc == 0 and lines and lines[-1] == "end", lines[:4])
    check("the window's check report equals --check-database line for line",
          rc2 == 3 and lines_of(lines, "report") == out.splitlines() and out.endswith("\n"),
          (lines_of(lines, "report"), out))
    check("the check box counts the faults and the ones the fix mends",
          "dbcheck faults 2 fixable 2" in lines, [x for x in lines if x.startswith("dbcheck")])
    rc2, out, err = run(cli, "--schema", schema_path, "--fix-database", db, "--out", cli_out)
    check("the window's fixed folder equals --fix-database's byte for byte",
          any(line.startswith("fixed ") and same_path(line[6:], win) for line in lines) and
          same_folder(win, cli_out) is None, (same_folder(win, cli_out), lines[-4:], err))
    fixes = [line for line in out.splitlines() if not line.startswith("Fixed database written")]
    check("the window lists the fixes as --fix-database does", lines_of(lines, "fixline") == fixes,
          (lines_of(lines, "fixline"), fixes))
    check("the database the window checked and fixed is unchanged", dct.digest(db) == before)

    # A database with nothing the fix mends: nothing is written.
    clean = os.path.join(work, "Clean")
    dct.clean(schema, clean)
    none = os.path.join(work, "Clean fixed")
    rc, lines = window(app, work, "dbcheck-clean", [f"open {schema_path} database {clean}", "dbcheck", f"fix {none}"])
    rc2, out, err = run(cli, "--schema", schema_path, "--check-database", clean)
    check("a clean database: the report equals --check-database", lines_of(lines, "report") == out.splitlines(),
          (lines_of(lines, "report"), out))
    check("a clean database: the fix writes nothing", "fix nothing" in lines and not os.path.exists(none), lines)


def create_tests(app, cli, schema_path, schema, work):
    """Create: a blank player, a blank club with a player at it, a free agent and a copy, with a club moved out of its
    full division; the refusal of a club in a full division."""
    db = os.path.join(work, "Create")
    crt.make(schema, db)
    before = dct.digest(db)
    win, cli_out = os.path.join(work, "Create window"), os.path.join(work, "Create cli")
    steps = [
        f"open {schema_path} database {db}",
        "mode edit",
        "create player",
        "cset staff.first_name Ádám",
        "cset staff.second_name Kiss",
        "cset staff.born 1984-02-01",
        "cset staff.nation 0",
        "cset staff.club 0",
        "cset staff.contract_end 2005-06-30",
        "cset player.current_ability 100",
        "cset player.potential_ability 150",
        "cset player.attacker 20",
        "cdone",
        "create club",
        "cset club.name New Town",
        "cset club.short_name New Town",
        "cset club.nation 0",
        "cset club.division 0",
        "cset club.stadium 1",
        "cset club.reputation 3000",
        "cdone",
        "create player",
        "cset staff.second_name Newtowner",
        "cset staff.born 1985-01-01",
        "cset staff.nation 0",
        "cset staff.club new:2",
        "cset staff.contract_end 2004-06-30",
        "cset player.current_ability 50",
        "cset player.potential_ability 60",
        "cset player.goalkeeper 20",
        "cdone",
        "create player",
        "cset staff.second_name Free",
        "cset staff.born 1985-12-31",
        "cset staff.nation 1",
        "cset staff.club none",
        "cset player.current_ability 60",
        "cset player.potential_ability 120",
        "cset player.midfielder 20",
        "cdone",
        "create staff 1",
        "cset staff.second_name Copy",
        "cdone",
        "create staff",
        "cset staff.second_name Nobody",
        "cset staff.born 1960-03-03",
        "cset staff.nation 0",
        "cset staff.club none",
        "cset non_player.current_ability 40",
        "cset non_player.potential_ability 50",
        "cdone",
        "kind team",
        "select 0",
        "type division none",
        "check",
        f"write {win}",
    ]
    rc, lines = window(app, work, "create", steps)
    check("the window runs the create script", rc == 0 and lines and lines[-1] == "end", lines[:4])
    check("each Create puts a new row in the changes", "creates 6" in lines, [x for x in lines if "creat" in x])
    args = ["--create", "player", "--set", "staff", "new", "first_name=Ádám", "--set", "staff", "new", "second_name=Kiss",
            "--set", "staff", "new", "born=1984-02-01", "--set", "staff", "new", "nation=0",
            "--set", "staff", "new", "club=0", "--set", "staff", "new", "contract_end=2005-06-30",
            "--set", "player", "new", "current_ability=100", "--set", "player", "new", "potential_ability=150",
            "--set", "player", "new", "attacker=20",
            "--create", "club", "--set", "club", "new", "name=New Town", "--set", "club", "new", "short_name=New Town",
            "--set", "club", "new", "nation=0", "--set", "club", "new", "division=0",
            "--set", "club", "new", "stadium=1", "--set", "club", "new", "reputation=3000",
            "--create", "player", "--set", "staff", "new", "second_name=Newtowner",
            "--set", "staff", "new", "born=1985-01-01", "--set", "staff", "new", "nation=0",
            "--set", "staff", "new", "club=new", "--set", "staff", "new", "contract_end=2004-06-30",
            "--set", "player", "new", "current_ability=50", "--set", "player", "new", "potential_ability=60",
            "--set", "player", "new", "goalkeeper=20",
            "--create", "player", "--set", "staff", "new", "second_name=Free",
            "--set", "staff", "new", "born=1985-12-31", "--set", "staff", "new", "nation=1",
            "--set", "staff", "new", "club=none", "--set", "player", "new", "current_ability=60",
            "--set", "player", "new", "potential_ability=120", "--set", "player", "new", "midfielder=20",
            "--create", "staff", "--from", "1", "--set", "staff", "new", "second_name=Copy",
            "--create", "staff", "--set", "staff", "new", "second_name=Nobody", "--set", "staff", "new", "born=1960-03-03",
            "--set", "staff", "new", "nation=0", "--set", "staff", "new", "club=none",
            "--set", "non_player", "new", "current_ability=40", "--set", "non_player", "new", "potential_ability=50",
            "--set", "club", "0", "division=none"]
    rc2, out, err = run(cli, "--schema", schema_path, "--database", db, *args, "--check")
    check("the window's check before the write equals --check line for line",
          rc2 == 0 and lines_of(lines, "note") == cli_lines(out) and "check ok" in lines,
          (lines_of(lines, "note"), out, err, [x for x in lines if x.startswith("check")]))
    check("the free agent's line names Load every player, as on the command line",
          any("Load every player" in n and "load_all_players = on" in n for n in lines_of(lines, "note")),
          lines_of(lines, "note"))
    rc2, out, err = run(cli, "--schema", schema_path, "--database", db, *args, "--out", cli_out)
    check("the window writes the new database", written(lines, win), lines[-3:])
    check("the window's created rows equal --create's byte for byte", rc2 == 0 and same_folder(win, cli_out) is None,
          (same_folder(win, cli_out), err))

    # A club into a full division: the window refuses with the command line's words and writes nothing.
    bad = os.path.join(work, "Create refused")
    rc, lines = window(app, work, "create-full", [
        f"open {schema_path} database {db}",
        "mode edit",
        "create club",
        "cset club.name Copy United",
        "cset club.nation 0",
        "cset club.division 0",
        "cset club.stadium 1",
        "cset club.reputation 3000",
        "cdone",
        "check",
        f"write {bad}",
    ])
    rc2, out, err = run(cli, "--schema", schema_path, "--database", db, "--create", "club",
                        "--set", "club", "new", "name=Copy United", "--set", "club", "new", "nation=0",
                        "--set", "club", "new", "division=0", "--set", "club", "new", "stadium=1",
                        "--set", "club", "new", "reputation=3000", "--out", bad)
    words = first_line(err)
    check("a club in a full division: refused in the window with the command line's words",
          rc2 == 1 and "full" in words and f"check refused {words}" in lines and f"refused {words}" in lines,
          (words, lines[-3:]))
    check("a refused create writes nothing", not os.path.exists(bad))
    # The Create box asks for what a blank form needs before it takes the new row.
    rc, lines = window(app, work, "create-short", [
        f"open {schema_path} database {db}", "mode edit", "create player", "cset staff.second_name X", "cdone"])
    check("the Create box asks for a date of birth, a nation and a club first",
          any(line.startswith("create refused") and "birth" in line for line in lines) and "creates 0" not in lines,
          lines)
    check("the database the window read is unchanged", dct.digest(db) == before)


def delete_tests(app, cli, sc, work):
    """Delete: a person and a club, the box's list before the write, the club the game needs by name, and a delete
    with another change."""
    j = json.loads(json.dumps(sc.j))
    j["needed_names"]["tables"]["club"] = [{"key": "0x1", "names": [delt.name_hash("club 1")], "why": ["load"]}]
    schema_path = os.path.join(work, "schema-needed.json")
    json.dump(j, open(schema_path, "w"))
    db = os.path.join(work, "Delete")
    delt.make(sc, db)
    before = delt.folder_md5(db)
    win, cli_out = os.path.join(work, "Delete window"), os.path.join(work, "Delete cli")
    rc, lines = window(app, work, "delete", [
        f"open {schema_path} database {db}",
        "mode edit",
        "kind player",
        "select 0",
        "delete",
        "dconfirm",
        "kind team",
        "select 3",
        "delete",
        "dconfirm",
        "check",
        f"write {win}",
    ])
    check("the window runs the delete script", rc == 0 and lines and lines[-1] == "end", lines[:4])
    rc2, out, err = run(cli, "--schema", schema_path, "--database", db, "--delete", "staff", "0", "--check")
    boxes = [i for i, line in enumerate(lines) if line.startswith("delete box")]
    first = [line[6:] for line in lines[boxes[0] + 1:boxes[1]] if line.startswith("dnote ")] if len(boxes) > 1 else []
    check("the Delete box lists what the delete takes, as --delete --check does",
          rc2 == 0 and first == cli_lines(out), (first, out, err))
    check("each Delete puts the row in the changes", "deletes 2" in lines, lines)
    changes = lines_of(lines, "dchange")
    check("the Changes list says what a delete takes in words, with no row numbers or table names",
          len(changes) == 2 and changes[0].endswith(": Deleted, with his player details")
          and changes[1].split(": ", 1)[1].startswith("Deleted: ")
          and not any(w in c for c in changes for w in (" row ", "staff_history", "non_player")), changes)
    rc2, out, err = run(cli, "--schema", schema_path, "--database", db, "--delete", "staff", "0", "--delete", "club",
                        "3", "--check")
    check("the window's check before the write equals --check line for line",
          rc2 == 0 and lines_of(lines, "note") == cli_lines(out), (lines_of(lines, "note"), out, err))
    rc2, out, err = run(cli, "--schema", schema_path, "--database", db, "--delete", "staff", "0", "--delete", "club",
                        "3", "--out", cli_out)
    check("the window writes the new database", written(lines, win), lines[-3:])
    check("the window's delete equals --delete's byte for byte", rc2 == 0 and same_folder(win, cli_out) is None,
          (same_folder(win, cli_out), err))

    # A club the game needs by name, and a delete with another change.
    bad = os.path.join(work, "Delete refused")
    rc, lines = window(app, work, "delete-needed", [
        f"open {schema_path} database {db}",
        "mode edit",
        "kind team",
        "select 1",
        "delete",
        "dconfirm",
        "kind player",
        "select 1",
        "delete",
        "dconfirm",
        "type second_name Other",
        "check",
        f"write {bad}",
    ])
    rc2, out, err = run(cli, "--schema", schema_path, "--database", db, "--delete", "club", "1", "--check")
    words = first_line(err)
    check("a club the game needs by name: the Delete box refuses with the command line's words",
          rc2 == 1 and words and f"delete box refused {words}" in lines, (words, lines))
    check("the refused club does not go into the changes", "deletes 1" in lines and "deletes 2" not in lines, lines)
    check("a delete with another change is refused and nothing is written",
          any(line.startswith("check refused") and "own" in line for line in lines) and
          any(line.startswith("refused") and "own" in line for line in lines) and not os.path.exists(bad), lines)
    check("the database the window read is unchanged", delt.folder_md5(db) == before)


def names_tests(app, cli, schema_path, schema, work):
    """Person names: a first and a common name, and a name the game cannot hold."""
    db = os.path.join(work, "Names")
    crt.make(schema, db)
    before = dct.digest(db)
    win, cli_out = os.path.join(work, "Names window"), os.path.join(work, "Names cli")
    long_name = "x" * 51
    rc, lines = window(app, work, "names", [
        f"open {schema_path} database {db}",
        "mode edit",
        "kind player",
        "select 0",
        "fields",
        # Typing in the drawer: a name too long is red with the core's words.
        f"type second_name {long_name}",
        "check",
        "type second_name second_name 0",
        # The names box: a name outside the game's characters, no second and no common name, then the good names.
        "namesbox",
        "nset first Łukasz",
        "nsave",
        "nset first Zoë",
        "nset second",
        "nset common",
        "nsave",
        "nset second second_name 0",
        "nset common Zed",
        "nsave",
        "check",
        f"write {win}",
    ])
    check("the window runs the names script", rc == 0 and lines and lines[-1] == "end", lines[:4])
    check("the form holds the three names of the person",
          all(any(line.startswith(f"field staff 0 {n} ") for line in lines)
              for n in ("first_name", "second_name", "common_name")), [x for x in lines if x.startswith("field staff")])
    rc2, out, err = run(cli, "--schema", schema_path, "--database", db, "--set", "staff", "0",
                        f"second_name={long_name}", "--check")
    why = lines_of(lines, "invalid-why")
    check("a name of 51 bytes is red, with the words of the command line's refusal",
          rc2 == 1 and why and why[0] in err and "50" in why[0], (why, err))
    refused = lines_of(lines, "names refused")
    rc2, out, err = run(cli, "--schema", schema_path, "--database", db, "--set", "staff", "0", "first_name=Łukasz",
                        "--check")
    check("a name outside the game's characters: the box refuses it with the command line's words",
          rc2 == 1 and len(refused) == 2 and refused[0] and refused[0] in err, (refused, err))
    rc2, out, err = run(cli, "--schema", schema_path, "--database", db, "--set", "staff", "0", "second_name=",
                        "--set", "staff", "0", "common_name=", "--check")
    check("no second and no common name: the box refuses with the command line's words",
          rc2 == 1 and len(refused) == 2 and refused[1] and refused[1] in err, (refused, err))
    check("the box's Save names puts the good names in the changes", "names saved" in lines, lines)
    args = ["--set", "staff", "0", "first_name=Zoë", "--set", "staff", "0", "common_name=Zed"]
    rc2, out, err = run(cli, "--schema", schema_path, "--database", db, *args, "--check")
    check("the window's check before the write equals --check line for line",
          rc2 == 0 and lines_of(lines, "note") == cli_lines(out), (lines_of(lines, "note"), out, err))
    rc2, out, err = run(cli, "--schema", schema_path, "--database", db, *args, "--out", cli_out)
    check("the window writes the new database", written(lines, win), lines[-3:])
    check("the window's names equal --set's byte for byte", rc2 == 0 and same_folder(win, cli_out) is None,
          (same_folder(win, cli_out), err))
    check("the database the window read is unchanged", dct.digest(db) == before)


def old_game_tests(app, cli, needed_path, work):
    """A game before 0.8.10 (a schema with no needed_names): the create box says at once that create needs game
    0.8.10 and refuses its button, and the delete box refuses, each with the words of the command line."""
    schema = json.load(open(needed_path))
    old = dict(schema)
    del old["needed_names"]
    old_path = os.path.join(work, "schema-no-needed.json")
    json.dump(old, open(old_path, "w"))
    db = os.path.join(work, "OldGame")
    crt.make(schema, db)
    before = dct.digest(db)
    rc, lines = window(app, work, "old-game", [
        f"open {old_path} database {db}",
        "mode edit",
        "create player",
        "cset staff.second_name Newman",
        "cset staff.born 1984-02-01",
        "cset staff.nation 0",
        "cdone",
        "create club",
        "kind player",
        "select 0",
        "delete",
        "dconfirm",
    ])
    check("the window runs the old game script", rc == 0 and lines and lines[-1] == "end", lines[:4])
    rc1, o1, e1 = run(cli, "--schema", old_path, "--database", db, "--create", "player", "--check")
    rc2, o2, e2 = run(cli, "--schema", old_path, "--database", db, "--delete", "staff", "0", "--check")
    create_words, delete_words = e1.strip().splitlines()[0] if e1.strip() else "", \
        e2.strip().splitlines()[0] if e2.strip() else ""
    check("the command line refuses create and delete on a game before 0.8.10",
          rc1 == 1 and create_words.startswith("Create needs Bosman Edition 0.8.10 or later") and
          rc2 == 1 and delete_words.startswith("Delete needs Bosman Edition 0.8.10 or later"), (e1, e2))
    says = lines_of(lines, "create box says")
    check("the create box says so when it opens, in the words of the command line",
          len(says) == 2 and all(s == create_words for s in says), (says, create_words))
    check("the create box refuses its button with those words", f"create refused {create_words}" in lines, lines)
    check("the delete box refuses with the words of the command line", f"delete box refused {delete_words}" in lines,
          lines)
    check("nothing goes into the changes", "creates 1" not in lines and "deletes 0" in lines, lines)
    check("the database the window read is unchanged", dct.digest(db) == before)


def main(argv):
    if len(argv) != 5:
        print(__doc__)
        return 2
    app, cli, schema_path, needed_path = argv[1:5]
    schema = json.load(open(schema_path))
    work = tempfile.mkdtemp(prefix="bosman-ui-screens-test-")
    try:
        for name, fn, args in (("check", check_tests, (schema_path, schema)),
                               ("create", create_tests, (needed_path, json.load(open(needed_path)))),
                               ("delete", delete_tests, (delt.Schema(needed_path),)),
                               ("names", names_tests, (schema_path, schema)),
                               ("old-game", old_game_tests, (needed_path,))):
            # Under a folder named Databases, as the game keeps them: a check with no --out then names a new folder
            # beside the database, and needs no game folder on the system (the Linux container has none).
            folder = os.path.join(work, "Databases", name)
            os.makedirs(folder)
            fn(app, cli, *args, folder)
    finally:
        shutil.rmtree(work, ignore_errors=True)
    print(f"{len(ct.failures)} failures" if ct.failures else "all passed")
    return 1 if ct.failures else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
