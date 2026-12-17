/* Reads the schema file. Every check here protects the readers from a layout that points outside a record.
 * Copyright (C) 2026 Bosman Editor authors. GPL v3 or later (LICENSE). */
#include "schema.h"

#include <errno.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "files.h"
#include "json.h"
#include "sha256.h"
#include "squash.h"
#include "version.h"

#define MAX_FILE (64u << 20) /* a schema file is about 30 KB */
#define GAME_APPIMAGE_SCHEMA "usr/share/game/schema.json"

/* The schema.json of game release BOSMAN_BUILTIN_GAME_RELEASE, byte for byte (src/core/builtin, built in by
 * cmake/embed.cmake). */
extern const unsigned char builtin_schema[];
extern const unsigned int builtin_schema_size;

typedef struct {
    char *err;
    size_t err_size;
    const char *path;
    int failed;
} ctx;

static void bad(ctx *c, const char *fmt, ...) {
    if (c->failed)
        return;
    c->failed = 1;
    char what[512];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(what, sizeof what, fmt, ap);
    va_end(ap);
    snprintf(c->err, c->err_size, "The schema file %s cannot be read: %s.", c->path, what);
}

static char *str_copy(const char *s) {
    if (!s)
        return NULL;
    size_t n = strlen(s) + 1;
    char *d = malloc(n);
    if (d)
        memcpy(d, s, n);
    return d;
}

static const struct {
    const char *name;
    field_type type;
    int size;
} TYPES[] = {
    {"s8", FIELD_S8, 1},     {"u8", FIELD_U8, 1},     {"s16", FIELD_S16, 2},   {"u16", FIELD_U16, 2},
    {"s32", FIELD_S32, 4},   {"u32", FIELD_U32, 4},   {"s64", FIELD_S64, 8},   {"f32", FIELD_F32, 4},
    {"f64", FIELD_F64, 8},   {"text", FIELD_TEXT, 1},
    {"date", FIELD_DATE, 8}, {"link", FIELD_LINK, 4},
};

static int get_int(ctx *c, const json_value *obj, const char *key, const char *where, int *out) {
    if (!json_int(json_get(obj, key), out)) {
        bad(c, "%s has no whole number \"%s\"", where, key);
        return 0;
    }
    return 1;
}

static void free_record(schema_record *r) {
    for (int i = 0; i < r->field_count; i++) {
        free(r->fields[i].name);
        free(r->fields[i].type_name);
        free(r->fields[i].target);
    }
    free(r->fields);
    free(r->name);
    memset(r, 0, sizeof *r);
}

/* A layout: {"size": n, "fields": [...]}. Each field must lie inside the record. */
static int parse_record(ctx *c, const char *name, const json_value *j, schema_record *r) {
    r->name = str_copy(name);
    if (!j || j->kind != JSON_OBJECT) {
        bad(c, "record %s is not an object", name);
        return 0;
    }
    if (!get_int(c, j, "size", name, &r->size))
        return 0;
    if (r->size <= 0 || r->size > 1 << 20) {
        bad(c, "record %s has size %d", name, r->size);
        return 0;
    }
    const json_value *fields = json_get(j, "fields");
    if (!fields || fields->kind != JSON_ARRAY) {
        bad(c, "record %s has no field list", name);
        return 0;
    }
    r->fields = calloc(fields->count ? fields->count : 1, sizeof *r->fields);
    if (!r->fields) {
        bad(c, "out of memory");
        return 0;
    }
    for (size_t i = 0; i < fields->count; i++) {
        const json_value *f = &fields->items[i];
        schema_field *out = &r->fields[r->field_count++];
        const char *fname = json_string(json_get(f, "name"));
        const char *tname = json_string(json_get(f, "type"));
        if (!fname || !*fname || !tname) {
            bad(c, "field %zu of record %s has no name or type", i, name);
            return 0;
        }
        out->name = str_copy(fname);
        out->type_name = str_copy(tname);
        if (!get_int(c, f, "offset", fname, &out->offset) || !get_int(c, f, "size", fname, &out->size))
            return 0;
        out->count = 1;
        if (json_get(f, "count") && !get_int(c, f, "count", fname, &out->count))
            return 0;
        if (out->offset < 0 || out->size <= 0 || out->offset > r->size - out->size || out->count <= 0 ||
            out->count > out->size) {
            bad(c, "field %s of record %s lies outside the record", fname, name);
            return 0;
        }
        out->type = FIELD_OTHER;
        for (size_t t = 0; t < sizeof TYPES / sizeof TYPES[0]; t++) {
            if (strcmp(tname, TYPES[t].name) == 0) {
                out->type = TYPES[t].type;
                long long need = out->type == FIELD_TEXT ? out->size : (long long)TYPES[t].size * out->count;
                if (out->size != need || (out->type == FIELD_TEXT && out->count != 1)) {
                    bad(c, "field %s of record %s: size %d does not fit %d of type %s", fname, name, out->size,
                        out->count, tname);
                    return 0;
                }
            }
        }
        if (out->type == FIELD_LINK) {
            const char *target = json_string(json_get(f, "target"));
            if (!target) {
                bad(c, "link field %s of record %s has no target", fname, name);
                return 0;
            }
            out->target = str_copy(target);
        }
    }
    return 1;
}

static int parse_int_list(ctx *c, const json_value *j, const char *where, int **out, int *count) {
    if (!j || j->kind != JSON_ARRAY) {
        bad(c, "%s is not a list", where);
        return 0;
    }
    *out = calloc(j->count ? j->count : 1, sizeof **out);
    if (!*out) {
        bad(c, "out of memory");
        return 0;
    }
    for (size_t i = 0; i < j->count; i++) {
        if (!json_int(&j->items[i], &(*out)[i])) {
            bad(c, "%s holds a value that is not a whole number", where);
            return 0;
        }
    }
    *count = (int)j->count;
    return 1;
}

