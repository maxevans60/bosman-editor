/* Saved searches. See saved.h.
 * Copyright (C) 2026 Bosman Editor authors. GPL v3 or later (LICENSE). */
#include "saved.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "files.h"
#include "json.h"
#include "search.h"
#include "version.h"

static char *copy_text(const char *s) {
    if (!s)
        return NULL;
    size_t n = strlen(s) + 1;
    char *d = malloc(n);
    if (d)
        memcpy(d, s, n);
    return d;
}

char *saved_path(const char *folder) { return path_join(folder, SAVED_FILE); }

void saved_search_free(saved_search *s) {
    free(s->name);
    for (int i = 0; i < s->where_count; i++)
        free(s->where[i]);
    free(s->where);
    free(s->columns);
    free(s->sort);
    memset(s, 0, sizeof *s);
}

void saved_list_free(saved_list *list) {
    for (int i = 0; i < list->count; i++)
        saved_search_free(&list->items[i]);
    free(list->items);
    memset(list, 0, sizeof *list);
}

int saved_search_copy(saved_search *out, const saved_search *s) {
    memset(out, 0, sizeof *out);
    out->kind = s->kind;
    out->limit = s->limit;
    out->name = copy_text(s->name);
    out->columns = copy_text(s->columns);
    out->sort = copy_text(s->sort);
    out->where = calloc((size_t)s->where_count + 1, sizeof *out->where);
    int failed = !out->name || (s->columns && !out->columns) || (s->sort && !out->sort) || !out->where;
    for (int i = 0; i < s->where_count && !failed; i++) {
        out->where[i] = copy_text(s->where[i]);
        failed = !out->where[i];
        out->where_count += !failed;
    }
    if (failed)
        saved_search_free(out);
    return failed;
}

int saved_name_check(const char *name, char *err, size_t err_size) {
    size_t chars = 0;
    for (const unsigned char *p = (const unsigned char *)name; *p; p++) {
        if (*p < 0x20 || *p == 0x7f) {
            snprintf(err, err_size, "A saved search name cannot hold a tab, a new line or another control character.");
            return 1;
        }
        chars += (*p & 0xc0) != 0x80;
    }
    if (chars == 0 || chars > SAVED_NAME_MAX) {
        snprintf(err, err_size, "A saved search name has 1 to %d characters.", SAVED_NAME_MAX);
        return 1;
    }
    return 0;
}

int saved_find(const saved_list *list, const char *name) {
    for (int i = 0; i < list->count; i++)
        if (strcmp(list->items[i].name, name) == 0)
            return i;
    return -1;
}

int saved_put(saved_list *list, const saved_search *item) {
    saved_search copy;
    if (saved_search_copy(&copy, item))
        return 1;
    int at = saved_find(list, item->name);
    if (at >= 0) {
        saved_search_free(&list->items[at]);
        list->items[at] = copy;
        return 0;
    }
    saved_search *items = realloc(list->items, (size_t)(list->count + 1) * sizeof *items);
    if (!items) {
        saved_search_free(&copy);
        return 1;
    }
    list->items = items;
    list->items[list->count++] = copy;
    return 0;
}

void saved_remove(saved_list *list, int index) {
    if (index < 0 || index >= list->count)
        return;
    saved_search_free(&list->items[index]);
    memmove(&list->items[index], &list->items[index + 1], (size_t)(list->count - index - 1) * sizeof *list->items);
    list->count--;
}

/* Reading */

static const char *optional_text(const json_value *v, int *bad) {
    if (!v || v->kind == JSON_NULL)
        return NULL;
    if (v->kind != JSON_STRING) {
        *bad = 1;
        return NULL;
    }
    return v->string;
}

