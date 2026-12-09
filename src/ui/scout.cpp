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

extern "C" {
#include "files.h"
#include "json.h"
#include "version.h"
}

static const ImVec4 RED(1.0f, 0.55f, 0.45f, 1.0f);
static const ImVec4 GREEN(0.5f, 0.9f, 0.55f, 1.0f);
static const ImVec4 HEAD(0.95f, 0.8f, 0.45f, 1.0f);

// The filter operators: the sign the core takes and the words the screen shows.
static const struct {
    const char *sign, *words;
} OPS[] = {{"=", "is"},          {"!=", "is not"},        {"<", "is less than"}, {"<=", "is at most"},
           {">", "is more than"}, {">=", "is at least"}, {"~", "contains"}};
static const int OP_COUNT = (int)(sizeof OPS / sizeof *OPS);

static const char *const KIND_TITLES[] = {"Players", "Staff", "Teams"};
static const char *const KIND_ROWS[] = {"players", "staff members", "teams"};

static std::string base_name(const std::string &path) {
    std::string p = path;
    while (p.size() > 1 && (p.back() == '/' || p.back() == '\\'))
        p.pop_back();
    size_t cut = p.find_last_of("/\\");
    return cut == std::string::npos ? p : p.substr(cut + 1);
}

static std::string folder_of(const std::string &path) {
    size_t cut = path.find_last_of("/\\");
    return cut == std::string::npos ? std::string() : path.substr(0, cut == 0 ? 1 : cut);
}

static bool ends_with_nocase(const std::string &s, const char *end) {
    size_t m = std::strlen(end);
    if (s.size() < m)
        return false;
    for (size_t i = 0; i < m; i++) {
        char a = s[s.size() - m + i], b = end[i];
        if ((a >= 'A' && a <= 'Z' ? a + 32 : a) != (b >= 'A' && b <= 'Z' ? b + 32 : b))
            return false;
    }
    return true;
}

static std::string trim(const char *s) {
    std::string t = s;
    while (!t.empty() && (t.back() == ' ' || t.back() == '\t' || t.back() == '\n' || t.back() == '\r'))
        t.pop_back();
    size_t i = 0;
    while (i < t.size() && (t[i] == ' ' || t[i] == '\t'))
        i++;
    return t.substr(i);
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
    const char *csv = json_string(json_get(root, "csv_folder"));
    if (csv)
        last_csv_folder_ = csv;
    json_free(root);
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
    text += ",\n  \"csv_folder\": ";
    json_text(text, last_csv_folder_);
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
        csv_error_ = "To open a dropped file, click \"Open another file\" first, then drop it again.";
        return;
    }
    int kind = path_kind(path.c_str());
    char *marker;
    open_error_.clear();
    open_title_.clear();
    if (kind == PATH_FOLDER && (marker = find_in_folder(path.c_str(), "schema.json")) != nullptr) {
        std::free(marker);
        std::snprintf(game_, sizeof game_, "%s", path.c_str());
    } else if (kind == PATH_FOLDER && (marker = find_in_folder(path.c_str(), "index.dat")) != nullptr) {
        std::free(marker);
        std::snprintf(data_, sizeof data_, "%s", path.c_str());
        data_is_save_ = 0;
    } else if (kind == PATH_FILE && ends_with_nocase(path, ".sav")) {
        std::snprintf(data_, sizeof data_, "%s", path.c_str());
        data_is_save_ = 1;
    } else if (kind == PATH_FILE && ends_with_nocase(path, "schema.json")) {
        std::snprintf(game_, sizeof game_, "%s", folder_of(path).c_str());
    } else {
        open_title_ = "This is not a file the app opens";
        open_error_ = "Drop the game folder (it holds schema.json), a saved game (.sav) or a database folder (it "
                      "holds index.dat).";
    }
}

