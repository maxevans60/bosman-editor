#!/usr/bin/env python3
"""Created people and clubs against the game (full editor spec slice 4): a new game starts on a database with new
people and new clubs with no error box, they are in the new game with their values, and the new clubs play their
league in a turbo season with no error box.

Usage:
    python3 tools/tests/create_game_check.py <bosman-editor-cli> <schema.json> <game program> <game folder>
        <game repo> --keep <folder> [--dry-run]

<game folder> holds the game's Data folder (3.9.68 data), which the app reads and never writes. <game repo> is the
game's checkout (its smoke tools play the game). The app runs once, into one new folder:
    clubs      5 new clubs in the English Third Division (3 from the blank form, 2 copies of clubs of the division),
               and the 5 clubs of the division with the lowest reputation move to the English Conference to make room
               (a league takes its clubs in the order of the club table, up to its own count)
    players    18 new players for each new club (2 goalkeepers, 6 defenders, 6 midfielders, 4 attackers), the
               first two of each club with a common name, which a club line of player_setup.cfg is searched by
    staff      a new manager and a new coach for each new club
    copies     5 copies of English players, with names of their own, one at each new club
    free       5 new free agents
Then:
    - the database the app read is unchanged byte for byte
    - dry: the app reads the new folder: each new row holds its values, and the whole database check finds no fault
      the database did not have
    - the trap of the slice G2 research (a common name with a club may crash the original game at a squad player
      with no common name): the new folder gets its own player_setup.cfg, the game's own file and an INJURY line for
      the first common-name player of each new club, by common name and club name. The new game reads it, and each
      line injures its player (injury.dat of the save), while the second common-name player of each club stays fit
    - dry: each new person at a club joined it on 1 July 2001, the start year of the 3.9.68 data, and the app's
      line for each new free agent says that a new game may leave him out
    - new game (England, Arsenal, the smoke run's steps): no box, exit 0, a save. Each new person at a club is in
      the save by name and date of birth, with his club and current ability; each new club by name, with its
      reputation and division. The trim of a new game (0x524d70) keeps a free agent only by a random draw, as for
      the free agents of the data
    - the same new game with load_all_players = on: each new person, the free agents too, is in its save, a free
      agent with no club (a new game moves the current ability of people with no club, so it is not compared)
    - season: the same new game at RECOMP_TURBO=6 with RECOMP_CHECKS=1 to 1 July 2002: no box, no check line, and
      in its save each new club has a last division of the English league and a last place in it from 1 to 24 (the
      season change writes the final place of the season it played)
With --dry-run the check writes the new folder and checks it with the app, and plays no game. Exit code 0 when every
check passes, 1 on a failure, 77 when a path is missing. The keep folder holds the new database, the game folders and
check.txt.
"""
import concurrent.futures
import os
import random
import shutil
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import database_game_check as dg  # noqa: E402

SKIP = 77
NAME = dg.NAME
THIRD, CONFERENCE = "English Third Division", "English Conference"
ENGLAND = 61
POSITIONS = ["goalkeeper"] * 2 + ["defender"] * 6 + ["midfielder"] * 6 + ["attacker"] * 4
CLUBS = ["Bosman Athletic", "Bosman Rovers", "Bosman Wanderers", "Bosman Albion", "Bosman Borough"]


def arg(argv, name, default=None):
    return dg.arg(argv, name, default)


def dump(app, source, table, row):
    rc, out, err = app.run("--database" if os.path.isdir(source) else "--save", source, "--dump", table, str(row),
                           "--format", "tsv")
    if rc:
        raise SystemExit(f"--dump {table} {row}: {err}")
    return dict(line.split("\t", 1) for line in out.splitlines() if "\t" in line and not line.startswith("#"))


START_JOIN = "2001-07-01"   # 1 July of the start year that the app reads from the 3.9.68 data
THIRD_ROW, CONFERENCE_ROW = 10, 93   # the club_comp rows of the two divisions in 3.9.68 (checked by name below)


