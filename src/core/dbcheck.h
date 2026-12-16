/* The whole database check and its fix (--check-database, --fix-database): every fault of a database folder that the
 * schema file lets the app see, and a new folder with the index counts and the ids that point to nothing mended.
 * Copyright (C) 2026 Bosman Editor authors. GPL v3 or later (LICENSE). */
#ifndef BOSMAN_DBCHECK_H
#define BOSMAN_DBCHECK_H

#include <stddef.h>
#include <stdio.h>

#include "edit.h"
#include "schema.h"

/* The kinds of fault. The fix mends DBF_INDEX_COUNT, DBF_LINK and DBF_NAME_NATION; the player fixes the others. */
enum {
    DBF_INDEX,        /* an entry of index.dat the app cannot read: a missing file, an unknown table id or format */
    DBF_INDEX_COUNT,  /* an entry lists more records than its file holds, or fewer than none */
    DBF_INDEX_HEADER, /* the index header's reserve nation comps or manager rows are past what the game takes */
    DBF_LINK,         /* a link that points past the rows of its table */
    DBF_ID,           /* the id of a row that other records link to is not its row */
    DBF_NAME_NATION,  /* the nation id of a name row points past the nations */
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
    /* Where the fix writes: the file (an index of the files read) and the byte, or file -1. */
    int file;
    size_t at;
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

/* Checks the database files in memory (as edit_read_db_files gives them; folder only names the database in messages).
 * Returns 0 with every fault in r, or 1 with a message in err. */
int dbcheck_files(const schema *s, edit_db_file *files, int file_count, const char *folder, dbcheck_report *r,
                  char *err, size_t err_size);

/* Whether the report after holds a fault that before does not: more faults of one kind, table and field. Returns 1
 * with the first such fault's words in text, else 0. The check runs on the source and on the files of every write, so
 * that a write adds no fault (the source's own faults stay as they are). Rows are not compared, as a new name row moves
 * the rows after it: a write that mends one fault and adds another of the same group would pass, and a name write
 * mends none. */
int dbcheck_added_fault(const dbcheck_report *before, const dbcheck_report *after, char *text, size_t text_size);

/* The report as text: one line for each note and fault, then a summary. tsv: kind, table, row, field, value, fix ("-"
 * for a fault to fix by hand) and the words, with tabs between them. Returns the text (the caller frees), or NULL when
 * out of memory. The window shows these bytes, so its report is the command line's. */
char *dbcheck_text(const dbcheck_report *r, int tsv);

/* Prints the text of dbcheck_text. Returns 0, or 1 when out of memory (with a message on stderr). */
int dbcheck_print(FILE *out, const dbcheck_report *r, int tsv);

/* The fix: writes the database in_folder with each fault that the fix mends mended to a new folder (out_folder, or
 * "<name> (fixed)" where edit_database puts "<name> (edited)"), with a note of the fixes, bosman_fixed.txt. The
 * database in_folder is never written. The new folder is checked before it takes its name: it must have no fault left
 * that the fix mends. The list of fixes goes to log (each line after "# " when tsv). Returns 0 with the folder in
 * written and the faults of the new folder in left, 2 when there was nothing to fix (no folder; left holds the faults
 * of in_folder), 3 when the folder is written but cannot be checked again (the folder in written, a message in err,
 * left empty), or 1 with a message in err (no folder). */
int dbcheck_fix(const schema *s, const char *in_folder, const char *out_folder, FILE *log, int tsv, char *written,
                size_t written_size, dbcheck_report *left, char *err, size_t err_size);

#endif
