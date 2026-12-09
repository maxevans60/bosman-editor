/* Reads a sectioned save part.
 * Copyright (C) 2026 Bosman Editor authors. GPL v3 or later (LICENSE). */
#include "sections.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* A whole number of a type at p, little-endian. */
static long long int_at(field_type type, const unsigned char *p) {
    switch (type) {
    case FIELD_S8: return (int8_t)p[0];
    case FIELD_U8: return p[0];
    case FIELD_S16: return (int16_t)(uint16_t)(p[0] | p[1] << 8);
    case FIELD_U16: return (uint16_t)(p[0] | p[1] << 8);
    case FIELD_S32:
    case FIELD_LINK:
        return (int32_t)((uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24);
    case FIELD_U32: return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
    default: return 0;
    }
}

static int add_span(section_list *l, section_span s) {
    if (l->count == l->capacity) {
        int cap = l->capacity ? l->capacity * 2 : 32;
        section_span *n = realloc(l->spans, (size_t)cap * sizeof *n);
        if (!n)
            return 0;
        l->spans = n;
        l->capacity = cap;
    }
    l->spans[l->count++] = s;
    return 1;
}

typedef struct {
    const char *part;
    const unsigned char *data;
    size_t size;
    section_list *out;
    char *err;
    size_t err_size;
} walk_ctx;

static int fail(walk_ctx *w, const char *what, const char *section) {
    snprintf(w->err, w->err_size,
             "The part %s of this save does not fit the sections of the schema file (%s %s), so the app leaves out its "
             "tables. An older game writes another layout.", w->part, what, section);
    return 0;
}

static int walk(walk_ctx *w, const schema_section *list, int n, size_t *at, const schema_section *group, long repeat,
                int top) {
    /* The offset of the one record of each section that has one, for count_field and if_field. */
    size_t one[64];
    int has_one[64] = {0};
    if (n > 64)
        return fail(w, "too many sections in", group ? group->name : "the part");
    for (int i = 0; i < n; i++) {
        const schema_section *x = &list[i];
        if (x->optional && *at == w->size)
            return 1; /* a part from an older game ends before it */
        if (x->if_field) {
            if (!has_one[x->if_section])
                return fail(w, "no record for the test of the section", x->name);
            if (int_at(x->if_field->type, w->data + one[x->if_section] + x->if_field->offset) < x->if_at_least)
                continue;
        }
        long long count;
        if (x->kind == SECTION_VALUE || x->has_count) {
            if (w->size - *at < (size_t)x->value_size)
                return fail(w, "it ends inside the section", x->name);
            count = int_at(x->value_type, w->data + *at);
            *at += (size_t)x->value_size;
            if (x->kind == SECTION_VALUE) {
                section_span s = {x, group, repeat, *at - (size_t)x->value_size, 1, count};
                if (!add_span(w->out, s))
                    return fail(w, "out of memory at", x->name);
                continue;
            }
        } else if (x->count_field) {
            if (!has_one[x->count_section])
                return fail(w, "no record for the count of the section", x->name);
            count = int_at(x->count_field->type, w->data + one[x->count_section] + x->count_field->offset);
        } else {
            count = x->rows;
        }
        if (count < 0)
            return fail(w, "a count below 0 in the section", x->name);
        if (x->kind == SECTION_RECORDS) {
            size_t rs = (size_t)x->record->size;
            if ((unsigned long long)count > (w->size - *at) / rs)
                return fail(w, "it ends inside the section", x->name);
            section_span s = {x, group, repeat, *at, (long)count, 0};
            if (!add_span(w->out, s))
                return fail(w, "out of memory at", x->name);
            if (count == 1 && x->rows == 1) {
                one[i] = *at;
                has_one[i] = 1;
            }
            *at += (size_t)count * rs;
            continue;
        }
        for (long long r = 0; r < count; r++) {
            size_t before = *at;
            if (!walk(w, x->children, x->child_count, at, x, (long)r, 0))
                return 0;
            if (*at == before)
                return fail(w, "an empty repeat of the section", x->name);
        }
    }
    if (top && *at != w->size)
        return fail(w, "it has bytes after its last section,", list[n - 1].name);
    return 1;
}

int sections_read(const schema_sectioned_part *part, const unsigned char *data, size_t size, section_list *out,
                  char *err, size_t err_size) {
    memset(out, 0, sizeof *out);
    walk_ctx w = {part->part, data, size, out, err, err_size};
    size_t at = 0;
    if (!walk(&w, part->sections, part->section_count, &at, NULL, -1, 1)) {
        sections_free(out);
        return 1;
    }
    return 0;
}

void sections_free(section_list *l) {
    free(l->spans);
    memset(l, 0, sizeof *l);
}

/* Whether span s is the section at path: "name", or "group/name". */
static int span_is(const section_span *s, const char *path) {
    const char *slash = strchr(path, '/');
    if (!slash)
        return !s->group && strcmp(s->section->name, path) == 0;
    return s->group && strlen(s->group->name) == (size_t)(slash - path) &&
           strncmp(s->group->name, path, (size_t)(slash - path)) == 0 && strcmp(s->section->name, slash + 1) == 0;
}

int sections_records(const schema_sectioned_part *part, const section_list *l, const unsigned char *data,
                     const char *path, const schema_record **record, long *count, unsigned char **out) {
    *record = NULL;
    *count = 0;
    *out = NULL;
    /* The section in the schema, so that a section the part leaves out has 0 records. */
    const char *slash = strchr(path, '/');
    const schema_section *list = part->sections;
    int n = part->section_count;
    if (slash) {
        list = NULL;
        for (int i = 0; i < part->section_count; i++)
            if (part->sections[i].kind == SECTION_GROUP && strlen(part->sections[i].name) == (size_t)(slash - path) &&
                strncmp(part->sections[i].name, path, (size_t)(slash - path)) == 0) {
                list = part->sections[i].children;
                n = part->sections[i].child_count;
            }
        if (!list)
            return 1;
    }
    for (int i = 0; i < n; i++)
        if (list[i].kind == SECTION_RECORDS && strcmp(list[i].name, slash ? slash + 1 : path) == 0)
            *record = list[i].record;
    if (!*record)
        return 1;
    size_t total = 0;
    for (int i = 0; i < l->count; i++)
        if (span_is(&l->spans[i], path))
            total += (size_t)l->spans[i].count;
    if (!total)
        return 0;
    size_t rs = (size_t)(*record)->size;
    unsigned char *buf = malloc(total * rs);
    if (!buf)
        return 1;
    size_t at = 0;
    for (int i = 0; i < l->count; i++)
        if (span_is(&l->spans[i], path)) {
            memcpy(buf + at * rs, data + l->spans[i].offset, (size_t)l->spans[i].count * rs);
            at += (size_t)l->spans[i].count;
        }
    *count = (long)total;
    *out = buf;
    return 0;
}
