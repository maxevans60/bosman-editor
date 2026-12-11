/* Edit mode on the command line. The save is read through the schema file, each change is checked against the values
 * the game accepts (the rules below), and the result goes to a new file with every other part byte for byte as it was.
 * Copyright (C) 2026 Bosman Editor authors. GPL v3 or later (LICENSE). */
#include "edit.h"

#include <math.h>
#include <ctype.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "container.h"
#include "dataset.h"
#include "dump.h"
#include "files.h"
#include "search.h"
#include "sections.h"
#include "text.h"
#include "version.h"

/* What a field accepts. RULE_NUMBER: a whole number from min to max (and "none" where the field has a none value).
 * RULE_RATING: a relative attribute byte of a save (the table's save ratings): the player gives the rating the game
 * shows, and the app finds a byte from min to max that gives it. RULE_DATE: a date YYYY-MM-DD with a year from min to
 * max. pair names the staff field that copies a field of a person's contract: the copy changes with the contract.
 * The ranges are those the game itself keeps to in a save, from the research of 11 December 2026 on the original's
 * code (game repo: new game 0x535a80, normalisation 0x538bc0, training 0x8b2be0, sign_contract 0x4cf720):
 * - ability 1 to 200 with the current ability never above the potential; reputations 1 to 10000
 * - the relative attribute bytes -125 to 125; the other attributes and mental values 1 to 20; positions 0 to 20
 * - club reputation 1 to 10000; training facilities (unknown_07f) 1 to 20
 * - finance balance -2,147,483,647 to 17,000,000,000: the game sets no limit, but some readers fail beyond
 * - contract wage 0 to 2,000,000 a week, fees 0 to 500,000,000 (a release clause fee only with a clause), a bonus
 *   none or 0 and up; the end from the start to 10 years after (the game's own contracts are shorter).
 * The contract is the truth: staff.wage is a copy that sign_contract writes, and staff.contract_end is
 *   read only at a new game, so an edit of a person's contract also writes both. */
typedef enum { RULE_NUMBER, RULE_RATING, RULE_DATE } rule_kind;

typedef struct {
    const char *table, *field;
    rule_kind kind;
    long long min, max;
    const char *pair;
} edit_rule;

#define CONTRACTS "contract.dat/contracts"

static const char *const PLAYER_ATTRIBUTES[] = {
    "acceleration", "aggression", "agility", "anticipation", "balance", "bravery", "consistency", "corners",
    "crossing", "decisions", "dirtiness", "dribbling", "finishing", "flair", "free_kicks", "handling", "heading",
    "important_matches", "injury_proneness", "jumping", "leadership", "left_foot", "long_shots", "marking",
    "movement", "natural_fitness", "one_on_ones", "pace", "passing", "penalties", "positioning", "reflexes",
    "right_foot", "stamina", "strength", "tackling", "teamwork", "technique", "throw_ins", "versatility", "vision",
    "work_rate", NULL};
static const char *const PLAYER_POSITIONS[] = {
    "goalkeeper", "sweeper", "defender", "defensive_midfielder", "midfielder", "attacking_midfielder", "attacker",
    "wing_back", "right_side", "left_side", "centre", "free_role", NULL};
static const char *const STAFF_MENTALS[] = {"adaptability", "ambition", "determination", "loyalty", "pressure",
                                            "professionalism", "sportsmanship", "temperament", NULL};

/* The fields with a rule of their own. The attribute, position and mental fields above get theirs in find_rule. */
static const edit_rule RULES[] = {
    {"player", "current_ability", RULE_NUMBER, 1, 200, NULL},
    {"player", "potential_ability", RULE_NUMBER, 1, 200, NULL},
    {"player", "home_reputation", RULE_NUMBER, 1, 10000, NULL},
    {"player", "current_reputation", RULE_NUMBER, 1, 10000, NULL},
    {"player", "world_reputation", RULE_NUMBER, 1, 10000, NULL},
    {"staff", "value", RULE_NUMBER, 0, 500000000, NULL},
    {"non_player", "current_ability", RULE_NUMBER, 1, 200, NULL},
    {"non_player", "potential_ability", RULE_NUMBER, 1, 200, NULL},
    {"non_player", "home_reputation", RULE_NUMBER, 1, 10000, NULL},
    {"non_player", "current_reputation", RULE_NUMBER, 1, 10000, NULL},
    {"non_player", "world_reputation", RULE_NUMBER, 1, 10000, NULL},
    {"club", "reputation", RULE_NUMBER, 1, 10000, NULL},
    {"club", "unknown_07f", RULE_NUMBER, 1, 20, NULL},
    {"finance", "balance", RULE_NUMBER, -2147483647LL, 17000000000LL, NULL},
    {CONTRACTS, "wage", RULE_NUMBER, 0, 2000000, "wage"},
    {CONTRACTS, "signing_on_fee", RULE_NUMBER, 0, 500000000, NULL},
    {CONTRACTS, "release_clause_fee", RULE_NUMBER, 0, 500000000, NULL},
    {CONTRACTS, "goal_bonus", RULE_NUMBER, 0, INT32_MAX, NULL},
    {CONTRACTS, "assist_bonus", RULE_NUMBER, 0, INT32_MAX, NULL},
    {CONTRACTS, "clean_sheet_bonus", RULE_NUMBER, 0, INT32_MAX, NULL},
    {CONTRACTS, "end_date", RULE_DATE, 0, 10, "contract_end"}, /* years after the start (check_row) */
};
/* What --list-edits says about a field whose schema name does not say it. */
static const struct {
    const char *table, *field, *meaning;
} MEANINGS[] = {{"club", "unknown_07f", "training facilities"}};

static int in_list(const char *const *list, const char *name) {
    for (int i = 0; list[i]; i++)
        if (strcmp(list[i], name) == 0)
            return 1;
    return 0;
}

/* The rule of a field, or 0 when Edit mode does not change it. A pair of a staff rule is changed through it. */
static int find_rule(const char *table, const char *field, const schema_table *t, edit_rule *out) {
    for (size_t i = 0; i < sizeof RULES / sizeof RULES[0]; i++)
        if (strcmp(RULES[i].table, table) == 0 && strcmp(RULES[i].field, field) == 0) {
            *out = RULES[i];
            return 1;
        }
    memset(out, 0, sizeof *out);
    out->table = table;
    out->field = field;
    if (strcmp(table, "player") == 0 && in_list(PLAYER_ATTRIBUTES, field)) {
        const schema_field *f = t->save_record ? schema_find_field(t->save_record, field) : NULL;
        if (f && schema_rating_of(t, f)) {
            out->kind = RULE_RATING;
            out->min = -125;
            out->max = 125;
        } else {
            out->kind = RULE_NUMBER;
            out->min = 1;
            out->max = 20;
        }
        return 1;
    }
    if (strcmp(table, "player") == 0 && in_list(PLAYER_POSITIONS, field)) {
        /* 0 is in real saves (a keeper's outfield positions), so a position can go back to it. */
        out->kind = RULE_NUMBER;
        out->min = 0;
        out->max = 20;
        return 1;
    }
    if (strcmp(table, "staff") == 0 && in_list(STAFF_MENTALS, field)) {
        out->kind = RULE_NUMBER;
        out->min = 1;
        out->max = 20;
        return 1;
    }
    return 0;
}

/* ---- Values ---- */

static uint64_t read_le(const unsigned char *p, int size) {
    uint64_t v = 0;
    for (int i = size - 1; i >= 0; i--)
        v = v << 8 | p[i];
    return v;
}

