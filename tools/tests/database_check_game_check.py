#!/usr/bin/env python3
"""The whole database check and fix against real data and the game (full editor spec slice 2, Q677).

Usage:
    python3 tools/tests/database_check_game_check.py <bosman-editor-cli> <schema.json> <game program> <game folder>
        <game repo> --keep <folder> [--also <database folder>]... [--play <database folder>]... [--dry-run]

<game folder> holds the game's Data folder (3.9.68 data), which the check reads and never writes. --also names more
databases to check (the game's season databases, Update Team databases). Then:
    - no false fault: the check of each database agrees with this script's own reader of the same files, fault for
      fault (each link past its table, each own id of a linked table that is not its row, each used name with the
      count 0, each count past its file), and finds no other kind of fault in real data
    - planted: a copy of the Data folder gets a fault of each kind the fix mends, in tables a new game with England
      loads, and a used name with the count 0, which is no fault (the count is the weight of the game's random name
      picks). The check reports each planted fault and the faults of the data itself, nothing else, and a note on the
      name
    - fix: --fix-database writes a new folder; the planted folder is unchanged byte for byte; the new folder has the
      mended values and no fault
    - game: the fixed folder is copied to Databases of a new user folder, settings.txt says database = folder:<name>,
      and the game starts a new game on it (England, Arsenal) and plays at RECOMP_TURBO=6 with RECOMP_CHECKS=1 to 1
      July 2002 and saves: no box, exit 0, a save, no check line. The planted folder before the fix is played too, for
      information (the game's load stops on the count past the file)
    - --play: each of these databases is fixed and played in the same way (a fixed Update Team database)
With --dry-run the check plays no game. Each game waits until the 1-minute load is below 48, fewer than 16 games run
and the disk has 100 GB free. Exit code 0 when every check passes, 1 on a failure, 77 when a path is missing. The keep
folder holds the folders, the reports and check.txt.
"""
import concurrent.futures
import json
import os
import shutil
import struct
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import database_game_check as dgc  # noqa: E402

SKIP = 77


def args_of(argv, name):
    out = []
    while name in argv:
        k = argv.index(name)
        out.append(argv[k + 1])
        del argv[k:k + 2]
    return out


