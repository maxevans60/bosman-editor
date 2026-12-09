/* Prints a record field by field.
 * Copyright (C) 2026 Bosman Editor authors. GPL v3 or later (LICENSE). */
#include "dump.h"

#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "text.h"

static void add(char *out, size_t out_size, size_t *n, const char *s) {
    size_t len = strlen(s);
    if (*n + len >= out_size)
        len = out_size - *n - 1;
    memcpy(out + *n, s, len);
    *n += len;
    out[*n] = 0;
}

void field_value(dataset *d, const schema_field *f, const unsigned char *rec, char *out, size_t out_size) {
    const unsigned char *p = rec + f->offset;
    size_t n = 0;
    out[0] = 0;
    if (f->type == FIELD_TEXT) {
        text_to_utf8(p, (size_t)f->size, out, out_size, 1);
        return;
    }
    if (f->type == FIELD_OTHER) {
        for (int i = 0; i < f->size && n + 3 < out_size; i++)
            n += (size_t)snprintf(out + n, out_size - n, "%02x", p[i]);
        return;
    }
    if (f->has_none && f->count == 1 && f->size == 4 && f->type == FIELD_S32) {
        int32_t v = (int32_t)((uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24);
        if (v == f->none_value) {
            snprintf(out, out_size, "none");
            return;
        }
    }
    int width = f->size / f->count; /* a date is 8 bytes, as are s64 and f64 */
    for (int k = 0; k < f->count; k++) {
        const unsigned char *b = p + (size_t)k * (size_t)width;
        char v[64];
        uint32_t u = 0;
        for (int i = width - 1; i >= 0 && width <= 4; i--)
            u = u << 8 | b[i];
        uint64_t u64 = 0;
        for (int i = 7; i >= 0 && width == 8; i--)
            u64 = u64 << 8 | b[i];
        switch (f->type) {
        case FIELD_S8: snprintf(v, sizeof v, "%d", (int)(int8_t)u); break;
        case FIELD_U8: snprintf(v, sizeof v, "%u", (unsigned)u); break;
        case FIELD_S16: snprintf(v, sizeof v, "%d", (int)(int16_t)u); break;
        case FIELD_U16: snprintf(v, sizeof v, "%u", (unsigned)u); break;
        case FIELD_S32: snprintf(v, sizeof v, "%ld", (long)(int32_t)u); break;
        case FIELD_U32: snprintf(v, sizeof v, "%lu", (unsigned long)u); break;
        case FIELD_S64: snprintf(v, sizeof v, "%lld", (long long)(int64_t)u64); break;
        case FIELD_F32: {
            float x;
            memcpy(&x, b, 4);
            snprintf(v, sizeof v, "%.9g", (double)x);
            break;
        }
        case FIELD_F64: {
            double x;
            memcpy(&x, b, 8); /* the schema's byte order is little-endian, as are the app's platforms */
            snprintf(v, sizeof v, "%.17g", x);
            break;
        }
        case FIELD_DATE: date_text(b, v, sizeof v); break;
        case FIELD_LINK: {
            int32_t row = (int32_t)u;
            int target = dataset_find_table(d, f->target);
            long rows = target >= 0 ? d->tables[target].rows : 0;
            /* A target with no records in this save or database (preferences, until the schema describes
             * Preferences.dat): the row cannot be checked, so it prints as it is. */
            int unchecked = target < 0 || !d->tables[target].record;
            if (row == -1)
                snprintf(v, sizeof v, "none");
            else if (row >= 0 && (row < rows || unchecked))
                snprintf(v, sizeof v, "%ld", (long)row);
            else
                snprintf(v, sizeof v, "out:%ld", (long)row);
            break;
        }
        default: v[0] = 0; break;
        }
        if (k)
            add(out, out_size, &n, " ");
        add(out, out_size, &n, v);
    }
}

int dump_row(FILE *out, dataset *d, int table, long row, dump_format format, char *err, size_t err_size) {
    const unsigned char *rec = dataset_row(d, table, row, err, err_size);
    if (!rec)
        return 1;
    const schema_record *r = d->tables[table].record;
    const char *tname = d->tables[table].table->name;
    char value[4096], label[256];
    if (format == DUMP_TSV) {
        fprintf(out, "# %s %ld\n", tname, row);
    } else {
        dataset_label(d, table, row, label, sizeof label);
        fprintf(out, "# %s %ld%s%s\n", tname, row, label[0] ? ": " : "", label);
    }
    for (int i = 0; i < r->field_count; i++) {
        const schema_field *f = &r->fields[i];
        field_value(d, f, rec, value, sizeof value);
        if (dataset_field_is_old(d, table, rec, f))
            snprintf(value, sizeof value, "old"); /* not a value: bytes the game left (old_bytes of schema.json) */
        if (format == DUMP_TSV) {
            fprintf(out, "%s\t%s\n", f->name, value);
            continue;
        }
        if (f->type == FIELD_LINK && f->count == 1) {
            int target = dataset_find_table(d, f->target);
            char *end;
            long v = strtol(value, &end, 10);
            label[0] = 0;
            if (target >= 0 && *end == 0 && value[0])
                dataset_label(d, target, v, label, sizeof label);
            if (*end == 0 && value[0])
                fprintf(out, "  %-22s %-6s %s %s%s%s%s\n", f->name, f->type_name, f->target, value,
                        label[0] ? " (" : "", label, label[0] ? ")" : "");
            else
                fprintf(out, "  %-22s %-6s %s (%s)\n", f->name, f->type_name, value, f->target);
        } else if (f->type == FIELD_TEXT) {
            fprintf(out, "  %-22s %-6s \"%s\"\n", f->name, f->type_name, value);
        } else {
            fprintf(out, "  %-22s %-6s %s\n", f->name, f->type_name, value);
        }
    }
    /* The links the app works out (a person's contract and loan contract). */
    const schema_field *links[DATASET_MAX_VIRTUAL];
    int n = dataset_virtual_fields(d, table, links, DATASET_MAX_VIRTUAL);
    for (int i = 0; i < n && i < DATASET_MAX_VIRTUAL; i++) {
        int32_t v = dataset_link(d, table, row, rec, links[i]);
        if (v < 0)
            snprintf(value, sizeof value, "none");
        else
            snprintf(value, sizeof value, "%ld", (long)v);
        if (format == DUMP_TSV)
            fprintf(out, "%s\t%s\n", links[i]->name, value);
        else
            fprintf(out, "  %-22s %-6s %s %s\n", links[i]->name, "link", links[i]->target, value);
    }
    return 0;
}
