#!/usr/bin/env python3
"""Person names against the game (full editor spec slice 5): people renamed in a database show their new names in a
new game, the game plays a turbo season with no box, and a common name at a club does not stop the game's reader of
player_setup.cfg.

Usage:
    python3 tools/tests/names_game_check.py <bosman-editor-cli> <schema.json> <game program> <game folder>
        <game repo> --keep <folder> [--dry-run]

<game folder> holds the game's Data folder (3.9.68 data), which the app reads and never writes. The edit set, one run
of the app into one new folder, from players of the five top English divisions (a new game with England loads them),
each with a known date of birth, no
common name and a name and date of birth that no one else has:
    first       12 people get a new first name (a text no row holds, with a letter of windows-1252 above 0x7f)
    second      6 get a new second name, 6 the second name of another person of their nation (a row reused)
    common      10 get a new common name; 3 of them are also named by the common name and their club in an INJURY
                line of the folder's own player_setup.cfg (the game's reader compares common names of a club's squad
                with no check for a person with none, 0x7a518e: the trap of the G2 research)
    both        4 get a new first and a new second name
    long        1 gets a second name of 50 letters and 1 a common name of 50 letters (the longest a row holds)
    cleared     up to 4 people of English clubs with a common name lose it
Then:
    - the database the app read is unchanged byte for byte (md5 of each .dat file)
    - dry: the whole database check of the new folder finds the faults of the database and no more, and the app's
      search of the new folder finds each person by his new name and date of birth
    - new game: the folder is copied to Databases of a new user folder (with the player_setup.cfg), and the game
      starts a new game on it (England, Arsenal), goes on holiday and saves at its first human turn. No box, exit 0.
      The app's search of that save finds each renamed person by his new name and date of birth, once, and no one
      by his old name and date of birth
    - season: the same new game at RECOMP_TURBO=6 with RECOMP_CHECKS=1 to 1 July 2002: no box, exit 0, a save, and
      no line of the game's daily checks
With --dry-run the check writes the new folder and checks it with the app, and plays no game. Exit code 0 when every
check passes, 1 on a failure, 77 when a path is missing. The keep folder holds the new database, the game folders and
check.txt.
"""
import concurrent.futures
import json
import os
import random
import shutil
import string
import struct
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import database_game_check as dgc  # noqa: E402

SKIP = 77
KINDS = ("first_name", "second_name", "common_name")
LOADED = {"English Premier Division", "English First Division", "English Second Division", "English Third Division",
          "English Conference"}


def everyone(app, source):
    """{staff row: (name, born)} of every person: the player search lists the players, the staff search the people
    with a non-player record (a player-coach is in both)."""
    who = dgc.identities(app, source, "player")
    who.update(dgc.identities(app, source, "staff"))
    return who


class Data:
    """The name tables and the staff rows of a database folder, read with the schema's layouts."""

    def __init__(self, schema, folder):
        db = schema["database"]
        index = open(os.path.join(folder, db["index_file"]), "rb").read()
        ef = {f["name"]: f["offset"] for f in db["index_entry"]["fields"]}
        self.entries = {}
        for k in range(db["index_entries"]):
            at = db["index_header"]["size"] + k * db["index_entry"]["size"]
            name = index[at:at + 51].split(b"\0")[0].decode("latin-1")
            tid, count, offset = (struct.unpack_from("<i", index, at + ef[n])[0] for n in ("table_id", "count", "offset"))
            self.entries.setdefault(tid, (name, count, offset))
        self.names = {}
        rec = schema["records"]["name"]
        for kind in KINDS:
            fname, count, offset = self.entries[schema["tables"][kind]["database"]["table_ids"][0]]
            data = open(os.path.join(folder, fname), "rb").read()
            rows = []
            for r in range(count):
                at = offset + r * rec["size"]
                rows.append((data[at:at + 51].split(b"\0")[0].decode("cp1252"), struct.unpack_from("<i", data, at + 55)[0]))
            self.names[kind] = rows
        srec = schema["records"]["staff_file"]
        off = {f["name"]: f["offset"] for f in srec["fields"]}
        fname, count, offset = self.entries[6]
        data = open(os.path.join(folder, fname), "rb").read()
        self.people = []
        for r in range(count):
            at = offset + r * srec["size"]
            links = [struct.unpack_from("<i", data, at + off[k])[0] for k in KINDS]
            nation = struct.unpack_from("<i", data, at + off["nation"])[0]
            texts = [self.names[k][v][0] if 0 <= v < len(self.names[k]) else "" for k, v in zip(KINDS, links)]
            self.people.append((texts, nation))

    def label(self, texts):
        first, second, common = texts
        return common if common else " ".join(t for t in (first, second) if t)


def made_up(rnd, taken, letters=6):
    """A name no row holds: a capital, lower case letters and one letter of windows-1252 above 0x7f."""
    while True:
        text = rnd.choice("QXZJ") + "".join(rnd.choice(string.ascii_lowercase) for _ in range(letters - 2)) + \
            rnd.choice("éøüñåç")
        if text not in taken:
            taken.add(text)
            return text