static int is_integer(const schema_field *f) {
    return f && f->count == 1 && f->type >= FIELD_S8 && f->type <= FIELD_S64;
}

static int parse_ratings(ctx *c, schema_table *t, const json_value *j) {
    const schema_record *r = t->save_record;
    if (j->kind != JSON_OBJECT) {
        bad(c, "the ratings of table %s are not an object", t->name);
        return 0;
    }
    const char *type = json_string(json_get(j, "type"));
    if (!type || strcmp(type, "s8") != 0) {
        bad(c, "the ratings of table %s have a raw type other than s8", t->name);
        return 0;
    }
    schema_ratings *q = calloc(1, sizeof *q);
    if (!q) {
        bad(c, "out of memory");
        return 0;
    }
    t->save_ratings = q;
    const char *ability = json_string(json_get(j, "ability")), *when = json_string(json_get(j, "when_field"));
    q->ability = ability ? schema_find_field(r, ability) : NULL;
    q->when_field = when ? schema_find_field(r, when) : NULL;
    if (!is_integer(q->ability) || !is_integer(q->when_field)) {
        bad(c, "the ratings of table %s name no whole-number ability or when_field of record %s", t->name, r->name);
        return 0;
    }
    static const char *const KEYS[] = {"base", "scale", "raw_factor", "square", "times", "add", "min", "max",
                                       "scaled_ability"};
    double *vals[] = {&q->base, &q->scale, &q->raw_factor, &q->square, &q->times, &q->add, &q->min, &q->max,
                      &q->scaled_ability};
    for (size_t k = 0; k < sizeof KEYS / sizeof *KEYS; k++) {
        const json_value *v = json_get(j, KEYS[k]);
        if (!v || v->kind != JSON_NUMBER) {
            bad(c, "the ratings of table %s have no number \"%s\"", t->name, KEYS[k]);
            return 0;
        }
        *vals[k] = v->number;
    }
    if (!(q->min <= q->max)) {
        bad(c, "the ratings of table %s have a min above the max", t->name);
        return 0;
    }
    const json_value *fields = json_get(j, "fields");
    if (!fields || fields->kind != JSON_ARRAY) {
        bad(c, "the ratings of table %s have no fields", t->name);
        return 0;
    }
    q->fields = calloc(fields->count ? fields->count : 1, sizeof *q->fields);
    if (!q->fields) {
        bad(c, "out of memory");
        return 0;
    }
    for (size_t k = 0; k < fields->count; k++) {
        const json_value *e = &fields->items[k];
        const char *name = json_string(json_get(e, "name"));
        schema_rating_field *rf = &q->fields[q->field_count++];
        rf->field = name ? schema_find_field(r, name) : NULL;
        if (!rf->field || rf->field->size != 1 || rf->field->count != 1) {
            bad(c, "a rating of table %s names no 1-byte field of record %s", t->name, r->name);
            return 0;
        }
        const json_value *sw = json_get(e, "scaled_when");
        if (!sw || sw->kind == JSON_NULL)
            continue;
        const json_value *eq = json_get(sw, "equals"), *below = json_get(sw, "below");
        if (sw->kind != JSON_OBJECT || (eq != NULL) == (below != NULL) ||
            (eq ? eq : below)->kind != JSON_NUMBER) {
            bad(c, "the rating of %s in table %s has a scaled_when this app does not know", name, t->name);
            return 0;
        }
        rf->scaled_when = eq ? RATING_EQUALS : RATING_BELOW;
        rf->scaled_value = (eq ? eq : below)->number;
    }
    return 1;
}

static int parse_old_bytes(ctx *c, schema *s, schema_table *t, const json_value *j) {
    const schema_record *r = t->save_record;
    const char *link = json_string(json_get(j, "link")), *part = json_string(json_get(j, "target_part"));
    const json_value *set = json_get(j, "fields_set");
    const schema_field *lf = link ? schema_find_field(r, link) : NULL;
    const schema_table *target = lf && lf->type == FIELD_LINK && lf->count == 1 ? schema_find_table(s, lf->target)
                                                                                 : NULL;
    int part_index = -1;
    for (int k = 0; target && part && k < target->part_count; k++)
        if (strcmp(target->parts[k], part) == 0)
            part_index = k;
    if (j->kind != JSON_OBJECT || part_index < 0 || !set || set->kind != JSON_ARRAY) {
        bad(c, "the old_bytes of table %s do not name a link, a part of its target and the fields set", t->name);
        return 0;
    }
    schema_old_bytes *o = calloc(1, sizeof *o);
    if (!o || !(o->fields = calloc(set->count ? set->count : 1, sizeof *o->fields))) {
        free(o);
        bad(c, "out of memory");
        return 0;
    }
    t->save_old_bytes = o;
    o->link = lf;
    o->target_part = part_index;
    for (size_t k = 0; k < set->count; k++) {
        const char *name = json_string(&set->items[k]);
        const schema_field *f = name ? schema_find_field(r, name) : NULL;
        if (!f) {
            bad(c, "the old_bytes of table %s name a field that record %s does not have", t->name, r->name);
            return 0;
        }
        o->fields[o->field_count++] = f;
    }
    return 1;
}

/* named_records: for each table, a list of named records, the last one the newest. A list the app cannot use (no such
 * record, another size) leaves the table without one: the record of the table still reads every byte. */
