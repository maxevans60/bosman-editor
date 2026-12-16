// Scout mode in the window. See scout.h.
// Copyright (C) 2026 Bosman Editor authors. GPL v3 or later (LICENSE).
#include "scout.h"

#include <algorithm>
#include <cctype>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "imgui.h"
#include "imgui_internal.h" // the column order of a table, and setting its sort for a saved search
#include "labels.h"
#include "scout_util.h"
#include "theme.h"

extern "C" {
#include "files.h"
#include "gamefind.h"
#include "json.h"
#include "scoutlist.h"
#include "squash.h"
#include "version.h"
}

static void json_text(std::string &out, const std::string &s) {
    out += '"';
    for (unsigned char c : s) {
        if (c == '"' || c == '\\') {
            out += '\\';
            out += (char)c;
        } else if (c < 0x20) {
            char u[8];
            std::snprintf(u, sizeof u, "\\u%04x", c);
            out += u;
        } else {
            out += (char)c;
        }
    }
    out += '"';
}

// Splits "column op value" with the core's own rule, for a saved search shown in the filter rows. OPS is in the
// order of the core's operators (OP_EQ to OP_HAS).
static bool split_filter(const std::string &text, std::string &column, int &op, std::string &value) {
    size_t len = 0, op_len = 0;
    if (search_filter_split(text.c_str(), &len, &op, &op_len))
        return false;
    column = text.substr(0, len);
    value = text.substr(len + op_len);
    return true;
}

ScoutApp::Opened::~Opened() {
    if (data_open)
        dataset_close(&d);
    if (schema_loaded)
        schema_free(&s);
}

ScoutApp::ScoutApp() {}

ScoutApp::~ScoutApp() {
    free_results();
    saved_list_free(&saved_);
}

// Settings of the window: the last game folder and file.

void ScoutApp::load_window_settings() {
    settings_loaded_ = true;
    if (settings.empty())
        return;
    char *path = path_join(settings.c_str(), "window.json");
    size_t size = 0;
    char why[256];
    unsigned char *text = path ? read_file(path, &size, why, sizeof why) : nullptr;
    std::free(path);
    if (!text)
        return;
    json_value *root = json_parse((const char *)text, size, why, sizeof why);
    std::free(text);
    if (!root)
        return;
    const char *game = json_string(json_get(root, "game_folder"));
    const char *data = json_string(json_get(root, "open"));
    int is_save = 1;
    if (game)
        std::snprintf(game_, sizeof game_, "%s", game);
    if (data)
        std::snprintf(data_, sizeof data_, "%s", data);
    if (json_int(json_get(root, "open_is_save"), &is_save))
        data_is_save_ = is_save ? 1 : 0;
    int sound = 1;
    if (json_int(json_get(root, "sound"), &sound))
        theme::muted = sound == 0;
    const char *csv = json_string(json_get(root, "csv_folder"));
    if (csv)
        last_csv_folder_ = csv;
    const char *list = json_string(json_get(root, "list_folder"));
    if (list)
        last_list_folder_ = list;
    json_free(root);
}

void ScoutApp::find_game() {
    game_looked_ = true;
    char *found = game_find();
    found_game_ = found ? found : "";
    std::free(found);
    // A game in the field that still holds a schema stays: the player chose it. Else the game found takes its place.
    if (!game_[0] || !schema_game_has(game_))
        std::snprintf(game_, sizeof game_, "%s", found_game_.c_str());
    game_noted_ = "\x01"; // note_game looks again
}

void ScoutApp::note_game() {
    std::string game = trim(game_);
    if (game == game_noted_)
        return;
    game_noted_ = game;
    game_note_more_.clear();
    if (game.empty()) {
        game_note_kind_ = 1;
        game_note_ = "Using the built-in schema of Bosman Edition " BOSMAN_BUILTIN_GAME_RELEASE;
        if (found_game_.empty())
            game_note_more_ = "The app found no game on this computer. Choose the game to read its own schema.";
    } else if (schema_game_has(game.c_str())) {
        game_note_kind_ = 0;
        if (game == found_game_) {
            game_note_ = "Found the game: " + base_name(game);
            game_note_more_ = folder_of(game);
        } else {
            game_note_ = "The app reads the schema of this game";
        }
    } else {
        game_note_kind_ = 2;
        game_note_ = "No schema.json here";
        game_note_more_ = "Clear the field to use the built-in schema of Bosman Edition " BOSMAN_BUILTIN_GAME_RELEASE ".";
    }
}

