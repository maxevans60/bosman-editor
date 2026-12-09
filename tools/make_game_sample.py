#!/usr/bin/env python3
"""Writes the game's values for a sample of rows of a save, for tests/game_sample_test.py.

Usage:
    python3 tools/make_game_sample.py <schema.json> <game dump folder> <out.tsv> [--per-table N]
    python3 tools/make_game_sample.py --database <Data folder> <schema.json> <loader dump folder> <out.tsv>

The game dump folder is the one that the game's tests/schema/save_check.py keeps with --keep <folder>: the game loads
the save, and when its load ends it writes each table as it holds it in memory (tables.tsv and one .bin file a
table). This script reads those bytes with the record layouts of the schema file and writes, for each sampled row,
one line a field: table, row, field, value. Most links in the game's memory are pointers; the script turns a pointer
into the row of its target table, so the value is the same as the app prints for the save. A table whose line in
tables.tsv says "rows" in its links column (finance) holds rows in its links, as the save part does.

Values (the same form as "bosman-editor --format tsv"):
    integers    decimal; a field of count n gives n values, each after one space
    f64         printf "%.17g"
    text        the bytes up to the first 0 byte, windows-1252 to UTF-8, with \\ \\t \\n \\r and other control bytes
                as \\xHH
    date        YYYY-MM-DD, "none" for all 0, "day=D year=Y" for a day the year does not have
    s64         decimal; f32 printf "%.9g"
    old         a field that the schema's old_bytes rule marks as old bytes in that row (finance of a national team)
    link        the row, or "none" for no record. In a save sample, a link outside the target table stops the
                script: an expected value "out" would also pass a wrong target table. In a database sample, "out:N"
                is a value N of the file outside the target's rows
    other       the bytes in hex

--database: the loader dump folder is the output of the game's "make_schema --dump-database <Data folder> <out>" (the
hand port's loader, src/cm3/database.c, before its id pass, so a link holds the value of the file: "out:N" for a value
N outside the target's rows). A table's rows are the records of its table ids in the order of the schema, with the
counts of index.dat. The staff table is left out (the loader holds the 110-byte form, the file the 157-byte form), and
so is a club reputation of 1 (the loader turns 0 into 1, 0x54dc35).

Rows left out of a save: the competition history (the load sorts it), and the national job of the human manager rows (the load
sets it to 0; save_check.py load_changes).
"""
import json
import os
import struct
import sys

SIZES = {"s8": ("<b", 1), "u8": ("<B", 1), "s16": ("<h", 2), "u16": ("<H", 2), "s32": ("<i", 4), "u32": ("<I", 4),
         "s64": ("<q", 8)}
SKIP_TABLES = {"comp_history"}
MONTHS = (31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31)


def text(raw):
    raw = raw.split(b"\0")[0]
    out = []
    for ch in raw.decode("cp1252", errors="replace"):
        c = ord(ch)
        if ch == "\\":
            out.append("\\\\")
        elif ch == "\t":
            out.append("\\t")
        elif ch == "\n":
            out.append("\\n")
        elif ch == "\r":
            out.append("\\r")
        elif c < 0x20 or c == 0x7f:
            out.append("\\x%02x" % c)
        else:
            out.append(ch)
    return "".join(out)


def date(raw):
    day, year, leap = struct.unpack("<hHI", raw)
    if day == 0 and year == 0 and leap == 0:
        return "none"
    days = list(MONTHS)
    if leap:
        days[1] = 29
    if not 0 <= day < sum(days):
        return f"day={day} year={year}"
    month = 0
    while day >= days[month]:
        day -= days[month]
        month += 1
    return f"{year:04d}-{month + 1:02d}-{day + 1:02d}"