static void parse_named(schema *s, const json_value *named) {
    if (!named || named->kind != JSON_OBJECT)
        return;
    for (size_t i = 0; i < named->count; i++) {
        const json_value *list = &named->items[i];
        schema_table *t = (schema_table *)schema_find_table(s, named->keys[i]);
        if (!t || !t->database_record || list->kind != JSON_ARRAY || list->count == 0)
            continue;
        const char *name = json_string(&list->items[list->count - 1]);
        const schema_record *r = name ? schema_find_record(s, name) : NULL;
        if (r && r->size == t->database_record->size)
            t->named_record = r;
    }
}

/* needed_names: reasons and, for each table, its entries. A part the app cannot read sets needed_bad, so that a delete
 * is refused rather than made without the list. */
static void parse_needed(schema *s, const json_value *needed) {
    if (!needed)
        return;
    s->has_needed = 1;
    const json_value *reasons = json_get(needed, "reasons"), *tables = json_get(needed, "tables");
    if (needed->kind != JSON_OBJECT || !reasons || reasons->kind != JSON_OBJECT || !tables ||
        tables->kind != JSON_OBJECT) {
        s->needed_bad = 1;
        return;
    }
    s->reason_codes = calloc(reasons->count + 1, sizeof *s->reason_codes);
    s->reason_texts = calloc(reasons->count + 1, sizeof *s->reason_texts);
    s->needed_tables = calloc(tables->count + 1, sizeof *s->needed_tables);
    if (!s->reason_codes || !s->reason_texts || !s->needed_tables) {
        s->needed_bad = 1;
        return;
    }
    for (size_t i = 0; i < reasons->count; i++) {
        const char *text = json_string(&reasons->items[i]);
        if (!text) {
            s->needed_bad = 1;
            continue;
        }
        s->reason_codes[s->reason_count] = str_copy(reasons->keys[i]);
        s->reason_texts[s->reason_count] = str_copy(text);
        if (!s->reason_codes[s->reason_count] || !s->reason_texts[s->reason_count]) {
            s->needed_bad = 1;
            continue;
        }
        s->reason_count++;
    }
    for (size_t i = 0; i < tables->count; i++) {
        const json_value *list = &tables->items[i];
        schema_needed_table *nt = &s->needed_tables[s->needed_table_count];
        nt->table = schema_find_table(s, tables->keys[i]);
        if (!nt->table || list->kind != JSON_ARRAY) {
            s->needed_bad |= !nt->table ? 0 : 1; /* a table this app does not know is not one it changes */
            continue;
        }
        s->needed_table_count++;
        nt->entries = calloc(list->count + 1, sizeof *nt->entries);
        if (!nt->entries) {
            s->needed_bad = 1;
            continue;
        }
        for (size_t k = 0; k < list->count; k++) {
            const json_value *e = &list->items[k];
            const json_value *names = json_get(e, "names"), *why = json_get(e, "why");
            if (e->kind != JSON_OBJECT || !names || names->kind != JSON_ARRAY || names->count == 0 || !why ||
                why->kind != JSON_ARRAY) {
                s->needed_bad = 1;
                continue;
            }
            schema_needed *n = &nt->entries[nt->count++];
            n->key = str_copy(json_string(json_get(e, "key")));
            n->names = calloc(names->count, sizeof *n->names);
            n->why = calloc(why->count + 1, sizeof *n->why);
            if (!n->names || !n->why) {
                s->needed_bad = 1;
                continue;
            }
            for (size_t j = 0; j < names->count; j++) {
                const char *h = json_string(&names->items[j]);
                if (!h || strlen(h) != 16 || strspn(h, "0123456789abcdef") != 16) {
                    s->needed_bad = 1;
                    continue;
                }
                memcpy(n->names[n->name_count++], h, 17);
            }
            for (size_t j = 0; j < why->count; j++) {
                const char *w = json_string(&why->items[j]);
                if (!w || !schema_needed_reason(s, w)) {
                    s->needed_bad = 1; /* a reason the app cannot quote */
                    continue;
                }
                n->why[n->why_count++] = str_copy(w);
            }
        }
    }
}

void schema_needed_hash(const unsigned char *name, size_t size, char out[17]) {
    unsigned char folded[256], digest[32];
    size_t n = 0;
    while (n < size && n < sizeof folded && name[n]) {
        folded[n] = name[n] >= 'A' && name[n] <= 'Z' ? (unsigned char)(name[n] + 32) : name[n];
        n++;
    }
    sha256(folded, n, digest);
    for (int i = 0; i < 8; i++)
        snprintf(out + 2 * i, 3, "%02x", digest[i]);
}

int schema_rows_ok(const schema *s, const char *action, char *err, size_t err_size) {
    if (s->has_needed)
        return 1;
    snprintf(err, err_size, "%s needs Bosman Edition %s or later, and the schema.json the app reads comes from an "
             "older game. An older game can stop with an error box after a club delete, and can keep old club names "
             "in other languages when clubs are both added and deleted. Update the game, then try again.", action,
             BOSMAN_ROWS_GAME_RELEASE);
    return 0;
}

const char *schema_needed_reason(const schema *s, const char *code) {
    for (int i = 0; i < s->reason_count; i++)
        if (strcmp(s->reason_codes[i], code) == 0)
            return s->reason_texts[i];
    return NULL;
}