void ScoutApp::store_window_settings() {
    if (settings.empty())
        return;
    char why[512];
    if (make_folders(settings.c_str(), why, sizeof why))
        return;
    std::string text = "{\n  \"game_folder\": ";
    json_text(text, game_);
    text += ",\n  \"open\": ";
    json_text(text, data_);
    text += ",\n  \"open_is_save\": ";
    text += data_is_save_ ? "1" : "0";
    text += ",\n  \"sound\": ";
    text += theme::muted ? "0" : "1";
    text += ",\n  \"csv_folder\": ";
    json_text(text, last_csv_folder_);
    text += ",\n  \"list_folder\": ";
    json_text(text, last_list_folder_);
    text += "\n}\n";
    char *path = path_join(settings.c_str(), "window.json");
    char *tmp = path_join(settings.c_str(), "window.json.new");
    FILE *f = tmp ? open_write(tmp) : nullptr;
    if (f) {
        bool ok = std::fwrite(text.data(), 1, text.size(), f) == text.size();
        ok = std::fclose(f) == 0 && ok;
        if (!ok || replace_file(tmp, path))
            remove_file(tmp);
    }
    std::free(path);
    std::free(tmp);
}

// The open screen

void ScoutApp::dropped(const std::string &path) {
    if (opened_) {
        csv_error_ = "Click Open first, then drop the file again.";
        return;
    }
    int kind = path_kind(path.c_str());
    char *marker;
    open_error_.clear();
    open_title_.clear();
    if ((kind == PATH_FOLDER && ends_with_nocase(path, ".app")) || (kind == PATH_FILE && is_appimage(path.c_str())) ||
        (kind == PATH_FOLDER && schema_game_has(path.c_str()))) {
        std::snprintf(game_, sizeof game_, "%s", path.c_str());
    } else if (kind == PATH_FOLDER && (marker = find_in_folder(path.c_str(), "index.dat")) != nullptr) {
        std::free(marker);
        std::snprintf(data_, sizeof data_, "%s", path.c_str());
        data_is_save_ = 0;
    } else if (kind == PATH_FILE && ends_with_nocase(path, ".sav")) {
        std::snprintf(data_, sizeof data_, "%s", path.c_str());
        data_is_save_ = 1;
    } else if (kind == PATH_FILE && ends_with_nocase(path, "schema.json")) {
        std::snprintf(game_, sizeof game_, "%s", path.c_str());
    } else {
        open_title_ = "This is not a file the app opens";
        open_error_ = "Drop the game (its app, AppImage or folder), a .sav file or a database folder.";
    }
}

void ScoutApp::open_files() {
    open_title_.clear();
    open_error_.clear();
    std::string game = trim(game_), data = trim(data_);
    if (data.empty()) {
        open_title_ = data_is_save_ ? "Choose a saved game" : "Choose a database folder";
        open_error_.clear();
        return;
    }
    free_results();
    opened_.reset();
    drop_edits(); // the changes of Edit mode belong to the file they were made in
    std::unique_ptr<Opened> o(new Opened());
    char err[2048];
    // No game: the schema built into the app. A game's own schema always comes first.
    int code = game.empty() ? schema_load_builtin(&o->s, err, sizeof err) : schema_load(game.c_str(), &o->s, err, sizeof err);
    if (code != SCHEMA_OK) {
        open_title_ = code == SCHEMA_MISSING ? "There is no schema.json in this game"
                      : code == SCHEMA_NEWER ? "This game needs a later Bosman Editor"
                                             : "The schema file cannot be read";
        open_error_ = err;
        return;
    }
    o->schema_loaded = true;
    int failed = data_is_save_ ? dataset_open_save(&o->d, &o->s, data.c_str(), err, sizeof err)
                               : dataset_open_database(&o->d, &o->s, data.c_str(), err, sizeof err);
    if (failed) {
        open_title_ = data_is_save_ ? "The save cannot be read" : "The database cannot be read";
        open_error_ = err;
        return;
    }
    o->data_open = true;
    builtin_open_ = game.empty();
    opened_ = std::move(o);
    opens_++;
    opened_name_ = base_name(data);
    store_window_settings();
    count_kinds();
    refresh_saved();
    set_kind(SEARCH_PLAYER);
}

