/* Person names in a database (full editor spec slice 5): see names.h. Every write to a name table is in this file.
 * Copyright (C) 2026 Bosman Editor authors. GPL v3 or later (LICENSE). */
#include "names.h"

#include <ctype.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "text.h"

const char *const NAMES_TABLE[NAMES_KINDS] = {"first_name", "second_name", "common_name"};

#define MAX_ENTRIES 64

/* An entry of index.dat. */
typedef struct {
    char file[64];
    int table_id, count, offset, format;
    size_t at;                   /* the byte of the entry in the index file */
    int file_no;                 /* -1: no such file */
    const schema_record *record; /* the layout of its records, or NULL when the schema has none for it */
} entry;

typedef struct {
    const schema *s;
    edit_db_file *files;
    int file_count;
    int index_no;
    const schema_field *f_file, *f_tid, *f_count, *f_offset, *f_format;
    int entry_count;
    entry entries[MAX_ENTRIES];
} db;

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

int names_kind(const char *field) {
    for (int k = 0; k < NAMES_KINDS; k++)
        if (strcmp(field, NAMES_TABLE[k]) == 0)
            return k;
    return -1;
}

/* ---- UTF-8 to windows-1252 ---- */

/* The characters of the bytes 0x80 to 0x9f of windows-1252 (0: no character). */
static const uint16_t CP1252_HIGH[32] = {
    0x20ac, 0,      0x201a, 0x0192, 0x201e, 0x2026, 0x2020, 0x2021, 0x02c6, 0x2030, 0x0160, 0x2039, 0x0152, 0,
    0x017d, 0,      0,      0x2018, 0x2019, 0x201c, 0x201d, 0x2022, 0x2013, 0x2014, 0x02dc, 0x2122, 0x0161, 0x203a,
    0x0153, 0,      0x017e, 0x0178};

/* The next character of UTF-8 text, or -1 for bytes that are not UTF-8. */
static long next_char(const unsigned char **p) {
    const unsigned char *s = *p;
    long c;
    int more;
    if (s[0] < 0x80) {
        c = s[0];
        more = 0;
    } else if ((s[0] & 0xe0) == 0xc0) {
        c = s[0] & 0x1f;
        more = 1;
    } else if ((s[0] & 0xf0) == 0xe0) {
        c = s[0] & 0x0f;
        more = 2;
    } else if ((s[0] & 0xf8) == 0xf0) {
        c = s[0] & 0x07;
        more = 3;
    } else {
        return -1;
    }
    for (int i = 1; i <= more; i++) {
        if ((s[i] & 0xc0) != 0x80)
            return -1;
        c = c << 6 | (s[i] & 0x3f);
    }
    static const long least[4] = {0, 0x80, 0x800, 0x10000};
    if (c < least[more] || c > 0x10ffff || (c >= 0xd800 && c <= 0xdfff))
        return -1;
    *p = s + 1 + more;
    return c;
}

static int to_cp1252(long c) {
    if (c < 0x80 || (c >= 0xa0 && c <= 0xff))
        return (int)c;
    for (int i = 0; i < 32; i++)
        if (CP1252_HIGH[i] && CP1252_HIGH[i] == c)
            return 0x80 + i;
    return -1;
}

