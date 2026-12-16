/* The delete of people and clubs in a database (full editor spec slice 3, Q671). See delete.h for the rules.
 *
 * The game links records by their place in a table (database_links.c, 0x5315a0): each id is a row, an id below 0 is
 * no record, and the club, squad, staff history and competition history loops all take a hole (no record) where a
 * person or a club was. So a delete takes the rows out of their files, moves every later row up, and moves each link
 * with them; a link to a deleted row becomes -1. The links come from the schema: each field of type link and each s32
 * field named <table>_id, read through the table's named record when the schema has one (staff_comp_history names its
 * winners only there). A table that no record links to (staff history) keeps the ids it has; a table that records link
 * to has the id of its row, and a row that moves takes its new row as its id.
 * Copyright (C) 2026 Bosman Editor authors. GPL v3 or later (LICENSE). */
#include "delete.h"

#include <ctype.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "dbcheck.h"
#include "edit.h"
#include "files.h"
#include "text.h"
#include "version.h"

/* The index header's manager rows: the last rows of the staff table, which the load fills (0x52898d). */
#define MANAGER_ROWS_MAX 16
#define MAX_SPANS 4
/* The table id whose entry the reserve nation comps follow (dbcheck.c, 0x52bbd4). */
#define NATION_COMP_ID 16

typedef struct {
    int k;
    int file_no; /* -1: no file (an unused entry) */
    int table_id;
    long count;
    long offset;
    const schema_record *record;
    size_t at; /* the entry in the index file */
    long extra; /* table id 16: the reserve nation comps after the records (index header), which the game loads too */
} dentry;

typedef struct {
    int span_count;
    int spans[MAX_SPANS]; /* entries, in the order of the table's ids */
    long first[MAX_SPANS];
    long rows;
    const schema_record *record; /* the record of the files */
    const schema_record *links;  /* the record the links are read through: the named record, or record */
    unsigned char *gone;         /* one byte a row: 1 when the row goes */
    long *map;                   /* old row to new row, -1 for a row that goes; NULL when no row goes */
    long gone_count;
} dtable;

typedef struct {
    const schema *s;
    edit_db_file *files;
    int file_count;
    int index_no;
    dentry *entries;
    int entry_count;
    dtable *tables;
    long manager_rows;
    char *text; /* the note of the delete */
    size_t len, cap;
    int failed;
    long dropped, moved, names_down;
} work;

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

static void say(work *w, const char *fmt, ...) {
    char line[1200];
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(line, sizeof line, fmt, ap);
    va_end(ap);
    if (n < 0)
        return;
    if ((size_t)n >= sizeof line)
        n = (int)sizeof line - 1;
    if (w->len + (size_t)n + 1 > w->cap) {
        size_t cap = w->cap ? w->cap * 2 : 1024;
        while (cap < w->len + (size_t)n + 1)
            cap *= 2;
        char *grown = realloc(w->text, cap);
        if (!grown) {
            w->failed = 1;
            return;
        }
        w->text = grown;
        w->cap = cap;
    }
    memcpy(w->text + w->len, line, (size_t)n);
    w->len += (size_t)n;
    w->text[w->len] = 0;
}

static int table_no(const schema *s, const schema_table *t) {
    return t ? (int)(t - s->tables) : -1;
}

/* The table that a field links to: the target of a link, or the table <name> of an s32 field named <name>_id. The same
 * rule as the whole database check (dbcheck.c). */
static int link_target(const schema *s, const schema_field *f) {
    if (f->type == FIELD_LINK)
        return f->target ? table_no(s, schema_find_table(s, f->target)) : -1;
    size_t n = strlen(f->name);
    if (f->type != FIELD_S32 || f->count != 1 || n <= 3 || strcmp(f->name + n - 3, "_id") != 0)
        return -1;
    char base[64];
    if (n - 3 >= sizeof base)
        return -1;
    memcpy(base, f->name, n - 3);
    base[n - 3] = 0;
    return table_no(s, schema_find_table(s, base));
}

static int find_file(const work *w, const char *name) {
    for (int i = 0; i < w->file_count; i++)
        if (same_name(w->files[i].name, name))
            return i;
    return -1;
}

static const schema_table_id *table_id_of(const schema *s, int id) {
    for (int i = 0; i < s->table_id_count; i++)
        if (s->table_ids[i].table_id == id)
            return &s->table_ids[i];
    return NULL;
}