static void write_le(unsigned char *p, uint64_t v, int size) {
    for (int i = 0; i < size; i++)
        p[i] = (unsigned char)(v >> (8 * i) & 0xff);
}

static long long read_int(const schema_field *f, const unsigned char *rec) {
    uint64_t u = read_le(rec + f->offset, f->size);
    switch (f->type) {
    case FIELD_S8: return (int8_t)u;
    case FIELD_S16: return (int16_t)u;
    case FIELD_S32: return (int32_t)u;
    case FIELD_S64: return (int64_t)u;
    default: return (long long)u;
    }
}

/* The range of the field's type. */
static void type_range(const schema_field *f, long long *lo, long long *hi) {
    switch (f->type) {
    case FIELD_S8: *lo = INT8_MIN; *hi = INT8_MAX; break;
    case FIELD_U8: *lo = 0; *hi = UINT8_MAX; break;
    case FIELD_S16: *lo = INT16_MIN; *hi = INT16_MAX; break;
    case FIELD_U16: *lo = 0; *hi = UINT16_MAX; break;
    case FIELD_S32: *lo = INT32_MIN; *hi = INT32_MAX; break;
    case FIELD_U32: *lo = 0; *hi = UINT32_MAX; break;
    case FIELD_S64: *lo = INT64_MIN; *hi = INT64_MAX; break;
    default: *lo = 0; *hi = -1; break;
    }
}

static int is_int_type(field_type t) {
    return t == FIELD_S8 || t == FIELD_U8 || t == FIELD_S16 || t == FIELD_U16 || t == FIELD_S32 || t == FIELD_U32 ||
           t == FIELD_S64;
}

/* A whole number, all of the text. */
static int parse_whole(const char *text, long long *out) {
    const char *p = text;
    if (*p == '-' || *p == '+')
        p++;
    if (*p < '0' || *p > '9')
        return 0;
    long long v = 0;
    for (; *p; p++) {
        if (*p < '0' || *p > '9')
            return 0;
        int d = *p - '0';
        if (v > (INT64_MAX - d) / 10)
            return 0;
        v = v * 10 + d;
    }
    *out = text[0] == '-' ? -v : v;
    return 1;
}

static int leap_year(long y) {
    return (y % 4 == 0 && y % 100 != 0) || y % 400 == 0;
}

/* A date YYYY-MM-DD as the 8 bytes of a date field: the day of the year from 0 (s16), the year (u16) and 1 for a leap
 * year, else 0 (u32), as the app reads dates (text.c). Returns 0 for a text that is no date. */
static int parse_date(const char *text, long *year, unsigned char out[8]) {
    static const int MONTHS[12] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    int n = 0;
    long y = 0, m = 0, d = 0;
    if (strlen(text) != 10 || text[4] != '-' || text[7] != '-')
        return 0;
    for (int i = 0; i < 10; i++)
        if (i != 4 && i != 7 && (text[i] < '0' || text[i] > '9'))
            return 0;
    y = strtol(text, NULL, 10);
    m = strtol(text + 5, NULL, 10);
    d = strtol(text + 8, NULL, 10);
    if (m < 1 || m > 12 || d < 1 || d > MONTHS[m - 1] + (m == 2 && leap_year(y)))
        return 0;
    for (int k = 0; k < m - 1; k++)
        n += MONTHS[k] + (k == 1 && leap_year(y));
    n += (int)d - 1;
    write_le(out, (uint64_t)n, 2);
    write_le(out + 2, (uint64_t)y, 2);
    write_le(out + 4, (uint64_t)leap_year(y), 4);
    *year = y;
    return 1;
}

/* The index of a part of the save's header (not a file inside a merged part) with this name, case ignored, or -1. */
static int header_find(const save_file *f, const char *name) {
    for (int k = 0; k < f->header_parts; k++) {
        const char *a = f->parts[k].name, *b = name;
        while (*a && *b && tolower((unsigned char)*a) == tolower((unsigned char)*b)) {
            a++;
            b++;
        }
        if (!*a && !*b)
            return k;
    }
    return -1;
}

/* ---- The save in work ---- */

typedef struct {
    int part;            /* index in save.parts */
    unsigned char *data; /* the decoded bytes with the changes */
    size_t size;
} changed_part;

typedef struct {
    const schema *s;
    dataset d;
    changed_part *changed;
    int changed_count;
    char *text; /* the lines of the changes, printed only when the file is written */
    size_t text_len, text_cap;
} work;

static void note(work *w, const char *fmt, ...) {
    char line[1024];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(line, sizeof line, fmt, ap);
    va_end(ap);
    size_t n = strlen(line);
    if (w->text_len + n + 1 > w->text_cap) {
        size_t cap = (w->text_cap + n + 1) * 2;
        char *grown = realloc(w->text, cap);
        if (!grown)
            return;
        w->text = grown;
        w->text_cap = cap;
    }
    memcpy(w->text + w->text_len, line, n + 1);
    w->text_len += n;
}

/* The bytes of a part to change: a copy of its decoded bytes, made once. */
static unsigned char *part_for_change(work *w, int part, char *err, size_t err_size) {
    for (int i = 0; i < w->changed_count; i++)
        if (w->changed[i].part == part)
            return w->changed[i].data;
    const unsigned char *data = save_read(&w->d.save, part, err, err_size);
    if (!data)
        return NULL;
    changed_part *grown = realloc(w->changed, (size_t)(w->changed_count + 1) * sizeof *grown);
    if (!grown) {
        snprintf(err, err_size, "Out of memory.");
        return NULL;
    }
    w->changed = grown;
    size_t size = w->d.save.parts[part].size;
    unsigned char *copy = malloc(size ? size : 1);
    if (!copy) {
        snprintf(err, err_size, "Out of memory for the part %s.", w->d.save.parts[part].name);
        return NULL;
    }
    memcpy(copy, data, size);
    w->changed[w->changed_count++] = (changed_part){part, copy, size};
    return copy;
}

/* Where the bytes of a row are: the part and the offset in it. A table of a sectioned part is found through its
 * sections. Returns 1, or 0 with a message in err. */
static int locate_row(work *w, int table, long row, int *part, size_t *offset, char *err, size_t err_size) {
    const dataset_table *t = &w->d.tables[table];
    const char *name = t->table->name;
    const char *slash = strchr(name, '/');
    if (!slash) {
        long r = row;
        for (int k = 0; k < t->present_parts; k++) {
            if (r < t->part_rows[k]) {
                *part = save_find(&w->d.save, t->table->parts[k]);
                *offset = (size_t)r * (size_t)t->record->size;
                return *part >= 0;
            }
            r -= t->part_rows[k];
        }
        snprintf(err, err_size, "The table %s has no row %ld.", name, row);
        return 0;
    }
    /* "<part>/<section>" or "<part>/<group>/<section>" (dataset.h). */
    char part_name[300];
    size_t n = (size_t)(slash - name);
    if (n >= sizeof part_name)
        return 0;
    memcpy(part_name, name, n);
    part_name[n] = 0;
    const char *path = slash + 1, *inner = strchr(path, '/');
    const schema_sectioned_part *sp = schema_find_sectioned(w->s, part_name);
    int p = save_find(&w->d.save, part_name);
    if (!sp || p < 0) {
        snprintf(err, err_size, "The save has no part %s.", part_name);
        return 0;
    }
    const unsigned char *data = save_read(&w->d.save, p, err, err_size);
    if (!data)
        return 0;
    section_list list;
    if (sections_read(sp, data, w->d.save.parts[p].size, &list, err, err_size))
        return 0;
    long r = row;
    int found = 0;
    for (int i = 0; i < list.count && !found; i++) {
        const section_span *x = &list.spans[i];
        if (x->section->kind != SECTION_RECORDS)
            continue;
        int match = inner ? x->group && strncmp(x->group->name, path, (size_t)(inner - path)) == 0 &&
                                x->group->name[inner - path] == 0 && strcmp(x->section->name, inner + 1) == 0
                          : !x->group && strcmp(x->section->name, path) == 0;
        if (!match)
            continue;
        if (r < x->count) {
            *part = p;
            *offset = x->offset + (size_t)r * (size_t)x->section->record->size;
            found = 1;
        } else {
            r -= x->count;
        }
    }
    sections_free(&list);
    if (!found)
        snprintf(err, err_size, "The table %s has no row %ld.", name, row);
    return found;
}