int names_encode(const char *utf8, char *out, size_t out_size, char *err, size_t err_size) {
    const unsigned char *p = (const unsigned char *)utf8;
    size_t n = 0;
    while (*p) {
        const unsigned char *at = p;
        long c = next_char(&p);
        if (c < 0) {
            snprintf(err, err_size, "The name \"%s\" is not UTF-8 text.", utf8);
            return 1;
        }
        int b = to_cp1252(c);
        if (b < 0) {
            snprintf(err, err_size, "The name \"%s\" holds the character %.*s, which the game cannot show: a name holds "
                     "only the characters of windows-1252.", utf8, (int)(p - at), (const char *)at);
            return 1;
        }
        if (b < 0x20 || b == 0x7f) {
            snprintf(err, err_size, "A name holds no control character (a tab or a line end, for example).");
            return 1;
        }
        if (b == '"') {
            snprintf(err, err_size, "A name holds no \". The game's player_setup.cfg writes each name between two \" "
                     "and could not name the person.");
            return 1;
        }
        if (n + 1 >= out_size || n >= NAMES_MAX_BYTES) {
            snprintf(err, err_size, "The name \"%s\" is too long: a name row holds at most %d characters.", utf8,
                     NAMES_MAX_BYTES);
            return 1;
        }
        out[n++] = (char)b;
    }
    out[n] = 0;
    /* A space or a no-break space (0xa0) at either end. */
    if (n > 0 && (out[0] == ' ' || out[n - 1] == ' ' || (unsigned char)out[0] == 0xa0 ||
                  (unsigned char)out[n - 1] == 0xa0)) {
        snprintf(err, err_size, "The name \"%s\" starts or ends with a space. The game's search would not find it.",
                 utf8);
        return 1;
    }
    return 0;
}

/* ---- The index and the tables ---- */

static int read_index(db *d, const schema *s, edit_db_file *files, int file_count, char *err, size_t err_size) {
    memset(d, 0, sizeof *d);
    d->s = s;
    d->files = files;
    d->file_count = file_count;
    d->index_no = -1;
    for (int i = 0; i < file_count; i++)
        if (same_name(files[i].name, s->index_file))
            d->index_no = i;
    d->f_file = schema_find_field(&s->index_entry, "file");
    d->f_tid = schema_find_field(&s->index_entry, "table_id");
    d->f_count = schema_find_field(&s->index_entry, "count");
    d->f_offset = schema_find_field(&s->index_entry, "offset");
    d->f_format = schema_find_field(&s->index_entry, "format");
    if (d->index_no < 0 || !d->f_file || !d->f_tid || !d->f_count || !d->f_offset || !d->f_format ||
        s->index_entries > MAX_ENTRIES) {
        snprintf(err, err_size, "The database has no %s that this app reads.", s->index_file);
        return 1;
    }
    const edit_db_file *ix = &files[d->index_no];
    for (int k = 0; k < s->index_entries; k++) {
        size_t at = (size_t)s->index_header.size + (size_t)k * (size_t)s->index_entry.size;
        if (at + (size_t)s->index_entry.size > ix->size)
            break;
        entry *e = &d->entries[d->entry_count];
        memset(e, 0, sizeof *e);
        e->at = at;
        size_t n = (size_t)d->f_file->size < sizeof e->file - 1 ? (size_t)d->f_file->size : sizeof e->file - 1;
        memcpy(e->file, ix->data + at + d->f_file->offset, n);
        e->file[n] = 0;
        e->table_id = s32_at(ix->data + at + d->f_tid->offset);
        e->count = s32_at(ix->data + at + d->f_count->offset);
        e->offset = s32_at(ix->data + at + d->f_offset->offset);
        e->format = s32_at(ix->data + at + d->f_format->offset);
        e->file_no = -1;
        for (int i = 0; i < file_count; i++)
            if (same_name(files[i].name, e->file))
                e->file_no = i;
        const schema_table_id *tid = schema_find_table_id(s, e->table_id);
        for (int f = 0; tid && f < tid->format_count; f++)
            if (tid->formats[f] == e->format)
                e->record = tid->record;
        d->entry_count++;
        if (!e->file[0] || e->count <= 0)
            continue;
        /* Every entry with records must be readable: a link into a name table that the app cannot see would be left
         * behind when the rows move. */
        if (!e->record || e->file_no < 0 || e->offset < 0 ||
            (size_t)e->offset + (size_t)e->count * (size_t)e->record->size > files[e->file_no].size) {
            snprintf(err, err_size, "The app cannot read the records of table id %d (%s, format %d) in this database, "
                     "so it does not change names here.", e->table_id, e->file, e->format);
            return 1;
        }
    }
    return 0;
}

