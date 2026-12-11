/* Files and folders by UTF-8 path.
 * Copyright (C) 2026 Bosman Editor authors. GPL v3 or later (LICENSE). */
#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L /* nanosleep, getpid */
#endif
#include "files.h"

#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#include <windows.h>
#include <shellapi.h>
#include <fcntl.h>
#include <io.h>
#include <sys/stat.h>
#include <wchar.h>
#else
#include <dirent.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
#endif

static int ascii_lower(int c) {
    return c >= 'A' && c <= 'Z' ? c + 32 : c;
}

static int same_name(const char *a, const char *b) {
    while (*a && *b && ascii_lower((unsigned char)*a) == ascii_lower((unsigned char)*b)) {
        a++;
        b++;
    }
    return *a == 0 && *b == 0;
}

/* The path without slashes at its end (but "/" and "C:\" stay). The caller frees. */
static char *trimmed(const char *path) {
    size_t n = strlen(path);
    char *p = malloc(n + 1);
    if (!p)
        return NULL;
    memcpy(p, path, n + 1);
    while (n > 1 && (p[n - 1] == '/' || p[n - 1] == '\\') && !(n == 3 && p[1] == ':'))
        p[--n] = 0;
    return p;
}

#ifdef _WIN32
static wchar_t *wide(const char *s) {
    int n = MultiByteToWideChar(CP_UTF8, 0, s, -1, NULL, 0);
    if (n <= 0)
        return NULL;
    wchar_t *w = malloc((size_t)n * sizeof *w);
    if (w && MultiByteToWideChar(CP_UTF8, 0, s, -1, w, n) <= 0) {
        free(w);
        return NULL;
    }
    return w;
}

static char *narrow(const wchar_t *w) {
    int n = WideCharToMultiByte(CP_UTF8, 0, w, -1, NULL, 0, NULL, NULL);
    if (n <= 0)
        return NULL;
    char *s = malloc((size_t)n);
    if (s && WideCharToMultiByte(CP_UTF8, 0, w, -1, s, n, NULL, NULL) <= 0) {
        free(s);
        return NULL;
    }
    return s;
}

char **utf8_argv(int *argc) {
    wchar_t **w = CommandLineToArgvW(GetCommandLineW(), argc);
    if (!w)
        return NULL;
    char **out = calloc((size_t)*argc + 1, sizeof *out);
    for (int i = 0; out && i < *argc; i++)
        out[i] = narrow(w[i]);
    LocalFree(w);
    return out;
}
#endif

int path_kind(const char *path) {
    char *p = trimmed(path);
    if (!p)
        return PATH_NONE;
    int kind = PATH_NONE;
#ifdef _WIN32
    wchar_t *w = wide(p);
    struct _stat64 st;
    if (w && _wstat64(w, &st) == 0)
        kind = (st.st_mode & _S_IFMT) == _S_IFDIR ? PATH_FOLDER : (st.st_mode & _S_IFMT) == _S_IFREG ? PATH_FILE
                                                                                                    : PATH_OTHER;
    free(w);
#else
    struct stat st;
    if (stat(p, &st) == 0)
        kind = S_ISDIR(st.st_mode) ? PATH_FOLDER : S_ISREG(st.st_mode) ? PATH_FILE : PATH_OTHER;
#endif
    free(p);
    return kind;
}

