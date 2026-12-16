#!/usr/bin/env python3
"""Tests of what the window's Edit screens take from the core (spec slice 12): --edit-fields, the fields of a row with
their rules and values, and --check, every check of a write with no file written. Both run on the made-up save of
move_test.py and the made-up database of database_edit_test.py.

Usage:
    python3 tests/edit_form_test.py <bosman-editor-cli> <schema.json of game 0.8.4>

Exit code 0 when every check passes.
"""
import json
import os
import shutil
import sys
import tempfile

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import cli_test as ct  # noqa: E402
import database_edit_test as dt  # noqa: E402
import edit_test as et  # noqa: E402
import move_test as mt  # noqa: E402

check, run = ct.check, ct.run
C = "contract.dat/contracts"
HEAD = ["table", "row", "field", "kind", "min", "max", "none", "value", "locked", "rule"]


def fields(app, schema_path, where, kind, row):
    rc, out, err = run(app, "--schema", schema_path, *where, "--edit-fields", kind, str(row))
    if rc:
        return rc, err, []
    lines = out.splitlines()
    rows = [dict(zip(HEAD, line.split("\t"))) for line in lines[1:]]
    return rc, lines[0] if lines else "", rows


def dump(app, schema_path, where, table, row):
    rc, out, err = run(app, "--schema", schema_path, *where, "--format", "tsv", "--dump", table, str(row))
    return ct.fields(out).get((table, row), {})


def files_in(folder):
    return sorted(os.listdir(folder))


def linked_save(schema, src):
    """Rewrites the save of move_test with staff 16 linked to player row 2."""
    parts = mt.make_save(schema, src)
    staff = bytearray(parts["staff.dat"])
    rec = mt.layout(schema, "staff")
    mt.put(rec, staff, 16 * rec["size"], "player", 2)
    parts["staff.dat"] = bytes(staff)
    with open(src, "wb") as f:
        f.write(ct.container(list(parts.items()), 4))
    return parts