/* The bytes of a row as they stand with the changes made so far. */
static unsigned char *row_for_change(work *w, int table, long row, char *err, size_t err_size) {
    int part;
    size_t offset;
    if (!locate_row(w, table, row, &part, &offset, err, err_size))
        return NULL;
    unsigned char *data = part_for_change(w, part, err, err_size);
    return data ? data + offset : NULL;
}

static void field_text(work *w, const schema_field *f, const unsigned char *rec, char *out, size_t out_size) {
    field_value(&w->d, f, rec, out, out_size);
}

/* Sets one field of one row to the value. Returns 1, or 0 with a message in err. */
static int set_field(work *w, int table, long row, const schema_field *f, const edit_rule *rule, const char *value,
                     FILE *log, char *err, size_t err_size) {
    const dataset_table *t = &w->d.tables[table];
    const char *tname = t->table->name;
    char label[256], before[128], after[128];
    dataset_label(&w->d, table, row, label, sizeof label);
    unsigned char *rec = row_for_change(w, table, row, err, err_size);
    if (!rec)
        return 0;
    if (dataset_field_is_old(&w->d, table, rec, f)) {
        snprintf(err, err_size, "%s %ld %s holds old bytes that the game does not use, so it cannot be edited.",
                 tname, row, f->name);
        return 0;
    }
    field_text(w, f, rec, before, sizeof before);
    if (rule->kind == RULE_DATE) {
        unsigned char bytes[8];
        long year;
        if (f->type != FIELD_DATE || !parse_date(value, &year, bytes)) {
            snprintf(err, err_size, "%s %s: \"%s\" is not a date. Write it as YYYY-MM-DD.", tname, f->name, value);
            return 0;
        }
        (void)year;
        memcpy(rec + f->offset, bytes, 8);
    } else if (rule->kind == RULE_RATING) {
        const schema_ratings *q = t->table->save_ratings;
        const schema_rating_field *rf = schema_rating_of(t->table, f);
        long long want;
        if (!q || !rf || f->size != 1 || !parse_whole(value, &want) || want < (long long)q->min ||
            want > (long long)q->max) {
            snprintf(err, err_size, "%s %s: give a rating from %.0f to %.0f.", tname, f->name, q ? q->min : 1.0,
                     q ? q->max : 20.0);
            return 0;
        }
        /* The middle byte of those that give the rating with the ability as it stands (the rating rises with the
         * byte), so a small change of the ability in the game does not move the rating at once. */
        unsigned char copy[1024];
        if ((size_t)t->record->size > sizeof copy) {
            snprintf(err, err_size, "%s records are larger than this app works out ratings for.", tname);
            return 0;
        }
        memcpy(copy, rec, (size_t)t->record->size);
        int best = 1000, first = 1000, last = -1000, lo = 1000, hi = -1000;
        for (long long raw = rule->min; raw <= rule->max; raw++) {
            copy[f->offset] = (unsigned char)(int8_t)raw;
            int got = (int)rating_value(q, rf, copy);
            if (got < lo)
                lo = got;
            if (got > hi)
                hi = got;
            if (got == want) {
                if (first == 1000)
                    first = (int)raw;
                last = (int)raw;
            }
        }
        if (first != 1000)
            best = first + (last - first) / 2;
        if (best == 1000) {
            char ability[32];
            field_text(w, q->ability, rec, ability, sizeof ability);
            snprintf(err, err_size, "%s %ld %s: with %s %s the game shows this attribute from %d to %d, so it "
                     "cannot show %lld.", tname, row, f->name, q->ability->name, ability, lo, hi, want);
            return 0;
        }
        snprintf(before, sizeof before, "rating %d", (int)rating_value(q, rf, rec));
        rec[f->offset] = (unsigned char)(int8_t)best;
    } else {
        long long v, lo, hi;
        type_range(f, &lo, &hi);
        if (!is_int_type(f->type) || f->count != 1) {
            snprintf(err, err_size, "%s %s is not a number field.", tname, f->name);
            return 0;
        }
        if (strcmp(value, "none") == 0 && f->has_none) {
            v = f->none_value;
        } else if (!parse_whole(value, &v)) {
            snprintf(err, err_size, "%s %s: \"%s\" is not a whole number.", tname, f->name, value);
            return 0;
        } else if (v < rule->min || v > rule->max || v < lo || v > hi) {
            snprintf(err, err_size, "%s %s: %lld is outside the values the game accepts, %lld to %lld%s.", tname,
                     f->name, v, rule->min > lo ? rule->min : lo, rule->max < hi ? rule->max : hi,
                     f->has_none ? ", or none" : "");
            return 0;
        }
        write_le(rec + f->offset, (uint64_t)v, f->size);
    }
    if (rule->kind == RULE_RATING)
        snprintf(after, sizeof after, "rating %d", (int)rating_value(t->table->save_ratings,
                                                                    schema_rating_of(t->table, f), rec));
    else
        field_text(w, f, rec, after, sizeof after);
    (void)log;
    note(w, "%s %ld%s%s%s %s: %s -> %s\n", tname, row, label[0] ? " (" : "", label, label[0] ? ")" : "",
                f->name, before, after);
    return 1;
}

/* One change, with the contract field that holds the same value. */
static int apply_change(work *w, const edit_change *c, FILE *log, char *err, size_t err_size) {
    int table = dataset_find_table(&w->d, c->table);
    if (table < 0 || !w->d.tables[table].record) {
        snprintf(err, err_size, "The save has no table %s. --tables lists the tables.", c->table);
        return 0;
    }
    const dataset_table *t = &w->d.tables[table];
    if (c->row < 0 || c->row >= t->rows) {
        snprintf(err, err_size, "The table %s has %ld rows, so it has no row %ld.", c->table, t->rows, c->row);
        return 0;
    }
    const schema_field *f = schema_find_field(t->record, c->field);
    edit_rule rule;
    if (!f || !find_rule(c->table, c->field, t->table, &rule)) {
        snprintf(err, err_size, "Edit mode does not change %s %s. --list-edits lists the fields it changes.",
                 c->table, c->field);
        return 0;
    }
    if (!set_field(w, table, c->row, f, &rule, c->value, log, err, err_size))
        return 0;
    if (!rule.pair)
        return 1;
    /* The staff copy of a person's contract: only for the contract that the person's contract link names (the game's
     * table of a person's contracts, filled at the load; a loan contract is not it). */
    int people = dataset_find_table(&w->d, "staff");
    const schema_field *link = people >= 0 ? dataset_virtual_field(&w->d, people, "contract") : NULL;
    const schema_field *who = schema_find_field(t->record, "staff");
    const unsigned char *rec = dataset_row(&w->d, table, c->row, err, err_size);
    if (!link || !who || !rec)
        return 1;
    int32_t person = dataset_link(&w->d, table, c->row, rec, who);
    if (person < 0 || person >= w->d.tables[people].rows)
        return 1;
    const unsigned char *prec = dataset_row(&w->d, people, person, err, err_size);
    if (!prec || dataset_link(&w->d, people, person, prec, link) != (int32_t)c->row)
        return 1;
    const schema_field *g = schema_find_field(w->d.tables[people].record, rule.pair);
    if (!g)
        return 1;
    edit_rule copy = rule;
    copy.table = "staff";
    copy.field = rule.pair;
    copy.pair = NULL;
    return set_field(w, people, person, g, &copy, c->value, log, err, err_size);
}

