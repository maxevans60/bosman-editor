/* Finds the game on this computer (gamefind.h).
 * Copyright (C) 2026 Bosman Editor authors. GPL v3 or later (LICENSE). */
#include "gamefind.h"

#include <ctype.h>
#include <stdlib.h>
#include <string.h>

#include "files.h"
#include "schema.h"

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#define PLACE_SEP ';'
#else
#define PLACE_SEP ':'
#endif

#define MAX_PARTS 6

typedef struct {
    char *path;
    int version[MAX_PARTS];
} best_game;

/* 1 when name holds "bosman", case ignored. */
static int names_bosman(const char *name) {
    for (const char *p = name; *p; p++) {
        const char *w = "bosman";
        size_t i = 0;
        while (w[i] && p[i] && tolower((unsigned char)p[i]) == w[i])
            i++;
        if (!w[i])
            return 1;
    }
    return 0;
}

/* The last version in name, such as 0.8.3 in "CM0102-Bosman-Edition-0.8.3-x86_64.AppImage": digits with at least
 * one dot. All zero when there is none. */
static void name_version(const char *name, int out[MAX_PARTS]) {
    memset(out, 0, MAX_PARTS * sizeof out[0]);
    const char *p = name;
    while (*p) {
        if (!isdigit((unsigned char)*p) || (p > name && isdigit((unsigned char)p[-1]))) {
            p++;
            continue;
        }
        int parts[MAX_PARTS] = {0};
        int n = 0;
        const char *q = p;
        for (;;) {
            long v = 0;
            while (isdigit((unsigned char)*q)) {
                if (v < 100000)
                    v = v * 10 + (*q - '0');
                q++;
            }
            if (n < MAX_PARTS)
                parts[n] = (int)v;
            n++;
            if (*q == '.' && isdigit((unsigned char)q[1]))
                q++;
            else
                break;
        }
        if (n >= 2)
            memcpy(out, parts, sizeof parts);
        p = q;
    }
}

static int version_cmp(const int a[MAX_PARTS], const int b[MAX_PARTS]) {
    for (int i = 0; i < MAX_PARTS; i++)
        if (a[i] != b[i])
            return a[i] < b[i] ? -1 : 1;
    return 0;
}

/* Keeps path when it is a game with a readable schema.json and a higher version than the best so far. Takes path. */
static void consider(best_game *best, char *path, const char *name) {
    int v[MAX_PARTS];
    name_version(name, v);
    if (best->path && version_cmp(v, best->version) <= 0) {
        free(path);
        return;
    }
    if (!schema_game_has(path)) {
        free(path);
        return;
    }
    free(best->path);
    best->path = path;
    memcpy(best->version, v, sizeof v);
}

/* Looks at the entries of folder whose name holds "Bosman". */
static void look_in(best_game *best, const char *folder) {
    if (!folder || !*folder || path_kind(folder) != PATH_FOLDER)
        return;
    folder_entry *e = NULL;
    int count = 0;
    char why[256];
    if (list_folder(folder, &e, &count, why, sizeof why) != 0)
        return;
    for (int i = 0; i < count; i++)
        if (names_bosman(e[i].name)) {
            char *path = path_join(folder, e[i].name);
            if (path)
                consider(best, path, e[i].name);
        }
    folder_entries_free(e, count);
}

#ifndef _WIN32
static void look_in_home(best_game *best, const char *below) {
    char *home = home_folder();
    if (!home)
        return;
    char *folder = below ? path_join(home, below) : home;
    if (folder)
        look_in(best, folder);
    if (folder != home)
        free(folder);
    free(home);
}
#endif

#ifdef _WIN32
static char *utf8_of(const wchar_t *w) {
    int n = WideCharToMultiByte(CP_UTF8, 0, w, -1, NULL, 0, NULL, NULL);
    char *s = n > 0 ? malloc((size_t)n) : NULL;
    if (s && WideCharToMultiByte(CP_UTF8, 0, w, -1, s, n, NULL, NULL) <= 0) {
        free(s);
        s = NULL;
    }
    return s;
}

/* The folder that the game's installer wrote (installer.nsi: HKLM\Software\CM0102BosmanEdition, InstallDir, in the
 * 64-bit view of the registry), or NULL. */
static char *installer_folder(void) {
    HKEY key;
    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, L"Software\\CM0102BosmanEdition", 0, KEY_QUERY_VALUE | KEY_WOW64_64KEY,
                      &key) != ERROR_SUCCESS)
        return NULL;
    wchar_t buf[2048];
    DWORD type = 0, size = sizeof buf - sizeof buf[0];
    LONG r = RegQueryValueExW(key, L"InstallDir", NULL, &type, (BYTE *)buf, &size);
    RegCloseKey(key);
    if (r != ERROR_SUCCESS || type != REG_SZ)
        return NULL;
    buf[size / sizeof buf[0]] = 0; /* the value need not end with a 0 */
    return utf8_of(buf);
}

static void look_in_env(best_game *best, const wchar_t *name) {
    wchar_t buf[1024];
    DWORD n = GetEnvironmentVariableW(name, buf, 1024);
    if (n == 0 || n >= 1024)
        return;
    char *folder = utf8_of(buf);
    look_in(best, folder);
    free(folder);
}
#endif

char *game_find(void) {
    best_game best = {NULL, {0}};
#ifdef _WIN32
    const wchar_t *wplaces = _wgetenv(L"BOSMAN_GAME_PLACES"); /* getenv gives the ANSI code page, not UTF-8 */
    char *places_text = wplaces ? utf8_of(wplaces) : NULL;
    const char *places = places_text;
#else
    const char *places = getenv("BOSMAN_GAME_PLACES");
#endif
    if (places) {
        const char *p = places;
        while (*p) {
            const char *end = strchr(p, PLACE_SEP);
            size_t n = end ? (size_t)(end - p) : strlen(p);
            char *folder = malloc(n + 1);
            if (folder) {
                memcpy(folder, p, n);
                folder[n] = 0;
                look_in(&best, folder);
                free(folder);
            }
            p += n;
            if (*p)
                p++;
        }
#ifdef _WIN32
        free(places_text);
#endif
        return best.path;
    }
#if defined(_WIN32)
    char *installed = installer_folder();
    if (installed && schema_game_has(installed))
        return installed;
    free(installed);
    look_in_env(&best, L"ProgramW6432");
    look_in_env(&best, L"ProgramFiles");
#elif defined(__APPLE__)
    look_in(&best, "/Applications");
    look_in_home(&best, "Applications");
#else
    look_in_home(&best, NULL);
    look_in_home(&best, "Applications");
    look_in_home(&best, "Downloads");
    look_in_home(&best, "Desktop");
    look_in(&best, "/opt");
#endif
    return best.path;
}
