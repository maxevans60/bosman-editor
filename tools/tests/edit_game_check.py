#!/usr/bin/env python3
"""Edit mode against the game (spec slice 9, Q649): each type of edit loads in the game and plays a turbo season with
no error box.

Usage:
    python3 tools/tests/edit_game_check.py <bosman-editor-cli> <schema.json> <game program> <game folder>
        <game repo> <save> --keep <folder> [--year 2008] [--rows 200] [--only <set>,...]

<save> is a July checkpoint of the game release of the schema (for example cp-2008.sav of the 0.8.4 turbo 6 sweep,
with its .shapes notes beside it). <game repo> is the game's checkout: the check plays the game with its own season
tools (tests/seasons/soak_run.py and fanout_run.py). The edit sets:
    players    abilities, reputations, relative and other attributes and positions of --rows players
    people     the value of --rows staff, the abilities and reputations of --rows non-players
    clubs      reputation and training facilities of --rows clubs, and their finance balance, three at the limits
    contracts  wage, fees, bonuses (some none) and end date of --rows contracts, two wages at the limits
    twice      players, then clubs and contracts on the result: an edit of an edited save (count 2)
For each set the check runs the app (every change, one file), then:
    - the save it read is unchanged byte for byte (md5)
    - load: the game loads the edited save and saves at once (day 0, no box). The app reads the game's save: every
      edited field holds the edited value, and the edited part is the same bytes
    - season: the edited save is the checkpoint of a fan-out leg of one season at RECOMP_TURBO=6 with RECOMP_CHECKS=1
      (fanout_run.py): no box, no net line, exit 0, a July save, which holds the same edited part
Each game waits for the fan-out start gate (load, games, disk). Exit code 0 when every check passes, 1 on a failure,
77 when a path is missing. The keep folder holds the edited saves, the leg folders and check.txt.
"""
import concurrent.futures
import hashlib
import json
import os
import random
import shutil
import struct
import subprocess
import sys
import time

SKIP = 77
SETS = ("players", "people", "clubs", "contracts", "twice")


def arg(argv, name, default=None):
    if name in argv:
        k = argv.index(name)
        v = argv[k + 1]
        del argv[k:k + 2]
        return v
    return default


def md5(path):
    h = hashlib.md5()
    with open(path, "rb") as f:
        for block in iter(lambda: f.read(1 << 24), b""):
            h.update(block)
    return h.hexdigest()


class App:
    def __init__(self, cli, schema):
        self.cli, self.schema = cli, schema

    def run(self, *args):
        r = subprocess.run([self.cli, "--schema", self.schema, *args], capture_output=True)
        return r.returncode, r.stdout.decode("utf-8", "replace"), r.stderr.decode("utf-8", "replace")

    def tables(self, save):
        rc, out, err = self.run("--save", save, "--tables", "--format", "tsv")
        if rc:
            raise SystemExit(f"--tables: {err}")
        rows = {}
        for line in out.splitlines()[1:]:
            c = line.split("\t")
            rows[c[0]] = int(c[1])
        return rows

    def parts(self, save):
        rc, out, err = self.run("--save", save, "--parts", "--format", "tsv")
        if rc:
            raise SystemExit(f"--parts: {err}")
        return {c[0]: int(c[1]) for c in (line.split("\t") for line in out.splitlines()[1:]) if len(c) > 1}

    def dump(self, save, rows):
        """{(table, row): {field: value}} of many rows in one run."""
        got = {}
        for k in range(0, len(rows), 400):
            args = ["--save", save, "--format", "tsv"]
            for t, r in rows[k:k + 400]:
                args += ["--dump", t, str(r)]
            rc, out, err = self.run(*args)
            if rc:
                raise SystemExit(f"--dump: {err}")
            key = None
            for line in out.splitlines():
                if line.startswith("# "):
                    t, r = line[2:].rsplit(" ", 1)
                    key = (t, int(r))
                    got[key] = {}
                elif line and key:
                    f, _, v = line.partition("\t")
                    got[key][f] = v
        return got


