// The screens of a database in Edit mode (full editor slice 7), in look 2 (theme.h): the whole database check and its
// fix, the create box, the delete box and the names box. The window holds no rule of its own: every check and write is
// the core's (dbcheck_database, dbcheck_fix, edit_database_create, delete_database, and names through
// edit_database_create), so what the window shows and writes is what --check-database, --fix-database, --create,
// --delete and --set print and write, and a refusal has the command line's words.
// Copyright (C) 2026 Bosman Editor authors. GPL v3 or later (LICENSE).
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <sstream>

#include "draw_util.h"
#include "imgui.h"
#include "labels.h"
#include "scout.h"
#include "scout_util.h"
#include "theme.h"

extern "C" {
#include "files.h"
#include "names.h"
#include "search.h"
}

using namespace theme;
using namespace draw;

// The positions a blank player may take, as the create of the core counts them (a position at 15 or more).
static const char *const POSITIONS[] = {"goalkeeper", "sweeper", "defender", "defensive_midfielder", "midfielder",
                                        "attacking_midfielder", "attacker", "wing_back"};
static const char *const POSITION_NAMES[] = {"Goalkeeper", "Sweeper", "Defender", "Defensive midfielder",
                                             "Midfielder", "Attacking midfielder", "Attacker", "Wing back"};
// The jobs of a staff member (club_job), as --create takes them.
static const char *const JOBS[] = {"",      "Chairman", "Director",  "Director",  "Director", "Manager",
                                   "Assistant manager", "Assistant manager", "Coach", "Scout", "Physio"};

static const char *const KIND_WORDS[] = {"", "player", "staff member", "club"};

// The value of key in a list of key and value pairs, or "".
static std::string value_in(const std::vector<std::pair<std::string, std::string>> &list, const std::string &key) {
    for (const auto &p : list)
        if (p.first == key)
            return p.second;
    return std::string();
}

static bool is_date(const std::string &t) {
    if (t.size() != 10 || t[4] != '-' || t[7] != '-')
        return false;
    for (int i = 0; i < 10; i++)
        if (i != 4 && i != 7 && !std::isdigit((unsigned char)t[i]))
            return false;
    return true;
}

static bool is_whole(const std::string &t) {
    if (t.empty() || t.size() > 9)
        return false;
    for (char c : t)
        if (!std::isdigit((unsigned char)c))
            return false;
    return true;
}

// A row that rises 10 px into place when a list first shows, 35 ms after the row above it, 12 rows at most (0.52 s).
static float rise(double since, int k) {
    if (still())
        return 1.0f;
    float t = (float)((ImGui::GetTime() - since - 0.035 * std::min(k, 11)) / 0.52);
    return ease(std::max(0.0f, std::min(1.0f, t)), OUT);
}

// The main button in red, for a delete: the club colour of the look gives way to red for this one button.
static bool danger_button(const char *icon, const char *label, bool enabled) {
    ImU32 club = CLUB, ink = CLUB_INK;
    CLUB = RED;
    CLUB_INK = ink_on(RED);
    bool b = button(icon, label, enabled, true);
    CLUB = club;
    CLUB_INK = ink;
    return b;
}

// Rows and their names

const std::vector<std::string> &ScoutApp::row_labels(const char *table) {
    auto at = row_labels_.find(table);
    if (at != row_labels_.end())
        return at->second;
    std::vector<std::string> &out = row_labels_[table];
    if (!opened_)
        return out;
    int t = dataset_find_table(&opened_->d, table);
    if (t < 0)
        return out;
    char label[256];
    for (long r = 0; r < opened_->d.tables[t].rows; r++) {
        label[0] = 0;
        dataset_label(&opened_->d, t, r, label, sizeof label);
        out.push_back(label);
    }
    return out;
}

std::string ScoutApp::row_name(const char *table, long row) {
    const std::vector<std::string> &l = row_labels(table);
    if (row < 0 || row >= (long)l.size())
        return std::string();
    return l[row].empty() ? std::string(table) + " " + std::to_string(row) : l[row];
}

// A whole number at p, little end first, as the files hold it.
static int32_t int_at(const unsigned char *p) {
    return (int32_t)((uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24);
}

// Whether the name table holds text for the nation, as names_use (names.c) matches a row: the same text and the same
// nation, or no nation for a person with none. A name the table does not hold this way gets a new row.
bool ScoutApp::name_row_held(int kind, const std::string &text, long nation) {
    if (!opened_ || kind < 0 || kind >= NAMES_KINDS)
        return false;
    int t = dataset_find_table(&opened_->d, NAMES_TABLE[kind]), nations = dataset_find_table(&opened_->d, "nation");
    if (t < 0)
        return false;
    long nation_rows = nations >= 0 ? opened_->d.tables[nations].rows : 0;
    if (nation >= nation_rows)
        nation = -1;
    const schema_field *nf = schema_find_field(opened_->d.tables[t].record, "nation_id");
    const std::vector<std::string> &l = row_labels(NAMES_TABLE[kind]);
    char err[200];
    for (long r = 0; r < (long)l.size(); r++) {
        if (l[r] != text)
            continue;
        const unsigned char *rec = nf ? dataset_row(&opened_->d, t, r, err, sizeof err) : nullptr;
        if (!rec)
            continue;
        int32_t rn = int_at(rec + nf->offset);
        if (nation >= 0 ? rn == nation : rn < 0 || rn >= nation_rows)
            return true;
    }
    return false;
}

// The nation of a person (a row of the staff table), or -1.
long ScoutApp::person_nation(long staff) {
    if (!opened_)
        return -1;
    int t = dataset_find_table(&opened_->d, "staff");
    char err[200];
    const unsigned char *rec = t >= 0 ? dataset_row(&opened_->d, t, staff, err, sizeof err) : nullptr;
    const schema_field *nf = rec ? schema_find_field(opened_->d.tables[t].record, "nation") : nullptr;
    return nf ? int_at(rec + nf->offset) : -1;
}

bool ScoutApp::row_picker(const char *id, const char *table, const std::string &value, float w, std::string &chosen,
                          const char *none_label, const std::vector<std::pair<std::string, std::string>> &extra) {
    ImGui::PushID(id);
    std::string shown;
    if (value.empty())
        shown = "Choose";
    else if (value == "none")
        shown = none_label ? none_label : "None";
    else {
        for (const auto &e : extra)
            if (e.first == value)
                shown = e.second;
        if (shown.empty())
            shown = row_name(table, std::strtol(value.c_str(), nullptr, 10));
    }
    ImVec2 at = ImGui::GetCursorScreenPos();
    if (field_box("##box", shown.c_str(), w, true, false, value.empty() ? FAINT : INK)) {
        sound(TICK);
        picker_find_[0] = 0;
        ImGui::OpenPopup("##rows");
    }
    bool picked = false;
    ImGui::SetNextWindowPos(ImVec2(at.x, at.y + 30.0f));
    ImGui::SetNextWindowSize(ImVec2(std::max(w, 280.0f), 0));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(8, 8));
    if (begin_popup("##rows")) {
        if (ImGui::IsWindowAppearing())
            ImGui::SetKeyboardFocusHere();
        search_box("##find", "Find by name", picker_find_, sizeof picker_find_, std::max(w, 280.0f) - 16.0f);
        std::string find = trim(picker_find_);
        for (char &c : find)
            c = (char)std::tolower((unsigned char)c);
        ImGui::BeginChild("##list", ImVec2(0, 240.0f));
        auto item = [&](const std::string &v, const std::string &label, bool faint) {
            ImGui::PushID(v.c_str());
            ImVec2 p = ImGui::GetCursorScreenPos();
            if (ImGui::Selectable("##it", v == value, 0, ImVec2(0, 24.0f))) {
                chosen = v;
                picked = true;
                sound(TICK);
                ImGui::CloseCurrentPopup();
            }
            put(fonts.body, ImVec2(p.x + 6.0f, p.y + (24.0f - fsize(fonts.body)) * 0.5f), faint ? MUTE : INK,
                label.c_str());
            ImGui::PopID();
        };
        if (none_label && find.empty())
            item("none", none_label, true);
        for (const auto &e : extra)
            if (find.empty())
                item(e.first, e.second, true);
        const std::vector<std::string> &l = row_labels(table);
        int shown_rows = 0;
        for (long r = 0; r < (long)l.size() && shown_rows < 300; r++) {
            std::string low = l[r];
            for (char &c : low)
                c = (char)std::tolower((unsigned char)c);
            if (!find.empty() && low.find(find) == std::string::npos)
                continue;
            item(std::to_string(r), l[r].empty() ? std::string(table) + " " + std::to_string(r) : l[r], false);
            shown_rows++;
        }
        if (!shown_rows)
            text(fonts.body, FAINT, find.empty() ? "None" : "No row has this name");
        ImGui::EndChild();
        ImGui::EndPopup();
    }
    ImGui::PopStyleVar();
    ImGui::PopID();
    return picked;
}