// The rows of each kind, for the counts beside Players, Staff and Teams.
void ScoutApp::count_kinds() {
    for (int k = 0; k < 3; k++) {
        kind_total_[k] = -1;
        search s{};
        search_column *cols = nullptr;
        int count = 0;
        search_result r{};
        char err[512];
        if (search_open(&s, &opened_->d, (search_kind)k, err, sizeof err) ||
            search_columns_parse(&s, "name", &cols, &count, err, sizeof err))
            continue;
        if (search_run(&s, cols, count, nullptr, 0, "", 1, &r, err, sizeof err) == 0) {
            kind_total_[k] = r.total;
            search_result_free(&r);
        }
        search_columns_free(cols, count);
    }
}

// Searches

void ScoutApp::free_results() {
    if (has_result_)
        search_result_free(&result_);
    has_result_ = false;
    search_columns_free(cols_, col_count_);
    cols_ = nullptr;
    col_count_ = shown_ = 0;
    search_columns_free(all_cols_, all_count_);
    all_cols_ = nullptr;
    all_count_ = 0;
    search_columns_free(hidden_cols_, hidden_count_);
    hidden_cols_ = nullptr;
    hidden_count_ = 0;
    search_ok_ = false;
}

std::string ScoutApp::columns_text() {
    switch (preset_) {
    case PRESET_HIDDEN: return "hidden";
    case PRESET_SAVED: return saved_columns_;
    case PRESET_ALL: {
        if (show_unknown_ || !opened_)
            return "all";
        // Every value with a known meaning: the list in the order of "all".
        search s{};
        search_column *cols = nullptr;
        int count = 0;
        char err[512];
        std::string list;
        if (search_open(&s, &opened_->d, (search_kind)kind_, err, sizeof err) == 0 &&
            search_columns_all(&s, &cols, &count, err, sizeof err) == 0) {
            for (int c = 0; c < count; c++)
                if (!column_unknown(cols[c].name))
                    list += (list.empty() ? "" : ",") + std::string(cols[c].name);
            search_columns_free(cols, count);
        }
        return list.empty() ? "all" : list;
    }
    default: return usual_columns();
    }
}

// USUAL_COLUMNS of the kind, with the staff record's wage where the file has no contracts.
std::string ScoutApp::usual_columns() {
    std::string list = USUAL_COLUMNS[kind_];
    search s{};
    char err[512];
    if (!opened_ || search_open(&s, &opened_->d, (search_kind)kind_, err, sizeof err) != 0)
        return list;
    search_column c;
    if (search_column_parse(&s, "contract.wage", &c, err, sizeof err) == 0) {
        search_column_free(&c);
        return list;
    }
    size_t at = list.find("contract.wage");
    if (at != std::string::npos)
        list.replace(at, 13, "wage");
    return list;
}

void ScoutApp::set_kind(int kind) {
    kind_ = kind;
    saved_message_.clear();
    saved_error_.clear();
    filters_.clear();
    preset_ = PRESET_DEFAULT;
    limit_ = 0;
    run_sort_.clear();
    ticked_.clear();
    selected_ = -1;
    drawer_row_ = -1; // the drawer does not slide out with a row of the other kind
    drawer_find_[0] = 0;
    find_[0] = 0;
    active_saved_.clear();
    compare_open_ = false;
    column_key_.clear();
    run_from_panel();
}