/* The entry and the row in it of row of a table, or NULL with a message in err. */
static entry *place(db *d, const schema_table *t, long row, long *in_entry, char *err, size_t err_size) {
    long first = 0;
    for (int i = 0; i < t->database_id_count; i++)
        for (int k = 0; k < d->entry_count; k++) {
            entry *e = &d->entries[k];
            if (e->table_id != t->database_ids[i] || !e->file[0] || e->count <= 0)
                continue;
            if (row >= first && row < first + e->count) {
                *in_entry = row - first;
                return e;
            }
            first += e->count;
            break; /* the first entry of a table id holds its rows */
        }
    snprintf(err, err_size, "The table %s has %ld rows, so it has no row %ld.", t->name, first, row);
    return NULL;
}

static long table_rows(db *d, const schema_table *t) {
    long rows = 0;
    for (int i = 0; i < t->database_id_count; i++)
        for (int k = 0; k < d->entry_count; k++)
            if (d->entries[k].table_id == t->database_ids[i] && d->entries[k].file[0] && d->entries[k].count > 0) {
                rows += d->entries[k].count;
                break;
            }
    return rows;
}

static unsigned char *record_at(db *d, entry *e, long row) {
    return d->files[e->file_no].data + e->offset + (size_t)row * (size_t)e->record->size;
}

/* The name table of kind, as one entry. */
typedef struct {
    const schema_table *t;
    entry *e;
    const schema_field *text, *id, *nation, *count;
} name_table;

static int name_table_of(db *d, int kind, name_table *nt, char *err, size_t err_size) {
    memset(nt, 0, sizeof *nt);
    nt->t = schema_find_table(d->s, NAMES_TABLE[kind]);
    if (!nt->t || nt->t->database_id_count != 1) {
        snprintf(err, err_size, "The schema has no %s table in one block, so the app does not change names.",
                 NAMES_TABLE[kind]);
        return 1;
    }
    for (int k = 0; k < d->entry_count && !nt->e; k++)
        if (d->entries[k].table_id == nt->t->database_ids[0] && d->entries[k].file[0])
            nt->e = &d->entries[k];
    const schema_record *r = nt->e ? nt->e->record : NULL;
    if (r) {
        nt->text = schema_find_field(r, "name");
        nt->id = schema_find_field(r, "id");
        nt->nation = schema_find_field(r, "nation_id");
        nt->count = schema_find_field(r, "count");
    }
    if (!r || nt->e->file_no < 0 || nt->e->count < 0 || nt->e->offset < 0 ||
        (size_t)nt->e->offset + (size_t)nt->e->count * (size_t)r->size > d->files[nt->e->file_no].size || !nt->text ||
        nt->text->type != FIELD_TEXT || nt->text->size < 2 || !nt->id || !nt->nation || !nt->count ||
        nt->count->size != 1) {
        snprintf(err, err_size, "The database has no %s table that this app reads.", NAMES_TABLE[kind]);
        return 1;
    }
    return 0;
}

/* The bytes of the text of a name row, with no 0 byte at the end, and their length. */
static size_t row_text(db *d, name_table *nt, long row, const unsigned char **bytes) {
    const unsigned char *p = record_at(d, nt->e, row) + nt->text->offset;
    size_t n = 0;
    while (n < (size_t)nt->text->size && p[n])
        n++;
    *bytes = p;
    return n;
}

/* Whether a field of a record links into the table: a link to it, or an s32 field named <table>_id. */
static int links_to(const schema_field *f, const char *table) {
    if (f->type == FIELD_LINK)
        return f->target && strcmp(f->target, table) == 0;
    size_t n = strlen(table);
    return f->type == FIELD_S32 && strncmp(f->name, table, n) == 0 && strcmp(f->name + n, "_id") == 0;
}

/* Every link into the table from row to the last old row (rows before the new one) moves up one, in every record of
 * every entry. A link past the old rows points to nothing and stays as it is (the whole database check reports it). */
static void shift_links(db *d, const char *table, long row, long old_rows) {
    for (int k = 0; k < d->entry_count; k++) {
        entry *e = &d->entries[k];
        if (!e->file[0] || e->count <= 0 || !e->record)
            continue;
        const schema_record *r = e->record;
        for (int f = 0; f < r->field_count; f++) {
            const schema_field *fl = &r->fields[f];
            if (!links_to(fl, table))
                continue;
            for (long x = 0; x < e->count; x++) {
                unsigned char *p = record_at(d, e, x) + fl->offset;
                for (int i = 0; i < fl->count; i++) {
                    int32_t v = s32_at(p + 4 * i);
                    if (v >= row && v < old_rows)
                        put_s32(p + 4 * i, v + 1);
                }
            }
        }
    }
}

