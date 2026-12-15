/* The whole database check and its fix (--check-database, --fix-database): every fault of a database folder that the
 * schema file lets the app see, and a new folder with the index counts and the ids that point to nothing mended.
 * Copyright (C) 2026 Bosman Editor authors. GPL v3 or later (LICENSE). */
#ifndef BOSMAN_DBCHECK_H
#define BOSMAN_DBCHECK_H

#include <stddef.h>
#include <stdio.h>

#include "schema.h"

/* The kinds of fault. The fix mends DBF_INDEX_COUNT, DBF_LINK and DBF_NAME_NATION; the player fixes the others. */
enum {
    DBF_INDEX,        /* an entry of index.dat the app cannot read: a missing file, an unknown table id or format */
    DBF_INDEX_COUNT,  /* an entry lists more records than its file holds, or fewer than none */
    DBF_INDEX_HEADER, /* the index header's reserve nation comps or manager rows are past what the game takes */
    DBF_LINK,         /* a link that points past the rows of its table */
    DBF_ID,           /* the id of a row that other records link to is not its row */
    DBF_NAME_NATION,  /* the nation id of a name row points past the nations */
    DBF_NAME_COUNT,   /* a name row that a person uses has the count 0 */
    DBF_KINDS
};

typedef struct {
    int kind;
    char table[64]; /* the table, or the index file for the DBF_INDEX kinds */
    long row;       /* the row of the table, the entry of the index file, or -1 for the index header */
    char field[64]; /* the field, with [k] for item k of a field of more than one item */
    long long value;
    int fixable;
    long long fix;  /* the value the fix writes */
    char text[400]; /* what is wrong, for the player */
    /* Where the fix writes: the file (an index of the files read), the byte, and a second field that the game's load
     * clears with this one (the schema's link note), or file -1. */
    int file, clear_file;
    size_t at, clear_at;
    char clear_what[96];
} dbcheck_fault;

typedef struct {
    dbcheck_fault *faults;
    int count, cap;
    int fixable;
    char **notes; /* what the check read in another way, or could not check */
    int note_count;
} dbcheck_report;

/* Checks the database in folder (the folder that holds index.dat). Returns 0 with every fault in r (free it with
 * dbcheck_report_free), or 1 with a message in err when the folder cannot be checked at all. */
int dbcheck_database(const schema *s, const char *folder, dbcheck_report *r, char *err, size_t err_size);
void dbcheck_report_free(dbcheck_report *r);

/* Prints the report: one line for each fault and note, then a summary. tsv: kind, table, row, field, value, fix ("-"
 * for a fault to fix by hand) and the words, with tabs between them. */
void dbcheck_print(FILE *out, const dbcheck_report *r, int tsv);

/* The fix: writes the database in_folder with each fault that the fix mends mended to a new folder (out_folder, or
 * "<name> (fixed)" where edit_database puts "<name> (edited)"), with a note of the fixes, bosman_fixed.txt. The
 * database in_folder is never written. The new folder is checked before it takes its name: it must have no fault left
 * that the fix mends. Returns 0 with the folder in written and the faults of the new folder in left, 2 when there was
 * nothing to fix (no folder; left holds the faults of in_folder), or 1 with a message in err (no folder). */
int dbcheck_fix(const schema *s, const char *in_folder, const char *out_folder, FILE *log, char *written,
                size_t written_size, dbcheck_report *left, char *err, size_t err_size);

#endif