def edit_set(app, data, src, rnd):
    """[(staff row, field, text)], {staff row: (old label, new label, born)}, and the INJURY lines."""
    # The new game keeps the clubs of the five top English divisions, and gives a person with an unknown date of birth
    # (1900-02-01 in the data) a date of its own (the game check of 16 December 2026: 13 of 44 left out otherwise).
    players = {r: v for r, v in app.search(data, "player", ("name", "born", "club.name", "club.division"),
                                           "club.nation=England").items()
               if v["club.division"] in LOADED and not v["born"].startswith("1900")}
    who = everyone(app, data)
    seen = {}
    for r, i in who.items():
        seen[i] = seen.get(i, 0) + 1
    taken = {t for k in KINDS for t, _ in src.names[k]}
    plain = [r for r in sorted(players) if not src.people[r][0][2] and seen.get(who.get(r), 0) == 1 and
             src.people[r][0][0] and src.people[r][0][1]]
    with_common = [r for r in sorted(players) if src.people[r][0][2] and seen.get(who.get(r), 0) == 1]
    picked = rnd.sample(plain, 42)
    rows = set(src.names["second_name"])
    seconds = {}
    for texts, n in src.people:
        if texts[1] and (texts[1], n) in rows:
            seconds.setdefault(n, set()).add(texts[1])
    seconds = {n: sorted(v) for n, v in seconds.items()}
    changes, lines = [], []
    for k, r in enumerate(picked):
        nation = src.people[r][1]
        if k < 12:
            changes.append((r, "first_name", made_up(rnd, taken)))
        elif k < 18:
            changes.append((r, "second_name", made_up(rnd, taken, 8)))
        elif k < 24:
            # The second name of another person of his nation, not his own: the row of that name is reused.
            mine = src.people[r][0][1]
            changes.append((r, "second_name", rnd.choice([t for t in seconds.get(nation, []) if t != mine])))
        elif k < 34:
            common = made_up(rnd, taken, 7)
            changes.append((r, "common_name", common))
            if k < 27:
                club = players[r]["club.name"]
                lines.append(f'"INJURY" "" "{common}" "" "{club}" "BROKEN_LEG_1"')
        elif k < 38:
            changes.append((r, "first_name", made_up(rnd, taken)))
            changes.append((r, "second_name", made_up(rnd, taken, 9)))
        elif k == 38:
            changes.append((r, "second_name", made_up(rnd, taken, 50)))
        elif k == 39:
            changes.append((r, "common_name", made_up(rnd, taken, 50)))
    for r in rnd.sample(with_common, min(4, len(with_common))):
        changes.append((r, "common_name", ""))
    people = {}
    for r, f, text in changes:
        texts = list(people.get(r, (None, list(src.people[r][0])))[1])
        texts[KINDS.index(f)] = text
        people[r] = (src.label(src.people[r][0]), texts)
    out = {r: (old, src.label(texts), who[r][1]) for r, (old, texts) in people.items()}
    return changes, out, lines


def find(app, source, want):
    """[(row, problem)] for the people of want {row: (old label, new label, born)} in a save or a database."""
    found = {}
    for r, i in everyone(app, source).items():
        found.setdefault(i, []).append(r)
    bad = []
    for r, (old, new, born) in sorted(want.items()):
        n = len(found.get((new, born), []))
        if n != 1:
            bad.append((r, f"{new!r} born {born}: {n} people"))
        if old != new and found.get((old, born)):
            bad.append((r, f"old name {old!r} born {born} still there"))
    return bad


def faults(app, folder):
    rc, out, err = app.run("--check-database", folder, "--format", "tsv")
    groups = {}
    for line in out.splitlines():
        if line and not line.startswith("#") and not line.startswith("note\t"):
            p = line.split("\t")
            groups[(p[0], p[1], p[3])] = groups.get((p[0], p[1], p[3]), 0) + 1
    return rc, groups


