/* New people and clubs in a database (--create, full editor spec slice 4): the rows, their links and their places in
 * the club lists. The names go into the name tables through names.c, the one writer of the name tables. edit.c runs
 * the steps from its database write (db_run).
 * Copyright (C) 2026 Bosman Editor authors. GPL v3 or later (LICENSE). */
#ifndef BOSMAN_CREATE_H
#define BOSMAN_CREATE_H

#include <stddef.h>

#include "dataset.h"
#include "edit.h"
#include "schema.h"

typedef struct create_run create_run;

/* Makes the rows of each create, in order: a person gets a staff row and a player or non-player row at the end of
 * their tables, a club a row after the last club, before the national teams, which move up one row with every link
 * to them. A copy takes the bytes of its row; a blank form gets its values in create_finish. Returns 0, or 1 with a
 * message in err. */
int create_begin(dataset *d, const edit_create *creates, int count, create_run **out, char *err, size_t err_size);

/* The table and row a change of a created row names (change->created): staff, player or non_player of a created
 * person, club of a created club. Returns 1 with the row, or 0 with a message in err. */
int create_row_of(const create_run *r, dataset *d, const edit_change *c, long *row, char *err, size_t err_size);

/* A change that only a created row takes (names, birth date, nation, club, job and join date of a person; name, short
 * name, nation, division, last division and stadium of a club), or the division of a club of the database. handled
 * gets 1 when the change is one of these; else the caller applies it as an edit of the row. Every change of a created
 * row is counted as given (create_given), so create_finish knows what the blank form still needs. Returns 0, or 1
 * with a message in err. */
int create_change(create_run *r, dataset *d, const edit_change *c, int *handled, char *err, size_t err_size);

/* Notes that a field of a created row is given by a change applied elsewhere (an edit rule of edit.c). */
void create_given(create_run *r, const edit_change *c);

/* After every change: the blank form's other values, the job, the dates, the place in a club's list, the club's last
 * place and checks of what each create needs. year is the database's year and start its start year, the year its
 * first season starts (0: none found). note gets one line for each created row. Returns 0, or 1 with a message in
 * err. */
int create_finish(create_run *r, dataset *d, int year, int start, void (*note)(void *ctx, const char *line), void *ctx,
                  char *err, size_t err_size);

/* The created people, for the contract checks of edit.c: the count, and the staff row of person k (-1 for a club). */
int create_count(const create_run *r);
long create_staff_row(const create_run *r, int k);

/* Writes the names of the created people into the files (names.c): a given name, else the copy's own name (one more
 * use of its row), else the blank row. Then each one has a second or a common name. Returns 0, or 1 with a message in
 * err. */
int create_names(create_run *r, const schema *s, edit_db_file *files, int file_count,
                 void (*note)(void *ctx, const char *line), void *ctx, char *err, size_t err_size);

/* The new folder, opened again: each created person holds the names given. Returns 1, or 0 with a message in err. */
int create_check_written(const create_run *r, dataset *again, char *err, size_t err_size);

void create_free(create_run *r);

/* The leagues (research 2026-10-18-league-sizes.md of the game repo): each division keeps the count of clubs of the
 * database as read, and no club comes into the American Major League that the database does not hold there.
 * create_leagues_read runs before any change, create_leagues_check after them. Each returns 0, or 1 with a message
 * in err. */
typedef struct create_leagues create_leagues;
int create_leagues_read(dataset *d, create_leagues **out, char *err, size_t err_size);
int create_leagues_check(dataset *d, const create_leagues *l, char *err, size_t err_size);
void create_leagues_free(create_leagues *l);

#endif
