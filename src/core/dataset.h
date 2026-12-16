/* A save or a database as tables of records, read through the schema file.
 * Copyright (C) 2026 Bosman Editor authors. GPL v3 or later (LICENSE). */
#ifndef BOSMAN_DATASET_H
#define BOSMAN_DATASET_H

#include <stddef.h>
#include <stdint.h>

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
    /* A database: where its rows are, one span for each table id of the table that the database holds, in row
     * order. The database editor writes a changed row back through them. */
    int span_count;
    struct dataset_span {
        int table_id;
        char file[256]; /* as index.dat names it */
        long offset;    /* the byte of the first record in the file */
        long first_row, rows;
        long read_rows; /* the rows of the file; rows past them are new (dataset_insert_rows) */
    } *spans;
} dataset_table;

/* A link that the app works out, not a field of the record: a person's contract and loan contract. */
typedef struct {
    int table;          /* the table whose rows have it */
    schema_field field; /* FIELD_LINK, offset -1 */
    int32_t *rows;      /* the target row of each row, -1 for none */
} dataset_virtual_link;

#define DATASET_MAX_VIRTUAL 4

typedef struct {
    const schema *schema;
    int is_save;
    save_file save;
    /* One for each table of the schema, in its order, then one for each record section of a sectioned part of a
     * save, named "<part>/<section>" or "<part>/<group>/<section>" (for example "contract.dat/contracts"). */
    dataset_table *tables;
    int table_count;
    int extra_count;
    schema_table *extra_tables;   /* the tables of the sections */
    schema_record *extra_records; /* the record of each, with the fields the app adds (contract type and more) */
    int virtual_count;
    dataset_virtual_link virtual_links[DATASET_MAX_VIRTUAL];
    /* Why a sectioned part of the save has no tables (its bytes do not fit the schema's sections), or "". */
    char section_note[512];
} dataset;

/* Opens a save. Refuses a save whose parts do not fit the schema. */
int dataset_open_save(dataset *d, const schema *s, const char *path, char *err, size_t err_size);
/* Opens a database folder (the folder that holds index.dat). */
int dataset_open_database(dataset *d, const schema *s, const char *folder, char *err, size_t err_size);
void dataset_close(dataset *d);

/* A database: inserts count blank rows (all bytes 0) at the end of span k of the table, and returns the row of the
 * first. The rows after them move up by count, and the later spans with them. Links to the table are not changed: the
 * caller moves them. Returns -1 when out of memory. */
long dataset_insert_rows(dataset *d, int table, int k, long count);

/* The index of a table, or -1. */
int dataset_find_table(const dataset *d, const char *name);
/* The bytes of one row, or NULL with a message in err. */
const unsigned char *dataset_row(dataset *d, int table, long row, char *err, size_t err_size);
/* Whether the records of a table have a name (a name text, or links to names). */
int dataset_has_names(const dataset *d, int table);
/* Whether a field of a row holds old bytes by the table's old_bytes rule (schema.json), not a value. */
int dataset_field_is_old(dataset *d, int table, const unsigned char *record, const schema_field *f);
/* The virtual link of a table with this name, or NULL. */
const schema_field *dataset_virtual_field(const dataset *d, int table, const char *name);
/* The virtual links of a table: the count, with the first max of them in out. */
int dataset_virtual_fields(const dataset *d, int table, const schema_field **out, int max);
/* The value of a link field of a row: the s32 of the record, or the row of a virtual link. */
int32_t dataset_link(const dataset *d, int table, long row, const unsigned char *record, const schema_field *f);
/* A short name for a row (its name, or the names it links to), in UTF-8. Writes "" when it has none. */
void dataset_label(dataset *d, int table, long row, char *out, size_t out_size);

#endif
