/* Scout list export.
 *
 * The file is the one the game's PLAYER_SEARCH::save_to_file (0x7b3660 in the original 3.9.68) writes and
 * load_from_file (0x7b2bf0) reads, after the game's research of 9 December 2026 (docs/research/2026-12-09-save-parts.md,
 * section 6):
 *   the head of a search from magic to game_seed (0x16b bytes), results_capacity s32, results_count s32, the results
 *   (search_result records, 0x2d bytes), the filters (0x99 bytes), two nation names (a u32 length and the name; length
 *   0 for none), 0x11 bytes, assigned_club s32 (-1: no club table follows), and a u32 trailer 0xf2fffff2.
 * The game lists a file in its Load dialog only when the magic is 0x24a9e, the version 1 and the list type 1 (the Short
 * List). The writer copies the head, the filters and the 0x11 bytes from the Short List of a human manager in the
 * save, so the game seed is the save's, and writes what the game's own add (0x7af720) writes in a new result: the
 * person's names, row and birth date, flags 0, ratings 0, note 255.
 * Copyright (C) 2026 Bosman Editor authors. GPL v3 or later (LICENSE). */
#include "scoutlist.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "files.h"
#include "text.h"

#define HEAD_SIZE 0x16b
#define FILTERS_SIZE 0x99
#define AFTER_SIZE 0x11
#define TRAILER 0xf2fffff2u
#define MAGIC 0x24a9eu
#define NATION_FILTER_A 0x18 /* the two nation filters, s32 rows, written as names (0x7b3919, 0x7b3aaf) */
#define NATION_FILTER_B 0x1e