static int parse_tables(ctx *c, schema *s, const json_value *tables) {
    if (!tables || tables->kind != JSON_OBJECT) {
        bad(c, "it has no tables");
        return 0;
    }
    s->tables = calloc(tables->count ? tables->count : 1, sizeof *s->tables);
    if (!s->tables) {
        bad(c, "out of memory");
        return 0;
    }
    for (size_t i = 0; i < tables->count; i++) {
        schema_table *t = &s->tables[s->table_count++];
        const json_value *j = &tables->items[i];
        t->name = str_copy(tables->keys[i]);
        const json_value *db = json_get(j, "database"), *sv = json_get(j, "save");
        if (db && db->kind == JSON_OBJECT) {
            const char *rec = json_string(json_get(db, "record"));
            t->database_record = rec ? schema_find_record(s, rec) : NULL;
            if (!t->database_record) {
                bad(c, "table %s names no known database record", t->name);
                return 0;
            }
            if (!parse_int_list(c, json_get(db, "table_ids"), t->name, &t->database_ids, &t->database_id_count))
                return 0;
        }
        if (sv && sv->kind == JSON_OBJECT) {
            const char *rec = json_string(json_get(sv, "record"));
            t->save_record = rec ? schema_find_record(s, rec) : NULL;
            if (!t->save_record) {
                bad(c, "table %s names no known save record", t->name);
                return 0;
            }
            const json_value *parts = json_get(sv, "parts");
            if (!parts || parts->kind != JSON_ARRAY || parts->count == 0) {
                bad(c, "table %s has no save parts", t->name);
                return 0;
            }
            t->parts = calloc(parts->count, sizeof *t->parts);
            if (!t->parts) {
                bad(c, "out of memory");
                return 0;
            }
            for (size_t k = 0; k < parts->count; k++) {
                const char *p = json_string(&parts->items[k]);
                if (!p || !*p) {
                    bad(c, "table %s has a part with no name", t->name);
                    return 0;
                }
                t->parts[t->part_count++] = str_copy(p);
            }
            const json_value *ratings = json_get(sv, "ratings");
            if (ratings && ratings->kind != JSON_NULL && !parse_ratings(c, t, ratings))
                return 0;
        }
    }
    /* The old_bytes rules, once every table is known. */
    for (size_t i = 0; i < tables->count; i++) {
        const json_value *sv = json_get(&tables->items[i], "save");
        const json_value *ob = sv && sv->kind == JSON_OBJECT ? json_get(sv, "old_bytes") : NULL;
        if (ob && !parse_old_bytes(c, s, &s->tables[i], ob))
            return 0;
    }
    /* Each link must point to a table. */
    for (int r = 0; r < s->record_count; r++)
        for (int f = 0; f < s->records[r].field_count; f++) {
            const schema_field *fd = &s->records[r].fields[f];
            if (fd->type == FIELD_LINK && !schema_find_table(s, fd->target)) {
                bad(c, "link field %s of record %s points to %s, which is not a table", fd->name, s->records[r].name,
                    fd->target);
                return 0;
            }
        }
    return 1;
}

static int parse_database(ctx *c, schema *s, const json_value *db) {
    if (!db || db->kind != JSON_OBJECT) {
        bad(c, "it has no database part");
        return 0;
    }
    s->index_file = str_copy(json_string(json_get(db, "index_file")));
    if (!s->index_file) {
        bad(c, "the database part names no index file");
        return 0;
    }
    if (!parse_record(c, "index_header", json_get(db, "index_header"), &s->index_header) ||
        !parse_record(c, "index_entry", json_get(db, "index_entry"), &s->index_entry) ||
        !get_int(c, db, "index_entries", "the database part", &s->index_entries))
        return 0;
    if (s->index_entries < 0 || s->index_entries > 100000) {
        bad(c, "the database part has %d index entries", s->index_entries);
        return 0;
    }
    static const char *needed[] = {"file", "table_id", "count", "offset", "format"};
    for (size_t k = 0; k < sizeof needed / sizeof needed[0]; k++) {
        const schema_field *f = schema_find_field(&s->index_entry, needed[k]);
        if (!f || (k > 0 && f->type != FIELD_S32) || (k == 0 && f->type != FIELD_TEXT)) {
            bad(c, "the index entry has no field %s of the right type", needed[k]);
            return 0;
        }
    }
    const json_value *ids = json_get(db, "table_ids");
    if (!ids || ids->kind != JSON_ARRAY) {
        bad(c, "the database part has no table ids");
        return 0;
    }
    s->table_ids = calloc(ids->count ? ids->count : 1, sizeof *s->table_ids);
    if (!s->table_ids) {
        bad(c, "out of memory");
        return 0;
    }
    for (size_t i = 0; i < ids->count; i++) {
        schema_table_id *t = &s->table_ids[s->table_id_count++];
        const json_value *j = &ids->items[i];
        const char *table = json_string(json_get(j, "table")), *record = json_string(json_get(j, "record"));
        if (!get_int(c, j, "table_id", "a table id", &t->table_id))
            return 0;
        t->table = table ? schema_find_table(s, table) : NULL;
        t->record = record ? schema_find_record(s, record) : NULL;
        if (!t->table || !t->record) {
            bad(c, "table id %d names no known table or record", t->table_id);
            return 0;
        }
        if (!parse_int_list(c, json_get(j, "formats"), "the formats of a table id", &t->formats, &t->format_count))
            return 0;
    }
    return 1;
}

/* Sectioned save parts (save.sectioned_parts). A part whose sections this app cannot read is left out, so a later
 * schema that adds one does not stop the app reading the rest. */