/* A new name row at row: the rows from there move up one, with their ids, and so do the later entries of the file. */
static int insert_row(db *d, name_table *nt, long row, const char *text, int32_t nation, char *err, size_t err_size) {
    entry *e = nt->e;
    edit_db_file *f = &d->files[e->file_no];
    size_t size = (size_t)e->record->size;
    size_t at = (size_t)e->offset + (size_t)row * size;
    unsigned char *grown = realloc(f->data, f->size + size);
    if (!grown) {
        snprintf(err, err_size, "Out of memory.");
        return 1;
    }
    f->data = grown;
    memmove(f->data + at + size, f->data + at, f->size - at);
    f->size += size;
    unsigned char *p = f->data + at;
    memset(p, 0, size);
    size_t n = strlen(text);
    memcpy(p + nt->text->offset, text, n < (size_t)nt->text->size ? n : (size_t)nt->text->size - 1);
    put_s32(p + nt->id->offset, (int32_t)row);
    put_s32(p + nt->nation->offset, nation);
    /* A row keeps its own id when it was its row (Update Team data holds other ids, which the game does not read). */
    for (long x = row + 1; x <= e->count; x++) {
        unsigned char *q = record_at(d, e, x) + nt->id->offset;
        if (s32_at(q) == (int32_t)(x - 1))
            put_s32(q, (int32_t)x);
    }
    /* The index: one more row, and the entries after it in the same file start one record later. This comes before
     * the links move, which read every entry at its new place. */
    unsigned char *ix = d->files[d->index_no].data;
    e->count++;
    put_s32(ix + e->at + d->f_count->offset, e->count);
    for (int k = 0; k < d->entry_count; k++) {
        entry *o = &d->entries[k];
        if (o != e && o->file_no == e->file_no && o->file[0] && (size_t)o->offset >= at && o->offset > e->offset) {
            o->offset += (int)size;
            put_s32(ix + o->at + d->f_offset->offset, o->offset);
        }
    }
    shift_links(d, nt->t->name, row, e->count - 1);
    return 0;
}

long names_use(const schema *s, edit_db_file *files, int file_count, int kind, const char *utf8, int nation, int *added,
               char *err, size_t err_size) {
    *added = 0;
    if (kind < 0 || kind >= NAMES_KINDS) {
        snprintf(err, err_size, "No such name.");
        return -1;
    }
    char text[NAMES_MAX_BYTES + 1];
    if (names_encode(utf8, text, sizeof text, err, err_size))
        return -1;
    db d;
    name_table nt;
    if (read_index(&d, s, files, file_count, err, err_size) || name_table_of(&d, kind, &nt, err, err_size))
        return -1;
    const schema_table *nations = schema_find_table(s, "nation");
    long nation_rows = nations ? table_rows(&d, nations) : 0;
    if (nation < 0 || nation >= nation_rows)
        nation = -1;
    size_t len = strlen(text);
    long rows = nt.e->count, last_own = -1, last_any = -1;
    for (long r = 0; r < rows; r++) {
        const unsigned char *b;
        size_t n = row_text(&d, &nt, r, &b);
        int32_t rn = s32_at(record_at(&d, nt.e, r) + nt.nation->offset);
        if (len == 0) {
            if (n == 0)
                return r;
            continue;
        }
        int same_nation = nation >= 0 ? rn == nation : rn < 0 || rn >= nation_rows;
        if (n == len && memcmp(b, text, len) == 0 && same_nation)
            return r;
        if (nation >= 0 && rn == nation)
            last_own = r;
        if (rn >= 0 && rn < nation_rows)
            last_any = r;
    }
    if (len == 0) {
        snprintf(err, err_size, "The table %s has no blank row, so the app cannot clear the name.", NAMES_TABLE[kind]);
        return -1;
    }
    long row = nation < 0 ? rows : last_own >= 0 ? last_own + 1 : last_any >= 0 ? last_any + 1 : rows;
    if (insert_row(&d, &nt, row, text, nation, err, err_size))
        return -1;
    *added = 1;
    return row;
}

