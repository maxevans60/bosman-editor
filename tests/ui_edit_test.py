#!/usr/bin/env python3
"""Tests of the Edit screens of the window (spec slice 12): the window runs an edit script (BOSMAN_UI_SCRIPT, see
src/ui/tour.cpp) with the code that its clicks and typing run, and its new save and new database folder must equal,
byte for byte, what --set and --move write for the same changes. A change the command line refuses, the window
refuses with the same message and writes nothing.

Usage:
    python3 tests/ui_edit_test.py <bosman-editor> <bosman-editor-cli> <schema.json of game 0.8.4>
    BOSMAN_TEST_SYSTEM=windows python3 tests/ui_edit_test.py <bosman-editor.exe> <a script that runs the .exe of the
        command line under Wine> <schema.json>   (under Xvfb)

No screen is needed: the window draws with SDL's dummy video driver. Exit code 0 when every check passes.
"""
import filecmp
import json
import os
import shutil
import subprocess
import sys
import tempfile

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import cli_test as ct  # noqa: E402
import database_edit_test as dt  # noqa: E402
import edit_test as et  # noqa: E402
import move_test as mt  # noqa: E402

check, run = ct.check, ct.run
C = "contract.dat/contracts"
# BOSMAN_TEST_SYSTEM=windows: the programs are Windows programs under Wine (tools/linux/in_container.sh), which read
# the paths of the Linux file system as paths of the drive Z:.
WINE = os.environ.get("BOSMAN_TEST_SYSTEM") == "windows"


def same_path(a, b):
    if a[:2].upper() == "Z:":
        a = a[2:].replace("\\", "/")
    return os.path.realpath(a) == os.path.realpath(b)


def window(app, folder, name, steps):
    """Runs the steps in the window and returns the lines of its .out file."""
    script = os.path.join(folder, name + ".txt")
    with open(script, "w", encoding="utf-8") as f:
        f.write("\n".join(steps) + "\n")
    env = dict(os.environ, BOSMAN_UI_SCRIPT=script)
    command = [app]
    if WINE:
        command = ["wine", app]  # Wine's own display (Xvfb in the Linux container): its SDL2 has no dummy driver
    else:
        env["SDL_VIDEODRIVER"] = "dummy"
    r = subprocess.run(command, env=env, capture_output=True, timeout=300)
    out = script + ".out"
    lines = open(out, encoding="utf-8").read().splitlines() if os.path.exists(out) else []
    if r.returncode or not lines or lines[-1] != "end":
        print(r.stdout.decode(errors="replace"), r.stderr.decode(errors="replace"))
    return r.returncode, lines


def save_tests(app, cli, schema_path, schema, work):
    src = os.path.join(work, "Club.sav")
    mt.make_save(schema, src)
    before = et.md5(src)
    rc, out, err = run(cli, "--schema", schema_path, "--save", src, "--format", "tsv", "--dump", "staff", "0")
    player = ct.fields(out)[("staff", 0)]["player"]
    rc, out, err = run(cli, "--schema", schema_path, "--save", src, "--edit-fields", "player", "0")
    cli_fields = [line.split("\t")[:4] for line in out.splitlines()[1:]]
    cli_values = {(t, r, f): line.split("\t")[7] for line in out.splitlines()[1:] for t, r, f in [line.split("\t")[:3]]}

    win = os.path.join(work, "window.sav")
    rc, lines = window(app, work, "save", [
        f"open {schema_path} save {src}",
        "mode edit",
        "kind player",
        "select 0",
        "fields",
        "type current_ability 120",
        "type potential_ability 160",
        "type release_clause_fee 100",
        "type wage x",
        "check",
        "type release_clause_fee 0",
        "type wage 9000",
        "move 1",
        "check",
        "quit",
        f"write {win}",
        "quit",
    ])
    check("the window runs the script", rc == 0 and lines and lines[0].startswith("opened") and lines[-1] == "end",
          lines[:3])
    got = [line.split(" ")[1:4] for line in lines if line.startswith("field ")]
    check("the form shows the fields of --edit-fields", [g[:3] for g in got] == [f[:3] for f in cli_fields] and
          len(got) > 20, (got[:3], cli_fields[:3]))
    vals = {(t, r, f): line.split(" ", 4)[4].replace(" locked", "") if len(line.split(" ")) > 4 else ""
            for line in lines if line.startswith("field ") for t, r, f in [line.split(" ")[1:4]]}
    check("the form shows the values of --edit-fields", vals == cli_values,
          [(k, vals.get(k), v) for k, v in cli_values.items() if vals.get(k) != v][:3])
    check("a locked field takes no value and text that is no number is no value",
          "pending 2 invalid 1" in lines and "pending 2 invalid 2" in lines, lines)
    check("closing the window with changes not written asks first, and not once they are written",
          lines.index("quit asks") < lines.index("quit ok") if "quit asks" in lines and "quit ok" in lines else False,
          lines)
    check("Check refuses while a field is red", any(line.startswith("check refused") and "red fields" in line
                                                   for line in lines), lines)
    check("clearing the red fields and a move pass the check", any(line == "check ok" for line in lines) and
          "moves 1" in lines, lines)
    check("Check lists what the write changes", any(line.startswith("note move staff 0") for line in lines) and
          any(line.startswith(f"note player {player} current_ability") for line in lines), lines)
    check("the window writes the new save", os.path.exists(win) and any(
        line.startswith("written ") and same_path(line[8:], win) for line in lines), lines[-3:])
    cli_out = os.path.join(work, "cli.sav")
    rc, out, err = run(cli, "--schema", schema_path, "--save", src, "--set", "player", player, "current_ability=120",
                       "--set", "player", player, "potential_ability=160", "--set", C, "0", "wage=9000",
                       "--move", "0", "1", "--out", cli_out)
    check("the window's save equals the command line's byte for byte", rc == 0 and os.path.exists(win) and
          filecmp.cmp(win, cli_out, shallow=False), err)
    check("the save the window read is unchanged", et.md5(src) == before)

    # A change the command line refuses: the window refuses it with the same words and writes nothing.
    bad = os.path.join(work, "refused.sav")
    rc, lines = window(app, work, "refused", [
        f"open {schema_path} save {src}",
        "mode edit",
        "kind player",
        "select 0",
        "type current_ability 190",
        "type potential_ability 150",
        "check",
        f"write {bad}",
        "move 0",
        f"write {bad}",
    ])
    rc2, out, err = run(cli, "--schema", schema_path, "--save", src, "--set", "player", player, "current_ability=190",
                        "--set", "player", player, "potential_ability=150", "--out", bad)
    words = err.splitlines()[0] if err else ""
    check("the window refuses what the command line refuses, with its words", rc2 == 1 and
          f"check refused {words}" in lines and f"refused {words}" in lines, (words, lines))
    rc2, out, err = run(cli, "--schema", schema_path, "--save", src, "--set", "player", player, "current_ability=190",
                        "--set", "player", player, "potential_ability=150", "--move", "0", "0", "--out", bad)
    words = err.splitlines()[0] if err else ""
    check("a refused move is refused in the window as on the command line", rc2 == 1 and f"refused {words}" in lines,
          (words, lines[-2:]))
    check("a refused write leaves no file", not os.path.exists(bad) and et.md5(src) == before)
    rc, lines = window(app, work, "nothing", [f"open {schema_path} save {src}", "mode edit", f"write {bad}"])
    check("a write with no changes writes nothing", "refused No changes yet." in lines and not os.path.exists(bad),
          lines)


