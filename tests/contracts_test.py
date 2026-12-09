#!/usr/bin/env python3
"""Tests of contracts, sectioned save parts and scout lists with a small made-up save (slice 7).

Usage:
    python3 tests/contracts_test.py <bosman-editor-cli> <schema.json>

The script builds the save of tests/cli_test.py (search_save) and adds contract.dat and scout_manager.dat, laid out by
the schema's save.sectioned_parts with its own writer. Then it runs the app and checks:
- the tables of the record sections, and refusals of parts whose bytes do not fit the sections;
- each person's contract and loan contract (the contracts whose staff link is the person: a loan is type 6; the first
  of two wins), and the fields the app adds: type, release_clause, clauses, transfer_listed, loan_listed, and a bonus of
  -1 as none (README.md, "Contracts");
- the default columns: the contract's wage, or the staff record's in a database;
- scout lists (--pls): the bytes of the file against the layout of the game's research (README.md, "Scout lists"), the
  players sorted by row and each once, and the refusals.
Exit code 0 when every check passes, else 1.
"""
import json
import os
import shutil
import struct
import sys
import tempfile

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import cli_test as ct  # noqa: E402  (the made-up save, its container writer and the checks)

check, run, put, write = ct.check, ct.run, ct.put, ct.write
MAGIC = 0x24A9E


def fields_of(schema, rec):
    return {f["name"]: f for f in schema["records"][rec]["fields"]}


def record(schema, rec, values):
    """One record of a layout with the given values; links not given are -1."""
    r = schema["records"][rec]
    data = bytearray(r["size"])
    for f in r["fields"]:
        if f["type"] == "link":
            for k in range(f["count"]):
                struct.pack_into("<i", data, f["offset"] + 4 * k, -1)
    for name, v in values.items():
        if isinstance(v, (bytes, bytearray)):
            f = fields_of(schema, rec)[name]
            data[f["offset"]:f["offset"] + len(v)] = v
        else:
            put(r, data, 0, name, v)
    return bytes(data)


# The contracts: (values). Staff rows 0, 1 and 2 are the people of the made-up save.
CONTRACTS = [
    # 0: staff 0, normal, a relegation clause with its fee, no goal bonus, transfer listed
    {"staff": 0, "club": 0, "wage": 5000, "type_and_flags": 2, "clause_relegation": 1, "release_clause_fee": 250000,
     "goal_bonus": -1, "assist_bonus": 100, "clean_sheet_bonus": 0, "transfer_status": 1,
     "start_date": (181, 2005, 0), "end_date": (181, 2009, 0)},
    # 1: staff 0, a loan at club 1: the loan's two bytes of 1 are not clauses
    {"staff": 0, "club": 1, "wage": 0, "type_and_flags": 6 | 0x40, "clause_non_promotion": 1,
     "clause_minimum_fee": 1, "release_clause_fee": 0, "end_date": (150, 2009, 0)},
    # 2: staff 1, a used minimum fee clause (2): no release clause, though the fee stays
    {"staff": 1, "club": 1, "wage": 7000, "type_and_flags": 2, "clause_minimum_fee": 2, "release_clause_fee": 999,
     "transfer_status": 2},
    # 3: staff 1 again, not a loan: the first contract (2) is the one
    {"staff": 1, "club": 0, "wage": 123, "type_and_flags": 2},
    # 4: a free slot
    {"staff": -1, "club": -1, "wage": 1, "type_and_flags": 0},
    # 5: staff 2, rolling, a manager job clause with no fee, and two clauses at once
    {"staff": 2, "club": 0, "wage": 300, "type_and_flags": 1, "clause_manager_job": 1, "clause_non_playing": 1,
     "release_clause_fee": 0, "transfer_status": 2 | 8},
    # 6: a staff link past the rows: no one's
    {"staff": 99, "club": 0, "wage": 2, "type_and_flags": 2},
]


def contract_dat(schema, contracts, version=True, extra=b""):
    out = bytearray(struct.pack("<I", 0))                     # squad status offers
    out += struct.pack("<I", len(contracts))
    for c in contracts:
        out += record(schema, "contract", c)
    out += struct.pack("<I", 0) + struct.pack("<I", 0)        # decision dates, current decision
    out += struct.pack("<H", 0) + struct.pack("<H", 0)        # offers, held offers
    if version:
        out += bytes([1])
    return bytes(out + extra)


FILTERS = bytes((i * 7 + 3) & 0xFF for i in range(0x99))
AFTER = bytes((0xA0 + i) & 0xFF for i in range(0x11))


