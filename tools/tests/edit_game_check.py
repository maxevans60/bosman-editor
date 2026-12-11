#!/usr/bin/env python3
"""Edit mode against the game (spec slice 9, Q649): each type of edit loads in the game and plays a turbo season with
no error box.

Usage:
    python3 tools/tests/edit_game_check.py <bosman-editor-cli> <schema.json> <game program> <game folder>
        <game repo> <save> --keep <folder> [--year 2008] [--rows 200] [--only <set>,...] [--dry-run]
        [--window <bosman-editor>]

<save> is a July checkpoint of the game release of the schema (for example cp-2008.sav of the 0.8.4 turbo 6 sweep,
with its .shapes notes beside it). <game repo> is the game's checkout: the check plays the game with its own season
tools (tests/seasons/soak_run.py and fanout_run.py). The edit sets:
    players    abilities, reputations, relative and other attributes and positions of --rows players
    people     the value of --rows staff, the abilities and reputations of --rows non-players
    clubs      reputation and training facilities of --rows clubs, and their finance balance, three at the limits
    contracts  wage, fees, bonuses (some none) and end date of --rows contracts, two wages at the limits
    twice      players, then clubs and contracts on the result: an edit of an edited save (count 2)
    moves      --rows / 2 player moves (--move): into and out of the human manager's club, reserves of a linked
               side, a reserve to the club of his contract, and players of any club to clubs of a league
    window     with --window <bosman-editor> only: the window program makes the edits (spec slice 12) through its
               edit script (BOSMAN_UI_SCRIPT, src/ui/tour.cpp), with the code of its typing and clicks: abilities,
               attributes, positions, a mental value, wage and contract end of --rows / 10 players, reputation,
               training facilities and balance of 5 clubs, and 3 moves. The load and season checks are those of
               the other sets, and the game's daily checks must print nothing, as for moves.
For each set the check runs the app (every change, one file), then:
    - the save it read is unchanged byte for byte (md5)
    - load: the game loads the edited save and saves at once (day 0, no box). The app reads the game's save: every
      edited field holds the edited value, and the edited part is the same bytes
    - season: the edited save is the checkpoint of a fan-out leg of one season at RECOMP_TURBO=6 with RECOMP_CHECKS=1
      (fanout_run.py): no box, no net line, exit 0, a July save, which holds the same edited part
    - moves only: the set holds moves into and out of the human club and moves of reserves. After the load each moved
      player is in one club squad, the new club's, in one place, and his staff record and contract name the new
      club; the game's load repair of squads (F322) prints nothing, and its save holds the same edited part. In the
      season the game's daily checks (RECOMP_CHECKS: squad_twice, contract_no_club and the others) print nothing. The
      load leg runs no daily checks: it saves at day 0. Before the games, a move into a squad that holds the player
      already is refused, writes no file and leaves the save as it was.
With --dry-run the check writes the edited saves and checks them with the app, and plays no game.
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
SETS = ("players", "people", "clubs", "contracts", "twice", "moves")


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


def dump_all(app, save, table, rows):
    return {r: v for (_, r), v in app.dump(save, [(table, r) for r in rows]).items()}


def link(v):
    """The row of a link as a dump prints it, or None."""
    return int(v) if v.lstrip("-").isdigit() and int(v) >= 0 else None


def move_set(app, save, rows, rnd):
    """[("move", staff, club, old club)] of the moves set: players the app accepts, to clubs of a league with room."""
    t = app.tables(save)
    staff_rows, club_rows = t["staff"], app.parts(save)["club.dat"] // 581
    # The human managers are the last 16 staff rows; their clubs.
    humans = {link(v["club"]) for v in dump_all(app, save, "staff", range(staff_rows - 16, staff_rows)).values()}
    humans.discard(None)
    # People with business open in the game: the app refuses them.
    busy = set()
    for table, f in (("contract.dat/offers", "staff"), ("contract.dat/held_offers", "staff"),
                     ("contract.dat/decision_dates", "staff"), ("contract.dat/squad_status_offers", "player")):
        busy |= {link(v[f]) for v in dump_all(app, save, table, range(t.get(table, 0))).values()}
    clubs = dump_all(app, save, "club", range(club_rows))
    squads = {c: v["squad"].split() for c, v in clubs.items()}
    room = {c: squads[c].count("none") for c in clubs}
    league = [c for c, v in clubs.items() if link(v["nation"]) is not None and link(v["division"]) is not None
              and room[c] >= 3 and c not in humans]
    # Candidates: a sample of all people and every player of the human clubs.
    pick = set(rnd.sample(range(staff_rows - 16), min(staff_rows - 16, 6000)))
    for h in humans:
        pick |= {int(x) for x in squads[h] if x.isdigit() and int(x) < staff_rows}
    people = dump_all(app, save, "staff", sorted(pick))
    ok = {r: v for r, v in people.items() if link(v["player"]) is not None and link(v["club"]) is not None and
          link(v["club"]) < club_rows and v["club_job"] == "11" and v["loan"] == "none" and
          link(v["contract"]) is not None and r not in busy}
    deals = dump_all(app, save, "contract.dat/contracts", sorted({link(v["contract"]) for v in ok.values()}))
    reserves, plain = [], []
    for r, v in sorted(ok.items()):
        k = deals[link(v["contract"])]
        flags = int(k["type_and_flags"])
        if flags & 0x3F == 6:
            continue
        if flags & 0x40:
            reserves.append((r, link(v["club"]), link(k["club"])))
        elif link(k["club"]) == link(v["club"]):
            plain.append((r, link(v["club"]), link(k["club"])))
    rnd.shuffle(reserves)
    rnd.shuffle(plain)
    moves, used = [], set()

    def add(r, old, to):
        if r in used or to is None or to == old or room.get(to, 0) <= 0 or str(r) in squads[to]:
            return False
        room[to] -= 1
        used.add(r)
        moves.append(("move", r, to, old))
        return True

    n = max(rows // 2, 20)
    for h in sorted(humans):
        for r, old, _ in plain[:max(0, min(5, room[h] - 1))]:    # into the human club, keeping one place free
            add(r, old, h)
        for r, old, _ in [p for p in plain if p[1] == h][:5]:   # out of it
            add(r, old, rnd.choice(league))
    for r, old, home in reserves[:2]:          # a reserve to the club of his contract
        if home in clubs and link(clubs[home]["nation"]) is not None:
            add(r, old, home)
    for r, old, _ in reserves[2:max(4, n // 5)]:
        add(r, old, rnd.choice(league))
    for r, old, _ in plain:
        if len(moves) >= n:
            break
        add(r, old, rnd.choice(league))
    return moves


def window_set(app, window, schema, save, out, folder, rows, rnd):
    """The window set: the window program writes out. Returns (exit code, changes, error): the changes as the
    window's edit script reports them, (table, row, field, value) and ("move", staff, club, old club)."""
    rc, o, err = app.run("--save", save, "--search", "player", "--where", "contract.wage>0", "--columns", "row",
                         "--format", "tsv")
    people = [int(x) for x in o.splitlines()[1:] if x.isdigit()]
    steps = [f"open {schema} save {save}", "mode edit", "kind player"]
    for r in rnd.sample(people, max(rows // 10, 5)):
        rc, o, err = app.run("--save", save, "--edit-fields", "player", str(r))
        f = {(line.split("\t")[0], line.split("\t")[2]): line.split("\t") for line in o.splitlines()[1:]}
        steps.append(f"select {r}")
        pa = rnd.randint(150, 200)
        steps += [f"type potential_ability {pa}", f"type current_ability {rnd.randint(100, pa)}"]
        steps += [f"type {n} {rnd.randint(5, 20)}" for n in rnd.sample(RATINGS, 3)]
        steps += [f"type {n} {rnd.randint(1, 20)}" for n in rnd.sample(PLAIN, 3) + rnd.sample(POSITIONS, 2)]
        steps.append(f"type determination {rnd.randint(1, 20)}")
        wage = f.get((C, "wage"))
        if wage and not wage[8]:
            steps.append(f"type wage {rnd.randint(0, 150000)}")
            start = app.dump(save, [(C, int(wage[1]))])[(C, int(wage[1]))]["start_date"]
            if start[:4].isdigit():
                steps.append(f"type end_date {rnd.randint(int(start[:4]) + 1, int(start[:4]) + 10)}-06-30")
    moves = move_set(app, save, 6, rnd)[:3]
    for _, staff, club, _ in moves:
        steps += [f"select {staff}", f"move {club}"]
    t = app.tables(save)
    fin = app.dump(save, [("finance", r) for r in range(t["finance"])])
    by_club = {int(v["club"]): r for (_, r), v in fin.items() if v["club"].lstrip("-").isdigit()}
    club_rows = app.parts(save)["club.dat"] // 581
    steps.append("kind team")
    for c in rnd.sample([c for c in range(club_rows) if c in by_club], 5):
        steps += [f"select {c}", f"type reputation {rnd.randint(1, 10000)}", f"type unknown_07f {rnd.randint(1, 20)}",
                  f"type balance {rnd.randint(-5000000, 200000000)}"]
    steps += ["check", f"write {out}"]
    script = os.path.join(folder, "window-script.txt")
    with open(script, "w", encoding="utf-8") as h:
        h.write("\n".join(steps) + "\n")
    r = subprocess.run([window], env=dict(os.environ, BOSMAN_UI_SCRIPT=script, SDL_VIDEODRIVER="dummy"),
                       capture_output=True, timeout=1800)
    lines = open(script + ".out", encoding="utf-8").read().splitlines() if os.path.exists(script + ".out") else []
    changes = {}
    for line in lines:
        if line.startswith("change "):
            tb, row, field, value = line[7:].split("\t")
            changes[(tb, int(row), field)] = value  # the last value of a field is the one written
    written = any(line.startswith("written ") for line in lines)
    bad = [line for line in lines if line.startswith(("refused", "check refused", "no field", "unknown"))]
    if r.returncode or not written or bad:
        return 1, [], f"window exit {r.returncode}: {bad[:3] or lines[-3:]}"
    return 0, [(tb, row, field, v) for (tb, row, field), v in changes.items()] + list(moves), ""


def run_edit(app, src, out, changes):
    args = ["--save", src, "--out", out]
    for c in changes:
        if c[0] == "move":
            args += ["--move", str(c[1]), str(c[2])]
        else:
            t, r, f, v = c
            args += ["--set", t, str(r), f"{f}={v}"]
    return app.run(*args)


def check_moves(app, saved, moves):
    """The moves as a save holds them: a text for each one that is wrong. Every club squad is read."""
    people = dump_all(app, saved, "staff", sorted({m[1] for m in moves}))
    clubs = dump_all(app, saved, "club", range(app.parts(saved)["club.dat"] // 581))
    deals = dump_all(app, saved, "contract.dat/contracts",
                     sorted({link(v["contract"]) for v in people.values() if link(v["contract"]) is not None}))
    wrong = []
    for _, r, to, old in moves:
        v = people[r]
        k = deals.get(link(v["contract"]), {})
        here = clubs[to]["squad"].split().count(str(r))
        places = sum(c["squad"].split().count(str(r)) for c in clubs.values())
        if link(v["club"]) != to or link(k.get("club", "none")) != to or here != 1 or places != 1:
            wrong.append(f"staff {r}: club {v['club']}, contract club {k.get('club')}, {here} places at {to}, "
                         f"{places} in all club squads (old club {old})")
    return wrong


def move_kinds(app, save, moves):
    """How many moves of each kind the set holds: into and out of a human club, and of reserves."""
    t = app.tables(save)
    humans = {link(v["club"]) for v in dump_all(app, save, "staff", range(t["staff"] - 16, t["staff"])).values()}
    people = dump_all(app, save, "staff", sorted({m[1] for m in moves}))
    deals = dump_all(app, save, "contract.dat/contracts", sorted({link(v["contract"]) for v in people.values()}))
    reserve = sum(1 for m in moves if int(deals[link(people[m[1]]["contract"])]["type_and_flags"]) & 0x40)
    return {"into the human club": sum(m[2] in humans for m in moves),
            "out of the human club": sum(m[3] in humans for m in moves), "reserves": reserve}


def game_lines(folder):
    """The lines of the game's load repair and daily checks in the stderr files under a folder."""
    out = []
    for root, _, files in os.walk(folder):
        for f in files:
            if f == "stderr.txt":
                with open(os.path.join(root, f), errors="replace") as h:
                    out += [line.strip() for line in h if "check failed" in line or "load repair" in line]
    return out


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
    window = arg(argv, "--window")
    dry = "--dry-run" in argv
    if dry:
        argv.remove("--dry-run")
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
    sets = only.split(",") if only else list(SETS) + (["window"] if window else [])
    if "window" in sets and not window:
        print("The window set needs --window <bosman-editor>.")
        return 2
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
        elif name == "moves":
            changes = move_set(app, save, rows, rnd)
            kinds = move_kinds(app, save, changes)
            if not changes or not all(kinds.values()):
                fails.append(f"moves: the set lacks a kind of move: {kinds}")
                note(f"FAIL  moves: the set lacks a kind of move: {kinds}")
                continue
            note(f"ok    moves: the set holds {len(changes)} moves, {kinds}")
            rc, o, err = run_edit(app, save, out, changes)
            if rc == 0:
                wrong = check_moves(app, out, changes)
                if wrong:
                    fails.append(f"moves: the app's save does not hold {len(wrong)} moves")
                    note(f"FAIL  moves: the app's save does not hold {len(wrong)} moves, first {wrong[:3]}")
            # A move into a squad that holds the player already: his own club.
            r, old = changes[0][1], changes[0][3]
            bad = os.path.join(folder, "refused.sav")
            rc2, o2, e2 = run_edit(app, save, bad, [("move", r, old, old)])
            if rc2 == 1 and "1225" in e2 and not os.path.exists(bad) and md5(save) == before:
                note(f"ok    moves: a move of staff {r} into the squad that holds him (club {old}) is refused and "
                     f"writes no file")
            else:
                fails.append("moves: the duplicate move was not refused")
                note(f"FAIL  moves: a move into the squad that holds the player: exit {rc2}, {e2.strip()[:300]}")
        elif name == "window":
            rc, changes, err = window_set(app, window, schema, save, out, folder, rows, rnd)
            if rc == 0:
                wrong = check_moves(app, out, [c for c in changes if c[0] == "move"])
                if wrong:
                    fails.append(f"window: the window's save does not hold {len(wrong)} moves")
                    note(f"FAIL  window: the window's save does not hold {len(wrong)} moves, first {wrong[:3]}")
        else:
            changes = edit_set(name, app, save, rows, rnd)
            rc, o, err = run_edit(app, save, out, changes)
        if rc:
            fails.append(f"{name}: the app refused: {err.strip()[:400]}")
            note(f"FAIL  {name}: the app refused: {err.strip()[:400]}")
            continue
        if os.path.exists(save + ".shapes"):
            shutil.copyfile(save + ".shapes", out + ".shapes")
        with open(os.path.join(folder, "changes.tsv"), "w") as f:  # a move is: move, staff, club, old club
            for c in changes:
                f.write("\t".join(map(str, c)) + "\n")
        made[name] = (out, changes)
        note(f"ok    {name}: {len(changes)} changes written to {out}")
    if md5(save) != before:
        fails.append("the save the app read changed")
        note("FAIL  the save the app read changed")
    else:
        note("ok    the save the app read is unchanged byte for byte")
    if dry:
        with open(os.path.join(keep, "check.txt"), "w") as f:
            f.write("\n".join(lines) + "\n")
        print(f"{len(fails)} failures (dry run, no game)" if fails else "all passed (dry run, no game)")
        return 1 if fails else 0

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
            elif name == "moves":
                moves = [c for c in changes if c[0] == "move"]
                wrong = check_moves(app, saved, moves)
                said = game_lines(os.path.join(keep, name, "load"))
                if part_bytes(saved, edited_name, repo) != part_bytes(out, edited_name, repo):
                    wrong.append(f"the game's save does not hold the same {edited_name}")
                if wrong or said:
                    fails.append(f"{name} load: {len(wrong)} moves differ, {len(said)} game lines")
                    note(f"FAIL  {name} load: {len(wrong)} moves differ, first {wrong[:3]}; game lines {said[:3]}")
                else:
                    note(f"ok    {name} load: the game loaded the save in {took:.0f} s with no box and no repair, and "
                         f"its save holds all {len(moves)} moves")
            else:
                moves = [c for c in changes if c[0] == "move"]
                changes = [c for c in changes if c[0] != "move"]
                want = expected(changes)
                got = app.dump(saved, sorted(want))
                wrong = [(k, f, v, got.get(k, {}).get(f)) for k, fv in sorted(want.items()) for f, v in fv.items()
                         if got.get(k, {}).get(f) != v]
                # The rating bytes: the game's save holds the bytes the app wrote (tests/edit_test.py proves that
                # each byte gives the rating asked for).
                src_bytes = app.dump(out, sorted({(t, r) for t, r, f, v in changes if f in RATINGS}))
                got_bytes = app.dump(saved, sorted(src_bytes))
                moved = [k for k in src_bytes if any(src_bytes[k][f] != got_bytes[k][f] for f in RATINGS)]
                if moves:
                    wrong += check_moves(app, saved, moves)
                    wrong += [f"game line: {g}" for g in game_lines(os.path.join(keep, name, "load"))]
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
            elif name in ("moves", "window") and game_lines(os.path.join(keep, name, "fan")):
                said = game_lines(os.path.join(keep, name, "fan"))
                fails.append(f"{name} season: {len(said)} check lines")
                note(f"FAIL  {name} season: the game's checks printed {len(said)} lines, first {said[:3]}")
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