def save_tests(app, schema_path, schema, work):
    src = os.path.join(work, "Club.sav")
    mt.make_save(schema, src)
    before = et.md5(src)
    where = ["--save", src]

    # A player: his player record, his staff record and his contract, each with the rule --set keeps to.
    rc, head, got = fields(app, schema_path, where, "player", 0)
    check("--edit-fields lists a player's fields", rc == 0 and head == "\t".join(HEAD) and got, head)
    by = {(f["table"], f["field"]): f for f in got}
    staff = dump(app, schema_path, where, "staff", 0)
    player_row = int(staff.get("player", "-1"))
    check("the player fields are of the row his staff record links to",
          by.get(("player", "current_ability"), {}).get("row") == str(player_row), by.get(("player", "current_ability")))
    check("the contract fields are of his contract", by.get((C, "wage"), {}).get("row") == "0" and
          by[(C, "wage")]["value"] == "5000", by.get((C, "wage")))
    check("a date is written as --set takes it", by.get((C, "end_date"), {}).get("value") == "2009-07-01" and
          by[(C, "end_date")]["kind"] == "date", by.get((C, "end_date")))
    # Staff 16 links to player row 2 and owns contract row 14, so a field read from the wrong row shows here.
    parts = linked_save(schema, src)
    rc, head, got16 = fields(app, schema_path, where, "player", 16)
    by16 = {(f["table"], f["field"]): f for f in got16}
    check("the player fields follow the staff record's player link",
          by16.get(("player", "current_ability"), {}).get("row") == "2", by16.get(("player", "current_ability")))
    check("the contract fields are of the contract that names him",
          by16.get((C, "wage"), {}).get("row") == "14" and by16.get(("staff", "determination"), {}).get("row") == "16",
          (by16.get((C, "wage")), by16.get(("staff", "determination"))))
    before = et.md5(src)
    check("a bonus takes none", by.get((C, "goal_bonus"), {}).get("none") == "1")
    check("the clause fee is locked with no release clause",
          "no release clause" in by.get((C, "release_clause_fee"), {}).get("locked", ""), by.get((C, "release_clause_fee")))
    check("a save gives no staff wage or contract end: the contract holds them",
          ("staff", "wage") not in by and ("staff", "contract_end") not in by)
    check("the rules are those of --list-edits", by.get(("player", "current_ability"), {}).get("rule") == "1 to 200" and
          by.get(("staff", "determination"), {}).get("rule") == "1 to 20", by.get(("staff", "determination")))
    pl = dump(app, schema_path, where, "player", player_row)
    plain = [f for f in got if f["table"] == "player" and f["kind"] == "number"]
    check("each number value equals the dump", plain and all(pl.get(f["field"]) == f["value"] for f in plain),
          [(f["field"], f["value"], pl.get(f["field"])) for f in plain if pl.get(f["field"]) != f["value"]][:5])
    ratings = [f for f in got if f["kind"] == "rating"]
    check("the relative attributes are ratings 1 to 20", ratings and all(f["min"] == "1" and f["max"] == "20"
                                                                          for f in ratings), len(ratings))

    # A staff member: his non-player record, no player attributes.
    rc, head, got = fields(app, schema_path, where, "staff", 5)
    tables = {f["table"] for f in got}
    check("a staff member's fields are his non-player record, his staff record and his contract",
          rc == 0 and tables == {"non_player", "staff", C}, tables)
    # A team: the club and its finance, found by the finance's club link.
    rc, head, got = fields(app, schema_path, where, "team", 0)
    by = {(f["table"], f["field"]): f for f in got}
    fin = [r for r in range(6) if dump(app, schema_path, where, "finance", r).get("club") == "0"]
    check("a team's fields are its reputation, training facilities and balance",
          set(by) == {("club", "reputation"), ("club", "unknown_07f"), ("finance", "balance")}, sorted(by))
    check("the balance is of the finance row that names the club",
          fin and by.get(("finance", "balance"), {}).get("row") == str(fin[0]), (fin, by.get(("finance", "balance"))))
    rc, out, err = run(app, "--schema", schema_path, *where, "--edit-fields", "team", "99")
    check("a row that is not there is refused", rc == 1 and "99" in err, err)
    rc, out, err = run(app, "--schema", schema_path, *where, "--edit-fields", "nobody", "1")
    check("a kind that is not there is refused", rc == 2 and "--edit-fields" in err, err)

    # --check runs every check of the write and writes nothing. Its lines are the lines of the write.
    args = ["--set", "player", str(player_row), "current_ability=120", "--set", "player", str(player_row),
            "potential_ability=160", "--set", C, "0", "wage=9000", "--move", "0", "1"]
    rc, out, err = run(app, "--schema", schema_path, *where, *args, "--check")
    check("--check passes good changes", rc == 0 and "pass every check" in out and "Nothing was written" in out,
          (rc, out, err))
    check("--check writes no file and leaves the save", files_in(work) == ["Club.sav"] and et.md5(src) == before,
          files_in(work))
    written = os.path.join(work, "written.sav")
    rc2, out2, err2 = run(app, "--schema", schema_path, *where, *args, "--out", written)
    lines = [line for line in out.splitlines() if "check" not in line and "Nothing was written" not in line]
    check("--check prints the lines the write prints", rc2 == 0 and
          lines == [line for line in out2.splitlines() if not line.startswith("Edited save written")], (out, out2))
    os.remove(written)
    for name, bad, words in (("current ability above the potential", ["--set", "player", str(player_row),
                                                                     "current_ability=190", "--set", "player",
                                                                     str(player_row), "potential_ability=150"],
                              "above the potential"),
                             ("a value out of range", ["--set", C, "0", "wage=2000001"], "2000000"),
                             ("a move into the squad that holds him", ["--move", "9", "1"], "in one squad twice"),
                             ("a move of a player on loan", ["--move", "3", "2"], "loan")):
        rc, out, err = run(app, "--schema", schema_path, *where, *bad, "--check")
        rcw, outw, errw = run(app, "--schema", schema_path, *where, *bad, "--out", written)
        check(f"--check refuses {name} with the write's message", rc == 1 and rcw == 1 and words in err and
              err.split("\n")[0] == errw.split("\n")[0] and "Nothing was written" in err, (err, errw))
        check(f"--check of {name} writes nothing", files_in(work) == ["Club.sav"] and et.md5(src) == before,
              files_in(work))
    rc, out, err = run(app, "--schema", schema_path, *where, "--check")
    check("--check needs changes", rc == 2 and "--check" in err, err)
    rc, out, err = run(app, "--schema", schema_path, *where, "--set", C, "0", "wage=1", "--check", "--out", written)
    check("--check takes no --out", rc == 2 and "--out" in err and not os.path.exists(written), err)

    # Every field the form offers takes its own value back: the form and --set name the same fields. The abilities
    # stay out: the made-up player's potential is 0, which the check across the two refuses.
    rc, head, got = fields(app, schema_path, where, "player", 0)
    same = []
    for f in got:
        if f["locked"] or f["value"] == "" or f["field"] in ("current_ability", "potential_ability") or (f["kind"] != "date" and f["value"] != "none" and
                                                not int(f["min"]) <= int(f["value"]) <= int(f["max"])):
            continue
        same += ["--set", f["table"], f["row"], f"{f['field']}={f['value']}"]
    rc, out, err = run(app, "--schema", schema_path, *where, *same, "--check")
    check("--set takes every field of the form with its own value", rc == 0 and len(same) > 20, (len(same), err))