/* The checks across the fields of a changed row, after all changes: a player's current ability is not above the
 * potential, and a contract ends on or after its start. Only a change of these fields is checked: the app does not
 * refuse a save for values the game wrote. */
static int check_row(work *w, const edit_change *c, char *err, size_t err_size) {
    int table = dataset_find_table(&w->d, c->table);
    const schema_record *r = w->d.tables[table].record;
    if ((strcmp(c->table, "player") == 0 || strcmp(c->table, "non_player") == 0) &&
        (strcmp(c->field, "current_ability") == 0 || strcmp(c->field, "potential_ability") == 0)) {
        const schema_field *ca = schema_find_field(r, "current_ability"), *pa = schema_find_field(r,
                                                                                                "potential_ability");
        unsigned char *rec = row_for_change(w, table, c->row, err, err_size);
        if (!rec)
            return 0;
        if (ca && pa && is_int_type(ca->type) && is_int_type(pa->type) && read_int(ca, rec) > read_int(pa, rec)) {
            snprintf(err, err_size, "%s %ld: the current ability %lld would be above the potential ability "
                     "%lld, which the game never allows. Change both.", c->table, c->row, read_int(ca, rec), read_int(pa, rec));
            return 0;
        }
    } else if (strcmp(c->table, CONTRACTS) == 0 && strcmp(c->field, "release_clause_fee") == 0) {
        /* The fee counts only with a clause in the contract (a clause byte of 1), and a loan has none. */
        static const char *const CLAUSES[] = {"clause_non_promotion", "clause_minimum_fee", "clause_non_playing",
                                              "clause_relegation", "clause_manager_job"};
        unsigned char *rec = row_for_change(w, table, c->row, err, err_size);
        const schema_field *tf = schema_find_field(r, "type_and_flags");
        if (!rec)
            return 0;
        int any = 0;
        for (int k = 0; k < 5; k++) {
            const schema_field *f = schema_find_field(r, CLAUSES[k]);
            any |= f && rec[f->offset] == 1;
        }
        if (!any || (tf && (rec[tf->offset] & 0x3f) == 6)) {
            snprintf(err, err_size, "%s %ld: the contract has no release clause, so the game would not use a fee.",
                     CONTRACTS, c->row);
            return 0;
        }
    } else if (strcmp(c->table, CONTRACTS) == 0 && strcmp(c->field, "end_date") == 0) {
        const schema_field *start = schema_find_field(r, "start_date"), *end = schema_find_field(r, "end_date");
        unsigned char *rec = row_for_change(w, table, c->row, err, err_size);
        if (!rec)
            return 0;
        if (start && end && start->type == FIELD_DATE && end->type == FIELD_DATE) {
            long sy = (long)read_le(rec + start->offset + 2, 2), ey = (long)read_le(rec + end->offset + 2, 2);
            long sd = (int16_t)read_le(rec + start->offset, 2), ed = (int16_t)read_le(rec + end->offset, 2);
            if (ey > sy + 10) {
                snprintf(err, err_size, "%s %ld: the contract would run from %ld to %ld. Bosman Editor takes an end "
                         "at most 10 years after the start.", CONTRACTS, c->row, sy, ey);
                return 0;
            }
            if (ey < sy || (ey == sy && ed < sd)) {
                char a[32], b[32];
                date_text(rec + start->offset, a, sizeof a);
                date_text(rec + end->offset, b, sizeof b);
                snprintf(err, err_size, "%s %ld: the contract would end on %s, before it starts on %s.", CONTRACTS,
                         c->row, b, a);
                return 0;
            }
        }
    }
    return 1;
}

/* ---- The player move ---- */

static const changed_part *changed_of(const work *w, int part);

/* The bytes of a row as they stand with the changes made so far, for reading: the changed copy of its part when there
 * is one, else the save's own bytes (no copy is made). */
static const unsigned char *row_now(work *w, int table, long row, char *err, size_t err_size) {
    int part;
    size_t offset;
    if (!locate_row(w, table, row, &part, &offset, err, err_size))
        return NULL;
    const changed_part *c = changed_of(w, part);
    if (c)
        return c->data + offset;
    const unsigned char *data = save_read(&w->d.save, part, err, err_size);
    return data ? data + offset : NULL;
}

static int32_t link_at(const unsigned char *rec, const schema_field *f, int k) {
    return (int32_t)read_le(rec + f->offset + 4 * k, 4);
}

static void set_link(unsigned char *rec, const schema_field *f, int k, int32_t v) {
    write_le(rec + f->offset + 4 * k, (uint32_t)v, 4);
}

/* The tables and fields a move reads and writes, found once. The rows of the club table's first part (club.dat) are
 * the clubs; the rows of its later parts are national teams, whose squads a move leaves as they are. */
typedef struct {
    int people, clubs_table, contracts, offers, held_offers, promises, decisions;
    long clubs, players;
    const schema_field *s_club, *s_job, *s_player;
    const schema_field *c_nation, *c_squad, *c_team;
    const schema_field *k_staff, *k_club, *k_flags, *k_transfer, *k_status;
    const schema_field *o_staff, *h_staff, *p_player, *d_staff;
} move_fields;

static const schema_field *field_of(const dataset *d, int table, const char *name, field_type type, int count) {
    if (table < 0 || !d->tables[table].record)
        return NULL;
    const schema_field *f = schema_find_field(d->tables[table].record, name);
    return f && f->type == type && (count ? f->count == count : f->count >= 1) ? f : NULL;
}

/* A section table and its staff link, or -1 when the save has no such table (an older part). */
static int section_link(const dataset *d, const char *table, const char *field, const schema_field **out) {
    int t = dataset_find_table(d, table);
    *out = field_of(d, t, field, FIELD_LINK, 1);
    return *out ? t : -1;
}

static int find_move_fields(const dataset *d, move_fields *m, char *err, size_t err_size) {
    memset(m, 0, sizeof *m);
    m->people = dataset_find_table(d, "staff");
    m->clubs_table = dataset_find_table(d, "club");
    m->contracts = dataset_find_table(d, CONTRACTS);
    m->s_club = field_of(d, m->people, "club", FIELD_LINK, 1);
    m->s_job = field_of(d, m->people, "club_job", FIELD_S8, 1);
    m->s_player = field_of(d, m->people, "player", FIELD_LINK, 1);
    m->c_nation = field_of(d, m->clubs_table, "nation", FIELD_LINK, 1);
    m->c_squad = field_of(d, m->clubs_table, "squad", FIELD_LINK, 0);
    m->c_team = field_of(d, m->clubs_table, "team", FIELD_LINK, 0);
    m->k_staff = field_of(d, m->contracts, "staff", FIELD_LINK, 1);
    m->k_club = field_of(d, m->contracts, "club", FIELD_LINK, 1);
    m->k_flags = field_of(d, m->contracts, "type_and_flags", FIELD_U8, 1);
    m->k_transfer = field_of(d, m->contracts, "transfer_status", FIELD_U8, 1);
    m->k_status = field_of(d, m->contracts, "squad_status_and_fluency", FIELD_U8, 1);
    if (!m->s_club || !m->s_job || !m->s_player || !m->c_nation || !m->c_squad || !m->c_team || !m->k_staff ||
        !m->k_club || !m->k_flags || !m->k_transfer || !m->k_status) {
        snprintf(err, err_size, "This save or schema file lacks the squads, staff records or contracts that a move "
                 "changes, so the app cannot move players in it.");
        return 0;
    }
    const dataset_table *ct = &d->tables[m->clubs_table];
    m->clubs = ct->present_parts > 0 ? ct->part_rows[0] : 0;
    int players = dataset_find_table(d, "player");
    m->players = players >= 0 ? d->tables[players].rows : 0;
    m->offers = section_link(d, "contract.dat/offers", "staff", &m->o_staff);
    m->held_offers = section_link(d, "contract.dat/held_offers", "staff", &m->h_staff);
    m->promises = section_link(d, "contract.dat/squad_status_offers", "player", &m->p_player);
    m->decisions = section_link(d, "contract.dat/decision_dates", "staff", &m->d_staff);
    return 1;
}