void ScoutApp::open_files() {
    open_title_.clear();
    open_error_.clear();
    std::string game = trim(game_), data = trim(data_);
    if (game.empty()) {
        open_title_ = "Choose the game folder";
        open_error_ = "The app needs the game folder, because its schema.json says where each value is.";
        return;
    }
    if (data.empty()) {
        open_title_ = data_is_save_ ? "Choose a saved game" : "Choose a database folder";
        open_error_ = data_is_save_ ? "Choose the .sav file to search." : "Choose the folder that holds index.dat.";
        return;
    }
    free_results();
    opened_.reset();
    std::unique_ptr<Opened> o(new Opened());
    char err[2048];
    int code = schema_load(game.c_str(), &o->s, err, sizeof err);
    if (code != SCHEMA_OK) {
        open_title_ = code == SCHEMA_MISSING ? "There is no schema.json in this folder"
                      : code == SCHEMA_NEWER ? "This game needs a later Bosman Editor"
                                             : "The schema file cannot be read";
        open_error_ = err;
        if (code == SCHEMA_MISSING)
            open_error_ += " If this is not the folder the game is in, choose that folder.";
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
    opened_ = std::move(o);
    opened_name_ = base_name(data);
    store_window_settings();
    refresh_saved();
    set_kind(SEARCH_PLAYER);
}

void ScoutApp::draw_open() {
    ImGui::TextColored(HEAD, "Bosman Editor %s, Scout mode", BOSMAN_VERSION);
    ImGui::TextWrapped("Scout mode searches the players, staff and teams of a saved game or a database. It only "
                       "reads. It never changes a file.");
    ImGui::Spacing();
    float button = 190.0f;

    ImGui::SeparatorText("1. The game folder");
    ImGui::TextWrapped("The folder of CM 01/02 Bosman Edition %s or later. It holds schema.json, which tells the app "
                       "where each value is in the game's files.",
                       BOSMAN_FIRST_GAME_RELEASE);
    ImGui::SetNextItemWidth(-button);
    ImGui::InputTextWithHint("##game", "the game folder", game_, sizeof game_);
    ImGui::SameLine();
    if (ImGui::Button("Choose the folder...", ImVec2(-1, 0)))
        dialog_.show(FileDialog::CHOOSE_FOLDER, "Choose the game folder (it holds schema.json)", game_, "",
                     "schema.json", [this](const std::string &p) {
                         std::snprintf(game_, sizeof game_, "%s", p.c_str());
                     });
    ImGui::Spacing();

    ImGui::SeparatorText("2. What to open");
    ImGui::RadioButton("A saved game (.sav)", &data_is_save_, 1);
    ImGui::SameLine(0, 30);
    ImGui::RadioButton("A database folder (it holds index.dat)", &data_is_save_, 0);
    ImGui::SetNextItemWidth(-button);
    ImGui::InputTextWithHint("##data", data_is_save_ ? "the saved game" : "the database folder", data_, sizeof data_);
    ImGui::SameLine();
    if (ImGui::Button(data_is_save_ ? "Choose the save..." : "Choose the folder...##db", ImVec2(-1, 0))) {
        std::string start = data_[0] ? std::string(data_) : std::string(game_);
        auto set = [this](const std::string &p) { std::snprintf(data_, sizeof data_, "%s", p.c_str()); };
        if (data_is_save_)
            dialog_.show(FileDialog::OPEN_FILE, "Choose a saved game", start, ".sav", "", set);
        else
            dialog_.show(FileDialog::CHOOSE_FOLDER, "Choose a database folder (it holds index.dat)", start, "",
                         "index.dat", set);
    }
    ImGui::TextDisabled("You can also drop the game folder, a save or a database folder on this window.");
    ImGui::Spacing();
    if (ImGui::Button("Open", ImVec2(160, 0)))
        open_files();
    ImGui::SameLine();
    ImGui::TextDisabled("Reads the file. Nothing is written to it.");

    if (!open_error_.empty()) {
        ImGui::Spacing();
        ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0.30f, 0.12f, 0.10f, 0.6f));
        ImGui::BeginChild("##refusal", ImVec2(0, 0), ImGuiChildFlags_Borders | ImGuiChildFlags_AutoResizeY);
        ImGui::TextColored(RED, "%s", open_title_.c_str());
        ImGui::TextWrapped("%s", open_error_.c_str());
        ImGui::EndChild();
        ImGui::PopStyleColor();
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

std::string ScoutApp::columns_text() const {
    switch (preset_) {
    case PRESET_HIDDEN: return "hidden";
    case PRESET_ALL: return "all";
    case PRESET_SAVED: return saved_columns_;
    default: return "default";
    }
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
    details_.clear();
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
        std::string column = trim(f.column);
        if (column.empty())
            continue;
        run_where_.push_back(column + OPS[f.op].sign + trim(f.value));
    }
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
    std::string key;
    for (int c = 0; c < shown_; c++) {
        number_[c] = search_column_is_number(&search_, &cols_[c]) != 0;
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

// The Scout screen

void ScoutApp::draw_scout() {
    ImGui::TextColored(HEAD, "Bosman Editor %s, Scout mode", BOSMAN_VERSION);
    ImGui::SameLine();
    ImGui::TextDisabled("  %s: %s (only read, never changed)", opened_->d.is_save ? "Save" : "Database",
                        opened_name_.c_str());
    ImGui::SameLine(ImGui::GetWindowWidth() - 200);
    if (ImGui::Button("Open another file", ImVec2(-1, 0))) {
        free_results();
        opened_.reset();
        details_.clear();
        compare_open_ = false;
        return;
    }
    ImGui::Separator();
    ImGui::BeginChild("##panel", ImVec2(400, 0), ImGuiChildFlags_Borders);
    draw_search_panel();
    draw_saved_panel();
    ImGui::EndChild();
    ImGui::SameLine();
    ImGui::BeginChild("##results", ImVec2(0, 0));
    draw_results();
    ImGui::EndChild();
}

void ScoutApp::draw_search_panel() {
    ImGui::SeparatorText("Search for");
    for (int k = 0; k < 3; k++) {
        if (k)
            ImGui::SameLine();
        if (ImGui::RadioButton(KIND_TITLES[k], kind_ == k) && kind_ != k)
            set_kind(k);
    }

    ImGui::SeparatorText("Filters");
    ImGui::TextDisabled("A row shows when it matches every filter.");
    bool enter = false;
    int remove = -1;
    for (int i = 0; i < (int)filters_.size(); i++) {
        FilterRow &f = filters_[i];
        ImGui::PushID(i);
        ImGui::SetNextItemWidth(-140);
        enter |= ImGui::InputTextWithHint("##column", "a column, such as age", f.column, sizeof f.column,
                                          ImGuiInputTextFlags_EnterReturnsTrue);
        ImGui::SameLine();
        if (ImGui::Button("Columns...", ImVec2(-1, 0))) {
            choosing_filter_ = i;
            choose_text_[0] = 0;
            ImGui::OpenPopup("##choose column");
        }
        ImGui::SetItemTooltip("Pick the column from a list.");
        ImGui::SetNextItemWidth(120);
        if (ImGui::BeginCombo("##op", OPS[f.op].words)) {
            for (int k = 0; k < OP_COUNT; k++)
                if (ImGui::Selectable(OPS[k].words, f.op == k))
                    f.op = k;
            ImGui::EndCombo();
        }
        ImGui::SameLine();
        ImGui::SetNextItemWidth(-80);
        enter |= ImGui::InputTextWithHint("##value", "a value", f.value, sizeof f.value,
                                          ImGuiInputTextFlags_EnterReturnsTrue);
        ImGui::SameLine();
        if (ImGui::Button("Remove", ImVec2(-1, 0)))
            remove = i;
        if (ImGui::BeginPopup("##choose column")) {
            ImGui::SetNextItemWidth(260);
            if (ImGui::IsWindowAppearing())
                ImGui::SetKeyboardFocusHere();
            ImGui::InputTextWithHint("##find", "type part of a name", choose_text_, sizeof choose_text_);
            ImGui::BeginChild("##names", ImVec2(260, 320));
            for (int c = 0; c < all_count_; c++) {
                const char *name = all_cols_[c].name;
                if (choose_text_[0] && !std::strstr(name, choose_text_))
                    continue;
                if (ImGui::Selectable(name)) {
                    std::snprintf(filters_[choosing_filter_].column, sizeof f.column, "%s", name);
                    ImGui::CloseCurrentPopup();
                }
            }
            ImGui::EndChild();
            ImGui::TextDisabled("A path such as club.reputation\nworks as well: type it in the box.");
            ImGui::EndPopup();
        }
        ImGui::Spacing();
        ImGui::PopID();
    }
    if (remove >= 0)
        filters_.erase(filters_.begin() + remove);
    if (ImGui::Button("Add a filter"))
        filters_.push_back(FilterRow());
    ImGui::PushTextWrapPos(0);
    ImGui::TextDisabled("\"is\" takes several texts with | between them, such as Italy|Spain. \"contains\" finds "
                        "part of a text. Dates are written 1984-01-31.");
    ImGui::PopTextWrapPos();

    ImGui::SeparatorText("Columns");
    const char *names[] = {"The usual columns", "Hidden values", "Every value", "The columns of the saved search"};
    ImGui::SetNextItemWidth(-1);
    if (ImGui::BeginCombo("##preset", names[preset_])) {
        for (int k = 0; k < 4; k++) {
            if ((k == PRESET_SAVED && saved_columns_.empty()) || (k == PRESET_HIDDEN && kind_ == SEARCH_TEAM))
                continue;
            if (ImGui::Selectable(names[k], preset_ == k))
                preset_ = k;
        }
        ImGui::EndCombo();
    }
    ImGui::PushTextWrapPos(0);
    ImGui::TextDisabled("In the results: click a heading to sort, click it again to turn the order round. Hold "
                        "Shift and click a second heading to sort by both. Drag a heading to move a column. "
                        "Right-click a heading to hide or show columns.");
    ImGui::PopTextWrapPos();

    ImGui::SeparatorText("Rows");
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted("Show at most");
    ImGui::SameLine();
    ImGui::SetNextItemWidth(130);
    if (ImGui::InputInt("##limit", &limit_, 50, 500))
        limit_ = std::max(0, limit_);
    ImGui::SameLine();
    ImGui::TextDisabled("rows (0 shows all)");
    ImGui::Spacing();
    if (ImGui::Button("Search", ImVec2(-1, 0)) || enter)
        run_from_panel();
    if (!search_error_.empty()) {
        ImGui::PushStyleColor(ImGuiCol_Text, RED);
        ImGui::TextWrapped("%s", search_error_.c_str());
        ImGui::PopStyleColor();
    }
}

// Saved searches

void ScoutApp::refresh_saved() {
    saved_list_free(&saved_);
    saved_error_.clear();
    if (settings.empty()) {
        saved_error_ = "The system gives the app no settings folder, so it cannot keep searches.";
        return;
    }
    char err[2048];
    if (saved_load(settings.c_str(), &saved_, err, sizeof err))
        saved_error_ = err;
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
        saved_error_ = "Run a search that works first. A saved search keeps the search the results show.";
        return;
    }
    saved_list list{};
    if (settings.empty() || saved_load(settings.c_str(), &list, err, sizeof err)) {
        saved_error_ = settings.empty() ? "The app has no settings folder." : err;
        return;
    }
    if (saved_find(&list, name.c_str()) >= 0 && !replace) {
        saved_list_free(&list);
        confirm_replace_ = true;
        ImGui::OpenPopup("Replace the saved search?");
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
    refresh_saved();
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
        filters_.push_back(f);
    }
    std::string columns = q.columns ? q.columns : "default";
    preset_ = columns == "default" ? PRESET_DEFAULT : columns == "hidden" ? PRESET_HIDDEN
              : columns == "all"   ? PRESET_ALL
                                   : PRESET_SAVED;
    saved_columns_ = preset_ == PRESET_SAVED ? columns : std::string();
    limit_ = q.limit > 0 ? (int)std::min(q.limit, 1000000L) : 0;
    run_sort_ = q.sort ? q.sort : "";
    ticked_.clear();
    selected_ = -1;
    details_.clear();
    compare_open_ = false;
    column_key_.clear(); // a new table, so that the saved sort shows on its headings
    std::snprintf(save_name_, sizeof save_name_, "%s", name.c_str());
    run_columns_ = columns_text(); // the saved sort stays with the saved columns
    run_from_panel(true);
    if (!search_error_.empty())
        search_error_ = "The saved search \"" + name + "\": " + search_error_;
    else
        saved_message_ = "Ran \"" + name + "\".";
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

void ScoutApp::draw_saved_panel() {
    ImGui::Spacing();
    ImGui::SeparatorText("Saved searches");
    ImGui::PushTextWrapPos(0);
    ImGui::TextDisabled("A saved search keeps what the results show: the kind, the filters, the columns in their "
                        "order, the sort and the row limit. The command line runs it too (--run-search).");
    ImGui::PopTextWrapPos();
    ImGui::SetNextItemWidth(-150);
    ImGui::InputTextWithHint("##save name", "a name for this search", save_name_, sizeof save_name_);
    ImGui::SameLine();
    if (ImGui::Button("Save this search", ImVec2(-1, 0)))
        save_search(false);
    if (ImGui::BeginPopupModal("Replace the saved search?", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        ImGui::Text("A saved search is called \"%s\" already.", trim(save_name_).c_str());
        ImGui::TextUnformatted("Replace it with the search the results show now?");
        if (ImGui::Button("Replace it", ImVec2(140, 0))) {
            ImGui::CloseCurrentPopup();
            confirm_replace_ = false;
            save_search(true);
        }
        ImGui::SameLine();
        if (ImGui::Button("Keep the old one", ImVec2(160, 0))) {
            ImGui::CloseCurrentPopup();
            confirm_replace_ = false;
        }
        ImGui::EndPopup();
    }
    if (!saved_message_.empty())
        ImGui::TextColored(GREEN, "%s", saved_message_.c_str());
    if (!saved_error_.empty()) {
        ImGui::PushStyleColor(ImGuiCol_Text, RED);
        ImGui::TextWrapped("%s", saved_error_.c_str());
        ImGui::PopStyleColor();
    }
    if (!saved_.count && saved_error_.empty())
        ImGui::TextDisabled("No saved searches yet.");
    std::string run, ask_delete;
    for (int i = 0; i < saved_.count; i++) {
        const saved_search &q = saved_.items[i];
        ImGui::PushID(i);
        if (ImGui::Button("Run"))
            run = q.name;
        ImGui::SetItemTooltip("Run this search again.");
        ImGui::SameLine();
        if (ImGui::Button("Delete"))
            ask_delete = q.name;
        ImGui::SameLine();
        ImGui::AlignTextToFramePadding();
        ImGui::Text("%s", q.name);
        ImGui::SameLine();
        ImGui::TextDisabled("(%s)", KIND_ROWS[q.kind]);
        if (ImGui::IsItemHovered()) {
            std::string tip;
            for (int k = 0; k < q.where_count; k++)
                tip += std::string(k ? " and " : "Where ") + q.where[k];
            if (tip.empty())
                tip = "No filters";
            tip += std::string("\nColumns: ") + (q.columns ? q.columns : "the usual columns");
            tip += std::string("\nSort: ") + (q.sort ? q.sort : "row order");
            ImGui::SetTooltip("%s", tip.c_str());
        }
        ImGui::PopID();
    }
    if (!run.empty())
        run_saved(run);
    if (!ask_delete.empty()) {
        confirm_delete_ = ask_delete;
        ImGui::OpenPopup("Delete the saved search?");
    }
    if (ImGui::BeginPopupModal("Delete the saved search?", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        ImGui::Text("Delete \"%s\"? The searches you see now stay as they are.", confirm_delete_.c_str());
        if (ImGui::Button("Delete it", ImVec2(140, 0))) {
            ImGui::CloseCurrentPopup();
            delete_saved(confirm_delete_);
        }
        ImGui::SameLine();
        if (ImGui::Button("Keep it", ImVec2(140, 0)))
            ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }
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
    std::snprintf(msg, sizeof msg, "%ld rows with %d columns written to ", result_.row_count, (int)shown.size());
    csv_message_ = msg + path + ".";
}

// The results table

void ScoutApp::draw_results() {
    if (!has_result_) {
        if (search_error_.empty())
            ImGui::TextDisabled("No results.");
        else
            ImGui::TextColored(RED, "The search did not run. The message is on the left.");
        return;
    }
    const char *rows = KIND_ROWS[kind_];
    if (result_.row_count < result_.found)
        ImGui::Text("%ld found of %ld %s, the first %ld shown", result_.found, result_.total, rows,
                    result_.row_count);
    else
        ImGui::Text("%ld found of %ld %s", result_.found, result_.total, rows);
    if (!run_sort_.empty()) {
        // The sort in words, for a sort column the table does not show as well.
        std::string words, rest = run_sort_;
        while (!rest.empty()) {
            size_t comma = rest.find(',');
            std::string name = rest.substr(0, comma);
            rest = comma == std::string::npos ? std::string() : rest.substr(comma + 1);
            bool desc = !name.empty() && name[0] == '-';
            if (!name.empty() && (name[0] == '-' || name[0] == '+'))
                name = name.substr(1);
            words += (words.empty() ? "" : ", then ") + name + (desc ? " (highest first)" : " (lowest first)");
        }
        ImGui::SameLine();
        ImGui::TextDisabled("  Sorted by %s", words.c_str());
    }

    ImGui::BeginDisabled(selected_ < 0);
    if (ImGui::Button("Show details"))
        if (std::find(details_.begin(), details_.end(), selected_) == details_.end())
            details_.push_back(selected_);
    ImGui::EndDisabled();
    ImGui::SetItemTooltip("Opens every value of the selected row in a window.");
    ImGui::SameLine();
    ImGui::BeginDisabled(ticked_.size() != 2);
    if (ImGui::Button("Compare the two ticked")) {
        compare_[0] = ticked_[0];
        compare_[1] = ticked_[1];
        compare_open_ = true;
    }
    ImGui::EndDisabled();
    ImGui::SetItemTooltip("Shows the two ticked rows side by side.");
    ImGui::SameLine();
    if (ImGui::Button("Export to CSV...")) {
        std::string start = !last_csv_folder_.empty() ? last_csv_folder_ : folder_of(trim(data_));
        std::string name = std::string(KIND_TITLES[kind_]) + " search.csv";
        dialog_.show(FileDialog::SAVE_FILE, "Export the results to a CSV file", start, ".csv", "",
                     [this](const std::string &p) { export_csv(p, false); }, name);
    }
    ImGui::SetItemTooltip("Writes the rows and the shown columns, in their order, to a CSV file.");
    ImGui::SameLine();
    ImGui::TextDisabled("Tick two rows to compare them. Double-click a row for its details.");
    if (!csv_message_.empty())
        ImGui::TextColored(GREEN, "%s", csv_message_.c_str());
    if (!csv_error_.empty())
        ImGui::TextColored(RED, "%s", csv_error_.c_str());
    if (confirm_csv_) {
        ImGui::OpenPopup("Replace the CSV file?");
        confirm_csv_ = false;
    }
    if (ImGui::BeginPopupModal("Replace the CSV file?", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        ImGui::Text("%s is there already.", csv_path_.c_str());
        if (ImGui::Button("Replace it", ImVec2(140, 0))) {
            ImGui::CloseCurrentPopup();
            export_csv(csv_path_, true);
        }
        ImGui::SameLine();
        if (ImGui::Button("Cancel", ImVec2(140, 0)))
            ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }

    int columns = shown_ + 1;
    if (columns > IMGUI_TABLE_MAX_COLUMNS) {
        ImGui::TextColored(RED, "The search has more columns than the table shows (%d). Export it to CSV.",
                           IMGUI_TABLE_MAX_COLUMNS - 1);
        return;
    }
    ImGuiTableFlags flags = ImGuiTableFlags_Sortable | ImGuiTableFlags_SortMulti | ImGuiTableFlags_SortTristate |
                            ImGuiTableFlags_Reorderable | ImGuiTableFlags_Hideable | ImGuiTableFlags_Resizable |
                            ImGuiTableFlags_ScrollX | ImGuiTableFlags_ScrollY | ImGuiTableFlags_RowBg |
                            ImGuiTableFlags_BordersOuter | ImGuiTableFlags_BordersV | ImGuiTableFlags_SizingFixedFit;
    char id[32];
    std::snprintf(id, sizeof id, "##results%d", generation_);
    if (!ImGui::BeginTable(id, columns, flags))
        return;
    ImGui::TableSetupScrollFreeze(1, 1);
    ImGui::TableSetupColumn("Compare", ImGuiTableColumnFlags_NoSort | ImGuiTableColumnFlags_NoHide |
                                        ImGuiTableColumnFlags_NoReorder | ImGuiTableColumnFlags_WidthFixed);
    for (int c = 0; c < shown_; c++) {
        ImGuiTableColumnFlags cf = number_[c] ? ImGuiTableColumnFlags_PreferSortDescending : 0;
        if (cols_[c].special == COLUMN_NAME)
            cf |= ImGuiTableColumnFlags_NoHide;
        ImGui::TableSetupColumn(cols_[c].name, cf, 0.0f, (ImGuiID)c);
    }
    ImGui::TableHeadersRow();
    if (tour_menu_) {
        tour_menu_ = false;
        ImGui::TableOpenContextMenu(2);
    }

    // The column order and the shown columns, for a saved search and the CSV file.
    ImGuiTable *table = ImGui::GetCurrentTable();
    display_order_.assign(shown_, 0);
    enabled_.assign(shown_, true);
    for (int c = 0; c < shown_; c++) {
        display_order_[c] = table->Columns[c + 1].DisplayOrder;
        enabled_[c] = (ImGui::TableGetColumnFlags(c + 1) & ImGuiTableColumnFlags_IsEnabled) != 0;
    }

    if (apply_sort_) {
        // The sort of a saved search (or of the last search) on the headings of a new table.
        apply_sort_ = false;
        std::string rest = pending_sort_;
        bool first = true;
        while (!rest.empty()) {
            size_t comma = rest.find(',');
            std::string name = rest.substr(0, comma);
            rest = comma == std::string::npos ? std::string() : rest.substr(comma + 1);
            bool desc = !name.empty() && name[0] == '-';
            if (!name.empty() && (name[0] == '-' || name[0] == '+'))
                name = name.substr(1);
            for (int c = 0; c < shown_; c++)
                if (name == cols_[c].name) {
                    ImGui::TableSetColumnSortDirection(c + 1, desc ? ImGuiSortDirection_Descending
                                                                   : ImGuiSortDirection_Ascending, !first);
                    first = false;
                }
        }
        if (ImGuiTableSortSpecs *specs = ImGui::TableGetSortSpecs())
            specs->SpecsDirty = false;
    } else if (ImGuiTableSortSpecs *specs = ImGui::TableGetSortSpecs()) {
        if (specs->SpecsDirty) {
            std::string sort;
            for (int k = 0; k < specs->SpecsCount; k++) {
                int c = specs->Specs[k].ColumnIndex - 1;
                if (c < 0 || c >= shown_)
                    continue;
                if (!sort.empty())
                    sort += ',';
                if (specs->Specs[k].SortDirection == ImGuiSortDirection_Descending)
                    sort += '-';
                sort += cols_[c].name;
            }
            specs->SpecsDirty = false;
            if (sort != run_sort_) {
                run_sort_ = sort;
                execute(); // the same columns, so the same table
                if (!has_result_) {
                    ImGui::EndTable();
                    return;
                }
            }
        }
    }

    ImGuiListClipper clipper;
    clipper.Begin((int)result_.row_count);
    char text[4096];
    while (clipper.Step()) {
        for (int i = clipper.DisplayStart; i < clipper.DisplayEnd; i++) {
            long row = result_.rows[i];
            ImGui::TableNextRow();
            ImGui::TableSetColumnIndex(0);
            ImGui::PushID((int)row);
            ImVec2 at = ImGui::GetCursorPos();
            if (ImGui::Selectable("##row", row == selected_,
                                  ImGuiSelectableFlags_SpanAllColumns | ImGuiSelectableFlags_AllowOverlap |
                                      ImGuiSelectableFlags_AllowDoubleClick)) {
                selected_ = row;
                if (ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left) &&
                    std::find(details_.begin(), details_.end(), row) == details_.end())
                    details_.push_back(row);
            }
            ImGui::SetCursorPos(at);
            bool ticked = std::find(ticked_.begin(), ticked_.end(), row) != ticked_.end();
            ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(2, 0));
            if (ImGui::Checkbox("##tick", &ticked)) {
                if (ticked) {
                    ticked_.push_back(row);
                    if (ticked_.size() > 2)
                        ticked_.erase(ticked_.begin());
                } else {
                    ticked_.erase(std::remove(ticked_.begin(), ticked_.end(), row), ticked_.end());
                }
            }
            ImGui::PopStyleVar();
            for (int c = 0; c < shown_; c++) {
                if (!ImGui::TableSetColumnIndex(c + 1))
                    continue;
                search_value v;
                search_value_get(&search_, &cols_[c], row, &v);
                search_value_text(&v, text, sizeof text);
                search_value_free(&v);
                if (number_[c]) {
                    float w = ImGui::CalcTextSize(text).x, room = ImGui::GetContentRegionAvail().x;
                    if (room > w)
                        ImGui::SetCursorPosX(ImGui::GetCursorPosX() + room - w);
                }
                ImGui::TextUnformatted(text);
            }
            ImGui::PopID();
        }
    }
    ImGui::EndTable();
}

// Details and compare

static bool name_matches(const char *name, const char *find) { return !find[0] || std::strstr(name, find); }

void ScoutApp::draw_details() {
    if (!has_result_ && !search_ok_)
        return;
    char text[4096];
    for (size_t i = 0; i < details_.size();) {
        long row = details_[i];
        bool open = true;
        std::string label = row_label(row);
        char title[600];
        std::snprintf(title, sizeof title, "%s: details###details%ld", label.c_str(), row);
        const ImGuiViewport *vp = ImGui::GetMainViewport();
        ImGui::SetNextWindowSize(ImVec2(470, vp->WorkSize.y * 0.8f), ImGuiCond_FirstUseEver);
        ImGui::SetNextWindowPos(ImVec2(vp->WorkPos.x + vp->WorkSize.x - 500 - 24.0f * (float)i, vp->WorkPos.y + 60 +
                                       24.0f * (float)i), ImGuiCond_FirstUseEver);
        if (ImGui::Begin(title, &open)) {
            ImGui::TextColored(HEAD, "%s", label.c_str());
            ImGui::TextDisabled("Row %ld of the %s table", row, opened_->d.tables[search_.table].table->name);
            if (hidden_count_) {
                ImGui::SeparatorText("Hidden values");
                ImGui::TextDisabled("The game uses these values but never shows them.");
                if (ImGui::BeginTable("##hidden", 2, ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerV)) {
                    for (int c = 0; c < hidden_count_; c++) {
                        if (hidden_cols_[c].special != COLUMN_FIELD)
                            continue;
                        search_value v;
                        search_value_get(&search_, &hidden_cols_[c], row, &v);
                        search_value_text(&v, text, sizeof text);
                        search_value_free(&v);
                        ImGui::TableNextRow();
                        ImGui::TableSetColumnIndex(0);
                        ImGui::TextUnformatted(hidden_cols_[c].name);
                        ImGui::TableSetColumnIndex(1);
                        ImGui::TextUnformatted(text);
                    }
                    ImGui::EndTable();
                }
            }
            ImGui::SeparatorText("Every value");
            std::string &find = detail_find_[row];
            char buf[64];
            std::snprintf(buf, sizeof buf, "%s", find.c_str());
            ImGui::SetNextItemWidth(-1);
            if (ImGui::InputTextWithHint("##find", "type part of a name to show only those values", buf, sizeof buf))
                find = buf;
            if (ImGui::BeginTable("##all", 2, ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerV |
                                                  ImGuiTableFlags_ScrollY)) {
                ImGui::TableSetupScrollFreeze(0, 1);
                ImGui::TableSetupColumn("Value name");
                ImGui::TableSetupColumn("Value");
                ImGui::TableHeadersRow();
                for (int c = 0; c < all_count_; c++) {
                    if (!name_matches(all_cols_[c].name, find.c_str()))
                        continue;
                    search_value v;
                    search_value_get(&search_, &all_cols_[c], row, &v);
                    search_value_text(&v, text, sizeof text);
                    search_value_free(&v);
                    ImGui::TableNextRow();
                    ImGui::TableSetColumnIndex(0);
                    ImGui::TextUnformatted(all_cols_[c].name);
                    ImGui::TableSetColumnIndex(1);
                    ImGui::TextUnformatted(text);
                }
                ImGui::EndTable();
            }
        }
        ImGui::End();
        if (open)
            i++;
        else {
            detail_find_.erase(row);
            details_.erase(details_.begin() + (long)i);
        }
    }
}

void ScoutApp::draw_compare() {
    if (!compare_open_ || !search_ok_)
        return;
    char err[512];
    if (search_compare_check(&search_, compare_[0], compare_[1], err, sizeof err)) {
        compare_open_ = false;
        return;
    }
    const ImGuiViewport *vp = ImGui::GetMainViewport();
    ImGui::SetNextWindowSize(ImVec2(720, vp->WorkSize.y * 0.8f), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowPos(ImVec2(vp->WorkPos.x + vp->WorkSize.x * 0.5f, vp->WorkPos.y + vp->WorkSize.y * 0.5f),
                            ImGuiCond_FirstUseEver, ImVec2(0.5f, 0.5f));
    std::string a = row_label(compare_[0]), b = row_label(compare_[1]);
    if (ImGui::Begin("Compare two###compare", &compare_open_)) {
        ImGui::TextColored(HEAD, "%s and %s", a.c_str(), b.c_str());
        ImGui::TextDisabled("The difference is the second less the first: + means the second is higher.");
        if (ImGui::Button("Swap the two")) {
            std::swap(compare_[0], compare_[1]);
            std::swap(a, b);
        }
        ImGui::SameLine();
        ImGui::Checkbox("Show only values that differ", &compare_only_different_);
        ImGui::SameLine();
        ImGui::SetNextItemWidth(-1);
        ImGui::InputTextWithHint("##find", "type part of a name", compare_filter_, sizeof compare_filter_);
        if (ImGui::BeginTable("##compare", 4, ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerV |
                                                  ImGuiTableFlags_ScrollY | ImGuiTableFlags_Resizable)) {
            ImGui::TableSetupScrollFreeze(0, 1);
            ImGui::TableSetupColumn("Value name");
            ImGui::TableSetupColumn(a.c_str());
            ImGui::TableSetupColumn(b.c_str());
            ImGui::TableSetupColumn("Difference");
            ImGui::TableHeadersRow();
            char text[2][4096], diff[64];
            for (int c = 0; c < all_count_; c++) {
                if (!name_matches(all_cols_[c].name, compare_filter_))
                    continue;
                search_value v[2];
                for (int k = 0; k < 2; k++) {
                    search_value_get(&search_, &all_cols_[c], compare_[k], &v[k]);
                    search_value_text(&v[k], text[k], sizeof text[k]);
                }
                search_difference(&all_cols_[c], &v[0], &v[1], diff, sizeof diff);
                search_value_free(&v[0]);
                search_value_free(&v[1]);
                bool same = std::strcmp(text[0], text[1]) == 0;
                if (compare_only_different_ && (same || all_cols_[c].special == COLUMN_ROW))
                    continue;
                ImGui::TableNextRow();
                ImGui::TableSetColumnIndex(0);
                ImGui::TextUnformatted(all_cols_[c].name);
                for (int k = 0; k < 2; k++) {
                    ImGui::TableSetColumnIndex(1 + k);
                    ImGui::TextUnformatted(text[k]);
                }
                ImGui::TableSetColumnIndex(3);
                if (diff[0] && std::strcmp(diff, "0") != 0)
                    ImGui::TextColored(diff[0] == '+' ? GREEN : RED, "%s", diff);
                else
                    ImGui::TextDisabled("%s", diff);
            }
            ImGui::EndTable();
        }
    }
    ImGui::End();
}

void ScoutApp::draw() {
    if (!settings_loaded_)
        load_window_settings();
    const ImGuiViewport *vp = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(vp->WorkPos);
    ImGui::SetNextWindowSize(vp->WorkSize);
    ImGui::Begin("Bosman Editor", nullptr,
                 ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
                     ImGuiWindowFlags_NoBringToFrontOnFocus);
    if (opened_)
        draw_scout();
    else
        draw_open();
    ImGui::End();
    if (opened_) {
        draw_details();
        draw_compare();
    }
    dialog_.draw();
}
