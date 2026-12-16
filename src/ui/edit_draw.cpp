// The screens of Edit mode in look A (theme.h): the edit form in the drawer, the list of changes in the sidebar, Check
// and Write in the toolbar, the move to another club and the write box. The form takes its fields, rules and values
// from the core (edit_fields), and every check and write is the core's (edit_check, edit_save, edit_database), so the
// window writes only what --set and --move would write.
// Copyright (C) 2026 Bosman Editor authors. GPL v3 or later (LICENSE).
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "draw_util.h"
#include "imgui.h"
#include "labels.h"
#include "scout.h"
#include "scout_util.h"
#include "theme.h"

extern "C" {
#include "edit.h"
#include "files.h"
#include "names.h"
#include "search.h"
}

using namespace theme;
using namespace draw;

static const char *const CONTRACTS = "contract.dat/contracts";

// The tabs of the form, and which tab a field goes in.
enum { TAB_ABILITY, TAB_ATTRIBUTES, TAB_POSITIONS, TAB_CONTRACT, TAB_CLUB };

static bool is_position(const char *name) {
    static const char *const P[] = {"goalkeeper", "sweeper", "defender", "defensive_midfielder", "midfielder",
                                    "attacking_midfielder", "attacker", "wing_back", "right_side", "left_side",
                                    "centre", "free_role", nullptr};
    for (int i = 0; P[i]; i++)
        if (std::strcmp(P[i], name) == 0)
            return true;
    return false;
}

static int tab_of(const edit_field &f) {
    std::string t = f.table, n = f.field;
    if (t == "club" || t == "finance")
        return TAB_CLUB;
    if (t == CONTRACTS || n == "value" || n == "wage" || n == "contract_end")
        return TAB_CONTRACT;
    if (n == "current_ability" || n == "potential_ability" || n.find("reputation") != std::string::npos)
        return TAB_ABILITY;
    if (is_position(f.field))
        return TAB_POSITIONS;
    return TAB_ATTRIBUTES;
}

std::string ScoutApp::field_key(const edit_field &f) const {
    return std::string(f.table) + "|" + std::to_string(f.row) + "|" + f.field;
}

std::string ScoutApp::field_label(const edit_field &f) const {
    std::string t = f.table, n = f.field;
    bool database = opened_ && !opened_->d.is_save;
    if (t == CONTRACTS)
        return column_label(("contract." + n).c_str());
    if (n == "unknown_07f")
        return "Training facilities";
    if (t == "finance" && n == "balance")
        return "Bank balance";
    if (database && t == "staff" && n == "wage")
        return "Wage";
    if (database && t == "staff" && n == "contract_end")
        return "Contract ends";
    return column_label(f.field);
}

const char *ScoutApp::field_tip(const edit_field &f) const {
    std::string t = f.table, n = f.field;
    bool database = opened_ && !opened_->d.is_save;
    if (t == CONTRACTS)
        return column_tip(("contract." + n).c_str());
    if (n == "unknown_07f")
        return "The club's training facilities";
    if (t == "finance" && n == "balance")
        return "Money the club holds, in pounds. Below 0 is a debt";
    if (database && t == "staff" && n == "wage")
        return "Wage a week in pounds. A new game makes the first contract from it";
    if (database && t == "staff" && n == "contract_end")
        return "A new game makes the first contract end from it";
    return column_tip(f.field);
}

// The form

void ScoutApp::load_form() {
    long row = selected_ >= 0 ? selected_ : drawer_row_;
    if (row == form_row_ && kind_ == form_kind_)
        return;
    form_.clear();
    form_error_.clear();
    form_row_ = row;
    form_kind_ = kind_;
    if (!opened_ || row < 0)
        return;
    edit_field *fields = nullptr;
    int count = 0;
    char err[512];
    if (edit_fields(&opened_->d, kind_, row, &fields, &count, err, sizeof err)) {
        form_error_ = err;
        return;
    }
    form_.assign(fields, fields + count);
    std::free(fields);
}

// Whether text is a value the field takes, from the rule the core gives (edit_fields). The core checks again, with
// the checks across fields, before any write.
bool ScoutApp::form_valid(const edit_field &f, const std::string &text, std::string &why) const {
    why = f.rule;
    if (f.locked[0]) {
        why = f.locked;
        return false;
    }
    if (f.kind == EDIT_TEXT) {
        // A name: the core's own check (names.c), with its words.
        char bytes[NAMES_MAX_BYTES + 1], err[400];
        if (names_encode(text.c_str(), bytes, sizeof bytes, err, sizeof err)) {
            why = err;
            return false;
        }
        return true;
    }
    if (f.kind == EDIT_ROW) {
        if (f.none && text == "none")
            return true;
        if (text.empty() || text.size() > 9 || text.find_first_not_of("0123456789") != std::string::npos)
            return false;
        long long v = std::strtoll(text.c_str(), nullptr, 10);
        return v >= f.min && v <= f.max;
    }
    if (f.kind == EDIT_DATE) {
        static const int MONTHS[12] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
        if (text.size() != 10 || text[4] != '-' || text[7] != '-') {
            why = "A date as YYYY-MM-DD\n" + why;
            return false;
        }
        for (int i = 0; i < 10; i++)
            if (i != 4 && i != 7 && (text[i] < '0' || text[i] > '9')) {
                why = "A date as YYYY-MM-DD\n" + why;
                return false;
            }
        int y = std::atoi(text.c_str()), m = std::atoi(text.c_str() + 5), d = std::atoi(text.c_str() + 8);
        bool leap = (y % 4 == 0 && y % 100 != 0) || y % 400 == 0;
        if (m < 1 || m > 12 || d < 1 || d > MONTHS[m - 1] + (m == 2 && leap)) {
            why = "There is no such day\n" + why;
            return false;
        }
        return true;
    }
    if (f.none && text == "none")
        return true;
    size_t i = text[0] == '-' ? 1 : 0;
    if (text.size() <= i || text.size() > 19)
        return false;
    for (size_t k = i; k < text.size(); k++)
        if (text[k] < '0' || text[k] > '9')
            return false;
    long long v = std::strtoll(text.c_str(), nullptr, 10);
    return v >= f.min && v <= f.max;
}

