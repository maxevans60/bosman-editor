#!/usr/bin/env python3
"""Takes a picture of each screen of a database in Edit mode (full editor slice 7): the database check and its fix,
create, delete and person names. The manual check of the screens, made repeatable.

Usage:
    python3 tools/db_screenshots.py <bosman-editor> <schema.json with needed_names> <Data folder of 3.9.68>
                                    <out folder> [--width 800] [--wine]

The Data folder is copied into <out folder>/db-tour, and a second copy gets two planted faults (a club manager and a
person's club that point past their tables), so that the check box shows what the fix mends. The window runs an edit
script (BOSMAN_UI_SCRIPT, src/ui/tour.cpp) and writes one BMP of each screen to <out folder>/db-tour, then removes the two copies. On a Mac, sips
makes PNG files of the given width in <out folder>. People and clubs are found by name: Thierry Henry, Carles Puyol,
Ole Gunnar Solskjaer, Arsenal and Southampton, as in the 3.9.68 data. --wine runs a Windows program under Wine (the
container of tools/linux/build.sh), which reads the Linux paths as paths of the drive Z:.
"""
import os
import shutil
import subprocess
import sys

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "tests"))
import database_check_test as dct  # noqa: E402

WINE = False


def w(path):
    """A path as the program reads it: under Wine, the Linux root is the drive Z:."""
    return "Z:" + path.replace("/", "\\") if WINE else path


def run_app(app):
    return ["wine", app] if WINE else [app]


def cli(app, schema, db, *args):
    r = subprocess.run([*run_app(app), "--schema", w(schema), "--database", w(db), *args], capture_output=True,
                       text=True, encoding="utf-8", errors="replace")
    return r.stdout


def rows(app, schema, db, kind, name):
    out = cli(app, schema, db, "--search", kind, "--where", f"name={name}", "--columns", "row", "--format", "tsv")
    return [line for line in out.splitlines()[1:] if line.isdigit()]


def field(app, schema, db, table, row, name):
    out = cli(app, schema, db, "--dump", table, row, "--format", "tsv")
    for line in out.splitlines():
        p = line.split("\t")
        if len(p) >= 2 and p[0] == name:
            return p[1]
    for line in out.splitlines()[1:]:
        p = line.split("\t")
        if len(p) >= 4 and p[2] == name:
            return p[3]
    return ""


