/* Edit mode on the command line. The save is read through the schema file, each change is checked against the values
 * the game accepts (the rules below), and the result goes to a new file with every other part byte for byte as it was.
 * Copyright (C) 2026 Bosman Editor authors. GPL v3 or later (LICENSE). */
#include "edit.h"

#include <errno.h>
#include <math.h>
#include <ctype.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "container.h"
#include "create.h"
#include "dataset.h"
#include "dump.h"
#include "dbcheck.h"
#include "files.h"
#include "names.h"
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
/* The fields with a rule of their own in a database (--database), from the same research and the reads of the
 * 3.9.68 data: a database holds reputations 0 to 200, which a new game multiplies by 50 (0x536e96), its attributes
 * and positions are the ratings 1 to 20 themselves (0 means random), and its staff records hold the wage and the
 * contract end that a new game makes each contract from. The value is not here: a new game works out every value
 * again (the game check of 11 December 2026 found no value of the 3.9.68 data kept). A new game keeps a contract end of the window 1999 to
 * 2010 of a 2001 start, moved by the start year less 2001, and gives a random end in place of one outside it
 * (0x535d81, game tools/recomp/setup_years.py); it keeps training facilities of 1 to 20 and sets others from the
 * reputation (0x829960 step 0x23). A national team's row holds no reputation of 1 to 10000 (3.9.68: -32480 to
 * 32456), so its rows are not edited. */