/* The first row of a section table whose link names the person, or -1. */
static long row_naming(work *w, int table, const schema_field *f, int32_t person) {
    if (table < 0)
        return -1;
    char why[256];
    for (long r = 0; r < w->d.tables[table].rows; r++) {
        const unsigned char *rec = dataset_row(&w->d, table, r, why, sizeof why);
        if (rec && link_at(rec, f, 0) == person)
            return r;
    }
    return -1;
}

static void row_label(work *w, int table, long row, char *out, size_t out_size) {
    char name[200];
    dataset_label(&w->d, table, row, name, sizeof name);
    snprintf(out, out_size, "%s %ld%s%s%s", w->d.tables[table].table->name, row, name[0] ? " (" : "", name,
             name[0] ? ")" : "");
}

/* One move, checked against everything that would make the game see the player twice or not at all. Returns 1, or 0
 * with a message in err. Nothing is changed before every check has passed. */
static int apply_move(work *w, const move_fields *m, const edit_move *mv, const edit_move *earlier, int earlier_count,
                      char *err, size_t err_size) {
    const dataset_table *people = &w->d.tables[m->people], *clubs = &w->d.tables[m->clubs_table];
    if (mv->staff < 0 || mv->staff >= people->rows) {
        snprintf(err, err_size, "The table staff has %ld rows, so it has no row %ld.", people->rows, mv->staff);
        return 0;
    }
    if (mv->club < 0 || mv->club >= clubs->rows) {
        snprintf(err, err_size, "The table club has %ld rows, so it has no row %ld.", clubs->rows, mv->club);
        return 0;
    }
    char who[300], to[300];
    row_label(w, m->people, mv->staff, who, sizeof who);
    row_label(w, m->clubs_table, mv->club, to, sizeof to);
    if (mv->club >= m->clubs) {
        snprintf(err, err_size, "%s is a national team. A move takes a player to a club; national teams pick their "
                 "own squads.", to);
        return 0;
    }
    for (int i = 0; i < earlier_count; i++)
        if (earlier[i].staff == mv->staff) {
            snprintf(err, err_size, "%s is moved more than once. Give one move for each player.", who);
            return 0;
        }
    const unsigned char *srec = row_now(w, m->people, mv->staff, err, err_size);
    if (!srec)
        return 0;
    int32_t player = link_at(srec, m->s_player, 0), from = link_at(srec, m->s_club, 0);
    int job = (int8_t)srec[m->s_job->offset];
    if (player < 0 || player >= m->players) {
        snprintf(err, err_size, "%s is not a player. A move takes players only.", who);
        return 0;
    }
    if (from < 0 || from >= m->clubs) {
        snprintf(err, err_size, "%s has no club. A move takes a player under contract at a club.", who);
        return 0;
    }
    if (job != 11) {
        snprintf(err, err_size, job == 12 || job == 13 || job == 15
                                    ? "%s is also the manager, assistant manager or a coach of his club. A move takes "
                                      "players only."
                                    : "%s does not have the job of a player at his club. A move takes players only.",
                 who);
        return 0;
    }
    /* His contracts: one that is not a loan, and no loan. */
    const dataset_table *ct = &w->d.tables[m->contracts];
    long main_row = -1, loan_row = -1, other = -1;
    for (long r = 0; r < ct->rows; r++) {
        const unsigned char *rec = dataset_row(&w->d, m->contracts, r, err, err_size);
        if (!rec)
            return 0;
        if (link_at(rec, m->k_staff, 0) != (int32_t)mv->staff)
            continue;
        if ((rec[m->k_flags->offset] & 0x3f) == 6) {
            if (loan_row < 0)
                loan_row = r;
        } else if (main_row < 0) {
            main_row = r;
        } else if (other < 0) {
            other = r;
        }
    }
    if (loan_row >= 0) {
        snprintf(err, err_size, "%s is on loan (contract row %ld). Move him once the loan has ended in the game.", who,
                 loan_row);
        return 0;
    }
    if (main_row < 0) {
        snprintf(err, err_size, "%s has no contract, so the game would not keep him at the new club.", who);
        return 0;
    }
    if (other >= 0) {
        snprintf(err, err_size, "%s has two contracts that are not loans (rows %ld and %ld), so the app cannot tell "
                 "which one to move.", who, main_row, other);
        return 0;
    }
    const unsigned char *krec = row_now(w, m->contracts, main_row, err, err_size);
    if (!krec)
        return 0;
    int32_t contract_club = link_at(krec, m->k_club, 0);
    int reserve = (krec[m->k_flags->offset] & 0x40) != 0;
    if (!reserve && contract_club != from) {
        char a[300];
        if (contract_club >= 0 && contract_club < clubs->rows)
            row_label(w, m->clubs_table, contract_club, a, sizeof a);
        else
            snprintf(a, sizeof a, "no club");
        snprintf(err, err_size, "%s: his staff record names club %d and his contract (row %ld) names %s, so the save "
                 "does not agree on his club.", who, from, main_row, a);
        return 0;
    }
    /* Business the game has open with him: it would sign him or promise him a place at a club after the move. */
    long r = row_naming(w, m->offers, m->o_staff, (int32_t)mv->staff);
    long held = row_naming(w, m->held_offers, m->h_staff, (int32_t)mv->staff);
    if (r >= 0 || held >= 0) {
        snprintf(err, err_size, "%s has a contract offer open in the game (contract.dat/%s row %ld). Move him once the "
                 "game has settled it.", who, r >= 0 ? "offers" : "held_offers", r >= 0 ? r : held);
        return 0;
    }
    if ((r = row_naming(w, m->decisions, m->d_staff, (int32_t)mv->staff)) >= 0) {
        snprintf(err, err_size, "The game waits for a decision of %s on an offer (contract.dat/decision_dates row %ld). "
                 "Move him once the game has settled it.", who, r);
        return 0;
    }
    if ((r = row_naming(w, m->promises, m->p_player, (int32_t)mv->staff)) >= 0) {
        snprintf(err, err_size, "%s has a promise of squad status open in the game (contract.dat/squad_status_offers "
                 "row %ld). Move him once the game has settled it.", who, r);
        return 0;
    }
    /* The new club, and every squad that holds him. */
    const unsigned char *trec = row_now(w, m->clubs_table, mv->club, err, err_size);
    if (!trec)
        return 0;
    if (link_at(trec, m->c_nation, 0) < 0) {
        snprintf(err, err_size, "%s has no nation. The game takes players out of such a club when it loads the save.",
                 to);
        return 0;
    }
    for (int k = 0; k < m->c_squad->count; k++)
        if (link_at(trec, m->c_squad, k) == (int32_t)mv->staff) {
            snprintf(err, err_size, "%s holds %s in its squad already (place %d). The move would put him in one squad "
                     "twice, which stops the game at the next match with the match_man..cpp 1225 box.", to, who,
                     k + 1);
            return 0;
        }
    if (from == (int32_t)mv->club && contract_club == (int32_t)mv->club) {
        snprintf(err, err_size, "%s plays for %s already.", who, to);
        return 0;
    }
    int place = -1;
    for (int k = 0; k < m->c_squad->count && place < 0; k++)
        if (link_at(trec, m->c_squad, k) == -1)
            place = k;
    if (place < 0) {
        snprintf(err, err_size, "The squad of %s is full: it holds %d players. Make room in the game first.", to,
                 m->c_squad->count);
        return 0;
    }
    /* Every check has passed: the changes. */
    char left[300];
    row_label(w, m->clubs_table, from, left, sizeof left);
    for (long c = 0; c < m->clubs; c++) {
        const unsigned char *rec = row_now(w, m->clubs_table, c, err, err_size);
        if (!rec)
            return 0;
        int holds = 0;
        for (int k = 0; k < m->c_squad->count; k++)
            holds |= link_at(rec, m->c_squad, k) == (int32_t)mv->staff;
        for (int k = 0; k < m->c_team->count; k++)
            holds |= link_at(rec, m->c_team, k) == (int32_t)mv->staff;
        if (!holds)
            continue;
        unsigned char *wrec = row_for_change(w, m->clubs_table, c, err, err_size);
        if (!wrec)
            return 0;
        for (int k = 0; k < m->c_squad->count; k++)
            if (link_at(wrec, m->c_squad, k) == (int32_t)mv->staff)
                set_link(wrec, m->c_squad, k, -1);
        for (int k = 0; k < m->c_team->count; k++)
            if (link_at(wrec, m->c_team, k) == (int32_t)mv->staff)
                set_link(wrec, m->c_team, k, -1);
    }
    unsigned char *wrec = row_for_change(w, m->clubs_table, mv->club, err, err_size);
    unsigned char *wstaff = wrec ? row_for_change(w, m->people, mv->staff, err, err_size) : NULL;
    unsigned char *wcontract = wstaff ? row_for_change(w, m->contracts, main_row, err, err_size) : NULL;
    if (!wcontract)
        return 0;
    set_link(wrec, m->c_squad, place, (int32_t)mv->staff);
    set_link(wstaff, m->s_club, 0, (int32_t)mv->club);
    set_link(wcontract, m->k_club, 0, (int32_t)mv->club);
    wcontract[m->k_flags->offset] &= 0xbf;      /* not a reserve of the new club */
    wcontract[m->k_transfer->offset] = 0;       /* not listed for transfer or loan */
    wcontract[m->k_status->offset] &= 0x0f;     /* no squad status yet; the fluency stays */
    note(w, "move %s: %s -> %s, squad place %d\n", who, left, to, place + 1);
    return 1;
}