/* index.dat, and the refusals of a database the delete cannot renumber in full. */
static int read_index(work *w, const char *folder, char *err, size_t err_size) {
    const schema *s = w->s;
    w->index_no = find_file(w, s->index_file);
    if (w->index_no < 0) {
        snprintf(err, err_size, "The folder %s has no %s, so it is not a database folder.", folder, s->index_file);
        return 0;
    }
    const edit_db_file *ix = &w->files[w->index_no];
    const schema_field *ffile = schema_find_field(&s->index_entry, "file");
    const schema_field *fid = schema_find_field(&s->index_entry, "table_id");
    const schema_field *fcount = schema_find_field(&s->index_entry, "count");
    const schema_field *foff = schema_find_field(&s->index_entry, "offset");
    const schema_field *ffmt = schema_find_field(&s->index_entry, "format");
    size_t need = (size_t)s->index_header.size + (size_t)s->index_entries * (size_t)s->index_entry.size;
    if (!ffile || !fid || !fcount || !foff || !ffmt || fid->size != 4 || fcount->size != 4 || foff->size != 4 ||
        ffmt->size != 4 || ix->size < need) {
        snprintf(err, err_size, "The %s of %s does not have the layout of the schema. Run --check-database on it.",
                 s->index_file, folder);
        return 0;
    }
    const schema_field *fmanager = schema_find_field(&s->index_header, "manager_rows");
    if (fmanager && fmanager->size == 4) {
        w->manager_rows = s32_at(ix->data + fmanager->offset);
        if (w->manager_rows < 0 || w->manager_rows > MANAGER_ROWS_MAX) {
            snprintf(err, err_size, "The index header of %s has %ld manager rows, and the game takes 0 to %d. Run "
                     "--check-database on it.", folder, w->manager_rows, MANAGER_ROWS_MAX);
            return 0;
        }
    }
    if (s->index_entries > 256) {
        snprintf(err, err_size, "The schema lists %d index entries, more than the app's delete reads.",
                 s->index_entries);
        return 0;
    }
    const schema_field *freserve = schema_find_field(&s->index_header, "reserve_nation_comps");
    long reserve = freserve && freserve->size == 4 ? s32_at(ix->data + freserve->offset) : 0;
    w->entries = calloc((size_t)s->index_entries + 1, sizeof *w->entries);
    if (!w->entries) {
        snprintf(err, err_size, "Out of memory.");
        return 0;
    }
    for (int k = 0; k < s->index_entries; k++) {
        size_t at = (size_t)s->index_header.size + (size_t)k * (size_t)s->index_entry.size;
        const unsigned char *e = ix->data + at;
        dentry *x = &w->entries[w->entry_count++];
        x->k = k;
        x->at = at;
        char name[64];
        size_t n = 0;
        while (n < (size_t)ffile->size && n < sizeof name - 1 && e[ffile->offset + n])
            n++;
        memcpy(name, e + ffile->offset, n);
        name[n] = 0;
        x->table_id = s32_at(e + fid->offset);
        x->count = s32_at(e + fcount->offset);
        x->offset = s32_at(e + foff->offset);
        int format = s32_at(e + ffmt->offset);
        x->file_no = n ? find_file(w, name) : -1;
        if (x->count == 0)
            continue; /* an unused entry: only its offset moves with its file */
        const schema_table_id *tid = table_id_of(s, x->table_id);
        if (!tid) {
            snprintf(err, err_size, "Table id %d (%s, %ld records) is not one that schema version %d describes, so the "
                     "app cannot renumber the links in it. It deletes only in a database whose every table the schema "
                     "describes.", x->table_id, name, x->count, s->version);
            return 0;
        }
        int listed = 0;
        for (int f = 0; f < tid->format_count; f++)
            listed |= tid->formats[f] == format;
        if (!listed) {
            snprintf(err, err_size, "%s (table id %d) is in format %d, which schema version %d does not describe, so the "
                     "app cannot renumber the links in it. It deletes only in a database whose every table the schema "
                     "describes.", name, x->table_id, format, s->version);
            return 0;
        }
        for (int j = 0; j + 1 < w->entry_count; j++)
            if (w->entries[j].count != 0 && w->entries[j].table_id == x->table_id) {
                snprintf(err, err_size, "Table id %d is listed twice in %s (entries %d and %d). Run --check-database on "
                         "the database.", x->table_id, s->index_file, w->entries[j].k, k);
                return 0;
            }
        x->record = tid->record;
        if (x->record->size <= 0) {
            snprintf(err, err_size, "The schema gives table id %d a record of no bytes.", x->table_id);
            return 0;
        }
        if (x->file_no < 0 || x->count < 0 || x->offset < 0 ||
            (size_t)x->offset > w->files[x->file_no].size ||
            (size_t)x->count > (w->files[x->file_no].size - (size_t)x->offset) / (size_t)x->record->size) {
            snprintf(err, err_size, "The entry of table id %d in %s (%s, %ld records from byte %ld) does not fit its "
                     "file. Run --check-database on the database, and --fix-database to mend the count.", x->table_id,
                     s->index_file, name, x->count, x->offset);
            return 0;
        }
        if (x->table_id == NATION_COMP_ID && reserve > 0) {
            /* The reserve rows the game reads after the records: their links move as the rows' do. */
            size_t room = (w->files[x->file_no].size - (size_t)x->offset) / (size_t)x->record->size;
            long more = (long)room - x->count;
            x->extra = reserve < more ? reserve : (more > 0 ? more : 0);
        }
    }
    return 1;
}

