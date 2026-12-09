/* The schema file (schema.json) that each game release ships from 0.8.3: the record layouts, the tables, the
 * database index and the save container. The app reads every record through it.
 * Copyright (C) 2026 Bosman Editor authors. GPL v3 or later (LICENSE). */
#ifndef BOSMAN_SCHEMA_H
#define BOSMAN_SCHEMA_H

#include <stddef.h>

/* The schema versions this app reads. A later version means a later app. */
#define SCHEMA_VERSION_KNOWN 1

typedef enum {
    FIELD_S8, FIELD_U8, FIELD_S16, FIELD_U16, FIELD_S32, FIELD_U32, FIELD_S64, FIELD_F32, FIELD_F64,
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

/* One attribute that a save holds relative to an ability (the "ratings" of a table's save section). */
typedef struct {
    const schema_field *field;
    int scaled_when; /* RATING_ALWAYS_FULL, RATING_EQUALS or RATING_BELOW: when the ability is scaled */
    double scaled_value;
} schema_rating_field;

enum { RATING_ALWAYS_FULL = 0, RATING_EQUALS = 1, RATING_BELOW = 2 };

/* x = base + scale (raw_factor raw + a), rating = trunc(clamp((x + square x x) times + add, min, max)), where a is the
 * ability, or the ability times scaled_ability when the field's condition on when_field holds. raw is s8. */
typedef struct {
    const schema_field *ability, *when_field;
    double base, scale, raw_factor, square, times, add, min, max, scaled_ability;
    int field_count;
    schema_rating_field *fields;
} schema_ratings;

/* Rows of a save table that hold old bytes in most fields (the "old_bytes" of a table's save section): a row whose
 * link points into one part of the target table holds values only in the listed fields. */
typedef struct {
    const schema_field *link;
    int target_part; /* the index of the part in the target table's list */
    int field_count;
    const schema_field **fields;
} schema_old_bytes;

typedef struct {
    char *name;
    const schema_record *database_record; /* NULL: not in a database */
    int database_id_count;
    int *database_ids;
    const schema_record *save_record; /* NULL: not in a save */
    int part_count;
    char **parts;
    schema_ratings *save_ratings; /* NULL: the save holds every field as its type says */
    schema_old_bytes *save_old_bytes; /* NULL: every field of every row holds a value */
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
/* The rating rule of a field of a table's save record, or NULL. */
const schema_rating_field *schema_rating_of(const schema_table *t, const schema_field *f);

#endif
