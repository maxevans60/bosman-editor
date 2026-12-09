#!/usr/bin/env python3
"""Writes the expected results of the search tests (tests/search_test.py) from the game's own values.

Usage:
    python3 tools/make_search_expected.py <schema.json> <game dump folder> <out.json>

The game dump folder is the one that the game's tests/schema/save_check.py keeps with --keep <folder> for a save: the
game loads the save and writes each table as it holds it in memory (tables.tsv and one .bin file a table). This script
runs each search case of CASES on those bytes with its own code: it reads the records with the layouts of the schema
file, follows the game's pointers, makes the names, ratings, dates and texts, and applies the filters, the sort and
the limit as README.md ("Search") describes them. It does not use the app's code. The app must give the same rows.

The dump's shown.bin holds attributes 1 to 31 of each player as the game's getter 0x543540 gives them, the values
its profile shows. The output keeps their MD5 in the app's tsv form, so the test checks every rating of the app.

The dump's wages.bin (game branch claude/editor-wage-dump) holds, for each staff row, the game's own links to the
person's contract and loan contract ([0xae2d0c] + id * 0x4f) and the weekly wage of the contract that the game's
get_contract 0x4cf5a0 returns. The contract columns (contract.wage, contract.end_date, loan.club and the rest) follow
those links into the contracts the game loaded (contract.dat:contracts). The app finds the same contracts its own way,
from each contract's staff link, so the test checks that rule against the game's.

Each case of the output holds the rows found (all of them when there are 300 or fewer, else the first 300), their
count and the MD5 of all of them, one decimal row a line.
"""
import hashlib
import json
import math
import os
import struct
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import make_game_sample as sample  # noqa: E402  (text and date forms of the game's values)

KEEP_ROWS = 300

ATTRIBUTES = ["acceleration", "aggression", "agility", "anticipation", "balance", "bravery", "consistency", "corners",
              "crossing", "decisions", "dirtiness", "dribbling", "finishing", "flair", "free_kicks", "handling",
              "heading", "important_matches", "injury_proneness", "jumping", "leadership", "left_foot", "long_shots",
              "marking", "movement", "natural_fitness", "one_on_ones", "pace", "passing", "penalties", "positioning",
              "reflexes", "right_foot", "stamina", "strength", "tackling", "teamwork", "technique", "throw_ins",
              "versatility", "vision", "work_rate"]
PERSONALITY = ["adaptability", "ambition", "determination", "loyalty", "pressure", "professionalism", "sportsmanship",
               "temperament"]
POSITIONS = ["goalkeeper", "sweeper", "defender", "defensive_midfielder", "midfielder", "attacking_midfielder",
             "attacker", "wing_back", "right_side", "left_side", "centre", "free_role"]


def case(name, kind, where=(), sort=None, limit=None):
    return {"name": name, "kind": kind, "where": list(where), "sort": sort, "limit": limit}