static int build_tables(work *w, char *err, size_t err_size) {
    const schema *s = w->s;
    w->tables = calloc((size_t)s->table_count + 1, sizeof *w->tables);
    if (!w->tables) {
        snprintf(err, err_size, "Out of memory.");
        return 0;
    }
    for (int t = 0; t < s->table_count; t++) {
        const schema_table *st = &s->tables[t];
        dtable *v = &w->tables[t];
        for (int p = 0; p < st->database_id_count; p++) {
            for (int i = 0; i < w->entry_count; i++) {
                const dentry *x = &w->entries[i];
                if (x->count == 0 || x->table_id != st->database_ids[p])
                    continue;
                if (v->span_count == MAX_SPANS || (v->record && v->record != x->record)) {
                    snprintf(err, err_size, "The table %s is in more forms or entries than the app reads.", st->name);
                    return 0;
                }
                v->record = x->record;
                v->spans[v->span_count] = i;
                v->first[v->span_count++] = v->rows;
                v->rows += x->count;
            }
        }
        if (v->record)
            v->links = st->named_record && st->named_record->size == v->record->size ? st->named_record : v->record;
    }
    return 1;
}

static unsigned char *row_at(const work *w, const dtable *v, long row) {
    for (int k = v->span_count - 1; k >= 0; k--)
        if (row >= v->first[k]) {
            const dentry *x = &w->entries[v->spans[k]];
            if (row - v->first[k] >= x->count)
                return NULL;
            return w->files[x->file_no].data + (size_t)x->offset + (size_t)(row - v->first[k]) * (size_t)v->record->size;
        }
    return NULL;
}

/* The link field called name of the table's link record that points to the table called target, or NULL. */
static const schema_field *link_field(const work *w, const dtable *v, const char *name, const char *target) {
    if (!v->links)
        return NULL;
    int tt = table_no(w->s, schema_find_table(w->s, target));
    const schema_field *f = schema_find_field(v->links, name);
    return f && f->count == 1 && tt >= 0 && link_target(w->s, f) == tt ? f : NULL;
}

static dtable *table_called(work *w, const char *name) {
    int t = table_no(w->s, schema_find_table(w->s, name));
    return t >= 0 ? &w->tables[t] : NULL;
}

static int mark(work *w, dtable *v, long row) {
    if (!v->gone && !(v->gone = calloc((size_t)v->rows + 1, 1))) {
        w->failed = 1;
        return 0;
    }
    if (!v->gone[row]) {
        v->gone[row] = 1;
        v->gone_count++;
    }
    return 1;
}

/* The text of a name row (the field name of the name record), as UTF-8; "" for a blank one or no row. */
static void name_text(work *w, const char *table, int32_t row, char *out, size_t out_size) {
    out[0] = 0;
    dtable *v = table_called(w, table);
    const schema_field *f = v && v->record ? schema_find_field(v->record, "name") : NULL;
    if (!f || f->type != FIELD_TEXT || row < 0 || row >= v->rows)
        return;
    text_to_utf8(row_at(w, v, row) + f->offset, (size_t)f->size, out, out_size, 0);
}

static void person_name(work *w, long row, char *out, size_t out_size) {
    dtable *staff = table_called(w, "staff");
    const unsigned char *rec = row_at(w, staff, row);
    char first[160], second[160], common[160];
    const schema_field *ff = link_field(w, staff, "first_name", "first_name");
    const schema_field *fs = link_field(w, staff, "second_name", "second_name");
    const schema_field *fc = link_field(w, staff, "common_name", "common_name");
    name_text(w, "first_name", ff ? s32_at(rec + ff->offset) : -1, first, sizeof first);
    name_text(w, "second_name", fs ? s32_at(rec + fs->offset) : -1, second, sizeof second);
    name_text(w, "common_name", fc ? s32_at(rec + fc->offset) : -1, common, sizeof common);
    if (common[0])
        snprintf(out, out_size, "%s", common);
    else
        snprintf(out, out_size, "%s%s%s", first, first[0] && second[0] ? " " : "", second);
}

