// The screenshot tour: with BOSMAN_UI_TOUR=<folder>, the window app walks through each Scout screen and writes a
// picture of each to <folder>/shots. tools/screenshots.py makes the folder: game/ (with schema.json), old-game/ (no
// schema.json), new-game/ (schema version 2), places/ (a game app to find), save.sav and settings/. The tour sets the state of the screens as a
// player's clicks would and draws them with the same code; it is the manual check of seam 2 made repeatable.
// Copyright (C) 2026 Bosman Editor authors. GPL v3 or later (LICENSE).
#include "tour.h"

#include <cstdio>
#include <cstdlib>
#include <functional>
#include <vector>

#include "scout.h"
#include "theme.h"

extern "C" {
#include "files.h"
}

struct Tour {
    static std::string at(const std::string &folder, const char *name) {
        char *p = path_join(folder.c_str(), name);
        std::string out = p ? p : name;
        std::free(p);
        return out;
    }

    static void open(ScoutApp &app, const std::string &game, const std::string &save) {
        std::snprintf(app.game_, sizeof app.game_, "%s", game.c_str());
        std::snprintf(app.data_, sizeof app.data_, "%s", save.c_str());
        app.data_is_save_ = 1;
        app.open_files();
    }

    static void filters(ScoutApp &app, std::vector<std::vector<const char *>> rows) {
        app.filters_.clear();
        for (auto &r : rows) {
            ScoutApp::FilterRow f;
            std::snprintf(f.column, sizeof f.column, "%s", r[0]);
            for (int k = 0; k < 7; k++)
                if (std::string(r[1]) == std::vector<const char *>{"=", "!=", "<", "<=", ">", ">=", "~"}[k])
                    f.op = k;
            std::snprintf(f.value, sizeof f.value, "%s", r[2]);
            app.filters_.push_back(f);
        }
    }

    static long first(ScoutApp &app, long k) { return app.result_.row_count > k ? app.result_.rows[k] : -1; }

