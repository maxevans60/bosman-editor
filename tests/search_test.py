#!/usr/bin/env python3
"""Runs the app's searches on a save and compares the results with the game's values (tools/make_search_expected.py).

Usage:
    python3 tests/search_test.py <bosman-editor-cli> <schema.json> <save> <expected.json> <md5>

<md5> is the MD5 of the save that the expected results come from. A missing save skips the test (exit 77). A save
with another MD5 fails.

Checks:
- each search case: the rows found, their count and order (the app prints the row column as tsv);
- each CSV case: the app writes a CSV file, and its header and cells equal the expected ones;
- the shown attributes: attributes 1 to 31 of every player, as the game's own getter 0x543540 gives them;
- each compare case: the app's comparison, as CSV, holds the expected column, the two values and the difference of
  two numbers on each line;
- the wages: every player's and staff member's contract and loan contract (their rows) and both wages, against the
  game's own links ([0xae2d0c]) and the wage of the contract that the game's get_contract 0x4cf5a0 returns;
- scout lists: each --pls file holds the players found, sorted by row and each once, and the file of the best 20
  equals pls-argentina20-game.pls (beside the expected file) byte for byte but the owner name. The game wrote that
  file with its own Save As after it loaded the app's list into the Short List of the save; the game writes the
  human manager's name as the owner, which the save's name tables do not hold.
"""
import struct
import csv
import hashlib
import io
import json
import os
import subprocess
import sys
import tempfile

SKIP = 77
failures = []


def check(name, ok, detail=""):
    if not ok:
        print(f"FAIL  {name}: {detail}")
        failures.append(name)


def md5_file(path):
    h = hashlib.md5()
    with open(path, "rb") as f:
        for block in iter(lambda: f.read(1 << 20), b""):
            h.update(block)
    return h.hexdigest()


def search_args(c):
    args = ["--search", c["kind"]]
    for w in c["where"]:
        args += ["--where", w]
    if c.get("sort"):
        args += ["--sort", c["sort"]]
    if c.get("limit") is not None:
        args += ["--limit", str(c["limit"])]
    return args


def run(base, args):
    r = subprocess.run(base + args, capture_output=True)
    return r.returncode, r.stdout.decode("utf-8"), r.stderr.decode("utf-8", "replace")