// The toolbar of a database: Check database and Create (with its menu: a player, a staff member or a club).

float ScoutApp::db_toolbar_width() const {
    auto bw = [](const char *icon, const char *label) {
        return 10.0f + measure(fonts.medium, icon).x + 6.0f + measure(fonts.medium, label).x + 10.0f;
    };
    return bw(ICON_LIST_CHECKS, "Check database") + 8.0f + bw(ICON_PLUS, "Create");
}

void ScoutApp::draw_db_toolbar(float x, float y) {
    ImGui::SetCursorScreenPos(ImVec2(x, y));
    if (button(ICON_LIST_CHECKS, "Check database")) {
        if (run_db_check())
            sound(dbcheck_faults_.empty() ? OK : ALERT);
        else
            sound(ALERT);
        dbcheck_open_ = true;
    }
    tip("Check every file of the database against the schema\nNothing is written");
    ImGui::SameLine(0, 8);
    ImVec2 at = ImGui::GetCursorScreenPos();
    if (button(ICON_PLUS, "Create"))
        ImGui::OpenPopup("##create menu");
    tip("A new player, staff member or club\nIt goes into the changes, and the write makes it");
    ImGui::SetNextWindowPos(ImVec2(at.x, at.y + 32.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(6, 6));
    if (begin_popup("##create menu")) {
        static const char *const ITEMS[] = {"Player", "Staff member", "Club"};
        static const char *const ICONS[] = {ICON_USER, ICON_BRIEFCASE, ICON_SHIELD};
        for (int k = 0; k < 3; k++) {
            ImGui::PushID(k);
            ImVec2 p = ImGui::GetCursorScreenPos();
            if (ImGui::Selectable("##item", false, 0, ImVec2(170.0f, 26.0f))) {
                sound(TICK);
                open_create(k + 1, -1);
            }
            put(fonts.body, ImVec2(p.x + 6.0f, p.y + (26.0f - fsize(fonts.body)) * 0.5f), MUTE, ICONS[k]);
            put(fonts.body, ImVec2(p.x + 30.0f, p.y + (26.0f - fsize(fonts.body)) * 0.5f), INK, ITEMS[k]);
            ImGui::PopID();
        }
        ImGui::EndPopup();
    }
    ImGui::PopStyleVar();
}

// The whole database check

bool ScoutApp::run_db_check() {
    dbcheck_ran_ = false;
    dbcheck_text_.clear();
    dbcheck_error_.clear();
    dbcheck_faults_.clear();
    dbcheck_notes_.clear();
    dbcheck_fixable_ = 0;
    fixed_.clear();
    fix_error_.clear();
    fix_lines_.clear();
    fix_nothing_ = false;
    dbcheck_at_ = ImGui::GetTime();
    if (!opened_ || opened_->d.is_save)
        return false;
    std::string path = trim(data_);
    dbcheck_report r;
    char err[2048];
    if (dbcheck_database(&opened_->s, path.c_str(), &r, err, sizeof err)) {
        dbcheck_error_ = err;
        return false;
    }
    char *t = dbcheck_text(&r, 0);
    if (!t) {
        dbcheck_report_free(&r);
        dbcheck_error_ = "Out of memory.";
        return false;
    }
    dbcheck_text_ = t;
    std::free(t);
    for (int i = 0; i < r.count; i++)
        dbcheck_faults_.push_back(Fault{r.faults[i].fixable != 0, r.faults[i].text});
    for (int i = 0; i < r.note_count; i++)
        dbcheck_notes_.push_back(r.notes[i]);
    dbcheck_fixable_ = r.fixable;
    dbcheck_report_free(&r);
    char *out = edit_default_folder(path.c_str(), "fixed", err, sizeof err);
    // A path too long for the box stays out of it: the fix then takes the same default folder itself.
    std::snprintf(fix_target_, sizeof fix_target_, "%s", out && std::strlen(out) < sizeof fix_target_ ? out : "");
    std::free(out);
    dbcheck_ran_ = true;
    return true;
}

bool ScoutApp::fix_database(const std::string &target) {
    fixed_.clear();
    fix_error_.clear();
    fix_lines_.clear();
    fix_nothing_ = false;
    fix_left_ = 0;
    if (!opened_ || opened_->d.is_save)
        return false;
    std::string path = trim(data_), out = trim(target.c_str());
    char written[4200] = "", err[2048] = "";
    if (!out.empty() && out.find('/') == std::string::npos && out.find('\\') == std::string::npos) {
        // A bare name goes beside the default folder, as in the write box, not in the app's working folder.
        char *def = edit_default_folder(path.c_str(), "fixed", err, sizeof err);
        std::string base = def ? folder_of(def) : std::string();
        std::free(def);
        err[0] = 0;
        if (!base.empty()) {
            char *joined = path_join(base.c_str(), out.c_str());
            if (joined)
                out = joined;
            std::free(joined);
        }
    }
    dbcheck_report left;
    int r = dbcheck_fix(&opened_->s, path.c_str(), out.empty() ? nullptr : out.c_str(), nullptr, 0, written,
                        sizeof written, &left, err, sizeof err);
    if (r == 1) {
        fix_error_ = err;
        return false;
    }
    if (r == 2) {
        fix_nothing_ = true;
        dbcheck_report_free(&left);
        return false;
    }
    fixed_ = written;
    if (r == 3)
        fix_error_ = std::string("The new folder cannot be checked again: ") + err;
    fix_left_ = r == 3 ? 0 : left.count;
    std::string left_text;
    if (r != 3 && left.count) {
        // The faults left, as --fix-database prints them after the fixes.
        char *t = dbcheck_text(&left, 0);
        left_text = "Faults of the new folder, to fix by hand:\n" + std::string(t ? t : "");
        std::free(t);
    }
    if (r != 3)
        dbcheck_report_free(&left);
    // The fixes, as --fix-database prints them: the lines of the folder's note from "with these fixes:" on.
    char *note = path_join(fixed_.c_str(), "bosman_fixed.txt");
    std::ifstream f(note ? note : "", std::ios::binary);
    std::free(note);
    std::stringstream all;
    all << f.rdbuf();
    std::string s = all.str();
    size_t at = s.find("with these fixes:\n");
    fix_lines_ = (at == std::string::npos ? std::string() : s.substr(at)) + left_text;
    return true;
}

void ScoutApp::draw_dbcheck_modal() {
    if (dbcheck_open_) {
        ImGui::OpenPopup("###dbcheck modal");
        dbcheck_open_ = false;
    }
    ImGui::SetNextWindowSize(ImVec2(640, 0));
    std::string title = "Database check: " + opened_name_ + "###dbcheck modal";
    if (!begin_modal(title.c_str()))
        return;
    const float W = 596.0f;
    ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + W);
    if (!fixed_.empty()) {
        // The fix is written: where, what it fixed, and what is left to fix by hand.
        float in = anim(ImGui::GetID("##fixed in"), true, 0.44f, POP);
        ImGui::SetCursorPosY(ImGui::GetCursorPosY() + 8.0f * (1.0f - in));
        std::string body = fixed_ + "\nThe game lists it as a custom database when you start a new game." +
                           (fix_left_ ? "\n" + std::to_string(fix_left_) +
                                            (fix_left_ == 1 ? " fault is" : " faults are") + " left to fix by hand."
                                      : std::string());
        callout(!fix_error_.empty(), "Fixed database written", (fix_error_.empty() ? body : body + "\n" + fix_error_).c_str());
        ImGui::Spacing();
        if (!fix_lines_.empty()) {
            ImGui::BeginChild("##fixes", ImVec2(W, std::min(180.0f, 24.0f + 17.0f * (float)std::count(fix_lines_.begin(),
                                                                                                    fix_lines_.end(), '\n'))),
                              ImGuiChildFlags_Borders, ImGuiWindowFlags_HorizontalScrollbar);
            ImGui::PushFont(fonts.mono);
            ImGui::PushStyleColor(ImGuiCol_Text, v4(INK2));
            ImGui::TextUnformatted(fix_lines_.c_str());
            ImGui::PopStyleColor();
            ImGui::PopFont();
            ImGui::EndChild();
        }
        ImGui::PopTextWrapPos();
        ImGui::Spacing();
        ImGui::Spacing();
        if (button(ICON_FOLDER_OPEN, "Open the fixed database", !pending(), true)) {
            std::snprintf(data_, sizeof data_, "%s", fixed_.c_str());
            fixed_.clear();
            ImGui::CloseCurrentPopup();
            ImGui::EndPopup();
            int keep = mode_;
            open_files();
            mode_ = opened_ ? keep : 0;
            return;
        }
        tip(pending() ? "Write or drop the changes first" : "Open it here, in place of this database");
        ImGui::SameLine(0, 8);
        if (button(nullptr, "Close") || escape_closes_box()) {
            fixed_.clear();
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
        return;
    }
    anim(ImGui::GetID("##fixed in"), false, 0.0f);
    if (!dbcheck_ran_) {
        callout(true, "The database cannot be checked", dbcheck_error_.c_str());
        ImGui::PopTextWrapPos();
        ImGui::Spacing();
        if (button(nullptr, "Close", true, true) || escape_closes_box())
            ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
        return;
    }
    text(fonts.body, MUTE, "The app read every file of the database and checked it against the schema. It changed "
                           "nothing.");
    ImGui::PopTextWrapPos();
    ImGui::Spacing();
    // The four counts, which count up once (0.6 s, cubic out) after the box opens.
    {
        int staff = dataset_find_table(&opened_->d, "staff"), clubs = dataset_find_table(&opened_->d, "club");
        long people = staff >= 0 ? opened_->d.tables[staff].rows : 0;
        long club_rows = clubs >= 0 && opened_->d.tables[clubs].span_count > 0 ? opened_->d.tables[clubs].spans[0].rows
                         : clubs >= 0                                       ? opened_->d.tables[clubs].rows
                                                                            : 0;
        struct {
            long n;
            const char *label;
            ImU32 colour;
        } tiles[4] = {{people, "People read", INK},
                      {club_rows, "Clubs read", INK},
                      {(long)dbcheck_faults_.size(), "Faults", dbcheck_faults_.empty() ? INK : RED},
                      {dbcheck_fixable_, "The app can fix", dbcheck_fixable_ ? GREEN : INK}};
        float k = still() ? 1.0f
                          : ease(std::max(0.0f, std::min(1.0f, (float)(ImGui::GetTime() - dbcheck_at_ - 0.24) / 0.6f)),
                                 OUT);
        ImVec2 p = ImGui::GetCursorScreenPos();
        float tw = (W - 3 * 10.0f) / 4.0f;
        ImDrawList *dl = ImGui::GetWindowDrawList();
        for (int i = 0; i < 4; i++) {
            ImVec2 a(p.x + (float)i * (tw + 10.0f), p.y), b(a.x + tw, p.y + 62.0f);
            dl->AddRectFilled(a, b, HEAD_BG, 12.0f);
            std::string n = thousands((long)std::lround((double)tiles[i].n * k));
            put(fonts.kpi, ImVec2(a.x + 14.0f, a.y + 8.0f), tiles[i].colour, n.c_str());
            put(fonts.small, ImVec2(a.x + 14.0f, a.y + 38.0f), MUTE, tiles[i].label);
        }
        ImGui::Dummy(ImVec2(W, 70.0f));
    }
    // A group of faults: a heading with its count, and one row for each fault.
    auto group = [&](bool fixable, const char *heading_text, const char *icon) {
        int n = 0;
        for (const Fault &f : dbcheck_faults_)
            n += f.fixable == fixable;
        if (!n)
            return;
        ImGui::Spacing();
        ImVec2 p = ImGui::GetCursorScreenPos();
        ImDrawList *dl = ImGui::GetWindowDrawList();
        dl->AddRectFilled(p, ImVec2(p.x + W, p.y + 34.0f), HEAD_BG, 12.0f, ImDrawFlags_RoundCornersTop);
        put(fonts.medium, ImVec2(p.x + 14.0f, p.y + (34.0f - fsize(fonts.medium)) * 0.5f), INK2, icon);
        put(fonts.medium, ImVec2(p.x + 38.0f, p.y + (34.0f - fsize(fonts.medium)) * 0.5f), INK, heading_text);
        std::string c = std::to_string(n);
        ImVec2 m = measure(fonts.small_medium, c.c_str());
        float pw = std::max(22.0f, m.x + 12.0f);
        ImU32 soft = fixable ? GREEN_SOFT : RED_SOFT, ink = fixable ? GREEN : RED;
        dl->AddRectFilled(ImVec2(p.x + W - 14.0f - pw, p.y + 7.0f), ImVec2(p.x + W - 14.0f, p.y + 27.0f), soft, 10.0f);
        put(fonts.small_medium, ImVec2(p.x + W - 14.0f - pw + (pw - m.x) * 0.5f, p.y + 17.0f - fsize(fonts.small_medium) * 0.5f),
            ink, c.c_str());
        ImGui::Dummy(ImVec2(W, 34.0f));
        int k = 0;
        for (const Fault &f : dbcheck_faults_) {
            if (f.fixable != fixable)
                continue;
            // After the box's drop (0.24 s), as the groups of the mockup wait 220 ms.
            float in = rise(dbcheck_at_ + 0.22, k++);
            ImVec2 q = ImGui::GetCursorScreenPos();
            q.y += 10.0f * (1.0f - in);
            ImGui::SetCursorScreenPos(ImVec2(q.x + 46.0f, q.y + 8.0f));
            ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + W - 46.0f - (fixable ? 60.0f : 16.0f));
            text(fonts.body, fade(INK, in), f.text.c_str());
            ImGui::PopTextWrapPos();
            float h = ImGui::GetCursorScreenPos().y - q.y + 6.0f;
            put(fonts.body, ImVec2(q.x + 16.0f, q.y + 8.0f), fade(fixable ? GREEN : RED, in),
                fixable ? ICON_CIRCLE_CHECK : ICON_ALERT);
            if (fixable) {
                ImVec2 fm = measure(fonts.small_medium, "fix");
                ImVec2 a(q.x + W - 14.0f - fm.x - 14.0f, q.y + 8.0f);
                dl->AddRectFilled(a, ImVec2(a.x + fm.x + 14.0f, a.y + 20.0f), fade(GREEN_SOFT, in), 10.0f);
                put(fonts.small_medium, ImVec2(a.x + 7.0f, a.y + 10.0f - fsize(fonts.small_medium) * 0.5f),
                    fade(GREEN, in), "fix");
            }
            dl->AddLine(ImVec2(q.x, q.y + h), ImVec2(q.x + W, q.y + h), LINE2);
            ImGui::SetCursorScreenPos(ImVec2(q.x, q.y + h - 10.0f * (1.0f - in) + 1.0f));
            ImGui::Dummy(ImVec2(W, 0));
        }
        ImVec2 e = ImGui::GetCursorScreenPos();
        dl->AddRect(ImVec2(p.x, p.y), ImVec2(p.x + W, e.y), LINE2, 12.0f);
    };
    ImGui::BeginChild("##faults", ImVec2(W + 4.0f, std::min(360.0f, 40.0f + 70.0f * (float)(dbcheck_faults_.size() +
                                                                                              (dbcheck_notes_.empty() ? 0 : 1)))),
                      ImGuiChildFlags_None);
    if (dbcheck_faults_.empty()) {
        callout(false, "No fault found", "The game can load this database as it is.");
    }
    group(true, "The app fixes these when it writes a new folder", ICON_CHECK);
    group(false, "You fix these yourself", ICON_ALERT);
    if (!dbcheck_notes_.empty()) {
        ImGui::Spacing();
        ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + W);
        for (const std::string &n : dbcheck_notes_)
            text(fonts.small, MUTE, n.c_str());
        ImGui::PopTextWrapPos();
    }
    ImGui::EndChild();
    if (!fix_error_.empty() || fix_nothing_) {
        ImGui::Spacing();
        ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + W);
        callout(!fix_nothing_, fix_nothing_ ? "Nothing to fix" : "No folder was written",
                fix_nothing_ ? "The database has no fault that the fix mends. No folder was written." : fix_error_.c_str());
        ImGui::PopTextWrapPos();
    }
    if (dbcheck_fixable_) {
        ImGui::Spacing();
        text(fonts.small, MUTE, "New folder");
        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(9, 6));
        ImGui::SetNextItemWidth(W);
        ImGui::InputText("##fix target", fix_target_, sizeof fix_target_);
        ImGui::PopStyleVar();
        tip("The game lists the folders of its Databases folder\nThis database stays as it is");
    }
    ImGui::Spacing();
    ImGui::Spacing();
    if (button(ICON_FILE, "Copy report")) {
        ImGui::SetClipboardText(dbcheck_text_.c_str());
        sound(TICK);
    }
    tip("The report as --check-database prints it");
    float right = ImGui::GetWindowPos().x + ImGui::GetWindowWidth() - 22.0f;
    float fix_w = 10.0f + measure(fonts.medium, ICON_CHECK).x + 6.0f + measure(fonts.medium, "Fix and write a new folder").x + 10.0f;
    float close_w = 20.0f + measure(fonts.medium, "Close").x;
    ImGui::SameLine(0, 0);
    ImGui::SetCursorScreenPos(ImVec2(right - fix_w - 8.0f - close_w, ImGui::GetCursorScreenPos().y));
    if (button(nullptr, "Close") || escape_closes_box()) {
        fix_error_.clear();
        fix_nothing_ = false;
        ImGui::CloseCurrentPopup();
    }
    ImGui::SameLine(0, 8);
    if (button(ICON_CHECK, "Fix and write a new folder", dbcheck_fixable_ > 0, true))
        sound(fix_database(fix_target_) ? OK : ALERT);
    tip(dbcheck_fixable_ ? "Writes a new folder with the counts and the links that point to nothing mended\n"
                           "This database stays as it is"
                         : "Nothing here is a fault the app fixes");
    ImGui::EndPopup();
}