static int count_type(const char *name, field_type *type, int *size) {
    static const struct {
        const char *name;
        field_type type;
        int size;
    } COUNTS[] = {{"u8", FIELD_U8, 1}, {"s8", FIELD_S8, 1}, {"u16", FIELD_U16, 2}, {"s16", FIELD_S16, 2},
                  {"u32", FIELD_U32, 4}, {"s32", FIELD_S32, 4}};
    for (size_t i = 0; name && i < sizeof COUNTS / sizeof COUNTS[0]; i++)
        if (strcmp(name, COUNTS[i].name) == 0) {
            *type = COUNTS[i].type;
            *size = COUNTS[i].size;
            return 1;
        }
    return 0;
}

static void free_sections(schema_section *list, int count) {
    for (int i = 0; i < count; i++) {
        free(list[i].name);
        free_sections(list[i].children, list[i].child_count);
    }
    free(list);
}

/* "section.field" of an earlier section of the same group that holds one record: its index and the field. */
static int sibling_field(const schema_section *list, int before, const char *path, int *section,
                         const schema_field **field) {
    const char *dot = path ? strchr(path, '.') : NULL;
    if (!dot)
        return 0;
    for (int i = 0; i < before; i++) {
        const schema_section *x = &list[i];
        if (x->kind != SECTION_RECORDS || x->has_count || x->count_field || x->rows != 1 ||
            strlen(x->name) != (size_t)(dot - path) || strncmp(x->name, path, (size_t)(dot - path)) != 0)
            continue;
        const schema_field *f = schema_find_field(x->record, dot + 1);
        if (!f || f->count != 1 || ((f->type < FIELD_S8 || f->type > FIELD_U32) && f->type != FIELD_LINK))
            return 0;
        *section = i;
        *field = f;
        return 1;
    }
    return 0;
}

static int parse_sections(const schema *s, const json_value *arr, schema_section **out, int *count, int depth) {
    *out = NULL;
    *count = 0;
    if (!arr || arr->kind != JSON_ARRAY || !arr->count || arr->count > 64 || depth > 2)
        return 0; /* sections.c keeps the one record of at most 64 sections a group */
    schema_section *list = calloc(arr->count, sizeof *list);
    if (!list)
        return 0;
    *out = list;
    for (size_t i = 0; i < arr->count; i++) {
        const json_value *j = &arr->items[i];
        schema_section *x = &list[(*count)++];
        x->count_section = x->if_section = -1;
        const char *name = json_string(json_get(j, "name"));
        if (!name || !*name)
            return 0;
        x->name = str_copy(name);
        const json_value *opt = json_get(j, "optional");
        x->optional = opt && opt->kind == JSON_BOOL && opt->number != 0;
        const char *value = json_string(json_get(j, "value")), *record = json_string(json_get(j, "record"));
        const json_value *group = json_get(j, "group");
        const char *cnt = json_string(json_get(j, "count")), *cfield = json_string(json_get(j, "count_field"));
        const json_value *rows = json_get(j, "rows");
        if ((value != NULL) + (record != NULL) + (group != NULL) != 1)
            return 0;
        if (value) {
            x->kind = SECTION_VALUE;
            if (!count_type(value, &x->value_type, &x->value_size) || cnt || cfield || rows)
                return 0;
        } else {
            x->kind = record ? SECTION_RECORDS : SECTION_GROUP;
            if ((cnt != NULL) + (cfield != NULL) + (rows != NULL) != 1)
                return 0;
            if (cnt) {
                if (!count_type(cnt, &x->value_type, &x->value_size))
                    return 0;
                x->has_count = 1;
            } else if (cfield) {
                if (!sibling_field(list, (int)i, cfield, &x->count_section, &x->count_field))
                    return 0;
            } else if (!json_int(rows, &x->rows) || x->rows < 0) {
                return 0;
            }
            if (record) {
                x->record = schema_find_record(s, record);
                if (!x->record)
                    return 0;
            } else if (!parse_sections(s, group, &x->children, &x->child_count, depth + 1)) {
                return 0;
            }
        }
        const char *iff = json_string(json_get(j, "if_field"));
        if (iff) {
            double least;
            const json_value *l = json_get(j, "if_at_least");
            if (!l || l->kind != JSON_NUMBER || !sibling_field(list, (int)i, iff, &x->if_section, &x->if_field))
                return 0;
            least = l->number;
            if (!(least >= -9.0e15 && least <= 9.0e15) || least != (double)(long long)least)
                return 0;
            x->if_at_least = (long long)least;
        }
    }
    return 1;
}

static int parse_sectioned(ctx *c, schema *s, const json_value *sp) {
    if (!sp)
        return 1; /* a schema with no sectioned parts */
    if (sp->kind != JSON_OBJECT) {
        bad(c, "save.sectioned_parts is not an object");
        return 0;
    }
    s->sectioned = calloc(sp->count ? sp->count : 1, sizeof *s->sectioned);
    if (!s->sectioned) {
        bad(c, "out of memory");
        return 0;
    }
    for (size_t i = 0; i < sp->count; i++) {
        schema_sectioned_part *p = &s->sectioned[s->sectioned_count];
        if (!parse_sections(s, json_get(&sp->items[i], "sections"), &p->sections, &p->section_count, 0)) {
            free_sections(p->sections, p->section_count);
            memset(p, 0, sizeof *p);
            continue;
        }
        p->part = str_copy(sp->keys[i]);
        s->sectioned_count++;
    }
    return 1;
}

/* The schema mark and the edited part (save.schema_mark, save.edited_part, save.own_parts; game release 0.8.4). A
 * schema without the keys (0.8.3) leaves the names NULL. Each part starts with a u32 part version and a u32 length. */