def main(argv):
    if len(argv) != 6:
        print(__doc__)
        return 2
    app, schema, save, expected_path, want = argv[1:]
    if not save or not os.path.exists(save):
        print(f"skip: the save {save!r} is missing")
        return SKIP
    if md5_file(save) != want:
        print(f"FAIL  {save} has MD5 {md5_file(save)}, the expected results are for {want}")
        return 1
    expected = json.load(open(expected_path, encoding="utf-8"))
    base = [app, "--schema", schema, "--save", save]

    for c in expected["cases"]:
        code, out, err = run(base, search_args(c) + ["--columns", "row", "--format", "tsv"])
        if code != 0:
            check(c["name"], False, f"exit {code}: {err.strip()}")
            continue
        lines = out.splitlines()
        if not lines or lines[0] != "row":
            check(c["name"], False, f"no header: {lines[:1]}")
            continue
        rows = [int(x) for x in lines[1:]]
        text = "".join(f"{r}\n" for r in rows)
        ok = len(rows) == c["count"] and hashlib.md5(text.encode()).hexdigest() == c["md5"]
        ok = ok and rows[:len(c["rows"])] == c["rows"]
        check(c["name"], ok, f"app {len(rows)} rows {rows[:8]}, game {c['count']} rows {c['rows'][:8]}")

    with tempfile.TemporaryDirectory() as tmp:
        for k, c in enumerate(expected["csv"]):
            path = os.path.join(tmp, f"result {k} é.csv")
            code, out, err = run(base, search_args(c) + ["--columns", c["columns"], "--csv", path])
            if code != 0 or not os.path.exists(path):
                check(c["name"], False, f"exit {code}: {err.strip()}")
                continue
            raw = open(path, "rb").read()
            check(c["name"] + " byte order mark", raw.startswith(b"\xef\xbb\xbf"), raw[:8])
            check(c["name"] + " line ends", raw.count(b"\r\n") == len(c["cells"]), "not one CRLF a row")
            cells = list(csv.reader(io.StringIO(raw.decode("utf-8-sig"), newline="")))
            check(c["name"] + " header", cells[:1] == c["cells"][:1], f"app {cells[:1]}, game {c['cells'][:1]}")
            bad = [(i, a, b) for i, (a, b) in enumerate(zip(cells, c["cells"])) if a != b]
            check(c["name"] + " cells", len(cells) == len(c["cells"]) and not bad,
                  f"{len(cells)} rows against {len(c['cells'])}; first difference {bad[:1]}")
            check(c["name"] + " message", f"{len(c['cells']) - 1} rows written to {path}" in out, out.strip())

        for k, c in enumerate(expected["compare"]):
            name = f"compare {c['kind']} {c['rows'][0]} {c['rows'][1]}"
            path = os.path.join(tmp, f"compare {k}.csv")
            code, out, err = run(base, ["--search", c["kind"], "--compare", str(c["rows"][0]), str(c["rows"][1]),
                                        "--csv", path])
            if code != 0:
                check(name, False, f"exit {code}: {err.strip()}")
                continue
            cells = list(csv.reader(io.StringIO(open(path, "rb").read().decode("utf-8-sig"), newline="")))
            check(name + " header", cells and cells[0][0] == "column" and cells[0][3] == "difference", cells[:1])
            got = cells[1:]
            bad = [(a, b) for a, b in zip(got, c["values"]) if a != b]
            check(name, len(got) == len(c["values"]) and not bad,
                  f"{len(got)} lines against {len(c['values'])}; first difference {bad[:1]}")

        # Every player's 31 shown attributes against the game's getter 0x543540.
        sh = expected["shown"]
        code, out, err = run(base, ["--search", "player", "--columns", "row," + ",".join(sh["columns"]),
                                    "--format", "tsv"])
        lines = out.splitlines()
        ok = code == 0 and hashlib.md5(out.encode()).hexdigest() == sh["md5"] and len(lines) - 1 == sh["count"]
        if not ok:
            got = {l.split("\t")[0]: l.split("\t")[1:] for l in lines[1:]}
            diff = [(r, got.get(r), v) for r, v in sh["sample"].items() if got.get(r) != [str(x) for x in v]]
            check("shown attributes", False, f"{len(lines) - 1} rows against {sh['count']}; sample differences "
                  f"{diff[:2]}")

        # Every person's wage against the game's.
        for kind, w in expected["wages"].items():
            code, out, err = run(base, ["--search", kind, "--columns", "row,contract,loan,contract.wage,loan.wage", "--format", "tsv"])
            lines = out.splitlines()
            ok = code == 0 and hashlib.md5(out.encode()).hexdigest() == w["md5"] and len(lines) - 1 == w["count"]
            if not ok:
                got = {l.split("\t")[0]: l.split("\t")[1:] for l in lines[1:]}
                diff = [(r, got.get(r), v) for r, v in w["sample"].items() if got.get(r) != v]
                check(f"{kind} wages", False, f"exit {code} {err.strip()}; {len(lines) - 1} rows against "
                      f"{w['count']}; sample differences {diff[:2]}")

        # Scout lists.
        head, owner = 0x16b, (0x6b, 0x6b + 201)
        for k, c in enumerate(expected["pls"]):
            path = os.path.join(tmp, f"list {k}.pls")
            code, out, err = run(base, search_args(c) + ["--pls", path])
            if code != 0 or not os.path.exists(path):
                check(c["name"], False, f"exit {code}: {err.strip()}")
                continue
            data = open(path, "rb").read()
            n = struct.unpack_from("<i", data, head + 4)[0]
            rows = [struct.unpack_from("<i", data, head + 8 + i * 0x2d + 0xc)[0] for i in range(n)]
            check(c["name"], rows == c["rows"], f"{len(rows)} rows {rows[:6]} against {len(c['rows'])} {c['rows'][:6]}")
            check(c["name"] + " message", f"{n} players written to {path}" in out, out.strip())
            if c.get("limit") == 20:
                game = open(os.path.join(os.path.dirname(expected_path), "pls-argentina20-game.pls"), "rb").read()
                # The game names a loaded list after its file: write it under the name the game read.
                named = os.path.join(tmp, "argentina20.pls")
                run(base, search_args(c) + ["--pls", named])
                mine = open(named, "rb").read()
                bad = [i for i in range(min(len(mine), len(game))) if mine[i] != game[i] and not owner[0] <= i < owner[1]]
                check(c["name"] + " equals the game's file", len(mine) == len(game) and not bad,
                      f"{len(mine)} bytes against {len(game)}; first differences at {bad[:5]}")

        # A text table of the same case prints the same rows as the tsv form.
        c = expected["cases"][0]
        code, out, err = run(base, search_args(c))
        check("text table", code == 0 and out.rstrip("\n").endswith(f"{c['count']} found of " +
                                                                    out.rstrip("\n").split(" found of ")[-1]),
              out[-200:])

    total = len(expected["cases"]) + len(expected["csv"]) + len(expected["compare"]) + len(expected["pls"])
    if failures:
        print(f"FAIL  {len(failures)} checks failed ({total} cases)")
        return 1
    print(f"PASS  {len(expected['cases'])} searches, {len(expected['csv'])} CSV files, "
          f"{len(expected['compare'])} comparisons, {len(expected['pls'])} scout lists, the wages of "
          f"{expected['wages']['player']['count']} players and {expected['wages']['staff']['count']} staff and the "
          f"31 shown attributes of {expected['shown']['count']} players equal the game's values")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