static int32_t s32_at(const unsigned char *p) {
    return (int32_t)((uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24);
}

static void put32(unsigned char *p, uint32_t v) {
    p[0] = (unsigned char)(v & 0xff);
    p[1] = (unsigned char)(v >> 8 & 0xff);
    p[2] = (unsigned char)(v >> 16 & 0xff);
    p[3] = (unsigned char)(v >> 24 & 0xff);
}

static int ends_with_pls(const char *s) {
    size_t n = strlen(s);
    if (n < 5)
        return 0;
    const char *e = s + n - 4;
    return e[0] == '.' && (e[1] | 32) == 'p' && (e[2] | 32) == 'l' && (e[3] | 32) == 's';
}

int scoutlist_path_check(const char *path, const char *source, char *err, size_t err_size) {
    if (!path || !ends_with_pls(path)) {
        snprintf(err, err_size, "A scout list file name ends in .pls, as the game's Load lists only those.");
        return 1;
    }
    if (source && same_file(path, source)) {
        snprintf(err, err_size, "%s is the save itself. Choose another file name.", path);
        return 1;
    }
    return 0;
}

/* UTF-8 to windows-1252, up to max bytes; a character the code page does not have becomes '?'. */
static size_t to_1252(const char *in, unsigned char *out, size_t max) {
    static const uint16_t HIGH[32] = {
        0x20ac, 0, 0x201a, 0x0192, 0x201e, 0x2026, 0x2020, 0x2021, 0x02c6, 0x2030, 0x0160, 0x2039, 0x0152, 0,
        0x017d, 0, 0, 0x2018, 0x2019, 0x201c, 0x201d, 0x2022, 0x2013, 0x2014, 0x02dc, 0x2122, 0x0161, 0x203a,
        0x0153, 0, 0x017e, 0x0178,
    };
    size_t n = 0;
    const unsigned char *p = (const unsigned char *)in;
    while (*p && n < max) {
        unsigned c = *p++;
        if (c >= 0xc0 && c < 0xe0 && (p[0] & 0xc0) == 0x80) {
            c = (c & 0x1f) << 6 | (p[0] & 0x3f);
            p++;
        } else if (c >= 0xe0 && c < 0xf0 && (p[0] & 0xc0) == 0x80 && (p[1] & 0xc0) == 0x80) {
            c = (c & 0x0f) << 12 | (unsigned)(p[0] & 0x3f) << 6 | (p[1] & 0x3f);
            p += 2;
        } else if (c >= 0x80) {
            while ((*p & 0xc0) == 0x80)
                p++;
            c = '?';
        }
        unsigned char b = '?';
        if (c < 0x80 && c >= 0x20)
            b = (unsigned char)c;
        else if (c >= 0xa0 && c <= 0xff)
            b = (unsigned char)c;
        else
            for (int k = 0; k < 32; k++)
                if (HIGH[k] && HIGH[k] == c)
                    b = (unsigned char)(0x80 + k);
        out[n++] = b;
    }
    return n;
}

static int compare_rows(const void *a, const void *b) {
    long x = *(const long *)a, y = *(const long *)b;
    return (x > y) - (x < y);
}

static const schema_field *need(const schema_record *r, const char *name, field_type type, int *ok) {
    const schema_field *f = r ? schema_find_field(r, name) : NULL;
    if (!f || f->type != type || f->count != 1)
        *ok = 0;
    return f;
}

int scoutlist_write(dataset *d, const long *rows, long count, const char *path, long *written, char *err,
                    size_t err_size) {
    *written = 0;
    int ts = dataset_find_table(d, "scout_manager.dat/searches/search");
    int tt = dataset_find_table(d, "scout_manager.dat/searches/tail");
    int staff_t = dataset_find_table(d, "staff");
    const schema_record *result = schema_find_record(d->schema, "search_result");
    if (!d->is_save || ts < 0 || tt < 0 || staff_t < 0 || !d->tables[staff_t].record ||
        d->tables[ts].rows != d->tables[tt].rows) {
        snprintf(err, err_size, "A scout list needs a save: the game reads the list against the save's short list "
                 "and its game seed, which a database does not hold.");
        return 1;
    }
    const schema_record *sr = d->tables[ts].record, *tr = d->tables[tt].record, *pr = d->tables[staff_t].record;
    int ok = 1;
    const schema_field *manager = need(sr, "manager", FIELD_LINK, &ok), *list_type = need(sr, "list_type", FIELD_U8, &ok);
    const schema_field *magic = need(sr, "magic", FIELD_U32, &ok), *seed = need(sr, "game_seed", FIELD_U32, &ok);
    const schema_field *ftitle = need(sr, "title", FIELD_TEXT, &ok), *pass = need(sr, "lock_password", FIELD_TEXT, &ok);
    const schema_field *filters = tr ? schema_find_field(tr, "filters") : NULL;
    const schema_field *after = tr ? schema_find_field(tr, "unknown_99") : NULL;
    const schema_field *p_first = need(pr, "first_name", FIELD_LINK, &ok), *p_second = need(pr, "second_name", FIELD_LINK, &ok);
    const schema_field *p_common = need(pr, "common_name", FIELD_LINK, &ok), *p_born = need(pr, "born", FIELD_DATE, &ok);
    const schema_field *p_player = need(pr, "player", FIELD_LINK, &ok);
    const schema_field *r_first = need(result, "first_name", FIELD_LINK, &ok), *r_second = need(result, "second_name", FIELD_LINK, &ok);
    const schema_field *r_common = need(result, "common_name", FIELD_LINK, &ok), *r_staff = need(result, "staff", FIELD_LINK, &ok);
    const schema_field *r_born = need(result, "born", FIELD_DATE, &ok), *r_note = need(result, "note_rating", FIELD_U8, &ok);
    /* The fields the writer changes lie in the head it copies, from magic to game_seed. */
    const schema_field *changed[3] = {ftitle, pass, list_type};
    for (int i = 0; ok && i < 3; i++)
        ok = changed[i]->offset >= magic->offset && changed[i]->offset + changed[i]->size <= seed->offset;
    if (!ok || !filters || filters->size != FILTERS_SIZE || !after || after->size != AFTER_SIZE || !result ||
        result->size != 0x2d || seed->offset + 4 - magic->offset != HEAD_SIZE || ftitle->size != SCOUTLIST_TITLE_MAX + 1) {
        snprintf(err, err_size, "The schema file does not describe the short list as this Bosman Editor writes it, "
                 "so it cannot write a scout list. Get a later Bosman Editor.");
        return 1;
    }
    /* The Short List of the first human manager: a search with a manager and list type 1. */
    long template_row = -1;
    for (long r = 0; r < d->tables[ts].rows && template_row < 0; r++) {
        const unsigned char *rec = dataset_row(d, ts, r, err, err_size);
        if (!rec)
            return 1;
        int32_t m = s32_at(rec + manager->offset);
        if (m >= 0 && m < d->tables[staff_t].rows && rec[list_type->offset] == 1 && s32_at(rec + magic->offset) == (int32_t)MAGIC)
            template_row = r;
    }
    if (template_row < 0) {
        snprintf(err, err_size, "This save holds no short list of a human manager, so the game would not take a "
                 "scout list made from it.");
        return 1;
    }
    const unsigned char *head = dataset_row(d, ts, template_row, err, err_size);
    const unsigned char *tail = head ? dataset_row(d, tt, template_row, err, err_size) : NULL;
    if (!tail)
        return 1;
    /* The players, sorted by staff row and each once, as the game keeps a list (its add sorts after each entry,
     * 0x7afa43, and a Save As of a loaded list writes them in that order). */
    long *keep = malloc((size_t)(count > 0 ? count : 1) * sizeof *keep);
    if (!keep) {
        snprintf(err, err_size, "Out of memory.");
        return 1;
    }
    long players = 0;
    for (long i = 0; i < count; i++) {
        const unsigned char *p = rows[i] >= 0 && rows[i] < d->tables[staff_t].rows ? dataset_row(d, staff_t, rows[i], err, err_size) : NULL;
        if (p && s32_at(p + p_player->offset) >= 0)
            keep[players++] = rows[i];
    }
    qsort(keep, (size_t)players, sizeof *keep, compare_rows);
    long unique = 0;
    for (long i = 0; i < players; i++)
        if (!unique || keep[unique - 1] != keep[i])
            keep[unique++] = keep[i];
    players = unique;
    if (!players) {
        free(keep);
        snprintf(err, err_size, "The search found no players, so there is no list to write.");
        return 1;
    }
    size_t size = HEAD_SIZE + 8 + (size_t)players * 0x2d + FILTERS_SIZE + 8 + AFTER_SIZE + 4 + 4;
    unsigned char *buf = calloc(1, size);
    if (!buf) {
        free(keep);
        snprintf(err, err_size, "Out of memory.");
        return 1;
    }
    unsigned char *at = buf;
    memcpy(at, head + magic->offset, HEAD_SIZE);
    at[list_type->offset - magic->offset] = 1;
    /* The title: the file name without its folder and .pls, as the game names a list it loads (load_search_file
     * 0x804cd0). The game writes a text and its 0 byte and leaves the bytes after it, so this does too. */
    const char *base = path;
    for (const char *c = path; *c; c++)
        if (*c == '/' || *c == '\\')
            base = c + 1;
    char title[SCOUTLIST_TITLE_MAX + 1];
    size_t tl = strlen(base) - 4 < sizeof title - 1 ? strlen(base) - 4 : sizeof title - 1;
    memcpy(title, base, tl);
    title[tl] = 0;
    unsigned char *t = at + (ftitle->offset - magic->offset);
    t[to_1252(title, t, SCOUTLIST_TITLE_MAX)] = 0;
    /* The owner stays the save's own (empty in the saves checked): the save holds no name for a human manager in its
     * name tables, and the game's Save As writes the manager's name there, which its load does not need. */
    memset(at + (pass->offset - magic->offset), 0, (size_t)pass->size); /* no lock */
    at += HEAD_SIZE;
    put32(at, (uint32_t)players); /* the capacity equals the count: a smaller one overruns the game's array */
    put32(at + 4, (uint32_t)players);
    at += 8;
    for (long i = 0; i < players; i++) {
        const unsigned char *p = dataset_row(d, staff_t, keep[i], err, err_size);
        if (!p) {
            free(keep);
            free(buf);
            return 1;
        }
        memcpy(at + r_first->offset, p + p_first->offset, 4);
        memcpy(at + r_second->offset, p + p_second->offset, 4);
        memcpy(at + r_common->offset, p + p_common->offset, 4);
        put32(at + r_staff->offset, (uint32_t)keep[i]);
        memcpy(at + r_born->offset, p + p_born->offset, 8);
        at[r_note->offset] = 0xff; /* no scout report */
        at += 0x2d;
    }
    memcpy(at, tail + filters->offset, FILTERS_SIZE);
    put32(at + NATION_FILTER_A, 0xffffffffu);
    put32(at + NATION_FILTER_B, 0xffffffffu);
    at += FILTERS_SIZE;
    put32(at, 0); /* no nation names */
    put32(at + 4, 0);
    at += 8;
    memcpy(at, tail + after->offset, AFTER_SIZE);
    at += AFTER_SIZE;
    put32(at, 0xffffffffu); /* no assigned club, so no club table */
    put32(at + 4, TRAILER);
    at += 8;
    free(keep);
    FILE *f = open_write(path);
    if (!f) {
        snprintf(err, err_size, "The scout list %s cannot be written.", path);
        free(buf);
        return 1;
    }
    size_t put = fwrite(buf, 1, size, f);
    int closed = fclose(f);
    free(buf);
    if (put != size || closed != 0) {
        snprintf(err, err_size, "The scout list %s could not be written in full.", path);
        return 1;
    }
    *written = players;
    return 0;
}

int scoutlist_read(const char *path, long **rows, long *count, char *title, size_t title_size, char *err,
                   size_t err_size) {
    *rows = NULL;
    *count = 0;
    size_t size = 0;
    char why[256];
    unsigned char *data = read_file(path, &size, why, sizeof why);
    if (!data) {
        snprintf(err, err_size, "%s cannot be read: %s.", path, why);
        return 1;
    }
    int good = size >= HEAD_SIZE + 8 && s32_at(data) == (int32_t)MAGIC && data[4] == 1 && data[5] == 1;
    long n = good ? s32_at(data + HEAD_SIZE + 4) : 0;
    long cap = good ? s32_at(data + HEAD_SIZE) : 0;
    size_t need = HEAD_SIZE + 8 + (size_t)(n > 0 ? n : 0) * 0x2d + FILTERS_SIZE + 8 + AFTER_SIZE + 8;
    if (!good || n < 0 || cap < n || n > (long)(size / 0x2d) || size != need) {
        snprintf(err, err_size, "%s is not a short list file as this app writes it.", path);
        free(data);
        return 1;
    }
    if (title_size)
        text_to_utf8(data + 6, SCOUTLIST_TITLE_MAX + 1, title, title_size, 0);
    *rows = malloc((size_t)(n ? n : 1) * sizeof **rows);
    if (!*rows) {
        free(data);
        snprintf(err, err_size, "Out of memory.");
        return 1;
    }
    for (long i = 0; i < n; i++)
        (*rows)[i] = s32_at(data + HEAD_SIZE + 8 + (size_t)i * 0x2d + 0xc);
    *count = n;
    free(data);
    return 0;
}
