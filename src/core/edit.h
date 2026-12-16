/* Edit mode on the command line: changes to the records of a save, written to a new file with the edited part.
 * Every change goes through the schema file, and a value the game does not accept is refused.
 * Copyright (C) 2026 Bosman Editor authors. GPL v3 or later (LICENSE). */
#ifndef BOSMAN_EDIT_H
#define BOSMAN_EDIT_H

#include <stddef.h>
#include <stdio.h>

#include "dataset.h"
#include "schema.h"

/* One change: a field of a row of a table, and the new value as the player writes it. */
typedef struct {
    const char *table; /* a table of the save, as --tables lists it */
    long row;
    const char *field;
    const char *value;
    /* A database: not 0 when the row is a row that a --create makes, the created-th create (from 1); row is then
     * not read. value_created not 0: the value "new" names the club that create made. */
    int created;
    int value_created;
} edit_change;

/* One --create in a database: a new player, staff member (a non-player) or club, from the blank form (from -1) or a
 * copy of a row (a row of staff for a person, of club for a club). */
enum { EDIT_CREATE_PLAYER = 1, EDIT_CREATE_STAFF = 2, EDIT_CREATE_CLUB = 3 };
typedef struct {
    int kind;
    long from;
} edit_create;

/* One move: a player (a row of the staff table) to a club (a row of the club table). The move takes him out of every
 * squad and first team of a club that holds him, puts him in the first free place of the club's squad, and names the
 * club in his staff record and his contract. A move that would leave him in two squads is refused. */
typedef struct {
    long staff;
    long club;
} edit_move;

/* Applies the moves, then the changes, to the save in_path and writes the result to out_path, a file that must not
 * exist yet. With out_path NULL, the new file is "<name> (edited).sav" in the folder of the save (or "(edited 2)" and
 * on). The save in_path is never written. What each move and change did is printed to log once the file is written.
 * written gets the path of the new file. Returns 0, or 1 with a message for the player in err: then no file is
 * written. */
int edit_save(const schema *s, const char *in_path, const char *out_path, const edit_change *changes, int count,
              const edit_move *moves, int move_count, FILE *log, char *written, size_t written_size, char *err,
              size_t err_size);

/* Applies the changes to the database in the folder in_folder (the folder that holds index.dat) and writes the
 * result, in the database file form, to the new folder out_folder, which must not exist yet. The new folder holds
 * every .dat file of the database and a note of the edits, bosman_edited.txt. With out_folder NULL, it is
 * "<name> (edited)" (or "(edited 2)" and on) beside the database when the database is in a folder of the game's
 * Databases folder, else in the game's Databases folder, where the game lists it as a custom database. The database
 * in_folder is never written. What each change did is printed to log once the folder is written. written gets its
 * path. Returns 0, or 1 with a message for the player in err: then no folder is written. */
int edit_database(const schema *s, const char *in_folder, const char *out_folder, const edit_change *changes,
                  int count, FILE *log, char *written, size_t written_size, char *err, size_t err_size);

/* edit_database with creates: the rows of each create are made first, then the changes, which name a created row by
 * edit_change.created. With check_only, every check runs and no folder is written: notes then gets the lines the
 * write would print (the caller frees). */
int edit_database_create(const schema *s, const char *in_folder, const char *out_folder, const edit_change *changes,
                         int count, const edit_create *creates, int create_count, int check_only, FILE *log,
                         char **notes, char *written, size_t written_size, char *err, size_t err_size);

/* One file of a new database folder: its name and its bytes. */
typedef struct {
    char *name;
    unsigned char *data;
    size_t size;
} edit_db_file;

/* Reads every .dat file of the database folder in (the files index.dat lists, index.dat, and the other .dat files
 * beside them). Other files and folders are not database files and stay out. Returns the files (free them with
 * edit_db_files_free), or NULL with a message in err. */
edit_db_file *edit_read_db_files(const char *in, int *count, char *err, size_t err_size);
void edit_db_files_free(edit_db_file *files, int count);

/* Writes the files as a new database folder, as edit_database does: out_folder, or with out_folder NULL the folder
 * "<name> (<word>)" (or "(<word> 2)" and on) of edit_database, which must not be there yet, nor be in_folder or inside
 * it. The folder is written under a temporary name, each file is read back, then verify (when not NULL) checks the
 * folder, and only then the folder takes its name. written gets its path. Returns 0, or 1 with a message in err: then
 * no folder is written. */
int edit_write_db_folder(const char *in_folder, const char *out_folder, const char *word, const edit_db_file *files,
                         int count, int (*verify)(void *ctx, const char *folder, char *err, size_t err_size),
                         void *ctx, char *written, size_t written_size, char *err, size_t err_size);

/* Prints the fields that Edit mode changes, with the values the game accepts. */
void edit_list_fields(FILE *out, const schema *s);

/* Encodes data with the save's run-length code (container.h). out must hold 2 * size bytes. Returns the bytes used. */
size_t rle_encode(const unsigned char *data, size_t size, unsigned char *out);

/* ---- For the window (src/ui/edit_draw.cpp): the same rules and checks as --set and --move ---- */

enum { EDIT_NUMBER, EDIT_RATING, EDIT_DATE, EDIT_TEXT, EDIT_ROW };

/* A field that Edit mode changes, of one row, with its rule and its value now. */
typedef struct {
    char table[48]; /* as edit_change takes it */
    long row;
    char field[48];
    /* EDIT_NUMBER, EDIT_RATING (the rating the game shows), EDIT_DATE (YYYY-MM-DD), EDIT_TEXT (a person's name in a
     * database, UTF-8, names.h) or EDIT_ROW (a row of the table target, a club's division in a database) */
    int kind;
    long long min, max; /* a number or a rating: the values; a date: the most years after the start; a row: 0 to the
                           last row of target */
    int none;           /* "none" is a value too */
    char target[48];    /* EDIT_ROW: the table of the row */
    char value[160];    /* the value now, as --set takes it; "" for no date and no name */
    char rule[200];     /* the values the game accepts, in words */
    char locked[200];   /* not "": the field cannot change here, and why */
} edit_field;

/* The fields that Edit mode changes for a row of a search of kind (search.h): a player or a staff member (a row of
 * staff, with his player or non-player record and, in a save, his contract; in a database, his three names) or a team
 * (a row of club, with its finance in a save, its division in a database). Returns 0 with the fields in out (the caller frees), or 1 with a message in err. */
int edit_fields(dataset *d, int kind, long row, edit_field **out, int *count, char *err, size_t err_size);

/* Runs every check of edit_save (database 0, in_path a save) or edit_database (database 1, in_path a folder) on the
 * changes and moves, and writes nothing. Returns 0 with the lines the write would print in notes (the caller frees),
 * or 1 with the message the write would give in err. */
int edit_check(const schema *s, const char *in_path, int database, const edit_change *changes, int count,
               const edit_move *moves, int move_count, char **notes, char *err, size_t err_size);

/* The new file (database 0) or folder (database 1) that edit_save or edit_database writes when given no out path, or
 * NULL with a message in err. The caller frees. */
char *edit_default_out(const char *in_path, int database, char *err, size_t err_size);

/* The new database folder "<name> (<word>)" (or "(<word> 2)" and on) that a write of the database in_path makes with no
 * out path: "edited" for an edit, "fixed" for --fix-database. NULL with a message in err. The caller frees. */
char *edit_default_folder(const char *in_path, const char *word, char *err, size_t err_size);

#endif
