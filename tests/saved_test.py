#!/usr/bin/env python3
"""Tests of saved searches (slice 6) through the command line, with the made-up save of tests/cli_test.py.

Usage:
    python3 tests/saved_test.py <bosman-editor-cli> <schema.json>

The window app and the command line keep saved searches in one file, saved-searches.json, in the app's settings
folder. Each check runs the app with --settings pointed at a temporary folder, except the check of the default
folder, which sets HOME, XDG_CONFIG_HOME and APPDATA to a temporary folder. Exit code 0 when every check passes.
"""
import json
import os
import shutil
import sys
import tempfile

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import cli_test  # noqa: E402  (the made-up save and the container writer)
from cli_test import check, write  # noqa: E402


def run(app, *args):
    """cli_test.run, with \\ in printed paths made / (a Windows program under Wine prints C:/x\\file)."""
    c, o, e = cli_test.run(app, *args)
    return c, o.replace("\\", "/"), e.replace("\\", "/")

FILE = "saved-searches.json"


def kept(path):
    """The saved searches file as JSON, or {"searches": []} when it is missing or broken."""
    try:
        with open(path, encoding="utf-8") as f:
            return json.load(f)
    except (OSError, ValueError):
        return {"searches": []}


def read(path):
    try:
        with open(path, "rb") as f:
            return f.read()
    except OSError:
        return None


