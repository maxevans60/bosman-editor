#!/usr/bin/env python3
"""Tests of Edit mode on the command line (--set, --out, --list-edits) with small made-up saves.

Usage:
    python3 tests/edit_test.py <bosman-editor-cli> <schema.json of game 0.8.4> <schema.json of game 0.8.3>

The saves come from the builders of cli_test.py and contracts_test.py, with the schema mark of game 0.8.4 added. The
script reads each edited save with its own reader of the container, so it does not trust the app's: every part must be
byte for byte as before, except the bytes of the changes and the edited part. Exit code 0 when every check passes.
"""
import hashlib
import json
import os
import shutil
import struct
import sys
import tempfile

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import cli_test as ct  # noqa: E402
import contracts_test as cn  # noqa: E402

check, run, put = ct.check, ct.run, ct.put
HEADER = ct.HEADER


def decode(raw, size):
    out, i = bytearray(), 0
    while len(out) < size:
        b = raw[i]
        i += 1
        if b < 0x81:
            out.append(b)
        else:
            out += bytes([raw[i]]) * (b - 0x80)
            i += 1
    return bytes(out[:size])


def parts_of(path):
    """[(name, size, raw bytes, decoded bytes)] of a save, in header order, and the container version."""
    blob = open(path, "rb").read()
    version, _, count = struct.unpack_from("<3i", blob, 0)
    rows = []
    for k in range(count):
        o = 12 + k * 268
        offset, size = struct.unpack_from("<II", blob, o)
        name = blob[o + 8:o + 268].split(b"\0")[0].decode("latin-1")
        rows.append([name, size, offset])
    ends = sorted(r[2] for r in rows) + [len(blob)]
    out = []
    for name, size, offset in rows:
        end = ends[ends.index(offset) + 1]
        raw = blob[offset:end]
        out.append((name, size, raw, decode(raw, size) if version in (2, 4) else raw[:size]))
    return version, out


def by_name(path):
    return {n: d for n, _, _, d in parts_of(path)[1]}


def mark(schema, version=None, length=None):
    layout = schema["save"]["own_parts"][schema["save"]["schema_mark"]["part"]]
    data = bytearray(layout["size"])
    f = {x["name"]: x for x in layout["fields"]}
    struct.pack_into("<I", data, 0, 1)
    struct.pack_into("<I", data, 4, layout["size"] if length is None else length)
    struct.pack_into("<I", data, f["schema_version"]["offset"], schema["schema_version"] if version is None else version)
    data[f["game_release"]["offset"]:f["game_release"]["offset"] + 5] = b"0.8.4"
    return bytes(data)


def edited_part(schema, app, count, schema_version):
    layout = schema["save"]["own_parts"][schema["save"]["edited_part"]["part"]]
    f = {x["name"]: x for x in layout["fields"]}
    data = bytearray(layout["size"])
    struct.pack_into("<I", data, 0, 1)
    struct.pack_into("<I", data, 4, layout["size"])
    data[f["app_release"]["offset"]:f["app_release"]["offset"] + len(app)] = app.encode()
    struct.pack_into("<I", data, f["edit_count"]["offset"], count)
    struct.pack_into("<I", data, f["schema_version"]["offset"], schema_version)
    return bytes(data)


def merged_part():
    return ("fixtures_#.tmp.parts", ct.merged([("fixtures_2008.tmp", bytes(range(200)) * 3),
                                               ("fixtures_2009.tmp", b"\x90" * 300)]))


def make_save(schema, path, version=4, mark_bytes=None, extra=()):
    parts = cn.base_parts(schema) + [("contract.dat", cn.contract_dat(schema, cn.CONTRACTS)), merged_part()]
    if mark_bytes is not False:
        parts.append((schema["save"]["schema_mark"]["part"], mark_bytes or mark(schema)))
    parts += list(extra)
    with open(path, "wb") as f:
        f.write(ct.container(parts, version))
    return dict(parts)


def md5(path):
    return hashlib.md5(open(path, "rb").read()).hexdigest()


def field(schema, rec, name):
    return next(f for f in schema["records"][rec]["fields"] if f["name"] == name)


def rating(schema, rec_bytes, name):
    """The rating the game shows for a relative attribute (schema.json, save.ratings of the player table)."""
    q = schema["tables"]["player"]["save"]["ratings"]
    rf = next(x for x in q["fields"] if x["name"] == name)
    raw = struct.unpack_from("<b", rec_bytes, field(schema, "player", name)["offset"])[0]
    a = struct.unpack_from("<h", rec_bytes, field(schema, "player", q["ability"])["offset"])[0]
    w = rec_bytes[field(schema, "player", q["when_field"])["offset"]]
    sw = rf.get("scaled_when", {})
    if ("equals" in sw and w == sw["equals"]) or ("below" in sw and w < sw["below"]):
        a *= q["scaled_ability"]
    x = q["base"] + q["scale"] * (q["raw_factor"] * raw + a)
    y = (x + q["square"] * x * x) * q["times"] + q["add"]
    return int(max(q["min"], min(q["max"], y)))


