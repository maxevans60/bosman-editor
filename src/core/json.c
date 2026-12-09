/* A small JSON reader for the schema file (RFC 8259).
 * Copyright (C) 2026 Bosman Editor authors. GPL v3 or later (LICENSE). */
#include "json.h"

#include <limits.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MAX_DEPTH 64

typedef struct {
    const char *p, *end, *start;
    char *err;
    size_t err_size;
    int failed;
} parser;

static int line_of(const parser *ps) {
    int line = 1;
    for (const char *c = ps->start; c < ps->p && c < ps->end; c++)
        line += *c == '\n';
    return line;
}

static void fail(parser *ps, const char *what) {
    if (!ps->failed && ps->err_size)
        snprintf(ps->err, ps->err_size, "line %d: %s", line_of(ps), what);
    ps->failed = 1;
}

static void skip_space(parser *ps) {
    while (ps->p < ps->end && (*ps->p == ' ' || *ps->p == '\t' || *ps->p == '\n' || *ps->p == '\r'))
        ps->p++;
}

static void free_inner(json_value *v) {
    if (!v)
        return;
    free(v->string);
    for (size_t i = 0; i < v->count; i++) {
        free_inner(&v->items[i]);
        if (v->keys)
            free(v->keys[i]);
    }
    free(v->items);
    free(v->keys);
    memset(v, 0, sizeof *v);
}

static void put_utf8(char *out, size_t *n, unsigned long c) {
    if (c < 0x80) {
        out[(*n)++] = (char)c;
    } else if (c < 0x800) {
        out[(*n)++] = (char)(0xC0 | (c >> 6));
        out[(*n)++] = (char)(0x80 | (c & 0x3F));
    } else if (c < 0x10000) {
        out[(*n)++] = (char)(0xE0 | (c >> 12));
        out[(*n)++] = (char)(0x80 | ((c >> 6) & 0x3F));
        out[(*n)++] = (char)(0x80 | (c & 0x3F));
    } else {
        out[(*n)++] = (char)(0xF0 | (c >> 18));
        out[(*n)++] = (char)(0x80 | ((c >> 12) & 0x3F));
        out[(*n)++] = (char)(0x80 | ((c >> 6) & 0x3F));
        out[(*n)++] = (char)(0x80 | (c & 0x3F));
    }
}

static int hex4(parser *ps, unsigned long *out) {
    unsigned long v = 0;
    if (ps->end - ps->p < 4) {
        fail(ps, "a \\u escape ends early");
        return 0;
    }
    for (int i = 0; i < 4; i++) {
        char c = *ps->p++;
        v <<= 4;
        if (c >= '0' && c <= '9') v |= (unsigned long)(c - '0');
        else if (c >= 'a' && c <= 'f') v |= (unsigned long)(c - 'a' + 10);
        else if (c >= 'A' && c <= 'F') v |= (unsigned long)(c - 'A' + 10);
        else {
            fail(ps, "a \\u escape with a byte that is not hex");
            return 0;
        }
    }
    *out = v;
    return 1;
}

/* The string at ps->p (after its opening quote). Each escape gives at most 4 bytes, from at least 2 input bytes. */
static char *parse_string(parser *ps) {
    const char *from = ps->p;
    size_t cap = 1;
    while (ps->p < ps->end && *ps->p != '"') {
        if (*ps->p == '\\' && ps->p + 1 < ps->end)
            ps->p++;
        ps->p++;
    }
    if (ps->p >= ps->end) {
        fail(ps, "a string with no closing quote");
        return NULL;
    }
    cap += (size_t)(ps->p - from) * 2;
    char *out = malloc(cap);
    if (!out) {
        fail(ps, "out of memory");
        return NULL;
    }
    size_t n = 0;
    ps->p = from;
    while (*ps->p != '"') {
        unsigned char c = (unsigned char)*ps->p++;
        if (c < 0x20) {
            fail(ps, "a control byte in a string");
            free(out);
            return NULL;
        }
        if (c != '\\') {
            out[n++] = (char)c;
            continue;
        }
        char e = *ps->p++;
        switch (e) {
        case '"': out[n++] = '"'; break;
        case '\\': out[n++] = '\\'; break;
        case '/': out[n++] = '/'; break;
        case 'b': out[n++] = '\b'; break;
        case 'f': out[n++] = '\f'; break;
        case 'n': out[n++] = '\n'; break;
        case 'r': out[n++] = '\r'; break;
        case 't': out[n++] = '\t'; break;
        case 'u': {
            unsigned long c1, c2;
            if (!hex4(ps, &c1)) {
                free(out);
                return NULL;
            }
            if (c1 >= 0xD800 && c1 < 0xDC00 && ps->end - ps->p >= 6 && ps->p[0] == '\\' && ps->p[1] == 'u') {
                ps->p += 2;
                if (!hex4(ps, &c2)) {
                    free(out);
                    return NULL;
                }
                if (c2 >= 0xDC00 && c2 < 0xE000)
                    c1 = 0x10000 + ((c1 - 0xD800) << 10) + (c2 - 0xDC00);
                else
                    c1 = 0xFFFD;
            } else if (c1 >= 0xD800 && c1 < 0xE000) {
                c1 = 0xFFFD;
            }
            put_utf8(out, &n, c1);
            break;
        }
        default:
            fail(ps, "an unknown escape in a string");
            free(out);
            return NULL;
        }
    }
    ps->p++;
    out[n] = 0;
    return out;
}

static int parse_value(parser *ps, json_value *v, int depth);