def plan(app, data, rnd):
    """(args for the app, the people {(kind, name, born): want}, the clubs {name: want}, the clubs moved)."""
    first_national = dg.club_rows(data)
    clubs = app.search(data, "team", ("name", "reputation", "division"), f"division={THIRD}")
    clubs = {r: v for r, v in clubs.items() if r < first_national}
    if len(clubs) != 24 or dump(app, data, "club", min(clubs))["division"] != str(THIRD_ROW):
        raise SystemExit(f"the {THIRD} is not club_comp row {THIRD_ROW} with 24 clubs")
    conf = app.search(data, "team", ("division",), f"division={CONFERENCE}")
    if not conf or dump(app, data, "club", min(conf))["division"] != str(CONFERENCE_ROW):
        raise SystemExit(f"the {CONFERENCE} is not club_comp row {CONFERENCE_ROW}")
    by_rep = sorted(clubs, key=lambda r: (int(clubs[r]["reputation"]), r))
    moved, kept = by_rep[:5], by_rep[5:]
    # Each division keeps its club count (the app refuses else): the 5 clubs of the Conference with the lowest
    # reputation leave it for no division.
    conf = app.search(data, "team", ("reputation",), f"division={CONFERENCE}")
    out = sorted((r for r in conf if r < first_national), key=lambda r: (int(conf[r]["reputation"]), r))[:5]
    args, people, made = [], {}, {}
    for r in moved:
        args += ["--set", "club", str(r), f"division={CONFERENCE_ROW}",
                 "--set", "club", str(r), f"last_division={CONFERENCE_ROW}"]
    for r in out:
        args += ["--set", "club", str(r), "division=none"]
    english = app.search(data, "player", ("name", "first_name", "second_name", "born", "current_ability"),
                         "club.nation=England", "current_ability>0", "potential_ability>0")
    plain = sorted(r for r, v in english.items() if v["name"] == f"{v['first_name']} {v['second_name']}")
    copies = rnd.sample(plain, 5)
    for k, cname in enumerate(CLUBS):
        reputation = rnd.randint(2400, 3400)
        if k < 3:
            args += ["--create", "club"]
            sets = [f"name={cname}", f"nation={ENGLAND}", f"division={THIRD_ROW}",
                    f"stadium={dump(app, data, 'club', moved[k])['stadium']}", f"reputation={reputation}"]
        else:
            args += ["--create", "club", "--from", str(kept[k])]
            sets = [f"name={cname}", f"reputation={reputation}"]
        for v in sets:
            args += ["--set", "club", "new", v]
        made[cname] = {"reputation": str(reputation), "division": THIRD}
        for p, pos in enumerate(POSITIONS):
            first, second = rnd.choice(["John", "Paul", "Mark", "Lee", "Gary", "Dean"]), f"Created{k}x{p}"
            born = f"{rnd.randint(1972, 1984)}-{rnd.randint(1, 12):02d}-{rnd.randint(1, 28):02d}"
            ca = rnd.randint(70, 110)
            pa = rnd.randint(ca, 150)
            sets = [("staff", f"first_name={first}"), ("staff", f"second_name={second}"),
                    ("staff", f"born={born}"), ("staff", f"nation={ENGLAND}"), ("staff", "club=new"),
                    ("staff", f"contract_end={rnd.randint(2003, 2005)}-06-30"),
                    ("player", f"current_ability={ca}"), ("player", f"potential_ability={pa}"),
                    ("player", f"{pos}=20"), ("player", "centre=20")]
            name = f"{first} {second}"
            if p < 2:
                name = f"Bosmaninho{k}{p}"
                sets.append(("staff", f"common_name={name}"))
            args += ["--create", "player"]
            for t, v in sets:
                args += ["--set", t, "new", v]
            people[("player", name, born)] = {"current_ability": str(ca), "club": cname}
        for job, title in ((5, "Manager"), (8, "Coach")):
            born = f"{rnd.randint(1945, 1965)}-0{rnd.randint(1, 9)}-1{rnd.randint(0, 9)}"
            ca = rnd.randint(60, 120)
            second = f"{title}{k}"
            args += ["--create", "staff"]
            for t, v in (("staff", "first_name=Alan"), ("staff", f"second_name={second}"), ("staff", f"born={born}"),
                         ("staff", f"nation={ENGLAND}"), ("staff", "club=new"), ("staff", f"club_job={job}"),
                         ("staff", "contract_end=2003-06-30"), ("non_player", f"current_ability={ca}"),
                         ("non_player", f"potential_ability={max(ca, 130)}")):
                args += ["--set", t, "new", v]
            people[("staff", f"Alan {second}", born)] = {"current_ability": str(ca), "club": cname}
        src = copies[k]
        args += ["--create", "player", "--from", str(src), "--set", "staff", "new", "first_name=Copy",
                 "--set", "staff", "new", f"second_name=Copied{k}", "--set", "staff", "new", "club=new"]
        people[("player", f"Copy Copied{k}", english[src]["born"])] = {
            "current_ability": english[src]["current_ability"], "club": cname}
    for k in range(5):
        born = f"198{k}-05-0{k + 1}"
        args += ["--create", "player"]
        for t, v in (("staff", "first_name=Free"), ("staff", f"second_name=Agent{k}"), ("staff", f"born={born}"),
                     ("staff", f"nation={ENGLAND}"), ("staff", "club=none"), ("player", "current_ability=90"),
                     ("player", "potential_ability=120"), ("player", "midfielder=20"), ("player", "centre=20")):
            args += ["--set", t, "new", v]
        people[("player", f"Free Agent{k}", born)] = {"current_ability": "90", "club": ""}
    return args, people, made, moved