FILE *open_read(const char *path) {
#ifdef _WIN32
    /* Another program may replace the file at this moment (saved-searches.json: replace_file under the lock, while
     * readers take no lock). Windows refuses an open while the old file is going away (sharing violation, or access
     * denied while its delete is pending), so wait for the replace, up to two seconds, as replace_file waits for
     * readers. Full sharing, delete included, so that this reader never stops a replace. */
    wchar_t *w = wide(path);
    if (!w) {
        errno = ENOMEM;
        return NULL;
    }
    HANDLE h = INVALID_HANDLE_VALUE;
    DWORD e = 0;
    for (int tries = 0; tries < 40; tries++) {
        h = CreateFileW(w, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING,
                        FILE_ATTRIBUTE_NORMAL, NULL);
        if (h != INVALID_HANDLE_VALUE)
            break;
        e = GetLastError();
        if (e != ERROR_SHARING_VIOLATION && e != ERROR_ACCESS_DENIED && e != ERROR_LOCK_VIOLATION)
            break;
        Sleep(50);
    }
    free(w);
    if (h == INVALID_HANDLE_VALUE) {
        errno = e == ERROR_FILE_NOT_FOUND || e == ERROR_PATH_NOT_FOUND ? ENOENT
                : e == ERROR_NOT_ENOUGH_MEMORY                         ? ENOMEM
                                                                       : EACCES;
        return NULL;
    }
    int fd = _open_osfhandle((intptr_t)h, _O_RDONLY | _O_BINARY);
    if (fd < 0) {
        CloseHandle(h);
        errno = EMFILE;
        return NULL;
    }
    FILE *f = _fdopen(fd, "rb");
    if (!f)
        _close(fd);
    return f;
#else
    return fopen(path, "rb");
#endif
}

int same_file(const char *a, const char *b) {
    if (!a || !b)
        return 0;
#ifdef _WIN32
    /* The volume and the file index: the same for two names of one file, through a link as well. */
    BY_HANDLE_FILE_INFORMATION info[2];
    const char *paths[2] = {a, b};
    for (int k = 0; k < 2; k++) {
        wchar_t *w = wide(paths[k]);
        HANDLE h = w ? CreateFileW(w, FILE_READ_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                                   NULL, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, NULL)
                     : INVALID_HANDLE_VALUE;
        free(w);
        if (h == INVALID_HANDLE_VALUE)
            return 0;
        BOOL ok = GetFileInformationByHandle(h, &info[k]);
        CloseHandle(h);
        if (!ok)
            return 0;
    }
    return info[0].dwVolumeSerialNumber == info[1].dwVolumeSerialNumber &&
           info[0].nFileIndexHigh == info[1].nFileIndexHigh && info[0].nFileIndexLow == info[1].nFileIndexLow;
#else
    struct stat x, y;
    return stat(a, &x) == 0 && stat(b, &y) == 0 && x.st_dev == y.st_dev && x.st_ino == y.st_ino;
#endif
}

FILE *open_write(const char *path) {
#ifdef _WIN32
    wchar_t *w = wide(path);
    FILE *f = w ? _wfopen(w, L"wb") : NULL;
    free(w);
    return f;
#else
    return fopen(path, "wb");
#endif
}

unsigned char *read_file(const char *path, size_t *size, char *why, size_t why_size) {
    int kind = path_kind(path);
    if (kind != PATH_FILE) {
        snprintf(why, why_size, "%s", kind == PATH_NONE     ? "there is no such file"
                                      : kind == PATH_FOLDER ? "it is a folder, not a file"
                                                            : "it is not a regular file");
        return NULL;
    }
    FILE *f = open_read(path);
    if (!f) {
        snprintf(why, why_size, "%s", strerror(errno));
        return NULL;
    }
    unsigned char *data = NULL;
    size_t n = 0, cap = 0;
    for (;;) {
        if (n == cap) {
            size_t next = cap ? cap * 2 : (size_t)1 << 16;
            unsigned char *d = next > cap ? realloc(data, next) : NULL;
            if (!d) {
                free(data);
                fclose(f);
                snprintf(why, why_size, "out of memory");
                return NULL;
            }
            data = d;
            cap = next;
        }
        size_t got = fread(data + n, 1, cap - n, f);
        n += got;
        if (got == 0)
            break;
    }
    int failed = ferror(f);
    fclose(f);
    if (failed) {
        free(data);
        snprintf(why, why_size, "a read error");
        return NULL;
    }
    *size = n;
    return data;
}