static int push(parser *ps, json_value *v, size_t *cap, char *key) {
    if (v->count == *cap) {
        size_t next = *cap ? *cap * 2 : 8;
        json_value *items = realloc(v->items, next * sizeof *items);
        if (!items) {
            fail(ps, "out of memory");
            return 0;
        }
        v->items = items;
        if (v->kind == JSON_OBJECT) {
            char **keys = realloc(v->keys, next * sizeof *keys);
            if (!keys) {
                fail(ps, "out of memory");
                return 0;
            }
            v->keys = keys;
        }
        *cap = next;
    }
    memset(&v->items[v->count], 0, sizeof v->items[0]);
    if (v->kind == JSON_OBJECT)
        v->keys[v->count] = key;
    v->count++;
    return 1;
}

static int parse_container(parser *ps, json_value *v, int depth) {
    char close = v->kind == JSON_OBJECT ? '}' : ']';
    size_t cap = 0;
    skip_space(ps);
    if (ps->p < ps->end && *ps->p == close) {
        ps->p++;
        return 1;
    }
    for (;;) {
        char *key = NULL;
        skip_space(ps);
        if (v->kind == JSON_OBJECT) {
            if (ps->p >= ps->end || *ps->p != '"') {
                fail(ps, "an object key that is not a string");
                return 0;
            }
            ps->p++;
            key = parse_string(ps);
            if (!key)
                return 0;
            skip_space(ps);
            if (ps->p >= ps->end || *ps->p != ':') {
                free(key);
                fail(ps, "no ':' after an object key");
                return 0;
            }
            ps->p++;
        }
        if (!push(ps, v, &cap, key)) {
            free(key);
            return 0;
        }
        if (!parse_value(ps, &v->items[v->count - 1], depth + 1))
            return 0;
        skip_space(ps);
        if (ps->p < ps->end && *ps->p == ',') {
            ps->p++;
            continue;
        }
        if (ps->p < ps->end && *ps->p == close) {
            ps->p++;
            return 1;
        }
        fail(ps, v->kind == JSON_OBJECT ? "no ',' or '}' in an object" : "no ',' or ']' in an array");
        return 0;
    }
}

static int parse_number(parser *ps, json_value *v) {
    const char *s = ps->p;
    if (ps->p < ps->end && *ps->p == '-')
        ps->p++;
    if (ps->p >= ps->end || *ps->p < '0' || *ps->p > '9') {
        fail(ps, "a value that is not JSON");
        return 0;
    }
    while (ps->p < ps->end && ((*ps->p >= '0' && *ps->p <= '9') || *ps->p == '.' || *ps->p == 'e' ||
                               *ps->p == 'E' || *ps->p == '+' || *ps->p == '-'))
        ps->p++;
    char buf[64];
    size_t n = (size_t)(ps->p - s);
    if (n >= sizeof buf) {
        fail(ps, "a number that is too long");
        return 0;
    }
    memcpy(buf, s, n);
    buf[n] = 0;
    char *end;
    v->number = strtod(buf, &end);
    if (*end) {
        fail(ps, "a number that is not JSON");
        return 0;
    }
    v->kind = JSON_NUMBER;
    return 1;
}

static int word(parser *ps, const char *w) {
    size_t n = strlen(w);
    if ((size_t)(ps->end - ps->p) >= n && memcmp(ps->p, w, n) == 0) {
        ps->p += n;
        return 1;
    }
    return 0;
}

static int parse_value(parser *ps, json_value *v, int depth) {
    if (depth > MAX_DEPTH) {
        fail(ps, "values nested too deep");
        return 0;
    }
    skip_space(ps);
    if (ps->p >= ps->end) {
        fail(ps, "the file ends early");
        return 0;
    }
    switch (*ps->p) {
    case '{':
        ps->p++;
        v->kind = JSON_OBJECT;
        return parse_container(ps, v, depth);
    case '[':
        ps->p++;
        v->kind = JSON_ARRAY;
        return parse_container(ps, v, depth);
    case '"':
        ps->p++;
        v->kind = JSON_STRING;
        v->string = parse_string(ps);
        return v->string != NULL;
    default:
        if (word(ps, "true")) {
            v->kind = JSON_BOOL;
            v->number = 1;
            return 1;
        }
        if (word(ps, "false")) {
            v->kind = JSON_BOOL;
            return 1;
        }
        if (word(ps, "null")) {
            v->kind = JSON_NULL;
            return 1;
        }
        return parse_number(ps, v);
    }
}

json_value *json_parse(const char *text, size_t length, char *err, size_t err_size) {
    parser ps = {text, text + length, text, err, err_size, 0};
    json_value *v = calloc(1, sizeof *v);
    if (!v) {
        if (err_size)
            snprintf(err, err_size, "out of memory");
        return NULL;
    }
    if (length >= 3 && memcmp(text, "\xEF\xBB\xBF", 3) == 0)
        ps.p += 3;
    if (parse_value(&ps, v, 0)) {
        skip_space(&ps);
        if (ps.p != ps.end)
            fail(&ps, "bytes after the end of the JSON value");
    }
    if (ps.failed) {
        json_free(v);
        return NULL;
    }
    return v;
}

void json_free(json_value *value) {
    if (!value)
        return;
    free_inner(value);
    free(value);
}

const json_value *json_get(const json_value *object, const char *key) {
    if (!object || object->kind != JSON_OBJECT)
        return NULL;
    for (size_t i = object->count; i-- > 0;) /* the last of two equal keys, as Python's json does */
        if (strcmp(object->keys[i], key) == 0)
            return &object->items[i];
    return NULL;
}

const char *json_string(const json_value *value) {
    return value && value->kind == JSON_STRING ? value->string : NULL;
}

int json_int(const json_value *value, int *out) {
    if (!value || value->kind != JSON_NUMBER)
        return 0;
    double d = value->number;
    if (d != floor(d) || d < INT_MIN || d > INT_MAX)
        return 0;
    *out = (int)d;
    return 1;
}