def find(app, source, kind, cols):
    """{(name, born): {col: text}} of a search; names that two people share map to None."""
    got = app.search(source, kind, ("name", "born") + tuple(cols))
    out = {}
    for r, v in got.items():
        key = (v["name"], v["born"])
        out[key] = None if key in out else v
    return out


def injuries(app, save, repo):
    """{common name: current injury} of the common-name players in a save: injury.dat holds a record of 0x1f bytes
    for each staff id, with the current injury at +0xe, -1 when fit (Injury::load 0x62ab00, research
    2026-12-15-player-setup-cfg.md of the game repo)."""
    import struct
    sys.path[:0] = [os.path.join(repo, "tests", d) for d in ("seasons", "seasons/future", "smoke")]
    import history_check as hc  # noqa: E402  (the game repo's save reader)
    injury = hc.LazySav(save).read("injury.dat")
    rows = app.search(save, "player", ("name", "id"), "name~Bosmaninho")
    return {v["name"]: struct.unpack_from("<h", injury, 0x1F * int(v["id"]) + 0xE)[0] for v in rows.values()}


def main(argv):
    keep = arg(argv, "--keep")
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
    app = dg.App(cli, schema)
    lines, fails = [], []

    def note(s):
        lines.append(s)
        print(s, flush=True)

    def fail(s):
        fails.append(s)
        note("FAIL  " + s)

    before = dg.folder_md5(data)
    args, people, made, moved = plan(app, data, random.Random("create-2001"))
    db = os.path.join(keep, "db", NAME)
    shutil.rmtree(os.path.dirname(db), ignore_errors=True)
    os.makedirs(os.path.dirname(db))
    with open(os.path.join(keep, "args.txt"), "w") as f:
        f.write("\n".join(args) + "\n")
    start = time.time()
    rc, out, err = app.run("--database", data, "--out", db, *args)
    took = time.time() - start
    with open(os.path.join(keep, "app.txt"), "w") as f:
        f.write(out + err)
    if rc:
        fail(f"the app refused: {err.strip()[:600]}")
    else:
        note(f"ok    {len(people)} new people and {len(made)} new clubs written in {took:.1f} s to {db}, and "
             f"{len(moved)} clubs moved to the {CONFERENCE}, and 5 of its clubs to no division")
    if dg.folder_md5(data) != before:
        fail("the database the app read changed")
    else:
        note("ok    the database the app read is unchanged byte for byte")
    if fails:
        open(os.path.join(keep, "check.txt"), "w").write("\n".join(lines) + "\n")
        print(f"{len(fails)} failures")
        return 1
    # Dry: the new folder.
    rc, o, e = app.run("--check-database", db, "--format", "tsv")
    rc0, o0, e0 = app.run("--check-database", data, "--format", "tsv")
    kinds = lambda t: sorted({tuple(x.split("\t")[:2] + [x.split("\t")[3].split("[")[0]]) for x in t.splitlines()
                              if x and not x.startswith("#") and not x.startswith("note")})
    if kinds(o) != kinds(o0):
        fail(f"the whole database check of the new folder: {kinds(o)} against the database's {kinds(o0)}")
    else:
        note(f"ok    the whole database check finds no kind of fault in the new folder that the database lacks "
             f"({o.strip().splitlines()[-1] if o.strip() else ''})")
    wrong = []
    for kind in ("player", "staff"):
        got = find(app, db, kind, ("current_ability", "club"))
        for (k, name, born), want in people.items():
            if k != kind:
                continue
            g = got.get((name, born))
            if not g or g["current_ability"] != want["current_ability"] or g["club"] != want["club"]:
                wrong.append((kind, name, born, want, g))
    joined = {}
    for kind in ("player", "staff"):
        got = find(app, db, kind, ("club", "date_joined"))
        joined.update({(kind,) + key: g["date_joined"] for key, g in got.items()
                       if g and (kind,) + key in people and people[(kind,) + key]["club"]})
    late = {k: v for k, v in joined.items() if v != START_JOIN}
    if late or len(joined) != sum(1 for p in people.values() if p["club"]):
        fail(f"the new folder: {len(late)} new people at clubs did not join on {START_JOIN}, first "
             f"{list(late.items())[:3]}; {len(joined)} found")
    else:
        note(f"ok    the new folder: each of the {len(joined)} new people at clubs joined on {START_JOIN}, the "
             f"start of the 3.9.68 data's first season")
    free_lines = [x for x in (out + err).splitlines() if "a free agent" in x]
    if len(free_lines) != 5 or not all("load_all_players = on" in x for x in free_lines):
        fail(f"the app's lines for the free agents: {free_lines[:2]}")
    else:
        note("ok    the app's line for each new free agent says that a new game may leave him out")
    teams = app.search(db, "team", ("name", "reputation", "division"))
    tnames = {v["name"]: v for v in teams.values()}
    wrong += [(c, w, tnames.get(c)) for c, w in made.items() if not tnames.get(c) or
              tnames[c]["reputation"] != w["reputation"] or tnames[c]["division"] != w["division"]]
    if wrong:
        fail(f"the new folder: {len(wrong)} new rows differ, first {wrong[:3]}")
    else:
        note(f"ok    the new folder holds each new person and club with its values")
    # The trap: a club line of player_setup.cfg with a common name, at a club with squad players with no common name.
    cfg = open(os.path.join(data, "player_setup.cfg"), "rb").read()
    extra = "".join(f'"INJURY" "" "Bosmaninho{k}0" "" "{c}" "HIP_INJURY"\r\n' for k, c in enumerate(CLUBS))
    with open(os.path.join(db, "player_setup.cfg"), "wb") as f:
        f.write(cfg.rstrip(b"\xff") + (b"" if cfg.endswith(b"\n") else b"\r\n") + extra.encode("cp1252"))
    note(f"info  player_setup.cfg of the new folder: the game's file and {len(CLUBS)} INJURY lines by common name "
         f"and new club")
    if dry:
        open(os.path.join(keep, "check.txt"), "w").write("\n".join(lines) + "\n")
        print(f"{len(fails)} failures (dry run, no game)" if fails else "all passed (dry run, no game)")
        return 1 if fails else 0

    program, game = os.path.abspath(program), os.path.abspath(game)
    with concurrent.futures.ThreadPoolExecutor(3) as pool:
        start = time.time()
        new = pool.submit(dg.play, program, game, repo, os.path.join(keep, "new-game"), db, {}, 0, 1800)
        everyone = pool.submit(dg.play, program, game, repo, os.path.join(keep, "load-all"), db, {}, 0, 3600,
                               "load_all_players = on\n", 1800000)
        season = pool.submit(dg.play, program, game, repo, os.path.join(keep, "season"), db,
                             {"RECOMP_TURBO": "6", "RECOMP_CHECKS": "1"}, dg.SEASON_DAYS, 3600)

        def people_in(label, run, want_free):
            """The new people and clubs in the save of a new game: those at clubs always, the free agents only when
            want_free. Returns the save, or None."""
            code, boxes, checks, save = run.result()
            if code != 0 or boxes or not save:
                fail(f"{label}: exit {code}, boxes {boxes[:3]}, save {'there' if save else 'missing'}")
                return None
            missing, differ = [], []
            for kind in ("player", "staff"):
                got = find(app, save, kind, ("current_ability", "club"))
                for (k, name, born), want in people.items():
                    if k != kind or (not want["club"] and not want_free):
                        continue
                    g = got.get((name, born))
                    if not g:
                        missing.append((kind, name, born))
                    # A new game moves the current ability of people with no club (in the game check's
                    # load_all_players game, 1,291 of 1,444 English free agents of the 3.9.68 data, and 872 of its
                    # 4,103 English players at clubs, 869 of them upwards): a free agent's ability is not compared.
                    elif g["club"] != want["club"] or (want["club"] and
                                                       g["current_ability"] != want["current_ability"]):
                        differ.append((kind, name, born, want, {c: g[c] for c in ("current_ability", "club")}))
            teams = {v["name"]: v for v in app.search(save, "team", ("name", "reputation", "division")).values()}
            club_wrong = [(c, w, teams.get(c)) for c, w in made.items() if not teams.get(c) or
                          teams[c]["division"] != w["division"]]
            rep_info = {c: (w["reputation"], teams[c]["reputation"]) for c, w in made.items() if teams.get(c)}
            note(f"info  {label}: club reputations, database x1 against the game's: {rep_info}")
            with open(os.path.join(os.path.dirname(os.path.dirname(save)), "differ.txt"), "w") as f:
                f.write(f"missing {missing}\ndiffer {differ}\nclubs {club_wrong}\n")
            n = sum(1 for p in people.values() if p["club"] or want_free)
            if club_wrong or differ or missing:
                fail(f"{label}: {len(missing)} new people missing, {len(differ)} differ, clubs {club_wrong[:3]}; "
                     f"first {missing[:3]} {differ[:3]}")
            else:
                who = " (the free agents too)" if want_free else " at clubs"
                note(f"ok    {label}: no box, and all {n} new people{who} and all {len(made)} new clubs are in the "
                     f"save with their club, current ability (at clubs) and division")
            return save

        save = people_in("new game", new, False)
        people_in("new game with load_all_players = on", everyone, True)
        if save:
            injured = injuries(app, save, repo)
            hurt = sorted(n for n, v in injured.items() if v >= 0)
            want = sorted(f"Bosmaninho{k}0" for k in range(len(CLUBS)))
            if hurt != want:
                fail(f"new game: the player_setup.cfg lines injured {hurt}, not {want}")
            else:
                note(f"ok    new game: each INJURY line by common name and new club injured its player, and the second "
                     f"common-name player of each club is fit: {injured}")
        code, boxes, checks, save = season.result()
        took = time.time() - start
        if code != 0 or boxes or checks or not save:
            fail(f"season: exit {code}, boxes {boxes[:3]}, checks {checks[:3]}, save {'there' if save else 'missing'}")
        else:
            teams = {v["name"]: v for v in app.search(save, "team", ("name", "division", "last_division",
                                                                     "unknown_05f")).values()}
            played = {c: (teams[c]["last_division"], teams[c]["unknown_05f"], teams[c]["division"])
                      for c in made if c in teams}
            ok = len(played) == len(made) and all(
                v[0] in (THIRD, "English Second Division") and v[1].isdigit() and 1 <= int(v[1]) <= 24
                for v in played.values())
            if ok:
                note(f"ok    season: turbo 6 to 1 July 2002 with the daily checks on in {took:.0f} s, no box, no check "
                     f"line; each new club finished the {THIRD} season (last division, last place, division now): "
                     f"{played}")
            else:
                fail(f"season: the new clubs did not finish the {THIRD}: {played}")
    open(os.path.join(keep, "check.txt"), "w").write("\n".join(lines) + "\n")
    print(f"{len(fails)} failures" if fails else "all passed")
    return 1 if fails else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