    static std::vector<std::pair<const char *, std::function<void(ScoutApp &)>>> steps(const std::string &dir) {
        std::string game = at(dir, "game"), save = at(dir, "save.sav");
        return {
            // The open screen with the game found in places/ (screenshots.py sets BOSMAN_GAME_PLACES), then with none.
            {"00a-open-found-game",
             [=](ScoutApp &a) {
                 a.game_[0] = 0;
                 a.find_game();
                 std::snprintf(a.data_, sizeof a.data_, "%s", save.c_str());
             }},
            {"00b-open-built-in", [=](ScoutApp &a) { a.game_[0] = 0; }},
            {"01-open-file-dialog",
             [=](ScoutApp &a) {
                 a.dialog_.show(FileDialog::CHOOSE_GAME, "Game", at(dir, "places"), "", "", nullptr);
             }},
            {"02-refused-no-schema",
             [=](ScoutApp &a) {
                 a.dialog_.close();
                 open(a, at(dir, "old-game"), save);
             }},
            {"03-refused-newer-schema", [=](ScoutApp &a) { open(a, at(dir, "new-game"), save); }},
            {"04-player-search",
             [=](ScoutApp &a) {
                 open(a, game, save);
                 filters(a, {{"potential_ability", ">=", "175"}, {"age", "<=", "23"}});
                 a.run_sort_ = "-potential_ability,-current_ability";
                 a.column_key_.clear();
                 a.run_from_panel(true);
             }},
            {"05-player-details",
             [=](ScoutApp &a) {
                 a.ticked_ = {first(a, 0), first(a, 1)};
                 a.selected_ = first(a, 0);
                 a.drawer_tab_ = 0;
             }},
            {"06-all-values", [=](ScoutApp &a) { a.drawer_tab_ = 1; }},
            {"07-hidden-values",
             [=](ScoutApp &a) {
                 a.drawer_tab_ = 0;
                 a.selected_ = -1;
                 a.preset_ = ScoutApp::PRESET_HIDDEN;
                 a.column_key_.clear();
                 a.run_from_panel(true);
             }},
            {"08-compare",
             [=](ScoutApp &a) {
                 a.preset_ = ScoutApp::PRESET_DEFAULT;
                 a.column_key_.clear();
                 a.run_from_panel(true);
                 a.compare_[0] = first(a, 0);
                 a.compare_[1] = first(a, 1);
                 a.compare_open_ = true;
             }},
            {"09-saved-searches",
             [=](ScoutApp &a) {
                 a.compare_open_ = false;
                 // Three more searches first, so that the list holds four, as a player's might.
                 struct {
                     const char *name;
                     std::vector<std::vector<const char *>> where;
                 } more[] = {{"Strikers, potential 170+", {{"attacker", ">=", "15"}, {"potential_ability", ">=", "170"}}},
                             {"Contract ends 2009", {{"contract.end_date", "<", "2010-01-01"}}},
                             {"Goalkeepers under 25", {{"goalkeeper", ">=", "15"}, {"age", "<", "25"}}}};
                 for (auto &m : more) {
                     filters(a, m.where);
                     a.run_sort_.clear();
                     a.run_from_panel();
                     std::snprintf(a.save_name_, sizeof a.save_name_, "%s", m.name);
                     a.save_search(true);
                 }
                 filters(a, {{"potential_ability", ">=", "175"}, {"age", "<=", "23"}});
                 a.run_sort_ = "-potential_ability,-current_ability";
                 a.column_key_.clear();
                 a.run_from_panel(true);
                 std::snprintf(a.save_name_, sizeof a.save_name_, "Young players, high potential");
                 a.save_search(true);
                 a.run_saved("Young players, high potential");
             }},
            {"10-csv-export-dialog",
             [=](ScoutApp &a) {
                 a.dialog_.show(FileDialog::SAVE_FILE, "Export CSV", at(dir, "shots"), ".csv", "", nullptr,
                                "Players search.csv");
             }},
            {"11-csv-written",
             [=](ScoutApp &a) {
                 a.dialog_.close();
                 a.export_csv(at(at(dir, "shots"), "players-search.csv"), true);
             }},
            {"12-staff-search",
             [=](ScoutApp &a) {
                 a.set_kind(SEARCH_STAFF);
                 filters(a, {{"current_ability", ">=", "150"}});
                 a.run_sort_ = "-current_ability";
                 a.column_key_.clear();
                 a.run_from_panel(true);
             }},
            {"13-team-search",
             [=](ScoutApp &a) {
                 a.set_kind(SEARCH_TEAM);
                 filters(a, {{"reputation", ">=", "8000"}});
                 a.run_sort_ = "-reputation";
                 a.column_key_.clear();
                 a.run_from_panel(true);
                 a.selected_ = first(a, 0);
             }},
            {"14-column-menu",
             [=](ScoutApp &a) {
                 a.selected_ = -1;
                 a.columns_menu_ = true;
             }},
            {"15-unknown-fields",
             [=](ScoutApp &a) {
                 a.close_popups_ = true;
                 a.set_kind(SEARCH_PLAYER);
                 a.selected_ = first(a, 0);
                 a.drawer_tab_ = 1;
                 a.show_unknown_ = true;
                 std::snprintf(a.drawer_find_, sizeof a.drawer_find_, "b");
             }},
            {"16-tooltip",
             [=](ScoutApp &a) {
                 a.show_unknown_ = false;
                 a.drawer_find_[0] = 0;
                 filters(a, {{"potential_ability", ">=", "175"}, {"age", "<=", "23"}});
                 a.run_sort_ = "-potential_ability,-current_ability";
                 a.column_key_.clear();
                 a.run_from_panel(true);
                 a.selected_ = -1;
                 theme::forced_tip = "Highest current ability"; // the Potential heading, as the mockup shows it
             }},
            {"17-no-match",
             [=](ScoutApp &a) {
                 theme::forced_tip.clear();
                 filters(a, {{"potential_ability", ">=", "175"}, {"age", "<=", "15"}});
                 a.run_from_panel(true);
             }},
            {"18-contract-filters",
             [=](ScoutApp &a) {
                 filters(a, {{"contract.release_clause", ">", "0"}, {"contract.end_date", "<", "2011-01-01"},
                             {"current_ability", ">=", "140"}});
                 a.preset_ = ScoutApp::PRESET_SAVED;
                 a.saved_columns_ = "name,age,club,current_ability,value,contract.wage,contract.end_date,"
                                    "contract.clauses,contract.release_clause";
                 a.run_sort_ = "-current_ability";
                 a.column_key_.clear();
                 a.run_from_panel(true);
                 a.selected_ = first(a, 0);
                 a.drawer_tab_ = 0;
             }},
            {"19-list-export-dialog",
             [=](ScoutApp &a) {
                 a.selected_ = -1;
                 a.dialog_.show(FileDialog::SAVE_FILE, "Export list for the game", at(dir, "shots"), ".pls", "",
                                nullptr, "Players list.pls");
             }},
            {"20-list-written",
             [=](ScoutApp &a) {
                 a.dialog_.close();
                 a.export_list(at(at(dir, "shots"), "release-clauses.pls"), true);
             }},
        };
    }
};

bool tour_frame(ScoutApp &app, const std::string &dir, long frame, std::string &shot) {
    static auto steps = Tour::steps(dir);
    const long every = 8; // frames for each screen: the layout settles in two or three
    long step = frame / every, in = frame % every;
    shot.clear();
    if (step >= (long)steps.size())
        return false;
    if (in == 0)
        steps[step].second(app);
    if (in == every - 1) {
        char *shots = path_join(dir.c_str(), "shots");
        char why[256];
        if (shots && make_folders(shots, why, sizeof why) == 0)
            shot = Tour::at(shots, (std::string(steps[step].first) + ".bmp").c_str());
        std::free(shots);
    }
    return true;
}
