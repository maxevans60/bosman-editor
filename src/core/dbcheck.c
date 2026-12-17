/* The whole database check and its fix (spec of the full editor, slice 2, Q677).
 *
 * The check reads index.dat and the files it lists through the schema file, and reports every fault:
 * - an entry of index.dat that lists more records than its file holds before the next table of that file or the
 *   file's end, or fewer than none. The game's load fails there (a short read). Fewer records than the file holds is
 *   no fault: the game reads the count and the Update Team files often hold more, or part of a record, at the end.
 * - the index header: more reserve nation comps than the game's 127 reserve rows or the file holds, and manager rows
 *   outside 0 to 16 (the load adds 16 less this many staff and name rows).
 * - an entry of index.dat that cannot be read: a file that is not there, an offset outside its file, a table id or a
 *   format that the schema does not describe, a table id listed twice.
 * - every link of every record (each field of type link in the schema, and each s32 field named <table>_id) that
 *   points past the rows of its table. A negative link is no record to the game (its load turns each id below 0 into
 *   no record) and to the app, so it is no fault, -1 or not.
 * - the id of a row that is not its row, in a table that some record links to (the game finds a row by its place).
 *   A table that nothing links to (staff history, competition history) may hold other ids: the Update Team data does.
 * A name row with the count 0 that a person uses gets a note: the count is the weight of the game's random picks of
 * names (it is the number of people with the name in only about half of the 3.9.68 names), so 0 only means the game
 * never picks the name for a new person.
 * The fix mends the index counts (to the records the file holds) and the links that point to nothing (to -1), and
 * nothing else. The game's load clears club comp_060 when club last_division is past its competitions, and stadium
 * city when stadium_48 is past its stadiums (database_links.c). With the id at -1 the game keeps both, so the fix keeps
 * them too: they are links of their own, checked as such.
 *
 * The Update Team databases keep staff.dat in the form the game keeps in memory: table id 6 in format 2, with the
 * 110-byte staff record, and the preferences rows as table id 22. The schema of game 0.8.4 lists neither. The check
 * reads a format the schema does not list for a table id as the table's save record when the format is 2 (the game's
 * readers read format 2 as a copy of the record in memory), and a table id the schema does not list as the one table
 * with no database form that the database's records link to, when its rows fill their place. A note says so.
 * Copyright (C) 2026 Bosman Editor authors. GPL v3 or later (LICENSE). */
#include "dbcheck.h"

#include <ctype.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "edit.h"
#include "files.h"
#include "version.h"

/* The index header (schema: database.index_header): the game keeps 127 reserve rows of club comps (the save's note on
 * nation_comp.dat) and adds 16 less manager_rows manager rows to the staff and name tables (0x52898d). */
#define RESERVE_ROWS 127
#define MANAGER_ROWS 16
/* The table id whose entry the reserve nation comps follow (the note of reserve_nation_comps, 0x52bbd4). */
#define NATION_COMP_ID 16

typedef struct {
    int k;
    char file[64];
    int table_id, count, offset, format;
    int file_no;                  /* -1: not there */
    const schema_record *record;  /* NULL: not readable */
    int table;                    /* the schema table, or -1 */
    long rows;                    /* the records the check reads: the count, or what the file holds */
    long reserve;                 /* table id 16: the reserve rows read after the records */
    int twice;                    /* a later entry of a table id listed before: not read */
    size_t count_at;              /* the byte of the count in the index file */
} entry;

typedef struct {
    int readable;
    const schema_record *record;
    long rows;
    int span_count;
    struct span {
        int file_no;
        size_t offset;
        long first, rows;
    } spans[4];
    char why[200]; /* why it is not readable */
    /* No entry of the index lists records of it: the links into it that are not below 0, and the first of them. */
    int empty;
    long links_in, first_row;
    char first_from[140];
} table_view;

typedef struct {
    const schema *s;
    edit_db_file *files;
    int file_count;
    int index_no;
    entry *entries;
    int entry_count;
    table_view *tables;
    dbcheck_report *r;
    int failed; /* out of memory */
} check;

