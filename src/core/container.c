/* Reads the save container. Every offset and size in a save is checked before use.
 * Copyright (C) 2026 Bosman Editor authors. GPL v3 or later (LICENSE). */
#include "container.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "files.h"
#include "version.h"

static const char MERGED_MARK[8] = {'B', 'E', 'P', 'A', 'R', 'T', 'S', '1'};
#define MERGED_SUFFIX ".parts"

static uint32_t u32_at(const unsigned char *p) {
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

static int lower(int c) {
    return c >= 'A' && c <= 'Z' ? c + 32 : c;
}

static int same_name(const char *a, const char *b) {
    while (*a && lower((unsigned char)*a) == lower((unsigned char)*b)) {
        a++;
        b++;
    }
    return *a == *b;
}

static int ends_with(const char *s, const char *suffix) {
    size_t n = strlen(s), m = strlen(suffix);
    return n >= m && same_name(s + n - m, suffix);
}

size_t rle_decode(const unsigned char *in, size_t in_size, unsigned char *out, size_t size) {
    size_t i = 0, n = 0;
    while (n < size && i < in_size) {
        unsigned char b = in[i++];
        if (b < 0x81) {
            out[n++] = b;
            continue;
        }
        if (i >= in_size)
            return 0;
        size_t run = (size_t)(b - 0x80);
        if (run > size - n)
            run = size - n;
        memset(out + n, in[i++], run);
        n += run;
    }
    return n == size ? i : 0;
}

size_t rle_length(const unsigned char *in, size_t in_size, size_t limit) {
    size_t i = 0, n = 0;
    while (n < limit && i < in_size) {
        unsigned char b = in[i++];
        if (b < 0x81) {
            n++;
        } else {
            if (i >= in_size)
                break;
            i++;
            n += (size_t)(b - 0x80);
        }
    }
    return n;
}

static int listed(const int *versions, int count, int v) {
    for (int i = 0; i < count; i++)
        if (versions[i] == v)
            return 1;
    return 0;
}

static int cmp_offset(const void *a, const void *b) {
    const save_part *x = *(const save_part *const *)a, *y = *(const save_part *const *)b;
    return x->offset < y->offset ? -1 : x->offset > y->offset;
}

/* Adds the files of merged part m as parts of their own. */
static int split_merged(save_file *f, int m, char *err, size_t err_size) {
    if (!save_read(f, m, err, err_size))
        return 0;
    const unsigned char *d = f->parts[m].data;
    size_t size = f->parts[m].size, at = 12;
    const char *name = f->parts[m].name;
    if (size < 12 || memcmp(d, MERGED_MARK, 8) != 0) {
        snprintf(err, err_size, "The part %s of this save is broken: it has no BEPARTS1 mark.", name);
        return 0;
    }
    uint32_t count = u32_at(d + 8);
    if (count > (size - 12) / 8) {
        snprintf(err, err_size, "The part %s of this save is broken: it lists more files than it holds.", name);
        return 0;
    }
    save_part *grown = realloc(f->parts, (size_t)(f->part_count + (int)count) * sizeof *grown);
    if (!grown) {
        snprintf(err, err_size, "Out of memory.");
        return 0;
    }
    f->parts = grown;
    for (uint32_t k = 0; k < count; k++) {
        if (size - at < 4) goto broken;
        uint32_t n = u32_at(d + at);
        at += 4;
        if (n > size - at || size - at - n < 4) goto broken;
        const unsigned char *fname = d + at;
        at += n;
        uint32_t fsize = u32_at(d + at);
        at += 4;
        if (fsize > size - at) goto broken;
        save_part *p = &f->parts[f->part_count];
        memset(p, 0, sizeof *p);
        p->name = malloc(n + 1);
        if (!p->name) {
            snprintf(err, err_size, "Out of memory.");
            return 0;
        }
        memcpy(p->name, fname, n);
        p->name[n] = 0;
        p->size = fsize;
        p->data = (unsigned char *)d + at;
        p->merged_in = m;
        f->part_count++;
        at += fsize;
    }
    if (at != size)
        goto broken;
    return 1;
broken:
    snprintf(err, err_size, "The part %s of this save is broken: its files do not fill it exactly.", name);
    return 0;
}

int save_open(const char *path, const schema *s, save_file *out, char *err, size_t err_size) {
    memset(out, 0, sizeof *out);
    char why[256];
    out->blob = read_file(path, &out->blob_size, why, sizeof why);
    if (!out->blob) {
        snprintf(err, err_size, "The save %s cannot be read: %s.", path, why);
        return 1;
    }
    const schema_field *fv = schema_find_field(&s->save_header, "version");
    const schema_field *fn = schema_find_field(&s->save_header, "part_count");
    const schema_field *eo = schema_find_field(&s->save_entry, "offset");
    const schema_field *es = schema_find_field(&s->save_entry, "size");
    const schema_field *en = schema_find_field(&s->save_entry, "name");
    if (out->blob_size < (size_t)fv->offset + 4) {
        snprintf(err, err_size, "%s is not a saved game: it is too short.", path);
        goto fail;
    }
    out->version = (int32_t)u32_at(out->blob + fv->offset);
    int stored = listed(s->stored_versions, s->stored_count, out->version);
    out->compressed = listed(s->compressed_versions, s->compressed_count, out->version);
    if (!stored && !out->compressed) {
        if (out->version >= 1 && out->version < 64) {
            char known[128] = "";
            for (int i = 0; i < s->stored_count + s->compressed_count; i++) {
                int v = i < s->stored_count ? s->stored_versions[i] : s->compressed_versions[i - s->stored_count];
                size_t used = strlen(known);
                snprintf(known + used, sizeof known - used, "%s%d", used ? ", " : "", v);
            }
            snprintf(err, err_size,
                     "This save has container version %d. The schema file lists container versions %s. Open the "
                     "save with the schema.json of the game release that wrote it. If that schema file is newer "
                     "than this app reads, get a later Bosman Editor from %s",
                     out->version, known, BOSMAN_RELEASES_URL);
        } else {
            snprintf(err, err_size, "%s is not a saved game: its first bytes are not a save version.", path);
        }
        goto fail;
    }
    if (out->blob_size < (size_t)s->save_header_size) {
        snprintf(err, err_size, "%s is not a saved game: it is shorter than the save header.", path);
        goto fail;
    }
    int count = (int32_t)u32_at(out->blob + fn->offset);
    if (count < 0 || count > s->max_entries) {
        snprintf(err, err_size, "%s is not a saved game: it lists %d parts.", path, count);
        goto fail;
    }
    out->parts = calloc(count ? (size_t)count : 1, sizeof *out->parts);
    save_part **order = calloc(count ? (size_t)count : 1, sizeof *order);
    if (!out->parts || !order) {
        free(order);
        snprintf(err, err_size, "Out of memory.");
        goto fail;
    }
    for (int k = 0; k < count; k++) {
        const unsigned char *e = out->blob + s->entries_offset + (size_t)k * s->save_entry.size;
        save_part *p = &out->parts[k];
        p->offset = u32_at(e + eo->offset);
        p->size = u32_at(e + es->offset);
        p->merged_in = -1;
        p->name = calloc((size_t)en->size + 1, 1);
        if (!p->name) {
            free(order);
            snprintf(err, err_size, "Out of memory.");
            goto fail;
        }
        memcpy(p->name, e + en->offset, (size_t)en->size);
        out->part_count = k + 1;
        if (p->offset < (uint32_t)s->save_header_size || p->offset > out->blob_size) {
            snprintf(err, err_size, "The save %s is broken: the part %s starts %s.", path, p->name,
                     p->offset > out->blob_size ? "past the end of the file" : "inside the header");
            free(order);
            goto fail;
        }
        order[k] = p;
    }
    out->header_parts = count;
    qsort(order, (size_t)count, sizeof *order, cmp_offset);
    for (int k = 0; k < count; k++) {
        size_t end = k + 1 < count ? order[k + 1]->offset : out->blob_size;
        order[k]->raw_length = end - order[k]->offset;
    }
    free(order);
    /* Each part must hold its size, so a size field cannot claim more rows or memory than the file gives. */
    for (int k = 0; k < count; k++) {
        save_part *p = &out->parts[k];
        size_t made = out->compressed ? rle_length(out->blob + p->offset, p->raw_length, p->size) : p->raw_length;
        if (made < p->size) {
            snprintf(err, err_size, "The part %s of this save ends early: %zu of %u bytes.", p->name, made,
                     (unsigned)p->size);
            goto fail;
        }
    }
    for (int k = 0; k < count; k++)
        if (ends_with(out->parts[k].name, MERGED_SUFFIX) && !split_merged(out, k, err, err_size))
            goto fail;
    return 0;
fail:
    save_close(out);
    return 1;
}

void save_close(save_file *f) {
    for (int k = 0; k < f->part_count; k++) {
        free(f->parts[k].name);
        if (f->parts[k].owns_data)
            free(f->parts[k].data);
    }
    free(f->parts);
    free(f->blob);
    memset(f, 0, sizeof *f);
}

int save_find(const save_file *f, const char *name) {
    for (int k = 0; k < f->part_count; k++)
        if (same_name(f->parts[k].name, name))
            return k;
    return -1;
}

const unsigned char *save_read(save_file *f, int index, char *err, size_t err_size) {
    save_part *p = &f->parts[index];
    if (p->data)
        return p->data;
    const unsigned char *raw = f->blob + p->offset;
    if (!f->compressed) {
        if (p->size > p->raw_length) {
            snprintf(err, err_size, "The part %s of this save ends early: %zu of %u bytes.", p->name, p->raw_length,
                     (unsigned)p->size);
            return NULL;
        }
        p->data = (unsigned char *)raw;
        return p->data;
    }
    /* save_open checked that the code holds size bytes. */
    unsigned char *data = malloc(p->size ? p->size : 1);
    if (!data) {
        snprintf(err, err_size, "Out of memory for the part %s (%u bytes).", p->name, (unsigned)p->size);
        return NULL;
    }
    if (p->size && rle_decode(raw, p->raw_length, data, p->size) == 0) {
        free(data);
        snprintf(err, err_size, "The part %s of this save ends early: its code ends before %u bytes.", p->name,
                 (unsigned)p->size);
        return NULL;
    }
    p->data = data;
    p->owns_data = 1;
    return data;
}
