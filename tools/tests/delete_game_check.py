#!/usr/bin/env python3
"""The delete of people and clubs against real data and the game (full editor spec slice 3, Q671).

Usage:
    python3 tools/tests/delete_game_check.py <bosman-editor-cli> <schema.json with named records> <game program>
        <game folder> <game repo> --keep <folder> [--people 50] [--clubs 5] [--league-clubs 0]
        [--club-name <English club>]... [--rules on|off] [--language] [--dry-run]

<game folder> holds the game's Data folder (3.9.68 data), which the app reads and never writes. The delete set, one run
of the app into one new folder: --people people (players and non-players of English clubs, a few of Arsenal, the human
club of the new game, and a few from anywhere) and --clubs clubs (English clubs, Arsenal left out, and clubs abroad),
drawn with a fixed seed. --league-clubs makes that many of the English clubs clubs of a division the game plays, and each --club-name
adds that English club. --rules off plays the base game (changing_rules = off in settings.txt). With needed_names in the schema, the delete of
Southampton must be refused. --language adds an Italian new game on the folder, a save and a load of it in French
(the .lng files in the rows of the folder, function language).
Then:
    - the database the app read is unchanged byte for byte (md5 of each file)
    - the new folder equals the model of tests/delete_test.py byte for byte: each link to a deleted row is -1, each
      later row and link moved up, the names of the deleted people lost one count each, the index moved
    - the whole database check finds no fault in the new folder that the database did not have
    - new game: the folder is copied to Databases of a new user folder, settings.txt says database = folder:<name>,
      and the game starts a new game on it (England, Arsenal), goes on holiday and saves at its first human turn. No
      box, exit 0. No deleted person (by name and date of birth) and no deleted club (by name) is in the save, where
      the name is not also on a row that stays
    - season: the same new game at RECOMP_TURBO=6 with RECOMP_CHECKS=1 goes on holiday to 1 July 2002 and saves: no
      box, exit 0, a save, and no line of the game's daily checks
With --dry-run the check writes and checks the new folder, and plays no game. Each game waits until the 1-minute load
is below 48, fewer than 16 games run and the disk has 100 GB free. Exit code 0 when every check passes, 1 on a failure,
77 when a path is missing. The keep folder holds the new database, the game folders and check.txt.
"""
import concurrent.futures
import os
import random
import shutil
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
sys.path.insert(0, os.path.join(HERE, "..", "..", "tests"))
import database_game_check as dgc  # noqa: E402
import delete_test as dt  # noqa: E402

SKIP = 77