static int32_t s32_at(const unsigned char *p) {
    return (int32_t)((uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24);
}

static void put_s32(unsigned char *p, int32_t v) {
    uint32_t u = (uint32_t)v;
    p[0] = (unsigned char)u;
    p[1] = (unsigned char)(u >> 8);
    p[2] = (unsigned char)(u >> 16);
    p[3] = (unsigned char)(u >> 24);
}

static int same_name(const char *a, const char *b) {
    while (*a && *b && tolower((unsigned char)*a) == tolower((unsigned char)*b)) {
        a++;
        b++;
    }
    return !*a && !*b;
}

static int find_file(const check *c, const char *name) {
    for (int i = 0; i < c->file_count; i++)
        if (same_name(c->files[i].name, name))
            return i;
    return -1;
}

static dbcheck_fault *add_fault(check *c, int kind, const char *table, long row, const char *field, long long value) {
    dbcheck_report *r = c->r;
    if (r->count == r->cap) {
        int cap = r->cap ? r->cap * 2 : 64;
        dbcheck_fault *grown = realloc(r->faults, (size_t)cap * sizeof *grown);
        if (!grown) {
            c->failed = 1;
            return NULL;
        }
        r->faults = grown;
        r->cap = cap;
    }
    dbcheck_fault *f = &r->faults[r->count++];
    memset(f, 0, sizeof *f);
    f->kind = kind;
    snprintf(f->table, sizeof f->table, "%s", table);
    f->row = row;
    snprintf(f->field, sizeof f->field, "%s", field);
    f->value = value;
    f->file = -1;
    return f;
}

static void add_note(check *c, const char *text) {
    dbcheck_report *r = c->r;
    for (int i = 0; i < r->note_count; i++)
        if (strcmp(r->notes[i], text) == 0)
            return;
    char **grown = realloc(r->notes, (size_t)(r->note_count + 1) * sizeof *grown);
    char *copy = malloc(strlen(text) + 1);
    if (grown)
        r->notes = grown;
    if (!grown || !copy) {
        free(copy);
        c->failed = 1;
        return;
    }
    strcpy(copy, text);
    r->notes[r->note_count++] = copy;
}

static int table_index(const schema *s, const schema_table *t) {
    return t ? (int)(t - s->tables) : -1;
}

/* Whether a format is one the schema lists for a table id. */
static int format_listed(const schema_table_id *tid, int format) {
    for (int f = 0; f < tid->format_count; f++)
        if (tid->formats[f] == format)
            return 1;
    return 0;
}

/* The table that a field links to: the target of a link, or the table <name> of an s32 field named <name>_id. */
static const schema_table *link_target(const schema *s, const schema_field *f) {
    if (f->type == FIELD_LINK)
        return f->target ? schema_find_table(s, f->target) : NULL;
    size_t n = strlen(f->name);
    if (f->type != FIELD_S32 || f->count != 1 || n <= 3 || strcmp(f->name + n - 3, "_id") != 0)
        return NULL;
    char base[64];
    if (n - 3 >= sizeof base)
        return NULL;
    memcpy(base, f->name, n - 3);
    base[n - 3] = 0;
    return schema_find_table(s, base);
}

/* ---- index.dat ---- */

static int read_index(check *c, const char *folder, char *err, size_t err_size) {
    const schema *s = c->s;
    c->index_no = find_file(c, s->index_file);
    if (c->index_no < 0) {
        snprintf(err, err_size, "The folder %s has no %s, so it is not a database folder.", folder, s->index_file);
        return 0;
    }
    const edit_db_file *ix = &c->files[c->index_no];
    size_t need = (size_t)s->index_header.size + (size_t)s->index_entries * (size_t)s->index_entry.size;
    if (ix->size < need) {
        snprintf(err, err_size, "The %s of %s is broken: %zu bytes, the schema needs %zu. The app cannot check it.",
                 s->index_file, folder, ix->size, need);
        return 0;
    }
    const schema_field *ffile = schema_find_field(&s->index_entry, "file");
    const schema_field *fid = schema_find_field(&s->index_entry, "table_id");
    const schema_field *fcount = schema_find_field(&s->index_entry, "count");
    const schema_field *foff = schema_find_field(&s->index_entry, "offset");
    const schema_field *ffmt = schema_find_field(&s->index_entry, "format");
    if (!ffile || !fid || !fcount || !foff || !ffmt || fid->size != 4 || fcount->size != 4 || foff->size != 4 ||
        ffmt->size != 4) {
        snprintf(err, err_size, "The schema's index entry has no file, table_id, count, offset and format.");
        return 0;
    }
    c->entries = calloc((size_t)s->index_entries + 1, sizeof *c->entries);
    if (!c->entries) {
        snprintf(err, err_size, "Out of memory.");
        return 0;
    }
    for (int k = 0; k < s->index_entries; k++) {
        size_t at = (size_t)s->index_header.size + (size_t)k * (size_t)s->index_entry.size;
        const unsigned char *e = ix->data + at;
        entry *x = &c->entries[c->entry_count++];
        x->k = k;
        size_t n = 0;
        while (n < (size_t)ffile->size && n < sizeof x->file - 1 && e[ffile->offset + n])
            n++;
        memcpy(x->file, e + ffile->offset, n);
        x->file[n] = 0;
        x->table_id = s32_at(e + fid->offset);
        x->count = s32_at(e + fcount->offset);
        x->offset = s32_at(e + foff->offset);
        x->format = s32_at(e + ffmt->offset);
        x->count_at = at + (size_t)fcount->offset;
        x->file_no = -1;
        x->table = -1;
    }
    return 1;
}

/* The record of each entry, its file and the records its file holds. */
static void read_entries(check *c) {
    const schema *s = c->s;
    char text[600];
    for (int i = 0; i < c->entry_count; i++) {
        entry *x = &c->entries[i];
        if (x->count == 0)
            continue; /* an unused entry (table id 8 of the shipped index, the empty entries at the end) */
        for (int j = 0; j < i; j++)
            if (c->entries[j].count != 0 && c->entries[j].table_id == x->table_id) {
                dbcheck_fault *f = add_fault(c, DBF_INDEX, s->index_file, x->k, "table_id", x->table_id);
                if (f)
                    snprintf(f->text, sizeof f->text, "Table id %d is listed twice (entries %d and %d). The check does "
                             "not read the table, nor any link into it.", x->table_id, c->entries[j].k, x->k);
                x->count = 0; /* checked once, by its first entry */
                x->twice = 1;
                break;
            }
        if (x->count == 0)
            continue;
        x->file_no = find_file(c, x->file);
        if (x->file_no < 0) {
            dbcheck_fault *f = add_fault(c, DBF_INDEX, s->index_file, x->k, "file", x->table_id);
            if (f)
                snprintf(f->text, sizeof f->text, "The file %s of table id %d is not in the folder.", x->file,
                         x->table_id);
            continue;
        }
        if (x->offset < 0 || (size_t)x->offset > c->files[x->file_no].size) {
            dbcheck_fault *f = add_fault(c, DBF_INDEX, s->index_file, x->k, "offset", x->offset);
            if (f)
                snprintf(f->text, sizeof f->text, "Table id %d starts at byte %d of %s, which has %zu bytes.",
                         x->table_id, x->offset, x->file, c->files[x->file_no].size);
            x->file_no = -1;
            continue;
        }
        const schema_table_id *tid = schema_find_table_id(s, x->table_id);
        if (!tid)
            continue; /* after the others (read_unknown) */
        x->table = table_index(s, tid->table);
        if (format_listed(tid, x->format)) {
            x->record = tid->record;
        } else if (x->format == 2 && tid->table->save_record) {
            x->record = tid->table->save_record;
            snprintf(text, sizeof text, "%s (table id %d) is in format 2, which schema version %d does not list for it. "
                     "The check reads it with the record %s (%d bytes), the form the game keeps in memory, as the "
                     "Update Team databases hold it.", x->file, x->table_id, s->version, x->record->name,
                     x->record->size);
            add_note(c, text);
        } else {
            dbcheck_fault *f = add_fault(c, DBF_INDEX, s->index_file, x->k, "format", x->format);
            if (f)
                snprintf(f->text, sizeof f->text, "%s (table id %d) is in format %d, which schema version %d does not "
                         "describe. The game reads only the formats it knows.", x->file, x->table_id, x->format,
                         s->version);
        }
    }
}

/* Whether a record that the database holds links to table t. */
static int linked_from_database(const check *c, int t) {
    const schema *s = c->s;
    for (int i = 0; i < c->entry_count; i++) {
        const schema_record *r = c->entries[i].record;
        for (int f = 0; r && f < r->field_count; f++)
            if (table_index(s, link_target(s, &r->fields[f])) == t)
                return 1;
    }
    return 0;
}

/* The end of the room of an entry: the start of the next entry of its file, or the file's end. */
static size_t room_end(const check *c, const entry *x) {
    size_t end = c->files[x->file_no].size;
    for (int j = 0; j < c->entry_count; j++) {
        const entry *y = &c->entries[j];
        if (y == x || y->count == 0 || y->file_no != x->file_no || y->offset < 0)
            continue;
        if ((y->offset > x->offset || (y->offset == x->offset && y->k > x->k)) && (size_t)y->offset < end)
            end = (size_t)y->offset;
    }
    return end;
}

/* A table id that the schema does not list: the one table with no database form that a record of the database links
 * to (the preferences rows of the Update Team staff form), when the entry's rows fill their room. */
static void read_unknown(check *c) {
    const schema *s = c->s;
    char text[600];
    for (int i = 0; i < c->entry_count; i++) {
        entry *x = &c->entries[i];
        if (x->count == 0 || x->file_no < 0 || schema_find_table_id(s, x->table_id))
            continue;
        int found = -1, candidates = 0;
        for (int t = 0; t < s->table_count; t++) {
            const schema_table *st = &s->tables[t];
            if (st->database_record || !st->save_record || !linked_from_database(c, t))
                continue;
            int taken = 0;
            for (int j = 0; j < c->entry_count; j++)
                taken |= c->entries[j].table == t;
            if (!taken) {
                found = t;
                candidates++;
            }
        }
        if (candidates == 1 && x->count > 0) {
            size_t room = room_end(c, x) - (size_t)x->offset;
            long fit = (long)(room / (size_t)s->tables[found].save_record->size);
            if (fit >= x->count) {
                x->table = found;
                x->record = s->tables[found].save_record;
                snprintf(text, sizeof text, "Table id %d of %s, which schema version %d does not list, holds the rows of "
                         "%s: the database's records link to them and the schema gives them no database table id. The "
                         "check reads them with the record %s (%d bytes), as the Update Team databases hold them.",
                         x->table_id, x->file, s->version, s->tables[found].name, x->record->name, x->record->size);
                add_note(c, text);
                continue;
            }
        }
        dbcheck_fault *f = add_fault(c, DBF_INDEX, s->index_file, x->k, "table_id", x->table_id);
        if (f)
            snprintf(f->text, sizeof f->text, "Table id %d (%s, %d records) is not one that schema version %d "
                     "describes, so the app cannot read it.", x->table_id, x->file, x->count, s->version);
    }
}

/* The counts against the files, and the index header. */
static void check_counts(check *c) {
    const schema *s = c->s;
    const edit_db_file *ix = &c->files[c->index_no];
    const schema_field *freserve = schema_find_field(&s->index_header, "reserve_nation_comps");
    const schema_field *fmanager = schema_find_field(&s->index_header, "manager_rows");
    long reserve = freserve && freserve->size == 4 ? s32_at(ix->data + freserve->offset) : 0;
    int reserve_seen = 0;
    for (int i = 0; i < c->entry_count; i++) {
        entry *x = &c->entries[i];
        if (x->count == 0 || x->file_no < 0 || !x->record)
            continue;
        size_t room = room_end(c, x) - (size_t)x->offset;
        long fit = (long)(room / (size_t)x->record->size);
        /* The reserve nation comps follow the records of table id 16 in the file, so a too high count leaves room
           for them. */
        long keep = x->table_id == NATION_COMP_ID && reserve > 0 && reserve <= RESERVE_ROWS ? reserve : 0;
        x->rows = x->count;
        if (x->count < 0 || x->count > fit) {
            dbcheck_fault *f = add_fault(c, DBF_INDEX_COUNT, s->index_file, x->k, "count", x->count);
            if (f) {
                if (x->count < 0)
                    snprintf(f->text, sizeof f->text, "Table id %d (%s) lists %d records, and the game's load stops on "
                             "a count below 0. The file holds %ld records of %d bytes there.", x->table_id, x->file,
                             x->count, fit, x->record->size);
                else
                    snprintf(f->text, sizeof f->text, "Table id %d (%s) lists %d records, and the file holds %ld "
                             "records of %d bytes from byte %d%s. The game's load stops on the short read.",
                             x->table_id, x->file, x->count, fit, x->record->size, x->offset,
                             room_end(c, x) < c->files[x->file_no].size ? " to the next table of the file" : "");
                f->fixable = 1;
                f->fix = fit > keep ? fit - keep : fit;
                f->file = c->index_no;
                f->at = x->count_at;
            }
            x->rows = fit > keep ? fit - keep : fit;
        }
        if (x->table_id == NATION_COMP_ID)
            reserve_seen = 1;
        if (x->table_id == NATION_COMP_ID && reserve > 0) {
            long more = fit - x->rows;
            x->reserve = reserve <= more ? reserve : (more > 0 ? more : 0);
            if (x->reserve > RESERVE_ROWS)
                x->reserve = RESERVE_ROWS;
            if (reserve > RESERVE_ROWS || reserve > more) {
                dbcheck_fault *f = add_fault(c, DBF_INDEX_HEADER, s->index_file, -1, "reserve_nation_comps", reserve);
                if (f)
                    snprintf(f->text, sizeof f->text, "The index header has %ld reserve nation comps after table id "
                             "%d. The game keeps %d reserve rows, and %s holds %ld more records there.", reserve,
                             NATION_COMP_ID, RESERVE_ROWS, x->file, more > 0 ? more : 0);
            }
        }
    }
    if (!reserve_seen && reserve > 0) {
        dbcheck_fault *f = add_fault(c, DBF_INDEX_HEADER, s->index_file, -1, "reserve_nation_comps", reserve);
        if (f)
            snprintf(f->text, sizeof f->text, "The index header has %ld reserve nation comps, which the game reads after "
                     "the records of table id %d, and the index lists no records of table id %d that it can read.",
                     reserve, NATION_COMP_ID, NATION_COMP_ID);
    }
    if (fmanager && fmanager->size == 4) {
        long m = s32_at(ix->data + fmanager->offset);
        if (m < 0 || m > MANAGER_ROWS) {
            dbcheck_fault *f = add_fault(c, DBF_INDEX_HEADER, s->index_file, -1, "manager_rows", m);
            if (f)
                snprintf(f->text, sizeof f->text, "The index header has %ld manager rows. The game takes 0 to %d: its "
                         "load adds %d less this many manager rows to the staff and name tables.", m, MANAGER_ROWS,
                         MANAGER_ROWS);
        }
    }
}

/* The rows of each table: the records of its table ids in the schema's order. */
static void build_tables(check *c) {
    const schema *s = c->s;
    char text[600];
    for (int t = 0; t < s->table_count; t++) {
        table_view *v = &c->tables[t];
        const schema_table *st = &s->tables[t];
        v->readable = 1;
        /* The entries of the table, in the order of its table ids (or the one entry of a table id it took). */
        int ids = st->database_id_count;
        for (int pass = 0; pass < (ids ? ids : 1); pass++) {
            const entry *x = NULL;
            for (int i = 0; i < c->entry_count; i++) {
                const entry *y = &c->entries[i];
                if (y->count == 0)
                    continue;
                if (ids ? y->table_id == st->database_ids[pass] : y->table == t)
                    x = y;
            }
            if (!x)
                continue;
            for (int i = 0; i < c->entry_count; i++)
                if (c->entries[i].twice && c->entries[i].table_id == x->table_id) {
                    v->readable = 0;
                    snprintf(v->why, sizeof v->why, "table id %d is listed twice", x->table_id);
                }
            if (!v->readable)
                continue;
            if (!x->record || x->file_no < 0) {
                v->readable = 0;
                snprintf(v->why, sizeof v->why, "the entry of table id %d cannot be read", x->table_id);
                continue;
            }
            if (v->record && v->record != x->record) {
                v->readable = 0;
                snprintf(v->why, sizeof v->why, "its table ids are in two record forms");
                continue;
            }
            if (v->span_count == (int)(sizeof v->spans / sizeof v->spans[0])) {
                v->readable = 0;
                snprintf(v->why, sizeof v->why, "it has too many table ids");
                continue;
            }
            v->record = x->record;
            struct span *sp = &v->spans[v->span_count++];
            sp->file_no = x->file_no;
            sp->offset = (size_t)x->offset;
            sp->first = v->rows;
            sp->rows = x->rows + x->reserve;
            v->rows += sp->rows;
        }
        if (v->readable && !v->rows)
            v->empty = 1;
        if (!v->readable) {
            snprintf(text, sizeof text, "%s is not checked, nor any link into it: %s.", st->name, v->why);
            add_note(c, text);
        }
    }
}

/* The record of a row, for 0 <= row < v->rows of a readable table that has rows. The spans follow each other from
 * row 0 and together hold v->rows rows, so the row is in the first span that ends past it, and the last span holds
 * every row the earlier spans do not. */
static const unsigned char *row_at(const check *c, const table_view *v, long row, int *file_no, size_t *at) {
    int k = 0;
    while (k < v->span_count - 1 && row >= v->spans[k].first + v->spans[k].rows)
        k++;
    const struct span *sp = &v->spans[k];
    *file_no = sp->file_no;
    *at = sp->offset + (size_t)(row - sp->first) * (size_t)v->record->size;
    return c->files[sp->file_no].data + *at;
}

/* Every link of every readable table, the own ids, and a note on the name counts. */
static void check_links(check *c) {
    const schema *s = c->s;
    const schema_record *name_record = schema_find_record(s, "name");
    /* The tables that records link to, and for the name tables the rows in use. */
    int *linked = calloc((size_t)s->table_count + 1, sizeof *linked);
    unsigned char **used = calloc((size_t)s->table_count + 1, sizeof *used);
    if (!linked || !used) {
        c->failed = 1;
        free(linked);
        free(used);
        return;
    }
    for (int t = 0; t < s->table_count; t++) {
        const table_view *v = &c->tables[t];
        if (v->record == name_record && name_record && v->readable && v->rows > 0 &&
            !(used[t] = calloc((size_t)v->rows, 1)))
            c->failed = 1;
    }
    char field[64], text[400];
    for (int t = 0; t < s->table_count && !c->failed; t++) {
        const table_view *v = &c->tables[t];
        if (!v->readable || !v->record || !v->rows)
            continue;
        const schema_record *r = v->record;
        for (int fi = 0; fi < r->field_count; fi++) {
            const schema_field *f = &r->fields[fi];
            const schema_table *target = link_target(s, f);
            int tt = table_index(s, target);
            if (tt < 0)
                continue;
            linked[tt] = 1;
            table_view *tv = &c->tables[tt];
            if (!tv->readable)
                continue;
            int items = f->type == FIELD_LINK ? f->count : 1;
            for (long row = 0; row < v->rows; row++) {
                int file_no;
                size_t at;
                const unsigned char *rec = row_at(c, v, row, &file_no, &at);
                for (int k = 0; k < items; k++) {
                    size_t off = (size_t)f->offset + 4u * (size_t)k;
                    if (off + 4 > (size_t)r->size)
                        break;
                    int32_t value = s32_at(rec + off);
                    if (value < 0)
                        continue;
                    if (tv->empty) {
                        if (!tv->links_in++) {
                            tv->first_row = row;
                            snprintf(tv->first_from, sizeof tv->first_from, "%s %ld %s", s->tables[t].name, row,
                                     f->name);
                        }
                        continue;
                    }
                    if (value < tv->rows) {
                        if (used[tt])
                            used[tt][value] = 1;
                        continue;
                    }
                    if (items > 1)
                        snprintf(field, sizeof field, "%s[%d]", f->name, k);
                    else
                        snprintf(field, sizeof field, "%s", f->name);
                    int name_nation = r == name_record && f->type != FIELD_LINK;
                    dbcheck_fault *fl = add_fault(c, name_nation ? DBF_NAME_NATION : DBF_LINK, s->tables[t].name, row,
                                                  field, value);
                    if (!fl)
                        break;
                    snprintf(fl->text, sizeof fl->text, "%s %ld %s is %d, and %s has %ld rows, so it points to "
                             "nothing.", s->tables[t].name, row, field, value, target->name, tv->rows);
                    fl->fixable = 1;
                    fl->fix = -1;
                    fl->file = file_no;
                    fl->at = at + off;
                }
            }
        }
    }
    /* A table with no records that records link into: the count of its entry is more likely wrong than every link. */
    for (int t = 0; t < s->table_count && !c->failed; t++) {
        const table_view *v = &c->tables[t];
        if (!v->empty || !v->links_in)
            continue;
        dbcheck_fault *fl = add_fault(c, DBF_INDEX, s->index_file, -1, s->tables[t].name, v->links_in);
        if (fl)
            snprintf(fl->text, sizeof fl->text, "The index lists no records of %s, and %ld links point into it (the "
                     "first is %s). Check the entry of %s in the index: the check does not read these links, and the "
                     "fix does not change them.", s->tables[t].name, v->links_in, v->first_from, s->tables[t].name);
    }
    /* Own ids of the tables that records link to. */
    for (int t = 0; t < s->table_count && !c->failed; t++) {
        const table_view *v = &c->tables[t];
        if (!linked[t] || !v->readable || !v->record)
            continue;
        const schema_field *id = schema_find_field(v->record, "id");
        if (!id || id->type != FIELD_S32 || id->count != 1)
            continue;
        for (long row = 0; row < v->rows; row++) {
            int file_no;
            size_t at;
            int32_t value = s32_at(row_at(c, v, row, &file_no, &at) + id->offset);
            if (value == row)
                continue;
            dbcheck_fault *fl = add_fault(c, DBF_ID, s->tables[t].name, row, "id", value);
            if (!fl)
                break;
            snprintf(fl->text, sizeof fl->text, "%s %ld has the id %d. Records link to %s rows by their place, so each id "
                     "must be its row.", s->tables[t].name, row, value, s->tables[t].name);
        }
    }
    /* Name counts: the game picks names at random with the count as the weight (0x539b90, 0x53a0e0), so a used name
     * with the count 0 is only never picked for a new person. A note, not a fault. */
    const schema_field *count = name_record ? schema_find_field(name_record, "count") : NULL;
    for (int t = 0; t < s->table_count && count && !c->failed; t++) {
        const table_view *v = &c->tables[t];
        if (!used[t])
            continue;
        long zero = 0, first = -1;
        for (long row = 0; row < v->rows; row++) {
            int file_no;
            size_t at;
            const unsigned char *rec = row_at(c, v, row, &file_no, &at);
            long long n = count->size == 1 ? rec[count->offset] : s32_at(rec + count->offset);
            if (n == 0 && used[t][row] && !zero++)
                first = row;
        }
        if (zero) {
            snprintf(text, sizeof text, "%ld %s rows that people use have the count 0 (the first is row %ld). The game "
                     "uses the count as the weight of its random picks of names, so it never picks these names for a "
                     "new person. That is no fault.", zero, s->tables[t].name, first);
            add_note(c, text);
        }
    }
    for (int t = 0; t < s->table_count; t++)
        free(used[t]);
    free(used);
    free(linked);
}

static int check_files(const schema *s, edit_db_file *files, int file_count, const char *folder, dbcheck_report *r,
                       char *err, size_t err_size) {
    memset(r, 0, sizeof *r);
    check c = {0};
    c.s = s;
    c.files = files;
    c.file_count = file_count;
    c.r = r;
    c.tables = calloc((size_t)s->table_count + 1, sizeof *c.tables);
    int ok = c.tables && read_index(&c, folder, err, err_size);
    if (ok) {
        read_entries(&c);
        read_unknown(&c);
        check_counts(&c);
        build_tables(&c);
        check_links(&c);
        if (c.failed) {
            snprintf(err, err_size, "Out of memory.");
            ok = 0;
        }
    } else if (!c.tables) {
        snprintf(err, err_size, "Out of memory.");
    }
    free(c.entries);
    free(c.tables);
    if (!ok) {
        dbcheck_report_free(r);
        return 1;
    }
    for (int i = 0; i < r->count; i++)
        r->fixable += r->faults[i].fixable;
    return 0;
}

int dbcheck_files(const schema *s, edit_db_file *files, int file_count, const char *folder, dbcheck_report *r,
                  char *err, size_t err_size) {
    return check_files(s, files, file_count, folder, r, err, err_size);
}

static int group_order(const void *pa, const void *pb) {
    const dbcheck_fault *a = *(const dbcheck_fault *const *)pa, *b = *(const dbcheck_fault *const *)pb;
    if (a->kind != b->kind)
        return a->kind < b->kind ? -1 : 1;
    int c = strcmp(a->table, b->table);
    return c ? c : strcmp(a->field, b->field);
}

/* The faults of a report, sorted by kind, table and field. NULL when out of memory. */
static const dbcheck_fault **sorted_faults(const dbcheck_report *r) {
    const dbcheck_fault **out = malloc(((size_t)r->count + 1) * sizeof *out);
    if (!out)
        return NULL;
    for (int i = 0; i < r->count; i++)
        out[i] = &r->faults[i];
    qsort(out, (size_t)r->count, sizeof *out, group_order);
    return out;
}

int dbcheck_added_fault(const dbcheck_report *before, const dbcheck_report *after, char *text, size_t text_size) {
    const dbcheck_fault **x = sorted_faults(before), **y = sorted_faults(after);
    int added = 0;
    if (!x || !y) {
        snprintf(text, text_size, "Out of memory.");
        added = 1;
    }
    /* Walk the groups of after: a group with more faults than the same group of before is new. */
    int i = 0, k = 0;
    while (!added && k < after->count) {
        int k2 = k;
        while (k2 < after->count && group_order(&y[k2], &y[k]) == 0)
            k2++;
        while (i < before->count && group_order(&x[i], &y[k]) < 0)
            i++;
        int i2 = i;
        while (i2 < before->count && group_order(&x[i2], &y[k]) == 0)
            i2++;
        if (k2 - k > i2 - i) {
            snprintf(text, text_size, "%s", y[k]->text);
            added = 1;
        }
        i = i2;
        k = k2;
    }
    free(x);
    free(y);
    return added;
}

int dbcheck_database(const schema *s, const char *folder, dbcheck_report *r, char *err, size_t err_size) {
    memset(r, 0, sizeof *r);
    if (path_kind(folder) != PATH_FOLDER) {
        snprintf(err, err_size, "%s is not a folder. Give the database folder, the folder that holds %s.", folder,
                 s->index_file);
        return 1;
    }
    int count = 0;
    edit_db_file *files = edit_read_db_files(folder, &count, err, err_size);
    if (!files)
        return 1;
    int result = check_files(s, files, count, folder, r, err, err_size);
    edit_db_files_free(files, count);
    return result;
}

void dbcheck_report_free(dbcheck_report *r) {
    free(r->faults);
    for (int i = 0; i < r->note_count; i++)
        free(r->notes[i]);
    free(r->notes);
    memset(r, 0, sizeof *r);
}

static const char *const KIND_NAMES[DBF_KINDS] = {"index", "index_count", "index_header", "link", "id", "name_nation"};

/* A text that grows. ok is 0 once memory ran out. */
typedef struct {
    char *s;
    size_t len, cap;
    int ok;
} text_buf;

static void tb_add(text_buf *b, const char *fmt, ...) {
    if (!b->ok)
        return;
    va_list ap;
    va_start(ap, fmt);
    va_list again;
    va_copy(again, ap);
    int n = vsnprintf(NULL, 0, fmt, ap);
    va_end(ap);
    if (n < 0 || b->len + (size_t)n + 1 > b->cap) {
        size_t cap = b->cap ? b->cap : 1024;
        while (n >= 0 && b->len + (size_t)n + 1 > cap)
            cap *= 2;
        char *grown = n < 0 ? NULL : realloc(b->s, cap);
        if (!grown) {
            b->ok = 0;
            va_end(again);
            return;
        }
        b->s = grown;
        b->cap = cap;
    }
    vsnprintf(b->s + b->len, b->cap - b->len, fmt, again);
    va_end(again);
    b->len += (size_t)n;
}

char *dbcheck_text(const dbcheck_report *r, int tsv) {
    text_buf b = {NULL, 0, 0, 1};
    for (int i = 0; i < r->note_count; i++)
        tb_add(&b, tsv ? "note\t%s\n" : "Note: %s\n", r->notes[i]);
    for (int i = 0; i < r->count; i++) {
        const dbcheck_fault *f = &r->faults[i];
        if (tsv) {
            tb_add(&b, "%s\t%s\t%ld\t%s\t%lld\t", KIND_NAMES[f->kind], f->table, f->row, f->field, f->value);
            if (f->fixable)
                tb_add(&b, "%lld", f->fix);
            else
                tb_add(&b, "-");
            tb_add(&b, "\t%s\n", f->text);
        } else if (f->fixable) {
            tb_add(&b, "%s: %s The fix sets %lld.\n", KIND_NAMES[f->kind], f->text, f->fix);
        } else {
            tb_add(&b, "%s: %s Fix it by hand.\n", KIND_NAMES[f->kind], f->text);
        }
    }
    if (!r->count)
        tb_add(&b, "%sNo fault found.\n", tsv ? "# " : "");
    else
        tb_add(&b, "%s%d fault%s: %d that --fix-database mends, %d to fix by hand.\n", tsv ? "# " : "", r->count,
               r->count == 1 ? "" : "s", r->fixable, r->count - r->fixable);
    if (!b.ok) {
        free(b.s);
        return NULL;
    }
    return b.s;
}

int dbcheck_print(FILE *out, const dbcheck_report *r, int tsv) {
    char *t = dbcheck_text(r, tsv);
    if (!t) {
        fprintf(stderr, "Out of memory.\n");
        return 1;
    }
    fputs(t, out);
    free(t);
    return 0;
}

/* ---- The fix ---- */

typedef struct {
    const schema *s;
} verify_ctx;

/* The new folder has no fault left that the fix mends. */
static int verify_fixed(void *ctx, const char *folder, char *err, size_t err_size) {
    verify_ctx *v = ctx;
    dbcheck_report again;
    char why[1024];
    if (dbcheck_database(v->s, folder, &again, why, sizeof why)) {
        snprintf(err, err_size, "The new folder cannot be checked (%s), so it was not kept.", why);
        return 0;
    }
    int left = again.fixable;
    dbcheck_report_free(&again);
    if (left) {
        snprintf(err, err_size, "The new folder still has %d faults that the fix mends, so it was not kept.", left);
        return 0;
    }
    return 1;
}

int dbcheck_fix(const schema *s, const char *in_folder, const char *out_folder, FILE *log, int tsv, char *written,
                size_t written_size, dbcheck_report *left, char *err, size_t err_size) {
    memset(left, 0, sizeof *left);
    if (path_kind(in_folder) != PATH_FOLDER) {
        snprintf(err, err_size, "%s is not a folder. Give the database folder, the folder that holds %s.", in_folder,
                 s->index_file);
        return 1;
    }
    int count = 0, result = 1;
    edit_db_file *files = edit_read_db_files(in_folder, &count, err, err_size);
    if (!files)
        return 1;
    dbcheck_report r;
    if (check_files(s, files, count, in_folder, &r, err, err_size)) {
        edit_db_files_free(files, count);
        return 1;
    }
    if (!r.fixable) {
        *left = r;
        edit_db_files_free(files, count);
        return 2;
    }
    /* The fixes, into the bytes of the files, and the note of them. */
    char *in_abs = absolute_path(in_folder);
    const char *from = in_abs ? in_abs : in_folder;
    size_t note_cap = 4096 + strlen(from), note_len = 0;
    char *note = malloc(note_cap);
    int ok = note != NULL;
    if (ok) {
        int n = snprintf(note, note_cap, "Bosman Editor %s made this database from the database in\n%s\n"
                         "with these fixes:\n", BOSMAN_VERSION, from);
        ok = n > 0 && (size_t)n < note_cap;
        note_len = ok ? (size_t)n : 0;
    }
    for (int i = 0; ok && i < r.count; i++) {
        const dbcheck_fault *f = &r.faults[i];
        if (!f->fixable)
            continue;
        put_s32(files[f->file].data + f->at, (int32_t)f->fix);
        char line[700];
        int n;
        if (f->row < 0)
            n = snprintf(line, sizeof line, "%s %s: %lld to %lld", f->table, f->field, f->value, f->fix);
        else if (f->kind == DBF_INDEX_COUNT)
            n = snprintf(line, sizeof line, "%s entry %ld %s: %lld to %lld", f->table, f->row, f->field, f->value,
                         f->fix);
        else
            n = snprintf(line, sizeof line, "%s %ld %s: %lld to %lld", f->table, f->row, f->field, f->value, f->fix);
        if (n < 0)
            continue;
        if (note_len + (size_t)n + 2 > note_cap) {
            while (note_len + (size_t)n + 2 > note_cap)
                note_cap *= 2;
            char *grown = realloc(note, note_cap);
            if (!grown) {
                ok = 0;
                break;
            }
            note = grown;
        }
        memcpy(note + note_len, line, (size_t)n);
        note_len += (size_t)n;
        note[note_len++] = '\n';
        note[note_len] = 0;
    }
    edit_db_file *grown = ok ? realloc(files, (size_t)(count + 1) * sizeof *files) : NULL;
    if (!grown) {
        snprintf(err, err_size, "Out of memory.");
    } else {
        files = grown;
        edit_db_file *nf = &files[count];
        nf->name = malloc(32);
        if (nf->name) {
            strcpy(nf->name, "bosman_fixed.txt");
            nf->data = (unsigned char *)note;
            nf->size = note_len;
            note = NULL;
            count++;
            verify_ctx v = {s};
            if (edit_write_db_folder(in_folder, out_folder, "fixed", files, count, verify_fixed, &v, written,
                                     written_size, err, err_size) == 0) {
                result = 0;
                if (log) {
                    /* The lines from "with these fixes:" on, after "# " in tsv, as the summary of dbcheck_print. */
                    const char *line = strstr((const char *)files[count - 1].data, "with these fixes:\n");
                    while (line && *line) {
                        const char *end = strchr(line, '\n');
                        size_t n = end ? (size_t)(end - line) : strlen(line);
                        fprintf(log, "%s%.*s\n", tsv ? "# " : "", (int)n, line);
                        line = end ? end + 1 : NULL;
                    }
                }
            }
        } else {
            snprintf(err, err_size, "Out of memory.");
        }
    }
    free(note);
    free(in_abs);
    edit_db_files_free(files, count);
    dbcheck_report_free(&r);
    if (result == 0 && dbcheck_database(s, written, left, err, err_size))
        result = 3;
    return result;
}
