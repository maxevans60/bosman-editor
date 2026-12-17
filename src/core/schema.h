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
    /* Fields the app adds (dataset.c), not the schema: has_none set means none_value is "no value". */
    int has_none;
    long long none_value;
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
    /* The last named record of the table (the schema's named_records, from the game after release 0.8.7): the same
     * bytes as database_record, with names for some of its unknown bytes, links among them. NULL when the schema
     * names none, or when it is not the size of database_record. */
    const schema_record *named_record;
} schema_table;

typedef struct {
    int table_id;
    const schema_table *table;
    const schema_record *record;
    int format_count;
    int *formats;
} schema_table_id;

/* One entry of needed_names: a key id of the game. Its names (hashes: needs_hash) are alternatives: the game finds
 * the record when at least one row of the table has one of them. why: codes of the schema's reasons. */
typedef struct {
    char *key;
    int name_count;
    char (*names)[17];
    int why_count;
    char **why;
} schema_needed;

typedef struct {
    const schema_table *table;
    int count;
    schema_needed *entries;
} schema_needed_table;

/* The needed_names hash of a name (its bytes up to the first 0 byte, at most size): SHA-256 of the bytes with A to Z
 * as a to z, the first 16 lowercase hex digits, into out (17 bytes). */
void schema_needed_hash(const unsigned char *name, size_t size, char out[17]);


/* A section of a sectioned save part (save.sectioned_parts): one value, records, or a group that repeats. */
enum { SECTION_VALUE = 0, SECTION_RECORDS = 1, SECTION_GROUP = 2 };

typedef struct schema_section {
    char *name;
    int kind;
    field_type value_type;       /* SECTION_VALUE: the value; also the type of a count, when has_count */
    int value_size;
    int has_count;               /* a count of value_type comes just before the records or repeats */
    int rows;                    /* a fixed number of records, when not has_count and count_field < 0 */
    int count_section;           /* the earlier section of the group whose one record holds count_field, or -1 */
    const schema_field *count_field;
    int if_section;              /* if_field: the section is there only when this field is at least if_at_least */
    const schema_field *if_field;
    long long if_at_least;
    int optional;                /* the part may end before this section */
    const schema_record *record; /* SECTION_RECORDS */
    int child_count;             /* SECTION_GROUP */
    struct schema_section *children;
} schema_section;

typedef struct {
    char *part;
    int section_count;
    schema_section *sections;
} schema_sectioned_part;

typedef struct {
    int builtin; /* 1 when schema_load_builtin made it */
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
    /* Save parts that are a row of sections. A sectioned part that this app cannot read is left out. */
    int sectioned_count;
    schema_sectioned_part *sectioned;
    /* The parts of the Bosman Edition that the app reads and writes (save.schema_mark, save.edited_part and their
     * layouts in save.own_parts, from game release 0.8.4). NULL names: the schema does not describe the part. */
    char *mark_part;
    schema_record mark_record;
    const schema_field *mark_field; /* the schema version in the mark */
    char *edited_part;
    schema_record edited_record;
    /* needed_names (game slice G8): the names the game finds records by. has_needed 0: the schema has none (a game
     * before G8), so the app cannot know them; needed_bad not 0: it has them but the app cannot read them. */
    int has_needed, needed_bad;
    int needed_table_count;
    schema_needed_table *needed_tables;
    int reason_count;
    char **reason_codes, **reason_texts;
} schema;

/* Whether delete and create may run with this schema. They need the game release BOSMAN_ROWS_GAME_RELEASE or later:
 * an older game can stop its load with an error box on a database with a deleted club it needs by name, and can keep
 * old club names in its language files when rows are both added and deleted. That game is the first whose schema
 * has needed_names, so a schema without them is of an older game. Returns 1, or 0 with a plain refusal in err that
 * starts with action ("Delete", "Create"). */
int schema_rows_ok(const schema *s, const char *action, char *err, size_t err_size);

/* The text of a reason code of needed_names, or NULL. */
const char *schema_needed_reason(const schema *s, const char *code);

/* Result of schema_load. */
enum { SCHEMA_OK = 0, SCHEMA_MISSING = 1, SCHEMA_NEWER = 2, SCHEMA_BAD = 3 };

/* Reads the schema of path: a schema.json, a game folder that holds one, the game's Mac app (Contents/Resources/game),
 * the game's Windows install folder (game), or the game's Linux AppImage (usr/share/game, read out of it). On an
 * error, err gets a message for the player. */
int schema_load(const char *path, schema *out, char *err, size_t err_size);
/* Reads the schema built into the app: the schema.json of game release BOSMAN_BUILTIN_GAME_RELEASE, byte for byte.
 * For a player whose game the app cannot find. A game's own schema.json always comes first. */
int schema_load_builtin(schema *out, char *err, size_t err_size);
/* The bytes of the schema of path, as schema_load finds them, or NULL with a message in err and a SCHEMA_ code in code.
 * where gets the file that was read. The caller frees. */
unsigned char *schema_read_game(const char *path, size_t *size, char *where, size_t where_size, char *err,
                                size_t err_size, int *code);
/* 1 when path is a game (or schema file) whose schema.json can be read. */
int schema_game_has(const char *path);
void schema_free(schema *s);

const schema_table *schema_find_table(const schema *s, const char *name);
const schema_record *schema_find_record(const schema *s, const char *name);
const schema_field *schema_find_field(const schema_record *r, const char *name);
const schema_table_id *schema_find_table_id(const schema *s, int table_id);
/* The sectioned part of this name (case ignored), or NULL. */
const schema_sectioned_part *schema_find_sectioned(const schema *s, const char *part);
/* The rating rule of a field of a table's save record, or NULL. */
const schema_rating_field *schema_rating_of(const schema_table *t, const schema_field *f);

#endif