static int read_item(const json_value *v, saved_search *out) {
    memset(out, 0, sizeof *out);
    out->limit = -1;
    if (!v || v->kind != JSON_OBJECT)
        return 1;
    const char *name = json_string(json_get(v, "name"));
    const char *kind = json_string(json_get(v, "kind"));
    const json_value *where = json_get(v, "where");
    const json_value *limit = json_get(v, "limit");
    int bad = 0;
    char why[200];
    if (!name || saved_name_check(name, why, sizeof why) || !kind || search_kind_from_name(kind) < 0)
        return 1;
    const char *columns = optional_text(json_get(v, "columns"), &bad);
    const char *sort = optional_text(json_get(v, "sort"), &bad);
    if (bad || (where && where->kind != JSON_ARRAY))
        return 1;
    if (limit && limit->kind != JSON_NULL) {
        int n;
        if (!json_int(limit, &n) || n < -1)
            return 1;
        out->limit = n; /* at most SAVED_LIMIT_MAX, the int range */
    }
    out->kind = search_kind_from_name(kind);
    out->name = copy_text(name);
    out->columns = copy_text(columns);
    out->sort = copy_text(sort);
    size_t count = where ? where->count : 0;
    out->where = calloc(count + 1, sizeof *out->where);
    if (!out->name || !out->where || (columns && !out->columns) || (sort && !out->sort))
        return 2;
    for (size_t i = 0; i < count; i++) {
        const char *w = json_string(&where->items[i]);
        if (!w)
            return 1;
        if (!(out->where[out->where_count] = copy_text(w)))
            return 2;
        out->where_count++;
    }
    return 0;
}

int saved_load(const char *folder, saved_list *out, char *err, size_t err_size) {
    memset(out, 0, sizeof *out);
    char *path = saved_path(folder);
    if (!path) {
        snprintf(err, err_size, "Out of memory.");
        return 1;
    }
    int kind = path_kind(path);
    if (kind == PATH_NONE) {
        free(path);
        return 0;
    }
    char why[512];
    size_t size = 0;
    unsigned char *text = read_file(path, &size, why, sizeof why);
    if (!text) {
        snprintf(err, err_size, "The saved searches file %s cannot be read: %s.", path, why);
        free(path);
        return 1;
    }
    json_value *root = json_parse((const char *)text, size, why, sizeof why);
    free(text);
    int failed = 0;
    int version = 0;
    const json_value *list = root ? json_get(root, "searches") : NULL;
    if (!root) {
        snprintf(err, err_size, "The saved searches file %s is not valid JSON (%s). Mend it or move it away; the "
                                "app does not write over it.", path, why);
        failed = 1;
    } else if (!json_int(json_get(root, "saved_searches_version"), &version) || version < 1) {
        snprintf(err, err_size, "%s is not a Bosman Editor saved searches file: it has no saved_searches_version. "
                                "Move it away; the app does not write over it.", path);
        failed = 1;
    } else if (version > SAVED_VERSION) {
        snprintf(err, err_size, "The saved searches file %s is from a newer Bosman Editor (file version %d; this "
                                "app, %s, reads version %d). Get the newest app from %s.", path, version,
                 BOSMAN_VERSION, SAVED_VERSION, BOSMAN_RELEASES_URL);
        failed = 1;
    } else if (!list || list->kind != JSON_ARRAY) {
        snprintf(err, err_size, "The saved searches file %s has no list of searches. Mend it or move it away; the "
                                "app does not write over it.", path);
        failed = 1;
    }
    for (size_t i = 0; !failed && i < list->count; i++) {
        saved_search one;
        int r = read_item(&list->items[i], &one);
        if (r == 0 && saved_find(out, one.name) < 0 && saved_put(out, &one) == 0) {
            saved_search_free(&one);
            continue;
        }
        char one_name[256];
        snprintf(one_name, sizeof one_name, "%s", one.name ? one.name : "");
        saved_search_free(&one);
        if (r == 2 || (r == 0 && saved_find(out, one_name) < 0))
            snprintf(err, err_size, "Out of memory.");
        else if (r == 0)
            snprintf(err, err_size, "The saved searches file %s holds two searches with one name. Mend it or move "
                     "it away; the app does not write over it.", path);
        else
            snprintf(err, err_size, "Saved search %zu of the file %s is not a search the app knows (it needs a name, "
                     "a kind of player, staff or team, and texts for where, columns and sort). Mend it or move "
                     "it away; the app does not write over it.", i + 1, path);
        failed = 1;
    }
    json_free(root);
    free(path);
    if (failed)
        saved_list_free(out);
    return failed;
}

/* Writing */

