/* Edit mode on the command line: changes to the records of a save, written to a new file with the edited part.
 * Every change goes through the schema file, and a value the game does not accept is refused.
 * Copyright (C) 2026 Bosman Editor authors. GPL v3 or later (LICENSE). */
#ifndef BOSMAN_EDIT_H
#define BOSMAN_EDIT_H

#include <stddef.h>
#include <stdio.h>

#include "schema.h"

/* One change: a field of a row of a table, and the new value as the player writes it. */
typedef struct {
    const char *table; /* a table of the save, as --tables lists it */
    long row;
    const char *field;
    const char *value;
} edit_change;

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

/* Prints the fields that Edit mode changes, with the values the game accepts. */
void edit_list_fields(FILE *out, const schema *s);

/* Encodes data with the save's run-length code (container.h). out must hold 2 * size bytes. Returns the bytes used. */
size_t rle_encode(const unsigned char *data, size_t size, unsigned char *out);

#endif