// Create

void ScoutApp::open_create(int kind, long from, int edit) {
    create_kind_ = kind;
    create_from_ = from;
    create_edit_ = edit;
    create_error_.clear();
    create_vals_.clear();
    create_club_ = 0;
    if (edit >= 0 && edit < (int)creates_.size()) {
        create_kind_ = creates_[edit].kind;
        create_from_ = creates_[edit].from;
        create_vals_ = creates_[edit].fields;
        create_club_ = creates_[edit].club_create;
    }
    create_rows_ok();
    create_open_ = true;
}

// Create needs a game that lists needed_names (schema_rows_ok): the box says so when it opens, and refuses its button.
bool ScoutApp::create_rows_ok() {
    char err[600];
    if (opened_ && !schema_rows_ok(&opened_->s, "Create", err, sizeof err)) {
        create_error_ = err;
        return false;
    }
    return true;
}

bool ScoutApp::create_set(const std::string &key, const std::string &value) {
    std::string v = trim(value.c_str());
    auto at = std::find_if(create_vals_.begin(), create_vals_.end(),
                           [&](const std::pair<std::string, std::string> &p) { return p.first == key; });
    if (v.empty()) {
        if (at != create_vals_.end())
            create_vals_.erase(at);
        return true;
    }
    if (key == "staff.club") {
        // "new:k", as the club picker gives it: the k-th create (from 1), a club. "new", as --set staff new club=new:
        // the club of the last create of a club before this one. Any other club is no create.
        int last = create_edit_ >= 0 ? create_edit_ : (int)creates_.size();
        if (v.rfind("new:", 0) == 0) {
            int k = std::atoi(v.c_str() + 4);
            if (k < 1 || k > last || creates_[k - 1].kind != EDIT_CREATE_CLUB)
                return false;
            create_club_ = k;
            v = "new";
        } else if (v == "new") {
            if (!create_club_)
                for (int k = 0; k < last; k++)
                    if (creates_[k].kind == EDIT_CREATE_CLUB)
                        create_club_ = k + 1;
        } else {
            create_club_ = 0;
        }
    }
    if (at != create_vals_.end())
        at->second = v;
    else
        create_vals_.push_back({key, v});
    return true;
}

