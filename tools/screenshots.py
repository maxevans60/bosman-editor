#!/usr/bin/env python3
"""Takes a picture of each Scout screen: the manual check of the screens, made repeatable.

Usage:
    python3 tools/screenshots.py <bosman-editor> <schema.json> <save.sav> <out folder> [--width 800]
                                 [--wine | --arch x86_64]

--wine runs a Windows program under Wine (the check of the Windows download in a container), and --arch runs one
architecture of a universal Mac program (arch -x86_64 runs it under Rosetta).

It makes <out folder>/tour with game/ (schema.json), old-game/ (no schema.json: user story 17), new-game/ (schema
version 2: user story 18), places/ with a game app for the app to find (BOSMAN_GAME_PLACES), a link or copy of the
save, and an empty settings folder. Then it runs the window app with
BOSMAN_UI_TOUR set (src/ui/tour.cpp), which writes one BMP for each screen. On a Mac, sips makes PNG files of the
given width in <out folder>; elsewhere the BMP files stay in <out folder>/tour/shots.
"""
import json
import os
import shutil
import subprocess
import sys


def main(argv):
    args, width, wine, arch = [], 800, False, ""
    rest = argv[1:]
    while rest:
        a = rest.pop(0)
        if a == "--width":
            width = int(rest.pop(0))
        elif a == "--wine":
            wine = True
        elif a == "--arch":
            arch = rest.pop(0)
        else:
            args.append(a)
    if len(args) != 4:
        print(__doc__)
        return 2
    app, schema_path, save, out = (os.path.abspath(a) for a in args)
    tour = os.path.join(out, "tour")
    shutil.rmtree(tour, ignore_errors=True)
    for d in ("game", "old-game", "new-game", "settings"):
        os.makedirs(os.path.join(tour, d))
    shutil.copy(schema_path, os.path.join(tour, "game", "schema.json"))
    schema = json.load(open(schema_path, encoding="utf-8"))
    schema["schema_version"] = 2
    schema["editor_version"] = "0.2.0"
    with open(os.path.join(tour, "new-game", "schema.json"), "w", encoding="utf-8") as f:
        json.dump(schema, f)
    with open(os.path.join(tour, "old-game", "cm0102.exe"), "wb") as f:
        f.write(b"a game folder of 0.8.2: no schema.json")
    # The game as the Mac download holds it; the app finds it through BOSMAN_GAME_PLACES on every system.
    found = os.path.join(tour, "places", "CM 01-02 Bosman Edition.app", "Contents", "Resources", "game")
    os.makedirs(found)
    shutil.copy(schema_path, os.path.join(found, "schema.json"))
    try:
        os.symlink(save, os.path.join(tour, "save.sav"))
    except OSError:
        shutil.copy(save, os.path.join(tour, "save.sav"))
    places = os.path.join(tour, "places")
    env = dict(os.environ, BOSMAN_UI_TOUR=tour, BOSMAN_GAME_PLACES=places)
    command = [app]
    if wine:
        # Wine shows the root of the Linux file system as the drive Z:.
        env["BOSMAN_UI_TOUR"] = "Z:" + tour.replace("/", "\\")
        env["BOSMAN_GAME_PLACES"] = "Z:" + places.replace("/", "\\")
        command = ["wine", app]
    elif arch:
        command = ["arch", "-" + arch, app]
    r = subprocess.run(command, env=env, timeout=300)
    shots = os.path.join(tour, "shots")
    bmps = sorted(f for f in os.listdir(shots) if f.endswith(".bmp")) if os.path.isdir(shots) else []
    print(f"exit {r.returncode}, {len(bmps)} pictures in {shots}")
    if sys.platform == "darwin":
        for b in bmps:
            png = os.path.join(out, b[:-4] + ".png")
            subprocess.run(["sips", "-s", "format", "png", os.path.join(shots, b), "--out", png], check=True,
                           capture_output=True)
            subprocess.run(["sips", "--resampleWidth", str(width), png], check=True, capture_output=True)
            print(png)
    return 0 if r.returncode == 0 and len(bmps) == 22 else 1


if __name__ == "__main__":
    sys.exit(main(sys.argv))
