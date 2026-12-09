/* A save or a database as tables of records, read through the schema file.
 * Copyright (C) 2026 Bosman Editor authors. GPL v3 or later (LICENSE). */
#ifndef BOSMAN_DATASET_H
#define BOSMAN_DATASET_H

#include <stddef.h>

#include "container.h"
#include "schema.h"

typedef struct {
    const schema_table *table;
    const schema_record *record; /* NULL: the table has no records in this save or database */
    long rows;
    unsigned char *data; /* rows * record->size bytes, once loaded */
    int owns_data;
    int loaded;
    /* A save: the parts of the table that it holds, from the first, and the rows of each. A later game release can
     * add a part at the end of a table's list (or a whole table): a save without it holds the rows of the parts
     * before it. missing_part names the first part the save does not hold, or is NULL. */
    int present_parts;
    long *part_rows;
    const char *missing_part;
} dataset_table;

typedef struct {
    const schema *schema;
    int is_save;
    save_file save;
    dataset_table *tables; /* one for each table of the schema, in its order */
} dataset;

/* Opens a save. Refuses a save whose parts do not fit the schema. */
int dataset_open_save(dataset *d, const schema *s, const char *path, char *err, size_t err_size);
/* Opens a database folder (the folder that holds index.dat). */
int dataset_open_database(dataset *d, const schema *s, const char *folder, char *err, size_t err_size);
void dataset_close(dataset *d);

/* The index of a table, or -1. */
int dataset_find_table(const dataset *d, const char *name);
/* The bytes of one row, or NULL with a message in err. */
const unsigned char *dataset_row(dataset *d, int table, long row, char *err, size_t err_size);
/* Whether the records of a table have a name (a name text, or links to names). */
int dataset_has_names(const dataset *d, int table);
/* Whether a field of a row holds old bytes by the table's old_bytes rule (schema.json), not a value. */
int dataset_field_is_old(dataset *d, int table, const unsigned char *record, const schema_field *f);
/* A short name for a row (its name, or the names it links to), in UTF-8. Writes "" when it has none. */
void dataset_label(dataset *d, int table, long row, char *out, size_t out_size);

#endif