void ScoutApp::run_from_panel(bool keep_sort) {
    // Other columns: the sort of the last search may name a column the table no longer shows, so it stops.
    if (!keep_sort && columns_text() != run_columns_)
        run_sort_.clear();
    csv_message_.clear();
    csv_error_.clear();
    run_where_.clear();
    for (const FilterRow &f : filters_) {
        std::string column = trim(f.column), value = trim(f.value);
        if (column.empty() || (value.empty() && !f.saved)) // a row still being filled in
            continue;
        run_where_.push_back(column + OPS[f.op].sign + value);
    }
    std::string name = trim(find_);
    if (!name.empty())
        run_where_.push_back("name~" + name);
    active_saved_.clear();
    run_columns_ = columns_text();
    run_limit_ = limit_ > 0 ? limit_ : -1;
    execute();
}

void ScoutApp::execute() {
    free_results();
    search_error_.clear();
    if (!opened_)
        return;
    char err[2048];
    if (search_open(&search_, &opened_->d, (search_kind)kind_, err, sizeof err)) {
        search_error_ = err;
        return;
    }
    search_ok_ = true;
    if (search_columns_all(&search_, &all_cols_, &all_count_, err, sizeof err)) {
        all_cols_ = nullptr;
        all_count_ = 0;
    }
    all_index_.clear();
    for (int c = 0; c < all_count_; c++)
        all_index_[all_cols_[c].name] = c;
    if (kind_ != SEARCH_TEAM && search_columns_parse(&search_, "hidden", &hidden_cols_, &hidden_count_, err,
                                                     sizeof err)) {
        hidden_cols_ = nullptr;
        hidden_count_ = 0;
    }
    if (search_columns_parse(&search_, run_columns_.c_str(), &cols_, &col_count_, err, sizeof err)) {
        search_error_ = std::string("Columns: ") + err;
        cols_ = nullptr;
        col_count_ = 0;
        return;
    }
    shown_ = col_count_;
    std::vector<search_filter> filters(run_where_.size() + 1);
    int filter_count = 0;
    for (size_t i = 0; i < run_where_.size(); i++) {
        if (search_filter_parse(&search_, run_where_[i].c_str(), &cols_, &col_count_, &filters[filter_count], err,
                                sizeof err)) {
            char head[64];
            std::snprintf(head, sizeof head, "Filter %d: ", (int)i + 1);
            search_error_ = head + std::string(err);
            break;
        }
        filter_count++;
    }
    if (search_error_.empty()) {
        int code = search_run(&search_, cols_, col_count_, filters.data(), filter_count, run_sort_.c_str(),
                              run_limit_, &result_, err, sizeof err);
        if (code)
            search_error_ = err;
        else
            has_result_ = true;
    }
    for (int i = 0; i < filter_count; i++)
        search_filter_free(&filters[i]);
    number_.assign(shown_, false);
    labels_.assign(shown_, std::string());
    std::string key;
    for (int c = 0; c < shown_; c++) {
        number_[c] = search_column_is_number(&search_, &cols_[c]) != 0;
        labels_[c] = column_label(cols_[c].name);
        key += cols_[c].name;
        key += ',';
    }
    // A row that the new results do not show is no longer selected or ticked.
    auto shown_now = [this](long row) {
        return has_result_ && std::find(result_.rows, result_.rows + result_.row_count, row) !=
                                  result_.rows + result_.row_count;
    };
    if (selected_ >= 0 && !shown_now(selected_))
        selected_ = -1;
    ticked_.erase(std::remove_if(ticked_.begin(), ticked_.end(), [&](long r) { return !shown_now(r); }),
                  ticked_.end());
    if (key != column_key_) {
        // New columns: a new table, with the sort of the search set on it.
        column_key_ = key;
        generation_++;
        pending_sort_ = run_sort_;
        apply_sort_ = true;
        display_order_.clear();
        enabled_.clear();
    }
}

std::vector<int> ScoutApp::shown_order() const {
    std::vector<int> order;
    if ((int)display_order_.size() != shown_ || (int)enabled_.size() != shown_) {
        for (int c = 0; c < shown_; c++)
            order.push_back(c);
        return order;
    }
    std::vector<std::pair<int, int>> by;
    for (int c = 0; c < shown_; c++)
        if (enabled_[c])
            by.push_back({display_order_[c], c});
    std::sort(by.begin(), by.end());
    for (auto &p : by)
        order.push_back(p.second);
    return order;
}

