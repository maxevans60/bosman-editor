#!/usr/bin/env python3
"""The database editor against the game (spec slice 11, Q643, Q649): a new game starts on an edited database with no
error box, the edited values are in the new game, and it plays a turbo season with no error box.

Usage:
    python3 tools/tests/database_game_check.py <bosman-editor-cli> <schema.json> <game program> <game folder>
        <game repo> --keep <folder> [--rows 60] [--dry-run]

<game folder> holds the game's Data folder (3.9.68 data), which the app reads and never writes. <game repo> is the
game's checkout: the check plays the game with its own smoke tools (tests/smoke/smoke_run.py). The edit set, one run of
the app into one new folder, from players, people and clubs of English clubs (a new game with England loads them):
    players    for --rows players: the potential and current ability, three reputations, three attributes, two
               positions, and of his staff record the determination, value, wage and contract end
    people     for --rows / 3 non-players (managers, coaches and others): the abilities and three reputations
    clubs      the reputation and training facilities of 10 clubs
Then:
    - the database the app read is unchanged byte for byte (md5 of each file)
    - dry: the app reads the new folder, and each edited field holds the edited value
    - new game: the folder is copied to Databases of a new user folder, settings.txt says database = folder:<name>,
      and the game starts a new game on it (England, Arsenal), goes on holiday and saves at its first human turn. No
      box, exit 0. The app reads that save and finds each edited person by name and date of birth and each club by
      name (the new game keeps only part of the database and numbers it again; at most a quarter may be left out).
      The values a new game keeps (KEPT) hold the edit (a reputation within 10 %, as it moves from the first day): a player's current ability, current and world reputation (50
      times the database's), determination and contract wage and end, a non-player's abilities, a club's reputation
      and training facilities. The other edited values are counted
    - season: the same new game at RECOMP_TURBO=6 with RECOMP_CHECKS=1 goes on holiday to 1 July 2002 and saves: no
      box, exit 0, a save, and no line of the game's daily checks
With --dry-run the check writes the new folder and checks it with the app, and plays no game.
Each game waits until the 1-minute load is below 48, fewer than 16 games run and the disk has 100 GB free. Exit code
0 when every check passes, 1 on a failure, 77 when a path is missing. The keep folder holds the new database, the game
folders and check.txt.
"""
import concurrent.futures
import hashlib
import os
import random
import shutil
import subprocess
import sys
import time

SKIP = 77
NAME = "Bosman Edited"
ATTRIBUTES = ("finishing", "pace", "heading")
POSITIONS = ("attacker", "defender")
REPUTATIONS = ("home_reputation", "current_reputation", "world_reputation")
# The values that a new game keeps as the database gives them (the game check of 11 December 2026 on the 3.9.68 data:
# 97 to 100 % of the unedited values). The others are inputs that the new game works on: it rates finishing and heading
# against the ability, sets the best position to 20, lowers some potentials, moves home reputations and the
# reputations of non-players, and changes pace by a point. The check counts those and does not fail on them.
KEPT = {"player": {"current_ability", "current_reputation", "world_reputation", "determination", "contract.wage",
                   "contract.end_date"},
        "staff": {"current_ability", "potential_ability"},
        "team": {"reputation", "unknown_07f"}}
HOLIDAY = ["2500 click 45 165", "4500 click 150 427", "7000 click 705 572"]   # manager menu, Go on Holiday, Yes
SEASON_DAYS = 353    # from the first human turn on 14 July 2001 to 1 July 2002 (long_test.py of the game repo)


def arg(argv, name, default=None):
    if name in argv:
        k = argv.index(name)
        v = argv[k + 1]
        del argv[k:k + 2]
        return v
    return default


def folder_md5(folder):
    h = hashlib.md5()
    for n in sorted(os.listdir(folder)):
        p = os.path.join(folder, n)
        if os.path.isfile(p) and n.lower().endswith(".dat"):
            h.update(n.encode() + b"\0")
            with open(p, "rb") as f:
                for block in iter(lambda: f.read(1 << 24), b""):
                    h.update(block)
    return h.hexdigest()


