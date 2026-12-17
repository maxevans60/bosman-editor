/* New people and clubs in a database (--create, full editor spec slice 4): see create.h.
 *
 * Where the rows go. A person's staff row goes after the last staff row, his player or non-player row after the last
 * of its table: staff.dat holds the three tables one after another, and edit.c lays the file out again. A club goes
 * after the last club of club.dat. The national teams (nat_club.dat) follow the clubs in the game's club table, and
 * the game finds a nation's team by its row (0x53b3d0: the last 2 x nations rows), so they move up one row: their ids
 * and every link to a club past the new row move with them (game research 2026-10-19-club-records.md, which lists the
 * club links the game's own id pass reads: staff national club, club, preferences; club rivals; staff history; comp
 * history). The schema gives all of them as links to the club table.
 *
 * The blank form. A field that the player does not give takes the value that most rows of the database hold (of
 * players for a player, of non-players for a staff member), so the bytes the schema does not name hold values the game
 * plays with. A blank club takes those bytes from the club of its division with the middle reputation, as the game's
 * own new club records do. Attributes of 0 are random in a new game.
 *
 * The club lists. A league takes the clubs whose division is its own in the order of the club table, up to its own
 * count (2026-10-18-league-sizes.md), so a club after the last place of a full league does not play in it. A player
 * goes into the first free place of his club's squad, a non-player into the list of his job (2026-10-19-club-table-
 * users.md: chairman 1, directors 2 to 4, manager 5, assistant 6 and 7, coaches 8, scouts 9, physios 10).
 * Copyright (C) 2026 Bosman Editor authors. GPL v3 or later (LICENSE). */
#include "create.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "names.h"
#include "text.h"

#define MAX_GIVEN 256 /* more than the editable fields of staff, player and non_player together */

typedef struct {
    int kind;
    long from;     /* the row copied, or -1 */
    long staff, player, non_player, club;
    int given_count;
    char given[MAX_GIVEN][48]; /* "<table>.<field>" of each field given */
    char *names[NAMES_KINDS];  /* the names given (UTF-8), or NULL */
    long copied[NAMES_KINDS];  /* a copy: the name rows of the row copied, which get one more use */
} made;

struct create_run {
    made *m;
    int count;
    int64_t *division; /* the division of each club of club.dat as read, before any change */
    long clubs;
};

static uint64_t rd(const unsigned char *p, int size) {
    uint64_t v = 0;
    for (int i = size - 1; i >= 0; i--)
        v = v << 8 | p[i];
    return v;
}

static void wr(unsigned char *p, uint64_t v, int size) {
    for (int i = 0; i < size; i++) {
        p[i] = (unsigned char)v;
        v >>= 8;
    }
}

static int32_t s32(const unsigned char *p) {
    return (int32_t)rd(p, 4);
}

static int table_of(const dataset *d, const char *name) {
    int t = dataset_find_table(d, name);
    return t >= 0 && d->tables[t].record ? t : -1;
}

static unsigned char *row_at(dataset *d, int t, long row) {
    return d->tables[t].data + (size_t)row * (size_t)d->tables[t].record->size;
}

static const schema_field *fld(const dataset *d, int t, const char *name) {
    return schema_find_field(d->tables[t].record, name);
}

static void put_field(dataset *d, int t, long row, const char *name, int64_t v) {
    const schema_field *f = fld(d, t, name);
    if (f)
        wr(row_at(d, t, row) + f->offset, (uint64_t)v, f->size / (f->count > 0 ? f->count : 1));
}

static int64_t get_field(dataset *d, int t, long row, const char *name) {
    const schema_field *f = fld(d, t, name);
    if (!f)
        return 0;
    int size = f->size / (f->count > 0 ? f->count : 1);
    uint64_t v = rd(row_at(d, t, row) + f->offset, size);
    if (f->type == FIELD_S8 || f->type == FIELD_S16 || f->type == FIELD_S32 || f->type == FIELD_LINK ||
        f->type == FIELD_S64) {
        int bits = size * 8;
        if (bits < 64 && (v >> (bits - 1)) & 1)
            v |= ~(uint64_t)0 << bits;
    }
    return (int64_t)v;
}

/* Sets every item of a link field to -1. */
static void clear_links(dataset *d, int t, long row, const char *name) {
    const schema_field *f = fld(d, t, name);
    if (!f || f->type != FIELD_LINK)
        return;
    for (int k = 0; k < f->count; k++)
        wr(row_at(d, t, row) + f->offset + 4 * k, 0xffffffffu, 4);
}

/* The span of the club table that holds the clubs (club.dat): its first table id. */
static int club_span(const dataset *d, int clubs) {
    const dataset_table *t = &d->tables[clubs];
    for (int k = 0; k < t->span_count; k++)
        if (t->table->database_id_count > 0 && t->spans[k].table_id == t->table->database_ids[0])
            return k;
    return -1;
}

/* Whether a row of the club table is a club (not a national team). */
static int is_club(const dataset *d, int clubs, long row) {
    int k = club_span(d, clubs);
    return k >= 0 && row >= d->tables[clubs].spans[k].first_row &&
           row < d->tables[clubs].spans[k].first_row + d->tables[clubs].spans[k].rows;
}

/* After count rows were put in at row at of the table target: every link to a row at or past it moves up by count,
 * in every table (the new rows themselves are not read), and the ids of the rows that moved follow their rows. */
static void shift_links(dataset *d, int target, long at, long count) {
    const char *name = d->tables[target].table->name;
    for (int i = 0; i < d->table_count; i++) {
        const dataset_table *t = &d->tables[i];
        if (!t->record || !t->data)
            continue;
        for (int j = 0; j < t->record->field_count; j++) {
            const schema_field *f = &t->record->fields[j];
            if (f->type != FIELD_LINK || !f->target || strcmp(f->target, name) != 0)
                continue;
            for (long r = 0; r < t->rows; r++) {
                if (i == target && r >= at && r < at + count)
                    continue;
                unsigned char *rec = t->data + (size_t)r * (size_t)t->record->size;
                for (int k = 0; k < f->count; k++) {
                    int32_t v = s32(rec + f->offset + 4 * k);
                    if (v >= at)
                        wr(rec + f->offset + 4 * k, (uint64_t)(uint32_t)(v + count), 4);
                }
            }
        }
    }
    const schema_field *id = fld(d, target, "id");
    if (id && id->size == 4)
        for (long r = at + count; r < d->tables[target].rows; r++) {
            unsigned char *rec = row_at(d, target, r);
            if (s32(rec + id->offset) == r - count)
                wr(rec + id->offset, (uint64_t)(uint32_t)r, 4);
        }
}

/* A new row at the end of the last span of a table (the table holds one table id in the database). */
static long add_row(dataset *d, int t) {
    if (d->tables[t].span_count < 1)
        return -1;
    int k = d->tables[t].span_count - 1;
    long at = dataset_insert_rows(d, t, k, 1);
    if (at >= 0 && at < d->tables[t].rows - 1)
        shift_links(d, t, at, 1);
    return at;
}

/* ---- The blank form ---- */

static int cmp_u64(const void *a, const void *b) {
    uint64_t x = *(const uint64_t *)a, y = *(const uint64_t *)b;
    return x < y ? -1 : x > y;
}

/* For each field of the table not in skip, each item takes the value most of the rows that pass want hold (at most
 * 20,000 rows read, spread over the table). Returns 1, or 0 when out of memory. */
