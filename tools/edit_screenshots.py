#!/usr/bin/env python3
"""Takes a picture of each Edit screen (spec slice 12): the manual check of the screens, made repeatable.

Usage:
    python3 tools/edit_screenshots.py <bosman-editor> <schema.json of game 0.8.4> <save of game 0.8.4> <out folder>
                                      [--database <Data folder>] [--width 800] [--wine]

It writes an edit script (BOSMAN_UI_SCRIPT, src/ui/tour.cpp) that edits a player, a manager and a club of the save,
moves the player, checks, writes a new save into <out folder>, shows a refusal and, with --database, edits a
database. The window draws each screen with the code of its clicks and typing and writes one BMP of each to
<out folder>/edit-tour. On a Mac, sips makes PNG files of the given width in <out folder>. The player, manager and
club are found by name: Lionel Messi, Arsène Wenger and Arsenal, as in a 2008 save. --wine runs a Windows program
under Wine (the container of tools/linux/build.sh), which reads the Linux paths as paths of the drive Z:.
"""
import os
import shutil
import subprocess
import sys


WINE = False


def w(path):
    """A path as the program reads it: under Wine, the Linux root is the drive Z:."""
    return "Z:" + path.replace("/", "\\") if WINE else path


def run_app(app):
    return ["wine", app] if WINE else [app]


def cli_rows(app, schema, where, kind, name):
    """The rows of a search by name, with the window program's command line."""
    r = subprocess.run([*run_app(app), "--schema", w(schema), *where, "--search", kind, "--where", f"name={name}",
                        "--columns", "row", "--format", "tsv"], capture_output=True, text=True)
    return [line for line in r.stdout.splitlines()[1:] if line.isdigit()]


def main(argv):
    global WINE
    args, width, database = [], 800, ""
    rest = argv[1:]
    while rest:
        a = rest.pop(0)
        if a == "--wine":
            WINE = True
        elif a == "--width":
            width = int(rest.pop(0))
        elif a == "--database":
            database = os.path.abspath(rest.pop(0))
        else:
            args.append(a)
    if len(args) != 4:
        print(__doc__)
        return 2
    app, schema, save, out = (os.path.abspath(a) for a in args)
    tour = os.path.join(out, "edit-tour")
    shutil.rmtree(tour, ignore_errors=True)
    os.makedirs(tour)
    arsenal = cli_rows(app, schema, ["--save", w(save)], "team", "Arsenal")
    if not arsenal:
        print("No club Arsenal in the save.")
        return 1
    new_save = os.path.join(tour, "Edited 2008-09.sav")

    def shot(name):
        return f"shot {w(os.path.join(tour, name + '.bmp'))}"

    steps = [
        f"open {w(schema)} save {w(save)}",
        "mode edit",
        "kind player",
        "find Lionel Messi",
        "select first",
        "tab ability",
        "type potential_ability 199",
        "type current_ability 192",
        shot("21-edit-ability"),
        "tab attributes",
        "type finishing 20",
        "type dribbling 20",
        "type pace 21",
        "tip Not a value this field takes",
        shot("22-edit-attributes-refused-value"),
        "tip ",
        "type pace 20",
        "tab positions",
        "type attacker 20",
        shot("23-edit-positions"),
        "tab contract",
        "type wage 65000",
        "type end_date 2014-06-30",
        shot("24-edit-contract"),
        "movebox Arsenal",
        shot("25-edit-move-to-club"),
        "close",
        f"move {arsenal[0]}",
        shot("26-edit-move-pending"),
        "kind staff",
        "find Wenger",
        "select first",
        "tab attributes",
        "type determination 20",
        shot("27-edit-staff"),
        "kind team",
        "find Arsenal",
        f"select {arsenal[0]}",
        "type reputation 9500",
        "type unknown_07f 20",
        "type balance 150000000",
        "check",
        shot("28-edit-club-checked"),
        f"writebox {w(new_save)}",
        shot("29-edit-write-box"),
        f"write {w(new_save)}",
        shot("30-edit-written"),
        "close",
        "kind player",
        "find Lionel Messi",
        "select first",
        "tab ability",
        "type current_ability 190",
        "type potential_ability 150",
        "writebox",
        shot("31-edit-refused-by-check"),
        "close",
    ]
    if database:
        steps += [
            f"open {w(schema)} database {w(database)}",
            "mode edit",
            "kind player",
            "find Thierry Henry",
            "select first",
            "tab contract",
            "type wage 40000",
            "type contract_end 2006-06-30",
            shot("32-edit-database"),
        ]
    script = os.path.join(tour, "script.txt")
    with open(script, "w", encoding="utf-8") as f:
        f.write("\n".join(steps) + "\n")
    settings = os.path.join(tour, "settings")
    os.makedirs(settings)
    r = subprocess.run(run_app(app), env=dict(os.environ, BOSMAN_UI_SCRIPT=w(script)), timeout=600)
    lines = open(script + ".out", encoding="utf-8").read().splitlines() if os.path.exists(script + ".out") else []
    bad = [line for line in lines if line.startswith(("no field", "two fields", "unknown", "open refused")) or line == "found 0"]
    bmps = sorted(f for f in os.listdir(tour) if f.endswith(".bmp"))
    print(f"exit {r.returncode}, {len(bmps)} pictures in {tour}" + (f", steps that failed: {bad}" if bad else ""))
    if sys.platform == "darwin":
        for b in bmps:
            png = os.path.join(out, b[:-4] + ".png")
            subprocess.run(["sips", "-s", "format", "png", os.path.join(tour, b), "--out", png], check=True,
                           capture_output=True)
            subprocess.run(["sips", "--resampleWidth", str(width), png], check=True, capture_output=True)
            print(png)
    want = 11 + (1 if database else 0)
    return 0 if r.returncode == 0 and len(bmps) == want and not bad and lines[-1:] == ["end"] else 1


if __name__ == "__main__":
    sys.exit(main(sys.argv))
