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
    };
    enum Preset { PRESET_DEFAULT, PRESET_HIDDEN, PRESET_ALL, PRESET_SAVED };

    // Open screen
    void draw_open();
    void open_files();
    void load_window_settings();
    void store_window_settings();
    // Scout screen
    void draw_scout();
    void draw_search_panel();
    void draw_saved_panel();
    void draw_results();
    void draw_details();
    void draw_compare();
    // Searches
    void set_kind(int kind);
    void run_from_panel(bool keep_sort = false);
    void execute();
    void free_results();
    std::string columns_text() const;
    std::string shown_columns_list() const;
    std::vector<int> shown_order() const;
    // Saved searches and CSV
    void save_search(bool replace);
    void run_saved(const std::string &name);
    void delete_saved(const std::string &name);
    void refresh_saved();
    void export_csv(const std::string &path, bool replace);
    std::string row_label(long row);

    FileDialog dialog_;
    bool settings_loaded_ = false;
    // Open screen state
    char game_[2048] = "";
    char data_[2048] = "";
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
    std::vector<long> ticked_;
    std::vector<long> details_;
    std::map<long, std::string> detail_find_; // the text in the find box of each details window
    long compare_[2] = {-1, -1};
    bool compare_open_ = false;
    bool compare_only_different_ = false;
    char compare_filter_[128] = "";

    // Saved searches
    saved_list saved_{};
    std::string saved_error_, saved_message_;
    char save_name_[128] = "";
    std::string confirm_delete_;
    bool confirm_replace_ = false;

    // CSV
    std::string csv_path_, csv_message_, csv_error_;
    bool confirm_csv_ = false;
    std::string last_csv_folder_;

    // The column chooser of a filter row
    int choosing_filter_ = -1;
    char choose_text_[128] = "";
    bool tour_menu_ = false; // the tour opens the heading menu of the results
};