static int fill_common(dataset *d, int t, long row, int (*want)(dataset *d, long r), const char *const *skip) {
    const dataset_table *tb = &d->tables[t];
    long rows = row; /* the rows before the new one: the database's own (and earlier new rows) */
    long step = rows / 20000 + 1, picked = 0;
    uint64_t *v = malloc((size_t)(rows / step + 2) * sizeof *v);
    long *pick = malloc((size_t)(rows / step + 2) * sizeof *pick);
    if (!v || !pick) {
        free(v);
        free(pick);
        return 0;
    }
    for (long r = 0; r < rows; r += step)
        if (!want || want(d, r))
            pick[picked++] = r;
    for (int j = 0; j < tb->record->field_count; j++) {
        const schema_field *f = &tb->record->fields[j];
        int sk = 0;
        for (int q = 0; skip[q]; q++)
            sk |= strcmp(skip[q], f->name) == 0;
        if (sk || f->type == FIELD_TEXT)
            continue;
        int count = f->count > 0 ? f->count : 1, size = f->size / count;
        if (size > 8)
            continue;
        for (int k = 0; k < count; k++) {
            long n = 0;
            for (long i = 0; i < picked; i++)
                v[n++] = rd(tb->data + (size_t)pick[i] * (size_t)tb->record->size + f->offset + (size_t)k * size,
                            size);
            if (!n)
                continue;
            qsort(v, (size_t)n, sizeof *v, cmp_u64);
            uint64_t best = v[0];
            long run = 0, best_run = 0;
            for (long i = 0; i < n; i++) {
                run = i > 0 && v[i] == v[i - 1] ? run + 1 : 1;
                if (run > best_run) {
                    best_run = run;
                    best = v[i];
                }
            }
            wr(row_at(d, t, row) + f->offset + (size_t)k * size, best, size);
        }
    }
    free(v);
    free(pick);
    return 1;
}

static int is_player_row(dataset *d, long r) {
    int t = table_of(d, "staff");
    return get_field(d, t, r, "player") >= 0;
}

static int is_non_player_row(dataset *d, long r) {
    int t = table_of(d, "staff");
    return get_field(d, t, r, "player") < 0 && get_field(d, t, r, "non_player") >= 0;
}

static int has_no_club(dataset *d, long r) {
    int t = table_of(d, "staff");
    return get_field(d, t, r, "club") < 0;
}

/* ---- The steps ---- */

static const char *const KIND_NAME[] = {"", "player", "staff", "club"};

int create_begin(dataset *d, const edit_create *creates, int count, create_run **out, char *err, size_t err_size) {
    *out = NULL;
    int staff = table_of(d, "staff"), players = table_of(d, "player"), others = table_of(d, "non_player"),
        clubs = table_of(d, "club");
    if (staff < 0 || players < 0 || others < 0 || clubs < 0 || club_span(d, clubs) < 0) {
        snprintf(err, err_size, "This database has no staff, player, non_player or club table, so it cannot take a "
                 "new row.");
        return 1;
    }
    create_run *r = calloc(1, sizeof *r);
    if (!r || !(r->m = calloc((size_t)count + 1, sizeof *r->m))) {
        free(r);
        snprintf(err, err_size, "Out of memory.");
        return 1;
    }
    r->count = count;
    *out = r;
    {
        const struct dataset_span *cs = &d->tables[clubs].spans[club_span(d, clubs)];
        r->clubs = cs->rows;
        r->division = malloc(((size_t)cs->rows + 1) * sizeof *r->division);
        if (!r->division) {
            snprintf(err, err_size, "Out of memory.");
            return 1;
        }
        for (long q = 0; q < cs->rows; q++)
            r->division[q] = get_field(d, clubs, cs->first_row + q, "division");
    }
    for (int i = 0; i < count; i++) {
        const edit_create *c = &creates[i];
        made *m = &r->m[i];
        m->kind = c->kind;
        m->from = c->from;
        m->staff = m->player = m->non_player = m->club = -1;
        if (c->kind == EDIT_CREATE_CLUB) {
            const struct dataset_span *cs = &d->tables[clubs].spans[club_span(d, clubs)];
            if (c->from >= cs->first_row + cs->read_rows && is_club(d, clubs, c->from)) {
                snprintf(err, err_size, "--create club --from %ld: club %ld is a club of this edit. Copy a club of the "
                         "database.", c->from, c->from);
                return 1;
            }
            if (c->from >= 0 && (c->from >= d->tables[clubs].rows || !is_club(d, clubs, c->from))) {
                snprintf(err, err_size, "--create club --from %ld: club %ld is %s. Copy a club.", c->from, c->from,
                         c->from >= d->tables[clubs].rows ? "past the clubs of the database" : "a national team");
                return 1;
            }
            int k = club_span(d, clubs);
            long at = dataset_insert_rows(d, clubs, k, 1);
            if (at < 0) {
                snprintf(err, err_size, "Out of memory.");
                return 1;
            }
            shift_links(d, clubs, at, 1);
            /* Earlier created clubs before it keep their rows; the rows of a copy source before it too. */
            m->club = at;
            if (c->from >= 0)
                memcpy(row_at(d, clubs, at), row_at(d, clubs, c->from), (size_t)d->tables[clubs].record->size);
            put_field(d, clubs, at, "id", at);
            static const char *const LISTS[] = {"chairman", "directors", "manager", "assistant", "squad", "coaches",
                                                "scouts", "physios", "team", "staff_09b", NULL};
            for (int q = 0; LISTS[q]; q++)
                clear_links(d, clubs, at, LISTS[q]);
            continue;
        }
        if (c->kind != EDIT_CREATE_PLAYER && c->kind != EDIT_CREATE_STAFF) {
            snprintf(err, err_size, "--create takes player, staff or club.");
            return 1;
        }
        int player = c->kind == EDIT_CREATE_PLAYER;
        long src_role = -1;
        if (c->from >= 0) {
            long own = d->tables[staff].rows; /* the staff rows of the database: not the people of this edit */
            for (int q = 0; q < i; q++)
                own -= creates[q].kind != EDIT_CREATE_CLUB;
            if (c->from >= own) {
                snprintf(err, err_size, "--create %s --from %ld: the database has %ld staff rows. Copy a person of "
                         "the database.", KIND_NAME[c->kind], c->from, own);
                return 1;
            }
            int64_t pl = get_field(d, staff, c->from, "player"), np = get_field(d, staff, c->from, "non_player");
            if (player ? pl < 0 : (pl >= 0 || np < 0)) {
                snprintf(err, err_size, "--create %s --from %ld: staff %ld is %s, not a %s. Copy a %s.",
                         KIND_NAME[c->kind], c->from, c->from, pl >= 0 ? "a player" : np >= 0 ? "a non-player" :
                         "neither a player nor a non-player", player ? "player" : "non-player",
                         player ? "player" : "non-player (a staff row with a non_player row and no player row)");
                return 1;
            }
            int64_t role_row = player ? pl : np;
            if (role_row >= d->tables[player ? players : others].rows) {
                snprintf(err, err_size, "--create %s --from %ld: his %s row %lld is past the table.",
                         KIND_NAME[c->kind], c->from, player ? "player" : "non_player", (long long)role_row);
                return 1;
            }
            src_role = (long)role_row; /* 0 <= role_row < the table's rows, a long */
        }
        if (d->tables[staff].span_count < 1 || d->tables[player ? players : others].span_count < 1) {
            snprintf(err, err_size, "--create %s: the database's index.dat gives the %s table no place in a file "
                     "(no rows), so the app cannot add a row to it.", KIND_NAME[c->kind],
                     d->tables[staff].span_count < 1 ? "staff" : player ? "player" : "non_player");
            return 1;
        }
        long s = add_row(d, staff), role = add_row(d, player ? players : others);
        if (s < 0 || role < 0) {
            snprintf(err, err_size, "Out of memory.");
            return 1;
        }
        int rt = player ? players : others;
        if (c->from >= 0) {
            memcpy(row_at(d, staff, s), row_at(d, staff, c->from), (size_t)d->tables[staff].record->size);
            memcpy(row_at(d, rt, role), row_at(d, rt, src_role), (size_t)d->tables[rt].record->size);
        }
        put_field(d, staff, s, "id", s);
        put_field(d, rt, role, "id", role);
        put_field(d, staff, s, player ? "player" : "non_player", role);
        put_field(d, staff, s, player ? "non_player" : "player", -1);
        put_field(d, staff, s, "national_club", -1);
        put_field(d, staff, s, "national_job", 0);
        if (c->from < 0)
            for (int k = 0; k < NAMES_KINDS; k++)
                put_field(d, staff, s, NAMES_TABLE[k], -1);
        if (!player)
            clear_links(d, others, role, "staff");
        m->staff = s;
        if (player)
            m->player = role;
        else
            m->non_player = role;
    }
    return 0;
}