/* The moves as the new file holds them: each player is in one squad of a club, the new club's, in one place, and in no
 * other club's first team; his staff record and his contract name the new club, and the contract is no reserve's.
 * Returns 1, or 0 with a message in err. */
static int check_moves(dataset *d, const edit_move *moves, int count, char *err, size_t err_size) {
    move_fields m;
    if (!find_move_fields(d, &m, err, err_size))
        return 0;
    const schema_field *link = dataset_virtual_field(d, m.people, "contract");
    if (!link) {
        snprintf(err, err_size, "The new file holds no contract links, so the moves cannot be checked. It was not "
                 "kept.");
        return 0;
    }
    for (int i = 0; i < count; i++) {
        int32_t who = (int32_t)moves[i].staff;
        int places = 0, here = 0, teams = 0;
        for (long c = 0; c < m.clubs; c++) {
            const unsigned char *rec = dataset_row(d, m.clubs_table, c, err, err_size);
            if (!rec)
                return 0;
            for (int k = 0; k < m.c_squad->count; k++)
                if (link_at(rec, m.c_squad, k) == who) {
                    places++;
                    here += c == moves[i].club;
                }
            for (int k = 0; k < m.c_team->count; k++)
                teams += c != moves[i].club && link_at(rec, m.c_team, k) == who;
        }
        const unsigned char *srec = dataset_row(d, m.people, who, err, err_size);
        int32_t main_row = srec ? dataset_link(d, m.people, who, srec, link) : -1;
        const unsigned char *krec = main_row >= 0 ? dataset_row(d, m.contracts, main_row, err, err_size) : NULL;
        if (places != 1 || here != 1 || teams || !srec || link_at(srec, m.s_club, 0) != (int32_t)moves[i].club ||
            !krec || link_at(krec, m.k_club, 0) != (int32_t)moves[i].club || (krec[m.k_flags->offset] & 0x40)) {
            snprintf(err, err_size, "The new file does not hold the move of staff %d as the app made it (%d squad "
                     "places, %d first team places at other clubs), so it was not kept.", who, places, teams);
            return 0;
        }
    }
    return 1;
}

/* ---- The edited part ---- */

static int u32_field(const schema_record *r, const char *name, const schema_field **out) {
    *out = schema_find_field(r, name);
    return *out && (*out)->type == FIELD_U32 && (*out)->count == 1;
}

/* The bytes of the edited part: part version 1, the app, the count of edits (one more than the save's own part) and the
 * schema version. */
static unsigned char *edited_part(work *w, size_t *size, char *err, size_t err_size) {
    const schema *s = w->s;
    const schema_record *r = &s->edited_record;
    const schema_field *fv, *fl, *fc, *fs, *fa = schema_find_field(r, "app_release");
    if (!u32_field(r, "part_version", &fv) || !u32_field(r, "length", &fl) || !u32_field(r, "edit_count", &fc) ||
        !u32_field(r, "schema_version", &fs) || !fa || fa->type != FIELD_TEXT) {
        snprintf(err, err_size, "The schema file describes the edited part %s with fields this app does not know.",
                 s->edited_part);
        return NULL;
    }
    uint32_t count = 0;
    int p = header_find(&w->d.save, s->edited_part);
    if (p >= 0) {
        const unsigned char *old = save_read(&w->d.save, p, err, err_size);
        if (!old)
            return NULL;
        size_t n = w->d.save.parts[p].size;
        uint32_t length = n >= 8 ? (uint32_t)read_le(old + 4, 4) : 0;
        if (length <= n && (size_t)fc->offset + 4 <= length)
            count = (uint32_t)read_le(old + fc->offset, 4);
    }
    unsigned char *data = calloc((size_t)r->size, 1);
    if (!data) {
        snprintf(err, err_size, "Out of memory.");
        return NULL;
    }
    write_le(data + fv->offset, 1, 4);
    write_le(data + fl->offset, (uint64_t)r->size, 4);
    size_t n = strlen(BOSMAN_VERSION) < (size_t)fa->size ? strlen(BOSMAN_VERSION) : (size_t)fa->size - 1;
    memcpy(data + fa->offset, BOSMAN_VERSION, n);
    write_le(data + fc->offset, count < UINT32_MAX ? count + 1 : count, 4);
    write_le(data + fs->offset, (uint64_t)s->version, 4);
    *size = (size_t)r->size;
    return data;
}

/* ---- The new file ---- */