def main(argv):
    global WINE
    args, width = [], 800
    rest = argv[1:]
    while rest:
        a = rest.pop(0)
        if a == "--wine":
            WINE = True
        elif a == "--width":
            width = int(rest.pop(0))
        else:
            args.append(a)
    if len(args) != 4:
        print(__doc__)
        return 2
    app, schema, data, out = (os.path.abspath(a) for a in args)
    tour = os.path.join(out, "db-tour")
    shutil.rmtree(tour, ignore_errors=True)
    db = os.path.join(tour, "Databases", "3.9.68")
    planted = os.path.join(tour, "Databases", "3.9.68 with faults")
    shutil.copytree(data, db)
    shutil.copytree(data, planted)
    import json
    sc = json.load(open(schema))
    old_schema = os.path.join(tour, "schema-before-0.8.10.json")
    json.dump({k: v for k, v in sc.items() if k != "needed_names"}, open(old_schema, "w"))
    d = dct.Db(sc, planted)
    d.set("club", 0, "manager", 999999)
    d.set("staff", 5, "club", 99999)
    d.write()
    henry = rows(app, schema, db, "player", "Thierry Henry")
    puyol = rows(app, schema, db, "player", "Carles Puyol")
    ole = rows(app, schema, db, "player", "Ole Gunnar Solskjaer")
    arsenal = rows(app, schema, db, "team", "Arsenal")
    saints = rows(app, schema, db, "team", "Southampton")
    if not (henry and puyol and ole and arsenal and saints):
        print("A person or club is not in the database:", henry, puyol, ole, arsenal, saints)
        return 1
    spain = field(app, schema, db, "staff", puyol[0], "nation")
    england = field(app, schema, db, "club", arsenal[0], "nation")
    division = field(app, schema, db, "club", saints[0], "division")
    stadium = field(app, schema, db, "club", saints[0], "stadium")

    def shot(name):
        return f"shot {w(os.path.join(tour, name + '.bmp'))}"

    steps = [
        f"open {w(schema)} database {w(planted)}",
        "mode edit",
        "kind player",
        "find Thierry Henry",
        "select first",
        "dbcheck",
        shot("40-check-database-faults"),
        f"fix {w(os.path.join(tour, 'Databases', '3.9.68 (fixed)'))}",
        shot("41-check-database-fixed"),
        "close",
        f"open {w(schema)} database {w(db)}",
        "mode edit",
        "kind player",
        "dbcheck",
        shot("42-check-database-clean"),
        "close",
        "create player",
        "cset staff.first_name Cesc",
        "cset staff.second_name Fàbregas",
        "cset staff.born 1987-05-04",
        f"cset staff.nation {spain}",
        f"cset staff.club {arsenal[0]}",
        "cset player.midfielder 20",
        "cset player.current_ability 112",
        "cset player.potential_ability 178",
        shot("43-create-player"),
        "cdone",
        "create club",
        "cset club.name Bosman Town",
        f"cset club.nation {england}",
        f"cset club.division {division}",
        "cset club.reputation 400",
        f"cset club.stadium {stadium}",
        shot("44-create-club"),
        "cdone",
        "create player",
        "cset staff.second_name Free",
        "cset staff.born 1985-12-31",
        f"cset staff.nation {england}",
        "cset staff.club none",
        "cset player.attacker 20",
        "cset player.current_ability 60",
        "cset player.potential_ability 120",
        "cdone",
        "kind player",
        "find Thierry Henry",
        "select first",
        "check",
        shot("45-create-checked-full-division"),
        f"writebox",
        shot("46-create-write-box-refused"),
        "close",
        f"open {w(schema)} database {w(db)}",
        "mode edit",
        "kind player",
        "find Thierry Henry",
        "select first",
        "delete",
        shot("47-delete-person"),
        "dconfirm",
        "kind team",
        "find Southampton",
        "select first",
        "delete",
        shot("48-delete-refused-needed-name"),
        "close",
        "kind player",
        "find Ole Gunnar",
        "select first",
        "type second_name Solskjær",
        "namesbox",
        shot("49-names-box"),
        "close",
        "check",
        shot("50-delete-with-name-refused"),
        f"open {w(schema)} database {w(db)}",
        "mode edit",
        "kind team",
        "find Arsenal",
        "select first",
        "tab club",
        shot("51-club-division"),
        "kind player",
        "find Ole Gunnar",
        "select first",
        "type second_name Solskjær",
        "type common_name Ole Gunnar",
        "check",
        "writebox",
        shot("52-names-write-box"),
        "close",
        # A game before 0.8.10 (its schema has no needed_names): create and delete are refused.
        f"open {w(old_schema)} database {w(db)}",
        "mode edit",
        "create player",
        shot("53-create-old-game"),
        "close",
        "kind team",
        "find Grimsby Town",
        "select first",
        "delete",
        shot("54-delete-old-game"),
    ]
    script = os.path.join(tour, "script.txt")
    with open(script, "w", encoding="utf-8") as f:
        f.write("\n".join(steps) + "\n")
    settings = os.path.join(tour, "settings")
    os.makedirs(settings)
    r = subprocess.run(run_app(app), env=dict(os.environ, BOSMAN_UI_SCRIPT=w(script)), timeout=900)
    lines = open(script + ".out", encoding="utf-8").read().splitlines() if os.path.exists(script + ".out") else []
    bad = [line for line in lines if line.startswith(("no field", "two fields", "unknown", "open refused")) or
           line == "found 0"]
    bmps = sorted(f for f in os.listdir(tour) if f.endswith(".bmp"))
    print(f"exit {r.returncode}, {len(bmps)} pictures in {tour}" + (f", steps that failed: {bad}" if bad else ""))
    if sys.platform == "darwin":
        for b in bmps:
            png = os.path.join(out, b[:-4] + ".png")
            subprocess.run(["sips", "-s", "format", "png", os.path.join(tour, b), "--out", png], check=True,
                           capture_output=True)
            subprocess.run(["sips", "--resampleWidth", str(width), png], check=True, capture_output=True)
            os.remove(os.path.join(tour, b))
            print(png)
    # The two database copies are about 800 MB: keep the pictures and the script output only.
    shutil.rmtree(os.path.join(tour, "Databases"), ignore_errors=True)
    return 0 if r.returncode == 0 and len(bmps) == 15 and not bad and lines[-1:] == ["end"] else 1


if __name__ == "__main__":
    sys.exit(main(sys.argv))
