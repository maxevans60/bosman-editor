// Scout mode in the window: open a save or a database, search, results, details, compare, saved searches and CSV.
// Every search runs through the core (src/core/search.c), as the command line does.
// Copyright (C) 2026 Bosman Editor authors. GPL v3 or later (LICENSE).
#pragma once

#include <map>
#include <memory>
#include <string>
#include <vector>

#include "file_dialog.h"

extern "C" {
#include "dataset.h"
#include "saved.h"
#include "schema.h"
#include "search.h"
}

class ScoutApp {
  public:
    ScoutApp();
    ~ScoutApp();
    // Draws every screen. Call once a frame between ImGui::NewFrame and ImGui::Render.
    void draw();
    // A file or folder dropped on the window.
    void dropped(const std::string &path);

    // The settings folder (saved searches, last folders). Empty: none.
    std::string settings;

    // For the screenshot tour (src/ui/tour.cpp).
    friend struct Tour;

  private:
    struct Opened {
        schema s{};
        dataset d{};
        bool schema_loaded = false, data_open = false;
        ~Opened();
    };
    struct FilterRow {
        char column[128] = "";
        int op = 0;
        char value[256] = "";
        bool saved = false; // from a saved search, as saved: runs even with an empty value
    };
    enum Preset { PRESET_DEFAULT, PRESET_HIDDEN, PRESET_ALL, PRESET_SAVED };

    // Open screen
    void draw_open();
    void open_files();
    void load_window_settings();
    void store_window_settings();
    // Scout screen (scout_draw.cpp), in look A (theme.h)
    void draw_topbar();
    void draw_scout();
    void draw_sidebar();
    float draw_filter_row(int i);
    void draw_column_chooser(int i);
    void draw_saved_list();
    void draw_columns_menu();
    void draw_toolbar();
    void draw_results();
    void draw_statusbar();
    void draw_drawer();
    void draw_drawer_values(long row);
    void draw_compare();
    void draw_compare_groups();
    void draw_compare_values();
    void draw_modals();
    void keys();
    void open_export();
    // Values of a row by schema name, from the columns of "all" (all_index_). False: no such column.
    bool value_of(const char *name, long row, std::string &text, double &number, bool &is_number);
    std::string value_text(const char *name, long row);
    std::string sort_words() const;
    // The column is one the window hides: a field with no known meaning while show_unknown_ is off.
    bool hide_column(const char *name) const;
    // Searches
    void set_kind(int kind);
    void run_from_panel(bool keep_sort = false);
    void execute();
    void free_results();
    std::string columns_text();
    std::string usual_columns();
    std::string shown_columns_list() const;
    std::vector<int> shown_order() const;
    std::vector<int> shown_order_all() const;
    // Saved searches and CSV
    void save_search(bool replace);
    void run_saved(const std::string &name);
    void delete_saved(const std::string &name);
    // Reads the saved searches again. counts: run each one again for its count (after a file opens, a save or a
    // delete); else the counts of the last run stay.
    void refresh_saved(bool counts = true);
    void export_csv(const std::string &path, bool replace);
    void export_compare_csv(const std::string &path, bool replace);
    void export_list(const std::string &path, bool replace);
    void open_list_export();
    long count_saved(const saved_search &q);
    void count_kinds();
    std::string row_label(long row);

    FileDialog dialog_;
    bool settings_loaded_ = false;
    // Open screen state
    char game_[2048] = "";
    char data_[2048] = "";
    // The game that game_find found ("" for none), and the note under the game field for the value of game_ in
    // game_noted_. builtin_open_: the open save was read with the built-in schema.
    std::string found_game_, game_noted_, game_note_, game_note_more_;
    int game_note_kind_ = 0; // 0 a game, 1 the built-in schema, 2 no schema here
    bool game_looked_ = false, builtin_open_ = false;
    void find_game();
    void note_game();
    int data_is_save_ = 1;
    std::string open_title_, open_error_;
    std::unique_ptr<Opened> opened_;
    std::string opened_name_;

    // Search state: the panel, and what the results show (run_*).
    int kind_ = SEARCH_PLAYER;
    std::vector<FilterRow> filters_;
    int preset_ = PRESET_DEFAULT;
    std::string saved_columns_; // PRESET_SAVED: the columns of a saved search
    int limit_ = 0;
    std::vector<std::string> run_where_;
    std::string run_columns_, run_sort_;
    long run_limit_ = -1;
    std::string search_error_;

    // Results
    search search_{};
    bool search_ok_ = false;
    search_column *cols_ = nullptr;
    int col_count_ = 0, shown_ = 0;
    std::vector<bool> number_;
    search_result result_{};
    bool has_result_ = false;
    search_column *all_cols_ = nullptr;
    int all_count_ = 0;
    search_column *hidden_cols_ = nullptr;
    int hidden_count_ = 0;
    int generation_ = 0;
    std::string column_key_;
    std::string pending_sort_;
    bool apply_sort_ = false;
    // The table's column order and which columns show, as the last frame drew them.
    std::vector<int> display_order_;
    std::vector<bool> enabled_;
    long selected_ = -1;
    bool scroll_to_selected_ = false;
    bool focus_find_ = false;  // Cmd+F: the name box takes the keys
    long drawer_row_ = -1;     // the row the drawer shows, kept while it slides out // the keyboard moved the selection: the table scrolls to it
    std::vector<long> ticked_;
    int drawer_tab_ = 0; // 0 the attributes, 1 every value
    char drawer_find_[128] = "";
    long compare_[2] = {-1, -1};
    bool compare_open_ = false;
    bool compare_only_different_ = false;
    int compare_tab_ = 0; // players: 0 the attributes, 1 every value
    char compare_filter_[128] = "";
    bool show_unknown_ = false;  // fields with no known meaning (b22, unknown_037): hidden until switched on
    char find_[128] = "";        // the name box of the toolbar: a "name~" filter
    long kind_total_[3] = {-1, -1, -1};
    std::map<std::string, int> all_index_; // a schema name to its place in all_cols_
    std::vector<std::string> labels_;      // the heading of each column of the results

    // Saved searches
    saved_list saved_{};
    std::vector<long> saved_found_; // the rows each saved search finds now, -1 when it does not run
    std::map<std::string, long> saved_counts_; // the last counts, by name
    std::string active_saved_;      // the saved search the filters show, until they change
    bool ask_save_ = false;
    std::string saved_error_, saved_message_;
    char save_name_[128] = "";
    std::string confirm_delete_;
    bool confirm_replace_ = false;

    // CSV
    std::string csv_path_, csv_message_, csv_error_;
    bool confirm_csv_ = false, csv_is_compare_ = false, csv_is_list_ = false;
    std::string last_csv_folder_, last_list_folder_;

    // The column chooser of a filter row
    int choosing_filter_ = -1;
    char choose_text_[128] = "";
    bool close_popups_ = false; // the tour closes the menus it opened
    bool columns_menu_ = false; // the Columns button (and the tour) opens the Columns menu
    std::vector<std::pair<int, bool>> pending_enable_; // columns the Columns menu shows or hides, for the table
};
