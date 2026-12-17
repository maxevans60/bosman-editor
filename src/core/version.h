/* The app's version and where players get it.
 * Copyright (C) 2026 Bosman Editor authors. GPL v3 or later (LICENSE). */
#ifndef BOSMAN_VERSION_H
#define BOSMAN_VERSION_H

#define BOSMAN_VERSION "0.3.0"
#define BOSMAN_RELEASES_URL "https://github.com/maxevans60/bosman-editor/releases"
#define BOSMAN_FIRST_GAME_RELEASE "0.8.3"
/* The game release whose schema.json is built into the app (src/core/builtin), for a player whose game it cannot find. */
#define BOSMAN_BUILTIN_GAME_RELEASE "0.8.4"
/* The first game release whose schema.json lists needed_names (game slice G8) and whose new game writes its language
 * files again when rows move at equal counts. Delete and create need it. */
#define BOSMAN_ROWS_GAME_RELEASE "0.8.10"

#endif
