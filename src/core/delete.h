/* The delete of people and clubs in a database (--delete staff|club <row>, full editor spec slice 3, Q671). A delete
 * is a real delete: the row goes, every row after it moves up one, and every link to the table moves with it.
 * Copyright (C) 2026 Bosman Editor authors. GPL v3 or later (LICENSE). */
#ifndef BOSMAN_DELETE_H
#define BOSMAN_DELETE_H

#include <stddef.h>
#include <stdio.h>

#include "schema.h"

enum { DELETE_STAFF = 1, DELETE_CLUB = 2 };

/* One --delete: a person (a row of the staff table, a player or a non-player) or a club (a row of the club table). */
typedef struct {
    int kind;
    long row;
} delete_request;

/* Deletes the rows in the database folder in_folder and writes the result as a new folder (out_folder, or "<name>
 * (edited)" as edit_database places it). The database itself never changes. Rows are those of in_folder: the order of
 * the deletes does not matter, and a row given twice is deleted once.
 *  - a person goes with his player row, his non-player row and each staff_history row of his. Each of his names (first,
 *    second, common) loses one from its count, not below 0; a blank name keeps its count (Q683). The name rows stay.
 *  - a club goes alone: the people at the club become people with no club, as the game's load does for a club with no
 *    nation (database_staff_pass 0x52d20a), and each history row keeps its year with no club.
 *  - each link to a deleted row (every field of type link, and each s32 field named <table>_id, read through the named
 *    record of a table when the schema has one) becomes -1, which the game's load reads as no record. A link to a
 *    later row goes down by the deleted rows before it. A link below 0 or past its table stays as it is.
 *  - the own id of each row that moves, when it was its row, becomes its new row.
 *  - index.dat: the count of each entry goes down by its deleted rows, and each later entry of the same file moves up by
 *    the bytes taken out. Bytes after the listed records stay.
 * Refused: a row that is not there, a national team (the game keeps them at the end of the club table, one for each
 * nation), a manager row of the index header, a player or non-player row that another person also uses, and a
 * database with a table the schema does not describe or an entry past its file. The whole database check runs on the
 * database and on the result, and the write is refused when the result has a fault the database did not have.
 * With check_only, every check runs, notes gets the lines the write would print (the caller frees) and nothing is
 * written. Returns 0 (written gets the new folder), or 1 with a message in err: then nothing is written. */
int delete_database(const schema *s, const char *in_folder, const char *out_folder, const delete_request *dels,
                    int count, int check_only, FILE *log, char **notes, char *written, size_t written_size, char *err,
                    size_t err_size);

#endif
