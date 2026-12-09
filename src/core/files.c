/* Files and folders by UTF-8 path.
 * Copyright (C) 2026 Bosman Editor authors. GPL v3 or later (LICENSE). */
#include "files.h"

#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#include <windows.h>
#include <shellapi.h>
#include <sys/stat.h>
#include <wchar.h>
#else
#include <dirent.h>
#include <sys/stat.h>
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

static FILE *open_read(const char *path) {
#ifdef _WIN32
    wchar_t *w = wide(path);
    FILE *f = w ? _wfopen(w, L"rb") : NULL;
    free(w);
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