void ScoutApp::form_set(int i, const std::string &typed) {
    const edit_field &f = form_[i];
    std::string text = trim(typed.c_str()), key = field_key(f), why;
    auto at = std::find_if(edits_.begin(), edits_.end(), [&](const Pending &p) {
        return p.table == f.table && p.row == f.row && p.field == f.field;
    });
    if (at != edits_.end())
        edits_.erase(at);
    typed_.erase(key);
    edit_generation_++;
    if (text == f.value)
        return;
    if (!form_valid(f, text, why)) {
        typed_[key] = Typed{typed, row_label(form_row_), field_label(f)};
        return;
    }
    Pending p;
    p.table = f.table;
    p.row = f.row;
    p.field = f.field;
    p.value = text;
    p.who = row_label(form_row_);
    p.label = field_label(f);
    p.before = f.value;
    edits_.push_back(p);
}

void ScoutApp::add_move(long club) {
    long row = form_row_;
    if (row < 0 || !opened_)
        return;
    moves_.erase(std::remove_if(moves_.begin(), moves_.end(), [&](const PendingMove &m) { return m.staff == row; }),
                 moves_.end());
    PendingMove m;
    m.staff = row;
    m.club = club;
    m.who = row_label(row);
    char label[256] = "";
    int clubs = dataset_find_table(&opened_->d, "club");
    if (clubs >= 0)
        dataset_label(&opened_->d, clubs, club, label, sizeof label);
    m.to = label[0] ? label : "club " + std::to_string(club);
    moves_.push_back(m);
    edit_generation_++;
}

void ScoutApp::drop_edits() {
    row_labels_.clear();
    edits_.clear();
    moves_.clear();
    typed_.clear();
    creates_.clear();
    deletes_.clear();
    form_.clear();
    form_row_ = -1;
    form_kind_ = -1;
    check_notes_.clear();
    check_error_.clear();
    checked_ok_ = false;
    checked_generation_ = -1;
    edit_generation_++;
}

std::vector<edit_change> ScoutApp::change_list(std::deque<std::string> &keep) const {
    std::vector<edit_change> out;
    for (size_t k = 0; k < creates_.size(); k++)
        for (const auto &f : creates_[k].fields) {
            size_t dot = f.first.find('.');
            keep.push_back(f.first.substr(0, dot));
            const char *table = keep.back().c_str();
            keep.push_back(f.first.substr(dot + 1));
            const char *field = keep.back().c_str();
            bool new_club = f.first == "staff.club" && f.second == "new";
            out.push_back(edit_change{table, 0, field, f.second.c_str(), (int)k + 1,
                                      new_club ? creates_[k].club_create : 0});
        }
    for (const Pending &p : edits_)
        out.push_back(edit_change{p.table.c_str(), p.row, p.field.c_str(), p.value.c_str(), 0, 0});
    return out;
}

std::vector<edit_create> ScoutApp::create_list() const {
    std::vector<edit_create> out;
    for (const PendingCreate &c : creates_)
        out.push_back(edit_create{c.kind, c.from});
    return out;
}

std::vector<edit_move> ScoutApp::move_list() const {
    std::vector<edit_move> out;
    for (const PendingMove &m : moves_)
        out.push_back(edit_move{m.staff, m.club});
    return out;
}

// A delete goes in a write of its own, as --delete takes no --set, --move or --create.
static const char *const DELETE_ALONE = "A delete goes in a write of its own: the rows of the other changes would move "
                                        "with it. Write the other changes first, or drop them.";

bool ScoutApp::check_edits() {
    check_notes_.clear();
    check_error_.clear();
    checked_ok_ = false;
    checked_generation_ = edit_generation_;
    if (!opened_)
        return false;
    if (!typed_.empty()) {
        check_error_ = std::to_string(typed_.size()) + (typed_.size() == 1 ? " value is" : " values are") +
                       " not one the field takes. Correct or clear the red fields.";
        return false;
    }
    if (!pending()) {
        check_error_ = "No changes yet.";
        return false;
    }
    if (!deletes_.empty() && (!edits_.empty() || !moves_.empty() || !creates_.empty())) {
        check_error_ = DELETE_ALONE;
        return false;
    }
    std::deque<std::string> keep;
    std::vector<edit_change> c = change_list(keep);
    std::vector<edit_move> m = move_list();
    std::vector<edit_create> cr = create_list();
    std::vector<delete_request> dels;
    for (const PendingDelete &d : deletes_)
        dels.push_back(delete_request{d.kind, d.row});
    char err[2048], spare[8];
    char *notes = nullptr;
    std::string path = trim(data_);
    int failed;
    if (opened_->d.is_save)
        failed = edit_check(&opened_->s, path.c_str(), 0, c.data(), (int)c.size(), m.data(), (int)m.size(), &notes,
                            err, sizeof err);
    else if (!moves_.empty())
        failed = edit_check(&opened_->s, path.c_str(), 1, c.data(), (int)c.size(), m.data(), (int)m.size(), &notes,
                            err, sizeof err);
    else if (!dels.empty())
        failed = delete_database(&opened_->s, path.c_str(), nullptr, dels.data(), (int)dels.size(), 1, nullptr, &notes,
                                 spare, sizeof spare, err, sizeof err);
    else
        failed = edit_database_create(&opened_->s, path.c_str(), nullptr, c.data(), (int)c.size(), cr.data(),
                                      (int)cr.size(), 1, nullptr, &notes, nullptr, 0, err, sizeof err);
    if (failed) {
        std::free(notes);
        check_error_ = err;
        return false;
    }
    check_notes_ = notes ? notes : "";
    std::free(notes);
    checked_ok_ = true;
    return true;
}