static void put_string(FILE *f, const char *s) {
    if (!s) {
        fputs("null", f);
        return;
    }
    fputc('"', f);
    for (const unsigned char *p = (const unsigned char *)s; *p; p++) {
        if (*p == '"' || *p == '\\')
            fprintf(f, "\\%c", *p);
        else if (*p < 0x20 || *p == 0x7f)
            fprintf(f, "\\u%04x", *p);
        else
            fputc(*p, f);
    }
    fputc('"', f);
}

static int saved_store(const char *folder, const saved_list *list, char *err, size_t err_size) {
    char *path = saved_path(folder);
    size_t n = path ? strlen(path) + 32 : 0;
    char *tmp = path ? malloc(n) : NULL;
    if (!tmp) {
        free(path);
        snprintf(err, err_size, "Out of memory.");
        return 1;
    }
    snprintf(tmp, n, "%s.%ld.new", path, process_id());
    FILE *f = open_write(tmp);
    if (!f) {
        snprintf(err, err_size, "The saved searches file %s cannot be written: %s.", tmp, strerror(errno));
        free(tmp);
        free(path);
        return 1;
    }
    fprintf(f, "{\n  \"saved_searches_version\": %d,\n  \"searches\": [", SAVED_VERSION);
    for (int i = 0; i < list->count; i++) {
        const saved_search *s = &list->items[i];
        fputs(i ? ",\n    {\"name\": " : "\n    {\"name\": ", f);
        put_string(f, s->name);
        fputs(", \"kind\": ", f);
        put_string(f, search_kind_name((search_kind)s->kind));
        fputs(",\n     \"where\": [", f);
        for (int k = 0; k < s->where_count; k++) {
            if (k)
                fputs(", ", f);
            put_string(f, s->where[k]);
        }
        fputs("],\n     \"columns\": ", f);
        put_string(f, s->columns);
        fputs(", \"sort\": ", f);
        put_string(f, s->sort);
        fprintf(f, ", \"limit\": %ld}", s->limit < 0 ? -1L : s->limit);
    }
    fputs(list->count ? "\n  ]\n}\n" : "]\n}\n", f);
    int failed = ferror(f) != 0;
    failed |= fclose(f) != 0;
    if (failed || replace_file(tmp, path)) {
        snprintf(err, err_size, "The saved searches file %s cannot be written%s%s.", path, failed ? "" : ": ",
                 failed ? "" : strerror(errno));
        remove_file(tmp);
        failed = 1;
    }
    free(tmp);
    free(path);
    return failed;
}

/* The lock: a file that only one program at a time can make. A lock older than a few seconds is from a program that
 * stopped while it held it. */
static int lock_take(const char *lock, char *err, size_t err_size) {
    for (int tries = 0; tries < 100; tries++) {
        int r = create_new_file(lock);
        if (r == 0)
            return 0;
        if (r == 2)
            break;
        if (tries == 60) /* three seconds */
            remove_file(lock);
        sleep_ms(50);
    }
    snprintf(err, err_size, "The saved searches cannot be changed: the lock file %s cannot be made.", lock);
    return 1;
}

int saved_change(const char *folder, const saved_search *put, const char *remove_name, int *removed, char *err,
                 size_t err_size) {
    char why[1024];
    if (removed)
        *removed = 0;
    if (make_folders(folder, why, sizeof why)) {
        snprintf(err, err_size, "The settings folder %s cannot be made: %s.", folder, why);
        return 1;
    }
    char *lock = path_join(folder, "saved-searches.lock");
    if (!lock) {
        snprintf(err, err_size, "Out of memory.");
        return 1;
    }
    if (lock_take(lock, err, err_size)) {
        free(lock);
        return 1;
    }
    saved_list list;
    int failed = saved_load(folder, &list, err, err_size);
    if (!failed && put && saved_put(&list, put)) {
        snprintf(err, err_size, "Out of memory.");
        failed = 1;
    }
    int found = 0;
    if (!failed && remove_name) {
        int at = saved_find(&list, remove_name);
        found = at >= 0;
        if (removed)
            *removed = found;
        saved_remove(&list, at);
    }
    if (!failed && (put || found))
        failed = saved_store(folder, &list, err, err_size);
    saved_list_free(&list);
    remove_file(lock);
    free(lock);
    return failed;
}