/* A person and the rows that go with him. */
static int take_person(work *w, long row, char *err, size_t err_size) {
    dtable *staff = table_called(w, "staff");
    if (!staff || !staff->record || row < 0 || row >= staff->rows) {
        snprintf(err, err_size, "The database has no staff row %ld: its staff table has %ld rows (0 to %ld).", row,
                 staff ? staff->rows : 0L, (staff ? staff->rows : 0L) - 1);
        return 0;
    }
    if (w->manager_rows > 0 && row >= staff->rows - w->manager_rows) {
        snprintf(err, err_size, "Staff row %ld is one of the %ld manager rows at the end of the staff table, which the "
                 "index header keeps for the game's managers. The app does not delete them.", row, w->manager_rows);
        return 0;
    }
    if (staff->gone && staff->gone[row])
        return 1; /* given twice */
    if (!mark(w, staff, row))
        return 0;
    static const char *const own[] = {"player", "non_player"};
    for (int i = 0; i < 2; i++) {
        const schema_field *f = link_field(w, staff, own[i], own[i]);
        dtable *v = table_called(w, own[i]);
        if (!f || !v)
            continue;
        int32_t id = s32_at(row_at(w, staff, row) + f->offset);
        if (id < 0 || id >= v->rows)
            continue;
        for (long r = 0; r < staff->rows; r++)
            if (r != row && s32_at(row_at(w, staff, r) + f->offset) == id) {
                snprintf(err, err_size, "Staff rows %ld and %ld both use %s row %d, so the app cannot tell whose it is. "
                         "Give one of them another %s row first.", row, r, own[i], id, own[i]);
                return 0;
            }
        if (!mark(w, v, id))
            return 0;
    }
    return 1;
}

static int take_club(work *w, long row, char *err, size_t err_size) {
    dtable *club = table_called(w, "club");
    if (!club || !club->record || row < 0 || row >= club->rows) {
        snprintf(err, err_size, "The database has no club row %ld: its club table has %ld rows (0 to %ld).", row,
                 club ? club->rows : 0L, (club ? club->rows : 0L) - 1);
        return 0;
    }
    if (club->span_count > 1 && row >= club->first[1]) {
        snprintf(err, err_size, "Club row %ld is a national team. The game keeps one at the end of the club table for "
                 "each nation, so the app does not delete it.", row);
        return 0;
    }
    return mark(w, club, row);
}

/* The staff_history rows of the deleted people. */
static int take_histories(work *w) {
    dtable *staff = table_called(w, "staff"), *hist = table_called(w, "staff_history");
    const schema_field *f = hist ? link_field(w, hist, "staff", "staff") : NULL;
    if (!staff || !staff->gone || !f)
        return 1;
    for (long r = 0; r < hist->rows; r++) {
        int32_t id = s32_at(row_at(w, hist, r) + f->offset);
        if (id >= 0 && id < staff->rows && staff->gone[id] && !mark(w, hist, r))
            return 0;
    }
    return 1;
}

/* The refusal of a row the game needs by name, in words a user can act on. The schema's key (a game address) and
 * reason texts (error boxes and source lines) stay in the schema for the game's makers: the user gets the name, what
 * the game does with it and what to do. */
static void needed_refusal(const char *table, const char *name, const schema_needed *n, char *err, size_t err_size) {
    static const char *const words[][2] = {{"club", "club"},           {"nation", "nation"},
                                           {"club_comp", "competition"}, {"staff_comp", "award"},
                                           {"continent", "continent"}, {"colour", "colour"}};
    const char *word = "record";
    for (size_t i = 0; i < sizeof words / sizeof words[0]; i++)
        if (strcmp(table, words[i][0]) == 0)
            word = words[i][1];
    int load = 0, code = 0, season = 0;
    for (int j = 0; j < n->why_count; j++) {
        load |= strcmp(n->why[j], "load") == 0;
        code |= strcmp(n->why[j], "code") == 0;
        season |= strcmp(n->why[j], "season_save") == 0;
    }
    const char *when = load     ? " when it loads a database or a saved game"
                       : season ? " when it loads a saved season game"
                       : code   ? " while it plays a game"
                                : "";
    snprintf(err, err_size, "%s cannot be deleted. The game looks up this %s by its name%s, and no other %s has the "
             "name.%s Keep the %s, or give its name to another %s first.", name, word, when, word,
             load && season ? " A saved season game needs it too." : "", word, word);
}

/* needed_names (game slice G8): the game finds some records by name, and the load stops with an error box, or
 * its code fails, when no row has one of the names of an entry. A delete that leaves an entry with no row of its
 * names is refused, for the whole batch. A schema with no needed_names (a game before G8) cannot tell: a note says so
 * when a table of the list loses a row. Returns 1, or 0 with the refusal in err. */