static const edit_rule DB_RULES[] = {
    {"player", "current_ability", RULE_NUMBER, 1, 200, NULL},
    {"player", "potential_ability", RULE_NUMBER, 1, 200, NULL},
    {"player", "home_reputation", RULE_NUMBER, 1, 200, NULL},
    {"player", "current_reputation", RULE_NUMBER, 1, 200, NULL},
    {"player", "world_reputation", RULE_NUMBER, 1, 200, NULL},
    {"non_player", "current_ability", RULE_NUMBER, 1, 200, NULL},
    {"non_player", "potential_ability", RULE_NUMBER, 1, 200, NULL},
    {"non_player", "home_reputation", RULE_NUMBER, 1, 200, NULL},
    {"non_player", "current_reputation", RULE_NUMBER, 1, 200, NULL},
    {"non_player", "world_reputation", RULE_NUMBER, 1, 200, NULL},
    {"staff", "wage", RULE_NUMBER, 0, 2000000, NULL}, /* a player's: at most 750 x his current reputation (check) */
    {"staff", "contract_end", RULE_DATE, 0, 8, NULL}, /* years after the database's year (check_db_contract) */
    {"club", "reputation", RULE_NUMBER, 1, 10000, NULL},
    {"club", "unknown_07f", RULE_NUMBER, 1, 20, NULL}, /* a new game keeps 1 to 20, and sets others from reputation */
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

/* The rule of a field of a save, or of a database when database is 1, or 0 when Edit mode does not change it. A pair
 * of a staff rule is changed through it. */
static int find_rule(const char *table, const char *field, const schema_table *t, int database, edit_rule *out) {
    const edit_rule *rules = database ? DB_RULES : RULES;
    size_t n = database ? sizeof DB_RULES / sizeof DB_RULES[0] : sizeof RULES / sizeof RULES[0];
    for (size_t i = 0; i < n; i++)
        if (strcmp(rules[i].table, table) == 0 && strcmp(rules[i].field, field) == 0) {
            *out = rules[i];
            return 1;
        }
    memset(out, 0, sizeof *out);
    out->table = table;
    out->field = field;
    if (strcmp(table, "player") == 0 && in_list(PLAYER_ATTRIBUTES, field)) {
        const schema_field *f = t->save_record ? schema_find_field(t->save_record, field) : NULL;
        if (!database && f && schema_rating_of(t, f)) {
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
        /* 0 is in real saves (a keeper's outfield positions), so a position can go back to it. In a database 0 means
         * random, as for the attributes. */
        out->kind = RULE_NUMBER;
        out->min = database ? 1 : 0;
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

/* A changed row of a database. */
typedef struct {
    int table;
    long row;
} changed_row;

typedef struct {
    const schema *s;
    dataset d;
    changed_part *changed;
    int changed_count;
    changed_row *rows; /* a database: the rows changed, to write back to their files */
    int row_count;
    int db_year;       /* a database: the year most of its people joined their club, once worked out, else 0 */
    char *text; /* the lines of the changes, printed only when the file is written */
    size_t text_len, text_cap;
    /* A database with name changes: the new folder holds other name rows and links than the dataset d. */
    int name_changes;
    const edit_change *changes;
    int change_count;
    /* A database with created rows (--create): every table is written whole, in a new layout of the files. */
    int whole;
    create_run *created;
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
    if (!w->d.is_save) {
        /* A database: the table's own copy of its rows, which the new folder gets. */
        dataset_table *t = &w->d.tables[table];
        if (!t->record || row < 0 || row >= t->rows) {
            snprintf(err, err_size, "The table %s has no row %ld.", t->table->name, row);
            return NULL;
        }
        int known = 0;
        for (int i = 0; i < w->row_count && !known; i++)
            known = w->rows[i].table == table && w->rows[i].row == row;
        if (!known) {
            changed_row *grown = realloc(w->rows, (size_t)(w->row_count + 1) * sizeof *grown);
            if (!grown) {
                snprintf(err, err_size, "Out of memory.");
                return NULL;
            }
            w->rows = grown;
            w->rows[w->row_count++] = (changed_row){table, row};
        }
        return t->data + (size_t)row * (size_t)t->record->size;
    }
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
        snprintf(err, err_size, "The %s has no table %s. --tables lists the tables.",
                 w->d.is_save ? "save" : "database", c->table);
        return 0;
    }
    const dataset_table *t = &w->d.tables[table];
    if (c->row < 0 || c->row >= t->rows) {
        snprintf(err, err_size, "The table %s has %ld rows, so it has no row %ld.", c->table, t->rows, c->row);
        return 0;
    }
    const schema_field *f = schema_find_field(t->record, c->field);
    edit_rule rule;
    int database = !w->d.is_save;
    if (database && strcmp(c->table, "staff") == 0 && strcmp(c->field, "value") == 0) {
        snprintf(err, err_size, "A new game works out the value of every person again, so an edit of staff value in "
                 "a database would not last. Edit it in a save of the new game.");
        return 0;
    }
    if (database && strcmp(c->table, "club") == 0 && t->table->database_id_count > 0) {
        /* The rows of the club table's first table id are the clubs; those of the next (nat_club.dat) are the
         * national teams. */
        for (int k = 0; k < t->span_count; k++)
            if (c->row >= t->spans[k].first_row && c->row < t->spans[k].first_row + t->spans[k].rows &&
                t->spans[k].table_id != t->table->database_ids[0]) {
                snprintf(err, err_size, "club %ld is a national team. In a database, Edit mode changes clubs only.",
                         c->row);
                return 0;
            }
    }
    if (!f || !find_rule(c->table, c->field, t->table, database, &rule)) {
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

/* The year of a database: the latest year in which at least 1 % of its people with a club joined it (the 3.9.68
 * data: 2002). The database holds no date of its own, and the 1 % leaves out the few join dates that are typing
 * faults (3.9.68 holds one in 3002). The most common year would not do: 3.9.68 gives 81,434 people the join date
 * 2 January 1996, a filler. 0 when no person with a club has a join date. */
static int database_year(work *w) {
    if (w->db_year)
        return w->db_year;
    int people = dataset_find_table(&w->d, "staff");
    const schema_record *r = people >= 0 ? w->d.tables[people].record : NULL;
    const schema_field *club = r ? schema_find_field(r, "club") : NULL, *joined = r ? schema_find_field(r,
                                                                                                "date_joined") : NULL;
    if (!club || !joined || joined->type != FIELD_DATE)
        return 0;
    static long counts[400]; /* 1901 to 2300 */
    memset(counts, 0, sizeof counts);
    long total = 0;
    const dataset_table *t = &w->d.tables[people];
    for (long i = 0; i < t->rows; i++) {
        const unsigned char *rec = t->data + (size_t)i * (size_t)r->size;
        long year = (long)read_le(rec + joined->offset + 2, 2);
        if ((int32_t)read_le(rec + club->offset, 4) >= 0 && year > 1900 && year <= 2300) {
            counts[year - 1901]++;
            total++;
        }
    }
    for (int k = 399; k >= 0 && !w->db_year; k--)
        if (counts[k] > 0 && counts[k] * 100 >= total)
            w->db_year = 1901 + k;
    return w->db_year;
}

/* The checks of a person's wage and contract end in a database, which a new game makes the contract from: the person
 * has a club, and the end is in the database's year or up to 8 years after it (in a 3.9.68 start of 2001: 2002 to
 * 2010, in the window 1999 to 2010 that a new game keeps, and after the start, which an end within 8 weeks of moves
 * on by a year, 0x4c776d) and on or after the day he joined his club. */
static int check_db_contract(work *w, int table, const edit_change *c, char *err, size_t err_size) {
    const schema_record *r = w->d.tables[table].record;
    const schema_field *club = schema_find_field(r, "club"), *joined = schema_find_field(r, "date_joined"),
                       *end = schema_find_field(r, "contract_end");
    unsigned char *rec = row_for_change(w, table, c->row, err, err_size);
    if (!rec)
        return 0;
    if (!club || (int32_t)read_le(rec + club->offset, 4) < 0) {
        snprintf(err, err_size, "staff %ld has no club, so a new game gives him no contract and no wage.", c->row);
        return 0;
    }
    if (strcmp(c->field, "wage") == 0) {
        /* The first contract of a new game keeps the database wage of a player only when it is at most 15 times his
         * current reputation in the game (0x85eb84), which is 50 times the database's: 750 times the database's.
         * Else it works out a wage of its own. Found in the game check: every edited wage followed this. */
        const schema_field *pl = schema_find_field(r, "player"), *wage = schema_find_field(r, "wage");
        int players = dataset_find_table(&w->d, "player");
        int32_t p = pl ? (int32_t)read_le(rec + pl->offset, 4) : -1;
        if (!wage || players < 0 || p < 0 || p >= w->d.tables[players].rows)
            return 1;
        const schema_record *pr = w->d.tables[players].record;
        const schema_field *cur = schema_find_field(pr, "current_reputation");
        if (!cur || !is_int_type(cur->type))
            return 1;
        long long reputation = read_int(cur, w->d.tables[players].data + (size_t)p * (size_t)pr->size);
        long long v = read_int(wage, rec);
        if (reputation < 1 && v > 0) {
            snprintf(err, err_size, "staff %ld: the player's current reputation is %lld in the database, which a new "
                     "game fills at random, so the app cannot check the wage against it. Set his current_reputation "
                     "as well (player %d).", c->row, reputation, p);
            return 0;
        }
        if (v > 750 * reputation) {
            snprintf(err, err_size, "staff %ld: a new game keeps a player's wage only up to 750 times his current "
                     "reputation in the database, here %lld (player %d current_reputation %lld), and works out a "
                     "wage of its own above it.", c->row, 750 * reputation, p, reputation);
            return 0;
        }
        return 1;
    }
    if (strcmp(c->field, "contract_end") != 0 || !end || end->type != FIELD_DATE)
        return 1;
    long ey = (long)read_le(rec + end->offset + 2, 2), ed = (int16_t)read_le(rec + end->offset, 2);
    int year = database_year(w);
    if (year && (ey < year || ey > year + 8)) {
        snprintf(err, err_size, "staff %ld: the contract would end in %ld. A new game keeps a contract end from %d to "
                 "%d in this database (%d is the latest year in which at least 1 %% of its people joined their club), "
                 "and gives a random end in place of another.", c->row, ey, year, year + 8, year);
        return 0;
    }
    if (joined && joined->type == FIELD_DATE) {
        long jy = (long)read_le(rec + joined->offset + 2, 2), jd = (int16_t)read_le(rec + joined->offset, 2);
        if (jy > 1900 && (ey < jy || (ey == jy && ed < jd))) {
            char a[32], b[32];
            date_text(rec + end->offset, a, sizeof a);
            date_text(rec + joined->offset, b, sizeof b);
            snprintf(err, err_size, "staff %ld: the contract would end on %s, before he joined his club on %s.",
                     c->row, a, b);
            return 0;
        }
    }
    return 1;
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
        if (!w->d.is_save && ca && pa && is_int_type(pa->type) && read_int(pa, rec) < 1) {
            snprintf(err, err_size, "%s %ld: the potential ability is %lld in the database, which a new game fills "
                     "at random, so the app cannot check the current ability against it. Set potential_ability as "
                     "well.", c->table, c->row, read_int(pa, rec));
            return 0;
        }
        if (ca && pa && is_int_type(ca->type) && is_int_type(pa->type) && read_int(ca, rec) > read_int(pa, rec)) {
            snprintf(err, err_size, "%s %ld: the current ability %lld would be above the potential ability "
                     "%lld, which the game never allows. Change both.", c->table, c->row, read_int(ca, rec), read_int(pa, rec));
            return 0;
        }
    } else if (!w->d.is_save && strcmp(c->table, "staff") == 0 &&
               (strcmp(c->field, "wage") == 0 || strcmp(c->field, "contract_end") == 0)) {
        if (!check_db_contract(w, table, c, err, err_size))
            return 0;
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
    const schema_field *k_staff, *k_club, *k_flags, *k_transfer;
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
    if (!m->s_club || !m->s_job || !m->s_player || !m->c_nation || !m->c_squad || !m->c_team || !m->k_staff ||
        !m->k_club || !m->k_flags || !m->k_transfer) {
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
                     "twice, which stops the game with an error box at the next match.", to, who,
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

/* edit_save, or with check_only every check of it and no file: notes then gets the lines the write would print. */
static int save_run(const schema *s, const char *in_path, const char *out_path, const edit_change *changes, int count,
                    const edit_move *moves, int move_count, FILE *log, char *written, size_t written_size,
                    int check_only, char **notes, char *err, size_t err_size) {
    for (int i = 0; i < count; i++)
        if (names_kind(changes[i].field) >= 0) {
            snprintf(err, err_size, "The app changes names in a database only (--database). A save has no room for a "
                     "new name row, and the game's screens read the names it holds.");
            return 1;
        }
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
    char *out = out_path || check_only ? NULL : default_out(in_path);
    const char *target = check_only ? in_path : out_path ? out_path : out;
    unsigned char *edited = NULL;
    char *tmp = NULL;
    size_t edited_size = 0;
    if (!target) {
        snprintf(err, err_size, "No free name for the edited save next to %s. Give one with --out.", in_path);
        goto done;
    }
    if (!check_only && path_kind(target) != PATH_NONE) {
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
    if (check_only) {
        *notes = w.text ? w.text : calloc(1, 1);
        w.text = NULL;
        result = *notes ? 0 : 1;
        if (result)
            snprintf(err, err_size, "Out of memory.");
        goto done;
    }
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

int edit_save(const schema *s, const char *in_path, const char *out_path, const edit_change *changes, int count,
              const edit_move *moves, int move_count, FILE *log, char *written, size_t written_size, char *err,
              size_t err_size) {
    return save_run(s, in_path, out_path, changes, count, moves, move_count, log, written, written_size, 0, NULL, err,
                    err_size);
}

/* ---- The database editor ---- */

static int is_sep_char(char c) {
#ifdef _WIN32
    return c == '/' || c == '\\';
#else
    return c == '/';
#endif
}

/* A copy of the path with no separator at the end. The caller frees. */
static char *path_trimmed(const char *path) {
    size_t n = strlen(path);
    while (n > 1 && is_sep_char(path[n - 1]) && !(n == 3 && path[1] == ':'))
        n--;
    char *p = malloc(n + 1);
    if (p) {
        memcpy(p, path, n);
        p[n] = 0;
    }
    return p;
}

/* The start of the last name of a path with no separator at the end. */
static const char *last_name(const char *path) {
    const char *name = path;
    for (const char *p = path; *p; p++)
        if (is_sep_char(*p))
            name = p + 1;
    return name;
}

static int strncasecmp_ascii(const char *a, const char *b, size_t n) {
    for (size_t i = 0; i < n; i++) {
        int x = tolower((unsigned char)a[i]), y = tolower((unsigned char)b[i]);
        if (x != y || !x)
            return x - y;
    }
    return 0;
}

static int same_name(const char *a, const char *b) {
    while (*a && *b && tolower((unsigned char)*a) == tolower((unsigned char)*b)) {
        a++;
        b++;
    }
    return !*a && !*b;
}

/* "<place>/<name> (<word>)", or "(<word> 2)" and on, the first that is not there (word: "edited" or "fixed"). The place is the folder Databases
 * that holds the database, as the game finds a database one or two levels below a folder of Databases; for another
 * database (the game's own Data folder) it is the game's Databases folder. NULL with a message in err. */
static char *default_db_out(const char *in, const char *word, char *err, size_t err_size) {
    char *path = path_trimmed(in);
    if (!path) {
        snprintf(err, err_size, "Out of memory.");
        return NULL;
    }
    char *place = NULL, *name = NULL;
    /* path is cut at each separator in turn: up[k] is the k-th folder above the database. */
    size_t ends[4];
    int depth = 0;
    for (size_t i = strlen(path); i > 0 && depth < 4; i--)
        if (is_sep_char(path[i - 1]))
            ends[depth++] = i - 1;
    for (int k = 0; k + 1 < depth && k < 3 && !place; k++) {
        /* The folder above ends[k] is path[0 .. ends[k]); its name starts after ends[k + 1]. */
        char *above = malloc(ends[k] + 1);
        if (!above)
            break;
        memcpy(above, path, ends[k]);
        above[ends[k]] = 0;
        if (same_name(last_name(above), "Databases")) {
            place = above;
            const char *start = path + ends[k] + 1;
            size_t n = k ? ends[k - 1] - (ends[k] + 1) : strlen(start);
            name = malloc(n + 1);
            if (name) {
                memcpy(name, start, n);
                name[n] = 0;
            }
        } else {
            free(above);
        }
    }
    if (!place) {
        place = game_databases_folder();
        name = malloc(strlen(last_name(path)) + 1);
        if (name)
            strcpy(name, last_name(path));
        if (!place) {
            snprintf(err, err_size, "The system gives no folder for the game's Databases. Give the new folder with "
                     "--out.");
            free(name);
            free(path);
            return NULL;
        }
    }
    free(path);
    char *out = NULL;
    if (name) {
        size_t room = strlen(place) + strlen(name) + 40;
        out = malloc(room);
        for (int k = 1; out && k < 100; k++) {
            char leaf[300];
            if (k == 1)
                snprintf(leaf, sizeof leaf, "%s (%s)", name, word);
            else
                snprintf(leaf, sizeof leaf, "%s (%s %d)", name, word, k);
            char *full = path_join(place, leaf);
            if (full && path_kind(full) == PATH_NONE) {
                free(out);
                out = full;
                break;
            }
            free(full);
            if (k == 99) {
                free(out);
                out = NULL;
            }
        }
    }
    if (!out)
        snprintf(err, err_size, "No free name for the %s database in %s. Give one with --out.", word, place);
    free(place);
    free(name);
    return out;
}

typedef edit_db_file db_out_file;

void edit_db_files_free(edit_db_file *f, int n) {
    for (int i = 0; i < n; i++) {
        free(f[i].name);
        free(f[i].data);
    }
    free(f);
}

static void db_files_free(db_out_file *f, int n) {
    edit_db_files_free(f, n);
}

static int ends_with_dat(const char *name) {
    size_t n = strlen(name);
    return n > 4 && same_name(name + n - 4, ".dat");
}

edit_db_file *edit_read_db_files(const char *in, int *count, char *err, size_t err_size) {
    folder_entry *entries = NULL;
    int n = 0;
    char why[256];
    *count = 0;
    if (list_folder(in, &entries, &n, why, sizeof why)) {
        snprintf(err, err_size, "The folder %s cannot be read: %s.", in, why);
        return NULL;
    }
    db_out_file *files = calloc((size_t)n + 1, sizeof *files);
    int made = 0, ok = files != NULL;
    for (int i = 0; ok && i < n; i++) {
        if (entries[i].is_folder || !ends_with_dat(entries[i].name))
            continue;
        for (int k = 0; k < made; k++)
            if (same_name(files[k].name, entries[i].name)) {
                snprintf(err, err_size, "The database holds both %s and %s. The game reads only one of them. Keep one and "
                         "try again.", files[k].name, entries[i].name);
                ok = 0;
            }
        if (!ok)
            break;
        char *p = path_join(in, entries[i].name);
        db_out_file *f = &files[made];
        f->data = p ? read_file(p, &f->size, why, sizeof why) : NULL;
        f->name = malloc(strlen(entries[i].name) + 1);
        free(p);
        if (!f->data || !f->name) {
            snprintf(err, err_size, "The database file %s cannot be read: %s.", entries[i].name,
                     f->data ? "out of memory" : why);
            made++;
            ok = 0;
            break;
        }
        strcpy(f->name, entries[i].name);
        made++;
    }
    folder_entries_free(entries, n);
    if (!files) {
        snprintf(err, err_size, "Out of memory.");
        return NULL;
    }
    if (!ok) {
        db_files_free(files, made);
        return NULL;
    }
    *count = made;
    return files;
}

/* The files of the new folder: each .dat file of the database (the files index.dat lists, index.dat, and the other
 * .dat files beside them), with the changed rows written into the bytes of their records. Other files and folders
 * (pictures, tactics, fonts in the game's Data folder) are not database files and stay out. */
/* One span of a table in the new layout of its file. */
typedef struct {
    const dataset_table *t;
    const struct dataset_span *sp;
    long new_offset;
} db_place;

static int cmp_place(const void *a, const void *b) {
    const db_place *x = a, *y = b;
    if (x->sp->offset != y->sp->offset)
        return x->sp->offset < y->sp->offset ? -1 : 1;
    return x->sp->table_id < y->sp->table_id ? -1 : x->sp->table_id > y->sp->table_id;
}

/* The files with every table written whole from the dataset, for a database with created rows: a table that grew
 * moves the tables after it in its file (staff.dat holds staff, non_player and player), so each file that holds a
 * table is laid out again, in the order of its tables, with the bytes between and after them as they were. index.dat
 * gets the new offsets and counts, also of an entry with no records that sits in a file that moved. Returns 1, or 0
 * with a message in err. */
static int db_relayout(work *w, db_out_file *files, int made, char *err, size_t err_size) {
    const schema *s = w->s;
    int n = 0;
    for (int i = 0; i < w->d.table_count; i++)
        n += w->d.tables[i].record ? w->d.tables[i].span_count : 0;
    db_place *places = calloc((size_t)n + 1, sizeof *places);
    if (!places) {
        snprintf(err, err_size, "Out of memory.");
        return 0;
    }
    n = 0;
    for (int i = 0; i < w->d.table_count; i++)
        for (int k = 0; w->d.tables[i].record && k < w->d.tables[i].span_count; k++)
            places[n++] = (db_place){&w->d.tables[i], &w->d.tables[i].spans[k], 0};
    qsort(places, (size_t)n, sizeof *places, cmp_place);
    int ok = 1;
    for (int fi = 0; ok && fi < made; fi++) {
        db_out_file *f = &files[fi];
        size_t need = f->size, used = 0, from = 0;
        int any = 0;
        for (int i = 0; i < n; i++)
            if (same_name(places[i].sp->file, f->name)) {
                any = 1;
                need += (size_t)(places[i].sp->rows - places[i].sp->read_rows) * (size_t)places[i].t->record->size;
            }
        if (!any)
            continue;
        unsigned char *data = malloc(need + 1);
        if (!data) {
            snprintf(err, err_size, "Out of memory.");
            ok = 0;
            break;
        }
        for (int i = 0; ok && i < n; i++) {
            const struct dataset_span *sp = places[i].sp;
            if (!same_name(sp->file, f->name))
                continue;
            size_t size = (size_t)places[i].t->record->size, at = (size_t)sp->offset;
            if (at < from || at > f->size || (f->size - at) / size < (size_t)sp->read_rows) {
                snprintf(err, err_size, "The tables of %s overlap, so the app cannot lay the file out again.",
                         f->name);
                ok = 0;
                break;
            }
            memcpy(data + used, f->data + from, at - from); /* the bytes before the table, as they were */
            used += at - from;
            places[i].new_offset = (long)used;
            memcpy(data + used, places[i].t->data + (size_t)sp->first_row * size, (size_t)sp->rows * size);
            used += (size_t)sp->rows * size;
            from = at + (size_t)sp->read_rows * size;
        }
        if (!ok) {
            free(data);
            break;
        }
        memcpy(data + used, f->data + from, f->size - from);
        used += f->size - from;
        free(f->data);
        f->data = data;
        f->size = used;
    }
    /* index.dat: each entry's offset and count. */
    db_out_file *index = NULL;
    for (int fi = 0; fi < made; fi++)
        if (same_name(files[fi].name, s->index_file))
            index = &files[fi];
    const schema_field *ffile = schema_find_field(&s->index_entry, "file"), *fid = schema_find_field(&s->index_entry,
                                                                                                       "table_id"),
                       *fcount = schema_find_field(&s->index_entry, "count"),
                       *foff = schema_find_field(&s->index_entry, "offset");
    if (ok && (!index || !ffile || !fid || !fcount || !foff ||
               index->size < (size_t)s->index_header.size + (size_t)s->index_entries * (size_t)s->index_entry.size)) {
        snprintf(err, err_size, "The app cannot write the new index of the database.");
        ok = 0;
    }
    for (int k = 0; ok && k < s->index_entries; k++) {
        unsigned char *e = index->data + s->index_header.size + (size_t)k * (size_t)s->index_entry.size;
        int32_t id = (int32_t)read_le(e + fid->offset, 4), count = (int32_t)read_le(e + fcount->offset, 4);
        int32_t offset = (int32_t)read_le(e + foff->offset, 4);
        char name[256];
        size_t len = (size_t)ffile->size < sizeof name - 1 ? (size_t)ffile->size : sizeof name - 1;
        memcpy(name, e + ffile->offset, len);
        name[len] = 0;
        const db_place *own = NULL;
        long moved = 0;
        for (int i = 0; i < n; i++) {
            if (!same_name(places[i].sp->file, name))
                continue;
            if (count > 0 && places[i].sp->table_id == id)
                own = &places[i];
            else if (places[i].sp->offset + places[i].sp->read_rows * places[i].t->record->size <= offset)
                moved += (places[i].sp->rows - places[i].sp->read_rows) * places[i].t->record->size;
        }
        if (own) {
            write_le(e + foff->offset, (uint64_t)(uint32_t)own->new_offset, 4);
            write_le(e + fcount->offset, (uint64_t)(uint32_t)(count + (own->sp->rows - own->sp->read_rows)), 4);
        } else if (moved) {
            write_le(e + foff->offset, (uint64_t)(uint32_t)(offset + moved), 4);
        }
    }
    free(places);
    return ok;
}

static db_out_file *db_files(work *w, const char *in, int *count, char *err, size_t err_size) {
    int made = 0, ok = 1;
    db_out_file *files = edit_read_db_files(in, &made, err, err_size);
    if (!files)
        return NULL;
    if (w->whole) {
        if (!db_relayout(w, files, made, err, err_size)) {
            db_files_free(files, made);
            return NULL;
        }
        *count = made;
        return files;
    }
    /* Each changed row into its file, at the place index.dat gives its records. */
    for (int i = 0; ok && i < w->row_count; i++) {
        const dataset_table *t = &w->d.tables[w->rows[i].table];
        long row = w->rows[i].row;
        size_t size = (size_t)t->record->size;
        const struct dataset_span *sp = NULL;
        for (int k = 0; k < t->span_count; k++)
            if (row >= t->spans[k].first_row && row < t->spans[k].first_row + t->spans[k].rows)
                sp = &t->spans[k];
        db_out_file *f = NULL;
        for (int k = 0; sp && k < made; k++)
            if (same_name(files[k].name, sp->file))
                f = &files[k];
        size_t at = sp ? (size_t)sp->offset + (size_t)(row - sp->first_row) * size : 0;
        if (!sp || !f || at > f->size || f->size - at < size) {
            snprintf(err, err_size, "The app cannot find the bytes of %s %ld in the database files.", t->table->name,
                     row);
            ok = 0;
            break;
        }
        memcpy(f->data + at, t->data + (size_t)row * size, size);
    }
    if (!ok) {
        db_files_free(files, made);
        return NULL;
    }
    *count = made;
    return files;
}

/* Writes the files into the folder, which is there and empty. Returns 1, or 0 with a message in err. */
static int write_db_files(const db_out_file *files, int count, const char *folder, char *err, size_t err_size) {
    for (int i = 0; i < count; i++) {
        char *p = path_join(folder, files[i].name);
        FILE *f = p ? open_write(p) : NULL;
        int ok = f && write_all(f, files[i].data, files[i].size);
        if (f && fclose(f) != 0)
            ok = 0;
        if (!ok) {
            snprintf(err, err_size, "The file %s cannot be written: %s.", p ? p : files[i].name, strerror(errno));
            free(p);
            return 0;
        }
        free(p);
    }
    return 1;
}

/* Removes the files of the list from the folder, then the folder. */
static void remove_db_folder(const db_out_file *files, int count, const char *folder) {
    for (int i = 0; i < count; i++) {
        char *p = path_join(folder, files[i].name);
        if (p)
            remove_file(p);
        free(p);
    }
    remove_folder(folder);
}

/* Reads the new folder back: each file holds the bytes the app wrote. Returns 1, or 0 with a message in err. */
static int check_db_bytes(const db_out_file *files, int count, const char *folder, char *err, size_t err_size) {
    char why[1024];
    for (int i = 0; i < count; i++) {
        char *p = path_join(folder, files[i].name);
        size_t size = 0;
        unsigned char *data = p ? read_file(p, &size, why, sizeof why) : NULL;
        int ok = data && size == files[i].size && memcmp(data, files[i].data, size) == 0;
        free(data);
        free(p);
        if (!ok) {
            snprintf(err, err_size, "The new file %s does not hold what the app wrote, so the folder was not kept.",
                     files[i].name);
            return 0;
        }
    }
    return 1;
}

/* The text of row of the name table of kind in a dataset, "" for none. */
static void name_text_of(dataset *d, int kind, int32_t row, char *out, size_t out_size) {
    char why[200];
    int t = dataset_find_table(d, NAMES_TABLE[kind]);
    out[0] = 0;
    const unsigned char *rec = t >= 0 && row >= 0 && row < d->tables[t].rows ? dataset_row(d, t, row, why, sizeof why)
                                                                             : NULL;
    const schema_field *f = rec ? schema_find_field(d->tables[t].record, "name") : NULL;
    if (f && f->type == FIELD_TEXT) {
        size_t n = (size_t)f->size < out_size - 1 ? (size_t)f->size : out_size - 1;
        memcpy(out, rec + f->offset, n);
        out[n] = 0;
    }
}

/* With name changes: a name table may hold new rows, and the records that link to names other links. A record is the
 * same in every byte but its name links, and each name link names the same text as before, except the names the
 * changes give (checked on their own). A name table keeps its rows with new rows between them. */
static int names_rows_same(work *w, dataset *again, int table) {
    const dataset_table *a = &again->tables[table], *b = &w->d.tables[table];
    if (!a->record || !b->record || a->record->size != b->record->size)
        return (a->record == NULL) == (b->record == NULL);
    size_t size = (size_t)a->record->size;
    int kind = names_kind(a->table->name);
    if (kind >= 0) {
        /* Every old row is there, in its order, with its text and nation; new rows may stand between them. */
        const schema_field *text = schema_find_field(a->record, "name");
        const schema_field *nation = schema_find_field(a->record, "nation_id"), *id = schema_find_field(a->record, "id");
        if (!text || !nation || !id || a->rows < b->rows)
            return 0;
        unsigned char *added = malloc((size_t)a->rows + 1);
        if (!added)
            return 0;
        memset(added, 1, (size_t)a->rows + 1);
        int same = 1;
        long j = 0;
        for (long i = 0; same && i < b->rows; i++, j++) {
            const unsigned char *y = b->data + (size_t)i * size;
            while (j < a->rows && a->rows - j > b->rows - i &&
                   (memcmp(a->data + (size_t)j * size + text->offset, y + text->offset, (size_t)text->size) != 0 ||
                    memcmp(a->data + (size_t)j * size + nation->offset, y + nation->offset, 4) != 0))
                j++;
            const unsigned char *x = a->data + (size_t)j * size;
            same = j < a->rows && memcmp(x + text->offset, y + text->offset, (size_t)text->size) == 0 &&
                   memcmp(x + nation->offset, y + nation->offset, 4) == 0;
            if (same)
                added[j] = 0;
        }
        /* Each new row: its id is its row, and it stands in the run of its nation (a row of its nation above or
         * below it), or its nation had no rows (or is no nation) and it starts no second run. The game indexes one
         * run of rows a nation (0x539750). */
        for (j = 0; same && j < a->rows; j++) {
            if (!added[j])
                continue;
            const unsigned char *x = a->data + (size_t)j * size;
            int32_t rid;
            memcpy(&rid, x + id->offset, 4); /* little endian on every platform the app builds for */
            int above = j > 0 && memcmp(x - size + nation->offset, x + nation->offset, 4) == 0;
            int below = j + 1 < a->rows && memcmp(x + size + nation->offset, x + nation->offset, 4) == 0;
            int had = 0;
            for (long k = 0; !had && k < b->rows; k++)
                had = memcmp(b->data + (size_t)k * size + nation->offset, x + nation->offset, 4) == 0;
            int32_t n;
            memcpy(&n, x + nation->offset, 4);
            /* No nation: at the end of the table, after every old row. */
            int at_end = 1;
            for (long k = j; at_end && k < a->rows; k++)
                at_end = added[k];
            /* A row between two rows of one other nation would split that nation's run. */
            int splits = !above && !below && j > 0 && j + 1 < a->rows &&
                         memcmp(x - size + nation->offset, x + size + nation->offset, 4) == 0;
            /* In its nation's run, that run must be the last one (the run the game indexes). */
            int later_run = 0;
            if (above || below) {
                long k = j + 1;
                while (k < a->rows && memcmp(a->data + (size_t)k * size + nation->offset, x + nation->offset, 4) == 0)
                    k++;
                for (; !later_run && k < a->rows; k++)
                    later_run = memcmp(a->data + (size_t)k * size + nation->offset, x + nation->offset, 4) == 0;
            }
            same = rid == (int32_t)j && !splits && !later_run &&
                   (n < 0 ? at_end || above || below : above || below || !had);
        }
        free(added);
        return same;
    }
    if (a->rows != b->rows)
        return 0;
    const schema_field *links[8];
    int kinds[8], n = 0;
    for (int i = 0; i < a->record->field_count && n < 8; i++) {
        const schema_field *f = &a->record->fields[i];
        int k = f->type == FIELD_LINK && f->target && f->count == 1 ? names_kind(f->target) : -1;
        if (k >= 0) {
            links[n] = f;
            kinds[n++] = k;
        }
    }
    if (n == 0)
        return a->rows == 0 || memcmp(a->data, b->data, (size_t)a->rows * size) == 0;
    /* The names the changes give, by staff row: a bit for each kind. */
    unsigned char *given = NULL;
    if (strcmp(a->table->name, "staff") == 0) {
        given = calloc((size_t)a->rows + 1, 1);
        if (!given)
            return 0;
        for (int i = 0; i < w->change_count; i++) {
            int k = names_kind(w->changes[i].field);
            if (k >= 0 && !w->changes[i].created && w->changes[i].row >= 0 && w->changes[i].row < a->rows)
                given[w->changes[i].row] |= (unsigned char)(1u << k);
        }
        /* A created person had no names before the write: create_check_written checks his names. */
        for (int i = 0; w->created && i < create_count(w->created); i++) {
            long r = create_staff_row(w->created, i);
            if (r >= 0 && r < a->rows)
                given[r] = 0xff;
        }
    }
    int same = 1;
    for (long r = 0; same && r < a->rows; r++) {
        const unsigned char *x = a->data + (size_t)r * size, *y = b->data + (size_t)r * size;
        for (size_t at = 0; at < size; at++) {
            int in_link = 0;
            for (int k = 0; k < n; k++)
                if (at >= (size_t)links[k]->offset && at < (size_t)links[k]->offset + 4)
                    in_link = 1;
            if (!in_link && x[at] != y[at])
                same = 0;
        }
        for (int k = 0; same && k < n; k++) {
            if (given && strcmp(links[k]->name, NAMES_TABLE[kinds[k]]) == 0 && (given[r] >> kinds[k] & 1))
                continue;
            char now[64], was[64];
            name_text_of(again, kinds[k], dataset_link(again, table, r, x, links[k]), now, sizeof now);
            name_text_of(&w->d, kinds[k], dataset_link(&w->d, table, r, y, links[k]), was, sizeof was);
            if (strcmp(now, was) != 0)
                same = 0;
        }
    }
    free(given);
    return same;
}

/* The whole database check of the new files finds no fault that the database itself does not hold. Returns 1, or 0
 * with a message in err. */
static int db_adds_no_fault(const schema *s, const char *in, edit_db_file *files, int file_count, char *err,
                            size_t err_size) {
    int n = 0, ok = 0;
    char why[1024], text[400];
    dbcheck_report before = {0}, after = {0};
    edit_db_file *source = edit_read_db_files(in, &n, why, sizeof why);
    if (!source || dbcheck_files(s, source, n, in, &before, why, sizeof why) ||
        dbcheck_files(s, files, file_count, in, &after, why, sizeof why)) {
        snprintf(err, err_size, "The whole database check cannot run on the changes: %s", why);
    } else if (dbcheck_added_fault(&before, &after, text, sizeof text)) {
        snprintf(err, err_size, "The changes would add a fault to the database, so the app does not write them: %s",
                 text);
    } else {
        ok = 1;
    }
    if (source)
        edit_db_files_free(source, n);
    dbcheck_report_free(&before);
    dbcheck_report_free(&after);
    return ok;
}

/* The folder opens as a database with the rows of the edited database. Returns 1, or 0 with a message in err. */
static int check_db_written(void *ctx, const char *folder, char *err, size_t err_size) {
    work *w = ctx;
    char why[1024];
    dataset again;
    if (dataset_open_database(&again, w->s, folder, why, sizeof why)) {
        snprintf(err, err_size, "The new folder does not open as a database (%s), so it was not kept.", why);
        return 0;
    }
    int ok = again.table_count == w->d.table_count;
    for (int i = 0; ok && i < again.table_count; i++) {
        const dataset_table *a = &again.tables[i], *b = &w->d.tables[i];
        if (w->name_changes)
            ok = names_rows_same(w, &again, i);
        else
            ok = a->rows == b->rows && (a->record == NULL) == (b->record == NULL) &&
                 (!a->record || a->rows == 0 ||
                  memcmp(a->data, b->data, (size_t)a->rows * (size_t)a->record->size) == 0);
        if (!ok && getenv("BOSMAN_DEBUG"))
            fprintf(stderr, "differs: %s rows %ld %ld\n", a->table->name, a->rows, b->rows);
    }
    /* Each person holds the name he was given, read through the new folder's own tables. */
    for (int i = 0; ok && w->name_changes && i < w->change_count; i++) {
        const edit_change *c = &w->changes[i];
        int kind = names_kind(c->field);
        if (kind < 0 || c->created)
            continue;
        int people = dataset_find_table(&again, "staff"), table = dataset_find_table(&again, NAMES_TABLE[kind]);
        const unsigned char *rec = people >= 0 ? dataset_row(&again, people, c->row, why, sizeof why) : NULL;
        const schema_field *link = rec ? schema_find_field(again.tables[people].record, c->field) : NULL;
        int32_t row = link ? dataset_link(&again, people, c->row, rec, link) : -1;
        const unsigned char *name = table >= 0 && row >= 0 ? dataset_row(&again, table, row, why, sizeof why) : NULL;
        const schema_field *text = name ? schema_find_field(again.tables[table].record, "name") : NULL;
        char want[NAMES_MAX_BYTES + 1], e2[200], was[64], was_utf8[200];
        /* The text he had: a change to the same text keeps his row (names_set), and the data may hold a text that
         * a new name may not (a " or a space at the end), so it is compared as it was. */
        int src_people = dataset_find_table(&w->d, "staff");
        const unsigned char *old = src_people >= 0 ? dataset_row(&w->d, src_people, c->row, why, sizeof why) : NULL;
        name_text_of(&w->d, kind, old && link ? dataset_link(&w->d, src_people, c->row, old, link) : -1, was,
                     sizeof was);
        text_to_utf8((const unsigned char *)was, strlen(was), was_utf8, sizeof was_utf8, 0);
        if (text && strcmp(was_utf8, c->value) == 0)
            ok = strncmp((const char *)name + text->offset, was, (size_t)text->size) == 0;
        else
            ok = text && names_encode(c->value, want, sizeof want, e2, sizeof e2) == 0 &&
                 strncmp((const char *)name + text->offset, want, (size_t)text->size) == 0;
        /* A later change of the same name wins. */
        for (int k = i + 1; k < w->change_count; k++)
            if (!w->changes[k].created && w->changes[k].row == c->row && strcmp(w->changes[k].field, c->field) == 0)
                ok = 1;
    }
    if (ok && w->created && !create_check_written(w->created, &again, err, err_size)) {
        dataset_close(&again);
        return 0;
    }
    dataset_close(&again);
    if (!ok)
        snprintf(err, err_size, "The new folder does not hold the edited database, so it was not kept.");
    return ok;
}

/* Where a new database folder goes: out_folder, or with out_folder NULL the default "<name> (<word>)" folder of
 * default_db_out. It must not be there yet, nor be the database in (an absolute path) or inside it. place gets the
 * folder that holds it. Only the game's Databases folder is made when it is not there yet, only in the game's user
 * folder and not with check_only; made_place then says so. Returns 1, or 0 with a message in err. */
static int db_out_place(const char *in, const char *out_folder, const char *word, int check_only, char **out_path,
                        char **place_path, int *made_place, char *err, size_t err_size) {
    char *out = NULL, *place = NULL, why[256];
    *out_path = *place_path = NULL;
    *made_place = 0;
    if (out_folder) {
        char *given = path_trimmed(out_folder);
        if (given && path_kind(given) != PATH_NONE) {
            snprintf(err, err_size, "%s is there already. Bosman Editor never writes over a file or a folder.", given);
            free(given);
            return 0;
        }
        free(given);
        out = absolute_path(out_folder);
        if (!out) {
            snprintf(err, err_size, "The app cannot work out where the folder %s would be. Give a folder in a folder "
                     "that is there.", out_folder);
            return 0;
        }
    } else {
        out = default_db_out(in, word, err, err_size);
        if (!out)
            return 0;
    }
    if (path_kind(out) != PATH_NONE) {
        snprintf(err, err_size, "%s is there already. Bosman Editor never writes over a file or a folder.", out);
        free(out);
        return 0;
    }
    {
        /* The new folder is never the database or inside it: the database stays as it is. */
        size_t n = strlen(in);
        if (strncasecmp_ascii(out, in, n) == 0 && (out[n] == 0 || is_sep_char(out[n]) || is_sep_char(in[n - 1]))) {
            snprintf(err, err_size, "The new folder %s would be inside the database %s, which Bosman Editor never "
                     "changes. Give a folder outside it.", out, in);
            free(out);
            return 0;
        }
    }
    place = path_trimmed(out);
    if (!place) {
        snprintf(err, err_size, "Out of memory.");
        free(out);
        return 0;
    }
    {
        char *cut = (char *)last_name(place);
        if (cut - 1 == place)
            cut[0] = 0; /* the folder is in the root: keep "/" */
        else if (cut > place)
            cut[-1] = 0;
        if (cut > place && cut - place == 3 && place[1] == ':') {
            cut[-1] = '\\'; /* "C:\" */
            cut[0] = 0;
        }
    }
    if (path_kind(place) != PATH_FOLDER) {
        char *game_dbs = game_databases_folder();
        char *user = game_dbs ? path_trimmed(game_dbs) : NULL;
        if (user)
            *(char *)last_name(user) = 0;
        int is_game_dbs = !out_folder && game_dbs && same_name(place, game_dbs) && user &&
                          path_kind(user) == PATH_FOLDER;
        free(game_dbs);
        free(user);
        if (!is_game_dbs) {
            snprintf(err, err_size, "The folder %s is not there. Bosman Editor makes the new folder only in a folder "
                     "that is there%s.", place, out_folder ? "" : ". Start the game once, or give the new folder with "
                     "--out");
            free(out);
            free(place);
            return 0;
        }
        if (!check_only) {
            if (make_folders(place, why, sizeof why)) {
                snprintf(err, err_size, "The folder %s cannot be made: %s.", place, why);
                free(out);
                free(place);
                return 0;
            }
            *made_place = 1;
        }
    }
    *out_path = out;
    *place_path = place;
    return 1;
}

/* Writes the files as the new folder out. The folder is made under a temporary name beside the new one, checked there
 * (each file holds the bytes, then verify on the folder), and only then takes its name, which a file or folder of
 * that name refuses. A stop half way leaves no database under the new name. Returns 1, or 0 with a message in err. */
static int db_out_write(const char *out, const char *word, const db_out_file *files, int file_count,
                        int (*verify)(void *ctx, const char *folder, char *err, size_t err_size), void *ctx,
                        char *err, size_t err_size) {
    char why[256];
    char *tmp = malloc(strlen(out) + 40);
    if (!tmp) {
        snprintf(err, err_size, "Out of memory.");
        return 0;
    }
    snprintf(tmp, strlen(out) + 40, "%s.bosman-%ld.part", out, process_id());
    if (path_kind(tmp) != PATH_NONE || make_folders(tmp, why, sizeof why)) {
        snprintf(err, err_size, "The folder %s cannot be made.", tmp);
        free(tmp);
        return 0;
    }
    if (!write_db_files(files, file_count, tmp, err, err_size) || !check_db_bytes(files, file_count, tmp, err, err_size) ||
        (verify && !verify(ctx, tmp, err, err_size))) {
        remove_db_folder(files, file_count, tmp);
        free(tmp);
        return 0;
    }
    int moved = move_folder_to_new_name(tmp, out);
    if (moved) {
        remove_db_folder(files, file_count, tmp);
        if (moved == 1)
            snprintf(err, err_size, "%s is there already. Bosman Editor never writes over a file or a folder.", out);
        else
            snprintf(err, err_size, "The %s database cannot take the name %s.", word, out);
        free(tmp);
        return 0;
    }
    free(tmp);
    return 1;
}

int edit_write_db_folder(const char *in_folder, const char *out_folder, const char *word, const edit_db_file *files,
                         int count, int (*verify)(void *ctx, const char *folder, char *err, size_t err_size),
                         void *ctx, char *written, size_t written_size, char *err, size_t err_size) {
    char *in = absolute_path(in_folder), *out = NULL, *place = NULL;
    int made_place = 0, ok = 0;
    if (!in)
        snprintf(err, err_size, "The app cannot work out where the folder %s is.", in_folder);
    else if (db_out_place(in, out_folder, word, 0, &out, &place, &made_place, err, err_size) &&
             db_out_write(out, word, files, count, verify, ctx, err, err_size)) {
        snprintf(written, written_size, "%s", out);
        ok = 1;
    }
    if (!ok && made_place)
        remove_folder(place); /* only when it is still empty */
    free(in);
    free(out);
    free(place);
    return ok ? 0 : 1;
}

/* edit_database, or with check_only every check of it and no folder: notes then gets the lines the write would
 * print. The check looks at the folder the write would make with no --out, and makes no folder. */
static void note_line(void *ctx, const char *line) {
    note(ctx, "%s", line);
}

static int db_run(const schema *s, const char *in_folder, const char *out_folder, const edit_change *changes,
                  int count, const edit_create *creates, int ncreate, FILE *log, char *written,
                  size_t written_size, int check_only, char **notes, char *err, size_t err_size) {
    if (count <= 0 && ncreate <= 0) {
        snprintf(err, err_size, "Give at least one change with --set.");
        return 1;
    }
    if (ncreate > 0 && !schema_rows_ok(s, "Create", err, err_size))
        return 1;
    edit_change *resolved = NULL;
    create_leagues *leagues = NULL;
    work w = {0};
    w.s = s;
    if (dataset_open_database(&w.d, s, in_folder, err, err_size))
        return 1;
    int result = 1, file_count = 0;
    db_out_file *files = NULL;
    char *in = absolute_path(in_folder), *out = NULL, *place = NULL;
    int made_place = 0;
    if (!in) {
        snprintf(err, err_size, "The app cannot work out where the folder %s is.", in_folder);
        goto done;
    }
    if (!db_out_place(in, out_folder, "edited", check_only, &out, &place, &made_place, err, err_size))
        goto done;
    /* The club count of each division before any change (create.c, the leagues). */
    if (create_leagues_read(&w.d, &leagues, err, err_size))
        goto done;
    /* The created rows first (create.c): the changes may name them. Then every table is written whole. */
    if (ncreate > 0) {
        if (create_begin(&w.d, creates, ncreate, &w.created, err, err_size))
            goto done;
        w.whole = 1;
    }
    /* The changes, with the row of a created row worked out. */
    resolved = calloc((size_t)count + 1, sizeof *resolved);
    if (!resolved) {
        snprintf(err, err_size, "Out of memory.");
        goto done;
    }
    for (int i = 0; i < count; i++) {
        resolved[i] = changes[i];
        if (changes[i].created) {
            if (!w.created) {
                snprintf(err, err_size, "--set %s new: give --create before it.", changes[i].table);
                goto done;
            }
            if (!create_row_of(w.created, &w.d, &changes[i], &resolved[i].row, err, err_size))
                goto done;
        }
    }
    changes = resolved;
    int name_changes = 0;
    for (int i = 0; i < count; i++) {
        if (names_kind(changes[i].field) < 0 || changes[i].created)
            continue;
        if (strcmp(changes[i].table, "staff") != 0) {
            snprintf(err, err_size, "Names are fields of the staff table. Give the person's staff row, for example "
                     "--set staff 12 %s=...", changes[i].field);
            goto done;
        }
        name_changes++;
    }
    for (int i = 0; i < count; i++) {
        const edit_change *c = &changes[i];
        int handled = 0;
        if (create_change(w.created, &w.d, c, &handled, err, err_size))
            goto done;
        if (handled) {
            if (!c->created) {
                /* A row of the database: it goes to the files with the other changed rows. */
                if (!row_for_change(&w, dataset_find_table(&w.d, "club"), c->row, err, err_size))
                    goto done;
                note(&w, "club %ld %s: %s\n", c->row, c->field, c->value);
            }
            continue;
        }
        if (c->created && names_kind(c->field) >= 0)
            continue;
        create_given(w.created, c);
        if (names_kind(c->field) < 0 && !apply_change(&w, c, log, err, err_size))
            goto done;
    }
    if (w.created && create_finish(w.created, &w.d, database_year(&w), note_line, &w, err, err_size))
        goto done;
    if (create_leagues_check(&w.d, leagues, err, err_size))
        goto done;
    for (int i = 0; i < count; i++)
        if (names_kind(changes[i].field) < 0 && !check_row(&w, &changes[i], err, err_size))
            goto done;
    /* A created person at a club: his contract and wage pass the checks of an edit. */
    for (int k = 0; k < create_count(w.created); k++) {
        long person = create_staff_row(w.created, k);
        int people = dataset_find_table(&w.d, "staff");
        const schema_field *club = people >= 0 ? schema_find_field(w.d.tables[people].record, "club") : NULL;
        if (person < 0 || !club || (int32_t)read_le(w.d.tables[people].data + (size_t)person *
                                                        (size_t)w.d.tables[people].record->size + club->offset, 4) < 0)
            continue;
        edit_change e = {"staff", person, "contract_end", "", 0, 0};
        if (!check_row(&w, &e, err, err_size))
            goto done;
        e.field = "wage";
        if (!check_row(&w, &e, err, err_size))
            goto done;
    }
    files = db_files(&w, in, &file_count, err, err_size);
    if (!files)
        goto done;
    /* The names go into the files themselves: a new name row moves the rows after it and every link to them
     * (names.c). */
    if (w.created && create_names(w.created, s, files, file_count, note_line, &w, err, err_size))
        goto done;
    for (int i = 0; i < count; i++) {
        const edit_change *c = &changes[i];
        char line[600];
        if (names_kind(c->field) < 0 || c->created)
            continue;
        /* A later change of the same name wins: only it is made, so no row is added for nothing. */
        int later = 0;
        for (int k = i + 1; k < count; k++)
            later |= !changes[k].created && changes[k].row == c->row && strcmp(changes[k].field, c->field) == 0 &&
                     strcmp(changes[k].table, c->table) == 0;
        if (later)
            continue;
        if (names_set(s, files, file_count, c->row, names_kind(c->field), c->value, line, sizeof line, err,
                      err_size))
            goto done;
        note(&w, "%s", line);
    }
    for (int i = 0; i < count; i++)
        if (!changes[i].created &&
            (names_kind(changes[i].field) == NAMES_SECOND || names_kind(changes[i].field) == NAMES_COMMON))
            if (names_check_person(s, files, file_count, changes[i].row, err, err_size))
                goto done;
    /* The whole database check (slice 2) runs on the new files: the write adds no fault to the database. */
    if (!db_adds_no_fault(s, in, files, file_count, err, err_size))
        goto done;
    w.name_changes = name_changes || w.created != NULL;
    w.changes = changes;
    w.change_count = count;
    if (check_only) {
        *notes = w.text ? w.text : calloc(1, 1);
        w.text = NULL;
        if (*notes)
            result = 0;
        else
            snprintf(err, err_size, "Out of memory.");
        goto done;
    }
    /* The note of the edits, for whoever reads the folder later. The game does not read it. */
    {
        const char *head = "Bosman Editor " BOSMAN_VERSION " made this database from the database in\n";
        size_t n = strlen(head) + strlen(in) + 32 + (w.text ? w.text_len : 0);
        db_out_file *grown = realloc(files, (size_t)(file_count + 1) * sizeof *files);
        if (!grown) {
            snprintf(err, err_size, "Out of memory.");
            goto done;
        }
        files = grown;
        db_out_file *f = &files[file_count];
        f->name = malloc(32);
        f->data = malloc(n);
        if (!f->name || !f->data) {
            free(f->name);
            free(f->data);
            snprintf(err, err_size, "Out of memory.");
            goto done;
        }
        file_count++;
        strcpy(f->name, "bosman_edited.txt");
        f->size = (size_t)snprintf((char *)f->data, n, "%s%s\nwith these changes:\n%s", head, in,
                                   w.text ? w.text : "");
    }
    if (!db_out_write(out, "edited", files, file_count, check_db_written, &w, err, err_size))
        goto done;
    if (log && w.text)
        fputs(w.text, log);
    snprintf(written, written_size, "%s", out);
    result = 0;
done:
    if (result && made_place)
        remove_folder(place); /* only when it is still empty */
    db_files_free(files, file_count);
    free(out);
    free(in);
    free(place);
    free(w.text);
    free(w.rows);
    create_free(w.created);
    create_leagues_free(leagues);
    free(resolved);
    dataset_close(&w.d);
    return result;
}

int edit_database_create(const schema *s, const char *in_folder, const char *out_folder, const edit_change *changes,
                         int count, const edit_create *creates, int create_count, int check_only, FILE *log,
                         char **notes, char *written, size_t written_size, char *err, size_t err_size) {
    char spare[8];
    if (notes)
        *notes = NULL;
    if (check_only)
        return db_run(s, in_folder, NULL, changes, count, creates, create_count, NULL, spare, sizeof spare, 1, notes,
                      err, err_size);
    return db_run(s, in_folder, out_folder, changes, count, creates, create_count, log, written, written_size, 0,
                  NULL, err, err_size);
}

int edit_database(const schema *s, const char *in_folder, const char *out_folder, const edit_change *changes,
                  int count, FILE *log, char *written, size_t written_size, char *err, size_t err_size) {
    return db_run(s, in_folder, out_folder, changes, count, NULL, 0, log, written, written_size, 0, NULL, err,
                  err_size);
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
    fprintf(out, "\nIn a database (--database), written to a new folder:\n");
    for (size_t i = 0; i < sizeof DB_RULES / sizeof DB_RULES[0]; i++) {
        const edit_rule *r = &DB_RULES[i];
        if (r->kind == RULE_DATE)
            fprintf(out, "%-24s %-22s a date YYYY-MM-DD in the database's year or up to 8 years after it, not before "
                    "he joined his club. The database's year is the latest year in which at least 1 %% of its people "
                    "with a club joined it (3.9.68: 2002)\n", r->table, r->field);
        else
            fprintf(out, "%-24s %-22s %lld to %lld%s\n", r->table, r->field, r->min, r->max,
                    strcmp(r->field, "wage") == 0 ? ", for a person with a club, a player's at most 750 times his "
                                                    "current reputation"
                    : strcmp(r->table, "club") == 0 && strcmp(r->field, "reputation") == 0 ? ", not a national team"
                    : strcmp(r->field, "unknown_07f") == 0 ? " (training facilities), not a national team" : "");
    }
    for (int i = 0; PLAYER_ATTRIBUTES[i]; i++)
        fprintf(out, "%-24s %-22s 1 to 20\n", "player", PLAYER_ATTRIBUTES[i]);
    for (int i = 0; PLAYER_POSITIONS[i]; i++)
        fprintf(out, "%-24s %-22s 1 to 20\n", "player", PLAYER_POSITIONS[i]);
    for (int i = 0; STAFF_MENTALS[i]; i++)
        fprintf(out, "%-24s %-22s 1 to 20\n", "staff", STAFF_MENTALS[i]);
}

/* ---- For the window: the fields of a row, and the checks without a write ---- */

int edit_check(const schema *s, const char *in_path, int database, const edit_change *changes, int count,
               const edit_move *moves, int move_count, char **notes, char *err, size_t err_size) {
    *notes = NULL;
    if (database) {
        if (move_count > 0) {
            snprintf(err, err_size, "Edit mode does not move players in a database.");
            return 1;
        }
        char written[8];
        return db_run(s, in_path, NULL, changes, count, NULL, 0, NULL, written, sizeof written, 1, notes, err,
                      err_size);
    }
    return save_run(s, in_path, NULL, changes, count, moves, move_count, NULL, NULL, 0, 1, notes, err, err_size);
}

/* The values a rule takes, in words, as --list-edits gives them. */
static void rule_words(const edit_rule *r, const schema_field *f, int database, char *out, size_t out_size) {
    if (r->kind == RULE_DATE) {
        if (database)
            snprintf(out, out_size, "A date in the database's year or up to %lld years after it, not before he "
                     "joined his club", r->max);
        else
            snprintf(out, out_size, "A date from the start of the contract to %lld years after it", r->max);
    } else if (r->kind == RULE_RATING) {
        snprintf(out, out_size, "A rating, as the game shows it");
    } else {
        snprintf(out, out_size, "%lld to %lld%s", r->min, r->max, f && f->has_none ? ", or none" : "");
        if (database && strcmp(r->table, "staff") == 0 && strcmp(r->field, "wage") == 0)
            snprintf(out + strlen(out), out_size - strlen(out), ". A player's at most 750 times his current "
                     "reputation");
    }
}

/* The date of a date field as --set takes it (YYYY-MM-DD), or "" for none. */
static void date_iso(const unsigned char *bytes, char *out, size_t out_size) {
    date_text(bytes, out, out_size);
    if (strcmp(out, "none") == 0 || strlen(out) != 10 || out[4] != '-')
        out[0] = 0;
}

typedef struct {
    edit_field *list;
    int count, cap;
} field_list;

/* Adds a field of a row, with its rule and its value now, when Edit mode changes it. */
static int add_field(field_list *l, dataset *d, int table, long row, const char *name, const char *locked) {
    if (table < 0 || row < 0 || row >= d->tables[table].rows || !d->tables[table].record)
        return 1;
    const dataset_table *t = &d->tables[table];
    const schema_field *f = schema_find_field(t->record, name);
    edit_rule rule;
    int database = !d->is_save;
    if (!f || !find_rule(t->table->name, name, t->table, database, &rule))
        return 1;
    char err[256];
    const unsigned char *rec = dataset_row(d, table, row, err, sizeof err);
    if (!rec)
        return 1;
    if (l->count == l->cap) {
        int cap = l->cap ? l->cap * 2 : 64;
        edit_field *grown = realloc(l->list, (size_t)cap * sizeof *grown);
        if (!grown)
            return 0;
        l->list = grown;
        l->cap = cap;
    }
    edit_field *e = &l->list[l->count++];
    memset(e, 0, sizeof *e);
    snprintf(e->table, sizeof e->table, "%s", t->table->name);
    e->row = row;
    snprintf(e->field, sizeof e->field, "%s", name);
    e->kind = rule.kind == RULE_DATE ? EDIT_DATE : rule.kind == RULE_RATING ? EDIT_RATING : EDIT_NUMBER;
    e->min = rule.min;
    e->max = rule.max;
    if (rule.kind == RULE_RATING) {
        const schema_ratings *q = t->table->save_ratings; /* the range set_field takes */
        e->min = q ? (long long)q->min : 1;
        e->max = q ? (long long)q->max : 20;
    }
    e->none = rule.kind == RULE_NUMBER && f->has_none;
    rule_words(&rule, f, database, e->rule, sizeof e->rule);
    if (rule.kind == RULE_RATING)
        snprintf(e->rule, sizeof e->rule, "A rating %lld to %lld, as the game shows it", e->min, e->max);
    if (rule.kind == RULE_DATE) {
        if (f->type == FIELD_DATE)
            date_iso(rec + f->offset, e->value, sizeof e->value);
    } else if (rule.kind == RULE_RATING) {
        const schema_rating_field *rf = schema_rating_of(t->table, f);
        snprintf(e->value, sizeof e->value, "%d", rf ? (int)rating_value(t->table->save_ratings, rf, rec) : 0);
    } else if (is_int_type(f->type) && f->count == 1) {
        long long v = read_int(f, rec);
        if (f->has_none && v == f->none_value)
            snprintf(e->value, sizeof e->value, "none");
        else
            snprintf(e->value, sizeof e->value, "%lld", v);
    }
    if (locked)
        snprintf(e->locked, sizeof e->locked, "%s", locked);
    else if (dataset_field_is_old(d, table, rec, f))
        snprintf(e->locked, sizeof e->locked, "The game does not use this value here");
    return 1;
}

/* The row a link field of a row names, or -1. */
static long linked_row(dataset *d, int table, long row, const char *name, int virtual_link) {
    if (table < 0 || row < 0 || row >= d->tables[table].rows || !d->tables[table].record)
        return -1;
    const schema_field *f = virtual_link ? dataset_virtual_field(d, table, name)
                                         : schema_find_field(d->tables[table].record, name);
    char err[256];
    const unsigned char *rec = dataset_row(d, table, row, err, sizeof err);
    if (!f || !rec)
        return -1;
    return dataset_link(d, table, row, rec, f);
}

/* The finance row of a club row: row n is club n's (schema.json), checked by its club link. */
static long finance_row(dataset *d, long club) {
    int fin = dataset_find_table(d, "finance");
    if (fin < 0 || !d->tables[fin].record)
        return -1;
    if (linked_row(d, fin, club, "club", 0) == club)
        return club;
    for (long r = 0; r < d->tables[fin].rows; r++)
        if (linked_row(d, fin, r, "club", 0) == club)
            return r;
    return -1;
}

/* Grows the list by one field and returns it, blank, or NULL when out of memory. */
static edit_field *new_field(field_list *l) {
    if (l->count == l->cap) {
        int cap = l->cap ? l->cap * 2 : 64;
        edit_field *grown = realloc(l->list, (size_t)cap * sizeof *grown);
        if (!grown)
            return NULL;
        l->list = grown;
        l->cap = cap;
    }
    edit_field *e = &l->list[l->count++];
    memset(e, 0, sizeof *e);
    return e;
}

/* A person's name of kind in a database (names.h): the text of the name row he links to, "" for none. --set takes the
 * text; names.c checks it and keeps the name tables right. */
static int add_name_field(field_list *l, dataset *d, int people, long row, int kind) {
    int names = dataset_find_table(d, NAMES_TABLE[kind]);
    const schema_field *link = schema_find_field(d->tables[people].record, NAMES_TABLE[kind]);
    if (names < 0 || !link || !d->tables[names].record)
        return 1;
    const schema_field *text = schema_find_field(d->tables[names].record, "name");
    if (!text)
        return 1;
    edit_field *e = new_field(l);
    if (!e)
        return 0;
    snprintf(e->table, sizeof e->table, "staff");
    e->row = row;
    snprintf(e->field, sizeof e->field, "%s", NAMES_TABLE[kind]);
    e->kind = EDIT_TEXT;
    e->max = NAMES_MAX_BYTES;
    long name = linked_row(d, people, row, NAMES_TABLE[kind], 0);
    char why[256];
    const unsigned char *rec = name >= 0 && name < d->tables[names].rows ? dataset_row(d, names, name, why, sizeof why)
                                                                         : NULL;
    if (rec)
        text_to_utf8(rec + text->offset, (size_t)text->size, e->value, sizeof e->value, 0);
    snprintf(e->rule, sizeof e->rule, "Up to %d characters the game can show%s. Others with the name keep it",
             NAMES_MAX_BYTES, kind == NAMES_SECOND ? "" : ", or none");
    return 1;
}

int edit_fields(dataset *d, int kind, long row, edit_field **out, int *count, char *err, size_t err_size) {
    field_list l = {0};
    int ok = 1;
    *out = NULL;
    *count = 0;
    if (kind == SEARCH_TEAM) {
        int clubs = dataset_find_table(d, "club");
        if (clubs < 0 || row < 0 || row >= d->tables[clubs].rows) {
            snprintf(err, err_size, "There is no club %ld.", row);
            return 1;
        }
        const char *locked = NULL;
        if (!d->is_save && d->tables[clubs].table->database_id_count > 0) {
            const dataset_table *t = &d->tables[clubs];
            for (int k = 0; k < t->span_count; k++)
                if (row >= t->spans[k].first_row && row < t->spans[k].first_row + t->spans[k].rows &&
                    t->spans[k].table_id != t->table->database_ids[0])
                    locked = "A national team. In a database, Edit mode changes clubs only";
        }
        ok = add_field(&l, d, clubs, row, "reputation", locked) && add_field(&l, d, clubs, row, "unknown_07f", locked);
        if (ok && d->is_save)
            ok = add_field(&l, d, dataset_find_table(d, "finance"), finance_row(d, row), "balance", NULL);
        int comps = dataset_find_table(d, "club_comp");
        if (ok && !d->is_save && comps >= 0 && schema_find_field(d->tables[clubs].record, "division")) {
            /* The division: a league of the club's nation, or none (create.c, which keeps the club count of each
             * division). */
            edit_field *e = new_field(&l);
            if (!e) {
                ok = 0;
            } else {
                snprintf(e->table, sizeof e->table, "club");
                e->row = row;
                snprintf(e->field, sizeof e->field, "division");
                e->kind = EDIT_ROW;
                snprintf(e->target, sizeof e->target, "club_comp");
                e->max = d->tables[comps].rows - 1;
                e->none = 1;
                long v = linked_row(d, clubs, row, "division", 0);
                if (v >= 0)
                    snprintf(e->value, sizeof e->value, "%ld", v);
                else
                    snprintf(e->value, sizeof e->value, "none");
                snprintf(e->rule, sizeof e->rule, "A league of the club's nation, or none. Each division keeps its "
                         "count of clubs, so move a club out before another comes in");
                if (locked)
                    snprintf(e->locked, sizeof e->locked, "%s", locked);
            }
        }
    } else {
        int people = dataset_find_table(d, "staff");
        if (people < 0 || row < 0 || row >= d->tables[people].rows) {
            snprintf(err, err_size, "There is no person %ld.", row);
            return 1;
        }
        int players = dataset_find_table(d, "player"), others = dataset_find_table(d, "non_player");
        long player = linked_row(d, people, row, "player", 0), other = linked_row(d, people, row, "non_player", 0);
        static const char *const ABILITY[] = {"current_ability", "potential_ability", "current_reputation",
                                              "home_reputation", "world_reputation", NULL};
        if (kind == SEARCH_PLAYER && player >= 0) {
            for (int i = 0; ABILITY[i] && ok; i++)
                ok = add_field(&l, d, players, player, ABILITY[i], NULL);
            for (int i = 0; PLAYER_ATTRIBUTES[i] && ok; i++)
                ok = add_field(&l, d, players, player, PLAYER_ATTRIBUTES[i], NULL);
            for (int i = 0; PLAYER_POSITIONS[i] && ok; i++)
                ok = add_field(&l, d, players, player, PLAYER_POSITIONS[i], NULL);
        } else if (kind == SEARCH_STAFF && other >= 0) {
            for (int i = 0; ABILITY[i] && ok; i++)
                ok = add_field(&l, d, others, other, ABILITY[i], NULL);
        }
        for (int i = 0; STAFF_MENTALS[i] && ok; i++)
            ok = add_field(&l, d, people, row, STAFF_MENTALS[i], NULL);
        for (int k = 0; k < NAMES_KINDS && ok && !d->is_save; k++)
            ok = add_name_field(&l, d, people, row, k);
        if (ok && d->is_save) {
            ok = add_field(&l, d, people, row, "value", NULL);
            long contract = linked_row(d, people, row, "contract", 1);
            int contracts = dataset_find_table(d, CONTRACTS);
            static const char *const CONTRACT[] = {"wage", "end_date", "signing_on_fee", "goal_bonus",
                                                   "assist_bonus", "clean_sheet_bonus", NULL};
            for (int i = 0; CONTRACT[i] && ok && contract >= 0; i++)
                ok = add_field(&l, d, contracts, contract, CONTRACT[i], NULL);
            if (ok && contract >= 0 && contracts >= 0) {
                /* The fee counts only with a release clause (check_row). */
                static const char *const CLAUSES[] = {"clause_non_promotion", "clause_minimum_fee",
                                                      "clause_non_playing", "clause_relegation",
                                                      "clause_manager_job"};
                const schema_record *r = d->tables[contracts].record;
                char why[256];
                const unsigned char *rec = r ? dataset_row(d, contracts, contract, why, sizeof why) : NULL;
                int any = 0;
                for (int k = 0; rec && k < 5; k++) {
                    const schema_field *f = schema_find_field(r, CLAUSES[k]);
                    any |= f && rec[f->offset] == 1;
                }
                const schema_field *tf = r ? schema_find_field(r, "type_and_flags") : NULL;
                if (rec && tf && (rec[tf->offset] & 0x3f) == 6)
                    any = 0;
                ok = add_field(&l, d, contracts, contract, "release_clause_fee",
                               any ? NULL : "The contract has no release clause, so the game would not use a fee");
            }
        } else if (ok) {
            const char *locked = linked_row(d, people, row, "club", 0) < 0
                                     ? "No club, so a new game gives him no contract and no wage"
                                     : NULL;
            ok = add_field(&l, d, people, row, "wage", locked) &&
                 add_field(&l, d, people, row, "contract_end", locked);
        }
    }
    if (!ok) {
        free(l.list);
        snprintf(err, err_size, "Out of memory.");
        return 1;
    }
    *out = l.list;
    *count = l.count;
    return 0;
}

char *edit_default_out(const char *in_path, int database, char *err, size_t err_size) {
    if (!database) {
        char *out = default_out(in_path);
        if (!out)
            snprintf(err, err_size, "No free name for the edited save next to %s.", in_path);
        return out;
    }
    return edit_default_folder(in_path, "edited", err, err_size);
}

char *edit_default_folder(const char *in_path, const char *word, char *err, size_t err_size) {
    char *in = absolute_path(in_path);
    if (!in) {
        snprintf(err, err_size, "The app cannot work out where the folder %s is.", in_path);
        return NULL;
    }
    char *out = default_db_out(in, word, err, err_size);
    free(in);
    return out;
}
