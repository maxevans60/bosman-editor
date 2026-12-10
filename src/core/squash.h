/* Reads one file out of the game's Linux download, an AppImage: an ELF launcher followed by a squashfs file system.
 * The game folder is usr/share/game in it, so its schema file is usr/share/game/schema.json.
 * The app reads the squashfs itself (zstd, gzip-free: the game builds it with mksquashfs -comp zstd) and runs no
 * program of the game.
 * Copyright (C) 2026 Bosman Editor authors. GPL v3 or later (LICENSE). */
#ifndef BOSMAN_SQUASH_H
#define BOSMAN_SQUASH_H

#include <stddef.h>

/* 1 when the file starts as an AppImage of type 2: an ELF file with "AI" and 2 at bytes 8 to 10. */
int is_appimage(const char *path);

/* Reads the file at inner (such as "usr/share/game/schema.json") from the squashfs part of the AppImage. Returns the
 * bytes and their count, or NULL with a reason for the player in why. The caller frees. */
unsigned char *appimage_read(const char *path, const char *inner, size_t *size, char *why, size_t why_size);

#endif