static int parse_own_part(ctx *c, const json_value *sv, const json_value *key, char **name, schema_record *r) {
    const char *part = json_string(json_get(key, "part"));
    const json_value *own = json_get(sv, "own_parts");
    if (!part || !*part || !own || own->kind != JSON_OBJECT) {
        bad(c, "the save part names an own part with no name or no own_parts");
        return 0;
    }
    char where[300];
    snprintf(where, sizeof where, "own_parts.%s", part);
    if (!parse_record(c, where, json_get(own, part), r))
        return 0;
    const schema_field *v = schema_find_field(r, "part_version"), *n = schema_find_field(r, "length");
    if (!v || v->offset != 0 || v->type != FIELD_U32 || !n || n->offset != 4 || n->type != FIELD_U32) {
        bad(c, "%s does not start with a u32 part_version and a u32 length", where);
        return 0;
    }
    *name = str_copy(part);
    return 1;
}

static int parse_own_parts(ctx *c, schema *s, const json_value *sv) {
    const json_value *mark = json_get(sv, "schema_mark"), *edited = json_get(sv, "edited_part");
    if (mark) {
        if (!parse_own_part(c, sv, mark, &s->mark_part, &s->mark_record))
            return 0;
        const char *f = json_string(json_get(mark, "field"));
        s->mark_field = f ? schema_find_field(&s->mark_record, f) : NULL;
        if (!s->mark_field || s->mark_field->type != FIELD_U32 || s->mark_field->count != 1) {
            bad(c, "save.schema_mark names no u32 field of %s", s->mark_part);
            return 0;
        }
    }
    if (edited && !parse_own_part(c, sv, edited, &s->edited_part, &s->edited_record))
        return 0;
    return 1;
}

static int parse_save(ctx *c, schema *s, const json_value *sv) {
    if (!sv || sv->kind != JSON_OBJECT) {
        bad(c, "it has no save part");
        return 0;
    }
    if (!get_int(c, sv, "header_size", "the save part", &s->save_header_size) ||
        !get_int(c, sv, "entries_offset", "the save part", &s->entries_offset) ||
        !get_int(c, sv, "max_entries", "the save part", &s->max_entries))
        return 0;
    /* The header is a field list with no size of its own: its size is header_size. */
    json_value header = {0};
    const json_value *hfields = json_get(sv, "header");
    json_value size_value = {.kind = JSON_NUMBER, .number = s->save_header_size};
    char *keys[2] = {"size", "fields"};
    json_value items[2];
    items[0] = size_value;
    if (hfields)
        items[1] = *hfields;
    else
        items[1].kind = JSON_NULL;
    header.kind = JSON_OBJECT;
    header.count = 2;
    header.items = items;
    header.keys = keys;
    if (!parse_record(c, "save_header", &header, &s->save_header) ||
        !parse_record(c, "save_entry", json_get(sv, "entry"), &s->save_entry))
        return 0;
    const schema_field *v = schema_find_field(&s->save_header, "version");
    const schema_field *n = schema_find_field(&s->save_header, "part_count");
    const schema_field *eo = schema_find_field(&s->save_entry, "offset");
    const schema_field *es = schema_find_field(&s->save_entry, "size");
    const schema_field *en = schema_find_field(&s->save_entry, "name");
    if (!v || v->size != 4 || !n || n->size != 4 || !eo || eo->size != 4 || !es || es->size != 4 || !en ||
        en->type != FIELD_TEXT) {
        bad(c, "the save part lacks the version, part count, offset, size or name field");
        return 0;
    }
    if (s->max_entries <= 0 || s->max_entries > 1 << 20 || s->entries_offset < 0 ||
        (long long)s->entries_offset + (long long)s->max_entries * s->save_entry.size > s->save_header_size) {
        bad(c, "the save entries do not fit in the save header");
        return 0;
    }
    int *list = NULL, count = 0;
    if (!parse_int_list(c, json_get(sv, "stored_versions"), "stored_versions", &list, &count)) {
        free(list);
        return 0;
    }
    for (int i = 0; i < count && s->stored_count < 8; i++)
        s->stored_versions[s->stored_count++] = list[i];
    free(list);
    list = NULL;
    if (!parse_int_list(c, json_get(sv, "compressed_versions"), "compressed_versions", &list, &count)) {
        free(list);
        return 0;
    }
    if (s->stored_count + s->compressed_count == 0) {
        bad(c, "the save part lists no container versions");
        return 0;
    }
    for (int i = 0; i < count && s->compressed_count < 8; i++)
        s->compressed_versions[s->compressed_count++] = list[i];
    free(list);
    return parse_own_parts(c, s, sv) && parse_sectioned(c, s, json_get(sv, "sectioned_parts"));
}

/* The size of a file, or -1. */
static long long file_bytes(const char *path) {
    FILE *f = open_read(path);
    if (!f)
        return -1;
#ifdef _WIN32
    long long n = _fseeki64(f, 0, SEEK_END) == 0 ? (long long)_ftelli64(f) : -1;
#else
    long long n = fseek(f, 0, SEEK_END) == 0 ? (long long)ftell(f) : -1; /* long is 64-bit on macOS and Linux */
#endif
    fclose(f);
    return n;
}

/* The schema file of a game folder: schema.json in it, in Contents/Resources/game (the game's Mac app), or in game
 * (the folder that the game's Windows installer fills). NULL when there is none. The caller frees. */
static char *folder_schema(const char *folder) {
    char *found = find_in_folder(folder, "schema.json");
    static const char *const below[] = {"Contents/Resources/game", "game"};
    for (size_t i = 0; !found && i < sizeof below / sizeof below[0]; i++) {
        char *inner = path_join(folder, below[i]);
        if (inner && path_kind(inner) == PATH_FOLDER)
            found = find_in_folder(inner, "schema.json");
        free(inner);
    }
    return found;
}