int names_count_add(const schema *s, edit_db_file *files, int file_count, int kind, long row, int delta, char *err,
                    size_t err_size) {
    db d;
    name_table nt;
    if (read_index(&d, s, files, file_count, err, err_size) || name_table_of(&d, kind, &nt, err, err_size))
        return 1;
    if (row < 0 || row >= nt.e->count) {
        snprintf(err, err_size, "The table %s has no row %ld.", NAMES_TABLE[kind], row);
        return 1;
    }
    const unsigned char *b;
    if (row_text(&d, &nt, row, &b) == 0)
        return 0;
    unsigned char *c = record_at(&d, nt.e, row) + nt.count->offset;
    int v = *c + delta;
    /* A count above the cap stays as the data has it when it goes down. */
    if (delta > 0 && v > NAMES_COUNT_MAX)
        v = *c > NAMES_COUNT_MAX ? *c : NAMES_COUNT_MAX;
    *c = (unsigned char)(v < 0 ? 0 : v > 255 ? 255 : v);
    return 0;
}

/* Whether a record other than the person's own field links to row of the name table: another person or an
 * official. */
static int used_elsewhere(db *d, const char *table, long row, const unsigned char *own) {
    for (int k = 0; k < d->entry_count; k++) {
        entry *e = &d->entries[k];
        if (!e->file[0] || e->count <= 0 || !e->record)
            continue;
        const schema_record *r = e->record;
        for (int f = 0; f < r->field_count; f++) {
            const schema_field *fl = &r->fields[f];
            if (!links_to(fl, table))
                continue;
            for (long x = 0; x < e->count; x++) {
                const unsigned char *p = record_at(d, e, x) + fl->offset;
                for (int i = 0; i < fl->count; i++)
                    if (p + 4 * i != own && s32_at(p + 4 * i) == row)
                        return 1;
            }
        }
    }
    return 0;
}

/* The person's record and the field of kind. */
static unsigned char *person(db *d, long staff, int kind, const schema_field **link, const schema_field **nation,
                             char *err, size_t err_size) {
    const schema_table *t = schema_find_table(d->s, "staff");
    long x;
    entry *e = t ? place(d, t, staff, &x, err, err_size) : NULL;
    if (!e)
        return NULL;
    *link = schema_find_field(e->record, NAMES_TABLE[kind]);
    *nation = schema_find_field(e->record, "nation");
    if (!*link || !*nation) {
        snprintf(err, err_size, "The staff records of this database have no %s.", NAMES_TABLE[kind]);
        return NULL;
    }
    return record_at(d, e, x);
}

static int text_of(db *d, int kind, int32_t row, char *out, size_t out_size, char *err, size_t err_size) {
    name_table nt;
    if (name_table_of(d, kind, &nt, err, err_size))
        return 1;
    if (row < 0 || row >= nt.e->count) {
        out[0] = 0;
        return 0;
    }
    const unsigned char *b;
    size_t n = row_text(d, &nt, row, &b);
    text_to_utf8(b, n, out, out_size, 0);
    return 0;
}

int names_text(const schema *s, edit_db_file *files, int file_count, long staff, int kind, char *out, size_t out_size,
               char *err, size_t err_size) {
    db d;
    const schema_field *link, *nation;
    if (read_index(&d, s, files, file_count, err, err_size))
        return 1;
    unsigned char *p = person(&d, staff, kind, &link, &nation, err, err_size);
    return !p || text_of(&d, kind, s32_at(p + link->offset), out, out_size, err, err_size);
}

