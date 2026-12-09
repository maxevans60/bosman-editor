/* Scout list export: a .pls file that the game's Short List screen loads (Load, in the game's search folder).
 * Copyright (C) 2026 Bosman Editor authors. GPL v3 or later (LICENSE). */
#ifndef BOSMAN_SCOUTLIST_H
#define BOSMAN_SCOUTLIST_H

#include <stddef.h>

#include "dataset.h"

/* The most bytes of a list title, as the game keeps it (with its 0 byte, 101). */
#define SCOUTLIST_TITLE_MAX 100

/* Whether path is a good name for a scout list: it ends in .pls and is not the file source (the save). Returns 0, or
 * 1 with a message in err. */
int scoutlist_path_check(const char *path, const char *source, char *err, size_t err_size);

/* Writes the players among rows (rows of the staff table) to a .pls file, sorted by row and each once, as the game
 * keeps a list. A row that is not a player is left out. The list's title is the file name without .pls, as in a file
 * that the game's Save As writes: the game names a loaded list after its file. Only a save holds what the file needs
 * (the game's seed and the short list of a human manager). Returns 0 with the players written in *written, or 1 with a
 * message in err. */
int scoutlist_write(dataset *d, const long *rows, long count, const char *path, long *written, char *err,
                    size_t err_size);

/* Reads a .pls file back: the staff rows of its players, in order (a new array), and its title in UTF-8. Returns 0,
 * or 1 with a message in err. For the tests and the window's check of a written file. */
int scoutlist_read(const char *path, long **rows, long *count, char *title, size_t title_size, char *err,
                   size_t err_size);

#endif