def database_tests(app, schema_path, schema, work):
    # In a Databases folder, the write's default folder is beside the database, with no game user folder needed.
    db = os.path.join(work, "Databases", "Data")
    os.makedirs(os.path.dirname(db))
    dt.make(schema, db)
    digest = dt.digest(db)
    where = ["--database", db]
    rc, head, got = fields(app, schema_path, where, "player", 0)
    by = {(f["table"], f["field"]): f for f in got}
    check("a database gives the staff wage and contract end, which a new game makes the contract from",
          ("staff", "wage") in by and ("staff", "contract_end") in by and
          by[("staff", "contract_end")]["value"] == "2004-06-30" and C not in {f["table"] for f in got},
          sorted(by)[:8])
    check("a database gives no staff value", ("staff", "value") not in by)
    check("a database's attributes are 1 to 20 numbers, not ratings",
          by.get(("player", "pace"), {}).get("kind") == "number" and by[("player", "pace")]["min"] == "1",
          by.get(("player", "pace")))
    check("a database's reputations are 1 to 200", by.get(("player", "home_reputation"), {}).get("max") == "200")
    rc, head, got = fields(app, schema_path, where, "player", 1)
    by = {(f["table"], f["field"]): f for f in got}
    check("a person with no club has his wage locked", "No club" in by.get(("staff", "wage"), {}).get("locked", ""),
          by.get(("staff", "wage")))
    rc, out, err = run(app, "--schema", schema_path, *where, "--tables", "--format", "tsv")
    clubs = [line.split("\t") for line in out.splitlines() if line.startswith("club\t")]
    nations = int(clubs[0][1]) - 1 if clubs else 0
    rc, head, got = fields(app, schema_path, where, "team", nations)
    check("a national team's fields are locked in a database",
          got and all("national team" in f["locked"] for f in got), got)
    rc, out, err = run(app, "--schema", schema_path, *where, "--set", "player", "0", "pace=18", "--check")
    check("--check passes a database change", rc == 0 and "pace" in out and "pass every check" in out, (out, err))
    rc, out, err = run(app, "--schema", schema_path, *where, "--set", "player", "0", "current_ability=180", "--check")
    check("--check refuses a database change with the write's message", rc == 1 and "above the potential" in err, err)
    rc, out, err = run(app, "--schema", schema_path, *where, "--move", "0", "0", "--check")
    check("--check refuses a move in a database", rc == 2 and "database" in err, err)
    if os.environ.get("BOSMAN_TEST_SYSTEM") != "windows":
        # With no --out the write would go to the game's Databases folder. With no game user folder the write
        # refuses that, and so does the check, with the same words.
        home = os.path.join(work, "home")
        os.makedirs(home)
        env = dict(os.environ, HOME=home, XDG_DATA_HOME=os.path.join(home, "xdg"),
                   APPDATA=os.path.join(home, "appdata"))
        outside = os.path.join(work, "elsewhere", "Data")
        shutil.copytree(db, outside)
        args = ["--schema", schema_path, "--database", outside, "--set", "player", "0", "pace=18"]
        rc, out, err = dt.run(app, *args, "--check", env=env)
        rc2, out2, err2 = dt.run(app, *args, env=env)
        check("--check refuses a missing Databases folder as the write does", rc == 1 and rc2 == 1 and
              "Start the game once" in err and err2.splitlines()[0] == err.splitlines()[0], (err, err2))
        made = [r for r, ds, _ in os.walk(home) if "Databases" in ds or "cm0102" in ds]
        check("--check makes no folder", made == [] and os.listdir(os.path.dirname(outside)) == ["Data"], made)
    check("--check leaves the database and writes no folder", dt.digest(db) == digest and
          files_in(os.path.dirname(db)) == ["Data"], files_in(os.path.dirname(db)))


def main(argv):
    if len(argv) != 3:
        print(__doc__)
        return 2
    app, schema_path = argv[1], argv[2]
    schema = json.load(open(schema_path))
    work = tempfile.mkdtemp(prefix="bosman-form-test-")
    try:
        os.makedirs(os.path.join(work, "save"))
        save_tests(app, schema_path, schema, os.path.join(work, "save"))
        database_tests(app, schema_path, schema, work)
    finally:
        shutil.rmtree(work, ignore_errors=True)
    print(f"{len(ct.failures)} failures" if ct.failures else "all passed")
    return 1 if ct.failures else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
