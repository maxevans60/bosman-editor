#!/usr/bin/env python3
"""Tests of how the app finds the game's schema.json, through the command line.

Usage:
    python3 tests/game_test.py <bosman-editor-cli> <schema.json>

Each case is one way a player keeps the game:
  - the Mac app (CM 01-02 Bosman Edition.app, schema in Contents/Resources/game),
  - the Windows install folder (schema in game),
  - the Linux AppImage (tests/data/game-fixture.AppImage, made by tools/tests/make_appimage_fixtures.sh),
  - no game: the schema built into the app, the schema.json of game release 0.8.3 byte for byte.
The app finds a game in the folders of BOSMAN_GAME_PLACES. Under Wine (BOSMAN_TEST_SYSTEM=windows) the test also
writes the game's registry value (HKLM\\Software\\CM0102BosmanEdition, InstallDir) and finds the game through it.
Exit code 0 when every check passes.
"""
import hashlib
import json
import os
import shutil
import subprocess
import sys
import tempfile

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import cli_test  # noqa: E402
from cli_test import check  # noqa: E402

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(HERE)
FIXTURE = os.path.join(HERE, "data", "game-fixture.AppImage")
OLD_FIXTURE = os.path.join(HERE, "data", "old-game-fixture.AppImage")
BUILTIN = os.path.join(REPO, "src", "core", "builtin", "schema-0.8.3.json")
# sha256 of packaging/schema.json at the game's tag v0.8.3 (git show v0.8.3:packaging/schema.json).
BUILTIN_SHA = "9b1874caefcbb9c255f57da55c9f8fef7d03713639d2adaca1ace253e5c36a1d"
BUILTIN_NOTE = "Using the built-in schema of Bosman Edition 0.8.3"
SYSTEM = os.environ.get("BOSMAN_TEST_SYSTEM") or {"darwin": "mac", "win32": "windows"}.get(sys.platform, "linux")
SEP = ";" if SYSTEM == "windows" else ":"
# The runs with no --schema still give one option: the window program (Contents/MacOS/bosman-editor in the Mac app)
# opens its window when it gets none.
NO_SCHEMA = ("--format", "text")


def run(app, places, *args):
    """Runs the app with BOSMAN_GAME_PLACES set to the folders in places (None: not set)."""
    env = dict(os.environ)
    env.pop("BOSMAN_GAME_PLACES", None)
    if places is not None:
        env["BOSMAN_GAME_PLACES"] = SEP.join(places)
    r = subprocess.run([app, *args], capture_output=True, env=env, timeout=300)
    return r.returncode, r.stdout.decode("utf-8", "replace"), r.stderr.decode("utf-8", "replace")


def last_name(line):
    """The last part of a printed path, with / or \\ between parts."""
    return line.strip().replace("\\", "/").rstrip("/").rsplit("/", 1)[-1]


def summary(tables, records=30):
    return f"schema version 1, {records} records, {tables} tables"


def write_schema(folder, schema):
    os.makedirs(folder, exist_ok=True)
    with open(os.path.join(folder, "schema.json"), "w", encoding="utf-8") as f:
        json.dump(schema, f)