unsigned char *schema_read_game(const char *path, size_t *size, char *where, size_t where_size, char *err,
                                size_t err_size, int *code) {
    char why[256];
    *code = SCHEMA_BAD;
    int kind = path_kind(path);
    if (kind == PATH_FOLDER) {
        char *found = folder_schema(path);
        if (!found) {
            snprintf(err, err_size,
                     "The game folder %s has no schema.json. Bosman Editor reads games from release %s onward. "
                     "Update the game to %s or later.",
                     path, BOSMAN_FIRST_GAME_RELEASE, BOSMAN_FIRST_GAME_RELEASE);
            *code = SCHEMA_MISSING;
            return NULL;
        }
        snprintf(where, where_size, "%s", found);
        free(found);
    } else if (kind == PATH_NONE) {
        snprintf(err, err_size,
                 "There is no game or schema file at %s. Each game release from %s puts schema.json in its game "
                 "folder. Update the game to %s or later.",
                 path, BOSMAN_FIRST_GAME_RELEASE, BOSMAN_FIRST_GAME_RELEASE);
        *code = SCHEMA_MISSING;
        return NULL;
    } else if (is_appimage(path)) {
        snprintf(where, where_size, "%s (in the AppImage)", path);
        unsigned char *text = appimage_read(path, GAME_APPIMAGE_SCHEMA, size, why, sizeof why);
        if (!text) {
            snprintf(err, err_size,
                     "The AppImage %s has no schema.json that Bosman Editor can read: %s. Bosman Editor reads games "
                     "from release %s onward.",
                     path, why, BOSMAN_FIRST_GAME_RELEASE);
            *code = SCHEMA_MISSING;
        }
        return text;
    } else {
        snprintf(where, where_size, "%s", path);
    }
    long long bytes = file_bytes(where);
    if (bytes > (long long)MAX_FILE) {
        snprintf(err, err_size, "The schema file %s is too big to be a schema file.", where);
        return NULL;
    }
    unsigned char *text = read_file(where, size, why, sizeof why);
    if (!text)
        snprintf(err, err_size, "The schema file %s cannot be read: %s.", where, why);
    return text;
}

/* 1 when the last part of path is schema.json, case ignored. */
static int named_schema(const char *path) {
    const char *name = path;
    for (const char *p = path; *p; p++)
        if (*p == '/' || *p == '\\')
            name = p + 1;
    const char *want = "schema.json";
    size_t i = 0;
    for (; name[i] && want[i]; i++)
        if ((name[i] | 0x20) != want[i])
            return 0;
    return !name[i] && !want[i];
}

int schema_game_has(const char *path) {
    /* A plain file counts only as an AppImage or a file called schema.json: a zip, a .dmg or a save with "Bosman" in
     * its name is no game. And what is found must be JSON with a schema version. */
    if (path_kind(path) == PATH_FILE && !is_appimage(path) && !named_schema(path))
        return 0;
    char where[4200], err[8400];
    size_t size = 0;
    int code = 0;
    unsigned char *text = schema_read_game(path, &size, where, sizeof where, err, sizeof err, &code);
    if (!text)
        return 0;
    char jerr[256];
    json_value *root = size <= MAX_FILE ? json_parse((const char *)text, size, jerr, sizeof jerr) : NULL;
    free(text);
    int version = 0;
    int ok = root && root->kind == JSON_OBJECT && json_int(json_get(root, "schema_version"), &version) && version >= 1;
    if (root)
        json_free(root);
    return ok;
}

static int parse_text(const unsigned char *text, size_t size, const char *file, schema *out, char *err,
                      size_t err_size) {
    if (size > MAX_FILE) {
        snprintf(err, err_size, "The schema file %s is too big to be a schema file.", file);
        return SCHEMA_BAD;
    }
    char jerr[256] = "";
    json_value *root = json_parse((const char *)text, size, jerr, sizeof jerr);
    if (!root) {
        snprintf(err, err_size, "The schema file %s is not valid JSON (%s).", file, jerr);
        return SCHEMA_BAD;
    }
    ctx c = {err, err_size, file, 0};
    int version = 0;
    if (root->kind != JSON_OBJECT || !json_int(json_get(root, "schema_version"), &version) || version < 1) {
        snprintf(err, err_size, "%s is not a Bosman Edition schema file: it has no schema version of 1 or more.",
                 file);
        json_free(root);
        return SCHEMA_BAD;
    }
    out->version = version;
    out->editor_version = str_copy(json_string(json_get(root, "editor_version")));
    if (version > SCHEMA_VERSION_KNOWN) {
        if (out->editor_version)
            snprintf(err, err_size,
                     "This schema file is schema version %d. Bosman Editor %s reads schema version %d. Get Bosman "
                     "Editor %s or later from %s",
                     version, BOSMAN_VERSION, SCHEMA_VERSION_KNOWN, out->editor_version, BOSMAN_RELEASES_URL);
        else
            snprintf(err, err_size,
                     "This schema file is schema version %d. Bosman Editor %s reads schema version %d. Get a later "
                     "Bosman Editor that reads schema version %d from %s",
                     version, BOSMAN_VERSION, SCHEMA_VERSION_KNOWN, version, BOSMAN_RELEASES_URL);
        json_free(root);
        schema_free(out);
        return SCHEMA_NEWER;
    }
    const json_value *records = json_get(root, "records");
    if (!records || records->kind != JSON_OBJECT) {
        bad(&c, "it has no records");
    } else {
        out->records = calloc(records->count ? records->count : 1, sizeof *out->records);
        if (!out->records)
            bad(&c, "out of memory");
        for (size_t i = 0; !c.failed && i < records->count; i++)
            if (parse_record(&c, records->keys[i], &records->items[i], &out->records[out->record_count++]) == 0)
                break;
    }
    if (!c.failed)
        parse_tables(&c, out, json_get(root, "tables"));
    if (!c.failed)
        parse_named(out, json_get(root, "named_records"));
    if (!c.failed)
        parse_needed(out, json_get(root, "needed_names"));
    if (!c.failed)
        parse_database(&c, out, json_get(root, "database"));
    if (!c.failed)
        parse_save(&c, out, json_get(root, "save"));
    json_free(root);
    if (c.failed) {
        schema_free(out);
        return SCHEMA_BAD;
    }
    return SCHEMA_OK;
}