std::string ScoutApp::default_target() const {
    if (!opened_)
        return std::string();
    char err[1024];
    std::string path = trim(data_);
    char *out = edit_default_out(path.c_str(), !opened_->d.is_save, err, sizeof err);
    std::string t = out ? out : "";
    std::free(out);
    return t;
}

bool ScoutApp::write_edits(const std::string &target) {
    written_.clear();
    write_error_.clear();
    if (!opened_)
        return false;
    if (!typed_.empty() || !pending()) {
        write_error_ = typed_.empty() ? "No changes yet." : "Correct or clear the red fields first.";
        return false;
    }
    if (!opened_->d.is_save && !moves_.empty()) {
        // As --move with --database: a database takes no moves.
        write_error_ = "Edit mode does not move players in a database.";
        return false;
    }
    if (!deletes_.empty() && (!edits_.empty() || !creates_.empty())) {
        write_error_ = DELETE_ALONE;
        return false;
    }
    std::deque<std::string> keep;
    std::vector<edit_change> c = change_list(keep);
    std::vector<edit_move> m = move_list();
    std::vector<edit_create> cr = create_list();
    std::vector<delete_request> dels;
    for (const PendingDelete &d : deletes_)
        dels.push_back(delete_request{d.kind, d.row});
    char written[4200] = "", err[2048] = "";
    std::string path = trim(data_), out = trim(target.c_str());
    if (!out.empty() && out.find('/') == std::string::npos && out.find('\\') == std::string::npos) {
        // A bare name goes in the folder the default name is in, not in the app's working folder.
        std::string base = folder_of(default_target());
        if (!base.empty()) {
            char *joined = path_join(base.c_str(), out.c_str());
            if (joined)
                out = joined;
            std::free(joined);
        }
    }
    const char *to = out.empty() ? nullptr : out.c_str();
    int failed;
    if (opened_->d.is_save)
        failed = edit_save(&opened_->s, path.c_str(), to, c.data(), (int)c.size(), m.data(), (int)m.size(), nullptr,
                           written, sizeof written, err, sizeof err);
    else if (!dels.empty())
        failed = delete_database(&opened_->s, path.c_str(), to, dels.data(), (int)dels.size(), 0, nullptr, nullptr,
                                 written, sizeof written, err, sizeof err);
    else
        failed = edit_database_create(&opened_->s, path.c_str(), to, c.data(), (int)c.size(), cr.data(),
                                      (int)cr.size(), 0, nullptr, nullptr, written, sizeof written, err, sizeof err);
    if (failed) {
        write_error_ = err;
        return false;
    }
    written_ = written;
    // The changes are in the new file now. The open file keeps its values: the form shows them again.
    edits_.clear();
    moves_.clear();
    typed_.clear();
    creates_.clear();
    deletes_.clear();
    form_row_ = -1;
    checked_generation_ = -1;
    edit_generation_++;
    return true;
}

// The toolbar's Check and Write

void ScoutApp::draw_edit_toolbar(float check_x, float write_x, float y) {
    bool any = pending();
    ImGui::SetCursorScreenPos(ImVec2(check_x, y));
    if (button(ICON_CIRCLE_CHECK, "Check", any) && !check_edits())
        sound(ALERT);
    tip("Run every check of the write on the changes\nNothing is written");
    ImGui::SetCursorScreenPos(ImVec2(write_x, y));
    bool save = opened_->d.is_save;
    if (button(ICON_PENCIL, save ? "Write new save" : "Write new database", any, true)) {
        check_edits();
        std::snprintf(write_target_, sizeof write_target_, "%s", default_target().c_str());
        written_.clear();
        write_error_.clear();
        write_open_ = true;
    }
    tip(save ? "Write the changes to a new save\nThis save stays as it is"
             : "Write the changes to a new database folder, which the game lists as a custom database\n"
               "This database stays as it is");
}

// The sidebar's list of changes