def main(argv):
    keep = dgc.arg(argv, "--keep")
    dry = "--dry-run" in argv
    if dry:
        argv.remove("--dry-run")
    if len(argv) != 6 or not keep:
        print(__doc__)
        return 2
    cli, schema_path, program, game, repo = argv[1:6]
    data = os.path.join(game, "Data")
    for p in (cli, schema_path, program, data, repo):
        if not os.path.exists(p):
            print(f"SKIP  {p} is missing")
            return SKIP
    keep = os.path.abspath(keep)
    os.makedirs(keep, exist_ok=True)
    schema = json.load(open(schema_path))
    app = dgc.App(cli, schema_path)
    lines, fails = [], []

    def note(s):
        lines.append(s)
        print(s, flush=True)

    def fail(s):
        fails.append(s)
        note("FAIL  " + s)

    before = dgc.folder_md5(data)
    src = Data(schema, data)
    changes, want, cfg = edit_set(app, data, src, random.Random("names-2001"))
    db = os.path.join(keep, "db", dgc.NAME)
    shutil.rmtree(os.path.dirname(db), ignore_errors=True)
    os.makedirs(os.path.dirname(db))
    with open(os.path.join(keep, "changes.tsv"), "w", encoding="utf-8") as f:
        f.write("".join(f"{r}\t{fl}\t{t}\n" for r, fl, t in changes))
    args = ["--database", data, "--out", db]
    for r, fl, t in changes:
        args += ["--set", "staff", str(r), f"{fl}={t}"]
    start = time.time()
    rc, out, err = app.run(*args)
    took = time.time() - start
    with open(os.path.join(keep, "app.txt"), "w", encoding="utf-8") as f:
        f.write(out + err)
    if rc:
        fail(f"the app refused: {err.strip()[:400]}")
    else:
        new_rows = out.count("(new name row")
        reused = out.count("(name row")
        note(f"ok    {len(changes)} name changes of {len(want)} people written in {took:.1f} s ({new_rows} new name "
             f"rows, {reused} reused, {out.count('(the blank row')} cleared)")
        if reused < 6:
            fail(f"only {reused} rows reused, 6 expected")
        # The player_setup.cfg of the folder: the game's own, with the INJURY lines by common name and club.
        text = open(os.path.join(data, "player_setup.cfg"), "rb").read()
        with open(os.path.join(db, "player_setup.cfg"), "wb") as f:
            f.write(text.rstrip(b"\xff").rstrip() + b"\r\n" + "\r\n".join(cfg).encode("cp1252") + b"\r\n")
        note(f"info  player_setup.cfg of the folder: the game's own and {len(cfg)} INJURY lines by common name and club")
        rc1, f1 = faults(app, data)
        rc2, f2 = faults(app, db)
        if f1 != f2:
            fail(f"the whole database check: the source has {f1}, the new folder {f2}")
        else:
            note(f"ok    the whole database check finds the faults of the source in the new folder and no more: {f2}")
        bad = find(app, db, want)
        if bad:
            fail(f"the app's search of the new folder: {len(bad)} problems, first {bad[:5]}")
        else:
            note(f"ok    the app's search of the new folder finds all {len(want)} people by new name and date of birth")
        new = Data(schema, db)
        runs = 0
        for kind in KINDS:
            order, prev = [], None
            for _, n in new.names[kind]:
                if n != prev:
                    order.append(n)
                    prev = n
            old_order, prev = [], None
            for _, n in src.names[kind]:
                if n != prev:
                    old_order.append(n)
                    prev = n
            runs += order != old_order
        if runs:
            fail("a nation's names are no longer in one run as in the source")
        else:
            note("ok    each name table keeps the source's runs by nation (each new row is inside its nation's run)")
    if dgc.folder_md5(data) != before:
        fail("the database the app read changed")
    else:
        note("ok    the database the app read is unchanged byte for byte")
    if dry or fails:
        with open(os.path.join(keep, "check.txt"), "w", encoding="utf-8") as f:
            f.write("\n".join(lines) + "\n")
        print(f"{len(fails)} failures" if fails else "all passed (dry run, no game)")
        return 1 if fails else 0

    program, game = os.path.abspath(program), os.path.abspath(game)
    with concurrent.futures.ThreadPoolExecutor(2) as pool:
        start = time.time()
        first = pool.submit(dgc.play, program, game, repo, os.path.join(keep, "new-game"), db, {}, 0, 1800)
        season = pool.submit(dgc.play, program, game, repo, os.path.join(keep, "season"), db,
                             {"RECOMP_TURBO": "6", "RECOMP_CHECKS": "1"}, dgc.SEASON_DAYS, 3600)
        code, boxes, checks, save = first.result()
        took = time.time() - start
        if code != 0 or boxes or not save:
            fail(f"new game: exit {code}, boxes {boxes[:3]}, save {'there' if save else 'missing'}")
        else:
            bad = find(app, save, want)
            if bad:
                fail(f"new game: {len(bad)} problems in the save, first {bad[:5]}")
            else:
                note(f"ok    new game: started in {took:.0f} s with no box, and the app's search of its save finds all "
                     f"{len(want)} renamed people by new name and date of birth, once each, and none by the old name")
        code, boxes, checks, save = season.result()
        took = time.time() - start
        if code != 0 or boxes or checks or not save:
            fail(f"season: exit {code}, boxes {boxes[:3]}, checks {checks[:3]}, save {'there' if save else 'missing'}")
        else:
            bad = find(app, save, want)
            note(f"ok    season: played to 1 July 2002 at turbo 6 with the daily checks on in {took:.0f} s, no box, no "
                 f"check line, and saved ({len(want) - len(bad)} of {len(want)} renamed people still in the save by "
                 f"new name; people retire or leave the loaded nations)")
    with open(os.path.join(keep, "check.txt"), "w", encoding="utf-8") as f:
        f.write("\n".join(lines) + "\n")
    print(f"{len(fails)} failures" if fails else "all passed")
    return 1 if fails else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