RATINGS = ["anticipation", "crossing", "decisions", "dribbling", "finishing", "heading", "passing", "tackling"]
PLAIN = ["acceleration", "pace", "stamina", "strength", "bravery", "work_rate", "left_foot", "right_foot"]
POSITIONS = ["goalkeeper", "defender", "midfielder", "attacker", "left_side", "free_role"]
C = "contract.dat/contracts"


def edit_set(name, app, save, rows, rnd):
    """[(table, row, field, value)] of one set, and the values the game's save must show ({(table, row): {field: text}})."""
    t = app.tables(save)
    changes = []
    if name in ("players", "twice"):
        for r in rnd.sample(range(t["player"]), rows):
            pa = rnd.randint(1, 200)
            changes += [("player", r, "potential_ability", pa), ("player", r, "current_ability", rnd.randint(1, pa)),
                        ("player", r, "current_reputation", rnd.randint(1, 10000)),
                        ("player", r, "world_reputation", rnd.choice([1, 10000, rnd.randint(1, 10000)]))]
            # A rating from 5 to 20 fits any ability from 1 to 200 (at ability 200 the lowest byte gives 4).
            changes += [("player", r, f, rnd.randint(5, 20)) for f in rnd.sample(RATINGS, 3)]
            changes += [("player", r, f, rnd.choice([1, 20, rnd.randint(1, 20)])) for f in rnd.sample(PLAIN, 3)]
            changes += [("player", r, f, rnd.randint(1, 20)) for f in rnd.sample(POSITIONS, 2)]
    if name == "people":
        for r in rnd.sample(range(t["staff"]), rows):
            changes.append(("staff", r, "value", rnd.choice([0, 500000000, rnd.randint(0, 20000000)])))
        for r in rnd.sample(range(t["non_player"]), rows):
            pa = rnd.randint(1, 200)
            changes += [("non_player", r, "potential_ability", pa), ("non_player", r, "current_ability",
                                                                     rnd.randint(1, pa)),
                        ("non_player", r, "home_reputation", rnd.randint(1, 10000))]
    if name in ("clubs", "twice"):
        # Clubs of club.dat (not national teams); a finance row links its club.
        club_rows = app.parts(save)["club.dat"] // 581
        fin = app.dump(save, [("finance", r) for r in range(t["finance"])])
        by_club = {int(v["club"]): r for (_, r), v in fin.items() if v["club"].lstrip("-").isdigit()}
        picked = rnd.sample([c for c in range(club_rows) if c in by_club], rows)
        for k, c in enumerate(picked):
            changes += [("club", c, "reputation", rnd.choice([1, 10000, rnd.randint(1, 10000)])),
                        ("club", c, "unknown_07f", rnd.randint(1, 20))]
            balance = [-2147483647, 17000000000, 0][k] if k < 3 else rnd.randint(-5000000, 200000000)
            changes.append(("finance", by_club[c], "balance", balance))
    if name in ("contracts", "twice"):
        # Contracts of a person (staff link 0 or more) that are not loans.
        n = t[C]
        sample = app.dump(save, [(C, r) for r in rnd.sample(range(n), min(n, rows * 3))])
        # The app takes an end at most 10 years after the start, so a row must reach 2010 within that cap.
        good = [r for (_, r), v in sorted(sample.items()) if v["staff"] not in ("none", "-1") and v["type"] != "loan"
                and int(v["start_date"][:4]) + 10 >= 2010]
        for k, r in enumerate(good[:rows]):
            last = min(2014, int(sample[(C, r)]["start_date"][:4]) + 10)
            wage = [0, 2000000][k] if k < 2 else rnd.randint(0, 150000)
            changes += [(C, r, "wage", wage), (C, r, "signing_on_fee", rnd.randint(0, 5000000)),
                        (C, r, "goal_bonus", rnd.choice(["none", rnd.randint(0, 50000)])),
                        (C, r, "clean_sheet_bonus", rnd.choice(["none", rnd.randint(0, 50000)])),
                        (C, r, "end_date", f"{rnd.randint(2010, last)}-06-30")]
            if sample[(C, r)].get("clauses"):        # a release clause fee needs a clause in the contract
                changes.append((C, r, "release_clause_fee", rnd.choice([0, 500000000, rnd.randint(0, 50000000)])))
    return changes