CASES = [
    # Details
    case("name contains", "player", ["name~messi"]),
    case("name with accent folded", "player", ["name=cafu|raul"]),
    case("nation", "player", ["nation=Wales"]),
    case("second nation", "player", ["nation2=France"]),
    case("club", "player", ["club=Arsenal"]),
    case("club is not", "player", ["club!=Arsenal", "nation=Iceland"]),
    case("age", "player", ["age<=16", "nation=England"]),
    case("born", "player", ["born>=1991-01-01", "born<1991-03-01"]),
    case("national team", "player", ["national_club=Brazil"]),
    case("club nation path", "player", ["club.nation=Scotland", "age>=36"]),
    case("division path", "player", ["club.division=Premier League", "current_ability>=170"]),
    case("link to a record with no name is a number", "player", ["prefs>=9995", "prefs<10005"], "-prefs", 20),
    case("joined", "player", ["date_joined>=2008-01-01", "club.reputation>=8000"]),
    # Positions
    case("goalkeepers", "player", ["goalkeeper>=20", "nation=England"]),
    case("left wing backs", "player", ["wing_back>=15", "left_side>=15", "current_ability>=150"]),
    case("right attackers", "player", ["attacker>=18", "right_side>=18", "current_ability>=140"]),
    case("free role", "player", ["free_role>=15", "current_ability>=150"]),
    # Ability, reputation, value, wage
    case("current ability", "player", ["current_ability>=180"]),
    case("potential ability", "player", ["potential_ability>=185", "age<=20"]),
    case("ability range", "player", ["current_ability>140", "current_ability<150", "nation=Norway"]),
    case("world reputation", "player", ["world_reputation>=9000"]),
    case("home reputation", "player", ["home_reputation>=9500"]),
    case("current reputation", "player", ["current_reputation>=8000", "nation=Italy"]),
    case("value", "player", ["value>=12000000"]),
    case("wage", "player", ["wage>=70000"]),
    case("wage equals", "player", ["wage=0", "current_ability>=175"]),
    # Contracts (contract.dat): the wage the game shows is the contract's
    case("contract wage", "player", ["contract.wage>=60000"]),
    case("contract wage of the best", "player", ["current_ability>=175"], "-contract.wage,name", 30),
    case("contract ends", "player", ["contract.end_date<2009-07-01", "current_ability>=160"]),
    case("contract type", "player", ["contract.type!=normal", "current_ability>=120"]),
    case("contract club", "player", ["contract.club=Arsenal"], "-contract.wage,name", None),
    case("release clause", "player", ["contract.release_clause>0", "current_ability>=150"]),
    case("release clause names", "player", ["contract.clauses~relegation", "contract.clauses~non-promotion",
                                             "current_ability>=140"]),
    case("manager job clause", "staff", ["contract.clauses=manager job"], "-contract.wage,name", 30),
    case("release clause below", "player", ["contract.release_clause<=500000", "current_ability>=150"],
         "contract.release_clause,name", 25),
    case("on loan", "player", ["loan.end_date>=2001-01-01", "current_ability>=140"]),
    case("loan wage", "player", ["loan.wage>=0", "loan.club~united"]),
    case("loan ends", "player", ["loan.end_date>=2009-06-01", "current_ability>=140"]),
    case("transfer listed", "player", ["contract.transfer_listed=1", "current_ability>=100"]),
    case("loan listed", "player", ["contract.loan_listed=1", "current_ability>=130"]),
    case("bonuses", "player", ["contract.goal_bonus>=2000"], "-contract.assist_bonus,name", None),
    case("clean sheet bonus", "player", ["contract.clean_sheet_bonus>=500"], "-contract.clean_sheet_bonus,name", 30),
    case("staff contract wage", "staff", ["contract.wage>=15000"], "-contract.wage", None),
    case("staff contract ends", "staff", ["contract.end_date<2010-01-01", "current_ability>=150"]),
    case("staff with a wage or no contract", "staff", ["contract.wage!=0", "current_reputation>=8000"]),
    # Sort and limit
    case("best players", "player", [], "-current_ability,name", 40),
    case("cheapest good players", "player", ["current_ability>=160"], "value,-current_ability", 30),
    case("young by potential", "player", ["age<=18"], "-potential_ability,-current_ability,name", 25),
    # Staff
    case("staff ability", "staff", ["current_ability>=190"]),
    case("staff nation and job", "staff", ["nation=England", "club_job=1", "current_reputation>=5000"]),
    case("staff name", "staff", ["name~ferguson"]),
    case("staff personality", "staff", ["determination>=20", "ambition>=20", "current_ability>=150"]),
    case("staff sorted", "staff", ["club.nation=Spain"], "-current_reputation,name", 20),
    # Teams
    case("teams of a nation", "team", ["nation=England", "reputation>=7000"]),
    case("teams of a division", "team", ["division=Serie A"]),
    case("team name", "team", ["name~united"]),
    case("team text order", "team", ["nation=England", "name<c", "name>=b", "reputation>=2000"]),
    case("teams sorted", "team", ["nation=Germany|France"], "-reputation,name", 15),
    case("team manager path", "team", ["manager.nation=Italy", "reputation>=6000"]),
]
for a in ATTRIBUTES:
    CASES.append(case("attribute " + a, "player", [a + ">=17", "current_ability>=150"]))
for a in PERSONALITY:
    CASES.append(case("personality " + a, "player", [a + ">=19", "current_ability>=150"]))
for a in POSITIONS:
    CASES.append(case("position " + a, "player", [a + ">=15", "current_ability>=170"]))