def database_sample(argv, per):
    data_dir, schema_path, dump, out_path = argv
    schema = json.load(open(schema_path))
    db = schema["database"]
    index = open(os.path.join(data_dir, db["index_file"]), "rb").read()
    entry = {f["name"]: f for f in db["index_entry"]["fields"]}
    counts = {}
    for k in range(db["index_entries"]):
        at = db["index_header"]["size"] + k * db["index_entry"]["size"]
        tid = struct.unpack_from("<i", index, at + entry["table_id"]["offset"])[0]
        counts[tid] = struct.unpack_from("<i", index, at + entry["count"]["offset"])[0]
    loader = {}
    for line in open(os.path.join(dump, "tables.tsv")):
        tid, rows, size = (int(v) for v in line.split("\t"))
        loader[tid] = (size, open(os.path.join(dump, f"{tid}.bin"), "rb").read())
    rows_of = {name: sum(max(counts.get(t, 0), 0) for t in table["database"]["table_ids"])
               for name, table in schema["tables"].items() if table.get("database")}
    lines = []
    for name, table in schema["tables"].items():
        if not table.get("database") or table["database"]["record"] == "staff_file":
            continue
        record = schema["records"][table["database"]["record"]]
        parts = [(t, max(counts.get(t, 0), 0)) for t in table["database"]["table_ids"]]
        total = sum(n for _, n in parts)
        if total == 0:
            continue
        for r in sorted({0, 1, total - 1} | {total * k // per for k in range(per)}):
            local, tid = r, None
            for t, n in parts:
                if local < n:
                    tid = t
                    break
                local -= n
            size, data = loader[tid]
            base = local * size
            for f in record["fields"]:
                raw = data[base + f["offset"]:base + f["offset"] + f["size"]]
                kind, n = f["type"], f["count"]
                if kind == "link":
                    vals = []
                    for k in range(n):
                        v = struct.unpack_from("<i", raw, 4 * k)[0]
                        rows = rows_of.get(f["target"], 0)
                        vals.append("none" if v == -1 else str(v) if 0 <= v < rows else f"out:{v}")
                    value = " ".join(vals)
                else:
                    value = plain(kind, n, raw)
                if name == "club" and f["name"] == "reputation" and value == "1":
                    continue
                lines.append(f"{name}\t{r}\t{f['name']}\t{value}")
    write(out_path, lines, "loader values of the database; tools/make_game_sample.py --database")
    return 0


def plain(kind, n, raw):
    if kind in SIZES:
        fmt, w = SIZES[kind]
        return " ".join(str(struct.unpack_from(fmt, raw, w * k)[0]) for k in range(n))
    if kind == "f32":
        return " ".join("%.9g" % struct.unpack_from("<f", raw, 4 * k)[0] for k in range(n))
    if kind == "f64":
        return " ".join("%.17g" % struct.unpack_from("<d", raw, 8 * k)[0] for k in range(n))
    if kind == "text":
        return text(raw)
    if kind == "date":
        return " ".join(date(raw[8 * k:8 * k + 8]) for k in range(n))
    return raw.hex()


def write(out_path, lines, what):
    with open(out_path, "w", encoding="utf-8", newline="\n") as f:
        f.write(f"# table\trow\tfield\tvalue ({what})\n")
        f.write("\n".join(lines) + "\n")
    print(f"{len(lines)} values written to {out_path}")


def old_rows(schema, mem, table):
    """The old_bytes rule of a save table with the rows of its target part in the game's memory, or None. In memory
    a table of two parts is one array; the second part is a view of its end (the national clubs)."""
    ob = table["save"].get("old_bytes")
    if not ob:
        return None
    record = schema["records"][table["save"]["record"]]
    link = next(f for f in record["fields"] if f["name"] == ob["link"])
    target = link["target"]
    parts = schema["tables"][target]["save"]["parts"]
    views = [m for m in mem if mem[m]["file"] == target and m != target]
    if parts.index(ob["target_part"]) != 1 or len(views) != 1:
        raise SystemExit(f"old_bytes of {ob}: the memory views of table {target} are not known")
    v, t = mem[views[0]], mem[target]
    first = (v["address"] - t["address"]) // t["size"]
    return dict(ob, offset=link["offset"], target=target, rows=range(first, first + v["count"]))


def in_old(old, data, base, resolve):
    resolve = old.get("resolve", resolve)
    raw = data[base + old["offset"]:base + old["offset"] + 4]
    row = resolve(old["target"], struct.unpack("<i" if resolve.__name__ == "row_link" else "<I", raw)[0])
    return row not in ("none", "out") and int(row) in old["rows"]


def main(argv):
    per = 12
    if "--per-table" in argv:
        k = argv.index("--per-table")
        per = int(argv[k + 1])
        del argv[k:k + 2]
    if "--database" in argv:
        k = argv.index("--database")
        return database_sample([argv[k + 1]] + argv[1:k] + argv[k + 2:], per)
    if len(argv) != 4:
        print(__doc__)
        return 2
    schema = json.load(open(argv[1]))
    dump, out_path = argv[2], argv[3]
    mem = {}
    with open(os.path.join(dump, "tables.tsv")) as f:
        next(f)
        for line in f:
            cols = line.rstrip("\n").split("\t")
            name, address, count, size, data = cols[:5]
            # links: "pointers" (the load turned ids into addresses) or "rows" (the part keeps rows, as finance)
            mem[name] = {"address": int(address), "count": int(count), "size": int(size), "file": data,
                         "links": cols[5] if len(cols) > 5 else "pointers"}
    blobs = {}
    for t in mem.values():
        p = os.path.join(dump, t["file"] + ".bin")
        if t["file"] not in blobs and os.path.exists(p):
            blobs[t["file"]] = open(p, "rb").read()

    def resolve(target, pointer):
        if pointer == 0:
            return "none"
        t = mem.get(target)
        if not t:
            return "out"
        at = pointer - t["address"]
        if 0 <= at < t["count"] * t["size"] and at % t["size"] == 0:
            return str(at // t["size"])
        return "out"

    def row_link(target, v):
        """A link that holds a row: -1 none, else the row, which must be in the target's rows."""
        if v == -1:
            return "none"
        t = mem.get(target)
        return str(v) if t and 0 <= v < t["count"] else "out"

    lines = []
    for name, table in schema["tables"].items():
        if not table.get("save") or name in SKIP_TABLES or name not in mem:
            continue
        record = schema["records"][table["save"]["record"]]
        size, data, count = record["size"], blobs[mem[name]["file"]], mem[name]["count"]
        rows = sorted({0, 1, count - 1} | {count * k // per for k in range(per)})
        old = old_rows(schema, mem, table)
        if old:
            old["resolve"] = row_link if mem[name]["links"] == "rows" else resolve
        if old:
            # Three rows of the old kind as well (a national team's finance).
            rows = sorted(set(rows) | set([r for r in range(count) if in_old(old, data, r * size, resolve)][:3]))
        for r in rows:
            base = r * size
            is_old = bool(old) and in_old(old, data, base, resolve)
            for f in record["fields"]:
                raw = data[base + f["offset"]:base + f["offset"] + f["size"]]
                kind, n = f["type"], f["count"]
                if name == "staff" and f["name"] == "national_job" and data[base + 0x5f] == 1:
                    continue
                if kind == "link" and mem[name]["links"] == "rows":
                    value = " ".join(row_link(f["target"], struct.unpack_from("<i", raw, 4 * k)[0]) for k in range(n))
                elif kind == "link":
                    value = " ".join(resolve(f["target"], struct.unpack_from("<I", raw, 4 * k)[0]) for k in range(n))
                    if "out" in value.split(" "):
                        raise SystemExit(f"{name} row {r} {f['name']}: a pointer outside table {f['target']}")
                else:
                    value = plain(kind, n, raw)
                if is_old and f["name"] not in old["fields_set"]:
                    value = "old"
                elif kind == "link" and "out" in value.split(" "):
                    raise SystemExit(f"{name} row {r} {f['name']}: a link outside table {f['target']}")
                lines.append(f"{name}\t{r}\t{f['name']}\t{value}")
    write(out_path, lines, "game values after its load of the save; tools/make_game_sample.py")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