class Reader:
    """This script's own reader of a database through the schema, with the same reading of the Update Team form as
    the app: a table id in format 2 that the schema does not list for it is read with its table's save record, and
    table id 22 with the preferences save record."""

    def __init__(self, schema, folder):
        self.s, self.folder = schema, folder
        db = schema["database"]
        files = {n.lower(): n for n in os.listdir(folder)}
        self.files = {}

        def data(name):
            real = files.get(name.lower())
            if real is None:
                return None
            if real not in self.files:
                self.files[real] = open(os.path.join(folder, real), "rb").read()
            return self.files[real]
        index = data(db["index_file"])
        hf = {f["name"]: f["offset"] for f in db["index_header"]["fields"]}
        self.reserve, self.managers = (struct.unpack_from("<i", index, hf[n])[0]
                                       for n in ("reserve_nation_comps", "manager_rows"))
        ef = {f["name"]: f["offset"] for f in db["index_entry"]["fields"]}
        tids = {t["table_id"]: t for t in db["table_ids"]}
        self.entries = []
        for k in range(db["index_entries"]):
            at = db["index_header"]["size"] + k * db["index_entry"]["size"]
            name = index[at:at + 51].split(b"\0")[0].decode("latin-1")
            tid, count, offset, fmt = (struct.unpack_from("<i", index, at + ef[n])[0]
                                       for n in ("table_id", "count", "offset", "format"))
            if count == 0:
                continue
            if tid in tids:
                t = tids[tid]
                rec = t["record"] if fmt in t["formats"] else schema["tables"][t["table"]]["save"]["record"]
                table = t["table"]
            else:
                rec, table = "preferences", "preferences"
            self.entries.append(dict(k=k, file=name, tid=tid, count=count, offset=offset, rec=rec, table=table,
                                     data=data(name), count_at=at + ef["count"]))
        self.faults = set()
        for e in self.entries:
            size = len(e["data"])
            ends = [x["offset"] for x in self.entries if x is not e and x["file"].lower() == e["file"].lower() and
                    (x["offset"] > e["offset"] or (x["offset"] == e["offset"] and x["k"] > e["k"]))]
            end = min(ends + [size])
            fit = (end - e["offset"]) // schema["records"][e["rec"]]["size"]
            e["rows"] = e["count"]
            if e["count"] < 0 or e["count"] > fit:
                self.faults.add(("index_count", db["index_file"], e["k"], "count", e["count"], str(fit)))
                e["rows"] = fit
        self.tables = {}
        for name, t in schema["tables"].items():
            ids = t["database"]["table_ids"] if "database" in t else [22] if name == "preferences" else []
            spans = [e for i in ids for e in self.entries if e["tid"] == i]
            if spans:
                self.tables[name] = (schema["records"][spans[0]["rec"]], spans)

    def rows(self, table):
        rec, spans = self.tables.get(table, (None, []))
        return sum(e["rows"] for e in spans)

    def each(self, table):
        rec, spans = self.tables[table]
        row = 0
        for e in spans:
            for i in range(e["rows"]):
                yield row, rec, e["data"], e["offset"] + i * rec["size"]
                row += 1

    def check(self):
        s = self.s
        linked, used = set(), {}
        for table in self.tables:
            for f in self.tables[table][0]["fields"]:
                target = f.get("target") if f["type"] == "link" else (
                    f["name"][:-3] if f["type"] == "s32" and f["name"].endswith("_id") and
                    f["name"][:-3] in s["tables"] else None)
                if target:
                    linked.add(target)
        for t in ("first_name", "second_name", "common_name"):
            used[t] = set()
        for table in self.tables:
            rec = self.tables[table][0]
            links = []
            for f in rec["fields"]:
                if f["type"] == "link":
                    links.append((f, f["target"], f["count"], "link"))
                elif f["type"] == "s32" and f["name"].endswith("_id") and f["name"][:-3] in s["tables"]:
                    links.append((f, f["name"][:-3], 1, "name_nation"))
            if not links:
                continue
            limits = {t: self.rows(t) for _, t, _, _ in links}
            for row, _, data, at in self.each(table):
                for f, target, n, kind in links:
                    for k in range(n):
                        v = struct.unpack_from("<i", data, at + f["offset"] + 4 * k)[0]
                        if v < 0:
                            continue
                        if v < limits[target]:
                            if target in used:
                                used[target].add(v)
                            continue
                        name = f"{f['name']}[{k}]" if n > 1 else f["name"]
                        self.faults.add((kind, table, row, name, v, "-1"))
        for table in linked:
            if table not in self.tables:
                continue
            rec = self.tables[table][0]
            idf = next((f for f in rec["fields"] if f["name"] == "id"), None)
            if not idf:
                continue
            for row, _, data, at in self.each(table):
                v = struct.unpack_from("<i", data, at + idf["offset"])[0]
                if v != row:
                    self.faults.add(("id", table, row, "id", v, "-"))
        self.zero_names = {}
        for table, rows in used.items():
            if table not in self.tables:
                continue
            cf = next(f for f in self.tables[table][0]["fields"] if f["name"] == "count")
            n = sum(1 for row, _, data, at in self.each(table) if data[at + cf["offset"]] == 0 and row in rows)
            if n:
                self.zero_names[table] = n
        if self.managers < 0 or self.managers > 16:
            self.faults.add(("index_header", s["database"]["index_file"], -1, "manager_rows", self.managers, "-"))
        return self.faults

    def where(self, table, row, field, k=0):
        for r, rec, data, at in self.each(table):
            if r == row:
                f = next(x for x in rec["fields"] if x["name"] == field)
                e = next(e for e in self.tables[table][1] if e["data"] is data)
                return e["file"], at + f["offset"] + 4 * k
        raise KeyError((table, row))