bool ScoutApp::create_done() {
    create_error_.clear();
    if (!create_rows_ok())
        return false;
    bool person = create_kind_ != EDIT_CREATE_CLUB, blank = create_from_ < 0;
    auto given = [&](const char *key) { return !value_in(create_vals_, key).empty(); };
    // What the blank form needs, before the core's own checks at Check and Write.
    std::vector<std::string> missing;
    if (person && blank) {
        if (!given("staff.born"))
            missing.push_back("a date of birth");
        if (!given("staff.nation"))
            missing.push_back("a nation");
        if (!given("staff.club"))
            missing.push_back("a club (or No club)");
        if (create_kind_ == EDIT_CREATE_PLAYER) {
            bool position = false;
            for (const char *p : POSITIONS)
                position |= std::atoi(value_in(create_vals_, std::string("player.") + p).c_str()) >= 15;
            if (!position)
                missing.push_back("a position");
            if (!given("player.current_ability") || !given("player.potential_ability"))
                missing.push_back("current and potential ability");
        } else {
            // A staff member at a club needs a job. With no club he gets none (create.c).
            if (value_in(create_vals_, "staff.club") != "none" && !given("staff.club_job"))
                missing.push_back("a job");
            if (!given("non_player.current_ability") || !given("non_player.potential_ability"))
                missing.push_back("current and potential ability");
        }
    }
    if (!person) {
        if (!given("club.name"))
            missing.push_back("a name");
        if (blank) {
            if (!given("club.nation"))
                missing.push_back("a nation");
            if (!given("club.division"))
                missing.push_back("a division");
            if (!given("club.stadium"))
                missing.push_back("a stadium");
            if (!given("club.reputation"))
                missing.push_back("a reputation");
        }
    }
    if (!missing.empty()) {
        std::string m = "Give ";
        for (size_t i = 0; i < missing.size(); i++)
            m += (i == 0 ? "" : i + 1 == missing.size() ? " and " : ", ") + missing[i];
        create_error_ = m + " first.";
        return false;
    }
    for (const auto &f : create_vals_) {
        const std::string &k = f.first, &v = f.second;
        bool date = k == "staff.born" || k == "staff.contract_end";
        bool row = k == "staff.nation" || k == "staff.club" || k == "club.nation" || k == "club.division" ||
                   k == "club.stadium";
        bool name = k == "staff.first_name" || k == "staff.second_name" || k == "staff.common_name" ||
                    k == "club.name" || k == "club.short_name";
        if (date && !is_date(v)) {
            create_error_ = "A date as YYYY-MM-DD, such as 1987-05-04.";
            return false;
        }
        if (!date && !row && !name && !is_whole(v)) {
            create_error_ = "A whole number for each number field.";
            return false;
        }
        if (name && k != "club.name" && k != "club.short_name") {
            char bytes[NAMES_MAX_BYTES + 1], err[400];
            if (names_encode(v.c_str(), bytes, sizeof bytes, err, sizeof err)) {
                create_error_ = err;
                return false;
            }
        }
    }
    PendingCreate c;
    c.kind = create_kind_;
    c.from = create_from_;
    c.fields = create_vals_;
    c.club_create = value_in(create_vals_, "staff.club") == "new" ? create_club_ : 0;
    std::string copy = blank ? std::string() : person ? row_label(create_from_) : row_name("club", create_from_);
    if (person) {
        std::string common = value_in(c.fields, "staff.common_name"), first = value_in(c.fields, "staff.first_name"),
                    second = value_in(c.fields, "staff.second_name");
        c.who = !common.empty() ? common : first + (first.empty() || second.empty() ? "" : " ") + second;
        if (c.who.empty())
            c.who = blank ? "New " + std::string(KIND_WORDS[c.kind]) : "Copy of " + copy;
        std::string club = value_in(c.fields, "staff.club");
        std::string at = club == "none"  ? "no club"
                         : club == "new" ? (c.club_create > 0 ? creates_[c.club_create - 1].who : std::string("new club"))
                         : club.empty()  ? std::string()
                                         : row_name("club", std::strtol(club.c_str(), nullptr, 10));
        c.what = (blank ? "New " : "New copy, ") + std::string(KIND_WORDS[c.kind]) + (at.empty() ? "" : ", " + at);
    } else {
        c.who = value_in(c.fields, "club.name");
        std::string div = value_in(c.fields, "club.division");
        c.what = std::string(blank ? "New club" : "New copy of " + copy) +
                 (div.empty() || div == "none" ? "" : ", " + row_name("club_comp", std::strtol(div.c_str(), nullptr, 10)));
    }
    if (create_edit_ >= 0 && create_edit_ < (int)creates_.size()) {
        c.id = creates_[create_edit_].id;
        creates_[create_edit_] = c;
    } else {
        c.id = ++create_ids_;
        creates_.push_back(c);
    }
    edit_generation_++;
    return true;
}