int create_row_of(const create_run *r, dataset *d, const edit_change *c, long *row, char *err, size_t err_size) {
    (void)d;
    if (!r || c->created < 1 || c->created > r->count) {
        snprintf(err, err_size, "--set %s new: give --create before it.", c->table);
        return 0;
    }
    const made *m = &r->m[c->created - 1];
    long want = strcmp(c->table, "staff") == 0        ? m->staff
                : strcmp(c->table, "player") == 0     ? m->player
                : strcmp(c->table, "non_player") == 0 ? m->non_player
                : strcmp(c->table, "club") == 0       ? m->club
                                                      : -1;
    if (want < 0) {
        snprintf(err, err_size, "--set %s new: the --create before it makes a %s, which has no %s row.", c->table,
                 KIND_NAME[m->kind], c->table);
        return 0;
    }
    *row = want;
    return 1;
}

void create_given(create_run *r, const edit_change *c) {
    if (!r || c->created < 1 || c->created > r->count)
        return;
    made *m = &r->m[c->created - 1];
    char key[48];
    snprintf(key, sizeof key, "%s.%s", c->table, c->field);
    for (int i = 0; i < m->given_count; i++)
        if (strcmp(m->given[i], key) == 0)
            return;
    if (m->given_count < MAX_GIVEN)
        snprintf(m->given[m->given_count++], sizeof m->given[0], "%s", key);
}

static int given(const made *m, const char *table, const char *field) {
    char key[64];
    snprintf(key, sizeof key, "%s.%s", table, field);
    for (int i = 0; i < m->given_count; i++)
        if (strcmp(m->given[i], key) == 0)
            return 1;
    return 0;
}

static int whole(const char *text, long long *out) {
    char *end;
    if (!text[0])
        return 0;
    *out = strtoll(text, &end, 10);
    return *end == 0;
}

/* The year in which the first season of a new game starts, as the game sees the database: 2001, the start year of
 * the base game. A database holds no date of its own. The game takes 2001 as the season of the official data sets
 * and of any database it cannot measure, and measures a custom database by the dates of birth of the people it
 * shares with the game's own 3.9.68 data: 2001 plus their year shift (cm0102-mac src/recomp_rt/win/season_dates.c,
 * measure_folder). A port of that measure changes this one place. The join dates do not give it: 3.9.68 holds
 * 9,172 joins of 2002 before 1 July and 12,130 after, for a game that starts in 2001. */
#define START_YEAR 2001L

static int leap(long y) {
    return (y % 4 == 0 && y % 100 != 0) || y % 400 == 0;
}

/* The 8 bytes of a date field from the day of the year (from 0) and the year, as the database holds dates. */
static void date_bytes(unsigned char out[8], long day, long year) {
    wr(out, (uint64_t)day, 2);
    wr(out + 2, (uint64_t)year, 2);
    wr(out + 4, (uint64_t)leap(year), 4);
}

static int parse_date(const char *text, unsigned char out[8]) {
    static const int MONTHS[12] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    if (strlen(text) != 10 || text[4] != '-' || text[7] != '-')
        return 0;
    for (int i = 0; i < 10; i++)
        if (i != 4 && i != 7 && (text[i] < '0' || text[i] > '9'))
            return 0;
    long y = strtol(text, NULL, 10), mo = strtol(text + 5, NULL, 10), dd = strtol(text + 8, NULL, 10);
    if (y < 1900 || mo < 1 || mo > 12 || dd < 1 || dd > MONTHS[mo - 1] + (mo == 2 && leap(y)))
        return 0;
    long n = dd - 1;
    for (int k = 0; k < mo - 1; k++)
        n += MONTHS[k] + (k == 1 && leap(y));
    date_bytes(out, n, y);
    return 1;
}

/* A club_comp row that clubs of the club table's nation play in: one or more clubs of the database have it as their
 * division. Returns 1, or 0 with a message in err. */
static int check_division(dataset *d, long club, long comp, const char *field, char *err, size_t err_size) {
    int comps = table_of(d, "club_comp"), clubs = table_of(d, "club");
    if (comps < 0 || comp < 0 || comp >= d->tables[comps].rows) {
        snprintf(err, err_size, "club %ld %s: %ld is not a row of club_comp.", club, field, comp);
        return 0;
    }
    int64_t nation = get_field(d, clubs, club, "nation"), comp_nation = get_field(d, comps, comp, "nation");
    if (comp_nation != nation) {
        snprintf(err, err_size, "club %ld %s: club_comp %ld is a competition of nation %lld, and the club's nation is "
                 "%lld. A club plays in a league of its own nation.", club, field, comp, (long long)comp_nation,
                 (long long)nation);
        return 0;
    }
    /* Whether a club of the database plays in it: create_leagues_check, against the database as read. */
    return 1;
}

static int set_text(dataset *d, int t, long row, const char *field, const char *value, char *err, size_t err_size) {
    const schema_field *f = fld(d, t, field);
    char bytes[NAMES_MAX_BYTES + 1];
    if (!f || f->type != FIELD_TEXT)
        return 0;
    if (names_encode(value, bytes, sizeof bytes, err, err_size))
        return 0;
    size_t n = strlen(bytes);
    if (n == 0 || n + 1 > (size_t)f->size) {
        snprintf(err, err_size, "club %ld %s: give a name of 1 to %d characters.", row, field, f->size - 1);
        return 0;
    }
    memset(row_at(d, t, row) + f->offset, 0, (size_t)f->size);
    memcpy(row_at(d, t, row) + f->offset, bytes, n);
    return 1;
}

