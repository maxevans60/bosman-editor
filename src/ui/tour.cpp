// The screenshot tour: with BOSMAN_UI_TOUR=<folder>, the window app walks through each Scout screen and writes a
// picture of each to <folder>/shots. tools/screenshots.py makes the folder: game/ (with schema.json), old-game/ (no
// schema.json), new-game/ (schema version 2), save.sav and settings/. The tour sets the state of the screens as a
// player's clicks would and draws them with the same code; it is the manual check of seam 2 made repeatable.
// Copyright (C) 2026 Bosman Editor authors. GPL v3 or later (LICENSE).
#include "tour.h"

#include <cstdio>
#include <cstdlib>
#include <functional>
#include <vector>

#include "scout.h"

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
            {"01-open-file-dialog",
             [=](ScoutApp &a) {
                 std::snprintf(a.data_, sizeof a.data_, "%s", save.c_str());
                 a.dialog_.show(FileDialog::CHOOSE_FOLDER, "Choose the game folder (it holds schema.json)", game, "",
                                "schema.json", nullptr);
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
                 a.run_from_panel();
             }},
            {"05-hidden-values",
             [=](ScoutApp &a) {
                 a.preset_ = ScoutApp::PRESET_HIDDEN;
                 a.column_key_.clear();
                 a.run_from_panel();
                 a.ticked_ = {first(a, 0), first(a, 1)};
                 a.selected_ = first(a, 0);
             }},
            {"06-player-details",
             [=](ScoutApp &a) {
                 a.preset_ = ScoutApp::PRESET_DEFAULT;
                 a.column_key_.clear();
                 a.run_sort_ = "-potential_ability,-current_ability";
                 a.run_from_panel(true);
                 a.details_ = {first(a, 0)};
             }},
            {"07-compare",
             [=](ScoutApp &a) {
                 a.details_.clear();
                 a.compare_[0] = first(a, 0);
                 a.compare_[1] = first(a, 1);
                 a.compare_open_ = true;
             }},
            {"08-saved-searches",
             [=](ScoutApp &a) {
                 a.compare_open_ = false;
                 std::snprintf(a.save_name_, sizeof a.save_name_, "Young players, high potential");
                 a.save_search(true);
                 a.run_saved("Young players, high potential");
             }},
            {"09-csv-export-dialog",
             [=](ScoutApp &a) {
                 a.dialog_.show(FileDialog::SAVE_FILE, "Export the results to a CSV file", at(dir, "shots"), ".csv",
                                "", nullptr, "Players search.csv");
             }},
            {"10-csv-written",
             [=](ScoutApp &a) {
                 a.dialog_.close();
                 a.export_csv(at(at(dir, "shots"), "players-search.csv"), true);
             }},
            {"11-staff-search",
             [=](ScoutApp &a) {
                 a.set_kind(SEARCH_STAFF);
                 filters(a, {{"current_ability", ">=", "150"}});
                 a.run_sort_ = "-current_ability";
                 a.column_key_.clear();
                 a.run_from_panel();
             }},
            {"12-team-search",
             [=](ScoutApp &a) {
                 a.set_kind(SEARCH_TEAM);
                 filters(a, {{"reputation", ">=", "8000"}});
                 a.run_sort_ = "-reputation";
                 a.column_key_.clear();
                 a.run_from_panel();
             }},
            {"13-column-menu", [=](ScoutApp &a) { a.tour_menu_ = true; }},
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