void ScoutApp::drop_create(int k) {
    if (k < 0 || k >= (int)creates_.size())
        return;
    // A person at this new club loses the club; the creates after it move down one.
    for (PendingCreate &c : creates_) {
        if (c.club_create == k + 1) {
            c.club_create = 0;
            c.fields.erase(std::remove_if(c.fields.begin(), c.fields.end(),
                                          [](const std::pair<std::string, std::string> &p) {
                                              return p.first == "staff.club";
                                          }),
                           c.fields.end());
            c.what = "New " + std::string(KIND_WORDS[c.kind]) + ", give a club";
        } else if (c.club_create > k + 1) {
            c.club_create--;
        }
    }
    creates_.erase(creates_.begin() + k);
    edit_generation_++;
}

void ScoutApp::draw_create_field(const char *label, const char *key, float w, const char *hint) {
    ImGui::PushID(key);
    ImVec2 at = ImGui::GetCursorScreenPos();
    put(fonts.small_medium, at, INK2, label);
    ImGui::SetCursorScreenPos(ImVec2(at.x, at.y + 20.0f));
    std::string v = value_in(create_vals_, key);
    char buf[160];
    std::snprintf(buf, sizeof buf, "%s", v.c_str());
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(9, 6));
    ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 8.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, 1.0f);
    ImGui::PushStyleColor(ImGuiCol_Border, v4(LINE));
    ImGui::PushFont(fonts.body);
    ImGui::SetNextItemWidth(w);
    if (ImGui::InputTextWithHint("##v", hint ? hint : "", buf, sizeof buf))
        create_set(key, buf);
    ImGui::PopFont();
    ImGui::PopStyleColor();
    ImGui::PopStyleVar(3);
    ImGui::SetCursorScreenPos(ImVec2(at.x, at.y + 58.0f));
    ImGui::Dummy(ImVec2(w, 0));
    ImGui::PopID();
}