size_t rle_encode(const unsigned char *data, size_t size, unsigned char *out) {
    size_t i = 0, n = 0;
    while (i < size) {
        unsigned char b = data[i];
        size_t j = i + 1;
        while (j < size && data[j] == b && j - i < 0x7f)
            j++;
        size_t run = j - i;
        if (run == 1 && b < 0x81) {
            out[n++] = b;
        } else {
            out[n++] = (unsigned char)(0x80 + run);
            out[n++] = b;
        }
        i = j;
    }
    return n;
}

typedef struct {
    int part;                   /* index in save.parts, or -1 for the new edited part */
    uint32_t old_offset;
    const unsigned char *raw;   /* the bytes as the file holds them */
    size_t raw_size;
    unsigned char *owned;
} out_part;

static int cmp_out(const void *a, const void *b) {
    const out_part *x = a, *y = b;
    if (x->part < 0 || y->part < 0)
        return (x->part < 0) - (y->part < 0);
    return x->old_offset < y->old_offset ? -1 : x->old_offset > y->old_offset;
}

static const changed_part *changed_of(const work *w, int part) {
    for (int i = 0; i < w->changed_count; i++)
        if (w->changed[i].part == part)
            return &w->changed[i];
    return NULL;
}

static int write_all(FILE *f, const unsigned char *p, size_t n) {
    while (n) {
        size_t step = n < (64u << 20) ? n : (64u << 20);
        if (fwrite(p, 1, step, f) != step)
            return 0;
        p += step;
        n -= step;
    }
    return 1;
}

/* Writes the container: the header of the save with the new offsets (and the edited part as a new entry when the save
 * has none), then each part in the order of the save. */
static int write_save(work *w, const unsigned char *edited, size_t edited_size, const char *path, char *err,
                      size_t err_size) {
    const schema *s = w->s;
    save_file *f = &w->d.save;
    int edited_at = header_find(f, s->edited_part); /* a merged file of the name is not the part */
    int count = f->header_parts + (edited_at < 0);
    if (count > s->max_entries) {
        snprintf(err, err_size, "The save holds %d parts, the most a save can hold, so the edited part does not fit.",
                 f->header_parts);
        return 0;
    }
    out_part *parts = calloc((size_t)count, sizeof *parts);
    unsigned char *header = malloc((size_t)s->save_header_size);
    int ok = 0;
    FILE *out = NULL;
    if (!parts || !header) {
        snprintf(err, err_size, "Out of memory.");
        goto done;
    }
    memcpy(header, f->blob, (size_t)s->save_header_size);
    for (int k = 0; k < count; k++) {
        out_part *o = &parts[k];
        o->part = k < f->header_parts ? k : -1;
        const unsigned char *data = NULL;
        size_t size = 0;
        if (o->part >= 0) {
            o->old_offset = f->parts[k].offset;
            const changed_part *c = changed_of(w, k);
            if (k == edited_at) {
                data = edited;
                size = edited_size;
            } else if (c) {
                data = c->data;
                size = c->size;
            } else {
                o->raw = f->blob + f->parts[k].offset;
                o->raw_size = f->parts[k].raw_length;
                continue;
            }
        } else {
            data = edited;
            size = edited_size;
        }
        if (f->compressed) {
            o->owned = malloc(size * 2 + 1);
            if (!o->owned) {
                snprintf(err, err_size, "Out of memory.");
                goto done;
            }
            o->raw_size = rle_encode(data, size, o->owned);
            o->raw = o->owned;
        } else {
            o->raw = data;
            o->raw_size = size;
        }
    }
    /* The header: the part count, then for each part its offset and size, and the name of a new part. */
    const schema_field *fn = schema_find_field(&s->save_header, "part_count");
    const schema_field *eo = schema_find_field(&s->save_entry, "offset");
    const schema_field *es = schema_find_field(&s->save_entry, "size");
    const schema_field *en = schema_find_field(&s->save_entry, "name");
    write_le(header + fn->offset, (uint64_t)count, 4);
    out_part *order = malloc((size_t)count * sizeof *order);
    if (!order) {
        snprintf(err, err_size, "Out of memory.");
        goto done;
    }
    memcpy(order, parts, (size_t)count * sizeof *order);
    qsort(order, (size_t)count, sizeof *order, cmp_out);
    uint64_t at = (uint64_t)s->save_header_size;
    for (int k = 0; k < count; k++) {
        int index = order[k].part >= 0 ? order[k].part : f->header_parts;
        unsigned char *e = header + s->entries_offset + (size_t)index * (size_t)s->save_entry.size;
        if (at > UINT32_MAX) {
            free(order);
            snprintf(err, err_size, "The edited save would be larger than 4 GB, which the game cannot load.");
            goto done;
        }
        if (order[k].part < 0) {
            memset(e, 0, (size_t)s->save_entry.size);
            memcpy(e + en->offset, s->edited_part, strlen(s->edited_part));
            write_le(e + es->offset, (uint64_t)edited_size, 4);
        } else if (order[k].part == edited_at) {
            write_le(e + es->offset, (uint64_t)edited_size, 4);
        } else {
            const changed_part *c = changed_of(w, order[k].part);
            if (c)
                write_le(e + es->offset, (uint64_t)c->size, 4);
        }
        write_le(e + eo->offset, at, 4);
        at += order[k].raw_size;
    }
    if (at > UINT32_MAX) {
        free(order);
        snprintf(err, err_size, "The edited save would be larger than 4 GB, which the game cannot load.");
        goto done;
    }
    int made = create_new_file(path);
    if (made) {
        free(order);
        snprintf(err, err_size, "The file %s cannot be made in that folder.", path);
        goto done;
    }
    out = open_write(path);
    int good = out && write_all(out, header, (size_t)s->save_header_size);
    for (int k = 0; good && k < count; k++)
        good = write_all(out, order[k].raw, order[k].raw_size);
    free(order);
    if (out && fclose(out) != 0)
        good = 0;
    out = NULL;
    if (!good) {
        remove_file(path);
        snprintf(err, err_size, "The edited save cannot be written next to %s. Check that the disk has room.", path);
        goto done;
    }
    ok = 1;
done:
    if (parts)
        for (int k = 0; k < count; k++)
            free(parts[k].owned);
    free(parts);
    free(header);
    return ok;
}

/* Opens the new file again and checks each part: the changed ones hold the changes, the others the same bytes. */
static int check_written(work *w, const unsigned char *edited, size_t edited_size, const char *path, char *err,
                         size_t err_size) {
    dataset again;
    char why[1024];
    if (dataset_open_save(&again, w->s, path, why, sizeof why)) {
        snprintf(err, err_size, "The new file does not open again (%s), so it was not kept.", why);
        return 0;
    }
    save_file *a = &again.save, *f = &w->d.save;
    int ok = a->version == f->version, edited_seen = 0;
    for (int k = 0; ok && k < a->header_parts; k++) {
        int is_edited = header_find(a, w->s->edited_part) == k;
        int old = k < f->header_parts ? k : -1;
        if (old >= 0 && !is_edited && strcmp(a->parts[k].name, f->parts[old].name) != 0) {
            ok = 0;
            break;
        }
        const changed_part *c = old >= 0 ? changed_of(w, old) : NULL;
        if (is_edited || c) {
            const unsigned char *data = save_read(a, k, why, sizeof why);
            const unsigned char *want = is_edited ? edited : c->data;
            size_t size = is_edited ? edited_size : c->size;
            ok = data && a->parts[k].size == size && memcmp(data, want, size) == 0;
            edited_seen += is_edited;
        } else {
            ok = old >= 0 && a->parts[k].size == f->parts[old].size &&
                 memcmp(a->blob + a->parts[k].offset, f->blob + f->parts[old].offset, f->parts[old].raw_length) == 0;
        }
    }
    ok = ok && edited_seen == 1 && a->part_count == f->part_count + (header_find(f, w->s->edited_part) < 0);
    dataset_close(&again);
    if (!ok)
        snprintf(err, err_size, "The new file does not hold what the app wrote, so it was not kept.");
    return ok;
}