def run_edit(app, src, out, changes):
    args = ["--save", src, "--out", out]
    for t, r, f, v in changes:
        args += ["--set", t, str(r), f"{f}={v}"]
    return app.run(*args)


def expected(changes):
    """The value text each edited field must show in a dump, the last change of a field winning. A rating is a byte
    that the app worked out, so the check compares its byte in place of a value (ratings are left out here)."""
    want = {}
    for t, r, f, v in changes:
        if f not in RATINGS:
            want.setdefault((t, r), {})[f] = str(v)
    return want


def main(argv):
    keep = arg(argv, "--keep")
    year = int(arg(argv, "--year", "2008"))
    rows = int(arg(argv, "--rows", "200"))
    only = arg(argv, "--only")
    if len(argv) != 7 or not keep:
        print(__doc__)
        return 2
    cli, schema, program, game, repo, save = argv[1:7]
    for p in (cli, schema, program, game, repo, save):
        if not os.path.exists(p):
            print(f"SKIP  {p} is missing")
            return SKIP
    sys.path[:0] = [os.path.join(repo, d) for d in ("tests/seasons", "tests/fixtures", "tests/smoke", "tools/save")]
    import fanout_run as fr  # noqa: E402  (the game's own season tools)
    import soak_run as sr  # noqa: E402
    os.makedirs(keep, exist_ok=True)
    app = App(cli, schema)
    sets = only.split(",") if only else list(SETS)
    lines, fails = [], []

    def note(s):
        lines.append(s)
        print(s, flush=True)

    before = md5(save)
    edited_name = json.load(open(schema))["save"]["edited_part"]["part"]
    made = {}
    for name in sets:
        rnd = random.Random(f"{name}-{year}")
        folder = os.path.join(keep, name)
        if os.path.exists(folder):
            shutil.rmtree(folder)
        os.makedirs(os.path.join(folder, "ckpt"))
        out = os.path.join(folder, "ckpt", f"cp-{year}.sav")
        if name == "twice":
            first = os.path.join(folder, "first.sav")
            ch1 = edit_set("players", app, save, rows, rnd)
            rc, o, e = run_edit(app, save, first, ch1)
            ch2 = []
            if rc == 0:
                ch2 = edit_set("clubs", app, first, rows, rnd) + edit_set("contracts", app, first, rows, rnd)
            rc2, o2, e2 = run_edit(app, first, out, ch2) if rc == 0 else (1, "", "")
            changes, rc, err = ch1 + ch2, rc or rc2, e + e2
        else:
            changes = edit_set(name, app, save, rows, rnd)
            rc, o, err = run_edit(app, save, out, changes)
        if rc:
            fails.append(f"{name}: the app refused: {err.strip()[:400]}")
            note(f"FAIL  {name}: the app refused: {err.strip()[:400]}")
            continue
        if os.path.exists(save + ".shapes"):
            shutil.copyfile(save + ".shapes", out + ".shapes")
        with open(os.path.join(folder, "changes.tsv"), "w") as f:
            for c in changes:
                f.write("\t".join(map(str, c)) + "\n")
        made[name] = (out, changes)
        note(f"ok    {name}: {len(changes)} changes written to {out}")
    if md5(save) != before:
        fails.append("the save the app read changed")
        note("FAIL  the save the app read changed")
    else:
        note("ok    the save the app read is unchanged byte for byte")

    o = dict(program=os.path.abspath(program), game=os.path.abspath(game), first=year, last=year + 1, seed=1,
             timeout=3600, keep=keep)
    oo = fr.options(o)

    def load(name):
        out, changes = made[name]
        work = os.path.join(keep, name, "load")
        shutil.rmtree(work, ignore_errors=True)
        os.makedirs(work)
        fr.gate(keep)
        code, took, box = sr.load_leg(oo, work, out, "0")
        return code, took, box, os.path.join(work, "user", "samesave.sav")

    def season(name):
        folder = os.path.join(keep, name)
        fan = os.path.join(folder, "fan")
        shutil.rmtree(fan, ignore_errors=True)
        r = subprocess.run([sys.executable, os.path.join(repo, "tests/seasons/fanout_run.py"), program, game,
                            "--checkpoints", os.path.join(folder, "ckpt"), "--keep", fan, "--first", str(year),
                            "--last", str(year + 1), "--available", "--games", "1", "--timeout", "3600",
                            "--env", "RECOMP_TURBO=6", "--env", "RECOMP_CHECKS=1"],
                           capture_output=True, text=True, errors="replace")
        with open(os.path.join(folder, "fanout.out"), "w") as f:
            f.write(r.stdout + r.stderr)
        tsv = os.path.join(fan, "fanout.tsv")
        legs = [line.split("\t") for line in open(tsv).read().splitlines()[1:]] if os.path.exists(tsv) else []
        # The fan-out writes the July save of the leg as the next checkpoint.
        return r.returncode, legs, os.path.join(folder, "ckpt", f"cp-{year + 1}.sav")

    with concurrent.futures.ThreadPoolExecutor(min(6, 2 * len(made)) or 1) as pool:
        loads = {n: pool.submit(load, n) for n in made}
        seasons = {n: pool.submit(season, n) for n in made}
        for name in made:
            out, changes = made[name]
            code, took, box, saved = loads[name].result()
            if box or code or not os.path.exists(saved):
                fails.append(f"{name} load: code {code}, box {box}")
                note(f"FAIL  {name} load: code {code}, box {box!r}, save {'there' if os.path.exists(saved) else 'missing'}")
            else:
                want = expected(changes)
                got = app.dump(saved, sorted(want))
                wrong = [(k, f, v, got.get(k, {}).get(f)) for k, fv in sorted(want.items()) for f, v in fv.items()
                         if got.get(k, {}).get(f) != v]
                # The rating bytes: the game's save holds the bytes the app wrote (tests/edit_test.py proves that
                # each byte gives the rating asked for).
                src_bytes = app.dump(out, sorted({(t, r) for t, r, f, v in changes if f in RATINGS}))
                got_bytes = app.dump(saved, sorted(src_bytes))
                moved = [k for k in src_bytes if any(src_bytes[k][f] != got_bytes[k][f] for f in RATINGS)]
                if wrong or moved:
                    fails.append(f"{name} load: {len(wrong)} values and {len(moved)} rating rows differ")
                    note(f"FAIL  {name} load: {len(wrong)} values differ, first {wrong[:5]}; rating rows moved {moved[:5]}")
                else:
                    note(f"ok    {name} load: the game loaded the save in {took:.0f} s with no box, and its save holds "
                         f"all {sum(len(v) for v in want.values())} edited values and the edited ratings")
                same = part_bytes(saved, edited_name, repo) == part_bytes(out, edited_name, repo)
                if not same:
                    fails.append(f"{name} load: the edited part changed")
                    note(f"FAIL  {name} load: the game's save does not hold the same {edited_name}")
            rc, legs, july = seasons[name].result()
            leg = legs[0] if legs else None
            if rc or not leg or leg[2] != "ok":
                fails.append(f"{name} season: {leg}")
                note(f"FAIL  {name} season: fanout exit {rc}, leg {leg}")
            elif part_bytes(july, edited_name, repo) != part_bytes(out, edited_name, repo):
                fails.append(f"{name} season: the July save lost the edited part")
                note(f"FAIL  {name} season: the July save does not hold the same {edited_name}")
            else:
                note(f"ok    {name} season: {leg[1]} played at turbo 6 in {leg[3]} s with no box, and the July save "
                     f"holds the same edited part")
    with open(os.path.join(keep, "check.txt"), "w") as f:
        f.write("\n".join(lines) + "\n")
    print(f"{len(fails)} failures" if fails else "all passed")
    return 1 if fails else 0


def part_bytes(path, name, repo):
    if not os.path.exists(path):
        return None
    import savfile  # noqa: E402  (the game's own reader of the container)
    s = savfile.Sav(path)
    return s.read_member(name) if any(m.name == name for m in s.real_members()) else None


if __name__ == "__main__":
    sys.exit(main(sys.argv))
