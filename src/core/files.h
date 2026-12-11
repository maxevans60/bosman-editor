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

/* Opens a file to read, binary. NULL on an error (errno says why). */
FILE *open_read(const char *path);

/* Opens a file to write, binary. NULL on an error (errno says why). */
FILE *open_write(const char *path);

/* The path of the entry of folder whose name equals name with ASCII case ignored, or NULL. The caller frees. */
char *find_in_folder(const char *folder, const char *name);

/* One entry of a folder. */
typedef struct {
    char *name;    /* UTF-8 */
    int is_folder;
} folder_entry;

/* The entries of a folder, with no "." and "..", sorted by name with case ignored and folders first. Returns 0, or
 * 1 with a reason in why. The caller frees with folder_entries_free. */
int list_folder(const char *folder, folder_entry **out, int *count, char *why, size_t why_size);
void folder_entries_free(folder_entry *e, int count);

/* The user's home folder (HOME, or USERPROFILE on Windows), or NULL. The caller frees. */
char *home_folder(void);

/* The app's own settings folder: macOS ~/Library/Application Support/Bosman Editor, Windows %APPDATA%\Bosman Editor,
 * Linux $XDG_CONFIG_HOME/bosman-editor (~/.config/bosman-editor); BOSMAN_SETTINGS names another. It need not exist yet. NULL when the system gives
 * no place, with a reason in why. The caller frees. */
char *settings_folder(char *why, size_t why_size);

/* The folder where the game's Short List looks for .pls files: "search" in the game's user folder (macOS
 * ~/Library/Application Support/cm0102, Windows %APPDATA%\cm0102, Linux $XDG_DATA_HOME/cm0102 or
 * ~/.local/share/cm0102), as the game's runtime maps the game folder's search folder. It need not exist. NULL when the
 * system gives no place. The caller frees. */
char *game_search_folder(void);

/* The absolute path of a path, with no separator at the end: on Mac and Linux with the links of the part that is
 * there resolved, on Windows as GetFullPathName gives it (no "." or ".." left). The path need not exist. NULL when it
 * cannot be resolved. The caller frees. */
char *absolute_path(const char *path);

/* The folder Databases in the game's user folder (beside search, above), where the game lists a database folder of
 * the player's own. It need not exist. NULL when the system gives no place. The caller frees. */
char *game_databases_folder(void);

/* Makes a folder and the folders above it that are missing. Returns 0, or 1 with a reason in why. */
int make_folders(const char *path, char *why, size_t why_size);

/* Moves the file from over the file to, in one step where the system allows it. Returns 0, or 1 (errno says why). */
int replace_file(const char *from, const char *to);
/* Gives the file from the name to, only when no file has that name: never replaces one. Both must be in one folder.
 * Returns 0, 1 when to is there already, or 2 on another error. */
int move_to_new_name(const char *from, const char *to);
/* Gives the folder from the name to, only when nothing has that name. Both must be in one folder. Returns 0, 1 when
 * to is there already, or 2 on another error. */
int move_folder_to_new_name(const char *from, const char *to);
/* Removes an empty folder. Returns 0, or 1. */
int remove_folder(const char *path);
/* Removes a file. Returns 0, or 1. */
int remove_file(const char *path);

/* Makes a new empty file. Returns 0, 1 when the path is there already, or 2 on another error. */
int create_new_file(const char *path);
/* Waits ms milliseconds. */
void sleep_ms(int ms);
/* The id of this process. */
long process_id(void);

/* The path of name in folder, with the system's separator. The caller frees. */
char *path_join(const char *folder, const char *name);

#ifdef _WIN32
/* The drives, such as "C:\\", as folder entries. */
int list_drives(folder_entry **out, int *count);

/* The command line as UTF-8 (CommandLineToArgvW). The result lives until the program ends. */
char **utf8_argv(int *argc);
#endif

#endif