def pick(app, data, people, clubs, rnd, league=0, named=()):
    """The staff rows and club rows to delete, and words on each. league: that many of the clubs are English clubs of a
    division the game plays (not "A Lower Division")."""
    first_national = dgc.club_rows(data)
    teams = app.search(data, "team", ("name", "nation", "division"))
    english = [c for c, v in teams.items() if v["nation"] == "England" and c < first_national and v["name"] != "Arsenal"]
    abroad = [c for c, v in teams.items() if v["nation"] != "England" and c < first_national]
    played = [c for c in english if teams[c]["division"] not in ("", "A Lower Division")]
    lower = [c for c in english if c not in played]
    by_name = {teams[c]["name"]: c for c in english}
    club_set = [by_name[n] for n in named]
    club_set += rnd.sample(sorted(played), league) + rnd.sample(sorted(lower), max((clubs + 1) // 2 - league, 0)) + \
        rnd.sample(sorted(abroad), clubs // 2)
    players = app.search(data, "player", ("club", "name"), "club.nation=England")
    staff = app.search(data, "staff", ("club", "name", "non_player"), "club.nation=England", "non_player>=0")
    # A player search lists the players, a staff search the non-players: everyone is both.
    everyone = {**app.search(data, "staff", ("club", "name")), **app.search(data, "player", ("club", "name"))}
    arsenal = [r for r, v in players.items() if v["club"] == "Arsenal"]
    n_players = people * 6 // 10
    rows = rnd.sample(sorted(arsenal), 3)
    rows += rnd.sample(sorted(set(players) - set(rows)), n_players - 3)
    rows += rnd.sample(sorted(staff), people * 3 // 10)
    rows += rnd.sample(sorted(set(everyone) - set(rows)), people - len(rows))
    words = [f"staff {r}: {everyone[r]['name']} ({everyone[r]['club'] or 'no club'})" for r in rows]
    words += [f"club {c}: {teams[c]['name']} ({teams[c]['nation']}, {teams[c]['division'] or 'no division'})"
              for c in club_set]
    return rows, club_set, words


def needed_refusal(app, data, schema):
    """With needed_names in the schema: the delete of Southampton, a name the game needs at load, is refused."""
    import json
    if "needed_names" not in json.load(open(schema)):
        return None
    row = next((r for r, v in app.search(data, "team", ("name",), "name=Southampton").items()
                if v["name"] == "Southampton"), None)
    if row is None:
        return False, "Southampton is not in the database"
    rc, out, err = app.run("--database", data, "--delete", "club", str(row), "--check")
    return rc != 0 and "Southampton" in err and "index.cpp 5809" in err, err.strip()[:300]


def language(program, game, repo, keep, db, data, club_rows):
    """An Italian new game on the folder to the first news screen and a save, then a load of the save in French. The
    game writes each .lng file again in the rows of the database when its counts differ (season_lng.c): the written
    ita.lng club rows are those of Data/ita.lng with the deleted rows out (a row whose club name differs from eng.lng
    in the data is left out, as lng_fit_run.py does), and the load in French finds its key records (no box
    index.cpp 5809). Returns the problems."""
    import struct
    sys.path.insert(0, os.path.join(repo, "tests", "smoke"))
    import lng_fit_run as lf  # noqa: E402  (the game's own .lng test)
    work = os.path.join(keep, "language")
    shutil.rmtree(work, ignore_errors=True)
    ok = lf.setup_user(program, game, work, lf.ITALIAN, [("database", "folder:" + os.path.basename(db))], db)
    err, problems = lf.play(program, game, work, lf.NEW_GAME + lf.SAVE_AS, {}) if ok else ("", ["no game.cfg"])
    written = os.path.join(work, "user", "ita.lng")
    if lf.FITTED not in err or not os.path.exists(written):
        return problems + ["no written ita.lng"]
    a, b = open(written, "rb").read(), open(os.path.join(data, "ita.lng"), "rb").read()
    eng = open(os.path.join(data, "eng.lng"), "rb").read()
    clubs = []
    for name in ("club.dat", "nat_club.dat"):
        raw = open(os.path.join(data, name), "rb").read()
        clubs += [raw[i + 4:i + 55].split(b"\0")[0] for i in range(0, len(raw), 581)]
    kept = [r for r in range(len(clubs)) if r not in set(club_rows)]
    count = struct.unpack_from("<i", a, 0)[0]
    if count != len(kept):
        problems.append(f"the written ita.lng has {count} club rows, the folder {len(kept)}")
    wrong = []
    for new, old in enumerate(kept[:count]):
        if clubs[old] != eng[32 + old * 0x4f:32 + old * 0x4f + 51].split(b"\0")[0]:
            continue
        if a[32 + new * 0x4f:32 + (new + 1) * 0x4f] != b[32 + old * 0x4f:32 + (old + 1) * 0x4f]:
            wrong.append((new, old))
    if wrong:
        problems.append(f"{len(wrong)} club rows of the written ita.lng are not the Data/ita.lng row of their club, "
                        f"first {wrong[:3]}")
    user = os.path.join(work, "user")
    if not os.path.exists(os.path.join(user, lf.SAVE + ".sav")):
        return problems + ["no save"]
    for n in os.listdir(user):
        if n.lower().endswith(".lng"):
            os.remove(os.path.join(user, n))      # the load must bring them back from the save
    with open(os.path.join(user, "game.cfg"), "r+b") as f:
        f.seek(8)
        f.write(lf.FRENCH.to_bytes(4, "little"))
    err, more = lf.play(program, game, work, lf.LOAD, {})
    if not os.path.exists(os.path.join(user, "fra.lng")):
        more.append("no fra.lng from the save")
    return problems + more


def main(argv):
    keep = dgc.arg(argv, "--keep")
    people = int(dgc.arg(argv, "--people", "50"))
    clubs = int(dgc.arg(argv, "--clubs", "5"))
    league = int(dgc.arg(argv, "--league-clubs", "0"))
    named = []
    while "--club-name" in argv:
        named.append(dgc.arg(argv, "--club-name"))
    rules = dgc.arg(argv, "--rules", "on")
    lang = "--language" in argv
    if lang:
        argv.remove("--language")
    settings = "changing_rules = off\n" if rules == "off" else ""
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
    app = dgc.App(cli, schema)
    sc = dt.Schema(schema)
    lines, fails = [], []

    def note(s):
        lines.append(s)
        print(s, flush=True)

    def fail(s):
        fails.append(s)
        note("FAIL  " + s)

    before = dgc.folder_md5(data)
    staff_rows, club_rows, words = pick(app, data, people, clubs, random.Random("delete-2001"), league, named)
    with open(os.path.join(keep, "deletes.txt"), "w") as f:
        f.write("\n".join(words) + "\n")
    db = os.path.join(keep, "db", dgc.NAME)
    shutil.rmtree(os.path.dirname(db), ignore_errors=True)
    os.makedirs(os.path.dirname(db))
    args = ["--database", data, "--out", db]
    for r in staff_rows:
        args += ["--delete", "staff", str(r)]
    for c in club_rows:
        args += ["--delete", "club", str(c)]
    start = time.time()
    rc, out, err = app.run(*args)
    took = time.time() - start
    with open(os.path.join(keep, "app.txt"), "w") as f:
        f.write(out + err)
    if rc:
        fail(f"the app refused: {err.strip()[:400]}")
    else:
        note(f"ok    {len(staff_rows)} people and {len(club_rows)} clubs deleted into {db} in {took:.1f} s: "
             f"{out.strip().splitlines()[-2] if len(out.strip().splitlines()) > 1 else out.strip()}")
    if dgc.folder_md5(data) != before:
        fail("the database the app read changed")
    else:
        note("ok    the database the app read is unchanged byte for byte")
    if fails:
        return finish(keep, lines, fails, dry)

    # The model of the delete, from the schema, byte for byte.
    model, gone = dt.model_delete(sc, data, staff_rows, club_rows)
    got = {n: open(os.path.join(db, n), "rb").read() for n in os.listdir(db) if n.lower().endswith(".dat")}
    want = {n: bytes(d) for n, d in model.files.items()}
    differ = [n for n in sorted(set(got) | set(want)) if got.get(n) != want.get(n)]
    if differ:
        fail(f"the new folder differs from the model in {differ}")
    else:
        note(f"ok    the new folder equals the model byte for byte ({sum(len(g) for g in gone.values())} rows out: "
             f"{ {t: len(g) for t, g in gone.items() if g} })")
    rc0, faults0 = dt.faults(cli, schema, data)
    rc1, faults1 = dt.faults(cli, schema, db)
    added = {g: n for g, n in faults1.items() if n > faults0.get(g, 0)}
    if added:
        fail(f"the check finds faults the database did not have: {added}")
    else:
        note(f"ok    the whole database check finds no fault the database did not have ({faults1})")
    refused = needed_refusal(app, data, schema)
    if refused is None:
        note("info  the schema has no needed_names, so the refusal of Southampton is not checked")
    elif refused[0]:
        note(f"ok    needed_names: the delete of Southampton is refused: {refused[1][:160]}")
    else:
        fail(f"needed_names: the delete of Southampton is not refused: {refused[1]}")
    if dry or fails:
        return finish(keep, lines, fails, dry)

    # Who must not be in the new game: the deleted people and clubs whose identity no row that stays shares.
    who = {k: dgc.identities(app, data, k) for k in ("staff", "player", "team")}
    who["staff"].update(who.pop("player"))
    kept_staff = {i for r, i in who["staff"].items() if r not in set(staff_rows)}
    kept_teams = {i for r, i in who["team"].items() if r not in set(club_rows)}
    gone_people = {who["staff"][r] for r in staff_rows} - kept_staff
    gone_clubs = {who["team"][c] for c in club_rows} - kept_teams
    program, game = os.path.abspath(program), os.path.abspath(game)
    with concurrent.futures.ThreadPoolExecutor(2) as pool:
        start = time.time()
        new = pool.submit(dgc.play, program, game, repo, os.path.join(keep, "new-game"), db, {}, 0, 1800, settings)
        season = pool.submit(dgc.play, program, game, repo, os.path.join(keep, "season"), db,
                             {"RECOMP_TURBO": "6", "RECOMP_CHECKS": "1"}, dgc.SEASON_DAYS, 3600, settings)
        code, boxes, checks, save = new.result()
        took = time.time() - start
        if code != 0 or boxes or not save:
            fail(f"new game: exit {code}, boxes {boxes[:3]}, save {'there' if save else 'missing'}")
        else:
            in_game = set(dgc.identities(app, save, "staff").values()) | \
                set(dgc.identities(app, save, "player").values())
            teams = set(dgc.identities(app, save, "team").values())
            found = sorted(gone_people & in_game) + sorted(gone_clubs & teams)
            if found:
                fail(f"new game: deleted people or clubs are in the save: {found[:5]}")
            else:
                note(f"ok    new game: started on the folder in {took:.0f} s with no box; none of the {len(gone_people)} "
                     f"deleted people and {len(gone_clubs)} deleted clubs with a name of their own is in its save "
                     f"({len(in_game)} people and {len(teams)} teams in it)")
        code, boxes, checks, save = season.result()
        took = time.time() - start
        if code != 0 or boxes or checks or not save:
            fail(f"season: exit {code}, boxes {boxes[:3]}, checks {checks[:3]}, save {'there' if save else 'missing'}")
        else:
            note(f"ok    season: the new game played to 1 July 2002 at turbo 6 with the daily checks on in {took:.0f} s, "
                 f"with no box and no check line, and saved")
    if lang:
        problems = language(program, game, repo, keep, db, data, club_rows)
        if problems:
            fail(f"language: {problems[:4]}")
        else:
            note("ok    language: an Italian new game on the folder wrote ita.lng in the folder's rows (each kept club "
                 "has its own Data/ita.lng row), saved, and the save loads in French with no box")
    return finish(keep, lines, fails, dry)


def finish(keep, lines, fails, dry):
    with open(os.path.join(keep, "check.txt"), "w") as f:
        f.write("\n".join(lines) + "\n")
    print(f"{len(fails)} failures" if fails else "all passed" + (" (dry run, no game)" if dry else ""))
    return 1 if fails else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