int create_change(create_run *r, dataset *d, const edit_change *c, int *handled, char *err, size_t err_size) {
    *handled = 0;
    int clubs = table_of(d, "club"), staff = table_of(d, "staff");
    /* The division of a club of the database: to make room in a league for a new club. */
    if (!c->created && strcmp(c->table, "club") == 0 &&
        (strcmp(c->field, "division") == 0 || strcmp(c->field, "last_division") == 0)) {
        *handled = 1;
        long long v;
        if (c->row < 0 || c->row >= d->tables[clubs].rows || !is_club(d, clubs, c->row)) {
            snprintf(err, err_size, "club %ld is %s. In a database, Edit mode changes clubs only.", c->row,
                     c->row >= d->tables[clubs].rows || c->row < 0 ? "not a row of the club table" : "a national team");
            return 1;
        }
        /* none: no division (-2), as 2,669 clubs of the 3.9.68 data hold. */
        if (strcmp(c->value, "none") == 0) {
            put_field(d, clubs, c->row, c->field, -2);
            return 0;
        }
        if (!whole(c->value, &v) || !check_division(d, c->row, (long)v, c->field, err, err_size)) {
            if (!whole(c->value, &v))
                snprintf(err, err_size, "club %ld %s: give a row of club_comp, or none.", c->row, c->field);
            return 1;
        }
        put_field(d, clubs, c->row, c->field, v);
        return 0;
    }
    if (!c->created)
        return 0;
    long row;
    if (!create_row_of(r, d, c, &row, err, err_size))
        return 1;
    made *m = &r->m[c->created - 1];
    int person = m->kind != EDIT_CREATE_CLUB;
    if (person && names_kind(c->field) >= 0 && strcmp(c->table, "staff") != 0) {
        snprintf(err, err_size, "--set %s new %s: the names of a person are fields of staff. Write --set staff new "
                 "%s=....", c->table, c->field, c->field);
        return 1;
    }
    create_given(r, c);
    long long v;
    if (person && strcmp(c->table, "staff") == 0) {
        int kind = names_kind(c->field);
        if (kind >= 0) {
            *handled = 1;
            char bytes[NAMES_MAX_BYTES + 1];
            if (names_encode(c->value, bytes, sizeof bytes, err, err_size))
                return 1;
            free(m->names[kind]);
            m->names[kind] = malloc(strlen(c->value) + 1);
            if (!m->names[kind]) {
                snprintf(err, err_size, "Out of memory.");
                return 1;
            }
            strcpy(m->names[kind], c->value);
            return 0;
        }
        if (strcmp(c->field, "born") == 0 || strcmp(c->field, "date_joined") == 0) {
            *handled = 1;
            unsigned char b[8];
            const schema_field *f = fld(d, staff, c->field);
            if (!f || f->type != FIELD_DATE || !parse_date(c->value, b)) {
                snprintf(err, err_size, "staff new %s: \"%s\" is not a date. Write it as YYYY-MM-DD.", c->field,
                         c->value);
                return 1;
            }
            memcpy(row_at(d, staff, row) + f->offset, b, 8);
            return 0;
        }
        if (strcmp(c->field, "nation") == 0) {
            *handled = 1;
            int nations = table_of(d, "nation");
            if (!whole(c->value, &v) || nations < 0 || v < 0 || v >= d->tables[nations].rows) {
                snprintf(err, err_size, "staff new nation: give a row of the nation table, 0 to %ld.",
                         nations >= 0 ? d->tables[nations].rows - 1 : 0L);
                return 1;
            }
            put_field(d, staff, row, "nation", v);
            return 0;
        }
        if (strcmp(c->field, "club") == 0) {
            *handled = 1;
            if (strcmp(c->value, "none") == 0) {
                v = -1;
            } else if (c->value_created) {
                if (c->value_created > r->count || r->m[c->value_created - 1].kind != EDIT_CREATE_CLUB) {
                    snprintf(err, err_size, "staff new club=new: give --create club before it.");
                    return 1;
                }
                v = r->m[c->value_created - 1].club;
            } else if (!whole(c->value, &v) || v < 0 || v >= d->tables[clubs].rows) {
                snprintf(err, err_size, "staff new club: give a row of the club table, none (a free agent) or new (the "
                         "club of the last --create club).");
                return 1;
            } else if (!is_club(d, clubs, (long)v)) {
                snprintf(err, err_size, "staff new club: club %lld is a national team. A new person joins a club; "
                         "his national team picks him in the game.", v);
                return 1;
            }
            put_field(d, staff, row, "club", v);
            return 0;
        }
        if (strcmp(c->field, "club_job") == 0) {
            *handled = 1;
            if (!whole(c->value, &v) || v < 0 || v > 10 || m->kind == EDIT_CREATE_PLAYER) {
                snprintf(err, err_size, "staff new club_job: %s", m->kind == EDIT_CREATE_PLAYER
                         ? "a new player's job is player (11). Create a staff member for another job."
                         : "a staff member's job is 1 chairman, 2 to 4 director, 5 manager, 6 or 7 assistant, 8 coach, "
                           "9 scout, 10 physio, or 0 with no club.");
                return 1;
            }
            put_field(d, staff, row, "club_job", v);
            return 0;
        }
        return 0;
    }
    if (!person && strcmp(c->table, "club") == 0) {
        if (strcmp(c->field, "name") == 0 || strcmp(c->field, "short_name") == 0) {
            *handled = 1;
            return set_text(d, clubs, row, c->field, c->value, err, err_size) ? 0 : 1;
        }
        if (strcmp(c->field, "nation") == 0) {
            *handled = 1;
            int nations = table_of(d, "nation");
            if (!whole(c->value, &v) || nations < 0 || v < 0 || v >= d->tables[nations].rows) {
                snprintf(err, err_size, "club new nation: give a row of the nation table, 0 to %ld.",
                         nations >= 0 ? d->tables[nations].rows - 1 : 0L);
                return 1;
            }
            put_field(d, clubs, row, "nation", v);
            return 0;
        }
        if (strcmp(c->field, "division") == 0 || strcmp(c->field, "last_division") == 0) {
            *handled = 1;
            int comps = table_of(d, "club_comp");
            if (!whole(c->value, &v) || comps < 0 || v < 0 || v >= d->tables[comps].rows) {
                snprintf(err, err_size, "club new %s: give a row of club_comp.", c->field);
                return 1;
            }
            put_field(d, clubs, row, c->field, v); /* checked against the nation in create_finish */
            return 0;
        }
        if (strcmp(c->field, "stadium") == 0) {
            *handled = 1;
            int st = table_of(d, "stadium");
            if (!whole(c->value, &v) || st < 0 || v < 0 || v >= d->tables[st].rows) {
                snprintf(err, err_size, "club new stadium: give a row of the stadium table.");
                return 1;
            }
            put_field(d, clubs, row, "stadium", v);
            return 0;
        }
    }
    return 0;
}

/* The list of a club that a person of the job joins, and its name. */
static const char *job_list(int job) {
    switch (job) {
    case 1: return "chairman";
    case 2: case 3: case 4: return "directors";
    case 5: return "manager";
    case 6: case 7: return "assistant";
    case 8: return "coaches";
    case 9: return "scouts";
    case 10: return "physios";
    case 11: return "squad";
    default: return NULL;
    }
}

