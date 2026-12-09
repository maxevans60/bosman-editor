/* Scout mode search. The app knows the names of a few fields (player, non_player, name and the names in the column
 * presets). Where each field is, its type and how a save holds a rating all come from the schema file.
 * Copyright (C) 2026 Bosman Editor authors. GPL v3 or later (LICENSE). */
#include "search.h"

#include <ctype.h>
#include <math.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "dump.h"
#include "files.h"
#include "text.h"

static int32_t s32_at(const unsigned char *p) {
    return (int32_t)((uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24);
}

static char *copy_text(const char *s) {
    size_t n = strlen(s) + 1;
    char *d = malloc(n);
    if (d)
        memcpy(d, s, n);
    return d;
}

static const char *const KIND_NAMES[] = {"player", "staff", "team"};

int search_kind_from_name(const char *name) {
    for (int k = 0; k < 3; k++)
        if (strcmp(name, KIND_NAMES[k]) == 0)
            return k;
    return -1;
}

const char *search_kind_name(search_kind kind) { return KIND_NAMES[kind]; }

/* Preset columns. A name the schema does not have is left out of a preset. */
static const char *const DEFAULT_PLAYER[] = {"row", "name", "age", "nation", "club", "current_ability",
                                             "potential_ability", "current_reputation", "value", "contract.wage", NULL};
static const char *const DEFAULT_STAFF[] = {"row", "name", "age", "nation", "club", "club_job", "current_ability",
                                            "potential_ability", "current_reputation", "contract.wage", NULL};
static const char *const DEFAULT_TEAM[] = {"row", "name", "nation", "division", "reputation", NULL};
static const char *const HIDDEN_PLAYER[] = {"row", "name", "current_ability", "potential_ability", "consistency",
                                            "dirtiness", "important_matches", "injury_proneness", "natural_fitness",
                                            "one_on_ones", "versatility", "adaptability", "ambition", "determination", "loyalty",
                                            "pressure", "professionalism", "sportsmanship", "temperament", NULL};
static const char *const HIDDEN_STAFF[] = {"row", "name", "current_ability", "potential_ability", "adaptability",
                                           "ambition", "determination", "loyalty", "pressure", "professionalism",
                                           "sportsmanship", "temperament", NULL};

static int table_rows_ok(const dataset *d, int table) { return table >= 0 && d->tables[table].record != NULL; }

int search_open(search *s, dataset *d, search_kind kind, char *err, size_t err_size) {
    memset(s, 0, sizeof *s);
    s->d = d;
    s->kind = kind;
    s->extension_table = -1;
    const char *table = kind == SEARCH_TEAM ? "club" : "staff";
    s->table = dataset_find_table(d, table);
    if (!table_rows_ok(d, s->table)) {
        snprintf(err, err_size, "This %s has no %s table, so a %s search cannot run.",
                 d->is_save ? "save" : "database", table, KIND_NAMES[kind]);
        return 1;
    }
    const schema_record *r = d->tables[s->table].record;
    if (kind == SEARCH_TEAM) {
        const schema_field *name = schema_find_field(r, "name");
        if (!name || name->type != FIELD_TEXT) {
            snprintf(err, err_size, "The schema's %s record has no name text, so a team search cannot run.",
                     r->name);
            return 1;
        }
        return 0;
    }
    const char *link = kind == SEARCH_PLAYER ? "player" : "non_player";
    s->extension = schema_find_field(r, link);
    if (s->extension && s->extension->type == FIELD_LINK && s->extension->count == 1)
        s->extension_table = dataset_find_table(d, s->extension->target);
    if (!table_rows_ok(d, s->extension_table)) {
        snprintf(err, err_size, "The schema's %s record has no link %s to a table of this %s, so a %s search cannot "
                 "run.", r->name, link, d->is_save ? "save" : "database", KIND_NAMES[kind]);
        return 1;
    }
    return 0;
}

int search_row_is_kind(search *s, long row) {
    char err[64];
    const unsigned char *rec = dataset_row(s->d, s->table, row, err, sizeof err);
    if (!rec)
        return 0;
    if (s->kind == SEARCH_TEAM) {
        const schema_field *name = schema_find_field(s->d->tables[s->table].record, "name");
        return rec[name->offset] != 0;
    }
    int32_t v = s32_at(rec + s->extension->offset);
    return v >= 0 && v < s->d->tables[s->extension_table].rows;
}

/* Columns */

void search_column_free(search_column *c) {
    free(c->name);
    c->name = NULL;
}

void search_columns_free(search_column *cols, int count) {
    for (int i = 0; i < count; i++)
        search_column_free(&cols[i]);
    free(cols);
}

static const schema_record *record_of(search *s, int table) { return s->d->tables[table].record; }

/* The rating rule of a field, when this is a save and the field's table has one. */
static const schema_rating_field *rating_for(search *s, int table, const schema_field *f) {
    const dataset_table *t = &s->d->tables[table];
    if (!s->d->is_save || t->record != t->table->save_record)
        return NULL;
    return schema_rating_of(t->table, f);
}

int search_column_parse(search *s, const char *name, search_column *out, char *err, size_t err_size) {
    memset(out, 0, sizeof *out);
    char seg[SEARCH_MAX_STEPS + 2][128];
    int segs = 0;
    const char *p = name;
    for (;;) {
        const char *dot = strchr(p, '.');
        size_t len = dot ? (size_t)(dot - p) : strlen(p);
        if (!len || len >= sizeof seg[0] || segs == SEARCH_MAX_STEPS + 1) {
            snprintf(err, err_size, "The column %s is not a field name or a path of at most %d links.", name,
                     SEARCH_MAX_STEPS);
            return 1;
        }
        memcpy(seg[segs], p, len);
        seg[segs++][len] = 0;
        if (!dot)
            break;
        p = dot + 1;
    }
    out->tables[0] = s->table;
    const schema_record *base = record_of(s, s->table);
    if (segs == 1 && strcmp(seg[0], "row") == 0) {
        out->special = COLUMN_ROW;
    } else if (segs == 1 && strcmp(seg[0], "name") == 0 && !schema_find_field(base, "name")) {
        out->special = COLUMN_NAME;
    } else {
        int table = s->table;
        for (int k = 0; k < segs; k++) {
            const schema_record *r = record_of(s, table);
            const schema_field *f = schema_find_field(r, seg[k]);
            if (!f)
                f = dataset_virtual_field(s->d, table, seg[k]);
            if (!f && k == 0 && s->extension) {
                /* A field of the record a player or a staff member extends to. */
                out->links[out->steps++] = s->extension;
                table = s->extension_table;
                out->tables[out->steps] = table;
                r = record_of(s, table);
                f = schema_find_field(r, seg[k]);
            }
            if (!f) {
                snprintf(err, err_size, "The column %s: the %s record has no field %s. --list-columns lists the "
                         "columns.", name, r->name, seg[k]);
                return 1;
            }
            if (k + 1 == segs) {
                out->field = f;
                out->rating = rating_for(s, table, f);
                break;
            }
            int target = f->type == FIELD_LINK ? dataset_find_table(s->d, f->target) : -1;
            if (f->count != 1 || !table_rows_ok(s->d, target) || out->steps == SEARCH_MAX_STEPS) {
                snprintf(err, err_size, "The column %s: %s is not a link to one record of a table in this file.",
                         name, seg[k]);
                return 1;
            }
            out->links[out->steps++] = f;
            table = target;
            out->tables[out->steps] = table;
        }
    }
    out->name = copy_text(name);
    if (!out->name) {
        snprintf(err, err_size, "Out of memory.");
        return 1;
    }
    return 0;
}

static int add_column(search *s, const char *name, search_column **cols, int *count, int quiet, char *err,
                      size_t err_size) {
    for (int i = 0; i < *count; i++)
        if (strcmp((*cols)[i].name, name) == 0)
            return 0;
    search_column c;
    if (search_column_parse(s, name, &c, err, err_size))
        return quiet ? 0 : 1;
    search_column *n = realloc(*cols, (size_t)(*count + 1) * sizeof *n);
    if (!n) {
        search_column_free(&c);
        snprintf(err, err_size, "Out of memory.");
        return 1;
    }
    *cols = n;
    n[(*count)++] = c;
    return 0;
}

static int add_preset(search *s, const char *const *names, search_column **cols, int *count, char *err,
                      size_t err_size) {
    for (int i = 0; names[i]; i++) {
        /* A database holds no age (the game works it out when it starts), so its presets show the birth date. */
        const char *name = !s->d->is_save && strcmp(names[i], "age") == 0 ? "born" : names[i];
        /* The wage the game shows is the contract's. A database, or a save without contract.dat, has only the wage
         * of the staff record. */
        search_column probe;
        char why[64];
        if (strcmp(name, "contract.wage") == 0 && search_column_parse(s, name, &probe, why, sizeof why))
            name = "wage";
        else if (strcmp(name, "contract.wage") == 0)
            search_column_free(&probe);
        if (add_column(s, name, cols, count, 1, err, err_size))
            return 1;
    }
    return 0;
}

/* A field that "all" leaves out: an unknown field, a field of several values or a link this kind follows. */
static int left_out_of_all(search *s, const schema_field *f) {
    if (strncmp(f->name, "unknown_", 8) == 0 || f->count != 1 || strcmp(f->name, "id") == 0)
        return 1;
    if (f->type == FIELD_LINK) {
        int target = dataset_find_table(s->d, f->target);
        return !table_rows_ok(s->d, target) || target == s->extension_table;
    }
    return 0;
}

int search_columns_all(search *s, search_column **out, int *count, char *err, size_t err_size) {
    *out = NULL;
    *count = 0;
    if (add_column(s, "row", out, count, 0, err, err_size) || add_column(s, "name", out, count, 0, err, err_size))
        return 1;
    const schema_record *r = record_of(s, s->table);
    for (int i = 0; i < r->field_count; i++)
        if (!left_out_of_all(s, &r->fields[i]) && add_column(s, r->fields[i].name, out, count, 0, err, err_size))
            return 1;
    if (s->extension) {
        const schema_record *e = record_of(s, s->extension_table);
        for (int i = 0; i < e->field_count; i++) {
            const schema_field *f = &e->fields[i];
            if (left_out_of_all(s, f))
                continue;
            char path[256];
            /* A name that the searched record also has needs the path. */
            if (schema_find_field(r, f->name))
                snprintf(path, sizeof path, "%s.%s", s->extension->name, f->name);
            else
                snprintf(path, sizeof path, "%s", f->name);
            if (add_column(s, path, out, count, 0, err, err_size))
                return 1;
        }
    }
    /* The fields of the person's contract, and the main ones of a loan contract. */
    static const char *const LOAN_FIELDS[] = {"club", "wage", "start_date", "end_date", NULL};
    const schema_field *links[DATASET_MAX_VIRTUAL];
    int nv = dataset_virtual_fields(s->d, s->table, links, DATASET_MAX_VIRTUAL);
    for (int v = 0; v < nv && v < DATASET_MAX_VIRTUAL; v++) {
        int target = dataset_find_table(s->d, links[v]->target);
        if (!table_rows_ok(s->d, target))
            continue;
        const schema_record *c = record_of(s, target);
        int is_loan = strcmp(links[v]->name, "loan") == 0;
        for (int i = 0; i < c->field_count; i++) {
            const schema_field *f = &c->fields[i];
            if (left_out_of_all(s, f) || (f->type == FIELD_LINK && dataset_find_table(s->d, f->target) == s->table))
                continue;
            int keep = !is_loan;
            for (int k = 0; is_loan && LOAN_FIELDS[k]; k++)
                keep |= strcmp(f->name, LOAN_FIELDS[k]) == 0;
            if (!keep)
                continue;
            char path[256];
            snprintf(path, sizeof path, "%s.%s", links[v]->name, f->name);
            if (add_column(s, path, out, count, 0, err, err_size))
                return 1;
        }
    }
    return 0;
}

int search_columns_parse(search *s, const char *list, search_column **out, int *count, char *err, size_t err_size) {
    *out = NULL;
    *count = 0;
    const char *const *def = s->kind == SEARCH_PLAYER ? DEFAULT_PLAYER : s->kind == SEARCH_STAFF ? DEFAULT_STAFF
                                                                                                  : DEFAULT_TEAM;
    if (!list || !*list)
        list = "default";
    if (strcmp(list, "all") == 0)
        return search_columns_all(s, out, count, err, err_size);
    if (list[0] == '+' && add_preset(s, def, out, count, err, err_size))
        return 1;
    const char *p = list;
    while (*p) {
        const char *comma = strchr(p, ',');
        size_t len = comma ? (size_t)(comma - p) : strlen(p);
        char name[256];
        if (len >= sizeof name)
            len = sizeof name - 1;
        memcpy(name, p, len);
        name[len] = 0;
        const char *n = name[0] == '+' ? name + 1 : name;
        int failed = 0;
        if (strcmp(n, "default") == 0)
            failed = add_preset(s, def, out, count, err, err_size);
        else if (strcmp(n, "hidden") == 0)
            failed = s->kind == SEARCH_TEAM ? 0
                     : add_preset(s, s->kind == SEARCH_PLAYER ? HIDDEN_PLAYER : HIDDEN_STAFF, out, count, err,
                                  err_size);
        else if (*n)
            failed = add_column(s, n, out, count, 0, err, err_size);
        if (failed) {
            search_columns_free(*out, *count);
            *out = NULL;
            *count = 0;
            return 1;
        }
        p = comma ? comma + 1 : p + len;
    }
    if (!*count) {
        snprintf(err, err_size, "--columns names no column.");
        return 1;
    }
    return 0;
}

/* Values */

void search_value_free(search_value *v) {
    free(v->text);
    v->text = NULL;
    v->kind = VALUE_NONE;
}

static void set_text(search_value *v, const char *t) {
    v->kind = VALUE_TEXT;
    v->text = copy_text(t);
    if (!v->text)
        v->kind = VALUE_NONE;
}

static double rating_value(const schema_ratings *q, const schema_rating_field *rf, const unsigned char *rec) {
    double raw = (double)(int8_t)rec[rf->field->offset];
    char ability[64], when[64];
    /* The ability and when_field are whole numbers of the record (schema.c checks), read as the dump reads them. */
    field_value(NULL, q->ability, rec, ability, sizeof ability);
    field_value(NULL, q->when_field, rec, when, sizeof when);
    double a = strtod(ability, NULL), w = strtod(when, NULL);
    if ((rf->scaled_when == RATING_EQUALS && w == rf->scaled_value) ||
        (rf->scaled_when == RATING_BELOW && w < rf->scaled_value))
        a *= q->scaled_ability;
    double x = q->base + q->scale * (q->raw_factor * raw + a);
    double y = (x + q->square * x * x) * q->times + q->add;
    if (!(y > q->min)) /* also NaN, from a schema with odd constants */
        y = q->min;
    else if (y >= q->max)
        y = q->max;
    return trunc(y);
}

void search_value_get(search *s, const search_column *c, long row, search_value *out) {
    memset(out, 0, sizeof *out);
    char err[64];
    if (c->special == COLUMN_ROW) {
        out->kind = VALUE_NUMBER;
        out->number = (double)row;
        out->whole = 1;
        return;
    }
    if (c->special == COLUMN_NAME) {
        char label[256];
        dataset_label(s->d, s->table, row, label, sizeof label);
        set_text(out, label);
        return;
    }
    long cur = row;
    for (int k = 0; k < c->steps; k++) {
        const unsigned char *rec = dataset_row(s->d, c->tables[k], cur, err, sizeof err);
        if (!rec)
            return;
        if (dataset_field_is_old(s->d, c->tables[k], rec, c->links[k]))
            return;
        int32_t v = dataset_link(s->d, c->tables[k], cur, rec, c->links[k]);
        if (v < 0 || v >= s->d->tables[c->tables[k + 1]].rows)
            return;
        cur = v;
    }
    int table = c->tables[c->steps];
    const unsigned char *rec = dataset_row(s->d, table, cur, err, sizeof err);
    if (!rec)
        return;
    const schema_field *f = c->field;
    if (dataset_field_is_old(s->d, table, rec, f))
        return;
    if (c->rating) {
        out->kind = VALUE_NUMBER;
        out->whole = 1;
        out->number = rating_value(s->d->tables[table].table->save_ratings, c->rating, rec);
        return;
    }
    char text[4096];
    if (f->count == 1 && f->type == FIELD_LINK) {
        int32_t v = dataset_link(s->d, table, cur, rec, f);
        int target = dataset_find_table(s->d, f->target);
        if (v < 0 || target < 0 || v >= s->d->tables[target].rows)
            return;
        /* The name of the target, "" for an empty name; the row, a number, for a record that has no name at all. */
        if (!dataset_has_names(s->d, target)) {
            out->kind = VALUE_NUMBER;
            out->number = (double)v;
            out->whole = 1;
            return;
        }
        dataset_label(s->d, target, v, text, sizeof text);
        set_text(out, text);
        return;
    }
    if (f->count == 1 && f->type == FIELD_TEXT) {
        text_to_utf8(rec + f->offset, (size_t)f->size, text, sizeof text, 1);
        set_text(out, text);
        return;
    }
    field_value(s->d, f, rec, text, sizeof text);
    if (f->has_none && strcmp(text, "none") == 0)
        return;
    if (f->count == 1 && f->type == FIELD_DATE) {
        if (strcmp(text, "none") != 0)
            set_text(out, text);
        return;
    }
    if (f->count == 1 && f->type >= FIELD_S8 && f->type <= FIELD_F64) {
        double x = strtod(text, NULL);
        if (x != x || isinf(x)) /* NaN or infinity in an f64: no value, so that the sort stays an order */
            return;
        out->kind = VALUE_NUMBER;
        out->number = x;
        out->whole = f->type != FIELD_F64 && f->type != FIELD_F32;
        return;
    }
    set_text(out, text);
}

void search_value_text(const search_value *v, char *out, size_t out_size) {
    if (v->kind == VALUE_NUMBER && v->whole)
        snprintf(out, out_size, "%.0f", v->number);
    else if (v->kind == VALUE_NUMBER)
        snprintf(out, out_size, "%.17g", v->number);
    else if (v->kind == VALUE_TEXT)
        snprintf(out, out_size, "%s", v->text);
    else if (out_size)
        out[0] = 0;
}

static int column_is_number(search *s, const search_column *c) {
    if (c->special == COLUMN_ROW)
        return 1;
    if (c->special == COLUMN_NAME)
        return 0;
    if (c->field->count == 1 && c->field->type == FIELD_LINK) {
        int target = dataset_find_table(s->d, c->field->target);
        return target >= 0 && !dataset_has_names(s->d, target); /* a row number */
    }
    return c->rating || (c->field->count == 1 && c->field->type >= FIELD_S8 && c->field->type <= FIELD_F64);
}

int search_column_is_number(search *s, const search_column *c) { return column_is_number(s, c); }

/* Text matches */

/* Windows-1252 letters from U+00C0 to U+00FF with their accents taken off, lowercase. */
static const char *const FOLD_LATIN1[64] = {
    "a", "a", "a", "a", "a", "a", "ae", "c", "e", "e", "e", "e", "i", "i", "i", "i",
    "d", "n", "o", "o", "o", "o", "o", NULL, "o", "u", "u", "u", "u", "y", "th", "ss",
    "a", "a", "a", "a", "a", "a", "ae", "c", "e", "e", "e", "e", "i", "i", "i", "i",
    "d", "n", "o", "o", "o", "o", "o", NULL, "o", "u", "u", "u", "u", "y", "th", "y",
};

static const char *fold_other(unsigned cp) {
    switch (cp) {
    case 0x160: case 0x161: return "s";
    case 0x17d: case 0x17e: return "z";
    case 0x152: case 0x153: return "oe";
    case 0x178: return "y";
    case 0x192: return "f";
    default: return NULL;
    }
}

void search_fold(const char *in, char *out, size_t out_size) {
    size_t n = 0;
    const unsigned char *p = (const unsigned char *)in;
    if (!out_size)
        return;
    while (*p) {
        unsigned cp = *p;
        size_t len = 1;
        if (cp >= 0xc0 && cp < 0xe0 && (p[1] & 0xc0) == 0x80) {
            cp = (cp & 0x1f) << 6 | (p[1] & 0x3fu);
            len = 2;
        } else if (cp >= 0xe0 && cp < 0xf0 && (p[1] & 0xc0) == 0x80 && (p[2] & 0xc0) == 0x80) {
            cp = (cp & 0x0f) << 12 | (p[1] & 0x3fu) << 6 | (p[2] & 0x3fu);
            len = 3;
        } else if (cp >= 0xf0 && (p[1] & 0xc0) == 0x80 && (p[2] & 0xc0) == 0x80 && (p[3] & 0xc0) == 0x80) {
            cp = 0x10000; /* outside the code page: copied as it is */
            len = 4;
        }
        const char *rep = NULL;
        char one[2] = {0, 0};
        if (len == 1 && cp < 0x80) {
            one[0] = (char)tolower((int)cp);
            rep = one;
        } else if (cp >= 0xc0 && cp <= 0xff) {
            rep = FOLD_LATIN1[cp - 0xc0];
        } else {
            rep = fold_other(cp);
        }
        size_t rlen = rep ? strlen(rep) : len;
        if (n + rlen >= out_size)
            break;
        memcpy(out + n, rep ? rep : (const char *)p, rlen);
        n += rlen;
        p += len;
    }
    out[n] = 0;
}

/* Filters */

void search_filter_free(search_filter *f) {
    free(f->value);
    f->value = NULL;
}

int search_filter_split(const char *text, size_t *column_len, int *op, size_t *op_len) {
    size_t len = 0;
    while (text[len] && (isalnum((unsigned char)text[len]) || text[len] == '_' || text[len] == '.'))
        len++;
    static const struct {
        const char *text;
        int op;
    } OPS[] = {{"!=", OP_NE}, {"<=", OP_LE}, {">=", OP_GE}, {"=", OP_EQ}, {"<", OP_LT}, {">", OP_GT}, {"~", OP_HAS}};
    *column_len = len;
    for (size_t k = 0; k < sizeof OPS / sizeof *OPS && len; k++)
        if (strncmp(text + len, OPS[k].text, strlen(OPS[k].text)) == 0) {
            *op = OPS[k].op;
            *op_len = strlen(OPS[k].text);
            return 0;
        }
    return 1;
}

int search_filter_parse(search *s, const char *text, search_column **cols, int *col_count, search_filter *out,
                        char *err, size_t err_size) {
    memset(out, 0, sizeof *out);
    size_t len = 0, op_len = 0;
    int op = -1;
    if (search_filter_split(text, &len, &op, &op_len)) {
        snprintf(err, err_size, "The filter \"%s\" is not a column, one of = != < <= > >= ~ and a value.", text);
        return 1;
    }
    char name[256];
    if (len >= sizeof name)
        len = sizeof name - 1;
    memcpy(name, text, len);
    name[len] = 0;
    if (add_column(s, name, cols, col_count, 0, err, err_size))
        return 1;
    for (int i = 0; i < *col_count; i++)
        if (strcmp((*cols)[i].name, name) == 0)
            out->column = i;
    const char *value = text + len + op_len;
    const search_column *c = &(*cols)[out->column];
    if (column_is_number(s, c)) {
        char *end;
        (void)strtod(value, &end);
        if (op == OP_HAS || !*value || *end) {
            snprintf(err, err_size, "The filter \"%s\": %s is a number, so it takes = != < <= > >= and a number.",
                     text, name);
            return 1;
        }
    } else if (c->special == COLUMN_FIELD && c->field->count != 1 && op != OP_HAS) {
        snprintf(err, err_size, "The filter \"%s\": %s holds several values, so it takes ~ only.", text, name);
        return 1;
    }
    out->op = op;
    out->value = copy_text(value);
    if (!out->value) {
        snprintf(err, err_size, "Out of memory.");
        return 1;
    }
    return 0;
}

static int text_equals_any(const char *folded, const char *alternatives, int contains) {
    char want[512];
    const char *p = alternatives;
    for (;;) {
        const char *bar = strchr(p, '|');
        size_t len = bar ? (size_t)(bar - p) : strlen(p);
        char one[512];
        if (len >= sizeof one)
            len = sizeof one - 1;
        memcpy(one, p, len);
        one[len] = 0;
        search_fold(one, want, sizeof want);
        if (contains ? strstr(folded, want) != NULL : strcmp(folded, want) == 0)
            return 1;
        if (!bar)
            return 0;
        p = bar + 1;
    }
}

static int filter_matches(const search_filter *f, const search_value *v) {
    if (v->kind == VALUE_NONE)
        return f->op == OP_NE;
    if (v->kind == VALUE_NUMBER) {
        double w = strtod(f->value, NULL), x = v->number;
        switch (f->op) {
        case OP_EQ: return x == w;
        case OP_NE: return x != w;
        case OP_LT: return x < w;
        case OP_LE: return x <= w;
        case OP_GT: return x > w;
        case OP_GE: return x >= w;
        default: return 0;
        }
    }
    char folded[4096];
    search_fold(v->text, folded, sizeof folded);
    if (f->op == OP_EQ)
        return text_equals_any(folded, f->value, 0);
    if (f->op == OP_NE)
        return !text_equals_any(folded, f->value, 0);
    if (f->op == OP_HAS)
        return text_equals_any(folded, f->value, 1);
    char want[512];
    search_fold(f->value, want, sizeof want);
    int c = strcmp(folded, want);
    return f->op == OP_LT ? c < 0 : f->op == OP_LE ? c <= 0 : f->op == OP_GT ? c > 0 : c >= 0;
}

/* Sorting */

typedef struct {
    long row;
    search_value *keys;
} sort_item;

static int g_key_count;
static const int *g_desc;

static int compare_items(const void *pa, const void *pb) {
    const sort_item *a = pa, *b = pb;
    for (int k = 0; k < g_key_count; k++) {
        const search_value *x = &a->keys[k], *y = &b->keys[k];
        int c = 0;
        if (x->kind == VALUE_NONE || y->kind == VALUE_NONE) {
            /* No value comes last, whichever way the column sorts. */
            if (x->kind != y->kind)
                return x->kind == VALUE_NONE ? 1 : -1;
            continue;
        }
        if (x->kind == VALUE_NUMBER && y->kind == VALUE_NUMBER)
            c = x->number < y->number ? -1 : x->number > y->number;
        else if (x->kind == VALUE_TEXT && y->kind == VALUE_TEXT)
            c = strcmp(x->text, y->text);
        else
            c = x->kind == VALUE_NUMBER ? -1 : 1;
        if (c)
            return g_desc[k] ? -c : c;
    }
    return a->row < b->row ? -1 : a->row > b->row;
}

void search_result_free(search_result *r) {
    free(r->rows);
    memset(r, 0, sizeof *r);
}

int search_run(search *s, search_column *cols, int col_count, const search_filter *filters, int filter_count,
               const char *sort, long limit, search_result *out, char *err, size_t err_size) {
    (void)cols;
    (void)col_count;
    memset(out, 0, sizeof *out);
    long rows = s->d->tables[s->table].rows;
    out->rows = malloc((size_t)(rows ? rows : 1) * sizeof *out->rows);
    if (!out->rows) {
        snprintf(err, err_size, "Out of memory.");
        return 1;
    }
    for (long r = 0; r < rows; r++) {
        if (!search_row_is_kind(s, r))
            continue;
        out->total++;
        int keep = 1;
        for (int i = 0; i < filter_count && keep; i++) {
            search_value v;
            search_value_get(s, &cols[filters[i].column], r, &v);
            keep = filter_matches(&filters[i], &v);
            search_value_free(&v);
        }
        if (keep)
            out->rows[out->row_count++] = r;
    }
    if (sort && *sort) {
        /* The sort columns, each with - for highest first. */
        search_column *keys = NULL;
        int key_count = 0, *desc = NULL;
        const char *p = sort;
        int failed = 0;
        while (*p && !failed) {
            const char *comma = strchr(p, ',');
            size_t len = comma ? (size_t)(comma - p) : strlen(p);
            char name[256];
            if (len >= sizeof name)
                len = sizeof name - 1;
            memcpy(name, p, len);
            name[len] = 0;
            int d = name[0] == '-';
            int *nd = realloc(desc, (size_t)(key_count + 1) * sizeof *nd);
            if (!nd) {
                failed = 1;
                snprintf(err, err_size, "Out of memory.");
                break;
            }
            desc = nd;
            int before = key_count;
            failed = add_column(s, name + d + (name[0] == '+'), &keys, &key_count, 0, err, err_size) ? 2 : 0;
            if (!failed && key_count == before) {
                snprintf(err, err_size, "--sort names the column %s twice.", name + d);
                failed = 2;
            }
            if (!failed)
                desc[key_count - 1] = d;
            p = comma ? comma + 1 : p + len;
        }
        sort_item *items = NULL;
        search_value *vals = NULL;
        if (!failed && key_count) {
            items = calloc((size_t)(out->row_count ? out->row_count : 1), sizeof *items);
            vals = calloc((size_t)(out->row_count ? out->row_count : 1) * (size_t)key_count, sizeof *vals);
            if (!items || !vals) {
                snprintf(err, err_size, "Out of memory.");
                failed = 1;
            }
        }
        if (!failed && key_count) {
            for (long i = 0; i < out->row_count; i++) {
                items[i].row = out->rows[i];
                items[i].keys = vals + i * key_count;
                for (int k = 0; k < key_count; k++) {
                    search_value *v = &items[i].keys[k];
                    search_value_get(s, &keys[k], out->rows[i], v);
                    if (v->kind == VALUE_TEXT) {
                        size_t n = strlen(v->text) * 2 + 8;
                        char *folded = malloc(n);
                        if (folded) {
                            search_fold(v->text, folded, n);
                            free(v->text);
                            v->text = folded;
                        }
                    }
                }
            }
            g_key_count = key_count;
            g_desc = desc;
            qsort(items, (size_t)out->row_count, sizeof *items, compare_items);
            for (long i = 0; i < out->row_count; i++)
                out->rows[i] = items[i].row;
            for (long i = 0; i < out->row_count * key_count; i++)
                search_value_free(&vals[i]);
        }
        free(items);
        free(vals);
        free(desc);
        search_columns_free(keys, key_count);
        if (failed) {
            search_result_free(out);
            return failed;
        }
    }
    out->found = out->row_count;
    if (limit >= 0 && out->row_count > limit)
        out->row_count = limit;
    return 0;
}

/* Output */

/* The characters of a UTF-8 text, for the widths of the text table. */
static size_t utf8_width(const char *t) {
    size_t n = 0;
    for (; *t; t++)
        n += ((unsigned char)*t & 0xc0) != 0x80;
    return n;
}

static void put_cell(FILE *out, const char *t, table_format format, int first, size_t width, int right) {
    if (format == TABLE_CSV) {
        if (!first)
            fputc(',', out);
        /* A text that a spreadsheet would run as a formula gets a ' in front. Numbers such as -9 stay. */
        char *end;
        if (strchr("=+-@\t\r", t[0]) && t[0] && (strtod(t, &end), *end != 0)) {
            fputc('\'', out);
        }
        if (strpbrk(t, ",\"\r\n") || (t[0] == ' ') || (t[0] && t[strlen(t) - 1] == ' ')) {
            fputc('"', out);
            for (; *t; t++) {
                if (*t == '"')
                    fputc('"', out);
                fputc(*t, out);
            }
            fputc('"', out);
        } else {
            fputs(t, out);
        }
        return;
    }
    if (format == TABLE_TSV) {
        fprintf(out, "%s%s", first ? "" : "\t", t);
        return;
    }
    size_t w = utf8_width(t);
    if (!first)
        fputs("  ", out);
    if (right)
        for (size_t k = w; k < width; k++)
            fputc(' ', out);
    fputs(t, out);
    if (!right)
        for (size_t k = w; k < width; k++)
            fputc(' ', out);
}

static void end_line(FILE *out, table_format format) { fputs(format == TABLE_CSV ? "\r\n" : "\n", out); }

/* A grid of texts, printed as a table. */
static void print_grid(FILE *out, char **cells, long rows, int cols, const int *right, table_format format) {
    size_t *width = calloc((size_t)cols, sizeof *width);
    if (format == TABLE_CSV)
        fputs("\xef\xbb\xbf", out); /* a byte order mark, so that a spreadsheet reads the text as UTF-8 */
    if (width && format == TABLE_TEXT)
        for (long r = 0; r < rows; r++)
            for (int c = 0; c < cols; c++) {
                size_t w = utf8_width(cells[r * cols + c]);
                if (w > width[c])
                    width[c] = w;
            }
    for (long r = 0; r < rows; r++) {
        if (format == TABLE_TEXT) {
            /* No spaces at the end of a line. */
            int last = cols - 1;
            while (last > 0 && !cells[r * cols + last][0] && !right[last])
                last--;
            for (int c = 0; c <= last; c++)
                put_cell(out, cells[r * cols + c], format, c == 0, c == last && !right[c] ? 0 : width[c],
                         right[c]);
        } else {
            for (int c = 0; c < cols; c++)
                put_cell(out, cells[r * cols + c], format, c == 0, 0, 0);
        }
        end_line(out, format);
    }
    free(width);
}

static void free_grid(char **cells, long n) {
    if (!cells)
        return;
    for (long i = 0; i < n; i++)
        free(cells[i]);
    free(cells);
}

void search_print(FILE *out, search *s, search_column *cols, int shown, const search_result *r,
                  table_format format) {
    long rows = r->row_count + 1;
    char **cells = calloc((size_t)rows * (size_t)shown, sizeof *cells);
    int *right = calloc((size_t)shown, sizeof *right);
    if (!cells || !right) {
        free(cells);
        free(right);
        fprintf(stderr, "Out of memory.\n");
        return;
    }
    for (int c = 0; c < shown; c++) {
        cells[c] = copy_text(cols[c].name);
        right[c] = column_is_number(s, &cols[c]);
    }
    for (long i = 0; i < r->row_count; i++)
        for (int c = 0; c < shown; c++) {
            search_value v;
            char text[4096];
            search_value_get(s, &cols[c], r->rows[i], &v);
            search_value_text(&v, text, sizeof text);
            search_value_free(&v);
            cells[(i + 1) * shown + c] = copy_text(text);
        }
    for (long i = 0; i < rows * shown; i++)
        if (!cells[i]) {
            fprintf(stderr, "Out of memory.\n");
            free_grid(cells, rows * shown);
            free(right);
            return;
        }
    print_grid(out, cells, rows, shown, right, format);
    free_grid(cells, rows * shown);
    free(right);
}

void search_difference(const search_column *c, const search_value *a, const search_value *b, char *out,
                       size_t out_size) {
    out[0] = 0;
    if (a->kind != VALUE_NUMBER || b->kind != VALUE_NUMBER || c->special == COLUMN_ROW || out_size < 2)
        return;
    search_value d = {VALUE_NUMBER, b->number - a->number, a->whole && b->whole, NULL};
    search_value_text(&d, out + 1, out_size - 1);
    if (d.number > 0)
        out[0] = '+';
    else
        memmove(out, out + 1, strlen(out + 1) + 1);
}

static int ends_with(const char *s, const char *end) {
    size_t n = strlen(s), m = strlen(end);
    if (n < m)
        return 0;
    for (size_t i = 0; i < m; i++)
        if (tolower((unsigned char)s[n - m + i]) != tolower((unsigned char)end[i]))
            return 0;
    return 1;
}

int search_csv_path_check(const char *csv, const char *source, char *err, size_t err_size) {
    if (ends_with(csv, ".csv") && !same_file(csv, source))
        return 0;
    snprintf(err, err_size, "%s: give a file name that ends in .csv. The app does not write over a save, a game "
                            "file or a schema file.", csv);
    return 1;
}

int search_compare_check(search *s, long a, long b, char *err, size_t err_size) {
    long rows = s->d->tables[s->table].rows;
    long pair[2] = {a, b};
    for (int k = 0; k < 2; k++)
        if (pair[k] < 0 || pair[k] >= rows || !search_row_is_kind(s, pair[k])) {
            snprintf(err, err_size, "Row %ld of the %s table is not a %s.", pair[k],
                     s->d->tables[s->table].table->name, KIND_NAMES[s->kind]);
            return 1;
        }
    return 0;
}

int search_compare(FILE *out, search *s, search_column *cols, int col_count, long a, long b, table_format format,
                   char *err, size_t err_size) {
    long pair[2] = {a, b};
    if (search_compare_check(s, a, b, err, err_size))
        return 2;
    char **cells = calloc((size_t)(col_count + 1) * 4, sizeof *cells);
    int right[4] = {0, 0, 0, 1};
    if (!cells) {
        snprintf(err, err_size, "Out of memory.");
        return 1;
    }
    char label[256];
    cells[0] = copy_text("column");
    for (int k = 0; k < 2; k++) {
        char head[300];
        dataset_label(s->d, s->table, pair[k], label, sizeof label);
        snprintf(head, sizeof head, "%s (row %ld)", label[0] ? label : "?", pair[k]);
        cells[1 + k] = copy_text(head);
    }
    cells[3] = copy_text("difference");
    for (int c = 0; c < col_count; c++) {
        search_value v[2];
        char text[2][4096], diff[64] = "";
        for (int k = 0; k < 2; k++) {
            search_value_get(s, &cols[c], pair[k], &v[k]);
            search_value_text(&v[k], text[k], sizeof text[k]);
        }
        search_difference(&cols[c], &v[0], &v[1], diff, sizeof diff);
        search_value_free(&v[0]);
        search_value_free(&v[1]);
        long at = (long)(c + 1) * 4;
        cells[at] = copy_text(cols[c].name);
        cells[at + 1] = copy_text(text[0]);
        cells[at + 2] = copy_text(text[1]);
        cells[at + 3] = copy_text(diff);
    }
    for (long i = 0; i < (long)(col_count + 1) * 4; i++)
        if (!cells[i]) {
            free_grid(cells, (long)(col_count + 1) * 4);
            snprintf(err, err_size, "Out of memory.");
            return 1;
        }
    print_grid(out, cells, col_count + 1, 4, right, format);
    free_grid(cells, (long)(col_count + 1) * 4);
    return 0;
}
