/* Saved searches: searches that the window app and the command line keep in the app's settings folder
 * (saved-searches.json) and run again later.
 * Copyright (C) 2026 Bosman Editor authors. GPL v3 or later (LICENSE). */
#ifndef BOSMAN_SAVED_H
#define BOSMAN_SAVED_H

#include <stddef.h>

#define SAVED_FILE "saved-searches.json"
#define SAVED_VERSION 1
#define SAVED_NAME_MAX 60
#define SAVED_LIMIT_MAX 2147483647L /* the largest row limit a file keeps */

/* One search, as the command line gives it: a kind, filters such as "age<30", columns, sort and limit. */
typedef struct {
    char *name;
    int kind;       /* search_kind */
    int where_count;
    char **where;
    char *columns;  /* NULL: the default columns */
    char *sort;     /* NULL: row order */
    long limit;     /* -1: no limit */
} saved_search;

typedef struct {
    int count;
    saved_search *items;
} saved_list;

/* The path of the file in folder. The caller frees. */
char *saved_path(const char *folder);

/* Reads the saved searches of folder. A folder or file that is not there gives an empty list. Returns 0, or 1 with a
 * message in err (a file that cannot be read, is not valid, or is from a later app). */
int saved_load(const char *folder, saved_list *out, char *err, size_t err_size);
/* Changes the file in folder: puts the search put in it (in the place of a search with its name, or at the end), or
 * removes the search called remove_name. It reads the file again under a lock (saved-searches.lock), so that two
 * programs that save at one time both keep their searches, and writes it through a new file that then replaces the
 * old one. It makes the folder when it is not there. *removed is 1 when remove_name was there. Returns 0, or 1 with
 * a message in err; a file it cannot read stays as it is. */
int saved_change(const char *folder, const saved_search *put, const char *remove_name, int *removed, char *err,
                 size_t err_size);
void saved_list_free(saved_list *list);

/* 0 when name is a good name (1 to SAVED_NAME_MAX characters, no control characters), else 1 with a message. */
int saved_name_check(const char *name, char *err, size_t err_size);
/* The index of the search with this name, or -1. */
int saved_find(const saved_list *list, const char *name);
/* Copies the search into the list: in the place of the search with its name, or at the end. Returns 0, or 1 when
 * out of memory. */
int saved_put(saved_list *list, const saved_search *item);
/* Takes the search at index out of the list. */
void saved_remove(saved_list *list, int index);

void saved_search_free(saved_search *s);
/* A copy of s. Returns 0, or 1 when out of memory. */
int saved_search_copy(saved_search *out, const saved_search *s);

#endif