char *find_in_folder(const char *folder, const char *name) {
    char *found = NULL;
    char *base = trimmed(folder);
    if (!base)
        return NULL;
#ifdef _WIN32
    size_t n = strlen(base) + 3;
    char *pattern = malloc(n);
    if (pattern) {
        snprintf(pattern, n, "%s\\*", base);
        wchar_t *w = wide(pattern);
        WIN32_FIND_DATAW fd;
        HANDLE h = w ? FindFirstFileW(w, &fd) : INVALID_HANDLE_VALUE;
        if (h != INVALID_HANDLE_VALUE) {
            do {
                char *entry = narrow(fd.cFileName);
                if (entry && same_name(entry, name)) {
                    size_t m = strlen(base) + strlen(entry) + 2;
                    found = malloc(m);
                    if (found)
                        snprintf(found, m, "%s\\%s", base, entry);
                }
                free(entry);
            } while (!found && FindNextFileW(h, &fd));
            FindClose(h);
        }
        free(w);
        free(pattern);
    }
#else
    DIR *dir = opendir(base);
    if (dir) {
        struct dirent *e;
        while (!found && (e = readdir(dir)) != NULL) {
            if (same_name(e->d_name, name)) {
                size_t m = strlen(base) + strlen(e->d_name) + 2;
                found = malloc(m);
                if (found)
                    snprintf(found, m, "%s/%s", base, e->d_name);
            }
        }
        closedir(dir);
    }
#endif
    free(base);
    return found;
}

char *path_join(const char *folder, const char *name) {
    size_t n = strlen(folder), m = strlen(name);
#ifdef _WIN32
    const char sep = '\\';
#else
    const char sep = '/';
#endif
    int has = n && (folder[n - 1] == '/' || folder[n - 1] == '\\');
    char *p = malloc(n + m + 2);
    if (!p)
        return NULL;
    memcpy(p, folder, n);
    if (!has)
        p[n++] = sep;
    memcpy(p + n, name, m + 1);
    return p;
}

static int entry_order(const void *pa, const void *pb) {
    const folder_entry *a = pa, *b = pb;
    if (a->is_folder != b->is_folder)
        return a->is_folder ? -1 : 1;
    const char *x = a->name, *y = b->name;
    while (*x && ascii_lower((unsigned char)*x) == ascii_lower((unsigned char)*y)) {
        x++;
        y++;
    }
    int c = ascii_lower((unsigned char)*x) - ascii_lower((unsigned char)*y);
    return c ? c : strcmp(a->name, b->name);
}

void folder_entries_free(folder_entry *e, int count) {
    for (int i = 0; i < count; i++)
        free(e[i].name);
    free(e);
}

static int add_entry(folder_entry **list, int *count, int *cap, char *name, int is_folder) {
    if (!name)
        return 1;
    if (*count == *cap) {
        int next = *cap ? *cap * 2 : 64;
        folder_entry *n = realloc(*list, (size_t)next * sizeof *n);
        if (!n) {
            free(name);
            return 1;
        }
        *list = n;
        *cap = next;
    }
    (*list)[*count].name = name;
    (*list)[*count].is_folder = is_folder;
    (*count)++;
    return 0;
}

static char *copy_name(const char *s) {
    size_t n = strlen(s) + 1;
    char *d = malloc(n);
    if (d)
        memcpy(d, s, n);
    return d;
}