void ScoutApp::draw_create_modal() {
    if (create_open_) {
        ImGui::OpenPopup("###create modal");
        create_open_ = false;
        create_at_ = ImGui::GetTime();
    }
    if (!opened_)
        return;
    ImGui::SetNextWindowSize(ImVec2(640, 0));
    bool person = create_kind_ != EDIT_CREATE_CLUB, blank = create_from_ < 0;
    std::string copy = blank ? std::string() : person ? row_label(create_from_) : row_name("club", create_from_);
    std::string title = (blank ? std::string("Create a ") + KIND_WORDS[create_kind_]
                               : "Copy " + copy) + "###create modal";
    if (!begin_modal(title.c_str()))
        return;
    const float W = 596.0f, half = (W - 16.0f) * 0.5f;
    ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + W);
    text(fonts.body, MUTE, blank ? "The new row goes into the changes. Nothing is written until you write a new database."
                                 : "Fields left empty keep the values of the copy. The new row goes into the changes.");
    ImGui::PopTextWrapPos();
    ImGui::Spacing();
    if (blank && create_edit_ < 0) {
        static const char *const KINDS[] = {"Player", "Staff", "Club"};
        int k = segmented("create kind", KINDS, nullptr, 3, create_kind_ - 1);
        if (k >= 0 && k + 1 != create_kind_) {
            // The values of a person stay when the kind changes between player and staff; the others go.
            int was = create_kind_;
            create_kind_ = k + 1;
            create_error_.clear();
            create_rows_ok();
            create_vals_.erase(std::remove_if(create_vals_.begin(), create_vals_.end(),
                                              [&](const std::pair<std::string, std::string> &p) {
                                                  bool keep = p.first.rfind("staff.", 0) == 0 &&
                                                              was != EDIT_CREATE_CLUB && create_kind_ != EDIT_CREATE_CLUB &&
                                                              p.first != "staff.club_job";
                                                  return !keep;
                                              }),
                               create_vals_.end());
        }
        ImGui::Spacing();
        person = create_kind_ != EDIT_CREATE_CLUB;
    }
    ImVec2 g = ImGui::GetCursorScreenPos();
    auto at = [&](int col, int row) { ImGui::SetCursorScreenPos(ImVec2(g.x + (float)col * (half + 16.0f), g.y + (float)row * 64.0f)); };
    const char *optional = blank ? "Optional" : "As the copy";
    auto picker = [&](int col, int row, const char *label, const char *key, const char *table, float w,
                      const char *none_label, const std::vector<std::pair<std::string, std::string>> &extra = {}) {
        at(col, row);
        ImVec2 p = ImGui::GetCursorScreenPos();
        put(fonts.small_medium, p, INK2, label);
        ImGui::SetCursorScreenPos(ImVec2(p.x, p.y + 20.0f));
        std::string chosen, v = value_in(create_vals_, key);
        if (row_picker(key, table, v, w, chosen, none_label, extra))
            create_set(key, chosen);
    };
    int rows = 0;
    if (person) {
        at(0, 0);
        draw_create_field("First name", "staff.first_name", half, optional);
        at(1, 0);
        draw_create_field("Second name", "staff.second_name", half, blank ? "" : optional);
        at(0, 1);
        draw_create_field("Common name, shown in place of both", "staff.common_name", half, optional);
        at(1, 1);
        draw_create_field("Date of birth", "staff.born", half, blank ? "YYYY-MM-DD" : optional);
        picker(0, 2, "Nation", "staff.nation", "nation", half, nullptr);
        std::vector<std::pair<std::string, std::string>> clubs;
        int before = create_edit_ >= 0 ? create_edit_ : (int)creates_.size();
        for (int k = 0; k < before; k++)
            if (creates_[k].kind == EDIT_CREATE_CLUB)
                clubs.push_back({"new:" + std::to_string(k + 1), "New club: " + creates_[k].who});
        {
            // The club picker shows a new club by its name; its value is "new".
            at(1, 2);
            ImVec2 p = ImGui::GetCursorScreenPos();
            put(fonts.small_medium, p, INK2, "Club");
            ImGui::SetCursorScreenPos(ImVec2(p.x, p.y + 20.0f));
            std::string v = value_in(create_vals_, "staff.club"), chosen;
            std::string shown_v = v == "new" ? "new:" + std::to_string(create_club_) : v;
            if (row_picker("staff.club", "club", shown_v, half, chosen, "No club, a free agent", clubs))
                create_set("staff.club", chosen);
        }
        if (create_kind_ == EDIT_CREATE_PLAYER) {
            // The position: 20 in the one chosen; the box takes the others out.
            at(0, 3);
            ImVec2 p = ImGui::GetCursorScreenPos();
            put(fonts.small_medium, p, INK2, "Position");
            ImGui::SetCursorScreenPos(ImVec2(p.x, p.y + 20.0f));
            int on = -1;
            for (int k = 0; k < 8; k++)
                if (!value_in(create_vals_, std::string("player.") + POSITIONS[k]).empty())
                    on = k;
            if (field_box("##position", on >= 0 ? POSITION_NAMES[on] : blank ? "Choose" : "As the copy", half, true,
                          false, on >= 0 ? INK : FAINT)) {
                sound(TICK);
                ImGui::OpenPopup("##positions");
            }
            ImGui::SetNextWindowPos(ImVec2(p.x, p.y + 50.0f));
            if (begin_popup("##positions")) {
                for (int k = 0; k < 8; k++)
                    if (ImGui::Selectable(POSITION_NAMES[k], k == on, 0, ImVec2(half - 16.0f, 22.0f))) {
                        for (const char *q : POSITIONS)
                            create_set(std::string("player.") + q, "");
                        create_set(std::string("player.") + POSITIONS[k], "20");
                        sound(TICK);
                    }
                ImGui::EndPopup();
            }
            tip("He plays here at 20. Set the others in the edit form after the write");
            at(1, 3);
            draw_create_field("Contract ends", "staff.contract_end", half, optional);
            at(0, 4);
            draw_create_field("Current ability, 1 to 200", "player.current_ability", half, blank ? "" : optional);
            at(1, 4);
            draw_create_field("Potential ability, 1 to 200", "player.potential_ability", half, blank ? "" : optional);
        } else {
            at(0, 3);
            ImVec2 p = ImGui::GetCursorScreenPos();
            put(fonts.small_medium, p, INK2, "Job");
            ImGui::SetCursorScreenPos(ImVec2(p.x, p.y + 20.0f));
            int job = std::atoi(value_in(create_vals_, "staff.club_job").c_str());
            bool has = !value_in(create_vals_, "staff.club_job").empty();
            if (field_box("##job", has && job >= 1 && job <= 10                         ? JOBS[job]
                          : value_in(create_vals_, "staff.club") == "none" ? "None, with no club"
                          : blank                                           ? "Choose"
                                                                            : "As the copy",
                          half,
                          true, false, has ? INK : FAINT)) {
                sound(TICK);
                ImGui::OpenPopup("##jobs");
            }
            ImGui::SetNextWindowPos(ImVec2(p.x, p.y + 50.0f));
            if (begin_popup("##jobs")) {
                for (int k = 1; k <= 10; k++) {
                    ImGui::PushID(k);
                    if (ImGui::Selectable(JOBS[k], has && k == job, 0, ImVec2(half - 16.0f, 22.0f))) {
                        create_set("staff.club_job", std::to_string(k));
                        sound(TICK);
                    }
                    ImGui::PopID();
                }
                ImGui::EndPopup();
            }
            at(1, 3);
            draw_create_field("Contract ends", "staff.contract_end", half, optional);
            at(0, 4);
            draw_create_field("Current ability, 1 to 200", "non_player.current_ability", half, blank ? "" : optional);
            at(1, 4);
            draw_create_field("Potential ability, 1 to 200", "non_player.potential_ability", half, blank ? "" : optional);
        }
        rows = 5;
    } else {
        at(0, 0);
        draw_create_field("Club name", "club.name", half, "");
        at(1, 0);
        draw_create_field("Short name", "club.short_name", half, "As the name");
        picker(0, 1, "Nation", "club.nation", "nation", half, nullptr);
        picker(1, 1, "Division", "club.division", "club_comp", half, "No division");
        at(0, 2);
        draw_create_field("Reputation, 1 to 10,000", "club.reputation", half, blank ? "" : optional);
        picker(1, 2, "Stadium", "club.stadium", "stadium", half, nullptr);
        rows = 3;
    }
    ImGui::SetCursorScreenPos(ImVec2(g.x, g.y + (float)rows * 64.0f));
    // The new row as the list will show it, and what happens to the names.
    if (person) {
        std::string common = value_in(create_vals_, "staff.common_name"), first = value_in(create_vals_, "staff.first_name"),
                    second = value_in(create_vals_, "staff.second_name");
        std::string name = !common.empty() ? common : first + (first.empty() || second.empty() ? "" : " ") + second;
        if (name.empty())
            name = blank ? "No name yet" : copy;
        std::string club = value_in(create_vals_, "staff.club");
        std::string club_name = club == "none" ? "No club"
                                : club == "new" ? (create_club_ > 0 ? creates_[create_club_ - 1].who : "New club")
                                : club.empty() ? std::string("-")
                                               : row_name("club", std::strtol(club.c_str(), nullptr, 10));
        ImVec2 p = ImGui::GetCursorScreenPos();
        // The row rises in each time the box opens, after the box's drop.
        float in = rise(create_at_ + 0.22, 0);
        ImDrawList *dl = ImGui::GetWindowDrawList();
        ImVec2 a(p.x, p.y + 6.0f + 10.0f * (1.0f - in)), b(p.x + W, a.y + 44.0f);
        dl->AddRect(a, b, fade(CHECK_LINE, in), 12.0f, 0, 1.0f);
        dl->AddRectFilled(ImVec2(a.x + 8.0f, a.y + 7.0f), ImVec2(b.x - 8.0f, b.y - 7.0f), fade(SEL, in), 8.0f);
        ImGui::SetCursorScreenPos(ImVec2(a.x + 18.0f, a.y + (44.0f - fsize(fonts.name)) * 0.5f));
        clipped(fonts.name, fade(INK, in), name.c_str(), a.x + 220.0f);
        ImGui::SetCursorScreenPos(ImVec2(a.x + 232.0f, a.y + (44.0f - fsize(fonts.body)) * 0.5f));
        clipped(fonts.body, fade(INK2, in), club_name.c_str(), a.x + 400.0f);
        if (create_kind_ == EDIT_CREATE_PLAYER) {
            std::string ca = value_in(create_vals_, "player.current_ability"),
                        pa = value_in(create_vals_, "player.potential_ability");
            ImGui::SetCursorScreenPos(ImVec2(a.x + 410.0f, a.y + 13.0f));
            if (!ca.empty())
                ability_bar(std::atof(ca.c_str()), ca.c_str(), 40.0f, 28.0f);
            ImGui::SetCursorScreenPos(ImVec2(a.x + 500.0f, a.y + 13.0f));
            if (!pa.empty())
                ability_bar(std::atof(pa.c_str()), pa.c_str(), 40.0f, 28.0f);
        }
        ImGui::SetCursorScreenPos(ImVec2(p.x, b.y + 8.0f));
        // A name the table does not hold gets a new name row.
        std::string fresh;
        static const char *const KEYS[] = {"staff.first_name", "staff.second_name", "staff.common_name"};
        std::string nv = value_in(create_vals_, "staff.nation");
        long nation = !nv.empty() ? std::strtol(nv.c_str(), nullptr, 10)
                      : create_from_ >= 0 ? person_nation(create_from_)
                                          : -1;
        for (int k = 0; k < 3; k++) {
            std::string v = value_in(create_vals_, KEYS[k]);
            if (v.empty())
                continue;
            if (!name_row_held(k, v, nation))
                fresh += (fresh.empty() ? "\"" : ", \"") + v + "\"";
        }
        if (!fresh.empty()) {
            ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + W);
            text(fonts.small, MUTE, ("New names, so the app adds a name row for each: " + fresh + ".").c_str());
            ImGui::PopTextWrapPos();
        }
        if (club == "none") {
            ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + W);
            text(fonts.small, MUTE, "A new game keeps only some people with no club. Load every player in the game's "
                                    "options keeps every one. Check gives the full line.");
            ImGui::PopTextWrapPos();
        }
    } else {
        ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + W);
        text(fonts.small, MUTE, "Each division keeps its count of clubs. Move a club of the division out first, in "
                                "its Club tab.");
        ImGui::PopTextWrapPos();
    }
    if (!create_error_.empty()) {
        ImGui::Spacing();
        ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + W);
        icon_text(ICON_ALERT, RED, fonts.body, RED, create_error_.c_str());
        ImGui::PopTextWrapPos();
    }
    ImGui::Spacing();
    ImGui::Spacing();
    std::string go = std::string(create_edit_ >= 0 ? "Keep the changes" : blank ? "Create " : "Create the copy") +
                     (create_edit_ < 0 && blank ? KIND_WORDS[create_kind_] : "");
    float go_w = 10.0f + measure(fonts.medium, ICON_PLUS).x + 6.0f + measure(fonts.medium, go.c_str()).x + 10.0f;
    float cancel_w = 20.0f + measure(fonts.medium, "Cancel").x;
    float right = ImGui::GetWindowPos().x + ImGui::GetWindowWidth() - 22.0f;
    ImGui::SetCursorScreenPos(ImVec2(right - go_w - 8.0f - cancel_w, ImGui::GetCursorScreenPos().y));
    if (button(nullptr, "Cancel") || escape_closes_box()) {
        create_error_.clear();
        ImGui::CloseCurrentPopup();
    }
    ImGui::SameLine(0, 8);
    char old_game[8]; // the refusal itself is create_error_ (create_rows_ok)
    bool game_ok = !opened_ || schema_rows_ok(&opened_->s, "Create", old_game, sizeof old_game);
    if (button(ICON_PLUS, go.c_str(), game_ok, true)) {
        if (create_done()) {
            sound(OK);
            ImGui::CloseCurrentPopup();
        } else {
            sound(ALERT);
        }
    }
    ImGui::EndPopup();
}