void ScoutApp::draw_changes() {
    float w = ImGui::GetContentRegionAvail().x;
    ImGui::Dummy(ImVec2(0, 20));
    ImVec2 h = ImGui::GetCursorScreenPos();
    ImGui::SetCursorScreenPos(ImVec2(h.x + 8.0f, h.y + 6.0f));
    heading("CHANGES");
    size_t n = change_count();
    if (n) {
        // The count in a pill of the accent (.badge).
        std::string count = std::to_string(n);
        ImVec2 m = measure(fonts.small_medium, count.c_str());
        float pw = std::max(22.0f, m.x + 12.0f), px = h.x + w - 26.0f - pw;
        ImGui::GetWindowDrawList()->AddRectFilled(ImVec2(px, h.y + 4.0f), ImVec2(px + pw, h.y + 24.0f), ACC, 10.0f);
        put(fonts.small_medium, ImVec2(px + (pw - m.x) * 0.5f, h.y + 14.0f - fsize(fonts.small_medium) * 0.5f),
            ink_on(ACC), count.c_str());
        ImGui::SetCursorScreenPos(ImVec2(h.x + w - 22.0f + 4.0f, h.y + 4.0f));
        if (bare_icon("##drop all", ICON_TRASH, FAINT, 18.0f)) {
            edits_.clear();
            moves_.clear();
            typed_.clear();
            creates_.clear();
            deletes_.clear();
            edit_generation_++;
        }
        tip("Drop every change");
    }
    ImGui::SetCursorScreenPos(ImVec2(h.x, h.y + 28.0f));
    if (!n) {
        ImGui::SetCursorScreenPos(ImVec2(h.x + 8.0f, h.y + 30.0f));
        text(fonts.small, FAINT, "None yet");
        ImGui::Dummy(ImVec2(0, 4));
        return;
    }
    int drop = -1, drop_move = -1;
    // Each change is a small card; a new one springs in from the left (0.34 s), a value the field does not take is red.
    // key: what the card changes (not its value), so that a card keeps its place and motion when a card above goes or
    // its own value changes, and two cards never share an id.
    auto line = [&](const std::string &key, const std::string &who, const std::string &what,
                    const std::string &tip_text, ImU32 what_colour = MUTE, bool *clicked = nullptr) {
        ImGui::PushID(key.c_str());
        ImVec2 at = ImGui::GetCursorScreenPos();
        const float H = 42.0f;
        float in = anim(ImGui::GetID("##in"), true, 0.34f, POP);
        bool bad = what_colour == RED;
        bool hover = ImGui::IsMouseHoveringRect(at, ImVec2(at.x + w, at.y + H));
        ImDrawList *dl = ImGui::GetWindowDrawList();
        float dx = -14.0f * (1.0f - in);
        ImVec2 a(at.x + dx, at.y), b(at.x + w + dx, at.y + H);
        dl->AddRectFilled(a, b, fade(bad ? RED_SOFT : PANE, in), 7.0f);
        dl->AddRect(a, b, fade(bad ? IM_COL32(0xf3, 0xc4, 0xc4, 255) : hover ? LINE : LINE2, in), 7.0f);
        ImGui::SetCursorScreenPos(ImVec2(a.x + 10.0f, at.y + 4.0f));
        clipped(fonts.medium, fade(INK, in), who.c_str(), a.x + w - 30.0f);
        ImGui::SetCursorScreenPos(ImVec2(a.x + 10.0f, at.y + 22.0f));
        clipped(fonts.small, fade(what_colour, in), what.c_str(), a.x + w - 30.0f);
        ImGui::SetCursorScreenPos(at);
        if (clicked) {
            if (ImGui::InvisibleButton("##open", ImVec2(w - 28.0f, H))) {
                *clicked = true;
                sound(TICK);
            }
        } else {
            ImGui::Dummy(ImVec2(w - 28.0f, H));
        }
        tip(tip_text.c_str());
        ImGui::SetCursorScreenPos(ImVec2(at.x + w - 27.0f, at.y + 11.0f));
        bool x = bare_icon("##drop", ICON_X, FAINT);
        tip("Drop this change");
        ImGui::SetCursorScreenPos(ImVec2(at.x, at.y + H + 3.0f));
        ImGui::Dummy(ImVec2(0, 0));
        ImGui::PopID();
        return x;
    };
    int drop_create_at = -1, drop_delete = -1, open_at = -1;
    for (int i = 0; i < (int)deletes_.size(); i++) {
        const PendingDelete &d = deletes_[i];
        if (line("delete " + std::to_string(d.kind) + " " + std::to_string(d.row), d.who, d.what,
                 std::string(d.kind == DELETE_CLUB ? "club " : "staff ") + std::to_string(d.row) + " is deleted", RED))
            drop_delete = i;
    }
    for (int i = 0; i < (int)creates_.size(); i++) {
        const PendingCreate &c = creates_[i];
        bool clicked = false;
        // key: the create's place and kind, so that its card keeps its place while its values change.
        if (line("create " + std::to_string(i) + " " + std::to_string(c.kind), c.who, c.what,
                 "Click to change it", ACC, &clicked))
            drop_create_at = i;
        if (clicked)
            open_at = i;
    }
    if (open_at >= 0)
        open_create(creates_[open_at].kind, creates_[open_at].from, open_at);
    if (drop_create_at >= 0)
        drop_create(drop_create_at);
    if (drop_delete >= 0) {
        deletes_.erase(deletes_.begin() + drop_delete);
        edit_generation_++;
    }
    for (int i = 0; i < (int)moves_.size(); i++) {
        const PendingMove &m = moves_[i];
        if (line("move " + std::to_string(m.staff), m.who, "Moves to " + m.to, "staff " + std::to_string(m.staff) + " to club " +
                                                            std::to_string(m.club)))
            drop_move = i;
    }
    std::string drop_typed;
    for (const auto &t : typed_) {
        // A value the field does not take: it blocks Check and Write until it is corrected or dropped.
        if (line("typed " + t.first, t.second.who, t.second.label + "  " + trim(t.second.text.c_str()) + " is not taken",
                 "Not a value this field takes\nCorrect it on the form, or drop it here", RED))
            drop_typed = t.first;
    }
    if (!drop_typed.empty()) {
        typed_.erase(drop_typed);
        edit_generation_++;
    }
    for (int i = 0; i < (int)edits_.size(); i++) {
        const Pending &p = edits_[i];
        std::string before = p.before.empty() ? "-" : p.before;
        if (line("edit " + p.table + " " + std::to_string(p.row) + " " + p.field, p.who, p.label + "  " + before + " \xE2\x86\x92 " + p.value,
                 p.table + " " + std::to_string(p.row) + " " + p.field + "=" + p.value))
            drop = i;
    }
    if (drop >= 0) {
        edits_.erase(edits_.begin() + drop);
        edit_generation_++;
    }
    if (drop_move >= 0) {
        moves_.erase(moves_.begin() + drop_move);
        edit_generation_++;
    }
}

// The drawer: the form