def tests(app, schema_path, work):
    schema = json.load(open(schema_path, encoding="utf-8"))
    tables = len(schema["tables"])
    # A game whose schema has one record more (a copy of the first), so the output shows which schema the app read.
    more = json.loads(json.dumps(schema))
    first = sorted(more["records"])[0]
    more["records"]["game_test_extra"] = more["records"][first]
    records = len(schema["records"])

    # The built-in schema is the 0.8.3 file, byte for byte.
    with open(BUILTIN, "rb") as f:
        check("built-in: the 0.8.3 file", hashlib.sha256(f.read()).hexdigest() == BUILTIN_SHA)

    # No game: the app says so and uses the built-in schema.
    c, o, e = run(app, [], "--find-game")
    check("none: --find-game says no game", c == 0 and "No game found" in o and "built-in schema" in o, o + e)
    c, o, e = run(app, [], *NO_SCHEMA)
    check("none: the built-in schema, with a note", c == 0 and BUILTIN_NOTE in e and summary(tables) in o, o + e)
    c, o, e = run(app, [], "--schema", "built-in")
    check("none: --schema built-in", c == 0 and o.startswith("built-in: " + summary(tables)), o + e)
    empty = os.path.join(work, "empty")
    os.makedirs(empty)
    c, o, e = run(app, [empty], "--find-game")
    check("none: a folder with no game", c == 0 and "No game found" in o, o + e)

    # The Mac app.
    places = os.path.join(work, "mac")
    mac_app = os.path.join(places, "CM 01-02 Bosman Edition.app")
    write_schema(os.path.join(mac_app, "Contents", "Resources", "game"), more)
    c, o, e = run(app, [], "--schema", mac_app)
    check("mac app: --schema reads Contents/Resources/game", c == 0 and summary(tables, records + 1) in o, o + e)
    c, o, e = run(app, [places], "--find-game")
    check("mac app: found", c == 0 and o.startswith("Game: ") and last_name(o) == "CM 01-02 Bosman Edition.app",
          o + e)
    c, o, e = run(app, [places], *NO_SCHEMA)
    check("mac app: the game's schema wins over the built-in one",
          c == 0 and summary(tables, records + 1) in o and BUILTIN_NOTE not in e and "Game: " in e, o + e)
    # An app of the game from before 0.8.3 (no schema.json), and this app itself: not a game.
    os.makedirs(os.path.join(places, "CM 01-02 Bosman Edition 0.9.app", "Contents", "Resources", "game"))
    os.makedirs(os.path.join(places, "Bosman Editor.app", "Contents", "MacOS"))
    c, o, e = run(app, [places], "--find-game")
    check("mac app: apps with no schema do not count", last_name(o) == "CM 01-02 Bosman Edition.app", o + e)

    # The Windows install folder.
    win = os.path.join(work, "win")
    install = os.path.join(win, "CM 01-02 Bosman Edition")
    write_schema(os.path.join(install, "game"), more)
    c, o, e = run(app, [], "--schema", install)
    check("install folder: --schema reads game", c == 0 and summary(tables, records + 1) in o, o + e)
    c, o, e = run(app, [win], "--find-game")
    check("install folder: found", c == 0 and last_name(o) == "CM 01-02 Bosman Edition", o + e)

    # The Linux AppImage: the app reads schema.json out of it.
    c, o, e = run(app, [], "--schema", FIXTURE)
    check("appimage: --schema reads it", c == 0 and summary(tables) in o, o + e)
    c, o, e = run(app, [], "--schema", OLD_FIXTURE)
    check("appimage: a game from before 0.8.3 is refused",
          c == 1 and "has no schema.json" in e and "0.8.3" in e, o + e)
    lin = os.path.join(work, "linux")
    os.makedirs(lin)
    for name, src in (("CM0102-Bosman-Edition-0.8.3-x86_64.AppImage", FIXTURE),
                      ("CM0102-Bosman-Edition-0.8.10-x86_64.AppImage", FIXTURE),
                      ("CM0102-Bosman-Edition-0.9.0-x86_64.AppImage", OLD_FIXTURE),  # no schema: not a game
                      ("Other-Game-1.0-x86_64.AppImage", FIXTURE)):                 # no "Bosman": not looked at
        shutil.copy(src, os.path.join(lin, name))
    # Files with "Bosman" in the name that are no game: a later zip, a save, this app's own program.
    for name in ("CM0102-Bosman-Edition-0.8.20-windows.zip", "Bosman 2009.sav", "bosman-editor"):
        with open(os.path.join(lin, name), "wb") as f:
            f.write(b"PK\x03\x04 not a game" * 100)
    # A folder with a schema.json that is no schema (no schema version).
    os.makedirs(os.path.join(lin, "Bosman-Edition-0.9.9-notes"))
    with open(os.path.join(lin, "Bosman-Edition-0.9.9-notes", "schema.json"), "w") as f:
        f.write("{}")
    c, o, e = run(app, [lin], "--find-game")
    check("appimage: the highest version wins", c == 0 and last_name(o) == "CM0102-Bosman-Edition-0.8.10-x86_64.AppImage",
          o + e)
    c, o, e = run(app, [empty, lin], *NO_SCHEMA)
    check("appimage: found and read with no --schema", c == 0 and summary(tables) in o and "0.8.10" in e, o + e)

    # Not a game.
    c, o, e = run(app, [], "--schema", empty)
    check("not a game: a folder with no schema", c == 1 and "no schema.json" in e, o + e)

    if SYSTEM == "windows" and os.environ.get("BOSMAN_TEST_SYSTEM"):
        # The game's installer writes HKLM\Software\CM0102BosmanEdition, InstallDir, in the 64-bit registry view.
        key = r"HKEY_LOCAL_MACHINE\Software\CM0102BosmanEdition"
        where = "Z:" + install.replace("/", "\\")
        # Wine's 64-bit reg writes the 64-bit view; its reg (Wine 6) does not know /reg:64.
        r = subprocess.run(["wine", "reg", "add", key, "/v", "InstallDir", "/d", where, "/f"], capture_output=True,
                           timeout=120)
        check("registry: the value is written", r.returncode == 0, r.stdout.decode("utf-8", "replace"))
        try:
            c, o, e = run(app, None, "--find-game")
            check("registry: the install folder of the installer", c == 0 and last_name(o) == "CM 01-02 Bosman Edition",
                  o + e)
        finally:
            subprocess.run(["wine", "reg", "delete", key, "/f"], capture_output=True, timeout=120)
        c, o, e = run(app, None, "--find-game")
        check("registry: no value, no game", c == 0 and "No game found" in o, o + e)


def main(argv):
    if len(argv) != 3:
        print(__doc__)
        return 2
    app, schema_path = argv[1], argv[2]
    work = tempfile.mkdtemp(prefix="bosman-game-test-")
    try:
        tests(app, schema_path, work)
    finally:
        shutil.rmtree(work, ignore_errors=True)
    print("PASS" if not cli_test.failures else f"FAIL: {len(cli_test.failures)} checks")
    return 0 if not cli_test.failures else 1


if __name__ == "__main__":
    sys.exit(main(sys.argv))
