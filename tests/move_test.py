#!/usr/bin/env python3
"""Tests of the player move on the command line (--move, spec slice 10) with a small made-up save.

Usage:
    python3 tests/move_test.py <bosman-editor-cli> <schema.json of game 0.8.4>

The save holds five clubs and three national teams, sixty people and their contracts, built so that each rule of the
move has a case. The script reads each new save with its own reader of the container: every part is byte for byte as
before, except the bytes the move must change and the edited part. A refused move writes no file. Exit code 0 when
every check passes.
"""
import json
import os
import shutil
import struct
import sys
import tempfile

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import cli_test as ct  # noqa: E402
import contracts_test as cn  # noqa: E402
import edit_test as et  # noqa: E402

check, run, put = ct.check, ct.run, ct.put
C = "contract.dat/contracts"

CLUBS = 5          # club.dat rows: 0 to 4. Rows 5 to 7 are national teams (nat_club.dat).
NATIONAL = 3
STAFF = 61
SQUAD_END = 60     # staff 10 to 59 fill club 2
FULL = 2           # club 2 has all 50 squad places taken by staff 10 to 59
EMPTY = 3          # club 3 has an empty squad
NO_NATION = 4      # club 4 has no nation


def layout(schema, rec):
    return schema["records"][rec]


def field(schema, rec, name):
    return next(f for f in layout(schema, rec)["fields"] if f["name"] == name)


def links(data, at, f):
    return list(struct.unpack_from(f"<{f['count']}i", data, at + f["offset"]))


def set_links(data, at, f, values):
    values = list(values) + [-1] * (f["count"] - len(values))
    struct.pack_into(f"<{f['count']}i", data, at + f["offset"], *values)


# The people: (club, job, is a player). The contracts follow below.
PEOPLE = {
    0: (0, 11, True),     # a player of club 0, in its first team (team slot 3) and in national team 5
    1: (1, 11, True),     # a player of club 1
    2: (1, 11, True),     # a reserve: his contract is with club 0 (bit 0x40), he plays for its linked side club 1
    3: (1, 11, True),     # on loan from club 0 to club 1
    4: (-1, 11, True),    # a free player: no club, no contract
    5: (0, 8, False),     # a coach, not a player
    6: (1, 12, True),     # a player-manager
    7: (0, 11, True),     # a contract offer names him
    8: (0, 11, True),     # a decision date names him
    9: (0, 11, True),     # in the squads of club 0 and of club 1: the save holds him twice already
    13: (2, 11, True),    # no contract at all, though he has a club
    14: (2, 11, True),    # two contracts that are not loans
    15: (2, 11, True),    # his contract is with club 1, with no reserve bit: the save does not agree on his club
    16: (2, 11, True),    # a promise of squad status names him
    60: (EMPTY, 11, True),  # plays for club 3 under contract, though its squad does not hold him
}


def contracts():
    """The contracts in contract.dat order: (values)."""
    rows = [
        {"staff": 0, "club": 0, "wage": 5000, "type_and_flags": 2, "transfer_status": 1 | 8,
         "squad_status_and_fluency": 0x1A, "start_date": (181, 2005, 0), "end_date": (181, 2009, 0)},
        {"staff": 1, "club": 1, "wage": 700, "type_and_flags": 2, "squad_status_and_fluency": 0x37},
        {"staff": 2, "club": 0, "wage": 300, "type_and_flags": 2 | 0x40, "transfer_status": 2,
         "squad_status_and_fluency": 0x55},
        {"staff": 3, "club": 0, "wage": 900, "type_and_flags": 2},
        {"staff": 3, "club": 1, "wage": 0, "type_and_flags": 6},
        {"staff": 5, "club": 0, "wage": 400, "type_and_flags": 2},
        {"staff": 6, "club": 1, "wage": 800, "type_and_flags": 2},
        {"staff": 7, "club": 0, "wage": 100, "type_and_flags": 2},
        {"staff": 8, "club": 0, "wage": 100, "type_and_flags": 2},
        {"staff": 9, "club": 0, "wage": 100, "type_and_flags": 2},
        {"staff": -1, "club": -1, "wage": 1, "type_and_flags": 0},        # a free slot
        {"staff": 14, "club": 2, "wage": 100, "type_and_flags": 2},
        {"staff": 14, "club": 2, "wage": 200, "type_and_flags": 1},
        {"staff": 15, "club": 1, "wage": 100, "type_and_flags": 2},
        {"staff": 16, "club": 2, "wage": 100, "type_and_flags": 2},
    ]
    for s in range(10, SQUAD_END):
        if s not in (13, 14, 15, 16):
            rows.append({"staff": s, "club": FULL, "wage": 50, "type_and_flags": 2})
    rows.append({"staff": 60, "club": EMPTY, "wage": 50, "type_and_flags": 2})
    return rows


