/* The schema file (schema.json) that each game release ships from 0.8.3: the record layouts, the tables, the
 * database index and the save container. The app reads every record through it.
 * Copyright (C) 2026 Bosman Editor authors. GPL v3 or later (LICENSE). */
#ifndef BOSMAN_SCHEMA_H
#define BOSMAN_SCHEMA_H

#include <stddef.h>

/* The schema versions this app reads. A later version means a later app. */
#define SCHEMA_VERSION_KNOWN 1

typedef enum {
    FIELD_S8, FIELD_U8, FIELD_S16, FIELD_U16, FIELD_S32, FIELD_U32, FIELD_F64,
    FIELD_TEXT, FIELD_DATE, FIELD_LINK,
    FIELD_OTHER /* a type this app does not know: shown as bytes */
} field_type;

typedef struct {
    char *name;
    char *type_name;
    field_type type;
    int offset, size, count;
    char *target; /* FIELD_LINK: the table it points to */
} schema_field;

typedef struct {
    char *name;
    int size;
    int field_count;
    schema_field *fields;
} schema_record;

typedef struct {
    char *name;
    const schema_record *database_record; /* NULL: not in a database */
    int database_id_count;
    int *database_ids;
    const schema_record *save_record; /* NULL: not in a save */
    int part_count;
    char **parts;
} schema_table;

typedef struct {
    int table_id;
    const schema_table *table;
    const schema_record *record;
    int format_count;
    int *formats;
} schema_table_id;

typedef struct {
    int version;
    char *editor_version; /* optional key: the first app version that reads this schema version */
    int record_count;
    schema_record *records;
    int table_count;
    schema_table *tables;
    /* The database. */
    char *index_file;
    schema_record index_header;
    schema_record index_entry;
    int index_entries;
    int table_id_count;
    schema_table_id *table_ids;
    /* The save container. */
    int save_header_size;
    schema_record save_header;
    int entries_offset;
    int max_entries;
    schema_record save_entry;
    int stored_count, compressed_count;
    int stored_versions[8], compressed_versions[8];
} schema;

/* Result of schema_load. */
enum { SCHEMA_OK = 0, SCHEMA_MISSING = 1, SCHEMA_NEWER = 2, SCHEMA_BAD = 3 };

/* Reads path, a schema.json or a game folder that holds one. On an error, err gets a message for the player. */
int schema_load(const char *path, schema *out, char *err, size_t err_size);
void schema_free(schema *s);

const schema_table *schema_find_table(const schema *s, const char *name);
const schema_record *schema_find_record(const schema *s, const char *name);
const schema_field *schema_find_field(const schema_record *r, const char *name);
const schema_table_id *schema_find_table_id(const schema *s, int table_id);

#endif
