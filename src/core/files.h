/* Files and folders by UTF-8 path, on Windows as well (wide calls there).
 * Copyright (C) 2026 Bosman Editor authors. GPL v3 or later (LICENSE). */
#ifndef BOSMAN_FILES_H
#define BOSMAN_FILES_H

#include <stddef.h>
#include <stdio.h>

enum { PATH_NONE = 0, PATH_FILE = 1, PATH_FOLDER = 2, PATH_OTHER = 3 };

/* What the path is. A folder path may end with / or \. */
int path_kind(const char *path);

/* Reads a whole regular file. Returns NULL on an error, with a reason for the player in why. The caller frees. */
unsigned char *read_file(const char *path, size_t *size, char *why, size_t why_size);

/* 1 when two paths name one existing file, through a link as well. */
int same_file(const char *a, const char *b);

/* Opens a file to write, binary. NULL on an error (errno says why). */
FILE *open_write(const char *path);

/* The path of the entry of folder whose name equals name with ASCII case ignored, or NULL. The caller frees. */
char *find_in_folder(const char *folder, const char *name);

#ifdef _WIN32
/* The command line as UTF-8 (CommandLineToArgvW). The result lives until the program ends. */
char **utf8_argv(int *argc);
#endif

#endif