std::string ScoutApp::shown_columns_list() const {
    std::vector<int> order = shown_order();
    bool natural = (int)order.size() == shown_;
    for (int i = 0; natural && i < (int)order.size(); i++)
        natural = order[i] == i;
    if (natural)
        return run_columns_ == "default" ? std::string() : run_columns_;
    std::string list;
    for (int c : order) {
        if (!list.empty())
            list += ',';
        list += cols_[c].name;
    }
    return list;
}

std::string ScoutApp::row_label(long row) {
    char label[512];
    dataset_label(&opened_->d, search_.table, row, label, sizeof label);
    if (!label[0])
        std::snprintf(label, sizeof label, "Row %ld", row);
    return label;
}

// Saved searches

void ScoutApp::refresh_saved(bool counts) {
    saved_list_free(&saved_);
    saved_error_.clear();
    if (settings.empty()) {
        saved_error_ = "The system gives the app no settings folder, so it cannot keep searches.";
        return;
    }
    char err[2048];
    if (saved_load(settings.c_str(), &saved_, err, sizeof err))
        saved_error_ = err;
    if (counts)
        saved_counts_.clear();
    saved_found_.assign(saved_.count, -1);
    for (int i = 0; opened_ && i < saved_.count; i++) {
        auto it = saved_counts_.find(saved_.items[i].name);
        if (it == saved_counts_.end())
            it = saved_counts_.emplace(saved_.items[i].name, count_saved(saved_.items[i])).first;
        saved_found_[i] = it->second;
    }
}

// The rows a saved search finds in the open file now, or -1 when it does not run.
long ScoutApp::count_saved(const saved_search &q) {
    search s{};
    search_column *cols = nullptr;
    int count = 0;
    char err[1024];
    if (search_open(&s, &opened_->d, (search_kind)q.kind, err, sizeof err) ||
        search_columns_parse(&s, q.columns ? q.columns : "default", &cols, &count, err, sizeof err))
        return -1;
    std::vector<search_filter> filters(q.where_count + 1);
    int made = 0;
    bool ok = true;
    for (int k = 0; k < q.where_count && ok; k++) {
        ok = search_filter_parse(&s, q.where[k], &cols, &count, &filters[made], err, sizeof err) == 0;
        if (ok)
            made++;
    }
    long found = -1;
    search_result r{};
    if (ok && search_run(&s, cols, count, filters.data(), made, "", 1, &r, err, sizeof err) == 0) {
        found = r.found;
        search_result_free(&r);
    }
    for (int k = 0; k < made; k++)
        search_filter_free(&filters[k]);
    search_columns_free(cols, count);
    return found;
}

void ScoutApp::save_search(bool replace) {
    saved_message_.clear();
    saved_error_.clear();
    char err[2048];
    std::string name = trim(save_name_);
    if (saved_name_check(name.c_str(), err, sizeof err)) {
        saved_error_ = err;
        return;
    }
    if (!has_result_) {
        saved_error_ = "The search does not run, so it cannot be saved.";
        return;
    }
    saved_list list{};
    if (settings.empty() || saved_load(settings.c_str(), &list, err, sizeof err)) {
        saved_error_ = settings.empty() ? "The app has no settings folder." : err;
        return;
    }
    if (saved_find(&list, name.c_str()) >= 0 && !replace) {
        saved_list_free(&list);
        confirm_replace_ = true; // draw_modals asks
        return;
    }
    std::vector<char *> where;
    for (std::string &w : run_where_)
        where.push_back(&w[0]);
    std::string columns = shown_columns_list();
    saved_search one{};
    one.name = &name[0];
    one.kind = kind_;
    one.where = where.empty() ? nullptr : where.data();
    one.where_count = (int)where.size();
    one.columns = columns.empty() ? nullptr : &columns[0];
    one.sort = run_sort_.empty() ? nullptr : &run_sort_[0];
    one.limit = run_limit_;
    if (saved_change(settings.c_str(), &one, nullptr, nullptr, err, sizeof err))
        saved_error_ = err;
    else
        saved_message_ = "Saved \"" + name + "\".";
    saved_list_free(&list);
    refresh_saved();
}