/* Puts the person into the first free place of the list. Returns 1, or 0 with a message in err. */
static int join_list(dataset *d, long club, long person, const char *list, char *err, size_t err_size) {
    int clubs = table_of(d, "club");
    const schema_field *f = fld(d, clubs, list);
    if (!f || f->type != FIELD_LINK) {
        snprintf(err, err_size, "The club record has no list %s.", list);
        return 0;
    }
    unsigned char *rec = row_at(d, clubs, club);
    for (int k = 0; k < f->count; k++)
        if (s32(rec + f->offset + 4 * k) == -1) {
            wr(rec + f->offset + 4 * k, (uint64_t)(uint32_t)person, 4);
            return 1;
        }
    char name[120];
    dataset_label(d, clubs, club, name, sizeof name);
    snprintf(err, err_size, "staff %ld: the %s of club %ld (%s) is full (%d place%s). Give him another club, or none.",
             person, strcmp(list, "squad") == 0 ? "squad" : list, club, name, f->count, f->count == 1 ? "" : "s");
    return 0;
}

static const char *const PERSON_SKIP[] = {"id", "first_name", "second_name", "common_name", "born", "nation", "club",
                                          "club_job", "date_joined", "contract_end", "wage", "national_club",
                                          "national_job", "player", "non_player", NULL};
static const char *const ROLE_SKIP[] = {"id", "staff", NULL};

/* Two texts of size bytes are the same, case ignored (ASCII letters). */
static int same_text(const unsigned char *a, const unsigned char *b, size_t size) {
    size_t i = 0;
    while (i < size && a[i] && b[i] && (a[i] | 0x20) == (b[i] | 0x20))
        i++;
    return i == size || (!a[i] && !b[i]);
}

static int finish_person(create_run *r, made *m, dataset *d, int year, char *err, size_t err_size) {
    (void)r;
    int staff = table_of(d, "staff"), clubs = table_of(d, "club");
    int player = m->kind == EDIT_CREATE_PLAYER;
    int rt = table_of(d, player ? "player" : "non_player");
    long role = player ? m->player : m->non_player, s = m->staff;
    if (m->from < 0) {
        static const char *const NEED_PERSON[] = {"born", "nation", "club", NULL};
        for (int q = 0; NEED_PERSON[q]; q++)
            if (!given(m, "staff", NEED_PERSON[q])) {
                snprintf(err, err_size, "--create %s: a blank form needs --set staff new %s=... (%s).",
                         KIND_NAME[m->kind], NEED_PERSON[q],
                         q == 0 ? "YYYY-MM-DD" : q == 1 ? "a row of the nation table"
                                               : "a row of the club table, none for a free agent, or new");
                return 1;
            }
        const char *role_name = player ? "player" : "non_player";
        static const char *const POS[] = {"goalkeeper", "sweeper", "defender", "defensive_midfielder", "midfielder",
                                          "attacking_midfielder", "attacker", "wing_back", NULL};
        static const char *const SIDES[] = {"right_side", "left_side", "centre", NULL};
        /* A position or side counts when given at 15 or more: the rating of a player who plays there. */
        int positions = 0, sides = 0;
        for (int q = 0; player && POS[q]; q++)
            positions += given(m, "player", POS[q]) && get_field(d, rt, role, POS[q]) >= 15;
        for (int q = 0; player && SIDES[q]; q++)
            sides += given(m, "player", SIDES[q]) && get_field(d, rt, role, SIDES[q]) >= 15;
        if (player && !positions) {
            snprintf(err, err_size, "--create player: a blank form needs a position at 15 or more: --set player new "
                     "<position>=20 (goalkeeper, sweeper, defender, defensive_midfielder, midfielder, "
                     "attacking_midfielder, "
                     "attacker or wing_back).");
            return 1;
        }
        if (!given(m, role_name, "current_ability") || !given(m, role_name, "potential_ability")) {
            snprintf(err, err_size, "--create %s: a blank form needs --set %s new current_ability=... and "
                     "potential_ability=... (1 to 200).", KIND_NAME[m->kind], role_name);
            return 1;
        }
        /* The other fields: the values most people of the kind hold. Keep the given ones. */
        size_t ss = (size_t)d->tables[staff].record->size, rs = (size_t)d->tables[rt].record->size;
        unsigned char *keep_s = malloc(ss), *keep_r = malloc(rs);
        if (!keep_s || !keep_r) {
            free(keep_s);
            free(keep_r);
            snprintf(err, err_size, "Out of memory.");
            return 1;
        }
        memcpy(keep_s, row_at(d, staff, s), ss);
        memcpy(keep_r, row_at(d, rt, role), rs);
        int ok = fill_common(d, staff, s, player ? is_player_row : is_non_player_row, PERSON_SKIP) &&
                 fill_common(d, rt, role, NULL, ROLE_SKIP);
        for (int pass = 0; ok && pass < 2; pass++) {
            int t = pass ? rt : staff;
            const char *tname = d->tables[t].table->name;
            const unsigned char *keep = pass ? keep_r : keep_s;
            for (int j = 0; j < d->tables[t].record->field_count; j++) {
                const schema_field *f = &d->tables[t].record->fields[j];
                if (given(m, tname, f->name))
                    memcpy(row_at(d, t, pass ? role : s) + f->offset, keep + f->offset, (size_t)f->size);
            }
        }
        free(keep_s);
        free(keep_r);
        if (!ok) {
            snprintf(err, err_size, "Out of memory.");
            return 1;
        }
        if (!player)
            clear_links(d, rt, role, "staff");
        /* The positions and sides not given: 1, the lowest rating, which 3.9.68 gives about a third of its players
         * in each (the most common value of each on its own would mix 0 and 1). With no side given: the centre. */
        for (int q = 0; player && POS[q]; q++)
            if (!given(m, "player", POS[q]))
                put_field(d, rt, role, POS[q], 1);
        for (int q = 0; player && SIDES[q]; q++)
            if (!given(m, "player", SIDES[q]))
                put_field(d, rt, role, SIDES[q], !sides && strcmp(SIDES[q], "centre") == 0 ? 20 : 1);
    }
    /* The birth date: a year of a person who can have a contract in the database's year. Year 1900 marks an empty
     * date in the data. */
    const schema_field *bf = fld(d, staff, "born");
    long born = bf ? (long)rd(row_at(d, staff, s) + bf->offset + 2, 2) : 0;
    if (bf && year && (born <= 1900 || born > year - 14)) {
        snprintf(err, err_size, "staff %ld: born in %ld. A new person is born from 1901 to %d (14 years before the "
                 "database's year %d). Give --set staff new born=YYYY-MM-DD.", s, born, year - 14, year);
        return 1;
    }
    int64_t club = get_field(d, staff, s, "club");
    if (club >= 0 && !is_club(d, clubs, (long)club)) {
        snprintf(err, err_size, "staff %ld: club %lld is a national team. A new person joins a club.", s,
                 (long long)club);
        return 1;
    }
    int64_t job = player ? 11 : get_field(d, staff, s, "club_job");
    if (!player && m->from < 0 && !given(m, "staff", "club_job"))
        job = club >= 0 ? -1 : 0;
    if (club >= 0 && (job < 1 || job > 11 || !job_list((int)job))) {
        snprintf(err, err_size, "staff %ld: a staff member at a club needs a job: --set staff new club_job=... (1 "
                 "chairman, 2 to 4 director, 5 manager, 6 or 7 assistant, 8 coach, 9 scout, 10 physio).", s);
        return 1;
    }
    put_field(d, staff, s, "club_job", job);
    const schema_field *joined = fld(d, staff, "date_joined"), *end = fld(d, staff, "contract_end");
    int same_club = m->from >= 0 && club == get_field(d, staff, m->from, "club");
    if (club >= 0) {
        if (!join_list(d, (long)club, s, job_list((int)job), err, err_size))
            return 1;
        /* A copy at his source's club keeps the source's dates, unless a new game would not keep the contract end
         * (edit.c check_db_contract: the database's year to 8 years after it): much of the 3.9.68 data holds
         * 1 February 1900. Then both dates are new, as at another club: an end before the join is refused. */
        long end_year = end ? (long)rd(row_at(d, staff, s) + end->offset + 2, 2) : 0;
        int end_kept = year == 0 || (end_year >= year && end_year <= year + 8);
        if (joined && !given(m, "staff", "date_joined") && (!same_club || (!end_kept &&
                                                                          !given(m, "staff", "contract_end")))) {
            unsigned char b[8];
            date_bytes(b, 181 + leap(START_YEAR), START_YEAR); /* 1 July: the day the first season starts */
            memcpy(row_at(d, staff, s) + joined->offset, b, 8);
        }
        if (end && !given(m, "staff", "contract_end") && (!same_club || !end_kept)) {
            unsigned char b[8];
            long y = (year ? year : START_YEAR) + 2;
            date_bytes(b, 180 + leap(y), y); /* 30 June */
            memcpy(row_at(d, staff, s) + end->offset, b, 8);
        }
        if (!given(m, "staff", "wage") && !same_club)
            put_field(d, staff, s, "wage", 0); /* a new game works it out, as for most people of the 3.9.68 data */
    } else {
        /* A free agent: the dates and wage that most people with no club hold. */
        static const char *const KEEP[] = {"date_joined", "contract_end", "wage", NULL};
        size_t ss = (size_t)d->tables[staff].record->size;
        unsigned char *tmp = malloc(ss);
        if (!tmp) {
            snprintf(err, err_size, "Out of memory.");
            return 1;
        }
        memcpy(tmp, row_at(d, staff, s), ss);
        static const char *const ALL_BUT[] = {"id", "first_name", "second_name", "common_name", "born", "age", "nation",
                                              "nation2", "b22", "b23", "national_club", "national_job", "d29", "d31",
                                              "club", "club_job", "value", "adaptability", "ambition",
                                              "determination", "loyalty", "pressure", "professionalism",
                                              "sportsmanship", "temperament", "b5e", "b5f", "b60",
                                              "preferences_clubs", "preferences_staff", "player", "unknown_95",
                                              "non_player", NULL};
        if (!fill_common(d, staff, s, has_no_club, ALL_BUT)) {
            free(tmp);
            snprintf(err, err_size, "Out of memory.");
            return 1;
        }
        for (int q = 0; KEEP[q]; q++) {
            const schema_field *f = fld(d, staff, KEEP[q]);
            if (f && given(m, "staff", KEEP[q]))
                memcpy(row_at(d, staff, s) + f->offset, tmp + f->offset, (size_t)f->size);
        }
        /* Only the three fields come from there; the rest of the row is as it was. */
        for (int j = 0; j < d->tables[staff].record->field_count; j++) {
            const schema_field *f = &d->tables[staff].record->fields[j];
            int k3 = 0;
            for (int q = 0; KEEP[q]; q++)
                k3 |= strcmp(KEEP[q], f->name) == 0;
            if (!k3)
                memcpy(row_at(d, staff, s) + f->offset, tmp + f->offset, (size_t)f->size);
        }
        free(tmp);
        if (given(m, "staff", "contract_end") || given(m, "staff", "wage")) {
            snprintf(err, err_size, "staff %ld has no club, so a new game gives him no contract and no wage. Give "
                     "--set staff new club=... or leave out contract_end and wage.", s);
            return 1;
        }
    }
    return 0;
}