int names_set(const schema *s, edit_db_file *files, int file_count, long staff, int kind, const char *utf8,
              char *note, size_t note_size, char *err, size_t err_size) {
    db d;
    const schema_field *link, *nation;
    char before[160], label[340], first[160], second[160], common[160];
    if (kind < 0 || kind >= NAMES_KINDS) {
        snprintf(err, err_size, "No such name.");
        return 1;
    }
    if (read_index(&d, s, files, file_count, err, err_size))
        return 1;
    unsigned char *p = person(&d, staff, kind, &link, &nation, err, err_size);
    if (!p || names_text(s, files, file_count, staff, NAMES_FIRST, first, sizeof first, err, err_size) ||
        names_text(s, files, file_count, staff, NAMES_SECOND, second, sizeof second, err, err_size) ||
        names_text(s, files, file_count, staff, NAMES_COMMON, common, sizeof common, err, err_size) ||
        names_text(s, files, file_count, staff, kind, before, sizeof before, err, err_size))
        return 1;
    if (common[0])
        snprintf(label, sizeof label, "%s", common);
    else
        snprintf(label, sizeof label, "%s%s%s", first, first[0] && second[0] ? " " : "", second);
    /* The same text keeps the row the person has, whatever its nation. A link to no row (-1, a created person) holds
     * no row to keep: it takes a row of the text. */
    if (strcmp(before, utf8) == 0 && s32_at(p + link->offset) >= 0) {
        snprintf(note, note_size, "staff %ld%s%s%s %s: keeps %s\n", staff, label[0] ? " (" : "", label,
                 label[0] ? ")" : "", NAMES_TABLE[kind], before[0] ? before : "no name");
        return 0;
    }
    int added = 0;
    long row = names_use(s, files, file_count, kind, utf8, s32_at(p + nation->offset), &added, err, err_size);
    if (row < 0)
        return 1;
    /* The new row moved the bytes of the files: read the person again. */
    if (read_index(&d, s, files, file_count, err, err_size))
        return 1;
    p = person(&d, staff, kind, &link, &nation, err, err_size);
    if (!p)
        return 1;
    int32_t old = s32_at(p + link->offset);
    char how[120];
    if (old == row) {
        snprintf(note, note_size, "staff %ld%s%s%s %s: keeps %s\n", staff, label[0] ? " (" : "", label,
                 label[0] ? ")" : "", NAMES_TABLE[kind], before[0] ? before : "no name");
        return 0;
    }
    name_table nt;
    if (name_table_of(&d, kind, &nt, err, err_size))
        return 1;
    /* The old row: one use less, but a name that others still use keeps a count of at least 1 (a used name with the
     * count 0 is a note of the whole database check, Q683). */
    if (old >= 0 && old < nt.e->count) {
        unsigned char *c = record_at(&d, nt.e, old) + nt.count->offset;
        int keep = *c == 1 && used_elsewhere(&d, nt.t->name, old, p + link->offset);
        if (!keep && names_count_add(s, files, file_count, kind, old, -1, err, err_size))
            return 1;
    }
    if (names_count_add(s, files, file_count, kind, row, 1, err, err_size))
        return 1;
    put_s32(p + link->offset, (int32_t)row);
    if (!utf8[0])
        snprintf(how, sizeof how, "the blank row %ld", row);
    else if (added)
        snprintf(how, sizeof how, "new name row %ld", row);
    else
        snprintf(how, sizeof how, "name row %ld", row);
    snprintf(note, note_size, "staff %ld%s%s%s %s: %s -> %s (%s)\n", staff, label[0] ? " (" : "", label,
             label[0] ? ")" : "", NAMES_TABLE[kind], before[0] ? before : "no name", utf8[0] ? utf8 : "no name", how);
    return 0;
}

int names_check_person(const schema *s, edit_db_file *files, int file_count, long staff, char *err, size_t err_size) {
    char second[160], common[160];
    if (names_text(s, files, file_count, staff, NAMES_SECOND, second, sizeof second, err, err_size) ||
        names_text(s, files, file_count, staff, NAMES_COMMON, common, sizeof common, err, err_size))
        return 1;
    if (!second[0] && !common[0]) {
        snprintf(err, err_size, "staff %ld would have no second name and no common name. The game shows one of them "
                 "for every person, so give him one.", staff);
        return 1;
    }
    return 0;
}