// Delete

void ScoutApp::open_delete() {
    delete_req_ = PendingDelete();
    delete_notes_.clear();
    delete_error_.clear();
    long row = form_row_ >= 0 ? form_row_ : selected_;
    if (!opened_ || row < 0)
        return;
    delete_req_.kind = kind_ == SEARCH_TEAM ? DELETE_CLUB : DELETE_STAFF;
    delete_req_.row = row;
    delete_req_.who = kind_ == SEARCH_TEAM ? row_name("club", row) : row_label(row);
    for (const PendingDelete &d : deletes_)
        if (d.kind == delete_req_.kind && d.row == row)
            delete_error_ = "This row is in the changes already.";
    if (delete_error_.empty()) {
        // Every check of the delete, on this row alone, as --delete --check: what it takes out, or why it cannot.
        delete_request one{delete_req_.kind, row};
        char err[2048], spare[8];
        char *notes = nullptr;
        std::string path = trim(data_);
        if (delete_database(&opened_->s, path.c_str(), nullptr, &one, 1, 1, nullptr, &notes, spare, sizeof spare, err,
                            sizeof err))
            delete_error_ = err;
        else
            delete_notes_ = notes ? notes : "";
        std::free(notes);
    }
    delete_open_ = true;
}

void ScoutApp::delete_done() {
    if (delete_req_.row < 0 || !delete_error_.empty())
        return;
    PendingDelete d = delete_req_;
    // The first note line is that of the command line: "delete staff <row> (<name>), with player row <n> and <h>
    // staff_history rows" or "delete club <row> (<name>): <text>". The Changes list says it in words, with no rows.
    std::string first = delete_notes_.substr(0, delete_notes_.find('\n'));
    size_t colon = first.find("): ");
    if (d.kind == DELETE_CLUB) {
        d.what = colon != std::string::npos ? "Deleted: " + first.substr(colon + 3) : std::string("Deleted");
    } else {
        std::string with = first.find(", with player row ") != std::string::npos       ? "his player details"
                           : first.find(", with non_player row ") != std::string::npos ? "his staff details"
                                                                                       : "";
        long histories = 0;
        size_t and_at = first.rfind(" and ");
        if (and_at != std::string::npos)
            histories = std::strtol(first.c_str() + and_at + 5, nullptr, 10);
        std::string hist = histories == 0   ? ""
                           : histories == 1 ? "1 career history row"
                                            : std::to_string(histories) + " career history rows";
        d.what = "Deleted";
        if (!with.empty() || !hist.empty())
            d.what += ", with " + with + (!with.empty() && !hist.empty() ? " and " : "") + hist;
    }
    deletes_.push_back(d);
    edit_generation_++;
}

