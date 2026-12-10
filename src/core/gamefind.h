/* Finds the game on this computer, so that the player does not have to look for its schema.json.
 * Copyright (C) 2026 Bosman Editor authors. GPL v3 or later (LICENSE). */
#ifndef BOSMAN_GAMEFIND_H
#define BOSMAN_GAMEFIND_H

/* The game that this computer holds, as a path that schema_load reads, or NULL. The caller frees.
 *   macOS: a game app in /Applications or ~/Applications (its schema.json is in Contents/Resources/game).
 *   Windows: the folder that the game's installer wrote to HKLM\Software\CM0102BosmanEdition (InstallDir), then a
 *     game folder in Program Files (its schema.json is in its game folder).
 *   Linux: a game AppImage in the home folder, ~/Applications, ~/Downloads, ~/Desktop or /opt. The app reads its
 *     schema.json out of the AppImage.
 * Only entries whose name holds "Bosman" are looked at, and only those that hold a schema.json count. When there are
 * several, the one with the highest version in its name wins. BOSMAN_GAME_PLACES (folders, with ';' between them on
 * Windows and ':' elsewhere) takes the place of these places, and of the registry: for the tests, and for a game in an
 * odd place. Set and empty, it finds nothing. */
char *game_find(void);

#endif
