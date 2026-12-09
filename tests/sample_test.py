#!/usr/bin/env python3
"""Compares the app's dump of a save or a database with the game's own values (tools/make_game_sample.py).

Usage:
    python3 tests/sample_test.py <bosman-editor-cli> <schema.json> --save <file> <expected.tsv> <md5>
    python3 tests/sample_test.py <bosman-editor-cli> <schema.json> --database <folder> <expected.tsv> <md5>

<md5> is the MD5 of the save, or of index.dat of the database, that the expected values come from. A missing file
skips the test (exit 77). A file with another MD5 fails, because the expected values are for one file only.

The app dumps each sampled row with --format tsv. Every field must have the expected value, with one allowance: when
the game holds no record (expected "none"), the app may print "out:N" for a value N of the file outside the rows,
as the game drops such values (schema.json, type "link"). The expected files hold no "out" value: a game pointer
outside its target table would hide a wrong target, so tools/make_game_sample.py refuses one.
"""
import hashlib
import os
import subprocess
import sys

SKIP = 77


def md5(path):
    h = hashlib.md5()
    with open(path, "rb") as f:
        for block in iter(lambda: f.read(1 << 20), b""):
            h.update(block)
    return h.hexdigest()


def same(expected, got):
    if expected == got:
        return True
    e, g = expected.split(" "), got.split(" ")
    return len(e) == len(g) and all(a == b or (a == "none" and b.startswith("out:")) for a, b in zip(e, g))


def main(argv):
    if len(argv) != 7 or argv[3] not in ("--save", "--database"):
        print(__doc__)
        return 2
    app, schema, mode, path, expected_path, want = argv[1:]
    if not path:
        print("skip: no file given (BOSMAN_TEST_SAVE or BOSMAN_TEST_DATA)")
        return SKIP
    check = os.path.join(path, "index.dat") if mode == "--database" else path
    if not os.path.exists(check):
        print(f"skip: {check} is missing")
        return SKIP
    if md5(check) != want:
        print(f"FAIL  {check} has MD5 {md5(check)}, the expected values are for {want}")
        return 1
    expected = {}
    for line in open(expected_path, encoding="utf-8"):
        if line.startswith("#"):
            continue
        table, row, field, value = line.rstrip("\n").split("\t", 3)
        expected.setdefault((table, int(row)), []).append((field, value))
    cmd = [app, "--schema", schema, mode, path, "--format", "tsv"]
    for table, row in expected:
        cmd += ["--dump", table, str(row)]
    r = subprocess.run(cmd, capture_output=True)
    if r.returncode != 0:
        print(r.stdout.decode("utf-8", "replace")[-2000:] + r.stderr.decode("utf-8", "replace")[-2000:])
        print(f"FAIL  the app ended with code {r.returncode}")
        return 1
    got, key = {}, None
    for line in r.stdout.decode("utf-8").splitlines():
        if line.startswith("# "):
            table, row = line[2:].split(" ")
            key = (table, int(row))
            got[key] = {}
        elif line:
            field, _, value = line.partition("\t")
            got[key][field] = value
    wrong = 0
    for key, fields in expected.items():
        for field, value in fields:
            have = got.get(key, {}).get(field)
            if have is None or not same(value, have):
                wrong += 1
                if wrong <= 20:
                    print(f"FAIL  {key[0]} {key[1]} {field}: game {value!r}, app {have!r}")
    total = sum(len(v) for v in expected.values())
    if wrong:
        print(f"FAIL  {wrong} of {total} values differ")
        return 1
    print(f"PASS  {total} values of {len(expected)} rows equal the game's")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