def contract_dat(schema):
    out = bytearray(struct.pack("<I", 1))
    out += cn.record(schema, "squad_status_offer", {"player": 16, "club": 2, "manager": 6, "promised_squad_status": 1})
    rows = contracts()
    out += struct.pack("<I", len(rows))
    for c in rows:
        out += cn.record(schema, "contract", c)
    out += struct.pack("<I", 1) + cn.record(schema, "decision_date", {"staff": 8, "date": (200, 2008, 1)})
    out += struct.pack("<I", 0)                                           # current decision
    out += struct.pack("<H", 1) + cn.record(schema, "contract_offer", {"staff": 7, "club": 3, "wage": 99})
    out += struct.pack("<H", 0) + bytes([1])                              # held offers, version
    return bytes(out)


def contract_at(schema, index):
    """The offset of contract row index in contract.dat (one squad status offer before them)."""
    return 4 + layout(schema, "squad_status_offer")["size"] + 4 + index * layout(schema, "contract")["size"]


def make_save(schema, path):
    parts = dict(cn.base_parts(schema))
    club, staff = layout(schema, "club"), layout(schema, "staff")
    CS, SS = club["size"], staff["size"]
    squad, team = field(schema, "club", "squad"), field(schema, "club", "team")
    data = bytearray()
    for r in range(CLUBS + NATIONAL):
        rec = bytearray(cn.record(schema, "club", {"id": r, "name": f"Club {r}", "nation": 0 if r != NO_NATION else -1}))
        data += rec
    clubs, nat = data[:CLUBS * CS], data[CLUBS * CS:]
    set_links(clubs, 0, squad, [5, 0, 7, 8, 9])                 # club 0
    set_links(clubs, 0, team, [7, 8, -1, 0])
    set_links(clubs, CS, squad, [1, 2, 3, 6, 9])               # club 1: the loanee 3 and 9 again
    set_links(clubs, CS, team, [1, 2])
    set_links(clubs, FULL * CS, squad, range(10, SQUAD_END))       # club 2: full
    set_links(nat, 0, squad, [0, 1])                           # national team 5
    parts["club.dat"], parts["nat_club.dat"] = bytes(clubs), bytes(nat)
    people = bytearray()
    for s in range(STAFF):
        c, job, player = PEOPLE.get(s, (FULL, 11, True))
        people += cn.record(schema, "staff", {"id": s, "first_name": 0, "club": c, "club_job": job,
                                              "player": 0 if player else -1, "non_player": -1 if player else 0,
                                              "national_club": CLUBS if s in (0, 1) else -1})
    parts["staff.dat"] = bytes(people)
    parts["contract.dat"] = contract_dat(schema)
    order = [n for n, _ in cn.base_parts(schema)] + ["contract.dat", schema["save"]["schema_mark"]["part"]]
    parts[schema["save"]["schema_mark"]["part"]] = et.mark(schema)
    with open(path, "wb") as f:
        f.write(ct.container([(n, parts[n]) for n in order], 4))
    return {n: parts[n] for n in order}


def expect_move(schema, parts, who, to):
    """The parts as a move of staff row who to club row to leaves them (a dict of part name to bytes)."""
    club, staff, con = layout(schema, "club"), layout(schema, "staff"), layout(schema, "contract")
    CS, SS = club["size"], staff["size"]
    squad, team = field(schema, "club", "squad"), field(schema, "club", "team")
    out = {n: bytearray(d) for n, d in parts.items()}
    clubs = out["club.dat"]
    for r in range(CLUBS):
        s = links(clubs, r * CS, squad)
        if who in s:
            set_links(clubs, r * CS, squad, [-1 if v == who else v for v in s])
        t = links(clubs, r * CS, team)
        if who in t:
            set_links(clubs, r * CS, team, [-1 if v == who else v for v in t])
    s = links(clubs, to * CS, squad)
    s[s.index(-1)] = who
    set_links(clubs, to * CS, squad, s)
    put(staff, out["staff.dat"], who * SS, "club", to)
    for k, c in enumerate(contracts()):
        if c["staff"] == who and c["type_and_flags"] & 0x3F != 6:
            at = contract_at(schema, k)
            put(con, out["contract.dat"], at, "club", to)
            f = field(schema, "contract", "type_and_flags")
            out["contract.dat"][at + f["offset"]] &= 0xBF
            put(con, out["contract.dat"], at, "transfer_status", 0)
            f = field(schema, "contract", "squad_status_and_fluency")
            out["contract.dat"][at + f["offset"]] &= 0x0F
    return {n: bytes(d) for n, d in out.items()}