def contract_offset(schema, row):
    """The offset of contract row in contract.dat of make_save: a u32 count of squad status offers (0), the u32 count
    of contracts, then the records."""
    return 8 + row * schema["records"]["contract"]["size"]


def diff_bytes(a, b):
    return [i for i in range(min(len(a), len(b))) if a[i] != b[i]]


def tests(app, schema_path, old_schema_path, schema, work):
    src = os.path.join(work, "game.sav")
    original = make_save(schema, src)
    before = md5(src)
    rc, out, err = run(app, "--version")
    app_release = out.split()[2]

    # --list-edits names the fields and their ranges.
    rc, out, err = run(app, "--schema", schema_path, "--list-edits")
    check("--list-edits runs", rc == 0, err)
    for line in ("current_ability        1 to 200", "finishing              a rating 1 to 20",
                 "unknown_07f            1 to 20 (training facilities)", "wage                   0 to 2000000"):
        check(f"--list-edits: {line.split()[0]}", line in out, out[:400])

    # One edit of each kind.
    P, C, S = schema["records"]["player"], schema["records"]["club"], schema["records"]["staff"]
    out_path = os.path.join(work, "edited.sav")
    sets = [("player", 1, "potential_ability", "150"), ("player", 1, "current_ability", "120"),
            ("player", 1, "finishing", "15"), ("player", 1, "pace", "17"), ("player", 1, "goalkeeper", "20"),
            ("player", 1, "world_reputation", "8000"),
            ("staff", 0, "value", "2500000"), ("non_player", 1, "potential_ability", "90"),
            ("non_player", 1, "current_ability", "80"),
            ("club", 1, "reputation", "7500"), ("club", 1, "unknown_07f", "18"), ("finance", 4, "balance", "-2147483647"),
            ("contract.dat/contracts", 0, "wage", "9000"), ("contract.dat/contracts", 0, "end_date", "2012-06-30"),
            ("contract.dat/contracts", 0, "goal_bonus", "none"),
            ("contract.dat/contracts", 0, "release_clause_fee", "500000000"),
            ("contract.dat/contracts", 1, "wage", "100")]
    args = ["--schema", schema_path, "--save", src, "--out", out_path]
    for t, r, f, v in sets:
        args += ["--set", t, str(r), f"{f}={v}"]
    rc, out, err = run(app, *args)
    check("edits: exit code 0", rc == 0, err + out)
    check("edits: the original is unchanged byte for byte", md5(src) == before)
    check("edits: the output names the new file", f"Edited save written to {out_path}" in out, out)
    check("edits: the rating is printed", "finishing: rating" in out and "-> rating 15" in out, out)
    check("edits: the staff copy of the contract wage is printed", "staff 0" in out and "wage: 5000 -> 9000" in out,
          out)
    if rc != 0:
        return
    got = by_name(out_path)
    edited_name = schema["save"]["edited_part"]["part"]
    check("edits: every part of the save is there, with the edited part",
          set(got) == set(original) | {edited_name}, sorted(set(got) ^ set(original)))
    want_changed = {"player.dat", "staff.dat", "nonplayer.dat", "club.dat", "finance.dat", "contract.dat"}
    for name, data in original.items():
        if name not in want_changed:
            check(f"edits: {name} unchanged", got[name] == data)
    # The player: the bytes of the five fields, and nothing else.
    old, new = original["player.dat"], got["player.dat"]
    o = P["size"]
    rec = new[o:o + P["size"]]
    check("player: current ability 120", struct.unpack_from("<h", rec, field(schema, "player", "current_ability")["offset"])[0] == 120)
    check("player: potential ability 150", struct.unpack_from("<h", rec, field(schema, "player", "potential_ability")["offset"])[0] == 150)
    check("player: world reputation 8000", struct.unpack_from("<h", rec, field(schema, "player", "world_reputation")["offset"])[0] == 8000)
    check("player: pace 17", rec[field(schema, "player", "pace")["offset"]] == 17)
    check("player: goalkeeper 20", rec[field(schema, "player", "goalkeeper")["offset"]] == 20)
    check("player: finishing shows rating 15 with the new ability", rating(schema, rec, "finishing") == 15,
          rating(schema, rec, "finishing"))
    raw = struct.unpack_from("<b", rec, field(schema, "player", "finishing")["offset"])[0]
    check("player: the finishing byte is from -125 to 125", -125 <= raw <= 125, raw)
    allowed = {field(schema, "player", n)["offset"] + k for n in ("current_ability", "potential_ability",
               "world_reputation") for k in range(2)} | {field(schema, "player", n)["offset"] for n in
                                                          ("pace", "goalkeeper", "finishing")}
    changed = diff_bytes(old, new)
    check("player: only the edited bytes of row 1 changed", all(o <= i < 2 * o and i - o in allowed for i in changed),
          changed)
    # Staff 0: the value, the wage copy of its contract (0, its contract) and the end date copy; contract 1 is a loan,
    # so its wage leaves the staff wage alone.
    st = got["staff.dat"][:S["size"]]
    check("staff 0: value 2500000", struct.unpack_from("<i", st, field(schema, "staff", "value")["offset"])[0] == 2500000)
    check("staff 0: wage follows contract 0", struct.unpack_from("<i", st, field(schema, "staff", "wage")["offset"])[0] == 9000)
    day, year, leap = struct.unpack_from("<hHI", st, field(schema, "staff", "contract_end")["offset"])
    check("staff 0: contract end follows contract 0", (day, year, leap) == (181, 2012, 1), (day, year, leap))
    check("staff: only row 0 changed", all(i < S["size"] for i in diff_bytes(original["staff.dat"], got["staff.dat"])))
    # The contracts.
    k0 = contract_offset(schema, 0)
    cr = got["contract.dat"][k0:k0 + schema["records"]["contract"]["size"]]
    cf = lambda n, fmt="<i": struct.unpack_from(fmt, cr, field(schema, "contract", n)["offset"])[0]  # noqa: E731
    check("contract 0: wage 9000", cf("wage") == 9000)
    check("contract 0: goal bonus none (-1)", cf("goal_bonus") == -1)
    check("contract 0: release clause fee", cf("release_clause_fee") == 500000000)
    check("contract 0: end date 30 June 2012", struct.unpack_from("<hHI", cr, field(schema, "contract", "end_date")["offset"]) == (181, 2012, 1))
    k1 = contract_offset(schema, 1)
    check("contract 1: wage 100", struct.unpack_from("<i", got["contract.dat"], k1 + field(schema, "contract", "wage")["offset"])[0] == 100)
    check("contract.dat: same size", len(got["contract.dat"]) == len(original["contract.dat"]))
    cl = got["club.dat"][C["size"]:2 * C["size"]]
    check("club 1: reputation 7500", struct.unpack_from("<h", cl, field(schema, "club", "reputation")["offset"])[0] == 7500)
    check("club 1: training facilities 18", cl[field(schema, "club", "unknown_07f")["offset"]] == 18)
    fin = schema["records"]["finance"]
    check("finance 4: balance", struct.unpack_from("<q", got["finance.dat"], 4 * fin["size"])[0] == -2147483647)
    np = schema["records"]["non_player"]
    check("non-player 1: abilities", struct.unpack_from("<hh", got["nonplayer.dat"], np["size"] + 4) == (80, 90))
    # The edited part.
    check("edited part: app, count 1, schema version", got[edited_name] ==
          edited_part(schema, app_release, 1, schema["schema_version"]), got[edited_name])
    # The merged part: the same bytes as the file held.
    v_old, rows_old = parts_of(src)
    v_new, rows_new = parts_of(out_path)
    raw_old = {n: r for n, _, r, _ in rows_old}
    raw_new = {n: r for n, _, r, _ in rows_new}
    check("container version kept", v_old == v_new == 4)
    check("merged part: the same raw bytes", raw_old["fixtures_#.tmp.parts"] == raw_new["fixtures_#.tmp.parts"])
    check("parts keep their order, the edited part last", [n for n, *_ in rows_new] ==
          [n for n, *_ in rows_old] + [edited_name])
    # The app reads its own result.
    rc, out, err = run(app, "--schema", schema_path, "--save", out_path, "--format", "tsv", "--dump", "player", "1")
    check("the edited save opens in the app", rc == 0 and "current_ability\t120" in out, err)

    # A second edit of the edited save: the count goes to 2, the earlier changes stay.
    again = os.path.join(work, "again.sav")
    rc, out, err = run(app, "--schema", schema_path, "--save", out_path, "--out", again, "--set", "club", "2",
                       "reputation=100")
    check("second edit: exit code 0", rc == 0, err)
    if rc == 0:
        g2 = by_name(again)
        check("second edit: count 2", g2[edited_name] == edited_part(schema, app_release, 2, schema["schema_version"]))
        check("second edit: the first changes stay", g2["player.dat"] == got["player.dat"])
        check("second edit: the edited part is not added twice", [n for n, *_ in parts_of(again)[1]].count(edited_name) == 1)

    # A save with the game's own edited part (an unreadable one written again: app unknown, count 1) gets count 2.
    game_part = os.path.join(work, "game-part.sav")
    make_save(schema, game_part, extra=[(edited_name, edited_part(schema, "unknown", 1, 0))])
    rc, out, err = run(app, "--schema", schema_path, "--save", game_part, "--set", "club", "0", "reputation=50")
    default = os.path.join(work, "game-part (edited).sav")
    check("game's edited part: exit 0, default name", rc == 0 and os.path.exists(default), err + out)
    if os.path.exists(default):
        check("game's edited part: count 2", by_name(default)[edited_name] ==
              edited_part(schema, app_release, 2, schema["schema_version"]))
    rc, out, err = run(app, "--schema", schema_path, "--save", game_part, "--set", "club", "0", "reputation=51")
    check("default name: the next is (edited 2)", rc == 0 and os.path.exists(os.path.join(work, "game-part (edited 2).sav")), err)

    # A position can go back to 0, and a national team (a row of nat_club.dat) is a club like the others.
    pos = os.path.join(work, "pos.sav")
    rc, out, err = run(app, "--schema", schema_path, "--save", src, "--out", pos, "--set", "player", "2",
                       "defender=0", "--set", "club", "4", "reputation=6000")
    check("position 0 and a national team: exit 0", rc == 0, err)
    if rc == 0:
        g = by_name(pos)
        check("position 0 written", g["player.dat"][2 * P["size"] + field(schema, "player", "defender")["offset"]] == 0)
        check("national team reputation in nat_club.dat row 1", struct.unpack_from(
            "<h", g["nat_club.dat"], C["size"] + field(schema, "club", "reputation")["offset"])[0] == 6000)
    check("no temporary file is left after an edit", not [n for n in os.listdir(work) if n.endswith(".part")])

    # A stored container (version 3) stays stored.
    stored = os.path.join(work, "stored.sav")
    make_save(schema, stored, version=3)
    rc, out, err = run(app, "--schema", schema_path, "--save", stored, "--out", os.path.join(work, "stored-out.sav"),
                       "--set", "player", "0", "pace=5")
    check("stored save: exit 0", rc == 0, err)
    if rc == 0:
        v, rows = parts_of(os.path.join(work, "stored-out.sav"))
        p = {n: d for n, _, _, d in rows}
        check("stored save: version 3 kept, the change made", v == 3 and p["player.dat"][field(schema, "player", "pace")["offset"]] == 5)

    # A save of 0.8.3 (no mark) can be edited and gets the edited part.
    old_save = os.path.join(work, "old.sav")
    make_save(schema, old_save, mark_bytes=False)
    rc, out, err = run(app, "--schema", schema_path, "--save", old_save, "--set", "player", "0", "pace=6")
    check("save with no mark: edited", rc == 0 and edited_name in by_name(os.path.join(work, "old (edited).sav")), err)

    # Refusals: exit code 1, a message, and no file.
    def refused(name, extra_args, text, save=src, schema_file=schema_path, code=1):
        target = os.path.join(work, "refused.sav")
        rc, out, err = run(app, "--schema", schema_file, "--save", save, "--out", target, *extra_args)
        check(f"refused: {name}", rc == code and text in err and not os.path.exists(target),
              f"rc {rc}, {err.strip()[:300]}")
        if os.path.exists(target):
            os.remove(target)

    refused("a field Edit mode does not change", ["--set", "player", "0", "id=5"], "Edit mode does not change player id")
    refused("current ability 201", ["--set", "player", "0", "current_ability=201"], "1 to 200")
    refused("reputation 0", ["--set", "club", "0", "reputation=0"], "1 to 10000")
    refused("rating 21", ["--set", "player", "0", "finishing=21"], "give a rating from 1 to 20")
    refused("pace 0", ["--set", "player", "0", "pace=0"], "1 to 20")
    refused("wage above 2,000,000", ["--set", "contract.dat/contracts", "0", "wage=2000001"], "0 to 2000000")
    refused("balance above 17 billion", ["--set", "finance", "4", "balance=17000000001"], "17000000000")
    refused("a bonus below none", ["--set", "contract.dat/contracts", "0", "goal_bonus=-2"], "or none")
    refused("not a number", ["--set", "player", "0", "pace=fast"], "not a whole number")
    refused("current ability above potential", ["--set", "player", "1", "potential_ability=100", "--set", "player",
                                                 "1", "current_ability=120"], "above the potential")
    refused("non-player current ability above potential", ["--set", "non_player", "1", "potential_ability=10",
                                                           "--set", "non_player", "1", "current_ability=150"],
            "above the potential")
    refused("a release clause fee with no clause", ["--set", "contract.dat/contracts", "3", "release_clause_fee=5"],
            "no release clause")
    refused("a release clause fee on a loan", ["--set", "contract.dat/contracts", "1", "release_clause_fee=5"],
            "no release clause")
    refused("a contract of more than 10 years", ["--set", "contract.dat/contracts", "0", "end_date=2016-06-30"],
            "at most 10 years")
    rc, out, err = run(app, "--schema", schema_path, "--save", src, "--out", os.path.join(work, "r.sav"), "--set",
                       "player", "0", "pace=5", "--set", "player", "0", "pace=50")
    check("refused: no change line is printed", "pace" not in out and "->" not in out, out)
    check("refused: no temporary file is left", not [n for n in os.listdir(work) if n.endswith(".part")],
          os.listdir(work))
    refused("contract end before start", ["--set", "contract.dat/contracts", "0", "end_date=2004-01-01"],
            "before it starts")
    refused("a date that does not exist", ["--set", "contract.dat/contracts", "0", "end_date=2009-02-29"],
            "is not a date")
    refused("a table the save does not have", ["--set", "players", "0", "pace=5"], "no table players")
    refused("a row past the table", ["--set", "player", "99", "pace=5"], "no row 99")
    refused("one bad change stops all", ["--set", "player", "0", "pace=5", "--set", "player", "0", "pace=50"], "1 to 20")
    refused("a schema of 0.8.3", ["--set", "player", "0", "pace=5"], "0.8.4", schema_file=old_schema_path)
    newer = os.path.join(work, "newer.sav")
    make_save(schema, newer, mark_bytes=mark(schema, version=2))
    refused("a save of schema version 2", ["--set", "player", "0", "pace=5"], "Get a later Bosman Editor", save=newer)
    rc, out, err = run(app, "--schema", schema_path, "--save", newer, "--tables")
    check("a save of schema version 2 does not open in Scout mode either", rc == 1 and "schema version 2" in err, err)
    broken = os.path.join(work, "broken.sav")
    make_save(schema, broken, mark_bytes=mark(schema, length=4000))
    refused("a broken schema mark", ["--set", "player", "0", "pace=5"], "is broken", save=broken)
    rc, out, err = run(app, "--schema", old_schema_path, "--save", newer, "--tables")
    check("a schema of 0.8.3 ignores the mark it does not describe", rc == 0, err)
    exists = os.path.join(work, "exists.sav")
    open(exists, "wb").write(b"keep")
    rc, out, err = run(app, "--schema", schema_path, "--save", src, "--out", exists, "--set", "player", "0", "pace=5")
    check("refused: --out names a file that is there", rc == 1 and "never writes over" in err and
          open(exists, "rb").read() == b"keep", err)
    rc, out, err = run(app, "--schema", schema_path, "--save", src, "--out", src, "--set", "player", "0", "pace=5")
    check("refused: --out names the save itself", rc == 1 and md5(src) == before, err)
    # Wrong commands: exit code 2.
    rc, out, err = run(app, "--schema", schema_path, "--save", src, "--database", work, "--set", "player", "0",
                       "pace=5")
    check("usage: --set with --save and --database", rc == 2, err)
    rc, out, err = run(app, "--schema", schema_path, "--save", src, "--out", "x.sav")
    check("usage: --out without --set", rc == 2, err)
    rc, out, err = run(app, "--schema", schema_path, "--save", src, "--set", "player", "0", "pace=5", "--search", "player")
    check("usage: --set with --search", rc == 2, err)
    rc, out, err = run(app, "--schema", schema_path, "--save", src, "--set", "player", "x", "pace=5")
    check("usage: --set with no row number", rc == 2, err)
    check("the original is still unchanged at the end", md5(src) == before)


def main(argv):
    if len(argv) != 4:
        print(__doc__)
        return 2
    app, schema_path, old_schema_path = argv[1], argv[2], argv[3]
    schema = json.load(open(schema_path))
    work = tempfile.mkdtemp(prefix="bosman-edit-test-")
    try:
        tests(app, schema_path, old_schema_path, schema, work)
    finally:
        shutil.rmtree(work, ignore_errors=True)
    print(f"{len(ct.failures)} failures" if ct.failures else "all passed")
    return 1 if ct.failures else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