def database_tests(app, cli, schema_path, schema, work):
    db = os.path.join(work, "db", "Data")
    os.makedirs(os.path.dirname(db))
    dt.make(schema, db)
    digest = dt.digest(db)
    win, cli_out = os.path.join(work, "db", "Window"), os.path.join(work, "db", "Cli")
    rc, lines = window(app, work, "database", [
        f"open {schema_path} database {db}",
        "mode edit",
        "kind player",
        "select 0",
        "type pace 18",
        "type wage 600",
        "move 1",
        "check",
        f"write {win}",
    ])
    check("the window cannot move a player in a database",
          any(line.startswith("check refused") and "database" in line for line in lines) and
          any(line.startswith("refused") and "database" in line for line in lines) and not os.path.exists(win), lines)
    rc2, out, err = run(cli, "--schema", schema_path, "--database", db, "--set", "player", "0", "pace=18",
                        "--set", "staff", "0", "wage=600", "--move", "0", "1", "--out", cli_out)
    check("nor can the command line", rc2 == 2 and not os.path.exists(cli_out), err)
    rc, lines = window(app, work, "database2", [
        f"open {schema_path} database {db}",
        "mode edit",
        "kind player",
        "select 0",
        "type pace 18",
        "type wage 600",
        "check",
        f"write {win}",
    ])
    # The written folder is the absolute path (on a Mac, /var is /private/var).
    check("the window writes the new database folder", os.path.isdir(win) and any(
        line.startswith("written ") and same_path(line[8:], win) for line in lines), lines)
    rc2, out, err = run(cli, "--schema", schema_path, "--database", db, "--set", "player", "0", "pace=18",
                        "--set", "staff", "0", "wage=600", "--out", cli_out)
    same = rc2 == 0 and os.path.isdir(win) and sorted(os.listdir(win)) == sorted(os.listdir(cli_out))
    diff = []
    for name in sorted(os.listdir(cli_out)) if same else []:
        if not filecmp.cmp(os.path.join(win, name), os.path.join(cli_out, name), shallow=False):
            diff.append(name)
    # The note of the edits names the folder it was made from, the same for both.
    check("the window's database equals the command line's byte for byte", same and not diff, (err, diff))
    check("the database the window read is unchanged", dt.digest(db) == digest)


def main(argv):
    if len(argv) != 4:
        print(__doc__)
        return 2
    app, cli, schema_path = argv[1], argv[2], argv[3]
    schema = json.load(open(schema_path))
    work = tempfile.mkdtemp(prefix="bosman-ui-edit-test-")
    try:
        os.makedirs(os.path.join(work, "save"))
        save_tests(app, cli, schema_path, schema, os.path.join(work, "save"))
        database_tests(app, cli, schema_path, schema, work)
    finally:
        shutil.rmtree(work, ignore_errors=True)
    print(f"{len(ct.failures)} failures" if ct.failures else "all passed")
    return 1 if ct.failures else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
