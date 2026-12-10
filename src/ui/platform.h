// The window's icon, and on a Mac a title bar that matches the top bar. See platform.cpp.
// Copyright (C) 2026 Bosman Editor authors. GPL v3 or later (LICENSE).
#pragma once

#include <SDL.h>

void set_window_icon(SDL_Window *window);
bool write_icon_png(const char *path, int size);
void style_title_bar(SDL_Window *window);