def scout_dat(schema, manager=2, list_type=1, with_club_table=True):
    """Two searches: 0 with no manager, 1 the short list of the human manager (staff row manager), one result, and a
    club table (assigned_club 0) so that the conditional sections are there."""
    out = bytearray(struct.pack("<i", 2))
    for k in range(2):
        head = record(schema, "player_search", {
            "manager": manager if k == 1 else -1, "slot": k, "magic": MAGIC, "file_version": 1, "list_type": list_type,
            "title": "Short List", "owner_name": "", "lock_password": "secret", "game_seed": 77 + k,
            "assigned_club": 0 if (k == 1 and with_club_table) else -1, "results_capacity": 1 if k == 1 else 0,
            "results_count": 1 if k == 1 else 0})
        out += head
        if k == 1:
            out += record(schema, "search_result", {"staff": 1, "note_rating": 255})
        out += record(schema, "player_search_tail", {"filters": FILTERS if k == 1 else bytes(0x99),
                                                      "unknown_99": AFTER if k == 1 else bytes(0x11)})
        if k == 1 and with_club_table:
            out += record(schema, "scout_club_table", {})
            for _ in range(50):
                out += record(schema, "scout_club_slot", {})
    out += struct.pack("<i", 0)                               # requests
    out += bytes(16)                                          # selected lists
    return bytes(out)


def base_parts(schema):
    parts = ct.search_save(schema, ct.save_parts(schema))
    by = {n: bytearray(d) for n, d in parts}
    staff = schema["records"]["staff"]
    S = staff["size"]
    # Staff 1 is a staff member with no player data: a scout list leaves it out.
    put(staff, by["staff.dat"], S, "player", -1)
    put(staff, by["staff.dat"], S, "non_player", 1)
    for r in range(3):
        put(staff, by["staff.dat"], r * S, "first_name", r)
        put(staff, by["staff.dat"], r * S, "common_name", 2 - r)
        put(staff, by["staff.dat"], r * S, "born", (r, 1980 + r, 0))
    return [(n, bytes(by[n])) for n, _ in parts]


def tsv(out):
    got = {}
    for line in out.splitlines()[1:]:
        cols = line.split("\t")
        got[cols[0]] = cols[1:]
    return got


def pls_expected(schema, save_staff, rows, title):
    """The .pls file the game's research describes for these staff rows (README.md, "Scout lists")."""
    head = record(schema, "player_search", {
        "manager": 2, "slot": 1, "magic": MAGIC, "file_version": 1, "list_type": 1, "title": "Short List",
        "owner_name": "", "lock_password": "secret", "game_seed": 78, "assigned_club": 0, "results_capacity": 1,
        "results_count": 1})
    sf = fields_of(schema, "player_search")
    head = bytearray(head[sf["magic"]["offset"]:sf["game_seed"]["offset"] + 4])
    t = sf["title"]["offset"] - sf["magic"]["offset"]
    head[t:t + len(title) + 1] = title.encode("cp1252") + b"\0"
    p = sf["lock_password"]["offset"] - sf["magic"]["offset"]
    head[p:p + sf["lock_password"]["size"]] = bytes(sf["lock_password"]["size"])
    out = bytearray(head) + struct.pack("<ii", len(rows), len(rows))
    st = fields_of(schema, "staff")
    for r in rows:
        rec = save_staff[r * schema["records"]["staff"]["size"]:(r + 1) * schema["records"]["staff"]["size"]]
        pick = lambda n: rec[st[n]["offset"]:st[n]["offset"] + st[n]["size"]]  # noqa: E731
        out += record(schema, "search_result", {
            "first_name": pick("first_name"), "second_name": pick("second_name"), "common_name": pick("common_name"),
            "staff": r, "born": pick("born"), "date_added": bytes(8), "note_rating": 255})
    filters = bytearray(FILTERS)
    struct.pack_into("<i", filters, 0x18, -1)
    struct.pack_into("<i", filters, 0x1E, -1)
    out += filters + struct.pack("<II", 0, 0) + AFTER + struct.pack("<i", -1) + struct.pack("<I", 0xF2FFFFF2)
    return bytes(out)


