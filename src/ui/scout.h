// Scout mode in the window: open a save or a database, search, results, details, compare, saved searches and CSV.
// Every search runs through the core (src/core/search.c), as the command line does.
// Copyright (C) 2026 Bosman Editor authors. GPL v3 or later (LICENSE).
#pragma once

#include <deque>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "file_dialog.h"

extern "C" {
#include "dataset.h"
#include "dbcheck.h"
#include "delete.h"
#include "edit.h"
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
    // True when the window may close now. With changes not yet written it asks first and gives false.
    bool may_quit();
    // True once the user has chosen to close the window and drop the changes.
    bool quit_now() const { return quit_now_; }

    // The settings folder (saved searches, last folders). Empty: none.
    std::string settings;

    // For the screenshot tour and the edit script (src/ui/tour.cpp).
    friend struct Tour;
    friend struct Script;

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
    void drawer_shade(float shown);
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
    // The colour of the club of a row (its own, for a club) as 0xRRGGBB: the home shirt through the schema's colour
    // links, or the other home colour where the shirt is white. False: no club or no colour.
    bool club_rgb(long row, unsigned &rgb);
    std::string sort_words() const;
    // The column is one the window hides: a field with no known meaning while show_unknown_ is off.
    bool hide_column(const char *name) const;
    // Edit mode (edit_draw.cpp): a form for the selected row, the changes and moves to write, and the write. Every
    // check and every write goes through the core (src/core/edit.c), as --set and --move do.
    struct Pending {
        std::string table, field, value; // as edit_change takes them
        long row = -1;
        std::string who, label, before; // for the list of changes
    };
    struct PendingMove {
        long staff = -1, club = -1;
        std::string who, to;
    };
    // The screens of the database (db_screens.cpp, full editor slice 7): the whole database check and its fix, create,
    // delete and person names. Each runs the core's own code (dbcheck, edit_database_create, delete_database, names
    // through edit_database), so the window writes what --check-database, --fix-database, --create, --delete and
    // --set write.
    struct PendingCreate {
        int kind = 0;   // EDIT_CREATE_PLAYER, EDIT_CREATE_STAFF or EDIT_CREATE_CLUB
        long from = -1; // the row it copies, or -1 for the blank form
        std::vector<std::pair<std::string, std::string>> fields; // "table.field" and value, in the order given
        int club_create = 0; // staff.club "new": the created club it names (from 1)
        std::string who, what;
        int id = 0; // its own number, for its card in the changes: it keeps its card when an earlier create goes
    };
    struct PendingDelete {
        int kind = 0; // DELETE_STAFF or DELETE_CLUB
        long row = -1;
        std::string who, what;
    };
    bool database_edit() const { return editing() && !opened_->d.is_save; }
    // The create box: kind and the row it copies; edit: the place in creates_ of the create it changes, or -1.
    void open_create(int kind, long from, int edit = -1);
    // Whether the game allows a create (schema_rows_ok); if not, create_error_ gets the refusal.
    bool create_rows_ok();
    // Sets a value of the create box (an empty value takes it out). Returns false with why when it does not fit.
    bool create_set(const std::string &key, const std::string &value);
    // The Create button of the box: the create into creates_. Returns false with the reason in create_error_.
    bool create_done();
    void draw_create_modal();
    void draw_create_field(const char *label, const char *key, float w, const char *hint = nullptr);
    // A box that shows a row of table and opens a list of its rows to choose from, with "none" (none_label) and the
    // extra choices first. Returns true with the chosen value ("none", a row, or an extra's value) in chosen.
    bool row_picker(const char *id, const char *table, const std::string &value, float w, std::string &chosen,
                    const char *none_label = nullptr,
                    const std::vector<std::pair<std::string, std::string>> &extra = {});
    // The delete box for the row the drawer shows: runs every check of the delete, writes nothing.
    void open_delete();
    void delete_done();
    void draw_delete_modal();
    // The names box.
    void open_names();
    void draw_names_modal();
    // The whole database check: runs it on the open database. The fix writes a new folder (target "" for the
    // default name). Each returns true when it ran.
    bool run_db_check();
    bool fix_database(const std::string &target);
    void draw_dbcheck_modal();
    // A short name of each row of a table (dataset_label), kept while the file is open.
    const std::vector<std::string> &row_labels(const char *table);
    std::string row_name(const char *table, long row);
    bool name_row_held(int kind, const std::string &text, long nation);
    std::string names_none(long staff) const;
    bool names_save(std::string &why);
    long person_nation(long staff);
    void drop_create(int k);
    void draw_db_toolbar(float x, float y);
    float db_toolbar_width() const;

    bool editing() const { return mode_ == 1 && opened_; }
    void load_form();
    void draw_edit_drawer();
    void draw_edit_field(int i, float w);
    void draw_edit_toolbar(float check_x, float write_x, float y);
    void draw_changes();
    void draw_move_popup();
    void draw_write_modal();
    // The text of a field of the form: a pending change, or the value it holds. Returns false when the text is not a
    // value the field takes; why says what it takes.
    bool form_valid(const edit_field &f, const std::string &text, std::string &why) const;
    // A typed value for field i of the form: a change when it differs from the value now, else none.
    void form_set(int i, const std::string &text);
    void add_move(long club);
    void drop_edits();
    // The changes as the core takes them: the fields of each create first (created from 1, in order), then the edits,
    // as --create and --set give them on the command line. keep holds the texts the changes point to.
    std::vector<edit_change> change_list(std::deque<std::string> &keep) const;
    std::vector<edit_create> create_list() const;
    std::vector<edit_move> move_list() const;
    // Runs every check of the write: true when the changes pass, with the lines of the write in check_notes_.
    bool check_edits();
    // Writes the changes to target, a new file or folder ("" for the default name). True when written.
    bool write_edits(const std::string &target);
    std::string default_target() const;
    std::string field_key(const edit_field &f) const;
    std::string field_label(const edit_field &f) const;
    const char *field_tip(const edit_field &f) const;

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
    float drawer_slide_ = 0.0f; // how far the drawer shows, 0 to 1, last frame
    unsigned opens_ = 0;        // files opened so far, so that the rows rise again on each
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

    // Edit mode
    int mode_ = 0; // 0 Scout, 1 Edit
    std::vector<Pending> edits_;
    std::vector<PendingMove> moves_;
    long form_row_ = -1;
    int form_kind_ = -1, form_generation_ = -1;
    std::vector<edit_field> form_;
    std::string form_error_;
    struct Typed {
        std::string text, who, label;
    };
    std::map<std::string, Typed> typed_; // field_key: text typed that is not a value the field takes
    int leave_ = 0;                      // 1: Open was clicked, 2: the window is closing, with changes not written
    bool leave_open_ = false, quit_now_ = false;
    void draw_leave_modal();
    void close_file();
    bool pending() const {
        return !edits_.empty() || !moves_.empty() || !typed_.empty() || !creates_.empty() || !deletes_.empty();
    }
    size_t change_count() const {
        return edits_.size() + moves_.size() + typed_.size() + creates_.size() + deletes_.size();
    }
    int edit_tab_ = 0;
    bool move_open_ = false;
    char move_find_[128] = "";
    bool write_open_ = false;
    char write_target_[2048] = "";
    std::string check_notes_, check_error_, written_, write_error_;
    bool checked_ok_ = false;
    int edit_generation_ = 0; // rises with each change of edits_ or moves_; a check is for one generation
    int checked_generation_ = -1;

    // The screens of the database
    std::vector<PendingCreate> creates_;
    std::vector<PendingDelete> deletes_;
    std::map<std::string, std::vector<std::string>> row_labels_;
    bool create_open_ = false;
    int create_ids_ = 0;      // the last create's id
    double create_at_ = 0.0;  // when the create box opened: its preview row rises from it
    int create_kind_ = 1, create_edit_ = -1;
    long create_from_ = -1;
    std::vector<std::pair<std::string, std::string>> create_vals_;
    std::string create_error_;
    int create_club_ = 0;          // staff.club "new" in the box: the created club (from 1)
    char picker_find_[128] = "";
    bool delete_open_ = false;
    PendingDelete delete_req_;
    std::string delete_notes_, delete_error_;
    bool names_open_ = false;
    char names_buf_[3][160] = {};
    bool dbcheck_open_ = false, dbcheck_ran_ = false;
    std::string dbcheck_text_, dbcheck_error_;
    struct Fault {
        bool fixable;
        std::string text;
    };
    std::vector<Fault> dbcheck_faults_;
    std::vector<std::string> dbcheck_notes_;
    int dbcheck_fixable_ = 0;
    char fix_target_[2048] = "";
    std::string fixed_, fix_error_, fix_lines_;
    int fix_left_ = 0;
    bool fix_nothing_ = false;
    double dbcheck_at_ = 0.0; // when the check ran: the counts count up from it once
};