static int needed_names(work *w, char *err, size_t err_size) {
    const schema *s = w->s;
    int club = table_no(s, schema_find_table(s, "club"));
    if (!s->has_needed) {
        if (club >= 0 && w->tables[club].gone_count)
            say(w, "Note: the schema has no needed_names (a game before the one that lists them), so the app cannot "
                "tell whether the game needs a deleted club's name to load\n");
        return 1;
    }
    int any = 0;
    for (int t = 0; t < s->table_count; t++)
        any |= w->tables[t].gone_count > 0;
    if (any && s->needed_bad) {
        snprintf(err, err_size, "The schema's needed_names cannot be read, so the app cannot tell whether the game "
                 "needs a deleted row's name. It deletes nothing.");
        return 0;
    }
    for (int i = 0; i < s->needed_table_count; i++) {
        const schema_needed_table *nt = &s->needed_tables[i];
        int t = table_no(s, nt->table);
        dtable *v = t >= 0 ? &w->tables[t] : NULL;
        if (!v || !v->gone_count)
            continue;
        const schema_field *name = v->record ? schema_find_field(v->record, "name") : NULL;
        if (!name || name->type != FIELD_TEXT) {
            snprintf(err, err_size, "The schema's needed_names cannot be read for %s, so the app cannot tell whether "
                     "the game needs a deleted row's name. It deletes nothing.", nt->table->name);
            return 0;
        }
        char (*hash)[17] = malloc(((size_t)v->rows + 1) * sizeof *hash);
        if (!hash) {
            w->failed = 1;
            snprintf(err, err_size, "Out of memory.");
            return 0;
        }
        for (long r = 0; r < v->rows; r++)
            schema_needed_hash(row_at(w, v, r) + name->offset, (size_t)name->size, hash[r]);
        for (int k = 0; k < nt->count; k++) {
            const schema_needed *n = &nt->entries[k];
            long hit = -1, kept = 0;
            for (long r = 0; r < v->rows && !kept; r++)
                for (int j = 0; j < n->name_count; j++)
                    if (strcmp(hash[r], n->names[j]) == 0) {
                        if (!v->gone[r])
                            kept = 1;
                        else if (hit < 0)
                            hit = r;
                        break;
                    }
            if (hit < 0 || kept)
                continue;
            char text[200];
            text_to_utf8(row_at(w, v, hit) + name->offset, (size_t)name->size, text, sizeof text, 0);
            needed_refusal(nt->table->name, text, n, err, err_size);
            free(hash);
            return 0;
        }
        free(hash);
    }
    return 1;
}

/* Each name of a deleted person loses one from its count (not below 0); a blank name keeps its count (Q683). */
static void names_down(work *w) {
    const schema *s = w->s;
    dtable *staff = table_called(w, "staff");
    const schema_record *name_record = schema_find_record(s, "name");
    if (!staff || !staff->gone || !name_record)
        return;
    const schema_field *count = schema_find_field(name_record, "count");
    const schema_field *text = schema_find_field(name_record, "name");
    if (!count || count->size != 1 || !text)
        return;
    for (int fi = 0; fi < staff->links->field_count; fi++) {
        const schema_field *f = &staff->links->fields[fi];
        int tt = link_target(s, f);
        if (tt < 0 || f->type != FIELD_LINK || f->count != 1 || w->tables[tt].record != name_record)
            continue;
        dtable *names = &w->tables[tt];
        for (long r = 0; r < staff->rows; r++) {
            if (!staff->gone[r])
                continue;
            int32_t id = s32_at(row_at(w, staff, r) + f->offset);
            if (id < 0 || id >= names->rows)
                continue;
            unsigned char *n = row_at(w, names, id);
            if (n[text->offset] && n[count->offset] > 0) {
                n[count->offset]--;
                w->names_down++;
            }
        }
    }
}

static int make_maps(work *w) {
    for (int t = 0; t < w->s->table_count; t++) {
        dtable *v = &w->tables[t];
        if (!v->gone_count)
            continue;
        v->map = malloc(((size_t)v->rows + 1) * sizeof *v->map);
        if (!v->map)
            return 0;
        long next = 0;
        for (long r = 0; r < v->rows; r++)
            v->map[r] = v->gone[r] ? -1 : next++;
    }
    return 1;
}