int schema_load(const char *path, schema *out, char *err, size_t err_size) {
    memset(out, 0, sizeof *out);
    char file[4200];
    size_t size = 0;
    int code = 0;
    unsigned char *text = schema_read_game(path, &size, file, sizeof file, err, err_size, &code);
    if (!text)
        return code;
    int result = parse_text(text, size, file, out, err, err_size);
    free(text);
    return result;
}

int schema_load_builtin(schema *out, char *err, size_t err_size) {
    memset(out, 0, sizeof *out);
    int result = parse_text(builtin_schema, builtin_schema_size, "The built-in schema of Bosman Edition "
                            BOSMAN_BUILTIN_GAME_RELEASE, out, err, err_size);
    if (result == SCHEMA_OK)
        out->builtin = 1;
    return result;
}

void schema_free(schema *s) {
    for (int i = 0; i < s->record_count; i++)
        free_record(&s->records[i]);
    free(s->records);
    for (int i = 0; i < s->table_count; i++) {
        schema_table *t = &s->tables[i];
        free(t->name);
        free(t->database_ids);
        for (int k = 0; k < t->part_count; k++)
            free(t->parts[k]);
        free(t->parts);
        if (t->save_ratings)
            free(t->save_ratings->fields);
        free(t->save_ratings);
        if (t->save_old_bytes)
            free(t->save_old_bytes->fields);
        free(t->save_old_bytes);
    }
    free(s->tables);
    for (int i = 0; i < s->table_id_count; i++)
        free(s->table_ids[i].formats);
    free(s->table_ids);
    free_record(&s->index_header);
    free_record(&s->index_entry);
    free_record(&s->save_header);
    free_record(&s->save_entry);
    free(s->index_file);
    free(s->editor_version);
    for (int i = 0; i < s->sectioned_count; i++) {
        free(s->sectioned[i].part);
        free_sections(s->sectioned[i].sections, s->sectioned[i].section_count);
    }
    free(s->sectioned);
    free(s->mark_part);
    free_record(&s->mark_record);
    free(s->edited_part);
    for (int i = 0; i < s->needed_table_count; i++) {
        for (int k = 0; k < s->needed_tables[i].count; k++) {
            schema_needed *n = &s->needed_tables[i].entries[k];
            free(n->key);
            free(n->names);
            for (int j = 0; j < n->why_count; j++)
                free(n->why[j]);
            free(n->why);
        }
        free(s->needed_tables[i].entries);
    }
    free(s->needed_tables);
    for (int i = 0; i < s->reason_count; i++) {
        free(s->reason_codes[i]);
        free(s->reason_texts[i]);
    }
    free(s->reason_codes);
    free(s->reason_texts);
    free_record(&s->edited_record);
    memset(s, 0, sizeof *s);
}

const schema_table *schema_find_table(const schema *s, const char *name) {
    for (int i = 0; i < s->table_count; i++)
        if (strcmp(s->tables[i].name, name) == 0)
            return &s->tables[i];
    return NULL;
}

const schema_record *schema_find_record(const schema *s, const char *name) {
    for (int i = 0; i < s->record_count; i++)
        if (strcmp(s->records[i].name, name) == 0)
            return &s->records[i];
    return NULL;
}

const schema_field *schema_find_field(const schema_record *r, const char *name) {
    for (int i = 0; i < r->field_count; i++)
        if (strcmp(r->fields[i].name, name) == 0)
            return &r->fields[i];
    return NULL;
}

const schema_table_id *schema_find_table_id(const schema *s, int table_id) {
    for (int i = 0; i < s->table_id_count; i++)
        if (s->table_ids[i].table_id == table_id)
            return &s->table_ids[i];
    return NULL;
}

static int ascii_equal_nocase(const char *a, const char *b) {
    for (; *a && *b; a++, b++) {
        char x = *a >= 'A' && *a <= 'Z' ? (char)(*a + 32) : *a, y = *b >= 'A' && *b <= 'Z' ? (char)(*b + 32) : *b;
        if (x != y)
            return 0;
    }
    return *a == *b;
}

const schema_sectioned_part *schema_find_sectioned(const schema *s, const char *part) {
    for (int i = 0; i < s->sectioned_count; i++)
        if (ascii_equal_nocase(s->sectioned[i].part, part))
            return &s->sectioned[i];
    return NULL;
}

const schema_rating_field *schema_rating_of(const schema_table *t, const schema_field *f) {
    if (!t->save_ratings)
        return NULL;
    for (int i = 0; i < t->save_ratings->field_count; i++)
        if (t->save_ratings->fields[i].field == f)
            return &t->save_ratings->fields[i];
    return NULL;
}
