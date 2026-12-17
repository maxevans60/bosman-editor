// The screenshot tour: with BOSMAN_UI_TOUR=<folder>, the window app walks through each Scout screen and writes a
// picture of each to <folder>/shots. tools/screenshots.py makes the folder: game/ (with schema.json), old-game/ (no
// schema.json), new-game/ (schema version 2), places/ (a game app to find), save.sav and settings/. The tour sets the state of the screens as a
// player's clicks would and draws them with the same code; it is the manual check of seam 2 made repeatable.
// Copyright (C) 2026 Bosman Editor authors. GPL v3 or later (LICENSE).
#include "tour.h"

#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <functional>
#include <sstream>
#include <vector>

#include "scout.h"
#include "names.h"
#include "scout_util.h"
#include "theme.h"

extern "C" {
#include "delete.h"
#include "edit.h"
#include "files.h"
#include "search.h"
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

// The edit script (BOSMAN_UI_SCRIPT=<file>): the window runs one step of the file every few frames, with the code that
// the clicks and the typing of Edit mode run, and writes what each step did to <file>.out. tests/ui_edit_test.py
// checks the window's writes with it, and tools/screenshots.py takes the pictures of the Edit screens with it. Steps:
//   open <schema.json | built-in> save|database <path>   kind player|staff|team   mode scout|edit
//   find <name>   select <row> | first
//   type <field> [text]   move <club row>   check   write [path]   writebox   movebox [text]   tab <name>
//   fields   tip <text>   shot <file.bmp>
// The screens of a database (db_screens.cpp):
//   dbcheck   fix [path]   create player|staff|club [<row to copy>]   cset <table>.<field> [value]   cdone
//   delete   dconfirm   namesbox
struct Script {
    std::vector<std::string> lines;
    size_t next = 0;
    std::ofstream out;
    static void step(ScoutApp &a, Script &sc, const std::string &line, std::string &shot);
};

void Script::step(ScoutApp &a, Script &sc, const std::string &line, std::string &shot) {
    std::istringstream in(line);
    std::string cmd, rest;
    in >> cmd;
    std::getline(in, rest);
    while (!rest.empty() && rest[0] == ' ')
        rest.erase(0, 1);
    std::ostream &o = sc.out;
    if (cmd.empty() || cmd[0] == '#') {
        return;
    } else if (cmd == "open") {
        std::istringstream r(rest);
        std::string game, kind, path;
        r >> game >> kind;
        std::getline(r, path);
        while (!path.empty() && path[0] == ' ')
            path.erase(0, 1);
        std::snprintf(a.game_, sizeof a.game_, "%s", game == "built-in" ? "" : game.c_str());
        std::snprintf(a.data_, sizeof a.data_, "%s", path.c_str());
        a.data_is_save_ = kind == "save";
        a.open_files();
        o << (a.opened_ ? "opened " + path : "open refused " + a.open_title_ + ": " + a.open_error_) << "\n";
    } else if (cmd == "mode") {
        a.mode_ = rest == "edit" && a.opened_ ? 1 : 0;
        o << "mode " << a.mode_ << "\n";
    } else if (cmd == "kind") {
        a.set_kind(search_kind_from_name(rest.c_str()));
        o << "kind " << a.kind_ << "\n";
    } else if (cmd == "find") {
        std::snprintf(a.find_, sizeof a.find_, "%s", rest.c_str());
        a.run_from_panel(true);
        o << "found " << (a.has_result_ ? a.result_.found : 0) << "\n";
    } else if (cmd == "select") {
        a.selected_ = rest == "first" ? Tour::first(a, 0) : std::strtol(rest.c_str(), nullptr, 10);
        a.drawer_row_ = a.selected_;
        a.load_form();
        o << "form " << a.form_.size() << (a.form_error_.empty() ? "" : " " + a.form_error_) << "\n";
    } else if (cmd == "tab") {
        static const char *const NAMES[] = {"ability", "attributes", "positions", "contract", "club"};
        for (int k = 0; k < 5; k++)
            if (rest == NAMES[k])
                a.edit_tab_ = k;
    } else if (cmd == "type") {
        // "type <field> <text>", or "type <table>.<field> <text>" where two tables of the form have the field.
        std::string field = rest.substr(0, rest.find(' ')), text, table;
        if (field.find('.') != std::string::npos && field.find('.') == field.rfind('.') &&
            field.find('/') == std::string::npos) {
            table = field.substr(0, field.find('.'));
            field = field.substr(field.find('.') + 1);
        }
        if (rest.find(' ') != std::string::npos)
            text = rest.substr(rest.find(' ') + 1);
        a.load_form();
        int at = -1;
        int found = 0;
        for (int i = 0; i < (int)a.form_.size(); i++)
            if (field == a.form_[i].field && (table.empty() || table == a.form_[i].table)) {
                at = i;
                found++;
            }
        if (at < 0 || found > 1) {
            o << (found > 1 ? "two fields " : "no field ") << field << "\n";
            return;
        }
        a.form_set(at, text);
        o << "pending " << a.edits_.size() << " invalid " << a.typed_.size() << "\n";
        if (a.typed_.count(a.field_key(a.form_[at]))) {
            std::string why;
            a.form_valid(a.form_[at], trim(text.c_str()), why);
            o << "invalid-why " << why << "\n";
        }
        for (const ScoutApp::Pending &p : a.edits_)
            if (p.table == a.form_[at].table && p.row == a.form_[at].row && p.field == a.form_[at].field)
                o << "change " << p.table << "\t" << p.row << "\t" << p.field << "\t" << p.value << "\n";
    } else if (cmd == "quit") {
        // As the window's close button: with changes not written the app asks first.
        bool ok = a.may_quit();
        o << (ok ? "quit ok" : "quit asks") << "\n";
        a.leave_ = 0;
        a.leave_open_ = false;
    } else if (cmd == "move") {
        a.load_form();
        a.add_move(std::strtol(rest.c_str(), nullptr, 10));
        o << "moves " << a.moves_.size() << "\n";
    } else if (cmd == "check") {
        if (a.check_edits()) {
            o << "check ok\n";
            std::istringstream notes(a.check_notes_);
            std::string n;
            while (std::getline(notes, n))
                o << "note " << n << "\n";
        } else {
            o << "check refused " << a.check_error_ << "\n";
        }
    } else if (cmd == "write") {
        if (a.write_edits(rest))
            o << "written " << a.written_ << "\n";
        else
            o << "refused " << a.write_error_ << "\n";
    } else if (cmd == "writebox") {
        a.check_edits();
        std::snprintf(a.write_target_, sizeof a.write_target_, "%s",
                      rest.empty() ? a.default_target().c_str() : rest.c_str());
        a.written_.clear();
        a.write_error_.clear();
        a.write_open_ = true;
    } else if (cmd == "movebox") {
        std::snprintf(a.move_find_, sizeof a.move_find_, "%s", rest.c_str());
        a.move_open_ = true;
    } else if (cmd == "close") {
        a.close_popups_ = true;
    } else if (cmd == "fields") {
        a.load_form();
        for (const edit_field &f : a.form_)
            o << "field " << f.table << " " << f.row << " " << f.field << " " << f.value << (f.locked[0] ? " locked" : "")
              << "\n";
    } else if (cmd == "dbcheck") {
        // As the Check database button.
        bool ran = a.run_db_check();
        a.dbcheck_open_ = true;
        if (ran) {
            o << "dbcheck faults " << a.dbcheck_faults_.size() << " fixable " << a.dbcheck_fixable_ << "\n";
            std::istringstream report(a.dbcheck_text_);
            std::string r;
            while (std::getline(report, r))
                o << "report " << r << "\n";
        } else {
            o << "dbcheck refused " << a.dbcheck_error_ << "\n";
        }
    } else if (cmd == "fix") {
        // As Fix and write a new folder in the check box, to rest (or the box's default folder).
        if (a.fix_database(rest.empty() ? std::string(a.fix_target_) : rest)) {
            o << "fixed " << a.fixed_ << "\n";
            std::istringstream fixes(a.fix_lines_);
            std::string r;
            while (std::getline(fixes, r))
                o << "fixline " << r << "\n";
        } else {
            o << (a.fix_nothing_ ? "fix nothing" : "fix refused " + a.fix_error_) << "\n";
        }
    } else if (cmd == "create") {
        std::istringstream r(rest);
        std::string kind;
        long from = -1;
        r >> kind >> from;
        int k = kind == "player" ? EDIT_CREATE_PLAYER : kind == "staff" ? EDIT_CREATE_STAFF
                : kind == "club" ? EDIT_CREATE_CLUB : 0;
        if (!k) {
            o << "unknown kind " << kind << "\n";
            return;
        }
        a.open_create(k, from);
        o << "create box " << kind << " " << from << "\n";
        if (!a.create_error_.empty())
            o << "create box says " << a.create_error_ << "\n";
    } else if (cmd == "cset") {
        // A value typed or chosen in the create box.
        std::string key = rest.substr(0, rest.find(' ')), value;
        if (rest.find(' ') != std::string::npos)
            value = rest.substr(rest.find(' ') + 1);
        a.create_set(key, value);
        o << "cset " << key << "\n";
    } else if (cmd == "cdone") {
        // The box's Create button.
        if (a.create_done()) {
            a.close_popups_ = true;
            o << "creates " << a.creates_.size() << "\n";
        } else {
            o << "create refused " << a.create_error_ << "\n";
        }
    } else if (cmd == "delete") {
        // The trash button on the drawer's band: the delete box with every check of the delete.
        a.load_form();
        a.open_delete();
        if (a.delete_error_.empty()) {
            o << "delete box\n";
            std::istringstream notes(a.delete_notes_);
            std::string n;
            while (std::getline(notes, n))
                o << "dnote " << n << "\n";
        } else {
            o << "delete box refused " << a.delete_error_ << "\n";
        }
    } else if (cmd == "dconfirm") {
        // The box's Delete button: only when the box let it.
        if (a.delete_error_.empty())
            a.delete_done();
        a.close_popups_ = true;
        o << "deletes " << a.deletes_.size() << "\n";
        if (!a.deletes_.empty())
            o << "dchange " << a.deletes_.back().who << ": " << a.deletes_.back().what << "\n";
    } else if (cmd == "namesbox") {
        a.open_names();
    } else if (cmd == "nset") {
        // A name typed in the names box: first, second or common, then the text (none for an empty box).
        std::string which = rest.substr(0, rest.find(' ')), value;
        if (rest.find(' ') != std::string::npos)
            value = rest.substr(rest.find(' ') + 1);
        int k = which == "first" ? NAMES_FIRST : which == "second" ? NAMES_SECOND : which == "common" ? NAMES_COMMON : -1;
        if (k < 0) {
            o << "unknown nset " << which << "\n";
        } else {
            std::snprintf(a.names_buf_[k], sizeof a.names_buf_[k], "%s", value.c_str());
            o << "nset " << which << "\n";
        }
    } else if (cmd == "nsave") {
        // The names box's Save names button.
        std::string why;
        if (a.names_save(why)) {
            a.close_popups_ = true;
            o << "names saved\n";
        } else {
            o << "names refused " << why << "\n";
        }
    } else if (cmd == "tip") {
        theme::forced_tip = rest;
    } else if (cmd == "shot") {
        shot = rest;
    } else {
        o << "unknown " << cmd << "\n";
    }
    o.flush();
}

bool script_frame(ScoutApp &app, const std::string &file, long frame, std::string &shot) {
    static Script sc;
    static bool loaded = false;
    shot.clear();
    if (!loaded) {
        loaded = true;
        std::ifstream f(file);
        std::string line;
        while (std::getline(f, line)) {
            if (!line.empty() && line.back() == '\r')
                line.pop_back();
            sc.lines.push_back(line);
        }
        sc.out.open(file + ".out");
    }
    // A step every fourth frame, after 30 frames in which the window gets its place and its scale on the screen: the
    // screens settle in between, and a picture shows the frame after the steps.
    if (frame < 30 || frame % 4 != 0)
        return true;
    if (sc.next >= sc.lines.size()) {
        sc.out << "end\n";
        sc.out.flush();
        return false;
    }
    Script::step(app, sc, sc.lines[sc.next++], shot);
    return true;
}