void ScoutApp::draw_edit_field(int i, float w) {
    const edit_field &f = form_[i];
    std::string key = field_key(f), shown = f.value, why;
    bool changed = false, bad = false;
    for (const Pending &p : edits_)
        if (p.table == f.table && p.row == f.row && p.field == f.field) {
            shown = p.value;
            changed = true;
        }
    auto t = typed_.find(key);
    if (t != typed_.end()) {
        shown = t->second.text;
        bad = true;
    }
    form_valid(f, bad ? trim(shown.c_str()) : std::string(f.value), why);
    ImGui::PushID(key.c_str());
    ImVec2 at = ImGui::GetCursorScreenPos();
    const float H = 28.0f;
    // One width for the boxes of a column: the two columns of attributes and positions take two digits.
    bool date = f.kind == EDIT_DATE;
    float box = f.kind == EDIT_ROW ? std::min(220.0f, w * 0.6f) : w > 250.0f ? 118.0f : date ? 104.0f : 46.0f;
    std::string label = field_label(f);
    float ty = at.y + (H - fsize(fonts.body)) * 0.5f;
    ImGui::SetCursorScreenPos(ImVec2(at.x, ty));
    clipped(fonts.body, f.locked[0] ? FAINT : INK2, label.c_str(), at.x + w - box - (changed ? 54.0f : 8.0f));
    ImGui::SetCursorScreenPos(at);
    ImGui::Dummy(ImVec2(w - box - 8.0f, H));
    {
        const char *meaning = field_tip(f);
        std::string tt = meaning ? std::string(meaning) : label;
        tt += "\n" + std::string(f.locked[0] ? f.locked : f.rule);
        tip(tt.c_str());
    }
    float bx = at.x + w - box;
    if (changed && f.value[0] && !bad && f.kind != EDIT_ROW) {
        std::string was = f.value;
        float ww = measure(fonts.small, was.c_str()).x;
        put(fonts.small, ImVec2(bx - 8.0f - ww, at.y + (H - fsize(fonts.small)) * 0.5f), FAINT, was.c_str());
        ImDrawList *dl = ImGui::GetWindowDrawList();
        float my = at.y + H * 0.5f;
        dl->AddLine(ImVec2(bx - 8.0f - ww, my), ImVec2(bx - 8.0f, my), FAINT);
    }
    if (f.kind == EDIT_ROW && !f.locked[0]) {
        // A row of another table (a club's division): the name of the row, and a list to choose from.
        ImGui::SetCursorScreenPos(ImVec2(bx, at.y + 1.0f));
        std::string chosen;
        if (row_picker("##row", f.target, shown, box, chosen, "No division"))
            form_set(i, chosen);
        std::string tt = changed ? "Was " + (std::string(f.value) == "none" ? std::string("no division")
                                                                            : row_name(f.target, std::atol(f.value))) +
                                       "\n" + f.rule
                                 : std::string(f.rule);
        tip(tt.c_str());
    } else if (f.locked[0]) {
        ImVec2 b0(bx, at.y + 2.0f), b1(bx + box, at.y + H - 2.0f);
        ImDrawList *dl = ImGui::GetWindowDrawList();
        dl->AddRectFilled(b0, b1, HEAD_BG, 6.0f);
        put(fonts.small, ImVec2(b0.x + 6.0f, b0.y + (H - 4.0f - fsize(fonts.small)) * 0.5f), FAINT, ICON_LOCK);
        ImGui::SetCursorScreenPos(ImVec2(b0.x + 22.0f, b0.y + (H - 4.0f - fsize(fonts.body)) * 0.5f));
        clipped(fonts.body, FAINT, shown.c_str(), b1.x - 4.0f);
        ImGui::SetCursorScreenPos(b0);
        ImGui::Dummy(ImVec2(box, H - 4.0f));
        tip(f.locked);
    } else {
        char buf[64];
        std::snprintf(buf, sizeof buf, "%s", shown.c_str());
        ImGui::SetCursorScreenPos(ImVec2(bx, at.y + 2.0f));
        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(7, 4));
        ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 8.0f);
        ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, 1.0f);
        bool focus = ImGui::GetActiveID() == ImGui::GetID("##v");
        ImGui::PushStyleColor(ImGuiCol_Border, v4(bad ? RED : changed || focus ? ACC : LINE));
        ImGui::PushStyleColor(ImGuiCol_FrameBg, v4(bad ? RED_SOFT : changed ? ACC_SOFT : PANE));
        ImGui::PushFont(fonts.body);
        ImGui::SetNextItemWidth(box);
        if (ImGui::InputText("##v", buf, sizeof buf, ImGuiInputTextFlags_AutoSelectAll))
            form_set(i, buf);
        if (focus) // the focus ring: 0 0 0 3px of the accent at 18 %
            ImGui::GetWindowDrawList()->AddRect(ImVec2(ImGui::GetItemRectMin().x - 2.0f, ImGui::GetItemRectMin().y - 2.0f),
                                                ImVec2(ImGui::GetItemRectMax().x + 2.0f, ImGui::GetItemRectMax().y + 2.0f),
                                                fade(ACC, 0.18f), 10.0f, 0, 3.0f);
        ImGui::PopFont();
        ImGui::PopStyleColor(2);
        ImGui::PopStyleVar(3);
        std::string tt = bad ? std::string("Not a value this field takes\n") + why
                             : changed ? "Was " + std::string(f.value[0] ? f.value : "none") + "\n" + f.rule
                                       : std::string(f.rule);
        tip(tt.c_str());
    }
    ImGui::SetCursorScreenPos(ImVec2(at.x, at.y + H + 2.0f));
    ImGui::Dummy(ImVec2(0, 0));
    ImGui::PopID();
}