void ScoutApp::run_saved(const std::string &name) {
    refresh_saved(false);
    int at = saved_find(&saved_, name.c_str());
    if (at < 0) {
        saved_error_ = "No saved search is called \"" + name + "\" now.";
        return;
    }
    const saved_search &q = saved_.items[at];
    kind_ = q.kind;
    filters_.clear();
    for (int k = 0; k < q.where_count; k++) {
        FilterRow f;
        std::string column, value;
        if (!split_filter(q.where[k], column, f.op, value)) {
            column = q.where[k];
            f.op = 0;
        }
        std::snprintf(f.column, sizeof f.column, "%s", column.c_str());
        std::snprintf(f.value, sizeof f.value, "%s", value.c_str());
        f.saved = true;
        filters_.push_back(f);
    }
    // The columns as saved. The window's usual set and "hidden" show as those sets; any other list, "default" and
    // "all" stay as saved, so that the window shows what --run-search prints.
    std::string columns = q.columns ? q.columns : "default";
    // The usual columns, in any form a save or a database gave them: the contract's wage or the record's, and the
    // lists of the window before slice 7. They open as the usual columns of this file.
    std::string usual = USUAL_COLUMNS[kind_], record = usual;
    size_t cw = record.find("contract.wage");
    if (cw != std::string::npos)
        record.replace(cw, 13, "wage");
    static const char *const BEFORE[] = {"name,age,nation,club,current_ability,potential_ability,value",
                                         "name,age,nation,club,current_ability,potential_ability,wage",
                                         "name,nation,division,reputation"};
    bool is_usual = columns == usual || columns == record || columns == BEFORE[kind_];
    preset_ = is_usual ? PRESET_DEFAULT : columns == "hidden" ? PRESET_HIDDEN : PRESET_SAVED;
    saved_columns_ = preset_ == PRESET_SAVED ? columns : std::string();
    limit_ = q.limit > 0 ? (int)std::min(q.limit, 1000000L) : 0;
    run_sort_ = q.sort ? q.sort : "";
    ticked_.clear();
    selected_ = -1;
    drawer_row_ = -1;
    find_[0] = 0;
    compare_open_ = false;
    column_key_.clear(); // a new table, so that the saved sort shows on its headings
    std::snprintf(save_name_, sizeof save_name_, "%s", name.c_str());
    run_columns_ = columns_text(); // the saved sort stays with the saved columns
    run_from_panel(true);
    if (!search_error_.empty())
        search_error_ = "The saved search \"" + name + "\": " + search_error_;
    else
        active_saved_ = name;
}

void ScoutApp::delete_saved(const std::string &name) {
    saved_message_.clear();
    saved_error_.clear();
    char err[2048];
    int removed = 0;
    if (saved_change(settings.c_str(), nullptr, name.c_str(), &removed, err, sizeof err))
        saved_error_ = err;
    else
        saved_message_ = removed ? "Deleted \"" + name + "\"." : "\"" + name + "\" was deleted already.";
    refresh_saved();
}

// CSV

void ScoutApp::export_csv(const std::string &given, bool replace) {
    csv_message_.clear();
    csv_error_.clear();
    std::string path = given;
    if (!ends_with_nocase(path, ".csv"))
        path += ".csv";
    char err[2048];
    if (search_csv_path_check(path.c_str(), trim(data_).c_str(), err, sizeof err)) {
        csv_error_ = err;
        return;
    }
    if (!replace && path_kind(path.c_str()) != PATH_NONE) {
        csv_path_ = path;
        csv_is_compare_ = false;
        csv_is_list_ = false;
        confirm_csv_ = true;
        return;
    }
    FILE *f = open_write(path.c_str());
    if (!f) {
        csv_error_ = path + " cannot be written: " + std::strerror(errno) + ".";
        return;
    }
    std::vector<search_column> shown;
    for (int c : shown_order())
        shown.push_back(cols_[c]); // a copy that points to the same names: search_print does not free it
    search_print(f, &search_, shown.data(), (int)shown.size(), &result_, TABLE_CSV);
    bool ok = !std::ferror(f);
    ok = std::fclose(f) == 0 && ok;
    if (!ok) {
        csv_error_ = path + " cannot be written.";
        return;
    }
    last_csv_folder_ = folder_of(path);
    store_window_settings();
    char msg[256];
    std::snprintf(msg, sizeof msg, "%ld rows written to ", result_.row_count);
    csv_message_ = msg + base_name(path);
}