def tests(app, schema_path, schema, work):
    parts = base_parts(schema)
    full = parts + [("contract.dat", contract_dat(schema, CONTRACTS)), ("scout_manager.dat", scout_dat(schema))]
    sv = write(os.path.join(work, "contracts.sav"), ct.container(full, 4))
    base = ["--schema", schema_path, "--save", sv]

    # Tables of the record sections.
    code, out, err = run(app, *base, "--tables", "--format", "tsv")
    rows = {l.split("\t")[0]: l.split("\t")[1] for l in out.splitlines()[1:]}
    check("contracts table", rows.get("contract.dat/contracts") == str(len(CONTRACTS)), rows)
    check("empty section table", rows.get("contract.dat/offers") == "0", rows.get("contract.dat/offers"))
    check("group section tables", rows.get("scout_manager.dat/searches/search") == "2" and
          rows.get("scout_manager.dat/searches/results") == "1" and
          rows.get("scout_manager.dat/searches/tail") == "2", rows)
    check("conditional sections", rows.get("scout_manager.dat/searches/club_table") == "1" and
          rows.get("scout_manager.dat/searches/club_slots") == "50", rows)

    # Each person's contracts, in the dump.
    code, out, err = run(app, *base, "--format", "tsv", "--dump", "staff", "0", "--dump", "staff", "1",
                         "--dump", "staff", "2", "--dump", "contract.dat/contracts", "0", "--dump",
                         "contract.dat/contracts", "1", "--dump", "contract.dat/contracts", "2",
                         "--dump", "contract.dat/contracts", "5")
    got = ct.fields(out)
    check("dump of contracts runs", code == 0, err)
    s0, s1, s2 = (got.get(("staff", r), {}) for r in range(3))
    check("contract link", s0.get("contract") == "0" and s0.get("loan") == "1", (s0.get("contract"), s0.get("loan")))
    check("first of two contracts", s1.get("contract") == "2" and s1.get("loan") == "none", s1.get("contract"))
    check("rolling contract", s2.get("contract") == "5", s2.get("contract"))
    c0, c1, c2, c5 = (got.get(("contract.dat/contracts", r), {}) for r in (0, 1, 2, 5))
    check("type", (c0.get("type"), c1.get("type"), c5.get("type")) == ("normal", "loan", "rolling"),
          (c0.get("type"), c1.get("type"), c5.get("type")))
    check("release clause with a clause", c0.get("release_clause") == "250000" and c0.get("clauses") == "relegation",
          (c0.get("release_clause"), c0.get("clauses")))
    check("no release clause on a loan", c1.get("release_clause") == "none" and c1.get("clauses") == "",
          (c1.get("release_clause"), c1.get("clauses")))
    check("a used clause is none", c2.get("release_clause") == "none" and c2.get("release_clause_fee") == "999",
          (c2.get("release_clause"), c2.get("release_clause_fee")))
    check("two clauses, fee 0", c5.get("release_clause") == "0" and c5.get("clauses") == "non-playing, manager job",
          (c5.get("release_clause"), c5.get("clauses")))
    check("bonus -1 is none", c0.get("goal_bonus") == "none" and c0.get("assist_bonus") == "100" and
          c0.get("clean_sheet_bonus") == "0", (c0.get("goal_bonus"), c0.get("assist_bonus")))
    check("listed bits", (c0.get("transfer_listed"), c0.get("loan_listed"), c5.get("transfer_listed"),
                          c5.get("loan_listed")) == ("1", "0", "0", "1"), c5)

    # Search columns.
    code, out, err = run(app, *base, "--search", "player", "--format", "tsv",
                         "--columns", "row,contract.wage,contract.end_date,loan.club,contract.release_clause")
    t = tsv(out)
    check("contract columns", t.get("0") == ["5000", "2009-07-01", "=SUM(A1)", "250000"] and
          t.get("2") == ["300", "", "", "0"], t)
    code, out, err = run(app, *base, "--search", "player", "--format", "tsv")
    check("default columns hold the contract wage", out.splitlines()[0].endswith("\tvalue\tcontract.wage"),
          out.splitlines()[:1])
    code, out, err = run(app, *base, "--search", "staff", "--format", "tsv", "--where", "contract.release_clause!=0",
                         "--columns", "row")
    check("filter with none", tsv(out).keys() == {"1"}, out)
    code, out, err = run(app, *base, "--search", "player", "--list-columns", "--format", "tsv")
    names = [l.split("\t")[0] for l in out.splitlines()]
    check("all holds the contract and four loan fields", "contract.clauses" in names and "loan.end_date" in names and
          "loan.goal_bonus" not in names and "contract.staff" not in names, [n for n in names if "." in n][:12])
    db = os.path.join(work, "Data")
    ct.database(schema, db)
    code, out, err = run(app, "--schema", schema_path, "--database", db, "--search", "player", "--format", "tsv")
    check("database default columns hold the record wage", code == 0 and out.splitlines()[0].endswith("\twage"),
          (code, err, out.splitlines()[:1]))

    # Scout lists.
    staff_bytes = dict(parts)["staff.dat"]
    path = os.path.join(work, "Mes joueurs é.pls")
    code, out, err = run(app, *base, "--search", "player", "--sort", "-row", "--pls", path)
    check("pls written", code == 0 and "2 players written to" in out, (code, out, err))
    want = pls_expected(schema, staff_bytes, [0, 2], "Mes joueurs é")
    got_bytes = open(path, "rb").read() if os.path.exists(path) else b""
    check("pls bytes", got_bytes == want, f"{len(got_bytes)} bytes against {len(want)}; first difference at "
          f"{next((i for i in range(min(len(got_bytes), len(want))) if got_bytes[i] != want[i]), None)}")
    path2 = os.path.join(work, "staff.pls")
    code, out, err = run(app, *base, "--search", "staff", "--pls", path2)
    check("pls leaves out staff with no player data", code == 0 and "1 players written" in out and
          "not players" in out, out)
    code, out, err = run(app, *base, "--search", "player", "--pls", os.path.join(work, "list.csv"))
    check("pls needs .pls", code == 2 and ".pls" in err, (code, err))
    code, out, err = run(app, *base, "--search", "player", "--pls", sv)
    check("pls is not the save", code == 2, (code, err))
    code, out, err = run(app, *base, "--search", "team", "--pls", path)
    check("pls of teams refused", code == 2, (code, err))
    code, out, err = run(app, *base, "--search", "player", "--pls", path, "--csv", os.path.join(work, "a.csv"))
    check("pls with csv refused", code == 2, (code, err))
    code, out, err = run(app, "--schema", schema_path, "--database", db, "--search", "player", "--pls",
                         os.path.join(work, "db.pls"))
    check("pls from a database refused", code == 1 and "needs a save" in err, (code, err))
    nolist = write(os.path.join(work, "nolist.sav"), ct.container(
        parts + [("contract.dat", contract_dat(schema, CONTRACTS)), ("scout_manager.dat", scout_dat(schema, -1))], 4))
    code, out, err = run(app, "--schema", schema_path, "--save", nolist, "--search", "player", "--pls",
                         os.path.join(work, "x.pls"))
    check("pls with no human short list refused", code == 1 and "no short list" in err, (code, err))
    code, out, err = run(app, *base, "--search", "player", "--where", "age>200", "--pls", os.path.join(work, "none.pls"))
    check("pls of no players refused", code == 1 and "no players" in err and
          not os.path.exists(os.path.join(work, "none.pls")), (code, err))
    # Five clauses at once fit the clauses column.
    five = dict(CONTRACTS[0], clause_non_promotion=1, clause_minimum_fee=1, clause_non_playing=1, clause_manager_job=1)
    sv5 = write(os.path.join(work, "five.sav"), ct.container(
        parts + [("contract.dat", contract_dat(schema, [five])), ("scout_manager.dat", scout_dat(schema))], 4))
    code, out, err = run(app, "--schema", schema_path, "--save", sv5, "--format", "tsv", "--dump",
                         "contract.dat/contracts", "0")
    check("five clauses", ct.fields(out).get(("contract.dat/contracts", 0), {}).get("clauses") ==
          "non-promotion, minimum fee, non-playing, relegation, manager job", out[-300:])

    # Parts that do not fit their sections.
    for name, data in (("count past the end", contract_dat(schema, CONTRACTS)[:200]),
                       ("bytes after the last section", contract_dat(schema, CONTRACTS, extra=b"\0\0")),
                       ("an older part with no version", None)):
        old = data is None
        data = contract_dat(schema, CONTRACTS, version=False) if old else data
        bad = write(os.path.join(work, "bad.sav"), ct.container(parts + [("contract.dat", data)], 4))
        code, out, err = run(app, "--schema", schema_path, "--save", bad, "--tables")
        if old:
            check("contract.dat " + name + " opens", code == 0 and "contract.dat/contracts" in out, err)
        else:
            # A part of another layout: the save opens without its tables, and --tables says why.
            check("contract.dat " + name + " leaves out its tables", code == 0 and "contract.dat/" not in out and
                  "does not fit the sections" in err and "staff" in out, (code, err))
            code, out, err = run(app, "--schema", schema_path, "--save", bad, "--search", "player", "--format", "tsv")
            check("contract.dat " + name + ": the record wage", code == 0 and out.splitlines()[0].endswith("\twage"),
                  (code, err))
    # A save without the parts: no contract columns, and the record wage in the defaults.
    plain = write(os.path.join(work, "plain.sav"), ct.container(parts, 4))
    code, out, err = run(app, "--schema", schema_path, "--save", plain, "--search", "player", "--format", "tsv")
    check("save without contract.dat", code == 0 and out.splitlines()[0].endswith("\twage"), (code, err))


def main(argv):
    if len(argv) != 3:
        print(__doc__)
        return 2
    app, schema_path = argv[1], argv[2]
    schema = json.load(open(schema_path))
    work = tempfile.mkdtemp(prefix="bosman-contracts-test-")
    try:
        tests(app, schema_path, schema, work)
    finally:
        shutil.rmtree(work, ignore_errors=True)
    print("PASS" if not ct.failures else f"FAIL: {len(ct.failures)} checks")
    return 0 if not ct.failures else 1


if __name__ == "__main__":
    sys.exit(main(sys.argv))