/* "<folder>/<name> (edited).sav", or "(edited 2)" and on, the first that is not there. */
static char *default_out(const char *in) {
    size_t n = strlen(in);
    size_t stem = n >= 4 && in[n - 4] == '.' && tolower((unsigned char)in[n - 3]) == 's' &&
                          tolower((unsigned char)in[n - 2]) == 'a' && tolower((unsigned char)in[n - 1]) == 'v'
                      ? n - 4
                      : n;
    char *out = malloc(stem + 32);
    if (!out)
        return NULL;
    for (int k = 1; k < 100; k++) {
        memcpy(out, in, stem);
        if (k == 1)
            snprintf(out + stem, 32, " (edited).sav");
        else
            snprintf(out + stem, 32, " (edited %d).sav", k);
        if (path_kind(out) == PATH_NONE)
            return out;
    }
    free(out);
    return NULL;
}

int edit_save(const schema *s, const char *in_path, const char *out_path, const edit_change *changes, int count,
              const edit_move *moves, int move_count, FILE *log, char *written, size_t written_size, char *err,
              size_t err_size) {
    if (!s->edited_part) {
        snprintf(err, err_size, "This schema file comes from a game release before 0.8.4, which does not know the "
                 "edited part. Update the game to 0.8.4 or later to edit saves.");
        return 1;
    }
    if (count <= 0 && move_count <= 0) {
        snprintf(err, err_size, "Give at least one change with --set or one move with --move.");
        return 1;
    }
    work w = {0};
    w.s = s;
    if (dataset_open_save(&w.d, s, in_path, err, err_size))
        return 1;
    int result = 1;
    char *out = out_path ? NULL : default_out(in_path);
    const char *target = out_path ? out_path : out;
    unsigned char *edited = NULL;
    char *tmp = NULL;
    size_t edited_size = 0;
    if (!target) {
        snprintf(err, err_size, "No free name for the edited save next to %s. Give one with --out.", in_path);
        goto done;
    }
    if (path_kind(target) != PATH_NONE) {
        snprintf(err, err_size, "The file %s is there already. Bosman Editor never writes over a file.", target);
        goto done;
    }
    /* The moves first, then the changes: a change of a moved player's contract keeps his new club. */
    if (move_count > 0) {
        move_fields mf;
        if (!find_move_fields(&w.d, &mf, err, err_size))
            goto done;
        for (int i = 0; i < move_count; i++)
            if (!apply_move(&w, &mf, &moves[i], moves, i, err, err_size))
                goto done;
    }
    /* The ratings last, so that each is worked out with the ability that the save will hold. */
    for (int pass = 0; pass < 2; pass++)
        for (int i = 0; i < count; i++) {
            const dataset_table *t = NULL;
            int table = dataset_find_table(&w.d, changes[i].table);
            if (table >= 0)
                t = &w.d.tables[table];
            const schema_field *f = t && t->record ? schema_find_field(t->record, changes[i].field) : NULL;
            int rating = f && t->table->save_ratings && schema_rating_of(t->table, f);
            if (rating != pass)
                continue;
            if (!apply_change(&w, &changes[i], log, err, err_size))
                goto done;
        }
    for (int i = 0; i < count; i++)
        if (!check_row(&w, &changes[i], err, err_size))
            goto done;
    edited = edited_part(&w, &edited_size, err, err_size);
    if (!edited)
        goto done;
    /* The save goes to a temporary name in the same folder, is checked there, and only then takes its name, which a
     * file of that name refuses. A stop half way leaves no save under the new name. */
    tmp = malloc(strlen(target) + 40);
    if (!tmp) {
        snprintf(err, err_size, "Out of memory.");
        goto done;
    }
    snprintf(tmp, strlen(target) + 40, "%s.bosman-%ld.part", target, process_id());
    if (!write_save(&w, edited, edited_size, tmp, err, err_size))
        goto done;
    if (!check_written(&w, edited, edited_size, tmp, err, err_size)) {
        remove_file(tmp);
        goto done;
    }
    if (move_count > 0) {
        dataset again;
        char why[1024];
        int good = 0;
        if (dataset_open_save(&again, s, tmp, why, sizeof why) == 0) {
            good = check_moves(&again, moves, move_count, err, err_size);
            dataset_close(&again);
        } else {
            snprintf(err, err_size, "The new file does not open again (%s), so it was not kept.", why);
        }
        if (!good) {
            remove_file(tmp);
            goto done;
        }
    }
    int moved = move_to_new_name(tmp, target);
    if (moved) {
        remove_file(tmp);
        snprintf(err, err_size, moved == 1 ? "The file %s is there already. Bosman Editor never writes over a file."
                                           : "The edited save cannot take the name %s.", target);
        goto done;
    }
    if (log && w.text)
        fputs(w.text, log);
    snprintf(written, written_size, "%s", target);
    result = 0;
done:
    free(edited);
    free(tmp);
    free(w.text);
    free(out);
    for (int i = 0; i < w.changed_count; i++)
        free(w.changed[i].data);
    free(w.changed);
    dataset_close(&w.d);
    return result;
}

void edit_list_fields(FILE *out, const schema *s) {
    (void)s;
    for (size_t i = 0; i < sizeof RULES / sizeof RULES[0]; i++) {
        const edit_rule *r = &RULES[i];
        const schema_table *t = schema_find_table(s, r->table);
        if (t && (!t->save_record || !schema_find_field(t->save_record, r->field)))
            continue;
        char what[160] = "";
        for (size_t k = 0; k < sizeof MEANINGS / sizeof MEANINGS[0]; k++)
            if (strcmp(MEANINGS[k].table, r->table) == 0 && strcmp(MEANINGS[k].field, r->field) == 0)
                snprintf(what, sizeof what, " (%s)", MEANINGS[k].meaning);
        if (r->kind == RULE_DATE)
            fprintf(out, "%-24s %-22s a date YYYY-MM-DD, from the start to 10 years after%s%s%s\n", r->table, r->field, what,
                    r->pair ? "; also the person's staff." : "", r->pair ? r->pair : "");
        else
            fprintf(out, "%-24s %-22s %lld to %lld%s%s%s%s\n", r->table, r->field, r->min, r->max,
                    strstr(r->field, "bonus") ? " or none" : strstr(r->field, "release") ? ", with a clause" : "",
                    what, r->pair ? "; also the person's staff." : "",
                    r->pair ? r->pair : "");
    }
    const schema_table *player = schema_find_table(s, "player");
    for (int i = 0; PLAYER_ATTRIBUTES[i]; i++) {
        const schema_field *f = player && player->save_record ? schema_find_field(player->save_record,
                                                                                  PLAYER_ATTRIBUTES[i]) : NULL;
        fprintf(out, "%-24s %-22s %s\n", "player", PLAYER_ATTRIBUTES[i],
                f && schema_rating_of(player, f) ? "a rating 1 to 20, as the game shows it" : "1 to 20");
    }
    for (int i = 0; PLAYER_POSITIONS[i]; i++)
        fprintf(out, "%-24s %-22s 0 to 20\n", "player", PLAYER_POSITIONS[i]);
    for (int i = 0; STAFF_MENTALS[i]; i++)
        fprintf(out, "%-24s %-22s 1 to 20\n", "staff", STAFF_MENTALS[i]);
}
