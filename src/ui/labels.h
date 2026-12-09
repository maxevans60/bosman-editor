// What the window shows for the values of a search: plain labels for schema names, the fields with no known
// meaning, the attribute groups of a player, the colour bands and money and dates in words. The command line and
// the CSV files keep the schema names.
// Copyright (C) 2026 Bosman Editor authors. GPL v3 or later (LICENSE).
#pragma once

#include <string>

// "potential_ability" gives "Potential". A path such as club.reputation gives "Club reputation".
std::string column_label(const char *name);
// A field with no known meaning: a name made from its place in the record, such as b22, d29, b5e, unknown_037,
// comp_060 or stadium_06e. A path is unknown when one of its steps is.
bool column_unknown(const char *name);
// A short tooltip for a column heading, or nullptr.
const char *column_tip(const char *name);

struct AttrGroup {
    const char *title;
    const char *const *fields; // schema names, ending with nullptr
    bool hidden;               // the game uses these values but never shows them
};
enum { ATTR_GROUP_COUNT = 4 };
extern const AttrGroup ATTR_GROUPS[ATTR_GROUP_COUNT];
// The group of a player attribute, or -1.
int attr_group_of(const char *name);
// Dirtiness and injury proneness: a low value is the better one.
bool lower_is_better(const char *name);
// 0 to 3: an attribute (1 to 20) in bands of 1-5, 6-10, 11-15 and 16-20.
int attr_band(double value);
// 0 to 3: an ability (1 to 200) below 120, below 150, below 175, and 175 or more.
int ability_band(double value);
// Current and potential ability: the columns that show a bar.
bool is_ability(const char *name);

// 25988471 gives "£26.0M", 80000 "£80K", 950 "£950".
std::string money_text(double pounds);
// "1985-02-05" gives "5 Feb 1985". Any other text stays as it is.
std::string date_text(const std::string &iso);
// Value and wage: money columns.
bool is_money(const char *name);