FOLD = {}
for cps, rep in (("ÀÁÂÃÄÅàáâãäå", "a"), ("Ææ", "ae"), ("Çç", "c"), ("ÈÉÊËèéêë", "e"), ("ÌÍÎÏìíîï", "i"),
                 ("Ðð", "d"), ("Ññ", "n"), ("ÒÓÔÕÖØòóôõöø", "o"), ("ÙÚÛÜùúûü", "u"), ("Ýýÿ", "y"), ("Þþ", "th"),
                 ("ß", "ss"), ("Šš", "s"), ("Žž", "z"), ("Œœ", "oe"), ("Ÿ", "y"), ("ƒ", "f")):
    for ch in cps:
        FOLD[ch] = rep


def fold(text):
    return "".join(FOLD.get(ch, ch.lower() if ch < "\x80" else ch) for ch in text)


class Game:
    def __init__(self, schema, dump):
        self.schema = schema
        self.mem = {}
        with open(os.path.join(dump, "tables.tsv")) as f:
            next(f)
            for line in f:
                cols = line.rstrip("\n").split("\t")
                name, address, count, size, data = cols[:5]
                self.mem[name] = {"address": int(address), "count": int(count), "size": int(size), "file": data,
                                  "links": cols[5] if len(cols) > 5 else "pointers"}
        self.blobs = {}
        for t in self.mem.values():
            p = os.path.join(dump, t["file"] + ".bin")
            if t["file"] not in self.blobs and os.path.exists(p):
                self.blobs[t["file"]] = open(p, "rb").read()
        # The memory table of each schema table. A table of two parts is one array in the game (the club table
        # holds the national teams after the clubs, and nat_club is a view of its end), as make_game_sample.py reads.
        self.tables = {}
        for name, table in schema["tables"].items():
            if table.get("save") and name in self.mem and self.mem[name]["count"] > 0:
                self.tables[name] = [name]
        self.records = {name: schema["records"][schema["tables"][name]["save"]["record"]] for name in self.tables}
        # The contracts as the game loaded them, with the game's own links of each person (wages.bin).
        self.links = {}
        m = self.mem.get("contract.dat:contracts")
        wages = os.path.join(dump, "wages.bin")
        if m and os.path.exists(wages) and "contract" in schema["records"]:
            data = self.blobs[m["file"]]
            self.contract_rows = [data[i * m["size"]:(i + 1) * m["size"]] for i in range(m["count"])]
            w = open(wages, "rb").read()
            triples = [struct.unpack_from("<iii", w, i * 12) for i in range(len(w) // 12)]
            assert len(triples) == self.rows("staff"), "wages.bin has a line for each staff row"
            self.links["contract"] = [t[0] for t in triples]
            self.links["loan"] = [t[1] for t in triples]
            rec = schema["records"]["contract"]
            wage = next(f for f in rec["fields"] if f["name"] == "wage")
            for r, (main, _, game_wage) in enumerate(triples):
                # get_contract returns the main contract: its wage is the game's wage of the person.
                want = struct.unpack_from("<i", self.contract_rows[main], wage["offset"])[0] if main >= 0 else -2 ** 31
                assert want == game_wage, (r, main, want, game_wage)
            added = [{"name": n, "type": "added", "count": 1} for n in CONTRACT_ADDED]
            self.records[CONTRACTS] = {"name": "contract", "fields": rec["fields"] + added}
            self.tables[CONTRACTS] = []

    def rows(self, table):
        if table == CONTRACTS:
            return len(self.contract_rows)
        return sum(self.mem[p]["count"] for p in self.tables.get(table, []))

    def record(self, table, row):
        if table == CONTRACTS:
            return self.contract_rows[row]
        for p in self.tables[table]:
            m = self.mem[p]
            if row < m["count"]:
                data = self.blobs[m["file"]]
                return data[row * m["size"]:(row + 1) * m["size"]]
            row -= m["count"]
        raise IndexError(row)

    def pointer_row(self, table, pointer):
        """The row of a pointer into a table, or None."""
        base = 0
        for p in self.tables.get(table, []):
            m = self.mem[p]
            at = pointer - m["address"]
            if pointer and 0 <= at < m["count"] * m["size"] and at % m["size"] == 0:
                return base + at // m["size"]
            base += m["count"]
        return None

    def field(self, table, name):
        for f in self.records[table]["fields"]:
            if f["name"] == name:
                return f
        return None

    def link(self, table, rec, f, row=None):
        if f.get("virtual"):
            v = self.links[f["name"]][row]
            return v if v >= 0 else None
        if table == CONTRACTS or self.mem[self.tables[table][0]]["links"] == "rows":
            v = struct.unpack_from("<i", rec, f["offset"])[0]
            return v if 0 <= v < self.rows(f["target"]) else None
        return self.pointer_row(f["target"], struct.unpack_from("<I", rec, f["offset"])[0])

    def has_names(self, table):
        """Whether a table's records have a name. This is the app's display rule (README "Search": a link to a
        record with no name prints its row), not a fact of the game, so it is written here again from README. In
        schema version 1 the only link target without a name is preferences."""
        name = self.field(table, "name")
        if name and name["type"] == "text":
            return True
        return any(f["type"] == "link" and f["count"] == 1 and f["name"].endswith("_name") and len(f["name"]) >= 5
                   for f in self.records[table]["fields"])

    def label(self, table, row):
        rec = self.record(table, row)
        name = self.field(table, "name")
        if name and name["type"] == "text":
            return sample.text(rec[name["offset"]:name["offset"] + name["size"]])
        parts, common = [], ""
        for f in self.records[table]["fields"]:
            if f["type"] != "link" or f["count"] != 1 or not f["name"].endswith("_name") or len(f["name"]) < 5:
                continue
            r = self.link(table, rec, f)
            if r is None:
                continue
            tn = self.field(f["target"], "name")
            t = sample.text(self.record(f["target"], r)[tn["offset"]:tn["offset"] + tn["size"]])
            if not t:
                continue
            if f["name"] == "common_name":
                common = t
            else:
                parts.append(t)
        return common or " ".join(parts)


CONTRACTS = "contract.dat/contracts"
CONTRACT_ADDED = ["type", "release_clause", "clauses", "transfer_listed", "loan_listed"]
CLAUSES = [("clause_non_promotion", "non-promotion"), ("clause_minimum_fee", "minimum fee"),
           ("clause_non_playing", "non-playing"), ("clause_relegation", "relegation"),
           ("clause_manager_job", "manager job")]


def clauses_of(rec, f):
    """The clauses in a contract (byte 1), not of a loan (type 6), as README.md ("Contracts") says."""
    if rec[f["type_and_flags"]["offset"]] & 0x3f == 6:
        return []
    return [name for field, name in CLAUSES if rec[f[field]["offset"]] == 1]


def release_clause(rec, f):
    if not clauses_of(rec, f):
        return None
    return float(struct.unpack_from("<i", rec, f["release_clause_fee"]["offset"])[0])
CONTRACT_TYPES = {1: "rolling", 2: "normal", 3: "expired", 4: "free", 5: "trial", 6: "loan"}


def contract_added(schema, name, rec):
    """The fields the app adds to a contract, written here again from README.md ("Contracts")."""
    f = {x["name"]: x for x in schema["records"]["contract"]["fields"]}
    flags = rec[f["type_and_flags"]["offset"]]
    status = rec[f["transfer_status"]["offset"]]
    if name == "type":
        return CONTRACT_TYPES.get(flags & 0x3f, "")
    if name == "release_clause":
        return release_clause(rec, f)
    if name == "clauses":
        return ", ".join(clauses_of(rec, f))
    if name == "transfer_listed":
        return float(status & 1)
    if name == "loan_listed":
        return float(status >> 1 & 1)
    raise KeyError(name)


def rating(schema, table, f, rec):
    if table not in schema["tables"]:
        return None
    q = schema["tables"][table]["save"].get("ratings")
    if not q:
        return None
    rule = next((r for r in q["fields"] if r["name"] == f["name"]), None)
    if rule is None:
        return None
    rf = {x["name"]: x for x in schema["records"][schema["tables"][table]["save"]["record"]]["fields"]}

    def whole(name):
        g = rf[name]
        fmt = {"s8": "<b", "u8": "<B", "s16": "<h", "u16": "<H", "s32": "<i", "u32": "<I"}[g["type"]]
        return struct.unpack_from(fmt, rec, g["offset"])[0]

    raw = struct.unpack_from("<b", rec, f["offset"])[0]
    a, w = float(whole(q["ability"])), whole(q["when_field"])
    sw = rule.get("scaled_when") or {}
    if ("equals" in sw and w == sw["equals"]) or ("below" in sw and w < sw["below"]):
        a *= q["scaled_ability"]
    x = q["base"] + q["scale"] * (q["raw_factor"] * raw + a)
    y = (x + q["square"] * x * x) * q["times"] + q["add"]
    y = q["min"] if y <= q["min"] else q["max"] if y >= q["max"] else y
    return float(math.trunc(y))


class Search:
    def __init__(self, game, kind):
        self.g, self.kind = game, kind
        self.table = "club" if kind == "team" else "staff"
        self.ext = None if kind == "team" else game.field("staff", "player" if kind == "player" else "non_player")

    def is_kind(self, row):
        rec = self.g.record(self.table, row)
        if self.kind == "team":
            name = self.g.field("club", "name")
            return rec[name["offset"]] != 0
        return self.g.link(self.table, rec, self.ext) is not None

    def resolve(self, column):
        """[(table, link field)...], (table, final field) or a special name."""
        if column == "row":
            return "row"
        if column == "name" and not self.g.field(self.table, "name"):
            return "name"
        steps, table = [], self.table
        parts = column.split(".")
        for k, part in enumerate(parts):
            f = self.g.field(table, part)
            if f is None and table == "staff" and part in self.g.links:
                f = {"name": part, "type": "link", "count": 1, "target": CONTRACTS, "virtual": True}
            if f is None and k == 0 and self.ext:
                steps.append((table, self.ext))
                table = self.ext["target"]
                f = self.g.field(table, part)
            assert f is not None, column
            if k + 1 == len(parts):
                return steps, (table, f)
            steps.append((table, f))
            table = f["target"]

    def resolve_or_none(self, column):
        try:
            return self.resolve(column)
        except AssertionError:
            return None

    def value(self, column, row):
        """None, a float or a text."""
        how = self.resolve(column)
        if how == "row":
            return float(row)
        if how == "name":
            return self.g.label(self.table, row)
        steps, (table, f) = how
        cur = row
        for t, link in steps:
            cur = self.g.link(t, self.g.record(t, cur), link, cur)
            if cur is None:
                return None
        rec = self.g.record(table, cur)
        if f["type"] == "added":
            return contract_added(self.g.schema, f["name"], rec)
        r = rating(self.g.schema, table, f, rec)
        if r is not None:
            return r
        if f["type"] == "link":
            target = self.g.link(table, rec, f, cur)
            if target is None:
                return None
            # The name of the target ("" for an empty name), or the row (a number) of a record with no name.
            return self.g.label(f["target"], target) if self.g.has_names(f["target"]) else float(target)
        raw = rec[f["offset"]:f["offset"] + f["size"]]
        if f["type"] == "text":
            return sample.text(raw)
        if f["type"] == "date":
            d = sample.date(raw)
            return None if d == "none" else d
        if f["type"] in sample.SIZES:
            v = float(sample.plain(f["type"], 1, raw))
            if table == CONTRACTS and f["name"] in ("goal_bonus", "assist_bonus", "clean_sheet_bonus") and v == -1:
                return None  # README "Contracts": a bonus of -1 is none
            return v
        return sample.plain(f["type"], f["count"], raw)


def matches(flt, v):
    col, op, want = flt
    if v is None:
        return op == "!="
    if isinstance(v, float):
        w = float(want)
        return {"=": v == w, "!=": v != w, "<": v < w, "<=": v <= w, ">": v > w, ">=": v >= w}[op]
    t = fold(v)
    alts = [fold(a) for a in want.split("|")]
    if op == "=":
        return t in alts
    if op == "!=":
        return t not in alts
    if op == "~":
        return any(a in t for a in alts)
    w = fold(want)
    return {"<": t < w, "<=": t <= w, ">": t > w, ">=": t >= w}[op]


def parse_filter(text):
    n = 0
    while n < len(text) and (text[n].isalnum() or text[n] in "_."):
        n += 1
    for op in ("!=", "<=", ">=", "=", "<", ">", "~"):
        if text.startswith(op, n):
            return text[:n], op, text[n + len(op):]
    raise SystemExit("bad filter " + text)


def run(game, c):
    s = Search(game, c["kind"])
    filters = [parse_filter(w) for w in c["where"]]
    found = []
    for row in range(game.rows(s.table)):
        if not s.is_kind(row):
            continue
        if all(matches(f, s.value(f[0], row)) for f in filters):
            found.append(row)
    if c["sort"]:
        keys = c["sort"].split(",")

        def key(row):
            out = []
            for k in keys:
                desc = k.startswith("-")
                v = s.value(k.lstrip("-+"), row)
                if v is None:
                    out.append((1, 0))
                elif isinstance(v, float):
                    out.append((0, (0, -v if desc else v)))
                else:
                    b = fold(v).encode("utf-8")
                    out.append((0, (1, bytes(255 - x for x in b) + b"\xff" if desc else b)))
            return out + [row]
        found.sort(key=key)
    if c["limit"] is not None:
        found = found[:c["limit"]]
    return found


# Attributes 1 to 31 of the getter 0x543540 (jump table 0x543a94, index = attribute - 1), by the field each case
# reads: 10 is the staff record's determination (+0x58), the others are player data bytes.
SHOWN = ["acceleration", "aggression", "agility", "anticipation", "balance", "bravery", "vision", "crossing",
         "decisions", "determination", "dribbling", "finishing", "flair", "handling", "heading", "leadership",
         "jumping", "long_shots", "marking", "movement", "pace", "passing", "positioning", "reflexes", "free_kicks",
         "stamina", "strength", "tackling", "teamwork", "technique", "work_rate"]


def shown_table(dump, game):
    """The 31 shown attributes of every player as the game's getter gave them (shown.bin of the dump), in the tsv
    form of "--search player --columns row,<SHOWN> --format tsv"."""
    path = os.path.join(dump, "shown.bin")
    if not os.path.exists(path):
        raise SystemExit("the game dump has no shown.bin: make it with the game's save_check.py --keep")
    shown = open(path, "rb").read()
    s = Search(game, "player")
    lines = ["\t".join(["row"] + SHOWN)]
    sample = {}
    for row in range(game.rows("staff")):
        if not s.is_kind(row):
            continue
        vals = list(shown[row * 31:row * 31 + 31])
        lines.append("\t".join([str(row)] + [str(v) for v in vals]))
        if row % 200 == 0:
            sample[str(row)] = vals
    text = "".join(l + "\n" for l in lines)
    return {"columns": SHOWN, "count": len(lines) - 1, "md5": hashlib.md5(text.encode()).hexdigest(),
            "sample": sample}


def wages_table(game):
    """Every person's wage as the game gives it (wages.bin: the wage of the contract that get_contract returns) and
    the wage of the loan contract, with the rows of both contracts (the game's own links, wages.bin), in the tsv
    form of "--search <kind> --columns row,contract,loan,contract.wage,loan.wage --format tsv", for players and for
    staff."""
    if not game.links:
        raise SystemExit("the game dump has no wages.bin: make it with the game branch claude/editor-wage-dump")
    out = {}
    for kind in ("player", "staff"):
        s = Search(game, kind)
        lines = ["row\tcontract\tloan\tcontract.wage\tloan.wage"]
        sample = {}
        for row in range(game.rows("staff")):
            if not s.is_kind(row):
                continue
            vals = [shown(s.value(k, row)) for k in ("contract", "loan", "contract.wage", "loan.wage")]
            lines.append("\t".join([str(row)] + vals))
            if row % 500 == 0 or row == 70593:
                sample[str(row)] = vals
        text = "".join(l + "\n" for l in lines)
        out[kind] = {"count": len(lines) - 1, "md5": hashlib.md5(text.encode()).hexdigest(), "sample": sample}
    return out


# Scout lists: a search whose players go to a .pls file, sorted by row and each once.
PLS_CASES = [case("pls argentina", "player", ["nation=Argentina"]),
             case("pls argentina best 20", "player", ["nation=Argentina"], "-current_ability", 20)]


DEFAULT = {"player": ["row", "name", "age", "nation", "club", "current_ability", "potential_ability",
                      "current_reputation", "value", "contract.wage"],
           "staff": ["row", "name", "age", "nation", "club", "club_job", "current_ability", "potential_ability",
                     "current_reputation", "contract.wage"],
           "team": ["row", "name", "nation", "division", "reputation"]}
# CSV cases: the cells of the default columns (and the hidden preset for players) of the rows found.
CSV_CASES = [
    dict(case("csv players", "player", ["club=Arsenal"], "-current_ability,name", 12), columns="default"),
    dict(case("csv hidden", "player", ["nation=Brazil", "current_ability>=170"], "name"), columns="hidden"),
    dict(case("csv staff", "staff", ["club=Juventus"], "name"), columns="default"),
    dict(case("csv teams", "team", ["division=Premier League"], "name"), columns="default"),
]
HIDDEN = ["row", "name", "current_ability", "potential_ability", "consistency", "dirtiness", "important_matches",
          "injury_proneness", "natural_fitness", "one_on_ones", "versatility", "adaptability", "ambition", "determination",
          "loyalty", "pressure", "professionalism", "sportsmanship", "temperament"]
# Compare cases: two rows of a kind, every column of "all".
COMPARE_CASES = [("player", "name=Lionel Messi", "name=Cristiano Ronaldo"),
                 ("player", "name=Gianluigi Buffon", "name=John Terry"),
                 ("staff", "name=Sir Alex Ferguson", "name=Arsène Wenger"),
                 ("team", "name=Arsenal", "name=Chelsea")]


def shown(v):
    if v is None:
        return ""
    if isinstance(v, float):
        return "%.0f" % v
    return v


def all_columns(game, s):
    """The columns of "all", as README.md ("Search") lists them."""
    out = ["row", "name"]
    base = game.records[s.table]

    def left_out(f):
        if f["name"].startswith("unknown_") or f["count"] != 1 or f["name"] == "id":
            return True
        if f["type"] == "link":
            return f["target"] not in game.tables or (s.ext is not None and f["target"] == s.ext["target"])
        return False
    for f in base["fields"]:
        if not left_out(f) and f["name"] not in out:
            out.append(f["name"])
    if s.ext:
        names = {f["name"] for f in base["fields"]}
        for f in game.records[s.ext["target"]]["fields"]:
            if not left_out(f):
                out.append(f"{s.ext['name']}.{f['name']}" if f["name"] in names else f["name"])
    if s.ext and CONTRACTS in game.records:
        # The person's contract, every field that "all" keeps but the link back to the person, and four of a loan.
        for link in ("contract", "loan"):
            for f in game.records[CONTRACTS]["fields"]:
                if f["type"] == "link" and f["target"] == "staff":
                    continue
                if f["type"] != "added" and left_out(f):
                    continue
                if link == "loan" and f["name"] not in ("club", "wage", "start_date", "end_date"):
                    continue
                out.append(f"{link}.{f['name']}")
    return out


def main(argv):
    if len(argv) != 4:
        print(__doc__)
        return 2
    schema = json.load(open(argv[1]))
    game = Game(schema, argv[2])
    out = []
    for c in CASES:
        rows = run(game, c)
        text = "".join(f"{r}\n" for r in rows)
        out.append(dict(c, count=len(rows), md5=hashlib.md5(text.encode()).hexdigest(), rows=rows[:KEEP_ROWS]))
        print(f"{c['name']}: {len(rows)} rows")
    csv_out = []
    for c in CSV_CASES:
        rows = run(game, c)
        srch = Search(game, c["kind"])
        cols = [k for k in (HIDDEN if c["columns"] == "hidden" else DEFAULT[c["kind"]])
                if k in ("row", "name") or srch.resolve_or_none(k)]
        cells = [cols] + [[shown(srch.value(k, r)) for k in cols] for r in rows]
        csv_out.append(dict(c, cells=cells))
        print(f"{c['name']}: {len(rows)} rows, {len(cols)} columns")
    compare_out = []
    for kind, wa, wb in COMPARE_CASES:
        pair = []
        for w in (wa, wb):
            rows = run(game, case("", kind, [w]))
            assert len(rows) == 1, (w, rows)
            pair.append(rows[0])
        srch = Search(game, kind)
        cols = all_columns(game, srch)
        values = []
        for k in cols:
            a, b = srch.value(k, pair[0]), srch.value(k, pair[1])
            diff = ""
            if isinstance(a, float) and isinstance(b, float) and k != "row":
                diff = "%.0f" % (b - a)
                diff = "+" + diff if b - a > 0 else diff
            values.append([k, shown(a), shown(b), diff])
        compare_out.append({"kind": kind, "rows": pair, "values": values})
        print(f"compare {wa} {wb}: rows {pair}, {len(cols)} columns")
    pls_out = []
    for c in PLS_CASES:
        rows = sorted(set(run(game, c)))
        pls_out.append(dict(c, rows=rows))
        print(f"{c['name']}: {len(rows)} players")
    with open(argv[3], "w", encoding="utf-8", newline="\n") as f:
        f.write(json.dumps({"about": "Expected search results from the game's values; tools/make_search_expected.py",
                            "cases": out, "csv": csv_out, "compare": compare_out,
                            "shown": shown_table(argv[2], game), "wages": wages_table(game), "pls": pls_out},
                           indent=1, ensure_ascii=False)
                + "\n")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
