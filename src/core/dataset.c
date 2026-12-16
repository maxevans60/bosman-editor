/* A save or a database as tables of records.
 * Copyright (C) 2026 Bosman Editor authors. GPL v3 or later (LICENSE). */
#include "dataset.h"

#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "files.h"
#include "sections.h"
#include "text.h"
#include "version.h"

static int32_t s32_at(const unsigned char *p) {
    return (int32_t)((uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24);
}

static int alloc_tables(dataset *d, const schema *s, char *err, size_t err_size) {
    d->schema = s;
    d->tables = calloc(s->table_count ? (size_t)s->table_count : 1, sizeof *d->tables);
    if (!d->tables) {
        snprintf(err, err_size, "Out of memory.");
        return 0;
    }
    for (int i = 0; i < s->table_count; i++)
        d->tables[i].table = &s->tables[i];
    d->table_count = s->table_count;
    return 1;
}

/* The fields the app adds to a contract, after its bytes (contract.dat research, docs/research/2026-12-09-save-parts.md
 * of the game, and the clause research of 15 October 2026). */
static const char *const CONTRACT_TYPES[] = {"", "rolling", "normal", "expired", "free", "trial", "loan"};
enum { ADD_TYPE, ADD_RELEASE, ADD_CLAUSES, ADD_TRANSFER, ADD_LOAN_LISTED, ADD_COUNT };
/* The five clause bytes, in the order the game's contract screen lists them, with the names it gives them ("Non
 * Promotion Release Clause" and so on). Each is 0 none, 1 in the contract, 2 used. */
static const char *const CLAUSE_FIELDS[] = {"clause_non_promotion", "clause_minimum_fee", "clause_non_playing",
                                            "clause_relegation", "clause_manager_job"};
static const char *const CLAUSE_NAMES[] = {"non-promotion", "minimum fee", "non-playing", "relegation", "manager job"};
static const struct {
    const char *name, *type_name;
    field_type type;
    int size;
} CONTRACT_ADDS[ADD_COUNT] = {
    {"type", "text", FIELD_TEXT, 8},
    {"release_clause", "s32", FIELD_S32, 4},
    {"clauses", "text", FIELD_TEXT, 80},
    {"transfer_listed", "u8", FIELD_U8, 1},
    {"loan_listed", "u8", FIELD_U8, 1},
};

static int field_is(const schema_record *r, const char *name, field_type type) {
    const schema_field *f = schema_find_field(r, name);
    return f && f->type == type && f->count == 1;
}

/* The contract record with the added fields, when it has the fields they come from: a copy of its fields (the names
 * stay the schema's), then the added ones. Returns 0 when it does not. */
static int contract_record(const schema_record *base, schema_record *out) {
    if (strcmp(base->name, "contract") != 0 || !field_is(base, "type_and_flags", FIELD_U8) ||
        !field_is(base, "release_clause_fee", FIELD_S32) || !field_is(base, "transfer_status", FIELD_U8))
        return 0;
    for (int k = 0; k < 5; k++)
        if (!field_is(base, CLAUSE_FIELDS[k], FIELD_U8))
            return 0;
    for (int k = 0; k < ADD_COUNT; k++)
        if (schema_find_field(base, CONTRACT_ADDS[k].name))
            return 0; /* a later schema has a field of the name: no added fields */
    out->fields = calloc((size_t)(base->field_count + ADD_COUNT), sizeof *out->fields);
    if (!out->fields)
        return 0;
    memcpy(out->fields, base->fields, (size_t)base->field_count * sizeof *out->fields);
    out->field_count = base->field_count;
    /* A bonus of -1 is none: the game's contract screen leaves it out (0x85f7d0). */
    static const char *const BONUSES[] = {"goal_bonus", "assist_bonus", "clean_sheet_bonus", NULL};
    for (int i = 0; i < out->field_count; i++)
        for (int k = 0; BONUSES[k]; k++)
            if (strcmp(out->fields[i].name, BONUSES[k]) == 0 && out->fields[i].type == FIELD_S32 &&
                out->fields[i].count == 1) {
                out->fields[i].has_none = 1;
                out->fields[i].none_value = -1;
            }
    int at = base->size;
    for (int k = 0; k < ADD_COUNT; k++) {
        schema_field *f = &out->fields[out->field_count++];
        f->name = (char *)CONTRACT_ADDS[k].name;
        f->type_name = (char *)CONTRACT_ADDS[k].type_name;
        f->type = CONTRACT_ADDS[k].type;
        f->offset = at;
        f->size = CONTRACT_ADDS[k].size;
        f->count = 1;
        if (k == ADD_RELEASE) {
            f->has_none = 1;
            f->none_value = INT32_MIN;
        }
        at += f->size;
    }
    out->name = base->name;
    out->size = at;
    return 1;
}

static void contract_adds(const schema_record *base, const schema_record *ext, const unsigned char *in,
                          unsigned char *out) {
    memcpy(out, in, (size_t)base->size);
    const schema_field *tf = schema_find_field(base, "type_and_flags");
    const schema_field *ff = schema_find_field(base, "release_clause_fee");
    const schema_field *sf = schema_find_field(base, "transfer_status");
    const schema_field *added = &ext->fields[base->field_count];
    int type = in[tf->offset] & 0x3f;
    memset(out + added[ADD_TYPE].offset, 0, 8);
    if (type < (int)(sizeof CONTRACT_TYPES / sizeof CONTRACT_TYPES[0]))
        memcpy(out + added[ADD_TYPE].offset, CONTRACT_TYPES[type], strlen(CONTRACT_TYPES[type]));
    /* The clauses in the contract (1; 2 is a clause that was used) and their one fee, as the game's contract screen
     * shows them: "Relegation Release Clause (£675,000)". A loan holds 1 in two of the bytes for another reason
     * (0x85e590), so a loan has none. */
    char names[80] = "";
    int any = 0;
    for (int k = 0; k < 5 && type != 6; k++)
        if (in[schema_find_field(base, CLAUSE_FIELDS[k])->offset] == 1) {
            size_t n = strlen(names);
            snprintf(names + n, sizeof names - n, "%s%s", any ? ", " : "", CLAUSE_NAMES[k]);
            any = 1;
        }
    memcpy(out + added[ADD_CLAUSES].offset, names, sizeof names);
    int32_t fee = any ? s32_at(in + ff->offset) : INT32_MIN;
    unsigned char *p = out + added[ADD_RELEASE].offset;
    p[0] = (unsigned char)((uint32_t)fee & 0xff);
    p[1] = (unsigned char)((uint32_t)fee >> 8 & 0xff);
    p[2] = (unsigned char)((uint32_t)fee >> 16 & 0xff);
    p[3] = (unsigned char)((uint32_t)fee >> 24 & 0xff);
    out[added[ADD_TRANSFER].offset] = in[sf->offset] & 1;
    out[added[ADD_LOAN_LISTED].offset] = in[sf->offset] >> 1 & 1;
}

/* A person's contract and loan contract: the contracts whose staff link is the person, a loan (type 6) or not. The
 * game keeps the same two links in a table of its own ([0xae2d0c], filled at the load from these links). */
static int add_contract_links(dataset *d, int table, char *err, size_t err_size) {
    dataset_table *t = &d->tables[table];
    const schema_field *staff = schema_find_field(t->record, "staff");
    const schema_field *tf = schema_find_field(t->record, "type_and_flags");
    if (!staff || staff->type != FIELD_LINK || staff->count != 1 || !tf || tf->type != FIELD_U8)
        return 1;
    int people = dataset_find_table(d, staff->target);
    if (people < 0 || !d->tables[people].record || d->virtual_count + 2 > DATASET_MAX_VIRTUAL)
        return 1;
    static const char *const NAMES[2] = {"contract", "loan"};
    for (int k = 0; k < 2; k++)
        if (schema_find_field(d->tables[people].record, NAMES[k]))
            return 1; /* a later schema has a field of the name */
    long n = d->tables[people].rows;
    for (int k = 0; k < 2; k++) {
        dataset_virtual_link *v = &d->virtual_links[d->virtual_count];
        v->rows = malloc((size_t)(n ? n : 1) * sizeof *v->rows);
        if (!v->rows) {
            snprintf(err, err_size, "Out of memory.");
            return 0;
        }
        for (long r = 0; r < n; r++)
            v->rows[r] = -1;
        v->table = people;
        v->field.name = (char *)NAMES[k];
        v->field.type_name = (char *)"link";
        v->field.type = FIELD_LINK;
        v->field.offset = -1;
        v->field.size = 4;
        v->field.count = 1;
        v->field.target = (char *)t->table->name;
        d->virtual_count++;
    }
    int32_t *main_of = d->virtual_links[d->virtual_count - 2].rows, *loan_of = d->virtual_links[d->virtual_count - 1].rows;
    for (long c = 0; c < t->rows; c++) {
        const unsigned char *rec = t->data + (size_t)c * (size_t)t->record->size;
        int32_t who = s32_at(rec + staff->offset);
        if (who < 0 || who >= n)
            continue;
        int32_t *slot = (rec[tf->offset] & 0x3f) == 6 ? &loan_of[who] : &main_of[who];
        if (*slot < 0)
            *slot = (int32_t)c;
    }
    return 1;
}

/* A table for each record section of the sectioned parts that the save holds. */
static int add_section_tables(dataset *d, char *err, size_t err_size) {
    const schema *s = d->schema;
    int wanted = 0;
    for (int i = 0; i < s->sectioned_count; i++)
        for (int k = 0; k < s->sectioned[i].section_count; k++) {
            const schema_section *x = &s->sectioned[i].sections[k];
            wanted += x->kind == SECTION_RECORDS ? 1 : x->kind == SECTION_GROUP ? x->child_count : 0;
        }
    if (!wanted)
        return 1;
    dataset_table *grown = realloc(d->tables, (size_t)(d->table_count + wanted) * sizeof *grown);
    if (!grown) {
        snprintf(err, err_size, "Out of memory.");
        return 0;
    }
    d->tables = grown;
    memset(d->tables + d->table_count, 0, (size_t)wanted * sizeof *d->tables);
    d->extra_tables = calloc((size_t)wanted, sizeof *d->extra_tables);
    d->extra_records = calloc((size_t)wanted, sizeof *d->extra_records);
    if (!d->extra_tables || !d->extra_records) {
        snprintf(err, err_size, "Out of memory.");
        return 0;
    }
    for (int i = 0; i < s->sectioned_count; i++) {
        const schema_sectioned_part *part = &s->sectioned[i];
        int p = save_find(&d->save, part->part);
        if (p < 0)
            continue; /* a save without the part: no tables for it */
        const unsigned char *data = save_read(&d->save, p, err, err_size);
        if (!data)
            return 0;
        section_list list;
        char why[512];
        if (sections_read(part, data, d->save.parts[p].size, &list, why, sizeof why)) {
            /* A part of another layout (a save from a game before 3.9.68, say): the save opens without its tables,
             * and --tables says why. */
            if (!d->section_note[0])
                snprintf(d->section_note, sizeof d->section_note, "%s", why);
            continue;
        }
        for (int k = 0; k < part->section_count; k++) {
            const schema_section *x = &part->sections[k];
            int subs = x->kind == SECTION_GROUP ? x->child_count : 1;
            for (int m = 0; m < subs; m++) {
                const schema_section *y = x->kind == SECTION_GROUP ? &x->children[m] : x;
                if (y->kind != SECTION_RECORDS)
                    continue;
                char path[256], name[512];
                if (x->kind == SECTION_GROUP)
                    snprintf(path, sizeof path, "%s/%s", x->name, y->name);
                else
                    snprintf(path, sizeof path, "%s", y->name);
                snprintf(name, sizeof name, "%s/%s", part->part, path);
                const schema_record *rec;
                long count;
                unsigned char *rows;
                if (sections_records(part, &list, data, path, &rec, &count, &rows)) {
                    sections_free(&list);
                    snprintf(err, err_size, "Out of memory.");
                    return 0;
                }
                int e = d->extra_count++;
                schema_table *st = &d->extra_tables[e];
                st->name = malloc(strlen(name) + 1);
                if (!st->name) {
                    free(rows);
                    sections_free(&list);
                    snprintf(err, err_size, "Out of memory.");
                    return 0;
                }
                memcpy(st->name, name, strlen(name) + 1);
                dataset_table *t = &d->tables[d->table_count++];
                t->table = st;
                t->rows = count;
                t->loaded = 1;
                t->owns_data = 1;
                schema_record *ext = &d->extra_records[e];
                if (contract_record(rec, ext)) {
                    unsigned char *wide = malloc((size_t)(count ? count : 1) * (size_t)ext->size);
                    if (!wide) {
                        free(rows);
                        sections_free(&list);
                        snprintf(err, err_size, "Out of memory.");
                        return 0;
                    }
                    for (long r = 0; r < count; r++)
                        contract_adds(rec, ext, rows + (size_t)r * (size_t)rec->size, wide + (size_t)r * (size_t)ext->size);
                    free(rows);
                    rows = wide;
                    rec = ext;
                }
                st->save_record = rec;
                t->record = rec;
                t->data = rows;
                if (rec == ext && !add_contract_links(d, d->table_count - 1, err, err_size)) {
                    sections_free(&list);
                    return 0;
                }
            }
        }
        sections_free(&list);
    }
    return 1;
}

/* The schema mark of a save (save.schema_mark of the schema file, from game release 0.8.4): the schema version of the
 * game that wrote the save. A save with a version this app does not read, or with another version than the schema
 * file, is refused. A save with no mark comes from 0.8.3 or earlier and is read with the schema file given. */
static int check_mark(dataset *d, const schema *s, char *err, size_t err_size) {
    if (!s->mark_part)
        return 1;
    int p = save_find(&d->save, s->mark_part);
    if (p < 0 || d->save.parts[p].merged_in >= 0)
        return 1;
    const unsigned char *data = save_read(&d->save, p, err, err_size);
    if (!data)
        return 0;
    size_t size = d->save.parts[p].size;
    const schema_field *f = s->mark_field;
    uint32_t length = size >= 8 ? (uint32_t)s32_at(data + 4) : 0;
    if (size < 8 || length > size || (size_t)f->offset + 4 > length) {
        snprintf(err, err_size, "The schema mark of this save (the part %s) is broken, so the app cannot tell "
                 "which schema version wrote the save.", s->mark_part);
        return 0;
    }
    uint32_t version = (uint32_t)s32_at(data + f->offset);
    char release[64] = "";
    const schema_field *g = schema_find_field(&s->mark_record, "game_release");
    if (g && g->type == FIELD_TEXT && (size_t)g->offset + (size_t)g->size <= length)
        text_to_utf8(data + g->offset, (size_t)g->size, release, sizeof release, 1);
    char from[96] = "the game";
    if (release[0])
        snprintf(from, sizeof from, "game release %s", release);
    if (version > SCHEMA_VERSION_KNOWN) {
        snprintf(err, err_size, "This save comes from %s, which writes schema version %u. This Bosman Editor reads "
                 "schema version %d. Get a later Bosman Editor from %s", from, (unsigned)version,
                 SCHEMA_VERSION_KNOWN, BOSMAN_RELEASES_URL);
        return 0;
    }
    if (version != (uint32_t)s->version) {
        snprintf(err, err_size, "This save comes from %s, which writes schema version %u, but the schema file is "
                 "version %d. Open the save with the schema.json of the game release that wrote it.", from,
                 (unsigned)version, s->version);
        return 0;
    }
    return 1;
}

int dataset_open_save(dataset *d, const schema *s, const char *path, char *err, size_t err_size) {
    memset(d, 0, sizeof *d);
    d->is_save = 1;
    if (save_open(path, s, &d->save, err, err_size))
        return 1;
    if (!alloc_tables(d, s, err, err_size) || !check_mark(d, s, err, err_size))
        goto fail;
    for (int i = 0; i < s->table_count; i++) {
        dataset_table *t = &d->tables[i];
        if (!t->table->save_record)
            continue;
        t->record = t->table->save_record;
        t->part_rows = calloc((size_t)t->table->part_count, sizeof *t->part_rows);
        if (!t->part_rows) {
            snprintf(err, err_size, "Out of memory.");
            goto fail;
        }
        for (int k = 0; k < t->table->part_count; k++) {
            const char *part = t->table->parts[k];
            int p = save_find(&d->save, part);
            if (p < 0) {
                /* A part that a later game release added at the end of the list: this save holds the rows of the
                 * parts before it. A part after it in the save means the save does not fit the schema. */
                for (int m = k + 1; m < t->table->part_count; m++)
                    if (save_find(&d->save, t->table->parts[m]) >= 0) {
                        snprintf(err, err_size,
                                 "This save has the part %s but not %s, which comes before it in the table %s of "
                                 "schema version %d. Open the save with the schema.json of the game release that "
                                 "wrote it.", t->table->parts[m], part, t->table->name, s->version);
                        goto fail;
                    }
                t->missing_part = part;
                break;
            }
            uint32_t size = d->save.parts[p].size;
            if (size % (uint32_t)t->record->size) {
                snprintf(err, err_size,
                         "The part %s of this save holds %u bytes, which is not a whole number of %d-byte %s "
                         "records. Open the save with the schema.json of the game release that wrote it.",
                         part, (unsigned)size, t->record->size, t->table->name);
                goto fail;
            }
            t->part_rows[k] = (long)(size / (uint32_t)t->record->size);
            t->rows += t->part_rows[k];
            t->present_parts = k + 1;
        }
    }
    if (!add_section_tables(d, err, err_size))
        goto fail;
    return 0;
fail:
    dataset_close(d);
    return 1;
}

typedef struct {
    char *name;
    unsigned char *data;
    size_t size;
} db_file;

typedef struct {
    int table_id, count, offset, format;
    char file[256];
} db_entry;

int dataset_open_database(dataset *d, const schema *s, const char *folder, char *err, size_t err_size) {
    memset(d, 0, sizeof *d);
    if (!alloc_tables(d, s, err, err_size))
        return 1;
    db_file *files = NULL;
    int file_count = 0;
    db_entry *entries = NULL;
    int result = 1;
    char *index_path = find_in_folder(folder, s->index_file);
    size_t index_size = 0;
    char why[256] = "";
    unsigned char *index = index_path ? read_file(index_path, &index_size, why, sizeof why) : NULL;
    if (!index) {
        if (index_path)
            snprintf(err, err_size, "The %s of %s cannot be read: %s.", s->index_file, folder, why);
        else
            snprintf(err, err_size, "The folder %s has no %s, so it is not a database folder.", folder,
                     s->index_file);
        goto done;
    }
    size_t need = (size_t)s->index_header.size + (size_t)s->index_entries * (size_t)s->index_entry.size;
    if (index_size < need) {
        snprintf(err, err_size, "The %s of %s is broken: %zu bytes, the schema needs %zu.", s->index_file, folder,
                 index_size, need);
        goto done;
    }
    const schema_field *ffile = schema_find_field(&s->index_entry, "file");
    const schema_field *fid = schema_find_field(&s->index_entry, "table_id");
    const schema_field *fcount = schema_find_field(&s->index_entry, "count");
    const schema_field *foff = schema_find_field(&s->index_entry, "offset");
    const schema_field *ffmt = schema_find_field(&s->index_entry, "format");
    const schema_field *freserve = schema_find_field(&s->index_header, "reserve_nation_comps");
    int reserve = freserve && freserve->size == 4 ? s32_at(index + freserve->offset) : 0;
    entries = calloc(s->index_entries ? (size_t)s->index_entries : 1, sizeof *entries);
    if (!entries) {
        snprintf(err, err_size, "Out of memory.");
        goto done;
    }
    for (int k = 0; k < s->index_entries; k++) {
        const unsigned char *e = index + s->index_header.size + (size_t)k * s->index_entry.size;
        db_entry *x = &entries[k];
        size_t n = (size_t)ffile->size < sizeof x->file - 1 ? (size_t)ffile->size : sizeof x->file - 1;
        memcpy(x->file, e + ffile->offset, n);
        x->file[n] = 0;
        x->table_id = s32_at(e + fid->offset);
        x->count = s32_at(e + fcount->offset);
        x->offset = s32_at(e + foff->offset);
        x->format = s32_at(e + ffmt->offset);
        if (x->count <= 0)
            continue;
        const schema_table_id *tid = schema_find_table_id(s, x->table_id);
        if (!tid) {
            snprintf(err, err_size,
                     "This database has records of table id %d (%s), which schema version %d does not describe. "
                     "Open it with the schema.json of the game release it belongs to.",
                     x->table_id, x->file, s->version);
            goto done;
        }
        int ok = 0;
        for (int f = 0; f < tid->format_count; f++)
            ok |= tid->formats[f] == x->format;
        if (!ok) {
            snprintf(err, err_size, "This database holds %s in format %d, which schema version %d does not describe.",
                     x->file, x->format, s->version);
            goto done;
        }
        for (int j = 0; j < k; j++)
            if (entries[j].count > 0 && entries[j].table_id == x->table_id) {
                snprintf(err, err_size, "The %s of %s lists table id %d twice.", s->index_file, folder, x->table_id);
                goto done;
            }
    }
    /* The rows of each table: the records of its table ids in the schema's order. */
    for (int i = 0; i < s->table_count; i++) {
        dataset_table *t = &d->tables[i];
        if (!t->table->database_record)
            continue;
        t->record = t->table->database_record;
        size_t rsize = (size_t)t->record->size;
        long rows = 0;
        unsigned char *data = NULL;
        for (int k = 0; k < t->table->database_id_count; k++) {
            int id = t->table->database_ids[k];
            const db_entry *x = NULL;
            for (int j = 0; j < s->index_entries; j++)
                if (entries[j].count > 0 && entries[j].table_id == id)
                    x = &entries[j];
            if (!x)
                continue;
            const schema_table_id *tid = schema_find_table_id(s, id);
            if (tid->record != t->record) {
                snprintf(err, err_size, "Table id %d has another record layout than its table %s.", id,
                         t->table->name);
                free(data);
                goto done;
            }
            long count = x->count;
            if (id == 16 && reserve > 0) /* the reserve rows of the nation comps follow their records (index header) */
                count += reserve;
            db_file *file = NULL;
            for (int j = 0; j < file_count; j++)
                if (strcmp(files[j].name, x->file) == 0)
                    file = &files[j];
            if (!file) {
                char *p = find_in_folder(folder, x->file);
                if (!p) {
                    snprintf(err, err_size, "The database file %s that %s lists is not in %s.", x->file,
                             s->index_file, folder);
                    free(data);
                    goto done;
                }
                db_file *grown_files = realloc(files, (size_t)(file_count + 1) * sizeof *files);
                if (!grown_files) {
                    snprintf(err, err_size, "Out of memory.");
                    free(p);
                    free(data);
                    goto done;
                }
                files = grown_files;
                file = &files[file_count];
                memset(file, 0, sizeof *file);
                file->data = read_file(p, &file->size, why, sizeof why);
                free(p);
                file->name = malloc(strlen(x->file) + 1);
                if (file->name)
                    strcpy(file->name, x->file);
                file_count++;
                if (!file->data || !file->name) {
                    snprintf(err, err_size, "The database file %s cannot be read: %s.", x->file,
                             file->data ? "out of memory" : why);
                    free(data);
                    goto done;
                }
            }
            if (x->offset < 0 || (size_t)x->offset > file->size ||
                (file->size - (size_t)x->offset) / rsize < (size_t)count) {
                snprintf(err, err_size,
                         "The database file %s is too short: %ld records of %zu bytes from byte %d need more than its "
                         "%zu bytes.",
                         x->file, count, rsize, x->offset, file->size);
                free(data);
                goto done;
            }
            unsigned char *grown = realloc(data, (size_t)(rows + count) * rsize + 1);
            if (!grown) {
                snprintf(err, err_size, "Out of memory.");
                free(data);
                goto done;
            }
            data = grown;
            memcpy(data + (size_t)rows * rsize, file->data + x->offset, (size_t)count * rsize);
            struct dataset_span *spans = realloc(t->spans, (size_t)(t->span_count + 1) * sizeof *spans);
            if (!spans) {
                snprintf(err, err_size, "Out of memory.");
                free(data);
                goto done;
            }
            t->spans = spans;
            struct dataset_span *sp = &spans[t->span_count++];
            sp->table_id = id;
            snprintf(sp->file, sizeof sp->file, "%s", x->file);
            sp->offset = x->offset;
            sp->first_row = rows;
            sp->rows = count;
            sp->read_rows = count;
            rows += count;
        }
        t->rows = rows;
        t->data = data;
        t->owns_data = 1;
        t->loaded = 1;
    }
    result = 0;
done:
    for (int j = 0; j < file_count; j++) {
        free(files[j].name);
        free(files[j].data);
    }
    free(files);
    free(entries);
    free(index);
    free(index_path);
    if (result)
        dataset_close(d);
    return result;
}

long dataset_insert_rows(dataset *d, int table, int k, long count) {
    dataset_table *t = &d->tables[table];
    if (!t->record || k < 0 || k >= t->span_count || count <= 0)
        return -1;
    size_t size = (size_t)t->record->size;
    long at = t->spans[k].first_row + t->spans[k].rows;
    /* Data the table does not own (a part of a save read in place) is copied, never grown in place. */
    unsigned char *grown = t->owns_data ? realloc(t->data, (size_t)(t->rows + count) * size + 1)
                                        : malloc((size_t)(t->rows + count) * size + 1);
    if (!grown)
        return -1;
    if (!t->owns_data && t->rows > 0)
        memcpy(grown, t->data, (size_t)t->rows * size);
    t->owns_data = 1;
    memmove(grown + (size_t)(at + count) * size, grown + (size_t)at * size, (size_t)(t->rows - at) * size);
    memset(grown + (size_t)at * size, 0, (size_t)count * size);
    t->data = grown;
    t->rows += count;
    t->spans[k].rows += count;
    for (int j = k + 1; j < t->span_count; j++)
        t->spans[j].first_row += count;
    return at;
}

void dataset_close(dataset *d) {
    if (d->tables)
        for (int i = 0; i < d->table_count; i++) {
            if (d->tables[i].owns_data)
                free(d->tables[i].data);
            free(d->tables[i].part_rows);
            free(d->tables[i].spans);
        }
    free(d->tables);
    for (int i = 0; i < d->extra_count; i++) {
        free(d->extra_tables[i].name);
        free(d->extra_records[i].fields); /* the names are the schema's or the app's own */
    }
    free(d->extra_tables);
    free(d->extra_records);
    for (int i = 0; i < d->virtual_count; i++)
        free(d->virtual_links[i].rows);
    if (d->is_save)
        save_close(&d->save);
    memset(d, 0, sizeof *d);
}

int dataset_find_table(const dataset *d, const char *name) {
    for (int i = 0; i < d->table_count; i++)
        if (strcmp(d->tables[i].table->name, name) == 0)
            return i;
    return -1;
}

const schema_field *dataset_virtual_field(const dataset *d, int table, const char *name) {
    for (int i = 0; i < d->virtual_count; i++)
        if (d->virtual_links[i].table == table && strcmp(d->virtual_links[i].field.name, name) == 0)
            return &d->virtual_links[i].field;
    return NULL;
}

int dataset_virtual_fields(const dataset *d, int table, const schema_field **out, int max) {
    int n = 0;
    for (int i = 0; i < d->virtual_count; i++)
        if (d->virtual_links[i].table == table) {
            if (n < max)
                out[n] = &d->virtual_links[i].field;
            n++;
        }
    return n;
}

int32_t dataset_link(const dataset *d, int table, long row, const unsigned char *record, const schema_field *f) {
    if (f->offset >= 0)
        return s32_at(record + f->offset);
    for (int i = 0; i < d->virtual_count; i++)
        if (&d->virtual_links[i].field == f)
            return d->virtual_links[i].table == table && row >= 0 && row < d->tables[table].rows
                       ? d->virtual_links[i].rows[row]
                       : -1;
    return -1;
}

/* Joins the decoded parts of a save table. */
static int load_save_table(dataset *d, dataset_table *t, char *err, size_t err_size) {
    size_t total = (size_t)t->rows * (size_t)t->record->size;
    if (t->present_parts == 0) {
        t->data = NULL;
    } else if (t->present_parts == 1) {
        const unsigned char *p = save_read(&d->save, save_find(&d->save, t->table->parts[0]), err, err_size);
        if (!p)
            return 0;
        t->data = (unsigned char *)p;
    } else {
        unsigned char *data = malloc(total ? total : 1);
        if (!data) {
            snprintf(err, err_size, "Out of memory.");
            return 0;
        }
        size_t at = 0;
        for (int k = 0; k < t->present_parts; k++) {
            int idx = save_find(&d->save, t->table->parts[k]);
            const unsigned char *p = save_read(&d->save, idx, err, err_size);
            if (!p) {
                free(data);
                return 0;
            }
            memcpy(data + at, p, d->save.parts[idx].size);
            at += d->save.parts[idx].size;
        }
        t->data = data;
        t->owns_data = 1;
    }
    t->loaded = 1;
    return 1;
}

const unsigned char *dataset_row(dataset *d, int table, long row, char *err, size_t err_size) {
    dataset_table *t = &d->tables[table];
    if (!t->record) {
        snprintf(err, err_size, "The table %s has no records in a %s.", t->table->name,
                 d->is_save ? "save" : "database");
        return NULL;
    }
    if (row < 0 || row >= t->rows) {
        if (t->missing_part)
            snprintf(err, err_size, "The table %s has %ld rows in this save, so it has no row %ld. The save has no "
                     "part %s: a game release before the schema's wrote it.", t->table->name, t->rows, row,
                     t->missing_part);
        else
            snprintf(err, err_size, "The table %s has %ld rows, so it has no row %ld.", t->table->name, t->rows,
                     row);
        return NULL;
    }
    if (!t->loaded && !load_save_table(d, t, err, err_size))
        return NULL;
    return t->data + (size_t)row * (size_t)t->record->size;
}

static void text_label(const schema_field *f, const unsigned char *rec, char *out, size_t out_size) {
    text_to_utf8(rec + f->offset, (size_t)f->size, out, out_size, 1);
}

void dataset_label(dataset *d, int table, long row, char *out, size_t out_size) {
    char err[64];
    out[0] = 0;
    const unsigned char *rec = dataset_row(d, table, row, err, sizeof err);
    if (!rec)
        return;
    const schema_record *r = d->tables[table].record;
    const schema_field *name = schema_find_field(r, "name");
    if (name && name->type == FIELD_TEXT) {
        text_label(name, rec, out, out_size);
        return;
    }
    /* A record with no name: the names it links to (a person's first, second and common name). */
    char common[128] = "";
    for (int i = 0; i < r->field_count; i++) {
        const schema_field *f = &r->fields[i];
        size_t n = strlen(f->name);
        if (f->type != FIELD_LINK || f->count != 1 || n < 5 || strcmp(f->name + n - 5, "_name") != 0)
            continue;
        int target = dataset_find_table(d, f->target);
        int32_t v = s32_at(rec + f->offset);
        if (target < 0 || v < 0 || v >= d->tables[target].rows)
            continue;
        const unsigned char *trec = dataset_row(d, target, v, err, sizeof err);
        const schema_field *tn = trec ? schema_find_field(d->tables[target].record, "name") : NULL;
        if (!tn || tn->type != FIELD_TEXT)
            continue;
        char part[128];
        text_label(tn, trec, part, sizeof part);
        if (!part[0])
            continue;
        if (strcmp(f->name, "common_name") == 0) {
            snprintf(common, sizeof common, "%s", part);
            continue;
        }
        size_t used = strlen(out);
        snprintf(out + used, out_size - used, "%s%s", used ? " " : "", part);
    }
    if (common[0])
        snprintf(out, out_size, "%s", common);
}

int dataset_has_names(const dataset *d, int table) {
    const schema_record *r = d->tables[table].record;
    if (!r)
        return 0;
    const schema_field *name = schema_find_field(r, "name");
    if (name && name->type == FIELD_TEXT)
        return 1;
    for (int i = 0; i < r->field_count; i++) {
        size_t n = strlen(r->fields[i].name);
        if (r->fields[i].type == FIELD_LINK && r->fields[i].count == 1 && n >= 5 &&
            strcmp(r->fields[i].name + n - 5, "_name") == 0)
            return 1;
    }
    return 0;
}

int dataset_field_is_old(dataset *d, int table, const unsigned char *rec, const schema_field *f) {
    const dataset_table *t = &d->tables[table];
    const schema_old_bytes *o = t->table->save_old_bytes;
    if (!d->is_save || !o || t->record != t->table->save_record)
        return 0;
    for (int i = 0; i < o->field_count; i++)
        if (o->fields[i] == f)
            return 0;
    int target = dataset_find_table(d, o->link->target);
    if (target < 0 || !d->tables[target].part_rows || o->target_part >= d->tables[target].present_parts)
        return 0;
    long first = 0;
    for (int k = 0; k < o->target_part; k++)
        first += d->tables[target].part_rows[k];
    long v = s32_at(rec + o->link->offset);
    return v >= first && v < first + d->tables[target].part_rows[o->target_part];
}