/* The items of one link field of a record: a deleted row becomes -1, a later row moves down. */
static void move_links(work *w, unsigned char *rec, const schema_field *f, int items, int size, const dtable *target) {
    for (int k = 0; k < items; k++) {
        size_t off = (size_t)f->offset + 4u * (size_t)k;
        if (off + 4 > (size_t)size)
            break;
        int32_t value = s32_at(rec + off);
        if (value < 0 || value >= target->rows || target->map[value] == value)
            continue;
        put_s32(rec + off, (int32_t)target->map[value]);
        if (target->map[value] < 0)
            w->dropped++;
        else
            w->moved++;
    }
}

/* Every link of every row that stays, and the own ids of the rows that move. */
static void renumber(work *w) {
    const schema *s = w->s;
    for (int t = 0; t < s->table_count; t++) {
        dtable *v = &w->tables[t];
        if (!v->links || !v->rows)
            continue;
        const schema_field *id = v->map ? schema_find_field(v->record, "id") : NULL;
        if (id && (id->type != FIELD_S32 || id->count != 1))
            id = NULL;
        for (int fi = 0; fi <= v->links->field_count; fi++) {
            const schema_field *f = fi < v->links->field_count ? &v->links->fields[fi] : NULL;
            int tt = f ? link_target(s, f) : -1;
            if (f && (tt < 0 || !w->tables[tt].map))
                continue;
            if (!f && !id)
                continue;
            const dtable *target = f ? &w->tables[tt] : v;
            int items = f ? (f->type == FIELD_LINK ? f->count : 1) : 1;
            for (long r = 0; r < v->rows; r++) {
                if (v->gone && v->gone[r])
                    continue;
                unsigned char *rec = row_at(w, v, r);
                if (!f) {
                    if (s32_at(rec + id->offset) == r && v->map[r] != r) {
                        put_s32(rec + id->offset, (int32_t)v->map[r]);
                        w->moved++;
                    }
                    continue;
                }
                move_links(w, rec, f, items, v->links->size, target);
            }
            /* The reserve rows after the records of an entry (table id 16): links only, they have no row of their own
             * here. */
            for (int k = 0; f && k < v->span_count; k++) {
                const dentry *x = &w->entries[v->spans[k]];
                for (long j = 0; j < x->extra; j++)
                    move_links(w, w->files[x->file_no].data + (size_t)x->offset +
                               (size_t)(x->count + j) * (size_t)v->record->size, f, items, v->links->size, target);
            }
        }
    }
}

/* The deleted rows out of their files, and the counts and offsets of index.dat. */
static int cut_rows(work *w) {
    const schema *s = w->s;
    long *cut = calloc((size_t)w->entry_count + 1, sizeof *cut); /* the rows each entry loses */
    if (!cut)
        return 0;
    for (int t = 0; t < s->table_count; t++) {
        const dtable *v = &w->tables[t];
        for (int k = 0; v->gone_count && k < v->span_count; k++) {
            const dentry *x = &w->entries[v->spans[k]];
            for (long r = 0; r < x->count; r++)
                cut[v->spans[k]] += v->gone[v->first[k] + r];
        }
    }
    for (int fno = 0; fno < w->file_count; fno++) {
        edit_db_file *file = &w->files[fno];
        int any = 0;
        for (int i = 0; i < w->entry_count; i++)
            any |= w->entries[i].file_no == fno && cut[i];
        if (!any)
            continue;
        /* The new bytes: each byte of the file but the deleted records, in order. */
        unsigned char *keep = malloc(file->size + 1);
        unsigned char *goes = calloc(file->size + 1, 1);
        if (!keep || !goes) {
            free(keep);
            free(goes);
            free(cut);
            return 0;
        }
        for (int t = 0; t < s->table_count; t++) {
            const dtable *v = &w->tables[t];
            for (int k = 0; v->gone_count && k < v->span_count; k++) {
                const dentry *x = &w->entries[v->spans[k]];
                if (x->file_no != fno)
                    continue;
                for (long r = 0; r < x->count; r++)
                    if (v->gone[v->first[k] + r])
                        memset(goes + (size_t)x->offset + (size_t)r * (size_t)x->record->size, 1,
                               (size_t)x->record->size);
            }
        }
        /* Each entry of the file moves up by the bytes taken out before it; the bytes after the deleted records
           stay, in order. */
        int in_file[256], m = 0;
        if (w->entry_count > (int)(sizeof in_file / sizeof in_file[0])) {
            free(keep);
            free(goes);
            free(cut);
            return 0;
        }
        for (int i = 0; i < w->entry_count; i++) {
            const dentry *x = &w->entries[i];
            if (x->file_no != fno || x->offset < 0 || (size_t)x->offset > file->size)
                continue;
            int at = m++;
            while (at > 0 && w->entries[in_file[at - 1]].offset > x->offset) {
                in_file[at] = in_file[at - 1];
                at--;
            }
            in_file[at] = i;
        }
        size_t n = 0;
        int next = 0;
        for (size_t b = 0; b <= file->size; b++) {
            while (next < m && (size_t)w->entries[in_file[next]].offset == b)
                w->entries[in_file[next++]].offset = (long)n;
            if (b < file->size && !goes[b])
                keep[n++] = file->data[b];
        }
        free(goes);
        free(file->data);
        file->data = keep;
        file->size = n;
    }
    edit_db_file *ix = &w->files[w->index_no];
    const schema_field *fcount = schema_find_field(&s->index_entry, "count");
    const schema_field *foff = schema_find_field(&s->index_entry, "offset");
    for (int i = 0; i < w->entry_count; i++) {
        dentry *x = &w->entries[i];
        x->count -= cut[i];
        put_s32(ix->data + x->at + fcount->offset, (int32_t)x->count);
        put_s32(ix->data + x->at + foff->offset, (int32_t)x->offset);
    }
    free(cut);
    return 1;
}