void ScoutApp::draw_edit_drawer() {
    load_form();
    long row = form_row_;
    bool people = kind_ != SEARCH_TEAM;
    bool save = opened_->d.is_save;
    float w = ImGui::GetContentRegionAvail().x;
    ImVec2 at = ImGui::GetCursorScreenPos();
    ImDrawList *dl = ImGui::GetWindowDrawList();

    // The heading on the club's band: name, club and close. The band is drawn after the text (on the channel below
    // it), when its height is known.
    std::string name = row_label(row);
    std::string sub = people ? value_text("club", row) : value_text("division", row);
    ImVec2 b0(at.x + 10.0f, at.y + 10.0f);
    float bw = w - 20.0f;
    dl->ChannelsSplit(2);
    dl->ChannelsSetCurrent(1);
    ImGui::SetCursorScreenPos(ImVec2(b0.x + 16.0f, b0.y + 13.0f));
    // A database: the band holds Copy, Names (a person) and Delete beside Close.
    int tools = save ? 0 : people ? 3 : 2;
    ImGui::PushTextWrapPos(b0.x + bw - 48.0f - 34.0f * (float)tools - ImGui::GetWindowPos().x);
    text(fonts.title, CLUB_INK, name.c_str());
    ImGui::PopTextWrapPos();
    ImGui::SetCursorScreenPos(ImVec2(b0.x + 16.0f, ImGui::GetCursorScreenPos().y + 1.0f));
    text(fonts.body, fade(CLUB_INK, 0.9f), sub.empty() ? "-" : sub.c_str());
    float band_end = std::max(ImGui::GetCursorScreenPos().y + 11.0f, b0.y + 12.0f + 28.0f + 12.0f);
    ImGui::SetCursorScreenPos(ImVec2(b0.x + bw - 12.0f - 28.0f, b0.y + 12.0f));
    bool close = icon_button("##close", ICON_X, true, 28.0f, true);
    tip("Close\nEsc");
    if (tools) {
        float tx = b0.x + bw - 12.0f - 28.0f;
        ImGui::SetCursorScreenPos(ImVec2(tx -= 34.0f, b0.y + 12.0f));
        if (icon_button("##delete", ICON_TRASH, row >= 0, 28.0f, true)) {
            sound(TICK);
            open_delete();
        }
        tip(people ? "Delete this person\nEvery link to him goes too" : "Delete this club\nEvery link to it goes too");
        if (people) {
            ImGui::SetCursorScreenPos(ImVec2(tx -= 34.0f, b0.y + 12.0f));
            if (icon_button("##names", ICON_PENCIL, row >= 0, 28.0f, true)) {
                sound(TICK);
                open_names();
            }
            tip("Edit names");
        }
        ImGui::SetCursorScreenPos(ImVec2(tx -= 34.0f, b0.y + 12.0f));
        if (icon_button("##copy", ICON_PLUS, row >= 0, 28.0f, true)) {
            sound(TICK);
            int kind = !people ? EDIT_CREATE_CLUB : kind_ == SEARCH_PLAYER ? EDIT_CREATE_PLAYER : EDIT_CREATE_STAFF;
            open_create(kind, row);
        }
        tip(people ? "Create a copy of this person" : "Create a copy of this club");
    }
    dl->ChannelsSetCurrent(0);
    header_band(dl, b0, ImVec2(b0.x + bw, band_end));
    dl->ChannelsMerge();
    if (close) {
        selected_ = -1;
        ImGui::SetCursorScreenPos(at);
        return;
    }
    float y = band_end + 10.0f;

    // The tabs that have fields.
    static const char *const TAB_NAMES[] = {"Ability", "Attributes", "Positions", "Contract", "Club"};
    bool has[5] = {false, false, false, false, false};
    for (const edit_field &f : form_)
        if (f.kind != EDIT_TEXT) // the names are in the names box
            has[tab_of(f)] = true;
    if (people && save)
        has[TAB_CONTRACT] = true; // the move is there
    std::vector<int> shown_tabs;
    for (int k = 0; k < 5; k++)
        if (has[k])
            shown_tabs.push_back(k);
    if (shown_tabs.empty()) {
        ImGui::SetCursorScreenPos(ImVec2(at.x + 16.0f, y + 14.0f));
        ImGui::PushTextWrapPos(at.x + w - 16.0f - ImGui::GetWindowPos().x);
        text(fonts.body, form_error_.empty() ? MUTE : RED,
             form_error_.empty() ? "Edit mode changes nothing of this row." : form_error_.c_str());
        ImGui::PopTextWrapPos();
        return;
    }
    if (std::find(shown_tabs.begin(), shown_tabs.end(), edit_tab_) == shown_tabs.end())
        edit_tab_ = shown_tabs[0];
    std::vector<const char *> names;
    int on = 0;
    for (size_t k = 0; k < shown_tabs.size(); k++) {
        names.push_back(TAB_NAMES[shown_tabs[k]]);
        if (shown_tabs[k] == edit_tab_)
            on = (int)k;
    }
    ImGui::SetCursorScreenPos(ImVec2(at.x + 12.0f, y));
    int t = tabs("edit tabs", names.data(), nullptr, (int)names.size(), on, 12.0f);
    if (t >= 0)
        edit_tab_ = shown_tabs[t];
    y += TABS_H + 6.0f;
    ImGui::SetCursorScreenPos(ImVec2(at.x, y));

    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(16, 6));
    ImGui::BeginChild("##edit form", ImVec2(0, 0), ImGuiChildFlags_AlwaysUseWindowPadding);
    {
        // A new tab's fields come up 6 px into place (0.24 s).
        static int shown_tab = -1;
        static double tab_at = 0.0;
        if (shown_tab != edit_tab_) {
            shown_tab = edit_tab_;
            tab_at = ImGui::GetTime();
        }
        float in = still() ? 1.0f : ease((float)(ImGui::GetTime() - tab_at) / 0.24f, OUT);
        ImGui::SetCursorPosY(ImGui::GetCursorPosY() + 6.0f * (1.0f - in));
    }
    ImGui::PopStyleVar();
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0, 0));
    float fw = ImGui::GetContentRegionAvail().x;
    std::vector<int> list;
    for (int i = 0; i < (int)form_.size(); i++)
        if (form_[i].kind != EDIT_TEXT && tab_of(form_[i]) == edit_tab_)
            list.push_back(i);
    auto two_columns = [&](const std::vector<int> &items) {
        float half = (fw - 20.0f) * 0.5f;
        ImVec2 g0 = ImGui::GetCursorScreenPos();
        int rows = ((int)items.size() + 1) / 2;
        for (int k = 0; k < (int)items.size(); k++) {
            ImGui::SetCursorScreenPos(ImVec2(g0.x + (float)(k % 2) * (half + 20.0f), g0.y + (float)(k / 2) * 30.0f));
            draw_edit_field(items[k], half);
        }
        ImGui::SetCursorScreenPos(ImVec2(g0.x, g0.y + (float)rows * 30.0f));
        ImGui::Dummy(ImVec2(0, 0));
    };
    if (edit_tab_ == TAB_ATTRIBUTES) {
        // In the groups of the Scout drawer, across, then down.
        for (int g = -1; g < ATTR_GROUP_COUNT; g++) {
            std::vector<int> items;
            for (int i : list)
                if (attr_group_of(form_[i].field) == g)
                    items.push_back(i);
            if (items.empty())
                continue;
            ImGui::Dummy(ImVec2(0, 8));
            heading(g < 0 ? "Other" : ATTR_GROUPS[g].title, g >= 0 && ATTR_GROUPS[g].hidden ? ICON_EYE_OFF : nullptr);
            if (g >= 0 && ATTR_GROUPS[g].hidden)
                tip("The game uses these but never shows them");
            ImGui::Dummy(ImVec2(0, 4));
            two_columns(items);
        }
    } else if (edit_tab_ == TAB_POSITIONS) {
        ImGui::Dummy(ImVec2(0, 8));
        heading("Positions");
        tip(save ? "How well he plays each position and side, 1 to 20" : "1 to 20. 0 in a database means random");
        ImGui::Dummy(ImVec2(0, 4));
        two_columns(list);
    } else {
        ImGui::Dummy(ImVec2(0, 8));
        for (int i : list)
            draw_edit_field(i, fw);
    }
    if (edit_tab_ == TAB_CONTRACT && people) {
        // The move to another club: a save only.
        ImGui::Dummy(ImVec2(0, 14));
        heading("Club");
        ImGui::Dummy(ImVec2(0, 6));
        const PendingMove *move = nullptr;
        for (const PendingMove &m : moves_)
            if (m.staff == row)
                move = &m;
        std::string now = value_text("club", row);
        ImVec2 p = ImGui::GetCursorScreenPos();
        put(fonts.body, ImVec2(p.x, p.y + 6.0f), INK2, move ? ("Moves to " + move->to).c_str()
                                                            : (now.empty() ? "No club" : now.c_str()));
        ImGui::SetCursorScreenPos(ImVec2(p.x, p.y + 30.0f));
        bool can = save && kind_ == SEARCH_PLAYER;
        if (button(ICON_ARROW_UP, "Move to another club", can)) {
            move_find_[0] = 0;
            move_open_ = true;
        }
        tip(!save ? "A database takes no moves in this version. Move him in a save of the new game"
            : kind_ != SEARCH_PLAYER ? "Only players move"
                                     : "Takes him out of his squad and into the new club's squad, with his contract");
        if (move) {
            ImGui::SameLine(0, 8);
            if (button(nullptr, "Keep him here")) {
                long staff = move->staff;
                moves_.erase(std::remove_if(moves_.begin(), moves_.end(),
                                            [&](const PendingMove &m) { return m.staff == staff; }),
                             moves_.end());
                edit_generation_++;
            }
            tip("Drop the move");
        }
    }
    ImGui::Dummy(ImVec2(0, 14));
    ImGui::PopStyleVar();
    ImGui::EndChild();
    draw_move_popup();
}