static int finish_club(create_run *r, int index, dataset *d, char *err, size_t err_size) {
    made *m = &r->m[index];
    int clubs = table_of(d, "club");
    long c = m->club;
    if (!given(m, "club", "name")) {
        snprintf(err, err_size, "--create club: give the new club a name: --set club new name=...");
        return 1;
    }
    if (m->from < 0) {
        static const char *const NEED[] = {"nation", "division", "stadium", "reputation", NULL};
        for (int q = 0; NEED[q]; q++)
            if (!given(m, "club", NEED[q])) {
                snprintf(err, err_size, "--create club: a blank form needs --set club new %s=...", NEED[q]);
                return 1;
            }
    }
    if (!given(m, "club", "last_division"))
        put_field(d, clubs, c, "last_division", get_field(d, clubs, c, "division"));
    if (!check_division(d, c, (long)get_field(d, clubs, c, "division"), "division", err, err_size) ||
        !check_division(d, c, (long)get_field(d, clubs, c, "last_division"), "last_division", err, err_size))
        return 1;
    if (m->from < 0) {
        /* The bytes the schema does not name, and the colours, from the club of the division with the middle
         * reputation (the lower of the two middle ones, ties by the lower row). */
        int64_t division = get_field(d, clubs, c, "division");
        int k = club_span(d, clubs);
        const struct dataset_span *sp = &d->tables[clubs].spans[k];
        long *list = malloc((size_t)sp->read_rows * sizeof *list + 1);
        long n = 0;
        if (!list) {
            snprintf(err, err_size, "Out of memory.");
            return 1;
        }
        /* The clubs of the division in the database as read: a change of this edit may have moved them. */
        for (long q = sp->first_row; q < sp->first_row + sp->read_rows && q - sp->first_row < r->clubs; q++)
            if (r->division[q - sp->first_row] == division)
                list[n++] = q;
        if (n == 0) {
            free(list);
            snprintf(err, err_size, "club %ld division: no club of the database plays in club_comp %lld, so it is no "
                     "league (a cup or a league the database does not use).", c, (long long)division);
            return 1;
        }
        for (long a = 1; a < n; a++) /* by reputation, then row */
            for (long b = a; b > 0; b--) {
                int64_t x = get_field(d, clubs, list[b - 1], "reputation"), y = get_field(d, clubs, list[b],
                                                                                          "reputation");
                if (x > y || (x == y && list[b - 1] > list[b])) {
                    long t = list[b];
                    list[b] = list[b - 1];
                    list[b - 1] = t;
                }
            }
        long tmpl = list[(n - 1) / 2];
        free(list);
        const schema_record *rec = d->tables[clubs].record;
        unsigned char *row = row_at(d, clubs, c), *from = row_at(d, clubs, tmpl);
        for (int j = 0; j < rec->field_count; j++) {
            const schema_field *f = &rec->fields[j];
            if (strncmp(f->name, "unknown_", 8) == 0 || strcmp(f->name, "colours") == 0 ||
                strcmp(f->name, "in_league") == 0)
                memcpy(row + f->offset, from + f->offset, (size_t)f->size);
        }
        static const char *const NONE[] = {"comp_060", "stadium_06e", "clubs_0b3", NULL};
        for (int q = 0; NONE[q]; q++)
            clear_links(d, clubs, c, NONE[q]);
        put_field(d, clubs, c, "id", c);
    }
    if (!given(m, "club", "short_name")) {
        const schema_field *n = fld(d, clubs, "name"), *sn = fld(d, clubs, "short_name");
        if (n && sn) {
            unsigned char *row = row_at(d, clubs, c);
            memset(row + sn->offset, 0, (size_t)sn->size);
            /* The name up to its end or the room of the short name, less its end byte (strnlen is POSIX, not C). */
            size_t len = 0;
            while (len < (size_t)n->size && len < (size_t)sn->size - 1 && row[n->offset + len])
                len++;
            memcpy(row + sn->offset, row + n->offset, len);
        }
    }
    /* No two clubs with one name: the game and its rules find clubs by name. No two clubs of a nation with one short
     * name (club records research: the game's lists show the short name). */
    const schema_field *nf = fld(d, clubs, "name"), *sf = fld(d, clubs, "short_name");
    int64_t nation = get_field(d, clubs, c, "nation");
    for (long q = 0; nf && q < d->tables[clubs].rows; q++) {
        if (q == c)
            continue;
        if (sf && is_club(d, clubs, q) && get_field(d, clubs, q, "nation") == nation &&
            same_text(row_at(d, clubs, q) + sf->offset, row_at(d, clubs, c) + sf->offset, (size_t)sf->size)) {
            char name[200];
            text_to_utf8(row_at(d, clubs, c) + sf->offset, (size_t)sf->size, name, sizeof name, 0);
            snprintf(err, err_size, "club %ld of the same nation holds the short name \"%s\" already. Give the new "
                     "club a short name of its own: --set club new short_name=....", q, name);
            return 1;
        }
        const char *b = (const char *)row_at(d, clubs, c) + nf->offset;
        if (same_text(row_at(d, clubs, q) + nf->offset, row_at(d, clubs, c) + nf->offset, (size_t)nf->size)) {
            char name[200];
            text_to_utf8((const unsigned char *)b, (size_t)nf->size, name, sizeof name, 0);
            snprintf(err, err_size, "club %ld %s holds the name \"%s\" already. The game and its rules find clubs by "
                     "name, so give the new club a name of its own.", q,
                     is_club(d, clubs, q) ? "" : "(a national team)", name);
            return 1;
        }
    }
    /* The last place: after the clubs of its last division, so no pick by place takes it (club records research). */
    int64_t last = get_field(d, clubs, c, "last_division");
    const schema_field *place = fld(d, clubs, "unknown_05f");
    if (place && last >= 0) {
        long n = 0;
        for (long q = 0; q < d->tables[clubs].rows; q++)
            if (is_club(d, clubs, q) && get_field(d, clubs, q, "last_division") == last && q != c)
                n++;
        put_field(d, clubs, c, "unknown_05f", n + 1 > 255 ? 255 : n + 1);
    }
    return 0;
}

