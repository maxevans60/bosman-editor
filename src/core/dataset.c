/* A save or a database as tables of records.
 * Copyright (C) 2026 Bosman Editor authors. GPL v3 or later (LICENSE). */
#include "dataset.h"

#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "files.h"
#include "text.h"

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
    return 1;
}

int dataset_open_save(dataset *d, const schema *s, const char *path, char *err, size_t err_size) {
    memset(d, 0, sizeof *d);
    d->is_save = 1;
    if (save_open(path, s, &d->save, err, err_size))
        return 1;
    if (!alloc_tables(d, s, err, err_size))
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

void dataset_close(dataset *d) {
    if (d->tables)
        for (int i = 0; i < d->schema->table_count; i++)
            if (d->tables[i].owns_data)
                free(d->tables[i].data);
    if (d->tables)
        for (int i = 0; i < d->schema->table_count; i++)
            free(d->tables[i].part_rows);
    free(d->tables);
    if (d->is_save)
        save_close(&d->save);
    memset(d, 0, sizeof *d);
}

int dataset_find_table(const dataset *d, const char *name) {
    for (int i = 0; i < d->schema->table_count; i++)
        if (strcmp(d->schema->tables[i].name, name) == 0)
            return i;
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