typedef struct {
    const schema *s;
    const dbcheck_report *before;
} verify_ctx;

/* The written folder, read back: the whole database check finds no fault the database did not have. */
static int verify_written(void *ctx, const char *folder, char *err, size_t err_size) {
    verify_ctx *v = ctx;
    dbcheck_report after;
    char why[1024], text[600];
    if (dbcheck_database(v->s, folder, &after, why, sizeof why)) {
        snprintf(err, err_size, "The new folder cannot be checked (%s), so it was not kept.", why);
        return 0;
    }
    int added = dbcheck_added_fault(v->before, &after, text, sizeof text);
    dbcheck_report_free(&after);
    if (added) {
        snprintf(err, err_size, "The new folder has a fault the database did not have, so it was not kept: %s", text);
        return 0;
    }
    return 1;
}

static void work_free(work *w) {
    if (w->tables)
        for (int t = 0; t < w->s->table_count; t++) {
            free(w->tables[t].gone);
            free(w->tables[t].map);
        }
    free(w->tables);
    free(w->entries);
    free(w->text);
}

int delete_database(const schema *s, const char *in_folder, const char *out_folder, const delete_request *dels,
                    int count, int check_only, FILE *log, char **notes, char *written, size_t written_size, char *err,
                    size_t err_size) {
    if (notes)
        *notes = NULL;
    if (count <= 0) {
        snprintf(err, err_size, "Give at least one --delete.");
        return 1;
    }
    if (path_kind(in_folder) != PATH_FOLDER) {
        snprintf(err, err_size, "%s is not a folder. Give the database folder, the folder that holds %s.", in_folder,
                 s->index_file);
        return 1;
    }
    work w = {0};
    w.s = s;
    w.files = edit_read_db_files(in_folder, &w.file_count, err, err_size);
    if (!w.files)
        return 1;
    int result = 1;
    dbcheck_report before = {0}, after = {0};
    int have_before = 0;
    char text[600];
    if (!read_index(&w, in_folder, err, err_size) || !build_tables(&w, err, err_size))
        goto done;
    if (dbcheck_files(s, w.files, w.file_count, in_folder, &before, err, err_size))
        goto done;
    have_before = 1;
    /* What goes, and its words for the note, before any byte changes. */
    for (int i = 0; i < count; i++) {
        const delete_request *d = &dels[i];
        if (d->kind == DELETE_STAFF ? !take_person(&w, d->row, err, err_size) :
            d->kind == DELETE_CLUB ? !take_club(&w, d->row, err, err_size) : 1) {
            if (d->kind != DELETE_STAFF && d->kind != DELETE_CLUB)
                snprintf(err, err_size, "--delete takes staff or club.");
            if (w.failed)
                snprintf(err, err_size, "Out of memory.");
            goto done;
        }
    }
    if (!take_histories(&w) || w.failed) {
        snprintf(err, err_size, "Out of memory.");
        goto done;
    }
    if (!needed_names(&w, err, err_size))
        goto done;
    {
        dtable *staff = table_called(&w, "staff"), *club = table_called(&w, "club");
        dtable *hist = table_called(&w, "staff_history");
        const schema_field *pf = staff ? link_field(&w, staff, "player", "player") : NULL;
        const schema_field *nf = staff ? link_field(&w, staff, "non_player", "non_player") : NULL;
        const schema_field *hf = hist ? link_field(&w, hist, "staff", "staff") : NULL;
        const schema_field *cf = staff ? link_field(&w, staff, "club", "club") : NULL;
        const schema_field *club_name = club && club->record ? schema_find_field(club->record, "name") : NULL;
        char name[400];
        for (long r = 0; staff && staff->gone && r < staff->rows; r++) {
            if (!staff->gone[r])
                continue;
            const unsigned char *rec = row_at(&w, staff, r);
            long histories = 0;
            for (long h = 0; hf && hist->gone && h < hist->rows; h++)
                histories += hist->gone[h] && s32_at(row_at(&w, hist, h) + hf->offset) == r;
            person_name(&w, r, name, sizeof name);
            int32_t p = pf ? s32_at(rec + pf->offset) : -1, np = nf ? s32_at(rec + nf->offset) : -1;
            char with[200] = "";
            if (p >= 0 && p < table_called(&w, "player")->rows)
                snprintf(with, sizeof with, ", with player row %d", p);
            else if (np >= 0 && np < table_called(&w, "non_player")->rows)
                snprintf(with, sizeof with, ", with non_player row %d", np);
            say(&w, "delete staff %ld (%s)%s%s and %ld staff_history row%s\n", r, name[0] ? name : "no name",
                with, with[0] ? "" : ",", histories, histories == 1 ? "" : "s");
        }
        for (long r = 0; club && club->gone && r < club->rows; r++) {
            if (!club->gone[r])
                continue;
            name[0] = 0;
            if (club_name && club_name->type == FIELD_TEXT)
                text_to_utf8(row_at(&w, club, r) + club_name->offset, (size_t)club_name->size, name, sizeof name, 0);
            long people = 0;
            for (long p = 0; cf && p < staff->rows; p++)
                people += !(staff->gone && staff->gone[p]) && s32_at(row_at(&w, staff, p) + cf->offset) == r;
            say(&w, "delete club %ld (%s): %ld %s at the club now %s no club\n", r, name[0] ? name : "no name",
                people, people == 1 ? "person" : "people", people == 1 ? "has" : "have");
        }
    }
    names_down(&w);
    if (!make_maps(&w)) {
        snprintf(err, err_size, "Out of memory.");
        goto done;
    }
    renumber(&w);
    if (!cut_rows(&w)) {
        snprintf(err, err_size, "Out of memory.");
        goto done;
    }
    {
        long rows = 0;
        for (int t = 0; t < s->table_count; t++)
            rows += w.tables[t].gone_count;
        say(&w, "%ld rows taken out, %ld links to them now -1 (no record), %ld links and ids moved to the new rows, "
            "%ld name counts down by one\n", rows, w.dropped, w.moved, w.names_down);
    }
    if (w.failed) {
        snprintf(err, err_size, "Out of memory.");
        goto done;
    }
    /* The check of the result, before any write. */
    if (dbcheck_files(s, w.files, w.file_count, in_folder, &after, err, err_size))
        goto done;
    if (dbcheck_added_fault(&before, &after, text, sizeof text)) {
        snprintf(err, err_size, "The delete would give the database a fault it does not have, so the app writes "
                 "nothing: %s", text);
        goto done;
    }
    if (check_only) {
        if (notes) {
            *notes = w.text;
            w.text = NULL;
        }
        result = 0;
        goto done;
    }
    /* The note of the delete, for whoever reads the folder later. The game does not read it. */
    {
        char *in = absolute_path(in_folder);
        const char *from = in ? in : in_folder;
        const char *head = "Bosman Editor " BOSMAN_VERSION " made this database from the database in\n";
        size_t n = strlen(head) + strlen(from) + 32 + w.len;
        edit_db_file *grown = realloc(w.files, (size_t)(w.file_count + 1) * sizeof *w.files);
        if (grown)
            w.files = grown;
        edit_db_file *f = grown ? &w.files[w.file_count] : NULL;
        if (f) {
            f->name = malloc(32);
            f->data = malloc(n);
            if (!f->name || !f->data) {
                free(f->name);
                free(f->data);
                f = NULL;
            }
        }
        if (!f) {
            free(in);
            snprintf(err, err_size, "Out of memory.");
            goto done;
        }
        w.file_count++;
        strcpy(f->name, "bosman_edited.txt");
        f->size = (size_t)snprintf((char *)f->data, n, "%s%s\nwith these deletes:\n%s", head, from, w.text ? w.text : "");
        free(in);
    }
    verify_ctx v = {s, &before};
    if (edit_write_db_folder(in_folder, out_folder, "edited", w.files, w.file_count, verify_written, &v, written,
                             written_size, err, err_size))
        goto done;
    if (log && w.text)
        fputs(w.text, log);
    result = 0;
done:
    if (have_before)
        dbcheck_report_free(&before);
    dbcheck_report_free(&after);
    edit_db_files_free(w.files, w.file_count);
    work_free(&w);
    return result;
}