int list_folder(const char *folder, folder_entry **out, int *count, char *why, size_t why_size) {
    *out = NULL;
    *count = 0;
    int cap = 0, failed = 0;
    char *base = trimmed(folder);
    if (!base) {
        snprintf(why, why_size, "out of memory");
        return 1;
    }
#ifdef _WIN32
    char *pattern = path_join(base, "*");
    wchar_t *w = pattern ? wide(pattern) : NULL;
    WIN32_FIND_DATAW fd;
    HANDLE h = w ? FindFirstFileW(w, &fd) : INVALID_HANDLE_VALUE;
    if (h == INVALID_HANDLE_VALUE) {
        /* An empty drive root has no entries at all, not even "." */
        if (!(GetLastError() == ERROR_FILE_NOT_FOUND && path_kind(base) == PATH_FOLDER)) {
            snprintf(why, why_size, "the folder cannot be read");
            failed = 1;
        }
    } else {
        do {
            if (wcscmp(fd.cFileName, L".") == 0 || wcscmp(fd.cFileName, L"..") == 0 ||
                (fd.dwFileAttributes & FILE_ATTRIBUTE_HIDDEN))
                continue;
            failed = add_entry(out, count, &cap, narrow(fd.cFileName),
                               (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0);
        } while (!failed && FindNextFileW(h, &fd));
        FindClose(h);
        if (failed)
            snprintf(why, why_size, "out of memory");
    }
    free(w);
    free(pattern);
#else
    DIR *dir = opendir(base);
    if (!dir) {
        snprintf(why, why_size, "%s", strerror(errno));
        failed = 1;
    } else {
        struct dirent *e;
        while (!failed && (e = readdir(dir)) != NULL) {
            if (e->d_name[0] == '.') /* ., .. and hidden files */
                continue;
            char *full = path_join(base, e->d_name);
            int is_folder = full && path_kind(full) == PATH_FOLDER;
            free(full);
            failed = add_entry(out, count, &cap, copy_name(e->d_name), is_folder);
        }
        closedir(dir);
        if (failed)
            snprintf(why, why_size, "out of memory");
    }
#endif
    free(base);
    if (failed) {
        folder_entries_free(*out, *count);
        *out = NULL;
        *count = 0;
        return 1;
    }
    if (*count)
        qsort(*out, (size_t)*count, sizeof **out, entry_order);
    return 0;
}

#ifdef _WIN32
int list_drives(folder_entry **out, int *count) {
    *out = NULL;
    *count = 0;
    int cap = 0;
    DWORD mask = GetLogicalDrives();
    for (int k = 0; k < 26; k++)
        if (mask & (1u << k)) {
            char name[4] = {(char)('A' + k), ':', '\\', 0};
            if (add_entry(out, count, &cap, copy_name(name), 1)) {
                folder_entries_free(*out, *count);
                *out = NULL;
                *count = 0;
                return 1;
            }
        }
    return 0;
}

static char *env_text(const wchar_t *name) {
    const wchar_t *v = _wgetenv(name);
    return v && *v ? narrow(v) : NULL;
}
#else
static char *env_text(const char *name) {
    const char *v = getenv(name);
    return v && *v ? copy_name(v) : NULL;
}
#endif

char *home_folder(void) {
#ifdef _WIN32
    return env_text(L"USERPROFILE");
#else
    return env_text("HOME");
#endif
}

char *settings_folder(char *why, size_t why_size) {
    char *place = NULL, *base;
#ifdef _WIN32
    char *own = env_text(L"BOSMAN_SETTINGS");
#else
    char *own = env_text("BOSMAN_SETTINGS");
#endif
    if (own)
        return own; /* a folder of its own, for tests and portable use */
#ifdef _WIN32
    base = env_text(L"APPDATA");
    if (base)
        place = path_join(base, "Bosman Editor");
    else
        snprintf(why, why_size, "APPDATA is not set, so the app has no settings folder");
#elif defined(__APPLE__)
    base = env_text("HOME");
    if (base)
        place = path_join(base, "Library/Application Support/Bosman Editor");
    else
        snprintf(why, why_size, "HOME is not set, so the app has no settings folder");
#else
    base = env_text("XDG_CONFIG_HOME");
    if (base && base[0] == '/') {
        place = path_join(base, "bosman-editor");
    } else {
        free(base);
        base = env_text("HOME");
        if (base)
            place = path_join(base, ".config/bosman-editor");
        else
            snprintf(why, why_size, "HOME is not set, so the app has no settings folder");
    }
#endif
    if (base && !place)
        snprintf(why, why_size, "out of memory");
    free(base);
    return place;
}

char *game_search_folder(void) {
    char *base, *place = NULL;
#ifdef _WIN32
    base = env_text(L"APPDATA");
    if (base)
        place = path_join(base, "cm0102\\search");
#elif defined(__APPLE__)
    base = env_text("HOME");
    if (base)
        place = path_join(base, "Library/Application Support/cm0102/search");
#else
    base = env_text("XDG_DATA_HOME");
    if (base && base[0] == '/') {
        place = path_join(base, "cm0102/search");
    } else {
        free(base);
        base = env_text("HOME");
        if (base)
            place = path_join(base, ".local/share/cm0102/search");
    }
#endif
    free(base);
    return place;
}

char *absolute_path(const char *path) {
#ifdef _WIN32
    wchar_t *w = wide(path);
    DWORD n = w ? GetFullPathNameW(w, 0, NULL, NULL) : 0;
    wchar_t *full = n ? malloc((size_t)n * sizeof *full) : NULL;
    char *out = NULL;
    if (full && GetFullPathNameW(w, n, full, NULL) > 0 && GetFullPathNameW(w, n, full, NULL) < n)
        out = narrow(full);
    free(full);
    free(w);
    if (out) {
        char *t = trimmed(out);
        free(out);
        out = t;
    }
    return out;
#else
    char *p = trimmed(path);
    if (!p)
        return NULL;
    char *real = realpath(p, NULL);
    if (real) {
        free(p);
        return real;
    }
    /* A path that is not there yet: the absolute path of the folder above it, and its name. */
    char *slash = strrchr(p, '/'), *above = NULL, *out = NULL;
    const char *leaf = p;
    if (!slash) {
        above = realpath(".", NULL);
    } else if (slash == p) {
        above = malloc(2);
        if (above)
            strcpy(above, "/");
        leaf = p + 1;
    } else {
        *slash = 0;
        above = absolute_path(p);
        leaf = slash + 1;
    }
    if (above && *leaf && strcmp(leaf, ".") != 0 && strcmp(leaf, "..") != 0)
        out = path_join(above, leaf);
    free(above);
    free(p);
    return out;
#endif
}

char *game_databases_folder(void) {
    char *search = game_search_folder();
    if (!search)
        return NULL;
    /* The search folder is "<user folder><sep>search". */
    size_t n = strlen(search);
    char *place = malloc(n + 16);
    if (place) {
        memcpy(place, search, n - 6);
        strcpy(place + n - 6, "Databases");
    }
    free(search);
    return place;
}

static int make_one(const char *path) {
#ifdef _WIN32
    wchar_t *w = wide(path);
    int ok = w && (CreateDirectoryW(w, NULL) || GetLastError() == ERROR_ALREADY_EXISTS);
    free(w);
    return ok ? 0 : 1;
#else
    return mkdir(path, 0755) == 0 || errno == EEXIST ? 0 : 1;
#endif
}

static int is_sep(char c) { return c == '/' || c == '\\'; }

int make_folders(const char *path, char *why, size_t why_size) {
    char *p = trimmed(path);
    if (!p) {
        snprintf(why, why_size, "out of memory");
        return 1;
    }
    size_t n = strlen(p);
    /* The root of the path is left as it is: "/", "C:\", "\\server\share", "\\?\C:\" or "\\?\UNC\server\share". */
    size_t start = 1, skip = 0;
    if (strncmp(p, "\\\\?\\UNC\\", 8) == 0) {
        start = 8;
        skip = 2;
    } else if (strncmp(p, "\\\\?\\", 4) == 0) {
        start = 7; /* past "\\?\C:\" */
    } else if (is_sep(p[0]) && is_sep(p[1])) {
        start = 2;
        skip = 2;
    }
    int failed = 0;
    char *bad = NULL;
    for (size_t i = start; i <= n && i <= strlen(p) && !failed; i++) {
        if (i < n && !is_sep(p[i]))
            continue;
        if (skip) {
            skip--;
            continue;
        }
        if (i == 2 && p[1] == ':')
            continue;
        char keep = p[i];
        p[i] = 0;
        /* One look, then make it: another program may make the same folder at the same moment (make_one takes
         * "it is there already" as done), so what counts is that a folder is there afterwards. */
        int kind = path_kind(p);
        if (kind == PATH_NONE && make_one(p) == 0)
            kind = path_kind(p);
        if (kind != PATH_FOLDER) {
            failed = 1;
            size_t m = strlen(p) + 1;
            bad = malloc(m);
            if (bad)
                memcpy(bad, p, m);
        }
        p[i] = keep;
    }
    if (failed)
        snprintf(why, why_size, "the folder %s cannot be made", bad ? bad : p);
    free(bad);
    free(p);
    return failed;
}

int create_new_file(const char *path) {
#ifdef _WIN32
    wchar_t *w = wide(path);
    HANDLE h = w ? CreateFileW(w, GENERIC_WRITE, 0, NULL, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, NULL)
                 : INVALID_HANDLE_VALUE;
    DWORD e = GetLastError();
    free(w);
    if (h == INVALID_HANDLE_VALUE)
        /* A file that another program is deleting gives "access denied" until it is gone. */
        return e == ERROR_FILE_EXISTS || e == ERROR_ALREADY_EXISTS || e == ERROR_ACCESS_DENIED ? 1 : 2;
    CloseHandle(h);
    return 0;
#else
    int fd = open(path, O_WRONLY | O_CREAT | O_EXCL, 0644);
    if (fd < 0)
        return errno == EEXIST ? 1 : 2;
    close(fd);
    return 0;
#endif
}

void sleep_ms(int ms) {
#ifdef _WIN32
    Sleep((DWORD)ms);
#else
    struct timespec t = {ms / 1000, (long)(ms % 1000) * 1000000L};
    nanosleep(&t, NULL);
#endif
}

long process_id(void) {
#ifdef _WIN32
    return (long)GetCurrentProcessId();
#else
    return (long)getpid();
#endif
}

int replace_file(const char *from, const char *to) {
#ifdef _WIN32
    wchar_t *a = wide(from), *b = wide(to);
    /* A program that reads the file at this moment stops the replace: wait for it, up to two seconds. */
    int ok = 0;
    for (int tries = 0; a && b && !ok && tries < 40; tries++) {
        ok = MoveFileExW(a, b, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) != 0;
        if (!ok)
            Sleep(50);
    }
    free(a);
    free(b);
    if (!ok)
        errno = EACCES;
    return ok ? 0 : 1;
#else
    return rename(from, to) == 0 ? 0 : 1;
#endif
}

int move_to_new_name(const char *from, const char *to) {
#ifdef _WIN32
    wchar_t *a = wide(from), *b = wide(to);
    int ok = a && b && MoveFileExW(a, b, MOVEFILE_WRITE_THROUGH) != 0; /* no REPLACE_EXISTING: refuses a file there */
    DWORD e = GetLastError();
    free(a);
    free(b);
    return ok ? 0 : (e == ERROR_FILE_EXISTS || e == ERROR_ALREADY_EXISTS) ? 1 : 2;
#else
    /* link refuses a name that is there; then the temporary name goes. */
    if (link(from, to) != 0)
        return errno == EEXIST ? 1 : 2;
    unlink(from);
    return 0;
#endif
}

int move_folder_to_new_name(const char *from, const char *to) {
#ifdef _WIN32
    wchar_t *a = wide(from), *b = wide(to);
    int ok = a && b && MoveFileExW(a, b, 0) != 0; /* no REPLACE_EXISTING: refuses a file or folder there */
    DWORD e = a && b ? GetLastError() : ERROR_NOT_ENOUGH_MEMORY;
    free(a);
    free(b);
    return ok ? 0 : (e == ERROR_FILE_EXISTS || e == ERROR_ALREADY_EXISTS) ? 1 : 2;
#else
    /* mkdir takes the name, and refuses one that is there. rename then puts the folder over the new empty folder in
     * one step. */
    if (mkdir(to, 0755) != 0)
        return errno == EEXIST ? 1 : 2;
    if (rename(from, to) != 0) {
        rmdir(to);
        return 2;
    }
    return 0;
#endif
}

int remove_folder(const char *path) {
#ifdef _WIN32
    wchar_t *w = wide(path);
    int ok = w && RemoveDirectoryW(w);
    free(w);
    return ok ? 0 : 1;
#else
    return rmdir(path) == 0 ? 0 : 1;
#endif
}

int remove_file(const char *path) {
#ifdef _WIN32
    wchar_t *w = wide(path);
    int ok = w && DeleteFileW(w);
    free(w);
    return ok ? 0 : 1;
#else
    return remove(path) == 0 ? 0 : 1;
#endif
}
