/* Scout mode: player, staff and team search, compare and CSV, all through the field names of the schema file.
 * Copyright (C) 2026 Bosman Editor authors. GPL v3 or later (LICENSE). */
#ifndef BOSMAN_SEARCH_H
#define BOSMAN_SEARCH_H

#include <stddef.h>
#include <stdio.h>

#include "dataset.h"

typedef enum { SEARCH_PLAYER, SEARCH_STAFF, SEARCH_TEAM } search_kind;

#define SEARCH_MAX_STEPS 4

/* A column: "row", "name", a field of the searched record or of the record it extends to, or a path of links and a
 * field, such as club.reputation. */
typedef struct {
    char *name;
    int special; /* COLUMN_FIELD, COLUMN_ROW or COLUMN_NAME */
    int steps;   /* links to follow from the searched row */
    const schema_field *links[SEARCH_MAX_STEPS];
    int tables[SEARCH_MAX_STEPS + 1]; /* tables[0] the searched table, tables[k + 1] the target of links[k] */
    const schema_field *field;        /* COLUMN_FIELD: the field of tables[steps] */
    const schema_rating_field *rating;
} search_column;

enum { COLUMN_FIELD = 0, COLUMN_ROW = 1, COLUMN_NAME = 2 };

/* A value. VALUE_NONE: no record, or a link to none. */
typedef struct {
    int kind;
    double number;
    int whole; /* a whole number: printed with no fraction */
    char *text;
} search_value;

enum { VALUE_NONE = 0, VALUE_NUMBER = 1, VALUE_TEXT = 2 };

typedef struct {
    int column;
    int op;
    char *value;
} search_filter;

enum { OP_EQ, OP_NE, OP_LT, OP_LE, OP_GT, OP_GE, OP_HAS };

typedef struct {
    dataset *d;
    search_kind kind;
    int table;                     /* the searched table */
    const schema_field *extension; /* the link to the record that a player or a staff member extends to */
    int extension_table;
} search;

typedef struct {
    int column_count;
    search_column *columns;
    long row_count;   /* the rows kept, at most the limit */
    long found;       /* the rows that match the filters */
    long *rows;       /* the rows of the searched table, in result order */
    long total;       /* the rows of this kind before the filters */
} search_result;

typedef enum { TABLE_TEXT, TABLE_TSV, TABLE_CSV } table_format;

/* The kind with this name (player, staff, team), or -1. */
int search_kind_from_name(const char *name);
const char *search_kind_name(search_kind kind);

/* Prepares a search of kind in d. Returns 0, or 1 with a message in err (a schema with no table for it). */
int search_open(search *s, dataset *d, search_kind kind, char *err, size_t err_size);

/* Whether row of the searched table is one of its kind (a player, a staff member, a team with a name). */
int search_row_is_kind(search *s, long row);

/* Resolves a column name. Returns 0, or 1 with a message in err. */
int search_column_parse(search *s, const char *name, search_column *out, char *err, size_t err_size);
void search_column_free(search_column *c);

/* The columns of a list: names with commas between them, or the presets default, all and hidden. A name that starts
 * with + adds to the default columns. Names of a preset that the schema does not have are left out. */
int search_columns_parse(search *s, const char *list, search_column **out, int *count, char *err, size_t err_size);
/* Every column a kind offers: the fields of the searched record and of its extension. */
int search_columns_all(search *s, search_column **out, int *count, char *err, size_t err_size);
void search_columns_free(search_column *cols, int count);

/* Whether a column holds numbers (a number, a rating, a row or a link to a record with no name). */
int search_column_is_number(search *s, const search_column *c);

/* The value of a column for a row. The caller frees with search_value_free. */
void search_value_get(search *s, const search_column *c, long row, search_value *out);
void search_value_free(search_value *v);
/* The value as the tables print it ("" for none). */
void search_value_text(const search_value *v, char *out, size_t out_size);

/* Splits "column op value": the length of the column, the operator (OP_EQ to OP_HAS) and its length. Returns 0, or 1
 * when the text has no column and operator. */
int search_filter_split(const char *text, size_t *column_len, int *op, size_t *op_len);

/* Parses "column op value" with op one of = != < <= > >= ~. Returns 0, or 1 with a message in err. */
int search_filter_parse(search *s, const char *text, search_column **cols, int *col_count, search_filter *out,
                        char *err, size_t err_size);
void search_filter_free(search_filter *f);

/* Runs a search. Returns 0, 1 out of memory, or 2 for a wrong sort column, with a message in err. sort: column names with commas between them, each with - in front for highest first, or NULL.
 * limit: the most rows to keep, or a negative number for all. */
int search_run(search *s, search_column *cols, int col_count, const search_filter *filters, int filter_count,
               const char *sort, long limit, search_result *out, char *err, size_t err_size);
void search_result_free(search_result *r);

/* Prints a result with the first shown_count columns. */
void search_print(FILE *out, search *s, search_column *cols, int shown_count, const search_result *r,
                  table_format format);
/* 0 when a and b are both rows of the search's kind, else 1 with a message in err. */
int search_compare_check(search *s, long a, long b, char *err, size_t err_size);
/* Prints two rows side by side: column, the two values and the difference of numbers (second less first). */
int search_compare(FILE *out, search *s, search_column *cols, int col_count, long a, long b, table_format format,
                   char *err, size_t err_size);

/* The difference of two numbers of a column (b less a), with + in front of a rise, as a comparison prints it; ""
 * when either is not a number or the column is the row. */
void search_difference(const search_column *c, const search_value *a, const search_value *b, char *out,
                       size_t out_size);

/* 0 when csv is a good name for a CSV export: it ends in .csv and is not the file source (the save). Else 1 with a
 * message in err. */
int search_csv_path_check(const char *csv, const char *source, char *err, size_t err_size);

/* Lowercase, with the accents of windows-1252 letters taken off (é to e, ß to ss), for text matches. */
void search_fold(const char *utf8, char *out, size_t out_size);

/* The rating 1 to 20 that the game shows for a relative attribute byte of a save record (the table's save ratings). */
double rating_value(const schema_ratings *q, const schema_rating_field *rf, const unsigned char *rec);

#endif