def same_parts(name, path, want, edited_count=1):
    """Every part of the new save is the wanted bytes, and the edited part is there."""
    got = et.by_name(path)
    edited = got.pop("bosman_edited.dat", None)
    diff = [n for n in set(got) | set(want) if got.get(n) != want.get(n)]
    check(name, not diff and edited is not None, f"parts that differ: {diff}")
    return got


def tests(app, schema_path, schema, work):
    src = os.path.join(work, "Club.sav")
    parts = make_save(schema, src)
    before = et.md5(src)

    def move(*pairs, out=None, extra=()):
        args = ["--schema", schema_path, "--save", src]
        if out:
            args += ["--out", out]
        for who, to in pairs:
            args += ["--move", str(who), str(to)]
        return run(app, *args, *extra)

    def refused(name, pairs, words, extra=()):
        out = os.path.join(work, "refused.sav")
        rc, o, err = move(*pairs, out=out, extra=extra)
        ok = rc == 1 and words in err and "No file was written" in err and not os.path.exists(out) and \
            et.md5(src) == before and not [n for n in os.listdir(work) if n not in ("Club.sav",)]
        check("refused: " + name, ok, f"rc {rc}, out {o!r}, err {err!r}, files {os.listdir(work)}")

    # A move: the player leaves the squad and first team of club 0, takes the first free place of club 1, and his
    # staff record and contract name club 1. The national team keeps him. Nothing else changes.
    out = os.path.join(work, "moved.sav")
    rc, o, err = move((0, 1), out=out)
    check("a move writes the new save", rc == 0 and os.path.exists(out), err)
    check("a move says what it did", "staff 0" in o and "Club 0" in o and "Club 1" in o, o)
    same_parts("a move changes both squads, the first team, the staff club and the contract, and nothing else", out,
               expect_move(schema, parts, 0, 1))
    check("the save it read is unchanged", et.md5(src) == before)
    rc, o, err = run(app, "--schema", schema_path, "--save", out, "--format", "tsv", "--dump", "staff", "0",
                     "--dump", C, "0", "--dump", "club", "1")
    got = ct.fields(o)
    check("the dump of the new save shows the move", got[("staff", 0)]["club"] == "1" and
          got[(C, 0)]["club"] == "1" and got[("club", 1)]["squad"].split()[:6] == ["1", "2", "3", "6", "9", "0"],
          o)
    check("a moved player is no longer transfer listed, has no squad status and keeps his fluency",
          got[(C, 0)]["transfer_listed"] == "0" and got[(C, 0)]["transfer_status"] == "0" and
          got[(C, 0)]["squad_status_and_fluency"] == str(0x0A), got[(C, 0)])

    # The reserve: his contract is with club 0 and he plays for club 1, its linked side. A move to club 3 takes him
    # out of the squad of club 1, clears the reserve bit and names club 3 in the contract and the staff record.
    out = os.path.join(work, "reserve.sav")
    rc, o, err = move((2, EMPTY), out=out)
    check("a reserve moves", rc == 0, err)
    if rc == 0:
        same_parts("a reserve's move clears the reserve bit and takes him from the linked side", out,
                   expect_move(schema, parts, 2, EMPTY))
    # A reserve moves to the club of his contract: from the linked side to the club itself.
    out = os.path.join(work, "reserve-home.sav")
    rc, o, err = move((2, 0), out=out)
    check("a reserve moves to the club of his contract", rc == 0, err)
    if rc == 0:
        same_parts("... into its squad, with the reserve bit clear", out, expect_move(schema, parts, 2, 0))

    # Two moves in one run, and a move with a --set of the same contract: one new file.
    out = os.path.join(work, "two.sav")
    rc, o, err = move((0, EMPTY), (1, EMPTY), out=out)
    check("two moves in one run", rc == 0, err)
    if rc == 0:
        want = expect_move(schema, expect_move(schema, parts, 0, EMPTY), 1, EMPTY)
        same_parts("two moves fill the first two free places in order", out, want)
    out = os.path.join(work, "with-set.sav")
    rc, o, err = move((0, EMPTY), out=out, extra=("--set", C, "0", "wage=6000"))
    check("a move with a --set of his contract", rc == 0, err)
    if rc == 0:
        rc2, o2, _ = run(app, "--schema", schema_path, "--save", out, "--format", "tsv", "--dump", C, "0",
                         "--dump", "staff", "0")
        got = ct.fields(o2)
        check("... both are in the new save", got[(C, 0)]["club"] == str(EMPTY) and got[(C, 0)]["wage"] == "6000" and
              got[("staff", 0)]["club"] == str(EMPTY) and got[("staff", 0)]["wage"] == "6000", o2)
    # The default name, as for --set.
    rc, o, err = move((0, EMPTY))
    default = os.path.join(work, "Club (edited).sav")
    check("a move without --out writes '<save> (edited).sav'", rc == 0 and os.path.exists(default), err)
    rc, o, err = run(app, "--schema", schema_path, "--save", default, "--move", "0", "1", "--out",
                     os.path.join(work, "again.sav"))
    check("a moved player moves again", rc == 0, err)
    if rc == 0:
        edited = et.by_name(os.path.join(work, "again.sav"))["bosman_edited.dat"]
        count = struct.unpack_from("<I", edited, field_of_part(schema, "edit_count"))[0]
        check("... and the edited part counts 2", count == 2, edited.hex())
        same_parts("... back in club 1, as one move from the first save", os.path.join(work, "again.sav"),
                   expect_move(schema, parts, 0, 1))
    for name in os.listdir(work):
        if name != "Club.sav":
            os.remove(os.path.join(work, name))

    # Refusals: the save stays as it is and no file is written.
    refused("a move into a squad that holds the player already (the 1225 duplicate)", [(9, 1)], "1225")
    refused("a move to his own club, whose squad holds him", [(1, 1)], "1225")
    refused("a move to his own club, whose squad does not hold him", [(60, EMPTY)], "plays for")
    refused("a move into a full squad", [(0, FULL)], "is full")
    refused("a move to a club with no nation", [(0, NO_NATION)], "has no nation")
    refused("a move to a national team", [(0, CLUBS)], "is a national team")
    refused("a club row past the clubs", [(0, CLUBS + NATIONAL)], "no row")
    refused("a staff row past the people", [(STAFF, 1)], "no row")
    refused("a player on loan", [(3, EMPTY)], "is on loan")
    refused("a free player", [(4, EMPTY)], "has no club")
    refused("a person who is not a player", [(5, EMPTY)], "is not a player")
    refused("a player-manager", [(6, EMPTY)], "assistant manager")
    refused("a player with a contract offer", [(7, EMPTY)], "contract offer open")
    refused("a player with a decision date", [(8, EMPTY)], "waits for a decision")
    refused("a player with no contract", [(13, EMPTY)], "has no contract")
    refused("a player with two contracts", [(14, EMPTY)], "two contracts that are not loans")
    refused("a player whose contract and staff record name other clubs", [(15, EMPTY)], "does not agree")
    refused("a player with a promise of squad status", [(16, EMPTY)], "promise of squad status")
    refused("the same player twice in one run", [(0, EMPTY), (0, 1)], "moved more than once")
    refused("a good move with a refused one: nothing is written", [(0, EMPTY), (3, EMPTY)], "is on loan")
    refused("a good move with a refused --set", [(0, EMPTY)], "outside", extra=("--set", C, "0", "wage=-5"))
    # Wrong commands: exit code 2.
    for name, args in (("--move with no club", ["--move", "0"]), ("--move with a word", ["--move", "a", "1"]),
                       ("--move with --search", ["--move", "0", "1", "--search", "player"])):
        rc, o, err = run(app, "--schema", schema_path, "--save", src, *args)
        check("usage: " + name, rc == 2, err)
    rc, o, err = run(app, "--schema", schema_path, "--database", work, "--move", "0", "1")
    check("usage: --move with --database", rc == 2, err)
    rc, o, err = run(app, "--schema", schema_path, "--help")
    check("--help names --move", "--move" in o, o)
    check("the save it read is unchanged at the end", et.md5(src) == before)


def field_of_part(schema, name):
    p = schema["save"]["own_parts"][schema["save"]["edited_part"]["part"]]
    return next(f["offset"] for f in p["fields"] if f["name"] == name)


def main(argv):
    if len(argv) != 3:
        print(__doc__)
        return 2
    app, schema_path = argv[1], argv[2]
    schema = json.load(open(schema_path))
    work = tempfile.mkdtemp(prefix="bosman-move-test-")
    try:
        tests(app, schema_path, schema, work)
    finally:
        shutil.rmtree(work, ignore_errors=True)
    print(f"{len(ct.failures)} failures" if ct.failures else "all passed")
    return 1 if ct.failures else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