def tests(app, schema_path, schema, work):
    parts = cli_test.save_parts(schema)
    sv = write(os.path.join(work, "search.sav"), cli_test.container(cli_test.search_save(schema, parts), 4))
    base = ["--schema", schema_path, "--save", sv]
    folder = os.path.join(work, "settings", "nested")   # not there yet: the app makes it
    st = ["--settings", folder]
    saved = os.path.join(folder, FILE)

    c, o, e = run(app, *st, "--saved-searches")
    check("saved: none yet", c == 0 and "No saved searches" in o and not os.path.exists(saved), o + e)

    # Save a search. The app runs it, prints it as a plain search does, and keeps it.
    query = ["--search", "player", "--where", "age<40", "--where", "nation=nation 1|nation 2", "--columns",
             "row,name,age,nation", "--sort", "-age", "--format", "tsv"]
    c, direct, e = run(app, *base, *query)
    check("saved: the direct search runs", c == 0 and direct.count("\n") == 3, direct + e)
    c, o, e = run(app, *base, *st, *query, "--save-search", "Older players")
    check("saved: save prints the result", c == 0 and o.startswith(direct), o + e)
    check("saved: save says where", c == 0 and 'Saved search "Older players"' in o and saved in o, o)
    check("saved: file made in a new folder", os.path.isfile(saved), str(os.listdir(work)))
    try:
        data = kept(saved)
        one = data["searches"][0]
        ok = (data.get("saved_searches_version") == 1 and len(data["searches"]) == 1
              and one == {"name": "Older players", "kind": "player", "where": ["age<40", "nation=nation 1|nation 2"],
                          "columns": "row,name,age,nation", "sort": "-age", "limit": -1})
    except (OSError, ValueError, KeyError, IndexError) as x:
        ok, data = False, x
    check("saved: file content", ok, repr(data))

    # Run it again: the same rows, columns and order as the search it keeps.
    c, o, e = run(app, *base, *st, "--run-search", "Older players", "--format", "tsv")
    check("saved: run again equals the direct search", c == 0 and o == direct, repr(o) + e)
    c, o, e = run(app, *base, *st, "--run-search", "Older players", "--format", "tsv", "--limit", "1")
    check("saved: --limit with a run", c == 0 and o == "\n".join(direct.splitlines()[:2]) + "\n", repr(o) + e)
    csv_a, csv_b = os.path.join(work, "a.csv"), os.path.join(work, "b.csv")
    c1, o1, e1 = run(app, *base, *[x for x in query if x not in ("--format", "tsv")], "--csv", csv_a)
    c2, o2, e2 = run(app, *base, *st, "--run-search", "Older players", "--csv", csv_b)
    check("saved: CSV of a run equals the direct CSV", c1 == 0 and c2 == 0 and os.path.isfile(csv_b)
          and read(csv_a) == read(csv_b), o1 + e1 + o2 + e2)

    # A second search, of staff, and a name with quotes and accents. The list keeps the order of saving.
    c, o, e = run(app, *base, *st, "--search", "staff", "--save-search", 'Ünited "best" coaches')
    check("saved: second search", c == 0, o + e)
    c, o, e = run(app, *st, "--saved-searches", "--format", "tsv")
    lines = o.splitlines()
    check("saved: list", c == 0 and lines == [
        "name\tkind\twhere\tcolumns\tsort\tlimit",
        "Older players\tplayer\tage<40 and nation=nation 1|nation 2\trow,name,age,nation\t-age\t",
        'Ünited "best" coaches\tstaff\t\t\t\t'], repr(o) + e)
    c, o, e = run(app, *base, *st, "--run-search", 'Ünited "best" coaches', "--columns", "row")
    check("saved: a run takes no search options", c == 2 and "--run-search" in e and o == "", o + e)

    # Save under a name that is kept already: the new search replaces the old one, in its place.
    c, o, e = run(app, *base, *st, "--search", "player", "--where", "age>30", "--limit", "5",
                  "--save-search", "Older players")
    data = kept(saved)
    check("saved: same name replaces", c == 0 and [s["name"] for s in data["searches"]]
          == ["Older players", 'Ünited "best" coaches'] and data["searches"][0]["where"] == ["age>30"]
          and data["searches"][0]["limit"] == 5 and data["searches"][0]["columns"] is None, repr(data) + e)
    c, o, e = run(app, *base, *st, "--run-search", "Older players", "--columns", "row", "--format", "tsv")
    check("saved: --columns refused with a run", c == 2, o + e)
    c, o, e = run(app, *base, *st, "--run-search", "Older players", "--format", "tsv")
    check("saved: replaced search runs", c == 0 and len(o.splitlines()) == 3 and o.split("\t")[0] == "row", o + e)

    # A search that does not run is not kept, and the file stays as it was.
    before = read(saved)
    c, o, e = run(app, *base, *st, "--search", "player", "--where", "no_such_column>1", "--save-search", "Bad")
    check("saved: a search with a wrong column is not kept", c == 2 and read(saved) == before
          and "no_such_column" in e, o + e)
    for name, why in (("", "empty"), ("x" * 61, "too long"), ("tab\there", "control character")):
        c, o, e = run(app, *base, *st, "--search", "player", "--save-search", name)
        check(f"saved: name {why} refused", c == 2 and read(saved) == before and "name" in e, o + e)
    c, o, e = run(app, *base, *st, "--save-search", "No search")
    check("saved: --save-search needs --search", c == 2 and read(saved) == before, o + e)

    # Names that are not kept.
    c, o, e = run(app, *base, *st, "--run-search", "Nobody")
    check("saved: run an unknown name", c == 2 and '"Nobody"' in e and "--saved-searches" in e, o + e)
    c, o, e = run(app, *st, "--delete-search", "Nobody")
    check("saved: delete an unknown name", c == 2 and '"Nobody"' in e and read(saved) == before, o + e)
    c, o, e = run(app, *st, "--delete-search", "Older players")
    data = kept(saved)
    check("saved: delete", c == 0 and [s["name"] for s in data["searches"]] == ['Ünited "best" coaches'], o + e)

    # A saved search whose column a later schema has not: the run fails with a message that names the search.
    data["searches"].append({"name": "Old column", "kind": "player", "where": ["gone_field>1"], "columns": None,
                             "sort": None, "limit": -1})
    with open(saved, "w", encoding="utf-8") as f:
        json.dump(data, f)
    c, o, e = run(app, *base, *st, "--run-search", "Old column")
    check("saved: a kept column the schema lost", c == 2 and '"Old column"' in e and "gone_field" in e, o + e)

    # A file the app cannot read is never written over.
    for content, why, words in ((b"{ not json", "broken", "not valid"),
                                (b'{"saved_searches_version": 2, "searches": []}', "newer", "newer"),
                                (b'{"saved_searches_version": 1, "searches": [{"name": 3}]}', "wrong item", "search")):
        write(saved, content)
        c, o, e = run(app, *st, "--saved-searches")
        check(f"saved: {why} file refused on list", c == 1 and words in e and saved in e, o + e)
        c, o, e = run(app, *base, *st, "--search", "player", "--save-search", "New")
        check(f"saved: {why} file not written over", c == 1 and read(saved) == content, o + e)
        c, o, e = run(app, *st, "--delete-search", "New")
        check(f"saved: {why} file not written over by delete", c == 1 and read(saved) == content, o + e)

    # A settings path that is a file.
    blocker = write(os.path.join(work, "a-file"), b"x")
    c, o, e = run(app, *base, "--settings", os.path.join(blocker, "inner"), "--search", "team", "--save-search", "T")
    check("saved: settings folder cannot be made", c == 1 and "settings" in e.lower(), o + e)

    # Limits: the file keeps a limit up to 2147483647; a larger one is refused before anything is kept.
    big = os.path.join(work, "big")
    c, o, e = run(app, *base, "--settings", big, "--search", "team", "--limit", "3000000000", "--save-search", "Big")
    check("saved: a limit past the int range is refused", c == 2 and read(os.path.join(big, FILE)) is None, o + e)
    c, o, e = run(app, *base, "--settings", big, "--search", "team", "--limit", "2147483647", "--save-search", "Big")
    c2, o2, e2 = run(app, "--settings", big, "--saved-searches", "--format", "tsv")
    check("saved: the largest limit is kept and read", c == 0 and c2 == 0 and o2.endswith("\t2147483647\n"),
          o + e + o2 + e2)

    # Backslashes, quotes and a tab in a filter come back as they went in.
    odd = os.path.join(work, "odd")
    where = 'name~a\\b"c\td'
    c, direct, e = run(app, *base, "--search", "player", "--where", where, "--format", "tsv")
    c2, o2, e2 = run(app, *base, "--settings", odd, "--search", "player", "--where", where, "--format", "tsv",
                     "--save-search", "Odd")
    c3, o3, e3 = run(app, *base, "--settings", odd, "--run-search", "Odd", "--format", "tsv")
    check("saved: a filter with \\, \" and a tab", c == 0 and c2 == 0 and c3 == 0 and o3 == direct
          and kept(os.path.join(odd, FILE))["searches"][0]["where"] == [where], repr(o3) + e + e2 + e3)

    # A file with two searches of one name is refused, and stays as it is.
    two = os.path.join(work, "two")
    os.makedirs(two)
    content = json.dumps({"saved_searches_version": 1, "searches": [
        {"name": "A", "kind": "team"}, {"name": "A", "kind": "player"}]}).encode()
    write(os.path.join(two, FILE), content)
    c, o, e = run(app, "--settings", two, "--saved-searches")
    c2, o2, e2 = run(app, *base, "--settings", two, "--search", "team", "--save-search", "B")
    check("saved: two searches with one name refused", c == 1 and "two searches with one name" in e and c2 == 1
          and read(os.path.join(two, FILE)) == content, o + e + o2 + e2)

    # Twelve programs that save at one time keep all twelve searches, and leave no lock or new file behind.
    together = os.path.join(work, "together")
    import subprocess
    procs = [subprocess.Popen([app, *base, "--settings", together, "--search", "team", "--save-search", f"S{k}"],
                              stdout=subprocess.DEVNULL, stderr=subprocess.PIPE) for k in range(12)]
    codes = [p.wait() for p in procs]
    errors = [p.stderr.read().decode("utf-8", "replace") for p in procs]
    names = sorted(x["name"] for x in kept(os.path.join(together, FILE))["searches"])
    left = sorted(f for f in os.listdir(together) if f != FILE) if os.path.isdir(together) else ["no folder"]
    check("saved: twelve saves at one time", codes == [0] * 12 and names == sorted(f"S{k}" for k in range(12))
          and left == [], repr((codes, names, left, [x for x in errors if x])))

    # BOSMAN_SETTINGS names the settings folder when --settings is not given.
    own = os.path.join(work, "own")
    r = subprocess.run([app, *base, "--search", "team", "--save-search", "Own"], capture_output=True,
                       env=dict(os.environ, BOSMAN_SETTINGS=own))
    check("saved: BOSMAN_SETTINGS", r.returncode == 0 and os.path.isfile(os.path.join(own, FILE)),
          r.stderr.decode("utf-8", "replace"))

    # The default settings folder, per system: macOS Library/Application Support, Windows %APPDATA%, Linux
    # $XDG_CONFIG_HOME.
    home = os.path.join(work, "home")
    os.makedirs(home)
    env = dict(os.environ, HOME=home, XDG_CONFIG_HOME=os.path.join(home, ".config"), APPDATA=os.path.join(home, "AppData"))
    env.pop("BOSMAN_SETTINGS", None)
    r = subprocess.run([app, *base, "--search", "team", "--save-search", "Teams"], capture_output=True, env=env)
    found = [os.path.relpath(os.path.join(p, f), home).replace("\\", "/") for p, _, fs in os.walk(home)
             for f in fs if f == FILE]
    # BOSMAN_TEST_SYSTEM names the system of the app when it is not the system of this script (Wine: windows).
    system = os.environ.get("BOSMAN_TEST_SYSTEM") or {"darwin": "mac", "win32": "windows"}.get(sys.platform, "linux")
    want = {"mac": "Library/Application Support/Bosman Editor/", "windows": "AppData/Bosman Editor/",
            "linux": ".config/bosman-editor/"}[system] + FILE
    if system == "windows" and os.environ.get("BOSMAN_TEST_SYSTEM"):
        # Wine sets APPDATA itself, so the file is in the Wine folder of the user; the check is that it is made.
        check("saved: default settings folder (Wine)", r.returncode == 0, r.stderr.decode("utf-8", "replace"))
    else:
        check("saved: default settings folder", r.returncode == 0 and found == [want],
              repr(found) + r.stderr.decode("utf-8", "replace"))


def main(argv):
    if len(argv) != 3:
        print(__doc__)
        return 2
    app, schema_path = argv[1], argv[2]
    schema = json.load(open(schema_path))
    work = tempfile.mkdtemp(prefix="bosman-saved-test-")
    try:
        tests(app, schema_path, schema, work)
    finally:
        shutil.rmtree(work, ignore_errors=True)
    print("PASS" if not cli_test.failures else f"FAIL: {len(cli_test.failures)} checks")
    return 0 if not cli_test.failures else 1


if __name__ == "__main__":
    sys.exit(main(sys.argv))