class App:
    def __init__(self, cli, schema):
        self.cli, self.schema = cli, schema

    def run(self, *args):
        r = subprocess.run([self.cli, "--schema", self.schema, *args], capture_output=True)
        return r.returncode, r.stdout.decode("utf-8", "replace"), r.stderr.decode("utf-8", "replace")

    def search(self, source, kind, columns, *where):
        """{row: {column: text}} of a search of a save (a .sav path) or a database (a folder)."""
        args = ["--database" if os.path.isdir(source) else "--save", source, "--search", kind, "--columns",
                ",".join(["row"] + list(columns)), "--format", "tsv"]
        for w in where:
            args += ["--where", w]
        rc, out, err = self.run(*args)
        if rc:
            raise SystemExit(f"--search {kind}: {err}")
        lines = out.splitlines()
        head = lines[0].split("\t")
        rows = {}
        for line in lines[1:]:
            c = line.split("\t")
            if len(c) == len(head):
                rows[int(c[0])] = dict(zip(head, c))
        return rows


def club_rows(data):
    """The records of table id 0 (club.dat) in the index.dat of the database (entries of 67 bytes after 8)."""
    import struct
    index = open(os.path.join(data, "index.dat"), "rb").read()
    for k in range((len(index) - 8) // 67):
        tid, count = struct.unpack_from("<ii", index, 8 + k * 67 + 51)
        if tid == 0:
            return count
    raise SystemExit("index.dat lists no table id 0")


def edit_set(app, data, rows, rnd):
    """[(table, row, field, value)] for the players, people and clubs, and the staff rows of the players."""
    players = app.search(data, "player", ("player", "current_ability", "potential_ability", "date_joined", "club"),
                         "club.nation=England", "potential_ability>0", "current_ability>0")
    picked = rnd.sample(sorted(players), min(rows, len(players)))
    changes = []
    for s in picked:
        p = int(players[s]["player"])
        pa = rnd.randint(max(int(players[s]["current_ability"]), 1), 200)
        changes += [("player", p, "potential_ability", pa), ("player", p, "current_ability", rnd.randint(1, pa))]
        changes += [("player", p, f, rnd.randint(1, 200)) for f in REPUTATIONS]
        changes += [("player", p, f, rnd.randint(1, 20)) for f in ATTRIBUTES + POSITIONS]
        joined = int(players[s]["date_joined"][:4]) if players[s]["date_joined"][:4].isdigit() else 2001
        end = f"{rnd.randint(max(joined + 1, 2003), 2008)}-06-30"
        current = next(v for t, r, f, v in changes if t == "player" and r == p and f == "current_reputation")
        changes += [("staff", s, "determination", rnd.randint(1, 20)),
                    ("staff", s, "wage", rnd.randint(1, 750 * current // 250) * 250), ("staff", s, "contract_end", end)]
    people = app.search(data, "staff", ("non_player", "current_ability", "potential_ability", "club_job"),
                        "club.nation=England", "non_player>=0", "potential_ability>0", "current_ability>0")
    for s in rnd.sample(sorted(people), min(max(rows // 3, 1), len(people))):
        n = int(people[s]["non_player"])
        pa = rnd.randint(max(int(people[s]["current_ability"]), 1), 200)
        changes += [("non_player", n, "potential_ability", pa), ("non_player", n, "current_ability", rnd.randint(1, pa))]
        changes += [("non_player", n, f, rnd.randint(1, 200)) for f in REPUTATIONS]
    clubs = app.search(data, "team", ("nation",), "nation=England")
    # The club rows of club.dat come first; the rows after them are the national teams of nat_club.dat.
    first_national = club_rows(data)
    clubs = [c for c in sorted(clubs) if c < first_national]
    for c in rnd.sample(clubs, min(10, len(clubs))):
        changes += [("club", c, "reputation", rnd.randint(1, 10000)), ("club", c, "unknown_07f", rnd.randint(1, 20))]
    return changes, picked


def identities(app, source, kind):
    """{row: identity} of a search: a person by name and date of birth, a club by name. A new game keeps only the
    records of the loaded nations and numbers them again, so a row of the database is not the row of the save."""
    cols = ("name",) if kind == "team" else ("name", "born")
    return {r: tuple(v[c] for c in cols) for r, v in app.search(source, kind, cols).items()}


def expected(app, data, changes):
    """What the game's new save must show, by search kind and identity (a person's name and date of birth, a club's
    name): {(kind, identity): {column: text}}."""
    player_staff = {int(v["player"]): r for r, v in app.search(data, "player", ("player",)).items()}
    people_staff = {int(v["non_player"]): r for r, v in app.search(data, "staff", ("non_player",),
                                                                   "non_player>=0").items()}
    who = {k: identities(app, data, k) for k in ("player", "staff", "team")}
    want = {}
    for t, r, f, v in changes:
        if t == "player":
            key, col = ("player", player_staff[r]), f
            v = v * 50 if f in REPUTATIONS else v
        elif t == "non_player":
            key, col = ("staff", people_staff[r]), f
            v = v * 50 if f in REPUTATIONS else v
        elif t == "staff" and f == "wage":
            key, col = ("player", r), "contract.wage"
        elif t == "staff" and f == "contract_end":
            key, col = ("player", r), "contract.end_date"
        elif t == "staff":
            key, col = ("player", r), f
        else:
            key, col = ("team", r), f
        want.setdefault((key[0], who[key[0]][key[1]]), {})[col] = str(v)
    return want


def compare(app, source, want):
    """[(kind, identity, column, want, got)] of the values that differ in a save, and the identities it lacks."""
    wrong, missing = [], []
    for kind in ("player", "staff", "team"):
        cols = sorted({c for (k, _), cs in want.items() if k == kind for c in cs})
        if not cols:
            continue
        got = app.search(source, kind, cols)
        rows = {}
        for r, i in identities(app, source, kind).items():
            rows.setdefault(i, []).append(r)
        for (k, i), cs in sorted(want.items()):
            if k != kind:
                continue
            if len(rows.get(i, [])) != 1:
                missing.append((k, i, len(rows.get(i, []))))
                continue
            r = rows[i][0]
            wrong += [(k, i, c, v, got.get(r, {}).get(c)) for c, v in sorted(cs.items()) if got.get(r, {}).get(c) != v]
    return wrong, missing


def wait_for_room(keep):
    while True:
        games = subprocess.run(["pgrep", "-x", "cm0102_recomp"], capture_output=True, text=True).stdout.split()
        free = shutil.disk_usage(keep).free / 1e9
        if os.getloadavg()[0] < 48 and len(games) < 16 and free >= 100:
            return
        time.sleep(30)


def play(program, game, repo, work, db, env_extra, days, timeout, settings="", wait_ms=0):
    """A new game on the database folder db, with more lines of settings.txt in settings, and wait_ms as the limit of
    each wait of the script (0: the game's own). Returns (exit code, box lines, check lines, save path or None)."""
    sys.path.insert(0, os.path.join(repo, "tests", "smoke"))
    import smoke_run  # noqa: E402  (the game's own smoke tools)
    shutil.rmtree(work, ignore_errors=True)
    shots, home, user = (os.path.join(work, d) for d in ("shots", "home", "user"))
    for d in (shots, home, user):
        os.makedirs(d)
    shutil.copytree(db, os.path.join(user, "Databases", NAME))
    with open(os.path.join(user, "settings.txt"), "w") as f:
        f.write(f"display = classic\ndatabase = folder:{NAME}\n{settings}")
    s = [x.split("#")[0].strip() for x in smoke_run.STEPS]
    i = s.index("2000 dump {d}/4-news.bmp")
    steps = s[:i + 1] + HOLIDAY + ["7000000 quit"]
    if wait_ms:
        steps = [f"{x} {wait_ms}" if x.startswith("wait ") and len(x.split()) == 2 else x for x in steps]
    env = dict(os.environ, HOME=home, SDL_VIDEODRIVER="dummy", SDL_AUDIODRIVER="dummy", RECOMP_NO_BOX="1",
               RECOMP_USER_DIR=user, RECOMP_SCREEN_LOG="1", RECOMP_SAVE_AFTER_DAYS=str(days),
               RECOMP_SCRIPT="; ".join(smoke_run.scaled_steps("classic", shots, steps)), **env_extra)
    wait_for_room(work)
    with open(os.path.join(work, "stderr.txt"), "w") as err:
        try:
            code = subprocess.run([program, "--game", game], env=env, stdout=subprocess.DEVNULL, stderr=err,
                                  timeout=timeout).returncode
        except subprocess.TimeoutExpired:
            code = "timeout"
    log = open(os.path.join(work, "stderr.txt"), encoding="latin-1").read().splitlines()
    boxes = [ln for ln in log if "message box from" in ln]
    checks = [ln for ln in log if "check failed" in ln or "load repair" in ln]
    save = os.path.join(user, "samesave.sav")
    return code, boxes, checks, save if os.path.exists(save) else None


def main(argv):
    keep = arg(argv, "--keep")
    rows = int(arg(argv, "--rows", "60"))
    dry = "--dry-run" in argv
    if dry:
        argv.remove("--dry-run")
    if len(argv) != 6 or not keep:
        print(__doc__)
        return 2
    cli, schema, program, game, repo = argv[1:6]
    data = os.path.join(game, "Data")
    for p in (cli, schema, program, data, repo):
        if not os.path.exists(p):
            print(f"SKIP  {p} is missing")
            return SKIP
    keep = os.path.abspath(keep)
    os.makedirs(keep, exist_ok=True)
    app = App(cli, schema)
    lines, fails = [], []

    def note(s):
        lines.append(s)
        print(s, flush=True)

    def fail(s):
        fails.append(s)
        note("FAIL  " + s)

    before = folder_md5(data)
    changes, picked = edit_set(app, data, rows, random.Random("database-2001"))
    db = os.path.join(keep, "db", NAME)
    shutil.rmtree(os.path.dirname(db), ignore_errors=True)
    os.makedirs(os.path.dirname(db))
    with open(os.path.join(keep, "changes.tsv"), "w") as f:
        f.write("".join("\t".join(map(str, c)) + "\n" for c in changes))
    args = ["--database", data, "--out", db]
    for t, r, f, v in changes:
        args += ["--set", t, str(r), f"{f}={v}"]
    rc, out, err = app.run(*args)
    with open(os.path.join(keep, "app.txt"), "w") as f:
        f.write(out + err)
    if rc:
        fail(f"the app refused: {err.strip()[:400]}")
    else:
        note(f"ok    {len(changes)} changes of {len(picked)} players, people and clubs written to {db}")
        # The app reads its new folder: each edited field of the database holds the edited value.
        want_db = {}
        for t, r, f, v in changes:
            want_db.setdefault((t, r), {})[f] = str(v)
        wrong = []
        for t in ("player", "staff", "non_player", "club"):
            keys = [k for k in want_db if k[0] == t]
            if not keys:
                continue
            fields = sorted({f for k in keys for f in want_db[k]})
            for r in sorted({k[1] for k in keys}):
                rc2, o2, e2 = app.run("--database", db, "--dump", t, str(r), "--format", "tsv")
                got = dict(line.split("\t", 1) for line in o2.splitlines() if "\t" in line and not line.startswith("#"))
                wrong += [(t, r, f, v, got.get(f)) for f, v in want_db[(t, r)].items() if got.get(f) != v]
        if wrong:
            fail(f"the new folder: {len(wrong)} values differ, first {wrong[:5]}")
        else:
            note(f"ok    the new folder opens as a database and holds all {len(changes)} edited values")
    if folder_md5(data) != before:
        fail("the database the app read changed")
    else:
        note("ok    the database the app read is unchanged byte for byte")
    if dry or fails:
        with open(os.path.join(keep, "check.txt"), "w") as f:
            f.write("\n".join(lines) + "\n")
        print(f"{len(fails)} failures" + (" (dry run, no game)" if dry else "") if fails else
              "all passed (dry run, no game)")
        return 1 if fails else 0

    want = expected(app, data, changes)
    program, game = os.path.abspath(program), os.path.abspath(game)
    with concurrent.futures.ThreadPoolExecutor(2) as pool:
        start = time.time()
        new = pool.submit(play, program, game, repo, os.path.join(keep, "new-game"), db, {}, 0, 1800)
        season = pool.submit(play, program, game, repo, os.path.join(keep, "season"), db,
                             {"RECOMP_TURBO": "6", "RECOMP_CHECKS": "1"}, SEASON_DAYS, 3600)
        code, boxes, checks, save = new.result()
        took = time.time() - start
        if code != 0 or boxes or not save:
            fail(f"new game: exit {code}, boxes {boxes[:3]}, save {'there' if save else 'missing'}")
        else:
            wrong, missing = compare(app, save, want)
            # A new game with England loaded keeps only part of the database: an edited person it leaves out is not
            # in the game. Most must be there.
            note(f"{'ok   ' if len(missing) * 4 <= len(want) else 'FAIL '} new game: {len(want) - len(missing)} of "
                 f"{len(want)} edited people and clubs are in the new game ({len(missing)} left out by the new game's "
                 f"trim, first {missing[:3]})")
            if len(missing) * 4 > len(want):
                fails.append("new game: too many edited people left out")
            processed = [w for w in wrong if w[2] not in KEPT[w[0]]]
            # A reputation moves in the running game from the first day (Mark Schwarzer, an international: 1600 to
            # 1757 by the save of 14 July in game3), so a kept reputation may differ by up to 10 %.
            near = [w for w in wrong if w[2] in KEPT[w[0]] and w[2] in REPUTATIONS and w[4] and w[4].isdigit() and
                    abs(int(w[4]) - int(w[3])) * 10 <= int(w[3])]
            if near:
                note(f"info  new game: {len(near)} kept reputations moved by less than 10 % in the first days: {near[:3]}")
            wrong = [w for w in wrong if w[2] in KEPT[w[0]] and w not in near]
            counts = {}
            for w in processed:
                counts[w[2]] = counts.get(w[2], 0) + 1
            note(f"info  new game: values the new game works on, and how many differ from the edit: {counts}")
            with open(os.path.join(keep, "new-game", "differ.tsv"), "w") as f:
                f.write("".join("\t".join(map(str, w)) + "\n" for w in wrong))
            if wrong:
                cols = sorted({w[2] for w in wrong})
                fail(f"new game: {len(wrong)} values differ in the new game's save (fields {cols}), first {wrong[:5]}")
            else:
                note(f"ok    new game: the game started a new game on the folder in {took:.0f} s with no box, and its "
                     f"save holds every edited value that a new game keeps "
                     f"({sum(1 for (k, _), cs in want.items() for c in cs if c in KEPT[k])} values of {sorted(set().union(*KEPT.values()))})")
        code, boxes, checks, save = season.result()
        took = time.time() - start
        if code != 0 or boxes or checks or not save:
            fail(f"season: exit {code}, boxes {boxes[:3]}, checks {checks[:3]}, save {'there' if save else 'missing'}")
        else:
            note(f"ok    season: the new game played to 1 July 2002 at turbo 6 with the daily checks on in {took:.0f} s, "
                 f"with no box and no check line, and saved")
    with open(os.path.join(keep, "check.txt"), "w") as f:
        f.write("\n".join(lines) + "\n")
    print(f"{len(fails)} failures" if fails else "all passed")
    return 1 if fails else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