// The two rows of the compare view in the CSV format of --compare --format csv, with the values the window lists
// (without the fields of no known meaning while they are hidden).
void ScoutApp::export_compare_csv(const std::string &given, bool replace) {
    csv_message_.clear();
    csv_error_.clear();
    std::string path = given;
    if (!ends_with_nocase(path, ".csv"))
        path += ".csv";
    char err[2048];
    if (search_csv_path_check(path.c_str(), trim(data_).c_str(), err, sizeof err)) {
        csv_error_ = err;
        return;
    }
    if (!replace && path_kind(path.c_str()) != PATH_NONE) {
        csv_path_ = path;
        csv_is_compare_ = true;
        csv_is_list_ = false;
        confirm_csv_ = true;
        return;
    }
    std::vector<search_column> shown;
    for (int c = 0; c < all_count_; c++)
        if (!hide_column(all_cols_[c].name))
            shown.push_back(all_cols_[c]); // copies that point to the same names
    FILE *f = open_write(path.c_str());
    if (!f) {
        csv_error_ = path + " cannot be written: " + std::strerror(errno) + ".";
        return;
    }
    int failed = search_compare(f, &search_, shown.data(), (int)shown.size(), compare_[0], compare_[1], TABLE_CSV,
                                err, sizeof err);
    bool ok = !std::ferror(f);
    ok = std::fclose(f) == 0 && ok;
    if (failed || !ok) {
        csv_error_ = failed ? std::string(err) : path + " cannot be written.";
        return;
    }
    last_csv_folder_ = folder_of(path);
    store_window_settings();
    csv_message_ = "Written to " + base_name(path);
}

// Scout list: the players of the results in a .pls file that the game's Short List loads (Search, Load).
void ScoutApp::export_list(const std::string &given, bool replace) {
    csv_message_.clear();
    csv_error_.clear();
    std::string path = given;
    if (!ends_with_nocase(path, ".pls"))
        path += ".pls";
    char err[2048];
    if (scoutlist_path_check(path.c_str(), trim(data_).c_str(), err, sizeof err)) {
        csv_error_ = err;
        return;
    }
    if (!replace && path_kind(path.c_str()) != PATH_NONE) {
        csv_path_ = path;
        csv_is_compare_ = false;
        csv_is_list_ = true;
        confirm_csv_ = true;
        return;
    }
    long put = 0;
    if (!opened_ || scoutlist_write(&opened_->d, result_.rows, result_.row_count, path.c_str(), &put, err, sizeof err)) {
        csv_error_ = opened_ ? err : "Open a save first.";
        return;
    }
    last_list_folder_ = folder_of(path);
    store_window_settings();
    char msg[256];
    std::snprintf(msg, sizeof msg, "%ld players written to ", put);
    csv_message_ = msg + base_name(path) + ". In the game: Short List, Search, Load.";
}

bool ScoutApp::hide_column(const char *name) const { return !show_unknown_ && column_unknown(name); }

// Every column of the results in the table's order, shown or not (the Columns menu).
std::vector<int> ScoutApp::shown_order_all() const {
    std::vector<int> order;
    if ((int)display_order_.size() != shown_) {
        for (int c = 0; c < shown_; c++)
            order.push_back(c);
        return order;
    }
    std::vector<std::pair<int, int>> by;
    for (int c = 0; c < shown_; c++)
        by.push_back({display_order_[c], c});
    std::sort(by.begin(), by.end());
    for (auto &p : by)
        order.push_back(p.second);
    return order;
}