def report(app, folder):
    rc, out, err = app.run("--check-database", folder, "--format", "tsv")
    got = set()
    for line in out.splitlines():
        if line and not line.startswith("#") and not line.startswith("note\t"):
            p = line.split("\t")
            got.add((p[0], p[1], int(p[2]), p[3], int(p[4]), p[5]))
    return rc, got, out, err


def main(argv):
    keep = dgc.arg(argv, "--keep")
    also = args_of(argv, "--also")
    play_also = args_of(argv, "--play")
    dry = "--dry-run" in argv
    if dry:
        argv.remove("--dry-run")
    if len(argv) != 6 or not keep:
        print(__doc__)
        return 2
    cli, schema_path, program, game, repo = argv[1:6]
    data = os.path.join(game, "Data")
    for p in [cli, schema_path, program, data, repo] + also + play_also:
        if not os.path.exists(p):
            print(f"SKIP  {p} is missing")
            return SKIP
    schema = json.load(open(schema_path))
    keep = os.path.abspath(keep)
    os.makedirs(keep, exist_ok=True)
    app = dgc.App(cli, schema_path)
    lines, fails = [], []

    def note(s):
        lines.append(s)
        print(s, flush=True)

    def fail(s):
        fails.append(s)
        note("FAIL  " + s)

    # No false fault: the app's report equals this script's own reading, on the data and each other database.
    for folder in [data] + also:
        start = time.time()
        rc, got, out, err = report(app, folder)
        took = time.time() - start
        want = Reader(schema, folder).check()
        name = os.path.basename(folder.rstrip("/")) if folder != data else "Data (3.9.68)"
        with open(os.path.join(keep, f"report-{name}.tsv"), "w") as f:
            f.write(out + err)
        kinds = {}
        for g in got:
            kinds[f"{g[0]} {g[1]}.{g[3].split('[')[0]}"] = kinds.get(f"{g[0]} {g[1]}.{g[3].split('[')[0]}", 0) + 1
        if rc not in (0, 3) or got != want:
            fail(f"{name}: exit {rc}, {len(got - want)} faults the reader does not see (first {sorted(got - want)[:3]}), "
                 f"{len(want - got)} it misses (first {sorted(want - got)[:3]}) {err.strip()[:200]}")
        else:
            note(f"ok    {name}: {len(got)} faults in {took:.1f} s, the same as this script's reader: {kinds}")
        notes = [ln for ln in out.splitlines() if ln.startswith("note\t")]
        if notes:
            note(f"info  {name}: {len(notes)} notes, first: {notes[0][5:205]}")

    # Planted faults in a copy of the Data folder.
    before = dgc.folder_md5(data)
    planted = os.path.join(keep, "planted", dgc.NAME)
    shutil.rmtree(os.path.dirname(planted), ignore_errors=True)
    shutil.copytree(data, planted, ignore=shutil.ignore_patterns("*.lng", "*.cfg", "*.ldb"))
    r = Reader(schema, planted)
    base = set(r.check())
    teams = app.search(data, "team", ("name", "nation"), "nation=England")
    first_national = dgc.club_rows(data)
    english = [c for c in sorted(teams) if c < first_national]
    arsenal = next(c for c in english if teams[c]["name"] == "Arsenal")
    others = [c for c in english if c != arsenal][:12]
    abroad = min(app.search(data, "team", ("nation",), "nation=Brazil"))
    staff_rows, clubs, comps = r.rows("staff"), r.rows("club"), r.rows("club_comp")
    people = sorted(app.search(data, "staff", ("club",), "club.nation=England"))[:40]
    plan = [
        ("club", others[0], "manager", 0, staff_rows + 5),
        ("club", others[1], "squad", 0, 99999999),
        ("club", others[2], "coaches", 1, staff_rows),
        ("club", abroad, "stadium", 0, r.rows("stadium") + 1),     # a club the new game leaves out
        ("club", others[4], "last_division", 0, comps + 9),        # the fix keeps comp_060
        ("club", others[5], "clubs_0b3", 0, clubs + 3),
        ("club", others[6], "colours", 2, r.rows("colour")),
        ("staff", people[0], "nation", 0, r.rows("nation") + 1),
        ("staff", people[1], "club", 0, clubs + 100),
        ("staff", people[2], "preferences_clubs", 0, clubs),
        ("staff", people[3], "preferences_staff", 3, staff_rows + 1),
        ("staff_history", 0, "staff", 0, staff_rows + 77),
        ("staff_history", 1, "club", 0, clubs + 77),
        ("comp_history", 0, "clubs", 0, clubs + 1),
        ("nation", 0, "rivals", 0, r.rows("nation")),
        ("city", 0, "nation", 0, r.rows("nation") + 2),
        ("official", 0, "city", 0, r.rows("city") + 5),
        ("stadium", 0, "stadium_48", 0, r.rows("stadium") + 4),    # the fix keeps city
        ("non_player", 0, "staff", 1, staff_rows + 9),
        ("first_name", 0, "nation_id", 0, r.rows("nation") + 7),
    ]
    files = {n: bytearray(d) for n, d in r.files.items()}
    want_planted = set(base)
    for table, row, field, k, value in plan:
        fname, at = r.where(table, row, field, k)
        old = struct.unpack_from("<i", files[fname], at)[0]
        struct.pack_into("<i", files[fname], at, value)
        name = f"{field}[{k}]" if next(f for f in r.tables[table][0]["fields"] if f["name"] == field)["count"] > 1 \
            else field
        kind = "name_nation" if field == "nation_id" else "link"
        want_planted = {w for w in want_planted if w[:4] != (kind, table, row, name)}
        want_planted.add((kind, table, row, name, value, "-1"))
        note(f"info  planted {table} {row} {name}: {old} to {value}")
    # A used second name with the count 0 (the fix leaves it): the second name of the first English person.
    sn_file, sn_at = r.where("staff", people[4], "second_name")
    sn = struct.unpack_from("<i", files[sn_file], sn_at)[0]
    cfile, cat = r.where("second_name", sn, "count")
    files[cfile][cat] = 0
    zero_before = r.zero_names.get("second_name", 0)
    # The officials list 50 more records than their file holds.
    off = next(e for e in r.entries if e["table"] == "official")
    struct.pack_into("<i", files[next(n for n in files if n.lower() == "index.dat")], off["count_at"],
                     off["count"] + 50)
    want_planted.add(("index_count", "index.dat", off["k"], "count", off["count"] + 50, str(off["count"])))
    for n, d in files.items():
        with open(os.path.join(planted, n), "wb") as f:
            f.write(d)
    rc, got, out, err = report(app, planted)
    with open(os.path.join(keep, "report-planted.tsv"), "w") as f:
        f.write(out + err)
    zero_note = f"note\t{zero_before + 1} second_name rows that people use have the count 0"
    if zero_note not in out:
        fail(f"planted: no note on the used second name with the count 0 ({zero_note!r})")
    if rc != 3 or got != want_planted:
        fail(f"planted: exit {rc}, {len(want_planted - got)} planted or data faults not reported "
             f"({sorted(want_planted - got)[:4]}), {len(got - want_planted)} others ({sorted(got - want_planted)[:4]})")
    else:
        note(f"ok    planted: the check reports each of the {len(plan) + 1} planted faults and the "
             f"{len(base)} faults of the data, and nothing else, and a note on the used name with the count 0")

    # The fix.
    planted_md5 = dgc.folder_md5(planted)
    fixed = os.path.join(keep, "fixed", dgc.NAME)
    shutil.rmtree(os.path.dirname(fixed), ignore_errors=True)
    os.makedirs(os.path.dirname(fixed))
    rc, out, err = app.run("--fix-database", planted, "--out", fixed)
    with open(os.path.join(keep, "fix.txt"), "w") as f:
        f.write(out + err)
    if rc != 0 or not os.path.isdir(fixed):
        fail(f"fix: exit {rc}: {err.strip()[:300]}")
    else:
        note(f"ok    fix: wrote {fixed}, {sum(1 for ln in out.splitlines() if ' to ' in ln)} fixes in its note")
    if dgc.folder_md5(planted) != planted_md5:
        fail("fix: the planted folder changed")
    else:
        note("ok    fix: the planted folder is unchanged byte for byte")
    if dgc.folder_md5(data) != before:
        fail("the Data folder changed")
    if os.path.isdir(fixed):
        rc, got, out, err = report(app, fixed)
        left = {w for w in want_planted if w[5] == "-"}
        # With last_division and stadium_48 at -1 the game's load keeps comp_060 and city, so the fix keeps them.
        mine, old = Reader(schema, fixed), Reader(schema, planted)

        def value(rd, t, rw, fd):
            name, at = rd.where(t, rw, fd)
            return struct.unpack_from("<i", rd.files[name], at)[0]
        changed = [(t, rw, fd) for t, rw, fd in (("club", others[4], "comp_060"), ("stadium", 0, "city"))
                   if value(mine, t, rw, fd) != value(old, t, rw, fd)]
        if got != left or changed:
            fail(f"fixed folder: faults {sorted(got)[:5]}, want {sorted(left)}; pair fields changed {changed}")
        else:
            note("ok    fixed folder: no fault left, and club comp_060 and stadium city are as they were")
    for folder in play_also:
        out_db = os.path.join(keep, "play-" + os.path.basename(folder.rstrip("/")), dgc.NAME)
        shutil.rmtree(os.path.dirname(out_db), ignore_errors=True)
        os.makedirs(os.path.dirname(out_db))
        rc, out, err = app.run("--fix-database", folder, "--out", out_db)
        if rc not in (0, 3) or not os.path.isdir(out_db):
            fail(f"--play {folder}: fix exit {rc}: {err.strip()[:300]}")
        else:
            note(f"ok    --play {os.path.basename(folder)}: fixed into {out_db}")
    if dry or fails:
        with open(os.path.join(keep, "check.txt"), "w") as f:
            f.write("\n".join(lines) + "\n")
        print(f"{len(fails)} failures" + (" (dry run, no game)" if dry else "") if fails else
              "all passed (dry run, no game)")
        return 1 if fails else 0

    program, game = os.path.abspath(program), os.path.abspath(game)
    turbo = {"RECOMP_TURBO": "6", "RECOMP_CHECKS": "1"}
    runs = [("fixed", fixed, turbo, dgc.SEASON_DAYS, 3600, True),
            ("unfixed", planted, {}, 0, 900, False)]
    runs += [("play-" + os.path.basename(f.rstrip("/")),
              os.path.join(keep, "play-" + os.path.basename(f.rstrip("/")), dgc.NAME), turbo, dgc.SEASON_DAYS, 3600,
              True) for f in play_also]
    with concurrent.futures.ThreadPoolExecutor(3) as pool:
        start = time.time()
        futures = [(name, must, pool.submit(dgc.play, program, game, repo, os.path.join(keep, "game-" + name), db,
                                            env, days, timeout))
                   for name, db, env, days, timeout, must in runs]
        for name, must, fut in futures:
            code, boxes, checks, save = fut.result()
            took = time.time() - start
            if not must:
                note(f"info  {name}: the planted folder before the fix: exit {code}, boxes {boxes[:2]}, "
                     f"save {'there' if save else 'missing'}")
            elif code != 0 or boxes or checks or not save:
                fail(f"{name}: exit {code}, boxes {boxes[:3]}, checks {checks[:3]}, save {'there' if save else 'missing'}")
            else:
                note(f"ok    {name}: a new game on the folder played to 1 July 2002 at turbo 6 with the daily checks "
                     f"on in {took:.0f} s, with no box and no check line, and saved")
    with open(os.path.join(keep, "check.txt"), "w") as f:
        f.write("\n".join(lines) + "\n")
    print(f"{len(fails)} failures" if fails else "all passed")
    return 1 if fails else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