int create_finish(create_run *r, dataset *d, int year, void (*note)(void *ctx, const char *line), void *ctx,
                  char *err, size_t err_size) {
    if (!r)
        return 0;
    /* Clubs first: a new person may join a new club. */
    for (int pass = 0; pass < 2; pass++)
        for (int i = 0; i < r->count; i++) {
            made *m = &r->m[i];
            int club = m->kind == EDIT_CREATE_CLUB;
            if (club != (pass == 0))
                continue;
            if (club ? finish_club(r, i, d, err, err_size) : finish_person(r, m, d, year, err, err_size))
                return 1;
            char line[900], label[200] = "", copy[64] = "";
            if (m->from >= 0)
                snprintf(copy, sizeof copy, ", a copy of %s %ld", club ? "club" : "staff", m->from);
            if (club) {
                int clubs = table_of(d, "club"), comps = table_of(d, "club_comp");
                const schema_field *nf = fld(d, clubs, "name");
                text_to_utf8(row_at(d, clubs, m->club) + nf->offset, (size_t)nf->size, label, sizeof label, 0);
                int64_t division = get_field(d, clubs, m->club, "division");
                long in_division = 0;
                for (long q = 0; q < d->tables[clubs].rows; q++)
                    in_division += is_club(d, clubs, q) && get_field(d, clubs, q, "division") == division;
                char comp[160] = "";
                if (comps >= 0 && division >= 0)
                    dataset_label(d, comps, (long)division, comp, sizeof comp);
                snprintf(line, sizeof line, "created club %ld (%s)%s, in club_comp %lld (%s), which holds %ld clubs "
                         "now. A league takes its clubs in the order of the club table, up to its own count.\n",
                         m->club, label, copy, (long long)division, comp, in_division);
            } else {
                int staff = table_of(d, "staff");
                int64_t c = get_field(d, staff, m->staff, "club");
                char where[64] = "a free agent";
                if (c >= 0)
                    snprintf(where, sizeof where, "at club %lld", (long long)c);
                /* The trim of a new game (database_trim_staff_tables 0x524d70, its keep loop 0x525331 to 0x525952)
                 * drops most people with no club. At database size 1 or 2 ([esp+0x17], set at 0x524e9c) it keeps one
                 * of a nation the game plays by a draw of 1 in 20 (0x5254dc), and people of other nations by later
                 * draws (0x5259a0 on). Some ability and reputation tests keep a person as well. The 3.9.68 data
                 * loses its free agents the same way: a new game of the game check kept 86 of its 2,101 English
                 * ones. The game's option load_all_players (Load every player) keeps every row (0x525353). */
                snprintf(line, sizeof line, "created staff %ld (%s %ld)%s, %s%s\n", m->staff,
                         m->kind == EDIT_CREATE_PLAYER ? "player" : "non_player",
                         m->kind == EDIT_CREATE_PLAYER ? m->player : m->non_player, copy, where,
                         c >= 0 ? "" : ". A new game may leave him out: it keeps only some people with no club, by a "
                                       "random draw. Turn on Load every player in the game's options "
                                       "(load_all_players = on) to keep every person of the database");
                for (int k = 0; k < NAMES_KINDS; k++)
                    m->copied[k] = m->from >= 0 ? (long)get_field(d, staff, m->staff, NAMES_TABLE[k]) : -1;
            }
            if (note)
                note(ctx, line);
        }
    return 0;
}

int create_count(const create_run *r) {
    return r ? r->count : 0;
}

long create_staff_row(const create_run *r, int k) {
    return r && k >= 0 && k < r->count ? r->m[k].staff : -1;
}

int create_names(create_run *r, const schema *s, edit_db_file *files, int file_count,
                 void (*note)(void *ctx, const char *line), void *ctx, char *err, size_t err_size) {
    /* First the copies' own name rows, one more use each, while the rows are still where the dataset has them. */
    for (int i = 0; r && i < r->count; i++)
        for (int k = 0; k < NAMES_KINDS; k++)
            if (r->m[i].kind != EDIT_CREATE_CLUB && r->m[i].from >= 0 && r->m[i].copied[k] >= 0 &&
                names_count_add(s, files, file_count, k, r->m[i].copied[k], 1, err, err_size))
                return 1;
    for (int i = 0; r && i < r->count; i++) {
        made *m = &r->m[i];
        if (m->kind == EDIT_CREATE_CLUB)
            continue;
        for (int k = 0; k < NAMES_KINDS; k++) {
            char line[600];
            if (!m->names[k] && m->from >= 0)
                continue;
            if (names_set(s, files, file_count, m->staff, k, m->names[k] ? m->names[k] : "", line, sizeof line, err,
                          err_size))
                return 1;
            if (m->names[k] && note)
                note(ctx, line);
        }
        if (names_check_person(s, files, file_count, m->staff, err, err_size))
            return 1;
    }
    return 0;
}

