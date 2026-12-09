/* Reads a sectioned save part (save.sectioned_parts of the schema file), such as contract.dat and
 * scout_manager.dat: a row of sections, each one value, a run of records, or a group that repeats.
 * Copyright (C) 2026 Bosman Editor authors. GPL v3 or later (LICENSE). */
#ifndef BOSMAN_SECTIONS_H
#define BOSMAN_SECTIONS_H

#include <stddef.h>

#include "schema.h"

/* One section as the part holds it. A section of a group has one span for each repeat. */
typedef struct {
    const schema_section *section;
    const schema_section *group; /* the group it is in, or NULL */
    long repeat;                 /* the repeat of the group, or -1 */
    size_t offset;               /* where its records or its value start in the part */
    long count;                  /* SECTION_RECORDS: the records; SECTION_VALUE: 1 */
    long long value;             /* SECTION_VALUE: the value */
} section_span;

typedef struct {
    int count, capacity;
    section_span *spans;
} section_list;

/* Reads the sections of part from data (size bytes). Returns 0, or 1 with a message in err when the bytes do not fit
 * the sections. part_name is for the message. */
int sections_read(const schema_sectioned_part *part, const unsigned char *data, size_t size, section_list *out,
                  char *err, size_t err_size);
void sections_free(section_list *l);

/* The records of the section at path ("contracts", or "searches/results" for a section of a group), in part order:
 * the record layout, the count and a new buffer with all of them (NULL when the count is 0). Returns 0, or 1 when the
 * part has no such record section or memory runs out. */
int sections_records(const schema_sectioned_part *part, const section_list *l, const unsigned char *data,
                     const char *path, const schema_record **record, long *count, unsigned char **out);

#endif
