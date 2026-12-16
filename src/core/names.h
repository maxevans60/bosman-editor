/* Person names in a database (full editor spec slice 5): the first, second and common name of a person, and every
 * write to the name tables. Other slices that write a name (a created person) call names_use, so that the name tables
 * have one writer.
 *
 * A person's names are links to rows of the three name tables (first_name, second_name, common_name). A name row holds
 * the text, its own id (its row), a nation and a count. The game indexes the names of each nation as one run of rows
 * and keeps only the last run of a nation (database_build_nation_name_index 0x539750, the game's name_index.c), so a
 * new row goes in right after the last row of its nation, never at the end of the table: every later row moves up one,
 * and so does every link to it. The count is the weight of the game's random picks of names for a new person (0x539b90,
 * 0x53a0e0); in the 3.9.68 data it is the number of people with the name in 53 to 90 % of the rows (Q683).
 * Copyright (C) 2026 Bosman Editor authors. GPL v3 or later (LICENSE). */
#ifndef BOSMAN_NAMES_H
#define BOSMAN_NAMES_H

#include <stddef.h>

#include "edit.h"
#include "schema.h"

enum { NAMES_FIRST = 0, NAMES_SECOND = 1, NAMES_COMMON = 2, NAMES_KINDS = 3 };

/* The longest name a name row holds: 50 bytes of windows-1252 and the 0 byte (the 51-byte text of the name record). */
#define NAMES_MAX_BYTES 50

/* The highest count the app writes: the highest of the 3.9.68 data. */
#define NAMES_COUNT_MAX 100

/* The name table of each kind, which is also the name of the person's field that links to it. */
extern const char *const NAMES_TABLE[NAMES_KINDS];

/* The kind of a person's field (first_name, second_name or common_name), or -1. */
int names_kind(const char *field);

/* The text a player writes (UTF-8) as the bytes of a name row (windows-1252, at most NAMES_MAX_BYTES, no control
 * character, no space at either end; "" is no name). Returns 0 with the bytes and their 0 byte in out (at least
 * NAMES_MAX_BYTES + 1 bytes), or 1 with a message in err. */
int names_encode(const char *utf8, char *out, size_t out_size, char *err, size_t err_size);

/* The row of the name table of kind for the text (UTF-8) and the nation (a row of the nation table; below 0 or past the
 * nations is no nation), in the database files: the row with the same bytes and nation, else a new row with the count
 * 0 right after the last row of the nation (after the last row of any nation when the nation has none, at the end for
 * no nation). "" gives the first blank row of the table. A new row moves every later row of the table up one, with its
 * id, every link to it in every file, and every later index entry of the same file; the index count grows by one.
 * added gets 1 when the row is new. The count of the row stays: the caller changes it (names_set does). Returns the
 * row, or -1 with a message in err (the files may then hold part of the change: drop them). */
long names_use(const schema *s, edit_db_file *files, int file_count, int kind, const char *utf8, int nation, int *added,
               char *err, size_t err_size);

/* Gives the person (a row of the staff table) the name text (UTF-8) of kind, in the database files. The row of the name
 * comes from names_use. The count of the old row goes down by one (not below 0) and that of the new row up by one (at
 * most NAMES_COUNT_MAX); a blank row keeps its count. note gets a line of what changed (UTF-8, with its line end). Returns 0, or 1
 * with a message in err (drop the files). */
int names_set(const schema *s, edit_db_file *files, int file_count, long staff, int kind, const char *utf8,
              char *note, size_t note_size, char *err, size_t err_size);

/* Adds delta to the count of a row of the name table of kind (not below 0, not above NAMES_COUNT_MAX; a blank row keeps
 * its count). For a created person: one more use of the row names_use gave. Returns 0, or 1 with a message in err. */
int names_count_add(const schema *s, edit_db_file *files, int file_count, int kind, long row, int delta, char *err,
                    size_t err_size);

/* After the changes: the person (a row of staff) has a second name or a common name, which the game shows. Returns 0,
 * or 1 with a message in err. */
int names_check_person(const schema *s, edit_db_file *files, int file_count, long staff, char *err, size_t err_size);

/* The text (UTF-8) of the person's name of kind in the database files, "" for a blank row. Returns 0, or 1 with a
 * message in err. */
int names_text(const schema *s, edit_db_file *files, int file_count, long staff, int kind, char *out, size_t out_size,
               char *err, size_t err_size);

#endif