void ScoutApp::draw_delete_modal() {
    if (delete_open_) {
        ImGui::OpenPopup("###delete modal");
        delete_open_ = false;
    }
    ImGui::SetNextWindowSize(ImVec2(600, 0));
    std::string title = "Delete " + delete_req_.who + "?###delete modal";
    if (!begin_modal(title.c_str()))
        return;
    const float W = 556.0f;
    static double opened_at = 0.0;
    if (ImGui::IsWindowAppearing())
        opened_at = ImGui::GetTime();
    ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + W);
    text(fonts.body, MUTE, delete_req_.kind == DELETE_CLUB
                               ? "The club goes, and every link to it. Its people have no club after it. Rows after it "
                                 "move up one in every file."
                               : "The person goes, with his player or staff row and his history. Rows after his move "
                                 "up one in every file.");
    ImGui::Spacing();
    if (!delete_error_.empty()) {
        callout(true, "This row cannot be deleted", delete_error_.c_str());
    } else {
        // Each line of the check: what the delete takes out and what it moves.
        ImDrawList *dl = ImGui::GetWindowDrawList();
        std::istringstream in(delete_notes_);
        std::string line;
        int k = 0;
        while (std::getline(in, line)) {
            float r = rise(opened_at + 0.22, k++);
            ImVec2 p = ImGui::GetCursorScreenPos();
            p.y += 10.0f * (1.0f - r);
            ImGui::SetCursorScreenPos(ImVec2(p.x + 34.0f, p.y + 8.0f));
            ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + W - 44.0f);
            text(fonts.body, fade(INK, r), line.c_str());
            ImGui::PopTextWrapPos();
            float h = ImGui::GetCursorScreenPos().y - p.y + 6.0f;
            dl->AddRectFilled(ImVec2(p.x + 8.0f, p.y + 9.0f), ImVec2(p.x + 26.0f, p.y + 27.0f), fade(RED_SOFT, r), 6.0f);
            put(fonts.small, ImVec2(p.x + 11.5f, p.y + 18.0f - fsize(fonts.small) * 0.5f), fade(RED, r),
                line.rfind("Note", 0) == 0 ? ICON_ALERT : ICON_X);
            dl->AddLine(ImVec2(p.x, p.y + h), ImVec2(p.x + W, p.y + h), LINE2);
            ImGui::SetCursorScreenPos(ImVec2(p.x, p.y + h + 1.0f - 10.0f * (1.0f - r)));
            ImGui::Dummy(ImVec2(W, 0));
        }
        ImGui::Spacing();
        icon_text(ICON_ALERT, MUTE, fonts.small, MUTE, "The whole database check runs again before the write.");
    }
    ImGui::PopTextWrapPos();
    ImGui::Spacing();
    ImGui::Spacing();
    text(fonts.small, MUTE, "The delete goes into the changes. This database stays as it is.");
    ImGui::Spacing();
    float del_w = 10.0f + measure(fonts.medium, ICON_TRASH).x + 6.0f + measure(fonts.medium, "Delete").x + 10.0f;
    float cancel_w = 20.0f + measure(fonts.medium, "Cancel").x;
    float right = ImGui::GetWindowPos().x + ImGui::GetWindowWidth() - 22.0f;
    ImGui::SetCursorScreenPos(ImVec2(right - del_w - 8.0f - cancel_w, ImGui::GetCursorScreenPos().y));
    if (button(nullptr, "Cancel") || escape_closes_box())
        ImGui::CloseCurrentPopup();
    ImGui::SameLine(0, 8);
    if (danger_button(ICON_TRASH, "Delete", delete_error_.empty())) {
        sound(ALERT);
        delete_done();
        selected_ = -1;
        ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
}

// Names

void ScoutApp::open_names() {
    load_form();
    for (int k = 0; k < 3; k++)
        names_buf_[k][0] = 0;
    for (const edit_field &f : form_) {
        int k = names_kind(f.field);
        if (f.kind != EDIT_TEXT || k < 0)
            continue;
        std::string v = f.value;
        for (const Pending &p : edits_)
            if (p.table == f.table && p.row == f.row && p.field == f.field)
                v = p.value;
        auto t = typed_.find(field_key(f));
        if (t != typed_.end())
            v = t->second.text;
        std::snprintf(names_buf_[k], sizeof names_buf_[k], "%s", v.c_str());
    }
    names_open_ = true;
}

// The words of names_check_person (names.c) when the person would have no second name and no common name, or "".
std::string ScoutApp::names_none(long staff) const {
    if (staff < 0 || !trim(names_buf_[NAMES_SECOND]).empty() || !trim(names_buf_[NAMES_COMMON]).empty())
        return std::string();
    return "staff " + std::to_string(staff) +
           " would have no second name and no common name. The game shows one of them for every person, so give him "
           "one.";
}

// The box's Save names: each name goes to the form as typing would, a change when it differs and none when it is as
// it was. Nothing goes when a name is refused: why gets the words of the core.
bool ScoutApp::names_save(std::string &why) {
    long staff = -1;
    for (const edit_field &f : form_) {
        int k = names_kind(f.field);
        if (f.kind != EDIT_TEXT || k < 0)
            continue;
        staff = f.row;
        if (!form_valid(f, trim(names_buf_[k]), why))
            return false;
    }
    why = names_none(staff);
    if (!why.empty())
        return false;
    for (int i = 0; i < (int)form_.size(); i++) {
        int k = names_kind(form_[i].field);
        if (form_[i].kind == EDIT_TEXT && k >= 0)
            form_set(i, names_buf_[k]);
    }
    return true;
}

void ScoutApp::draw_names_modal() {
    if (names_open_) {
        ImGui::OpenPopup("###names modal");
        names_open_ = false;
    }
    ImGui::SetNextWindowSize(ImVec2(560, 0));
    std::string title = "Names of " + row_label(form_row_) + "###names modal";
    if (!begin_modal(title.c_str()))
        return;
    const float W = 516.0f;
    ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + W);
    text(fonts.body, MUTE, "Names live in shared name rows. A change here touches this person only.");
    ImGui::PopTextWrapPos();
    ImGui::Spacing();
    static const char *const LABELS[] = {"First name", "Second name", "Common name, shown in place of both"};
    bool bad = false;
    long staff = -1;
    for (const edit_field &f : form_) {
        int k = names_kind(f.field);
        if (f.kind != EDIT_TEXT || k < 0)
            continue;
        staff = f.row;
        ImGui::PushID(k);
        ImGui::Spacing();
        text(fonts.small_medium, INK2, LABELS[k]);
        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(9, 6));
        ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 8.0f);
        ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, 1.0f);
        std::string now = trim(names_buf_[k]), why;
        bool ok = form_valid(f, now, why);
        bool changed = now != f.value;
        bad |= !ok;
        ImGui::PushStyleColor(ImGuiCol_Border, v4(!ok ? RED : changed ? ACC : LINE));
        ImGui::PushStyleColor(ImGuiCol_FrameBg, v4(!ok ? RED_SOFT : changed ? ACC_SOFT : PANE));
        ImGui::PushFont(fonts.body);
        ImGui::SetNextItemWidth(W);
        ImGui::InputTextWithHint("##n", k == NAMES_COMMON ? "None" : "", names_buf_[k], sizeof names_buf_[k]);
        ImGui::PopFont();
        ImGui::PopStyleColor(2);
        ImGui::PopStyleVar(3);
        // What the change does to the name rows.
        std::string hint;
        ImU32 colour = MUTE;
        if (!ok) {
            hint = why;
            colour = RED;
        } else if (!changed) {
            hint = f.value[0] ? "Others with the name keep it." : k == NAMES_COMMON ? "No common name." : "No name.";
        } else if (now.empty()) {
            hint = k == NAMES_COMMON ? "The common name is cleared. The game shows the first and second name."
                                     : "The name is cleared.";
        } else {
            hint = name_row_held(k, now, person_nation(f.row))
                       ? "He takes the name row \"" + now + "\" of the database. Others keep \"" +
                             std::string(f.value[0] ? f.value : "no name") + "\"."
                       : "The app adds a name row \"" + now + "\" in his nation. Others keep \"" +
                             std::string(f.value[0] ? f.value : "no name") + "\".";
            colour = ACC;
        }
        ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + W);
        text(fonts.small, colour, hint.c_str());
        ImGui::PopTextWrapPos();
        ImGui::PopID();
    }
    // The game shows the second or the common name of every person (the core's names_check_person).
    std::string none = names_none(staff);
    if (!none.empty()) {
        bad = true;
        ImGui::Spacing();
        ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + W);
        text(fonts.small, RED, none.c_str());
        ImGui::PopTextWrapPos();
    }
    ImGui::Spacing();
    ImGui::Spacing();
    float save_w = 20.0f + measure(fonts.medium, "Save names").x, cancel_w = 20.0f + measure(fonts.medium, "Cancel").x;
    float right = ImGui::GetWindowPos().x + ImGui::GetWindowWidth() - 22.0f;
    ImGui::SetCursorScreenPos(ImVec2(right - save_w - 8.0f - cancel_w, ImGui::GetCursorScreenPos().y));
    if (button(nullptr, "Cancel") || escape_closes_box())
        ImGui::CloseCurrentPopup();
    ImGui::SameLine(0, 8);
    if (button(nullptr, "Save names", !bad, true)) {
        std::string why;
        bool saved = names_save(why);
        sound(saved ? OK : ALERT);
        if (saved)
            ImGui::CloseCurrentPopup();
    }
    tip(bad ? "Correct the red name first" : "The names go into the changes");
    ImGui::EndPopup();
}