int create_check_written(const create_run *r, dataset *again, char *err, size_t err_size) {
    int staff = table_of(again, "staff");
    for (int i = 0; r && i < r->count; i++) {
        const made *m = &r->m[i];
        if (m->kind == EDIT_CREATE_CLUB)
            continue;
        for (int k = 0; k < NAMES_KINDS; k++) {
            if (!m->names[k])
                continue;
            int t = table_of(again, NAMES_TABLE[k]);
            int64_t row = get_field(again, staff, m->staff, NAMES_TABLE[k]);
            char want[NAMES_MAX_BYTES + 1], e2[200];
            const schema_field *text = t >= 0 ? fld(again, t, "name") : NULL;
            if (!text || row < 0 || row >= again->tables[t].rows ||
                names_encode(m->names[k], want, sizeof want, e2, sizeof e2) ||
                strncmp((const char *)row_at(again, t, (long)row) + text->offset, want, (size_t)text->size) != 0) {
                snprintf(err, err_size, "The new folder does not give staff %ld the %s given, so it was not kept.",
                         m->staff, NAMES_TABLE[k]);
                return 0;
            }
        }
    }
    return 1;
}

/* ---- The leagues ---- */

struct create_leagues {
    long comps;
    long *count;    /* the clubs of each club_comp row as division, in the database as read */
    int64_t mls;    /* the club_comp row of the American Major League, or -1 */
    int64_t *ids;   /* the ids of its clubs */
    long id_count;
    long first, clubs;          /* the club rows of club.dat as read */
    int64_t *division, *last;   /* their division and last_division as read */
};

static int64_t mls_comp(dataset *d) {
    int comps = table_of(d, "club_comp");
    const schema_field *nf = comps >= 0 ? fld(d, comps, "name") : NULL;
    for (long q = 0; nf && q < d->tables[comps].rows; q++)
        if (strncmp((const char *)row_at(d, comps, q) + nf->offset, "American Major League", (size_t)nf->size) == 0)
            return q;
    return -1;
}

int create_leagues_read(dataset *d, create_leagues **out, char *err, size_t err_size) {
    int comps = table_of(d, "club_comp"), clubs = table_of(d, "club");
    *out = NULL;
    if (comps < 0 || clubs < 0)
        return 0;
    create_leagues *l = calloc(1, sizeof *l);
    size_t n = (size_t)d->tables[clubs].rows + 1;
    if (!l || !(l->count = calloc((size_t)d->tables[comps].rows + 1, sizeof *l->count)) ||
        !(l->ids = calloc(n, sizeof *l->ids)) || !(l->division = calloc(n, sizeof *l->division)) ||
        !(l->last = calloc(n, sizeof *l->last))) {
        create_leagues_free(l);
        snprintf(err, err_size, "Out of memory.");
        return 1;
    }
    l->comps = d->tables[comps].rows;
    l->mls = mls_comp(d);
    const struct dataset_span *sp = &d->tables[clubs].spans[club_span(d, clubs)];
    l->first = sp->first_row;
    l->clubs = sp->rows;
    for (long q = 0; q < l->clubs; q++) {
        l->division[q] = get_field(d, clubs, l->first + q, "division");
        l->last[q] = get_field(d, clubs, l->first + q, "last_division");
    }
    for (long q = 0; q < d->tables[clubs].rows; q++) {
        int64_t v = is_club(d, clubs, q) ? get_field(d, clubs, q, "division") : -1;
        if (v >= 0 && v < l->comps)
            l->count[v]++;
        if (v >= 0 && v == l->mls)
            l->ids[l->id_count++] = get_field(d, clubs, q, "id");
    }
    *out = l;
    return 0;
}

int create_leagues_check(dataset *d, const create_leagues *l, char *err, size_t err_size) {
    int comps = table_of(d, "club_comp"), clubs = table_of(d, "club");
    if (!l || comps < 0 || clubs < 0)
        return 0;
    long *now = calloc((size_t)l->comps + 1, sizeof *now);
    if (!now) {
        snprintf(err, err_size, "Out of memory.");
        return 1;
    }
    const schema_field *nf = fld(d, comps, "name");
    for (long q = 0; q < d->tables[clubs].rows; q++) {
        if (!is_club(d, clubs, q))
            continue;
        /* A division or last division that the edit gives (a new club, or a changed value): a league that clubs of
         * the database play in, as read. A cup or an unused row would be no league. */
        long o = q - l->first;
        for (int k = 0; k < 2; k++) {
            int64_t x = get_field(d, clubs, q, k ? "last_division" : "division");
            int64_t was = o >= 0 && o < l->clubs ? (k ? l->last[o] : l->division[o]) : -3;
            if (x == was || x < 0 || (x < l->comps && l->count[x] > 0))
                continue;
            char name[160] = "";
            if (nf && x < l->comps)
                text_to_utf8(row_at(d, comps, (long)x) + nf->offset, (size_t)nf->size, name, sizeof name, 0);
            snprintf(err, err_size, "club %ld %s: no club of the database plays in club_comp %lld (%s), so it is no "
                     "league (a cup or a league the database does not use).", q, k ? "last_division" : "division",
                     (long long)x, name);
            free(now);
            return 1;
        }
        int64_t v = get_field(d, clubs, q, "division");
        if (v < 0 || v >= l->comps)
            continue;
        now[v]++;
        int known = v != l->mls;
        for (long i = 0; !known && i < l->id_count; i++)
            known = l->ids[i] == get_field(d, clubs, q, "id");
        if (!known) {
            snprintf(err, err_size, "club %ld: the game knows the %ld clubs of the American Major League by their "
                     "ids and stops with a message box at any other club of that division. Put the "
                     "club in another division.", q, l->id_count);
            free(now);
            return 1;
        }
    }
    /* A division of no nation (A Lower Division and the like, nation -2) holds the clubs of the database with no
     * league: it has no count of its own. */
    for (long v = 0; v < l->comps; v++)
        if (now[v] != l->count[v] && get_field(d, comps, v, "nation") >= 0) {
            char name[160] = "";
            if (nf)
                text_to_utf8(row_at(d, comps, v) + nf->offset, (size_t)nf->size, name, sizeof name, 0);
            if (l->count[v] == 0)
                snprintf(err, err_size, "club_comp %ld (%s): no club of the database plays in it, so it is no league "
                         "(a cup or a league the database does not use). Give a club a division that clubs of the "
                         "database play in.", v, name);
            else if (now[v] > l->count[v])
                snprintf(err, err_size, "club_comp %ld (%s) is full: it holds %ld club%s in the database, and the "
                         "edit puts %ld in it. Each division keeps its club count, because a league of the game takes the "
                         "clubs of its division in club table order up to a fixed count, and a club past the count "
                         "plays no league. Move a club out of the division first (--set club <row> division=... or "
                         "division=none) for each club you add.", v, name, l->count[v], l->count[v] == 1 ? "" : "s",
                         now[v]);
            else
                snprintf(err, err_size, "club_comp %ld (%s) holds %ld club%s after the changes and %ld in the database. "
                         "Each division keeps its club count, because a new game stops at a league with fewer clubs. "
                         "Put a club in the division (--set club <row> division=%ld) for each club you move out.", v,
                         name, now[v], now[v] == 1 ? "" : "s", l->count[v], v);
            free(now);
            return 1;
        }
    free(now);
    return 0;
}

void create_leagues_free(create_leagues *l) {
    if (!l)
        return;
    free(l->count);
    free(l->ids);
    free(l->division);
    free(l->last);
    free(l);
}

void create_free(create_run *r) {
    if (!r)
        return;
    for (int i = 0; i < r->count; i++)
        for (int k = 0; k < NAMES_KINDS; k++)
            free(r->m[i].names[k]);
    free(r->m);
    free(r->division);
    free(r);
}