// The move: a club from a team search by name

void ScoutApp::draw_move_popup() {
    if (move_open_) {
        ImGui::OpenPopup("Move to another club##modal");
        move_open_ = false;
    }
    ImGui::SetNextWindowSize(ImVec2(440, 0));
    if (!begin_modal("Move to another club##modal"))
        return;
    std::string who = row_label(form_row_);
    text(fonts.body, MUTE, who.c_str());
    ImGui::Spacing();
    if (ImGui::IsWindowAppearing())
        ImGui::SetKeyboardFocusHere();
    search_box("##club find", "Find a club by name", move_find_, sizeof move_find_, 400.0f);
    ImGui::Spacing();
    // The clubs, from a team search with the core, as the Teams list finds them.
    search s{};
    search_column *cols = nullptr;
    int count = 0;
    search_result r{};
    char err[512];
    bool ok = search_open(&s, &opened_->d, SEARCH_TEAM, err, sizeof err) == 0 &&
              search_columns_parse(&s, "name,nation,division", &cols, &count, err, sizeof err) == 0;
    std::string find = trim(move_find_);
    search_filter filter{};
    bool filtered = false;
    if (ok && !find.empty()) {
        std::string w = "name~" + find;
        filtered = search_filter_parse(&s, w.c_str(), &cols, &count, &filter, err, sizeof err) == 0;
    }
    if (ok)
        ok = search_run(&s, cols, count, filtered ? &filter : nullptr, filtered ? 1 : 0, "-reputation", 60, &r, err,
                        sizeof err) == 0;
    long chosen = -1;
    ImGui::BeginChild("##clubs", ImVec2(400, 300), ImGuiChildFlags_Borders);
    if (ok) {
        for (long k = 0; k < r.row_count; k++) {
            search_value v[3];
            char t[3][256];
            for (int c = 0; c < 3; c++) {
                search_value_get(&s, &cols[c], r.rows[k], &v[c]);
                search_value_text(&v[c], t[c], sizeof t[c]);
                search_value_free(&v[c]);
            }
            ImGui::PushID((int)k);
            ImVec2 p = ImGui::GetCursorScreenPos();
            if (ImGui::Selectable("##club", false, 0, ImVec2(0, 34.0f)))
                chosen = r.rows[k];
            put(fonts.body, ImVec2(p.x + 6.0f, p.y + 2.0f), INK, t[0]);
            std::string more = std::string(t[1]) + (t[2][0] ? "  \xC2\xB7  " : "") + t[2];
            put(fonts.small, ImVec2(p.x + 6.0f, p.y + 18.0f), MUTE, more.c_str());
            ImGui::PopID();
        }
        if (r.row_count == 0)
            text(fonts.body, FAINT, "No club has this name");
    } else {
        text(fonts.small, RED, err);
    }
    ImGui::EndChild();
    if (ok)
        search_result_free(&r);
    if (filtered)
        search_filter_free(&filter);
    search_columns_free(cols, count);
    ImGui::Spacing();
    if (button(nullptr, "Cancel") || ImGui::IsKeyPressed(ImGuiKey_Escape))
        ImGui::CloseCurrentPopup();
    if (chosen >= 0) {
        add_move(chosen);
        ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
}

// The write box: the check, the new file's name, what the write changes, then what it wrote

void ScoutApp::draw_write_modal() {
    if (write_open_) {
        ImGui::OpenPopup("###write modal");
        write_open_ = false;
    }
    bool save = opened_ && opened_->d.is_save;
    ImGui::SetNextWindowSize(ImVec2(560, 0));
    if (!begin_modal(save ? "Write the edited save###write modal" : "Write the edited database###write modal"))
        return;
    if (!written_.empty()) {
        std::string body = written_ + (save ? "\nLoad it in the game as any other save." :
                                              "\nThe game lists it as a custom database when you start a new game.") +
                           (save ? "\nMore changes start from the save that is open. To add to these changes, open the "
                                   "new save."
                                 : "\nMore changes start from the database that is open. To add to these changes, "
                                   "open the new database.");
        // The done message comes in with a small pop (0.44 s).
        float in = anim(ImGui::GetID("##written in"), true, 0.44f, POP);
        ImGui::SetCursorPosY(ImGui::GetCursorPosY() + 8.0f * (1.0f - in));
        callout(false, save ? "New save written" : "New database written", body.c_str());
        ImGui::Spacing();
        ImGui::Spacing();
        if (button(nullptr, save ? "Open the new save" : "Open the new database", true, true)) {
            std::snprintf(data_, sizeof data_, "%s", written_.c_str());
            written_.clear();
            ImGui::CloseCurrentPopup();
            ImGui::EndPopup();
            int keep = mode_;
            open_files();
            mode_ = opened_ ? keep : 0;
            return;
        }
        ImGui::SameLine(0, 8);
        if (button(nullptr, "Close") || ImGui::IsKeyPressed(ImGuiKey_Escape)) {
            written_.clear();
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
        return;
    }
    anim(ImGui::GetID("##written in"), false, 0.0f); // the next done message pops in again
    if (!checked_ok_ || !write_error_.empty()) {
        const std::string &why = !write_error_.empty() ? write_error_ : check_error_;
        callout(true, "The changes cannot be written", why.c_str());
        ImGui::Spacing();
        text(fonts.small, MUTE, "Nothing was written.");
        ImGui::Spacing();
        if (button(nullptr, "Close", true, true) || ImGui::IsKeyPressed(ImGuiKey_Escape)) {
            write_error_.clear();
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
        return;
    }
    text(fonts.small, MUTE, save ? "New file" : "New folder");
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(9, 6));
    ImGui::SetNextItemWidth(520);
    ImGui::InputText("##target", write_target_, sizeof write_target_);
    ImGui::PopStyleVar();
    tip(save ? "The game finds saves in its save folder" : "The game lists the folders of its Databases folder");
    ImGui::Spacing();
    size_t n = change_count();
    std::string what = std::to_string(n) + (n == 1 ? " change" : " changes") + ", checked";
    text(fonts.small, MUTE, what.c_str());
    ImGui::BeginChild("##notes", ImVec2(520, std::min(240.0f, 26.0f + 17.0f * (float)std::count(check_notes_.begin(),
                                                                                               check_notes_.end(),
                                                                                               '\n'))),
                      ImGuiChildFlags_Borders, ImGuiWindowFlags_HorizontalScrollbar);
    ImGui::PushFont(fonts.mono);
    ImGui::PushStyleColor(ImGuiCol_Text, v4(INK2));
    ImGui::TextUnformatted(check_notes_.c_str());
    ImGui::PopStyleColor();
    ImGui::PopFont();
    ImGui::EndChild();
    ImGui::Spacing();
    text(fonts.small, MUTE, save ? "This save stays as it is." : "This database stays as it is.");
    int a = modal_buttons("Write", "Cancel");
    if (a == 1)
        sound(write_edits(write_target_) ? OK : ALERT);
    else if (a == 2)
        ImGui::CloseCurrentPopup();
    ImGui::EndPopup();
}

// Open, or closing the window, with changes not yet written: ask first

void ScoutApp::close_file() {
    free_results();
    opened_.reset();
    compare_open_ = false;
    selected_ = -1;
    drawer_row_ = -1;
    drop_edits();
    mode_ = 0;
}

bool ScoutApp::may_quit() {
    if (!pending())
        return true;
    leave_ = 2;
    leave_open_ = true;
    return false;
}

void ScoutApp::draw_leave_modal() {
    if (leave_open_) {
        ImGui::OpenPopup("###leave modal");
        leave_open_ = false;
    }
    ImGui::SetNextWindowSize(ImVec2(460, 0));
    if (!begin_modal("Changes not written###leave modal"))
        return;
    size_t n = change_count();
    std::string body = std::to_string(n) + (n == 1 ? " change is" : " changes are") + " not written yet. " +
                       (leave_ == 2 ? "Closing the window drops them." : "Opening another file drops them.");
    ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + 420.0f);
    text(fonts.body, INK2, body.c_str());
    ImGui::PopTextWrapPos();
    int a = modal_buttons("Keep the changes", leave_ == 2 ? "Drop them and close" : "Drop them and open");
    if (a == 2 && !ImGui::IsKeyPressed(ImGuiKey_Escape)) {
        if (leave_ == 2)
            quit_now_ = true;
        else
            close_file();
        leave_ = 0;
        ImGui::CloseCurrentPopup();
    } else if (a) {
        leave_ = 0;
        ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
}
