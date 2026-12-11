// The screenshot tour (BOSMAN_UI_TOUR). See tour.cpp.
// Copyright (C) 2026 Bosman Editor authors. GPL v3 or later (LICENSE).
#pragma once

#include <string>

class ScoutApp;

// Runs the tour's step for this frame. shot gets the path of the picture to take of this frame, or "". Returns
// false when the tour is over.
bool tour_frame(ScoutApp &app, const std::string &dir, long frame, std::string &shot);

// Runs the edit script's step for this frame (BOSMAN_UI_SCRIPT). See tour.cpp. Returns false when the script is over.
bool script_frame(ScoutApp &app, const std::string &file, long frame, std::string &shot);
