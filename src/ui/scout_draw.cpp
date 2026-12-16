// The screens of Scout mode in the look of theme.h: the top bar, the open screen, the sidebar with the filters and the
// saved searches, the toolbar and the results, the details drawer and the compare view. The searches themselves are
// in scout.cpp and src/core/search.c.
// Copyright (C) 2026 Bosman Editor authors. GPL v3 or later (LICENSE).
#include <algorithm>
#include <cfloat>
#include <cmath>
#include <cstdio>
#include <cstring>

#include "imgui.h"
#include "imgui_internal.h" // the column order and sort of the results table, and text with an ellipsis
#include "labels.h"
#include "scout.h"
#include "scout_util.h"
#include "draw_util.h"
#include "theme.h"

extern "C" {
#include "files.h"
#include "version.h"
}

using namespace theme;

#ifdef __APPLE__
#define SHORTCUT "Cmd+"
#else
#define SHORTCUT "Ctrl+"
#endif

using namespace draw;

// Values

bool ScoutApp::value_of(const char *name, long row, std::string &out, double &number, bool &is_number) {
    auto it = all_index_.find(name);
    if (it == all_index_.end())
        return false;
    search_value v;
    char buf[1024];
    search_value_get(&search_, &all_cols_[it->second], row, &v);
    search_value_text(&v, buf, sizeof buf);
    is_number = v.kind == VALUE_NUMBER;
    number = is_number ? v.number : 0.0;
    search_value_free(&v);
    out = buf;
    return true;
}

// A value as the screens show it: money in pounds, dates in words.
std::string ScoutApp::value_text(const char *name, long row) {
    std::string s;
    double n = 0;
    bool num = false;
    if (!value_of(name, row, s, n, num))
        return std::string();
    if (num && is_money(name))
        return money_text(n);
    return date_text(s);
}

// The club's colour

// The colour record's three bytes red, green, blue: a field named rgb, or the record's one field of three u8 (the
// schema of 0.8.4 calls it unknown_37; the colour names "Red 1", "White" and the bytes agree).
static const schema_field *rgb_field(const schema_record *r) {
    if (!r)
        return nullptr;
    if (const schema_field *f = schema_find_field(r, "rgb"))
        return f->size == 3 ? f : nullptr;
    const schema_field *found = nullptr;
    for (int i = 0; i < r->field_count; i++) {
        const schema_field &f = r->fields[i];
        if (f.type == FIELD_U8 && f.count == 3 && f.size == 3) {
            if (found)
                return nullptr; // two: not sure which
            found = &f;
        }
    }
    return found;
}

static int32_t s32_at(const unsigned char *p) {
    return (int32_t)((uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24);
}

bool ScoutApp::club_rgb(long row, unsigned &rgb) {
    if (!opened_ || !search_ok_ || row < 0)
        return false;
    dataset &d = opened_->d;
    char err[256];
    int clubs = dataset_find_table(&d, "club"), colours = dataset_find_table(&d, "colour");
    if (clubs < 0 || colours < 0 || !d.tables[clubs].record || !d.tables[colours].record)
        return false;
    long club = row;
    if (kind_ != SEARCH_TEAM) {
        int people = search_.table;
        const schema_record *pr = d.tables[people].record;
        const unsigned char *rec = pr ? dataset_row(&d, people, row, err, sizeof err) : nullptr;
        if (!rec)
            return false;
        // The club, or for a national manager with no club the nation's team.
        club = -1;
        for (const char *name : {"club", "national_club"}) {
            const schema_field *cf = schema_find_field(pr, name);
            if (club < 0 && cf && cf->type == FIELD_LINK && !dataset_field_is_old(&d, people, rec, cf))
                club = dataset_link(&d, people, row, rec, cf);
        }
    }
    if (club < 0 || club >= d.tables[clubs].rows)
        return false;
    const schema_field *kit = schema_find_field(d.tables[clubs].record, "colours");
    const schema_field *rf = rgb_field(d.tables[colours].record);
    const unsigned char *crec = dataset_row(&d, clubs, club, err, sizeof err);
    if (!kit || !rf || !crec || kit->type != FIELD_LINK || kit->count < 2 || kit->size < 8)
        return false;
    // The home kit: the shirt (the second colour), or the first where the shirt is white or close to it (Tottenham
    // and Juventus have white shirts), so that the band never fades into the white panes.
    for (int k : {1, 0}) {
        int32_t id = s32_at(crec + kit->offset + 4 * k);
        if (id < 0 || id >= d.tables[colours].rows)
            continue;
        const unsigned char *col = dataset_row(&d, colours, id, err, sizeof err);
        if (!col)
            continue;
        const unsigned char *b = col + rf->offset;
        if (b[0] >= 0xd8 && b[1] >= 0xd8 && b[2] >= 0xd8)
            continue;
        rgb = (unsigned)b[0] << 16 | (unsigned)b[1] << 8 | b[2];
        return true;
    }
    return false;
}

std::string ScoutApp::sort_words() const {
    std::string words, rest = run_sort_;
    while (!rest.empty()) {
        size_t comma = rest.find(',');
        std::string name = rest.substr(0, comma);
        rest = comma == std::string::npos ? std::string() : rest.substr(comma + 1);
        if (!name.empty() && (name[0] == '-' || name[0] == '+'))
            name = name.substr(1);
        std::string label = column_label(name.c_str());
        if (!words.empty() && !label.empty() && label[0] >= 'A' && label[0] <= 'Z' &&
            !(label.size() > 1 && label[1] >= 'A' && label[1] <= 'Z'))
            label[0] = (char)(label[0] + 32);
        words += (words.empty() ? "" : ", then ") + label;
    }
    return words;
}

// The whole window

void ScoutApp::draw() {
    if (!settings_loaded_)
        load_window_settings();
    if (!game_looked_)
        find_game();
    const ImGuiViewport *vp = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(vp->WorkPos);
    ImGui::SetNextWindowSize(vp->WorkSize);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0.0f);
    ImGui::Begin("Bosman Editor", nullptr,
                 ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
                     ImGuiWindowFlags_NoBringToFrontOnFocus | ImGuiWindowFlags_NoScrollWithMouse);
    ImGui::PopStyleVar(3);
    // The accent of this frame: the club of the row the drawer shows (while it slides out too), else the look's blue.
    unsigned rgb = 0;
    long band_row = selected_ >= 0 ? selected_ : drawer_slide_ > 0.0f ? drawer_row_ : -1;
    bool has = band_row >= 0 && has_result_ && club_rgb(band_row, rgb);
    club_colour(has, rgb);
    if (close_popups_) {
        close_popups_ = false;
        ImGui::ClosePopupsOverWindow(ImGui::GetCurrentWindow(), false);
    }
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0, 0));
    draw_topbar();
    ImGui::PopStyleVar();
    if (opened_)
        draw_scout();
    else
        draw_open();
    draw_modals();
    ImGui::End();
    dialog_.draw();
}

void ScoutApp::draw_topbar() {
    float w = ImGui::GetContentRegionAvail().x;
    begin_pane("##top", ImVec2(w, TOP), ImVec2(14, 9), PANE, ImGuiWindowFlags_NoScrollbar);
    ImDrawList *dl = ImGui::GetWindowDrawList();
    ImVec2 at = ImGui::GetCursorScreenPos();
    // The mark, in the club's colour, and the name.
    dl->AddRectFilled(ImVec2(at.x, at.y + 3.0f), ImVec2(at.x + 24.0f, at.y + 27.0f), CLUB, 7.0f);
    ImVec2 m = measure(fonts.mark, "B");
    put(fonts.mark, ImVec2(at.x + 12.0f - m.x * 0.5f, at.y + 15.0f - fsize(fonts.mark) * 0.5f), CLUB_INK, "B");
    put(fonts.count, ImVec2(at.x + 33.0f, at.y + (30.0f - fsize(fonts.count)) * 0.5f), INK, "Bosman Editor");
    ImGui::SetCursorScreenPos(ImVec2(at.x + 33.0f + measure(fonts.count, "Bosman Editor").x + 16.0f, at.y));
    static const char *const NAMES[] = {"Scout", "Edit"};
    static const char *const ICONS[] = {ICON_SEARCH, ICON_PENCIL};
    const bool can[] = {true, opened_ != nullptr};
    const char *const tips[] = {"Search and read\nThe file stays as it is",
                                opened_ ? "Change players, staff and clubs\nThe changes go to a new file"
                                        : "Open a save or a database to edit it"};
    int mode = segmented("mode", NAMES, ICONS, 2, editing() ? 1 : 0, can, tips);
    if (mode >= 0 && mode != mode_) {
        mode_ = mode;
        compare_open_ = false;
    }

    // The Sound switch at the far right, then the file and Open.
    float edge = ImGui::GetWindowPos().x + ImGui::GetWindowWidth() - 14.0f;
    ImGui::SetCursorScreenPos(ImVec2(edge - 28.0f, at.y));
    if (icon_button("##sound", theme::muted ? ICON_VOLUME_X : ICON_VOLUME)) {
        theme::muted = !theme::muted;
        store_window_settings();
    }
    tip(theme::muted ? "Sounds are off. Click to turn them on" : "Sounds are on. Click to turn them off");
    if (opened_) {
        const char *open_label = "Open\xE2\x80\xA6";
        float bw = 10.0f + measure(fonts.medium, ICON_FOLDER_OPEN).x + 6.0f + measure(fonts.medium, open_label).x +
                   10.0f;
        std::string name = opened_name_;
        if (builtin_open_)
            name += "  \xC2\xB7  built-in schema " BOSMAN_BUILTIN_GAME_RELEASE;
        const char *chip = editing() ? "Writes a new file" : "Read only";
        if (editing() && !opened_->d.is_save)
            chip = "Writes a new folder";
        float nw = measure(fonts.body, name.c_str()).x, rw = measure(fonts.small_medium, chip).x + 26.0f;
        float fw = 10.0f + 16.0f + 8.0f + nw + 8.0f + rw + 4.0f;
        float right = edge - 28.0f - 8.0f;
        ImVec2 f0(right - bw - 8.0f - fw, at.y);
        dl->AddRect(f0, ImVec2(f0.x + fw, f0.y + 28.0f), LINE, 9.0f);
        float ty = f0.y + (28.0f - fsize(fonts.body)) * 0.5f;
        put(fonts.body, ImVec2(f0.x + 10.0f, ty), MUTE, ICON_FILE);
        put(fonts.body, ImVec2(f0.x + 34.0f, ty), INK2, name.c_str());
        ImVec2 r0(f0.x + 34.0f + nw + 8.0f, f0.y + 5.0f);
        dl->AddRectFilled(r0, ImVec2(r0.x + rw, r0.y + 18.0f), editing() ? ACC_SOFT : CHIP_BG, 6.0f);
        float sy = r0.y + (18.0f - fsize(fonts.small_medium)) * 0.5f;
        put(fonts.small_medium, ImVec2(r0.x + 7.0f, sy), editing() ? ACC : MUTE, editing() ? ICON_PENCIL : ICON_LOCK);
        put(fonts.small_medium, ImVec2(r0.x + 23.0f, sy), editing() ? ACC : MUTE, chip);
        ImGui::SetCursorScreenPos(f0);
        ImGui::Dummy(ImVec2(fw, 28.0f));
        std::string t = std::string(editing() ? opened_->d.is_save ? "The changes go to a new save. This one stays as it is"
                                                                      : "The changes go to a new database folder. This one stays as it is"
                                              : "The app never writes to this file") + "\n" + trim(data_);
        if (builtin_open_)
            t += "\nRead with the built-in schema of Bosman Edition " BOSMAN_BUILTIN_GAME_RELEASE
                 ". No game was chosen.";
        tip(t.c_str());
        ImGui::SetCursorScreenPos(ImVec2(right - bw, at.y));
        if (button(ICON_FOLDER_OPEN, open_label)) {
            if (pending()) {
                leave_ = 1;
                leave_open_ = true;
            } else {
                close_file();
            }
        }
    }
    ImGui::EndChild();
    ImVec2 b = ImGui::GetItemRectMax();
    ImGui::GetWindowDrawList()->AddLine(ImVec2(ImGui::GetItemRectMin().x, b.y - 0.5f), ImVec2(b.x, b.y - 0.5f),
                                        LINE);
}

// The open screen

void ScoutApp::draw_open() {
    ImVec2 avail = ImGui::GetContentRegionAvail();
    float w = std::min(560.0f, avail.x - 32.0f);
    ImGui::SetCursorPos(ImVec2((avail.x - w) * 0.5f, ImGui::GetCursorPosY() + std::max(24.0f, avail.y * 0.12f)));
    ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, 10.0f);
    ImGui::PushStyleColor(ImGuiCol_Border, v4(LINE));
    ImGui::PushStyleColor(ImGuiCol_ChildBg, v4(PANE));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(24, 22));
    ImGui::BeginChild("##open", ImVec2(w, 0), ImGuiChildFlags_Borders | ImGuiChildFlags_AutoResizeY |
                                                  ImGuiChildFlags_AlwaysUseWindowPadding);
    ImGui::PopStyleVar();
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(8, 6));
    text(fonts.title, INK, "Open a save");
    ImGui::Dummy(ImVec2(0, 12));

    float bw = 96.0f, fw = ImGui::GetContentRegionAvail().x - bw - 8.0f;
    text(fonts.small_medium, MUTE, "Game");
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(9, 6));
    ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 7.0f);
    ImGui::SetNextItemWidth(fw);
    ImGui::InputTextWithHint("##game", "The game app, AppImage or folder", game_, sizeof game_);
    tip("The app reads schema.json from the game (release " BOSMAN_FIRST_GAME_RELEASE " or later). With no game, it "
        "uses the schema of release " BOSMAN_BUILTIN_GAME_RELEASE " that is built into it.");
    ImGui::PopStyleVar(2);
    ImGui::SameLine(0, 8);
    if (button(ICON_FOLDER, "Browse##game", true, false, bw))
        dialog_.show(FileDialog::CHOOSE_GAME, "Game", game_, "", "",
                     [this](const std::string &p) { std::snprintf(game_, sizeof game_, "%s", p.c_str()); });
    note_game();
    {
        ImU32 col = game_note_kind_ == 0 ? GREEN : game_note_kind_ == 1 ? MUTE : RED;
        const char *icon = game_note_kind_ == 0 ? ICON_CIRCLE_CHECK : game_note_kind_ == 1 ? ICON_FILE : ICON_ALERT;
        ImGui::Dummy(ImVec2(0, 2));
        icon_text(icon, col, fonts.small, INK2, game_note_.c_str());
        if (!game_note_more_.empty()) {
            ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + fw);
            text(fonts.small, MUTE, game_note_more_.c_str());
            ImGui::PopTextWrapPos();
        }
    }
    ImGui::Dummy(ImVec2(0, 8));

    static const char *const KINDS[] = {"Saved game", "Database"};
    static const char *const KIND_ICONS[] = {ICON_FILE, ICON_FOLDER};
    int pick = segmented("what", KINDS, KIND_ICONS, 2, data_is_save_ ? 0 : 1);
    if (pick >= 0)
        data_is_save_ = pick == 0 ? 1 : 0;
    ImGui::Dummy(ImVec2(0, 4));
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(9, 6));
    ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 7.0f);
    ImGui::SetNextItemWidth(fw);
    ImGui::InputTextWithHint("##data", data_is_save_ ? "A .sav file" : "A folder that holds index.dat", data_,
                             sizeof data_);
    ImGui::PopStyleVar(2);
    ImGui::SameLine(0, 8);
    if (button(ICON_FOLDER, "Browse##data", true, false, bw)) {
        std::string start = data_[0] ? std::string(data_) : std::string(game_);
        auto set = [this](const std::string &p) { std::snprintf(data_, sizeof data_, "%s", p.c_str()); };
        if (data_is_save_)
            dialog_.show(FileDialog::OPEN_FILE, "Saved game", start, ".sav", "", set);
        else
            dialog_.show(FileDialog::CHOOSE_FOLDER, "Database folder", start, "", "index.dat", set);
    }
    ImGui::Dummy(ImVec2(0, 14));
    if (button(nullptr, "Open", true, true, ImGui::GetContentRegionAvail().x))
        open_files();
    ImGui::PopStyleVar();
    ImGui::EndChild();
    ImGui::PopStyleColor(2);
    ImGui::PopStyleVar();

    if (!open_error_.empty() || !open_title_.empty()) {
        ImGui::Dummy(ImVec2(0, 12));
        ImGui::SetCursorPosX((avail.x - w) * 0.5f);
        ImGui::BeginGroup();
        ImGui::PushItemWidth(w);
        ImGui::BeginChild("##refusal holder", ImVec2(w, 0), ImGuiChildFlags_AutoResizeY);
        callout(true, open_title_.c_str(), open_error_.c_str());
        ImGui::EndChild();
        ImGui::PopItemWidth();
        ImGui::EndGroup();
    }
}

// The Scout screen

// The keys of the Scout screen. Cmd on a Mac, Ctrl elsewhere (Dear ImGui swaps them on a Mac).
void ScoutApp::keys() {
    // No keys while a menu, a box or the file dialog is open.
    if (ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId) || dialog_.is_open())
        return;
    if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_F))
        focus_find_ = true;
    if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_E) && has_result_)
        open_export();
    if (ImGui::GetIO().WantTextInput)
        return;
    if (ImGui::IsKeyPressed(ImGuiKey_Escape)) {
        if (compare_open_)
            compare_open_ = false;
        else
            selected_ = -1;
    }
    if (compare_open_ || !has_result_ || result_.row_count == 0)
        return;
    int step = ImGui::IsKeyPressed(ImGuiKey_DownArrow) ? 1 : ImGui::IsKeyPressed(ImGuiKey_UpArrow) ? -1 : 0;
    if (step) {
        long at = -1;
        for (long i = 0; i < result_.row_count && at < 0; i++)
            if (result_.rows[i] == selected_)
                at = i;
        at = at < 0 ? 0 : std::max(0L, std::min(result_.row_count - 1, at + step));
        selected_ = result_.rows[at];
        scroll_to_selected_ = true;
    }
    if (ImGui::IsKeyPressed(ImGuiKey_Space, false) && selected_ >= 0) {
        auto it = std::find(ticked_.begin(), ticked_.end(), selected_);
        if (it != ticked_.end())
            ticked_.erase(it);
        else {
            ticked_.push_back(selected_);
            if (ticked_.size() > 2)
                ticked_.erase(ticked_.begin());
        }
    }
}

void ScoutApp::open_export() {
    std::string start = !last_csv_folder_.empty() ? last_csv_folder_ : folder_of(trim(data_));
    if (compare_open_)
        dialog_.show(FileDialog::SAVE_FILE, "Export CSV", start, ".csv", "",
                     [this](const std::string &p) { export_compare_csv(p, false); }, "Compare.csv");
    else
        dialog_.show(FileDialog::SAVE_FILE, "Export CSV", start, ".csv", "",
                     [this](const std::string &p) { export_csv(p, false); },
                     std::string(KIND_TITLES[kind_]) + " search.csv");
}

void ScoutApp::open_list_export() {
    // The game's search folder, where its Load looks, when the game has made its user folder.
    std::string start = last_list_folder_;
    if (start.empty()) {
        char *game = game_search_folder();
        if (game) {
            std::string folder = game, up = folder_of(folder);
            char why[256];
            if (path_kind(folder.c_str()) == PATH_FOLDER ||
                (path_kind(up.c_str()) == PATH_FOLDER && make_folders(folder.c_str(), why, sizeof why) == 0))
                start = folder;
            free(game);
        }
    }
    if (start.empty())
        start = folder_of(trim(data_));
    dialog_.show(FileDialog::SAVE_FILE, "Export list for the game", start, ".pls", "",
                 [this](const std::string &p) { export_list(p, false); },
                 std::string(KIND_TITLES[kind_]) + " list.pls");
}

void ScoutApp::draw_scout() {
    keys();
    ImVec2 avail = ImGui::GetContentRegionAvail();
    const ImGuiID compare_in = ImGui::GetID("##compare in"); // one id for the fade, from this window
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0, 0));
    begin_pane("##side", ImVec2(SIDE, avail.y), ImVec2(10, 12), BG, ImGuiWindowFlags_NoScrollbar);
    ImGui::PopStyleVar();
    draw_sidebar();
    ImGui::EndChild();
    edge_right();
    ImGui::SameLine(0, 0);
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0, 0));
    if (compare_open_ && search_ok_ && !editing()) {
        char err[512];
        if (search_compare_check(&search_, compare_[0], compare_[1], err, sizeof err) == 0) {
            begin_pane("##compare", ImVec2(0, avail.y), ImVec2(0, 0), PANE,
                       ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
            ImGui::PopStyleVar();
            draw_compare();
            // The view fades in: a white veil that clears in 0.15 s.
            float in = anim(compare_in, true, 0.15f);
            if (in < 1.0f) {
                ImDrawList *dl = ImGui::GetWindowDrawList();
                dl->PushClipRectFullScreen();
                dl->AddRectFilled(ImGui::GetWindowPos(), ImVec2(ImGui::GetWindowPos().x + ImGui::GetWindowWidth(),
                                                                 ImGui::GetWindowPos().y + ImGui::GetWindowHeight()),
                                  IM_COL32(255, 255, 255, (int)(255.0f * (1.0f - in))));
                dl->PopClipRect();
            }
            ImGui::EndChild();
            return;
        }
        compare_open_ = false;
    }
    anim(compare_in, false, 0.0f); // the next compare fades in again
    if (selected_ >= 0)
        drawer_row_ = selected_;
    // The drawer is 384 wide as in the mockup, narrower on a small window so that the results keep 480. It slides
    // in from the right: the results get narrower and the drawer's left part shows first.
    float drawer_w = std::max(300.0f, std::min(DRAWER, avail.x - SIDE - 480.0f));
    float slide = anim(ImGui::GetID("##drawer slide"), selected_ >= 0 && has_result_, 0.34f, OUT);
    drawer_slide_ = slide;
    bool drawer = slide > 0.0f && drawer_row_ >= 0 && has_result_;
    float main_w = drawer ? std::max(300.0f, avail.x - SIDE - drawer_w * slide) : 0.0f;
    begin_pane("##main", ImVec2(main_w, avail.y), ImVec2(0, 0), PANE,
               ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
    draw_toolbar();
    float table_h = ImGui::GetContentRegionAvail().y - STATUS;
    ImGui::BeginChild("##table", ImVec2(0, table_h), 0, ImGuiWindowFlags_NoScrollbar);
    ImGui::PopStyleVar();
    draw_results();
    if (drawer)
        drawer_shade(slide);
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0, 0));
    ImGui::EndChild();
    draw_statusbar();
    if (drawer)
        drawer_shade(slide);
    ImGui::EndChild();
    ImGui::PopStyleVar();
    if (drawer) {
        ImGui::SameLine(0, 0);
        ImVec2 at = ImGui::GetCursorScreenPos();
        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0, 0));
        begin_pane("##drawer", ImVec2(drawer_w, avail.y), ImVec2(0, 0), PANE, ImGuiWindowFlags_NoScrollbar);
        ImGui::PopStyleVar();
        if (editing())
            draw_edit_drawer();
        else
            draw_drawer();
        ImGui::EndChild();
        ImGui::GetWindowDrawList()->AddLine(ImVec2(at.x + 0.5f, at.y), ImVec2(at.x + 0.5f, at.y + avail.y), LINE);
    }
}

// The drawer's shadow on the list at its left (-18px 0 40px rgba(16,24,40,.06)), drawn at the right edge of the window
// being drawn: the results draw it in their own window, the toolbar and status bar in theirs.
void ScoutApp::drawer_shade(float shown) {
    ImGuiWindow *win = ImGui::GetCurrentWindow();
    ImDrawList *dl = win->DrawList;
    float x1 = win->Pos.x + win->Size.x, y0 = win->Pos.y, y1 = win->Pos.y + win->Size.y;
    dl->PushClipRect(ImVec2(x1 - 24.0f, y0), ImVec2(x1, y1), false);
    int a = (int)(18.0f * shown);
    dl->AddRectFilledMultiColor(ImVec2(x1 - 24.0f, y0), ImVec2(x1, y1), IM_COL32(16, 24, 40, 0),
                                IM_COL32(16, 24, 40, a), IM_COL32(16, 24, 40, a), IM_COL32(16, 24, 40, 0));
    dl->PopClipRect();
}

// The sidebar

void ScoutApp::draw_sidebar() {
    float foot = 40.0f;
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(8, 0));
    ImGui::BeginChild("##side list", ImVec2(0, ImGui::GetContentRegionAvail().y - foot), 0,
                      ImGuiWindowFlags_NoScrollbar);
    static const char *const ICONS[] = {ICON_USER, ICON_BRIEFCASE, ICON_SHIELD};
    for (int k = 0; k < 3; k++) {
        std::string count = kind_total_[k] >= 0 ? thousands(kind_total_[k]) : "";
        ImGui::PushID(k);
        if (list_row("##kind", ICONS[k], KIND_TITLES[k], count.c_str(), kind_ == k, 32.0f, fonts.medium) &&
            kind_ != k) {
            sound(PAGE);
            set_kind(k);
        }
        ImGui::PopID();
        ImGui::Dummy(ImVec2(0, 1));
    }
    ImGui::Dummy(ImVec2(0, 16));

    // FILTERS
    float w = ImGui::GetContentRegionAvail().x;
    ImVec2 h = ImGui::GetCursorScreenPos();
    ImGui::SetCursorScreenPos(ImVec2(h.x + 8.0f, h.y + 6.0f));
    heading("FILTERS");
    ImGui::SetCursorScreenPos(ImVec2(h.x + w - 22.0f, h.y + 4.0f));
    if (bare_icon("##add filter", ICON_PLUS, MUTE))
        filters_.push_back(FilterRow());
    tip("Add filter");
    ImGui::SetCursorScreenPos(ImVec2(h.x, h.y + 28.0f));
    int remove = -1;
    for (int i = 0; i < (int)filters_.size(); i++) {
        ImGui::PushID(i);
        ImVec2 row = ImGui::GetCursorScreenPos();
        float row_h = draw_filter_row(i);
        ImGui::SetCursorScreenPos(ImVec2(row.x + w - 22.0f, row.y + 8.0f));
        if (bare_icon("##remove", ICON_X, FAINT))
            remove = i;
        tip("Remove filter");
        ImGui::SetCursorScreenPos(ImVec2(row.x, row.y + row_h));
        ImGui::Dummy(ImVec2(0, 0));
        ImGui::PopID();
    }
    if (remove >= 0) {
        filters_.erase(filters_.begin() + remove);
        run_from_panel();
    }
    if (list_row("##add", ICON_PLUS, "Add filter", nullptr, false, 28.0f, fonts.body))
        filters_.push_back(FilterRow());
    if (!search_error_.empty()) {
        ImGui::Dummy(ImVec2(0, 4));
        ImGui::Indent(8.0f);
        ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + w - 16.0f);
        text(fonts.small, RED, search_error_.c_str());
        ImGui::PopTextWrapPos();
        ImGui::Unindent(8.0f);
    }

    if (editing())
        draw_changes();

    // SAVED SEARCHES
    ImGui::Dummy(ImVec2(0, 20));
    h = ImGui::GetCursorScreenPos();
    ImGui::SetCursorScreenPos(ImVec2(h.x + 8.0f, h.y + 6.0f));
    heading("SAVED SEARCHES");
    ImGui::SetCursorScreenPos(ImVec2(h.x + w - 22.0f, h.y + 4.0f));
    if (bare_icon("##save", ICON_PLUS, MUTE) && has_result_) {
        std::snprintf(save_name_, sizeof save_name_, "%s", active_saved_.c_str());
        ask_save_ = true;
    }
    tip("Save this search");
    ImGui::SetCursorScreenPos(ImVec2(h.x, h.y + 28.0f));
    draw_saved_list();
    ImGui::EndChild();
    ImGui::PopStyleVar();

    // The columns at the foot.
    ImVec2 f = ImGui::GetCursorScreenPos();
    ImDrawList *dl = ImGui::GetWindowDrawList();
    dl->AddLine(ImVec2(f.x - 10.0f, f.y), ImVec2(f.x + w + 10.0f, f.y), LINE2);
    static const char *const SETS[] = {"Usual set", "Hidden values", "Every value", "Saved search"};
    std::string label = std::string("Columns: ") + SETS[preset_];
    ImGui::SetCursorScreenPos(ImVec2(f.x, f.y + 8.0f));
    ImVec2 at = ImGui::GetCursorScreenPos();
    if (ImGui::InvisibleButton("##columns set", ImVec2(w, 26.0f)))
        ImGui::OpenPopup("##columns set menu");
    if (ImGui::IsItemHovered())
        dl->AddRectFilled(at, ImVec2(at.x + w, at.y + 26.0f), HOVER, 6.0f);
    float ty = at.y + (26.0f - fsize(fonts.small)) * 0.5f;
    put(fonts.small, ImVec2(at.x + 8.0f, ty), MUTE, ICON_TABLE);
    put(fonts.small, ImVec2(at.x + 30.0f, ty), MUTE, label.c_str());
    put(fonts.small, ImVec2(at.x + w - 22.0f, ty), MUTE, ICON_CHEVRON_DOWN);
    ImGui::SetNextWindowPos(ImVec2(at.x, at.y - 4.0f), ImGuiCond_Always, ImVec2(0.0f, 1.0f));
    draw_columns_menu();
}

// A filter row: the field, the test and the value on one line. A field name that does not fit there, such as
// "Contract release clause", gets the whole first line, and the test and the value go on a second line, where the
// value also has the room of the remove button's column. Returns the height of the row.
float ScoutApp::draw_filter_row(int i) {
    FilterRow &f = filters_[i];
    float w = ImGui::GetContentRegionAvail().x;
    float op_w = 46.0f, value_w = 64.0f, x_w = 22.0f, gap = 4.0f;
    float field_w = w - 8.0f - op_w - value_w - x_w - gap * 3.0f;
    ImVec2 at = ImGui::GetCursorScreenPos();
    std::string label = f.column[0] ? column_label(f.column) : std::string("Field");
    bool two_lines = measure(fonts.body, label.c_str()).x > field_w - 14.0f - 16.0f;
    float line2 = 0.0f; // the y offset of the test and the value
    float op_x = at.x + 8.0f + field_w + gap; // the same column in each row
    if (two_lines) {
        field_w = w - 8.0f - x_w - gap;
        line2 = 31.0f;
        value_w += x_w + gap;
    }
    ImGui::SetCursorScreenPos(ImVec2(at.x + 8.0f, at.y + 5.0f));
    if (field_box("##field", label.c_str(), field_w, true, false, f.column[0] ? INK : FAINT)) {
        choosing_filter_ = i;
        choose_text_[0] = 0;
        ImGui::OpenPopup("##choose column");
    }
    {
        std::string t = f.column[0] ? std::string("Field to filter on\n") + f.column : std::string("Field to filter on");
        tip(t.c_str());
    }
    ImGui::SetNextWindowPos(ImVec2(at.x + 8.0f, at.y + 33.0f + line2));
    draw_column_chooser(i);
    ImGui::SetCursorScreenPos(ImVec2(op_x, at.y + 5.0f + line2));
    if (field_box("##op", OPS[f.op].shown, op_w, false, true))
        ImGui::OpenPopup("##op menu");
    {
        std::string t = std::string("Test: ") + OPS[f.op].words;
        tip(t.c_str());
    }
    ImGui::SetNextWindowPos(ImVec2(op_x, at.y + 33.0f + line2));
    if (begin_popup("##op menu")) {
        for (int k = 0; k < OP_COUNT; k++) {
            char item[64];
            std::snprintf(item, sizeof item, "%s##%d", OPS[k].words, k);
            if (ImGui::Selectable(item, f.op == k)) {
                f.op = k;
                f.saved = false;
                run_from_panel();
            }
        }
        ImGui::EndPopup();
    }
    ImGui::SetCursorScreenPos(ImVec2(op_x + op_w + gap, at.y + 5.0f + line2));
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(7, 5));
    ImGui::SetNextItemWidth(value_w);
    if (ImGui::InputTextWithHint("##value", "Any", f.value, sizeof f.value)) {
        f.saved = false;
        run_from_panel();
    }
    ImGui::PopStyleVar();
    tip(f.op <= 1 ? "Value to match\nSeveral texts: Italy|Spain" : f.op == 6 ? "Text to find in the value"
                                                                                : "Value to compare with");
    return 36.0f + line2;
}

void ScoutApp::draw_column_chooser(int i) {
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(8, 8));
    if (!begin_popup("##choose column")) {
        ImGui::PopStyleVar();
        return;
    }
    ImGui::PopStyleVar();
    if (ImGui::IsWindowAppearing())
        ImGui::SetKeyboardFocusHere();
    bool enter = false;
    {
        ImVec2 at = ImGui::GetCursorScreenPos();
        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(28.0f, 5.0f));
        ImGui::SetNextItemWidth(260);
        enter = ImGui::InputTextWithHint("##find", "Find a field", choose_text_, sizeof choose_text_,
                                         ImGuiInputTextFlags_EnterReturnsTrue);
        ImGui::PopStyleVar();
        put(fonts.small, ImVec2(at.x + 9.0f, at.y + (ImGui::GetItemRectSize().y - fsize(fonts.small)) * 0.5f), FAINT,
            ICON_SEARCH);
    }
    ImGui::Spacing();
    std::string find = trim(choose_text_), folded;
    for (char c : find)
        folded += (char)(c >= 'A' && c <= 'Z' ? c + 32 : c);
    bool chosen = false;
    ImGui::BeginChild("##names", ImVec2(260, 300));
    // A path such as club.reputation, typed in the box.
    if (find.find('.') != std::string::npos) {
        std::string use = "Use " + find;
        if (ImGui::Selectable(use.c_str()) || enter) {
            std::snprintf(filters_[i].column, sizeof filters_[i].column, "%s", find.c_str());
            chosen = true;
        }
    }
    int first = -1;
    for (int c = 0; c < all_count_ && !chosen; c++) {
        const char *name = all_cols_[c].name;
        if (hide_column(name) || all_cols_[c].special == COLUMN_ROW)
            continue;
        std::string label = column_label(name), low;
        for (char ch : label)
            low += (char)(ch >= 'A' && ch <= 'Z' ? ch + 32 : ch);
        if (!folded.empty() && low.find(folded) == std::string::npos && !std::strstr(name, folded.c_str()))
            continue;
        if (first < 0)
            first = c;
        ImGui::PushID(c);
        if (ImGui::Selectable(label.c_str(), std::strcmp(filters_[i].column, name) == 0)) {
            std::snprintf(filters_[i].column, sizeof filters_[i].column, "%s", name);
            chosen = true;
        }
        ImGui::PopID();
    }
    if (enter && !chosen && first >= 0) {
        std::snprintf(filters_[i].column, sizeof filters_[i].column, "%s", all_cols_[first].name);
        chosen = true;
    }
    ImGui::EndChild();
    if (chosen) {
        filters_[i].saved = false;
        ImGui::CloseCurrentPopup();
        run_from_panel();
    }
    ImGui::EndPopup();
}

void ScoutApp::draw_saved_list() {
    std::string run, ask_delete;
    for (int i = 0; i < saved_.count; i++) {
        const saved_search &q = saved_.items[i];
        ImGui::PushID(i);
        ImVec2 at = ImGui::GetCursorScreenPos();
        float w = ImGui::GetContentRegionAvail().x;
        long found = i < (int)saved_found_.size() ? saved_found_[i] : -1;
        std::string count = found >= 0 ? thousands(found) : "!";
        bool hover = false;
        bool hovered_now = ImGui::IsMouseHoveringRect(at, ImVec2(at.x + w, at.y + 28.0f));
        if (list_row("##saved", ICON_BOOKMARK, q.name, hovered_now ? "" : count.c_str(), active_saved_ == q.name,
                     28.0f, fonts.body, &hover))
            run = q.name;
        {
            std::string t = std::string(KIND_TITLES[q.kind]);
            for (int k = 0; k < q.where_count; k++)
                t += std::string(k ? ", " : ": ") + q.where[k];
            t += found < 0 ? "\nDoes not run on this file" : "\nClick to run";
            tip(t.c_str());
        }
        if (hovered_now) {
            ImGui::SetCursorScreenPos(ImVec2(at.x + w - 24.0f, at.y + 4.0f));
            if (bare_icon("##delete", ICON_TRASH, FAINT))
                ask_delete = q.name;
            tip("Delete saved search");
        }
        ImGui::SetCursorScreenPos(ImVec2(at.x, at.y + 28.0f));
        ImGui::Dummy(ImVec2(0, 0));
        ImGui::PopID();
    }
    if (!saved_error_.empty()) {
        ImGui::Dummy(ImVec2(0, 4));
        ImGui::Indent(8.0f);
        ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x - 8.0f);
        text(fonts.small, RED, saved_error_.c_str());
        ImGui::PopTextWrapPos();
        ImGui::Unindent(8.0f);
    }
    if (!run.empty())
        run_saved(run);
    if (!ask_delete.empty())
        confirm_delete_ = ask_delete;
}

void ScoutApp::draw_columns_menu() {
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(6, 6));
    if (!begin_popup("##columns set menu")) {
        ImGui::PopStyleVar();
        return;
    }
    ImGui::PopStyleVar();
    static const char *const SETS[] = {"Usual set", "Hidden values", "Every value", "Saved search"};
    for (int k = 0; k < 4; k++) {
        if ((k == PRESET_SAVED && saved_columns_.empty()) || (k == PRESET_HIDDEN && kind_ == SEARCH_TEAM))
            continue;
        if (ImGui::Selectable(SETS[k], preset_ == k, 0, ImVec2(220, 0)) && preset_ != k) {
            preset_ = k;
            column_key_.clear();
            run_from_panel();
        }
    }
    ImGui::Separator();
    ImVec2 at = ImGui::GetCursorScreenPos();
    ImGui::AlignTextToFramePadding();
    text(fonts.body, INK2, "Unknown fields");
    ImGui::SameLine();
    ImGui::SetCursorScreenPos(ImVec2(at.x + 220.0f - 30.0f, at.y + 5.0f));
    if (toggle("##unknown", &show_unknown_)) {
        if (preset_ == PRESET_ALL) {
            column_key_.clear();
            run_from_panel(true);
        }
    }
    tip("Fields with no known meaning, such as b22");
    ImGui::EndPopup();
}

// The toolbar, the results and the status bar

void ScoutApp::draw_toolbar() {
    float w = ImGui::GetContentRegionAvail().x;
    ImVec2 at = ImGui::GetCursorScreenPos();
    ImGui::BeginChild("##toolbar", ImVec2(w, BAR), 0, ImGuiWindowFlags_NoScrollbar);
    float y = at.y + 10.0f, x = at.x + 12.0f;
    std::string found = has_result_ ? thousands(result_.found) : "0";
    std::string of = std::string(" of ") + (has_result_ ? thousands(result_.total) : "0") + " " + KIND_ROWS[kind_];
    put(fonts.count, ImVec2(x, at.y + (BAR - fsize(fonts.count)) * 0.5f), INK, found.c_str());
    x += measure(fonts.count, found.c_str()).x;
    put(fonts.body, ImVec2(x, at.y + (BAR - fsize(fonts.body)) * 0.5f + 1.0f), MUTE, of.c_str());
    x += measure(fonts.body, of.c_str()).x + 12.0f;

    // From the right: Export CSV, Compare, Rows, Columns. Where the pane is narrow (the drawer open on a small
    // window), the buttons keep their icons only, and the name box gets smaller.
    const char *rows = limit_ > 0 ? nullptr : "All";
    std::string limit_text = limit_ > 0 ? thousands(limit_) : rows;
    std::string cmp_full = "Compare " + std::to_string(ticked_.size()), cmp_short = std::to_string(ticked_.size());
    auto bw = [](const char *icon, const char *label) {
        return 10.0f + measure(fonts.medium, icon).x + (label ? 6.0f + measure(fonts.medium, label).x : 0.0f) + 10.0f;
    };
    float rows_w = 16.0f + measure(fonts.medium, "Rows").x + 18.0f + measure(fonts.body, limit_text.c_str()).x;
    float right = at.x + w - 12.0f;
    // Export list: a short list file for the game, from a save's players or staff.
    bool lists = kind_ != SEARCH_TEAM && !editing();
    bool compact = right - (bw(ICON_DOWNLOAD, "Export CSV") + (lists ? bw(ICON_LIST_CHECKS, "Export list") + 8.0f : 0.0f) +
                            bw(ICON_COMPARE, cmp_full.c_str()) + rows_w + bw(ICON_COLUMNS, "Columns") + 24.0f) <
                   x + 160.0f;
    const char *export_label = compact ? "##export" : "Export CSV", *col_label = compact ? "##columns" : "Columns";
    const char *list_label = compact ? "##list" : "Export list";
    std::string cmp = compact ? cmp_short + "##compare" : cmp_full;
    float export_w = compact ? 28.0f : bw(ICON_DOWNLOAD, "Export CSV");
    float list_w = !lists ? 0.0f : compact ? 28.0f : bw(ICON_LIST_CHECKS, "Export list");
    float cmp_w = bw(ICON_COMPARE, compact ? cmp_short.c_str() : cmp_full.c_str());
    float col_w = compact ? 28.0f : bw(ICON_COLUMNS, "Columns");
    if (editing()) {
        // Check and Write take the places of Compare and Export CSV.
        cmp_w = bw(ICON_CIRCLE_CHECK, "Check");
        export_w = bw(ICON_PENCIL, opened_->d.is_save ? "Write new save" : "Write new database");
    }
    // A database in Edit mode: Check database and Create before Check.
    float db_w = database_edit() ? db_toolbar_width() + 8.0f : 0.0f;
    float ex = right - export_w, lx = ex - (lists ? 8.0f + list_w : 0.0f), cx = lx - 8.0f - cmp_w,
          rx = cx - 8.0f - db_w - rows_w, kx = rx - 8.0f - col_w;
    float find_w = std::min(160.0f, kx - 12.0f - x);
    if (find_w >= 60.0f) {
        ImGui::SetCursorScreenPos(ImVec2(x, y));
        if (focus_find_) {
            ImGui::SetKeyboardFocusHere();
            focus_find_ = false;
        }
        if (search_box("##find name", "Find by name", find_, sizeof find_, find_w))
            run_from_panel(true);
        tip("Rows whose name has this text\n" SHORTCUT "F");
    }
    {
        ImGui::SetCursorScreenPos(ImVec2(kx, y));
        if (button(ICON_COLUMNS, col_label, has_result_, false, col_w))
            columns_menu_ = true;
        tip("Show or hide columns\nDrag a heading to move it");
        if (columns_menu_) {
            columns_menu_ = false;
            ImGui::OpenPopup("##columns popup");
        }
        ImGui::SetNextWindowPos(ImVec2(kx, y + 32.0f));
        ImGui::SetNextWindowSizeConstraints(ImVec2(220, 0), ImVec2(260, 420));
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(6, 6));
        if (begin_popup("##columns popup")) {
            for (int c : shown_order_all()) {
                bool on = c < (int)enabled_.size() ? (bool)enabled_[c] : true;
                for (auto &p : pending_enable_)
                    if (p.first == c)
                        on = p.second;
                bool fixed = cols_[c].special == COLUMN_NAME;
                ImGui::PushID(c);
                ImVec2 it = ImGui::GetCursorScreenPos();
                float iw = ImGui::GetContentRegionAvail().x;
                if (ImGui::Selectable("##col", false, fixed ? ImGuiSelectableFlags_Disabled |
                                                                  ImGuiSelectableFlags_NoAutoClosePopups
                                                            : ImGuiSelectableFlags_NoAutoClosePopups,
                                      ImVec2(iw, 22.0f)))
                    pending_enable_.push_back({c, !on});
                put(fonts.body, ImVec2(it.x + 4.0f, it.y + (22.0f - fsize(fonts.body)) * 0.5f), fixed ? FAINT : INK2,
                    labels_[c].c_str());
                if (on)
                    put(fonts.body, ImVec2(it.x + iw - 20.0f, it.y + (22.0f - fsize(fonts.body)) * 0.5f),
                        fixed ? FAINT : ACC, ICON_CHECK);
                ImGui::PopID();
            }
            ImGui::EndPopup();
        }
        ImGui::PopStyleVar();
        // Rows: the limit.
        ImVec2 r0(rx, y);
        ImGui::SetCursorScreenPos(r0);
        if (ImGui::InvisibleButton("##rows", ImVec2(rows_w, 28.0f)))
            ImGui::OpenPopup("##rows menu");
        bool hover = ImGui::IsItemHovered();
        ImDrawList *dl = ImGui::GetWindowDrawList();
        float split = r0.x + 16.0f + measure(fonts.medium, "Rows").x;
        if (hover)
            dl->AddRectFilled(r0, ImVec2(r0.x + rows_w, r0.y + 28.0f), HOVER, 7.0f);
        dl->AddRect(r0, ImVec2(r0.x + rows_w, r0.y + 28.0f), LINE, 7.0f);
        dl->AddLine(ImVec2(split, r0.y), ImVec2(split, r0.y + 28.0f), LINE);
        put(fonts.medium, ImVec2(r0.x + 8.0f, r0.y + (28.0f - fsize(fonts.medium)) * 0.5f), MUTE, "Rows");
        put(fonts.body, ImVec2(split + 9.0f, r0.y + (28.0f - fsize(fonts.body)) * 0.5f), INK2, limit_text.c_str());
        tip("The most rows to show");
        ImGui::SetNextWindowPos(ImVec2(r0.x, r0.y + 32.0f));
        if (begin_popup("##rows menu")) {
            static const int LIMITS[] = {0, 50, 100, 500, 1000};
            for (int l : LIMITS) {
                std::string item = l ? thousands(l) : "All";
                if (ImGui::Selectable(item.c_str(), limit_ == l, 0, ImVec2(120, 0))) {
                    limit_ = l;
                    run_from_panel(true);
                }
            }
            ImGui::Separator();
            ImGui::SetNextItemWidth(120);
            int typed = limit_;
            if (ImGui::InputInt("##limit", &typed, 0, 0, ImGuiInputTextFlags_EnterReturnsTrue)) {
                limit_ = std::max(0, std::min(typed, 1000000));
                run_from_panel(true);
                ImGui::CloseCurrentPopup();
            }
            ImGui::EndPopup();
        }
        ImGui::SetCursorScreenPos(ImVec2(cx, y));
        if (editing()) {
            // Edit mode: Check and Write take the places of Compare, Export list and Export CSV.
            if (database_edit())
                draw_db_toolbar(cx - db_w, y);
            draw_edit_toolbar(cx, ex, y);
            ImGui::EndChild();
            ImGui::GetWindowDrawList()->AddLine(ImVec2(at.x, at.y + BAR - 0.5f), ImVec2(at.x + w, at.y + BAR - 0.5f),
                                                LINE);
            return;
        }
        if (button(ICON_COMPARE, cmp.c_str(), ticked_.size() == 2, false, cmp_w)) {
            compare_[0] = ticked_[0];
            compare_[1] = ticked_[1];
            compare_open_ = true;
        }
        tip(ticked_.size() == 2 ? "Compare the two ticked rows" : "Tick two rows to compare them");
    }
    if (lists) {
        bool save = opened_ && opened_->d.is_save;
        ImGui::SetCursorScreenPos(ImVec2(lx, y));
        if (button(ICON_LIST_CHECKS, list_label, has_result_ && save, false, list_w))
            open_list_export();
        tip(!save ? "Open a save to make a list for the game's Short List"
                  : compact ? "Export list\nThe players, for the game's Short List"
                            : "The players, as a file the game's Short List loads");
    }
    ImGui::SetCursorScreenPos(ImVec2(ex, y));
    if (button(ICON_DOWNLOAD, export_label, has_result_, false, export_w))
        open_export();
    tip(compact ? "Export CSV\n" SHORTCUT "E" : "The rows and the shown columns, in their order\n" SHORTCUT "E");
    ImGui::EndChild();
    ImGui::GetWindowDrawList()->AddLine(ImVec2(at.x, at.y + BAR - 0.5f), ImVec2(at.x + w, at.y + BAR - 0.5f), LINE);
}

void ScoutApp::draw_statusbar() {
    ImVec2 at = ImGui::GetCursorScreenPos();
    float w = ImGui::GetContentRegionAvail().x;
    ImDrawList *dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(at, ImVec2(at.x + w, at.y + STATUS), HEAD_BG);
    dl->AddLine(at, ImVec2(at.x + w, at.y), LINE);
    float y = at.y + (STATUS - fsize(fonts.small)) * 0.5f, x = at.x + 12.0f;
    std::string sort = run_sort_.empty() ? std::string("Sort: row order") : "Sort: " + sort_words();
    put(fonts.small, ImVec2(x, y), MUTE, sort.c_str());
    x += measure(fonts.small, sort.c_str()).x + 16.0f;
    if (!ticked_.empty()) {
        std::string t = std::to_string(ticked_.size()) + " ticked";
        put(fonts.small, ImVec2(x, y), MUTE, t.c_str());
        x += measure(fonts.small, t.c_str()).x + 16.0f;
    }
    if (has_result_ && result_.row_count < result_.found) {
        std::string t = "First " + thousands(result_.row_count) + " shown";
        put(fonts.small, ImVec2(x, y), MUTE, t.c_str());
        x += measure(fonts.small, t.c_str()).x + 16.0f;
    }
    // Edit mode: the result of Check, while the changes are those it checked.
    std::string checked_ok, checked_err;
    if (editing() && checked_generation_ == edit_generation_) {
        if (checked_ok_) {
            size_t n = change_count();
            checked_ok = std::to_string(n) + (n == 1 ? " change passes" : " changes pass") + " every check";
        } else {
            checked_err = check_error_;
        }
    }
    const std::string &err = !checked_err.empty() ? checked_err : !csv_error_.empty() ? csv_error_ : saved_error_;
    const std::string &ok = !checked_ok.empty() ? checked_ok : !csv_message_.empty() ? csv_message_ : saved_message_;
    const std::string &msg = !err.empty() ? err : ok;
    if (!msg.empty()) {
        float mw = measure(fonts.small, msg.c_str()).x;
        float mx = std::max(x, at.x + w - 12.0f - mw);
        dl->PushClipRect(ImVec2(x, at.y), ImVec2(at.x + w - 12.0f, at.y + STATUS), true);
        put(fonts.small, ImVec2(mx, y), !err.empty() ? RED : GREEN, msg.c_str());
        dl->PopClipRect();
    }
    ImGui::Dummy(ImVec2(w, STATUS));
}

void ScoutApp::draw_results() {
    if (!has_result_) {
        ImGui::SetCursorPos(ImVec2(16, 16));
        ImGui::BeginChild("##no results", ImVec2(ImGui::GetContentRegionAvail().x - 16.0f, 0),
                          ImGuiChildFlags_AutoResizeY);
        if (!search_error_.empty())
            callout(true, "The search does not run", search_error_.c_str());
        ImGui::EndChild();
        return;
    }
    if (result_.found == 0) {
        // Nothing matches: say so in the middle, with a way out.
        ImVec2 room = ImGui::GetContentRegionAvail(), o = ImGui::GetCursorScreenPos();
        float cx = o.x + room.x * 0.5f, cy = o.y + room.y * 0.38f;
        ImDrawList *dl = ImGui::GetWindowDrawList();
        dl->AddCircleFilled(ImVec2(cx, cy), 22.0f, SEG_BG);
        ImVec2 m = measure(fonts.medium, ICON_SEARCH);
        put(fonts.medium, ImVec2(cx - m.x * 0.5f, cy - fsize(fonts.medium) * 0.5f), MUTE, ICON_SEARCH);
        std::string none = std::string("No ") + KIND_ROWS[kind_] + " match";
        m = measure(fonts.medium, none.c_str());
        put(fonts.medium, ImVec2(cx - m.x * 0.5f, cy + 34.0f), INK, none.c_str());
        if (!filters_.empty() || find_[0]) {
            float bw = 10.0f + measure(fonts.medium, ICON_X).x + 6.0f + measure(fonts.medium, "Clear filters").x + 10.0f;
            ImGui::SetCursorScreenPos(ImVec2(cx - bw * 0.5f, cy + 62.0f));
            if (button(ICON_X, "Clear filters")) {
                filters_.clear();
                find_[0] = 0;
                run_from_panel();
            }
        }
        return;
    }
    int columns = shown_ + 1;
    if (columns > IMGUI_TABLE_MAX_COLUMNS) {
        ImGui::SetCursorPos(ImVec2(16, 16));
        callout(true, "Too many columns to show", "Export the search to CSV to see every column.");
        return;
    }
    ImGuiTableFlags flags = ImGuiTableFlags_Sortable | ImGuiTableFlags_SortMulti | ImGuiTableFlags_SortTristate |
                            ImGuiTableFlags_Reorderable | ImGuiTableFlags_Hideable | ImGuiTableFlags_Resizable |
                            ImGuiTableFlags_ScrollX | ImGuiTableFlags_ScrollY | ImGuiTableFlags_SizingFixedFit;
    // The widths: the mockup's, less the padding of the cell (8 each side). One column (club, division or name)
    // takes the room that is left, as the mockup's table fills its width.
    auto width_of = [this](int c) {
        const char *name = cols_[c].name;
        return cols_[c].special == COLUMN_NAME               ? 140.0f
               : cols_[c].special == COLUMN_ROW              ? 44.0f
               : std::strcmp(name, "current_ability") == 0   ? 116.0f
               : is_ability(name)                            ? 86.0f
               : std::strcmp(name, "age") == 0               ? 24.0f
               : is_money(name)                              ? 60.0f
               : std::strcmp(name, "club") == 0              ? 176.0f
               : std::strcmp(name, "nation") == 0            ? 74.0f
               : std::strcmp(name, "division") == 0          ? 190.0f
               : attr_group_of(name) >= 0                    ? 84.0f
               : number_[c]                                  ? 74.0f
                                                             : 120.0f;
    };
    int stretch = -1;
    for (int c = 0; c < shown_ && stretch < 0; c++)
        if (std::strcmp(cols_[c].name, kind_ == SEARCH_TEAM ? "division" : "club") == 0)
            stretch = c;
    for (int c = 0; c < shown_ && stretch < 0; c++)
        if (cols_[c].special == COLUMN_NAME)
            stretch = c;
    float fixed = 16.0f + 16.0f; // the tick column, and the least the filling column gets
    for (int c = 0; c < shown_; c++)
        if ((c < (int)enabled_.size() ? enabled_[c] : true) && c != stretch)
            fixed += width_of(c) + 16.0f;
    // The room inside the table's own scroll bar, or the sum of the widths where that is more (it scrolls across).
    float inner = std::max(ImGui::GetContentRegionAvail().x - ImGui::GetStyle().ScrollbarSize - 1.0f, fixed + 96.0f);
    char id[32];
    std::snprintf(id, sizeof id, "##results%d", generation_);
    ImGui::PushStyleVar(ImGuiStyleVar_CellPadding, ImVec2(8, 8.5f));
    ImGui::PushStyleColor(ImGuiCol_HeaderHovered, ImVec4(0, 0, 0, 0));
    ImGui::PushStyleColor(ImGuiCol_HeaderActive, ImVec4(0, 0, 0, 0));
    ImGui::PushStyleColor(ImGuiCol_Header, ImVec4(0, 0, 0, 0));
    // No lines between columns: a column's edge shows only while the mouse is on it (to resize it). The lines under
    // the rows are drawn below, as the mockup's.
    ImGui::PushStyleColor(ImGuiCol_TableBorderLight, ImVec4(0, 0, 0, 0));
    ImGui::PushStyleColor(ImGuiCol_TableBorderStrong, ImVec4(0, 0, 0, 0));
    bool open = ImGui::BeginTable(id, columns, flags, ImVec2(0, 0), inner);
    ImGui::PopStyleColor(2);
    if (!open) {
        ImGui::PopStyleColor(3);
        ImGui::PopStyleVar();
        return;
    }
    ImGui::TableSetupScrollFreeze(1, 1);
    ImGui::TableSetupColumn("Tick", ImGuiTableColumnFlags_NoSort | ImGuiTableColumnFlags_NoHide |
                                        ImGuiTableColumnFlags_NoReorder | ImGuiTableColumnFlags_NoResize |
                                        ImGuiTableColumnFlags_WidthFixed,
                            16.0f);
    for (int c = 0; c < shown_; c++) {
        ImGuiTableColumnFlags cf = number_[c] ? ImGuiTableColumnFlags_PreferSortDescending : 0;
        if (cols_[c].special == COLUMN_NAME)
            cf |= ImGuiTableColumnFlags_NoHide;
        float width = width_of(c);
        if (c == stretch) {
            cf |= ImGuiTableColumnFlags_WidthStretch;
            width = 1.0f;
        } else {
            cf |= ImGuiTableColumnFlags_WidthFixed;
        }
        ImGui::TableSetupColumn(labels_[c].c_str(), cf, width, (ImGuiID)c);
    }

    // The headings: Dear ImGui's own (sort, move, the menu), with the label drawn in the look.
    ImGuiTable *table = ImGui::GetCurrentTable();
    ImGui::TableNextRow(ImGuiTableRowFlags_Headers, 34.0f);
    for (int col = 0; col < columns; col++) {
        if (!ImGui::TableSetColumnIndex(col))
            continue;
        ImGui::PushID(col);
        ImVec2 at = ImGui::GetCursorScreenPos();
        bool sorted = col > 0 && table->Columns[col].SortOrder != -1;
        // Dear ImGui's own heading (sort, move, the menu) with its arrow hidden: the look draws an arrow before the
        // label and the sort's order after it, as the mockup does.
        ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0, 0, 0, 0));
        ImGui::TableHeader("##h");
        ImGui::PopStyleColor();
        if (col > 0) {
            const char *meaning = column_tip(cols_[col - 1].name);
            std::string t = std::string(meaning ? meaning : labels_[col - 1].c_str()) +
                            "\nClick to sort. Shift-click to sort by two.";
            tip(t.c_str());
        }
        if (col > 0) {
            int c = col - 1;
            // The mockup's headings: small capitals, semi-bold, grey; the sorted column's in the accent.
            std::string upper = labels_[c];
            for (char &ch : upper)
                if (ch >= 'a' && ch <= 'z')
                    ch = (char)(ch - 'a' + 'A');
            const char *label = upper.c_str();
            float left = at.x, right = table->Columns[col].MaxX - 8.0f;
            ImFont *f = fonts.label;
            float y = at.y + 2.0f;
            const char *arrow = table->Columns[col].SortDirection == ImGuiSortDirection_Ascending ? ICON_ARROW_UP
                                                                                                 : ICON_ARROW_DOWN;
            std::string order = sorted && table->SortSpecsCount > 1
                                    ? std::to_string(table->Columns[col].SortOrder + 1) : std::string();
            float aw = sorted ? measure(f, arrow).x + 3.0f : 0.0f;
            float ow = order.empty() ? 0.0f : measure(fonts.label, order.c_str()).x + 3.0f;
            float lw = std::min(measure(f, label).x, std::max(0.0f, right - left - aw - ow));
            float x = number_[c] ? std::max(left, right - aw - lw - ow) : left;
            if (sorted)
                put(f, ImVec2(x, y), ACC, arrow);
            ImGui::SetCursorScreenPos(ImVec2(x + aw, y));
            clipped(f, sorted ? ACC : MUTE, label, x + aw + lw);
            if (!order.empty())
                put(fonts.label, ImVec2(x + aw + lw + 3.0f, y + 1.0f), ACC, order.c_str());
        }
        ImGui::PopID();
    }
    for (auto &p : pending_enable_)
        if (p.first >= 0 && p.first < shown_)
            ImGui::TableSetColumnEnabled(p.first + 1, p.second);
    pending_enable_.clear();

    // The column order and the shown columns, for a saved search and the CSV file.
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
                    ImGui::PopStyleColor(3);
                    ImGui::PopStyleVar();
                    return;
                }
            }
        }
    }

    // A line under a row, across the visible table.
    // Lines and the selected row's edge never draw over the heading row, which stays while the rows scroll.
    float body_top = table->RowPosY2;
    auto row_line = [table, &body_top](float y, ImU32 colour) {
        if (y - 1.0f < body_top - 1.0f)
            return;
        ImDrawList *rl = ImGui::GetWindowDrawList();
        float x0 = table->OuterRect.Min.x, x1 = table->OuterRect.Max.x;
        rl->PushClipRect(ImVec2(x0, y - 1.0f), ImVec2(x1, y + 1.0f), false);
        rl->AddLine(ImVec2(x0, y - 0.5f), ImVec2(x1, y - 0.5f), colour);
        rl->PopClipRect();
    };
    ImGui::TableSetColumnIndex(0);
    row_line(body_top, LINE);

    // The rows rise into place when a file opens and when Players, Staff or Teams is picked (not on each search): the
    // first 12 fade in 35 ms apart, each in 0.52 s.
    static unsigned risen_open = 0;
    static int risen_kind = -1;
    static double risen_at = 0.0;
    if (risen_open != opens_ || risen_kind != kind_) {
        risen_open = opens_;
        risen_kind = kind_;
        risen_at = ImGui::GetTime();
    }
    struct Veil {
        float y0, y1, a;
    };
    std::vector<Veil> veils;
    ImGuiListClipper clipper;
    clipper.Begin((int)result_.row_count, 34.0f);
    int keep = -1; // the selected row, kept for the keyboard's scroll to it
    if (scroll_to_selected_)
        for (int i = 0; i < (int)result_.row_count && keep < 0; i++)
            if (result_.rows[i] == selected_)
                keep = i;
    if (keep >= 0)
        clipper.IncludeItemByIndex(keep);
    char textbuf[4096];
    while (clipper.Step()) {
        for (int i = clipper.DisplayStart; i < clipper.DisplayEnd; i++) {
            long row = result_.rows[i];
            ImGui::TableNextRow(0, 34.0f);
            ImGui::TableSetColumnIndex(0);
            ImGui::PushID((int)row);
            if (i == keep) {
                ImGui::SetScrollHereY(0.5f);
                scroll_to_selected_ = false;
            }
            ImVec2 at = ImGui::GetCursorPos();
            if (ImGui::Selectable("##row", row == selected_,
                                  ImGuiSelectableFlags_SpanAllColumns | ImGuiSelectableFlags_AllowOverlap)) {
                selected_ = row;
                drawer_find_[0] = 0;
            }
            bool hover = ImGui::IsItemHovered();
            if (ImGui::IsItemClicked())
                sound(selected_ < 0 ? PAGE : TICK); // a click that opens the drawer, or one in the list
            float h = anim(ImGui::GetItemID(), hover, 0.15f);
            ImU32 zebra = i % 2 ? IM_COL32(0xfa, 0xfb, 0xfc, 255) : PANE;
            if (row == selected_)
                ImGui::TableSetBgColor(ImGuiTableBgTarget_RowBg0, SEL);
            else if (h > 0.0f)
                ImGui::TableSetBgColor(ImGuiTableBgTarget_RowBg0, mix(zebra, HOVER, h));
            else if (i % 2)
                ImGui::TableSetBgColor(ImGuiTableBgTarget_RowBg0, zebra);
            if (row == selected_) {
                // The accent edge of the selected row (inset 3px 0 0), over the cell's own clipping.
                float x0 = table->OuterRect.Min.x;
                ImDrawList *rl = ImGui::GetWindowDrawList();
                rl->PushClipRect(ImVec2(x0, std::max(table->RowPosY1, body_top)), ImVec2(x0 + 3.0f, table->RowPosY2),
                                 false);
                rl->AddRectFilled(ImVec2(x0, table->RowPosY1), ImVec2(x0 + 3.0f, table->RowPosY2), ACC);
                rl->PopClipRect();
            }
            if (i < 12 && !still()) {
                float t = (float)(ImGui::GetTime() - risen_at) - 0.035f * (float)i;
                float a = ease(t / 0.52f, OUT);
                if (a < 1.0f)
                    veils.push_back({table->RowPosY1, table->RowPosY2, a});
            }
            ImGui::SetCursorPos(ImVec2(at.x, at.y + 1.0f));
            bool ticked = std::find(ticked_.begin(), ticked_.end(), row) != ticked_.end();
            // The tick box shows on the row under the mouse, a ticked row and the selected row.
            float shown = std::max(h, ticked || row == selected_ ? 1.0f : 0.0f);
            if (tick("##tick", &ticked, shown)) {
                if (ticked) {
                    ticked_.push_back(row);
                    if (ticked_.size() > 2)
                        ticked_.erase(ticked_.begin());
                } else {
                    ticked_.erase(std::remove(ticked_.begin(), ticked_.end(), row), ticked_.end());
                }
            }
            for (int c = 0; c < shown_; c++) {
                if (!ImGui::TableSetColumnIndex(c + 1))
                    continue;
                const char *name = cols_[c].name;
                search_value v;
                search_value_get(&search_, &cols_[c], row, &v);
                search_value_text(&v, textbuf, sizeof textbuf);
                bool num = v.kind == VALUE_NUMBER;
                double n = v.number;
                search_value_free(&v);
                float right = table->Columns[c + 1].MaxX - 8.0f;
                if (cols_[c].special == COLUMN_NAME) {
                    ImGui::SetCursorScreenPos(ImVec2(ImGui::GetCursorScreenPos().x, ImGui::GetCursorScreenPos().y - 1.0f));
                    clipped(fonts.name, INK, textbuf, right);
                } else if (num && is_ability(name)) {
                    float w = 26.0f + 8.0f + 26.0f;
                    ImGui::SetCursorScreenPos(ImVec2(std::max(ImGui::GetCursorScreenPos().x, right - w),
                                                     ImGui::GetCursorScreenPos().y));
                    ability_bar(n, textbuf);
                } else if (num && attr_group_of(name) >= 0) {
                    float w = std::max(24.0f, measure(fonts.chip, textbuf).x + 8.0f);
                    ImGui::SetCursorScreenPos(ImVec2(std::max(ImGui::GetCursorScreenPos().x, right - w),
                                                     ImGui::GetCursorScreenPos().y));
                    band_chip(n, textbuf);
                } else if (num && is_money(name)) {
                    clipped(fonts.body, INK2, money_text(n).c_str(), right, true);
                } else if (num) {
                    clipped(fonts.body, INK2, textbuf, right, true);
                } else {
                    clipped(fonts.body, INK2, date_text(textbuf).c_str(), right);
                }
            }
            ImGui::PopID();
        }
    }
    ImRect inner_rect = table->InnerRect;
    ImGui::EndTable();
    // The rising rows: a veil of the pane over each, clearing as the row comes in.
    if (!veils.empty()) {
        ImDrawList *dl = ImGui::GetWindowDrawList();
        dl->PushClipRect(ImVec2(inner_rect.Min.x, body_top), inner_rect.Max, true);
        for (const Veil &v : veils)
            dl->AddRectFilled(ImVec2(inner_rect.Min.x, v.y0), ImVec2(inner_rect.Max.x, v.y1),
                              fade(PANE, 1.0f - v.a));
        dl->PopClipRect();
    }
    ImGui::PopStyleColor(3);
    ImGui::PopStyleVar();
}

// The details drawer

void ScoutApp::draw_drawer() {
    long row = selected_ >= 0 ? selected_ : drawer_row_;
    bool people = kind_ != SEARCH_TEAM;
    ImDrawList *dl = ImGui::GetWindowDrawList();
    float w = ImGui::GetContentRegionAvail().x;
    ImVec2 at = ImGui::GetCursorScreenPos();

    // The heading on the club's band: name, club, the compare tick and close. The band is drawn after the text (on
    // the channel below it), when its height is known.
    std::string name = row_label(row);
    std::string sub = people ? value_text("club", row) : value_text("division", row);
    ImVec2 b0(at.x + 10.0f, at.y + 10.0f);
    float band_w = w - 20.0f;
    dl->ChannelsSplit(2);
    dl->ChannelsSetCurrent(1);
    ImGui::SetCursorScreenPos(ImVec2(b0.x + 16.0f, b0.y + 13.0f));
    ImGui::PushTextWrapPos(b0.x + band_w - 76.0f - ImGui::GetWindowPos().x);
    text(fonts.title, CLUB_INK, name.c_str());
    ImGui::PopTextWrapPos();
    ImGui::SetCursorScreenPos(ImVec2(b0.x + 16.0f, ImGui::GetCursorScreenPos().y + 1.0f));
    text(fonts.body, fade(CLUB_INK, 0.9f), sub.c_str());
    float band_end = std::max(ImGui::GetCursorScreenPos().y + 11.0f, b0.y + 12.0f + 28.0f + 12.0f);
    ImGui::SetCursorScreenPos(ImVec2(b0.x + band_w - 12.0f - 28.0f - 4.0f - 28.0f, b0.y + 12.0f));
    bool ticked = std::find(ticked_.begin(), ticked_.end(), row) != ticked_.end();
    if (icon_button("##cmp", ICON_COMPARE, true, 28.0f, true)) {
        if (ticked)
            ticked_.erase(std::remove(ticked_.begin(), ticked_.end(), row), ticked_.end());
        else {
            ticked_.push_back(row);
            if (ticked_.size() > 2)
                ticked_.erase(ticked_.begin());
        }
    }
    tip(ticked ? "Untick for compare" : "Tick for compare");
    ImGui::SetCursorScreenPos(ImVec2(b0.x + band_w - 12.0f - 28.0f, b0.y + 12.0f));
    bool close = icon_button("##close", ICON_X, true, 28.0f, true);
    tip("Close\nEsc");
    dl->ChannelsSetCurrent(0);
    header_band(dl, b0, ImVec2(b0.x + band_w, band_end));
    dl->ChannelsMerge();
    if (close) {
        selected_ = -1;
        ImGui::SetCursorScreenPos(at);
        return;
    }
    float after = band_end + 2.0f;

    // Key facts in four columns.
    // The contract's wage and end, which the game shows, or the staff record's in a file with no contracts.
    static const char *const PLAYER[] = {"age", "nation", "born", "date_joined", "value", "contract.wage",
                                         "contract.end_date", "current_reputation", "contract.release_clause",
                                         "contract.type", "loan.club", "loan.end_date", nullptr};
    static const char *const STAFF[] = {"age", "nation", "born", "date_joined", "contract.wage", "contract.end_date",
                                        "current_reputation", "nation2", nullptr};
    static const char *const TEAM[] = {"nation", "division", "reputation", "short_name", nullptr};
    const char *const *list = kind_ == SEARCH_PLAYER ? PLAYER : kind_ == SEARCH_STAFF ? STAFF : TEAM;
    std::vector<const char *> keys;
    for (int i = 0; list[i]; i++) {
        const char *key = list[i];
        if (all_index_.find(key) == all_index_.end())
            key = std::strcmp(key, "contract.wage") == 0 ? "wage" : std::strcmp(key, "contract.end_date") == 0 ? "contract_end" : nullptr;
        if (key && all_index_.find(key) != all_index_.end())
            keys.push_back(key);
    }
    keys.push_back(nullptr);
    float y = after + 10.0f, cw = (w - 32.0f - 30.0f) / 4.0f;
    int k = 0;
    for (int i = 0; keys[i]; i++) {
        float x = at.x + 16.0f + (float)(k % 4) * (cw + 10.0f), yy = y + (float)(k / 4) * 38.0f;
        std::string label = column_label(keys[i]), v = value_text(keys[i], row);
        put(fonts.small, ImVec2(x, yy), FAINT, label.c_str());
        ImGui::SetCursorScreenPos(ImVec2(x, yy + 16.0f));
        clipped(fonts.small_medium, INK, v.empty() ? "-" : v.c_str(), x + cw);
        ImGui::SetCursorScreenPos(ImVec2(x, yy));
        ImGui::PushID(keys[i]);
        ImGui::Dummy(ImVec2(cw, 34.0f));
        ImGui::PopID();
        tip(column_tip(keys[i]));
        k++;
    }
    y += (float)((k + 3) / 4) * 38.0f + 4.0f;
    dl->AddLine(ImVec2(at.x, y), ImVec2(at.x + w, y), LINE2);

    // Current ability and potential.
    if (people && all_index_.count("current_ability") && all_index_.count("potential_ability")) {
        y += 10.0f;
        const char *ab[2] = {"current_ability", "potential_ability"};
        float bw = (w - 32.0f - 8.0f) * 0.5f;
        // The bars fill from nothing each time the drawer shows another row (0.6 s).
        static long grown_row = -1;
        bool regrow = row != grown_row;
        grown_row = row;
        for (int i = 0; i < 2; i++) {
            float x = at.x + 16.0f + (float)i * (bw + 8.0f);
            dl->AddRectFilled(ImVec2(x, y), ImVec2(x + bw, y + 62.0f), BG, 12.0f);
            dl->AddRect(ImVec2(x, y), ImVec2(x + bw, y + 62.0f), LINE2, 12.0f);
            std::string label = column_label(ab[i]), v;
            double n = 0;
            bool num = false;
            value_of(ab[i], row, v, n, num);
            put(fonts.small, ImVec2(x + 10.0f, y + 8.0f), MUTE, label.c_str());
            put(fonts.kpi, ImVec2(x + 10.0f, y + 23.0f), INK, v.c_str());
            float track = bw - 20.0f;
            dl->AddRectFilled(ImVec2(x + 10.0f, y + 50.0f), ImVec2(x + 10.0f + track, y + 55.0f), TRACK, 3.0f);
            ImGuiID grow_id = ImGui::GetID(("##grow" + std::to_string(i)).c_str());
            if (regrow)
                anim(grow_id, false, 0.0f);
            float grow = anim(grow_id, true, 0.6f, OUT);
            float fill = (float)std::min(1.0, std::max(0.0, n / 200.0)) * track * grow;
            dl->AddRectFilled(ImVec2(x + 10.0f, y + 50.0f), ImVec2(x + 10.0f + fill, y + 55.0f), ACC, 3.0f);
            ImGui::SetCursorScreenPos(ImVec2(x, y));
            ImGui::PushID(i);
            ImGui::Dummy(ImVec2(bw, 62.0f));
            ImGui::PopID();
            tip(column_tip(ab[i]));
        }
        y += 72.0f;
        dl->AddLine(ImVec2(at.x, y), ImVec2(at.x + w, y), LINE2);
    }

    // The tabs.
    int shown_values = 0;
    for (int c = 0; c < all_count_; c++)
        shown_values += !hide_column(all_cols_[c].name);
    bool groups = false;
    for (int g = 0; g < ATTR_GROUP_COUNT && !groups; g++)
        for (int i = 0; ATTR_GROUPS[g].fields[i] && !groups; i++)
            groups = all_index_.count(ATTR_GROUPS[g].fields[i]) > 0;
    if (!groups)
        drawer_tab_ = 1;
    y += 10.0f;
    std::string count = std::to_string(shown_values);
    static const char *const NAMES[] = {"Attributes", "All values"};
    const char *names[2] = {NAMES[0], NAMES[1]}, *counts[2] = {nullptr, count.c_str()};
    ImGui::SetCursorScreenPos(ImVec2(at.x + 12.0f, y));
    int t = groups ? tabs("drawer tabs", names, counts, 2, drawer_tab_, 12.0f)
                   : tabs("drawer tabs", names + 1, counts + 1, 1, 0, 12.0f);
    if (t >= 0 && groups)
        drawer_tab_ = t;
    y += TABS_H + 6.0f;
    ImGui::SetCursorScreenPos(ImVec2(at.x, y));

    if (drawer_tab_ == 1) {
        draw_drawer_values(row);
        return;
    }
    // The four groups, coloured by band.
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(16, 4));
    ImGui::BeginChild("##attributes", ImVec2(0, 0), ImGuiChildFlags_AlwaysUseWindowPadding);
    ImGui::PopStyleVar();
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0, 0));
    float gw = ImGui::GetContentRegionAvail().x, half = (gw - 20.0f) * 0.5f;
    for (int g = 0; g < ATTR_GROUP_COUNT; g++) {
        std::vector<const char *> present;
        for (int i = 0; ATTR_GROUPS[g].fields[i]; i++)
            if (all_index_.count(ATTR_GROUPS[g].fields[i]))
                present.push_back(ATTR_GROUPS[g].fields[i]);
        if (present.empty())
            continue;
        ImGui::Dummy(ImVec2(0, 8));
        heading(ATTR_GROUPS[g].title, ATTR_GROUPS[g].hidden ? ICON_EYE_OFF : nullptr);
        if (ATTR_GROUPS[g].hidden)
            tip("The game uses these but never shows them");
        ImGui::Dummy(ImVec2(0, 3));
        // Across, then down, as the mockup reads.
        int rows = (int)(present.size() + 1) / 2;
        ImVec2 g0 = ImGui::GetCursorScreenPos();
        for (int i = 0; i < (int)present.size(); i++) {
            int col = i % 2, r = i / 2;
            float x = g0.x + (float)col * (half + 20.0f), yy = g0.y + (float)r * 19.0f;
            std::string label = column_label(present[i]), v;
            double n = 0;
            bool num = false;
            value_of(present[i], row, v, n, num);
            put(fonts.body, ImVec2(x, yy + 1.0f), INK2, label.c_str());
            float chip = std::max(24.0f, measure(fonts.chip, v.c_str()).x + 8.0f);
            ImGui::SetCursorScreenPos(ImVec2(x + half - chip, yy));
            ImGui::PushID(present[i]);
            if (num)
                band_chip(n, v.c_str());
            else
                text(fonts.small, FAINT, v.c_str());
            ImGui::PopID();
            ImGui::SetCursorScreenPos(ImVec2(x, yy));
            ImGui::PushID(i);
            ImGui::Dummy(ImVec2(half, 18.0f));
            ImGui::PopID();
            tip(column_tip(present[i]));
        }
        ImGui::SetCursorScreenPos(ImVec2(g0.x, g0.y + (float)rows * 19.0f));
        ImGui::Dummy(ImVec2(0, 0));
    }
    ImGui::Dummy(ImVec2(0, 12));
    ImGui::PopStyleVar();
    ImGui::EndChild();
}

void ScoutApp::draw_drawer_values(long row) {
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(16, 10));
    ImGui::BeginChild("##values head", ImVec2(0, 48), ImGuiChildFlags_AlwaysUseWindowPadding,
                      ImGuiWindowFlags_NoScrollbar);
    ImGui::PopStyleVar();
    float w = ImGui::GetContentRegionAvail().x;
    search_box("##drawer find", "Find a value", drawer_find_, sizeof drawer_find_, w - 140.0f);
    ImGui::SameLine(0, 12);
    ImVec2 at = ImGui::GetCursorScreenPos();
    put(fonts.small, ImVec2(at.x, at.y + (28.0f - fsize(fonts.small)) * 0.5f), MUTE, "Unknown fields");
    ImGui::SetCursorScreenPos(ImVec2(ImGui::GetWindowPos().x + 16.0f + w - 26.0f, at.y + 6.0f));
    if (toggle("##unknown", &show_unknown_) && preset_ == PRESET_ALL) {
        column_key_.clear();
        run_from_panel(true);
    }
    tip("Fields with no known meaning, such as b22");
    ImGui::EndChild();
    std::string find = trim(drawer_find_), folded;
    for (char c : find)
        folded += (char)(c >= 'A' && c <= 'Z' ? c + 32 : c);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(16, 0));
    ImGui::BeginChild("##values", ImVec2(0, 0), ImGuiChildFlags_AlwaysUseWindowPadding);
    ImGui::PopStyleVar();
    float lw = ImGui::GetContentRegionAvail().x;
    ImGuiListClipper clip;
    std::vector<int> list;
    for (int c = 0; c < all_count_; c++) {
        const char *name = all_cols_[c].name;
        if (hide_column(name))
            continue;
        if (!folded.empty()) {
            std::string label = column_label(name), low;
            for (char ch : label)
                low += (char)(ch >= 'A' && ch <= 'Z' ? ch + 32 : ch);
            if (low.find(folded) == std::string::npos && !std::strstr(name, folded.c_str()))
                continue;
        }
        list.push_back(c);
    }
    clip.Begin((int)list.size(), 24.0f);
    while (clip.Step())
        for (int i = clip.DisplayStart; i < clip.DisplayEnd; i++) {
            const char *name = all_cols_[list[i]].name;
            ImVec2 p = ImGui::GetCursorScreenPos();
            std::string label = column_label(name), v = value_text(name, row);
            put(fonts.body, ImVec2(p.x, p.y + 4.0f), INK2, label.c_str());
            float vw = measure(fonts.body, v.c_str()).x, max_w = lw * 0.55f;
            ImGui::SetCursorScreenPos(ImVec2(p.x + lw - std::min(vw, max_w), p.y + 4.0f));
            clipped(fonts.body, INK, v.c_str(), p.x + lw);
            ImGui::SetCursorScreenPos(p);
            ImGui::Dummy(ImVec2(lw, 24.0f));
            if (!column_unknown(name)) {
                const char *meaning = column_tip(name);
                std::string t = meaning ? std::string(meaning) + "\n" + name : std::string(name);
                tip(t.c_str());
            }
            ImGui::GetWindowDrawList()->AddLine(ImVec2(p.x, p.y + 23.5f), ImVec2(p.x + lw, p.y + 23.5f), LINE2);
        }
    ImGui::EndChild();
}

// The compare view

void ScoutApp::draw_compare() {
    float w = ImGui::GetContentRegionAvail().x;
    ImVec2 at = ImGui::GetCursorScreenPos();
    ImDrawList *dl = ImGui::GetWindowDrawList();
    bool people = kind_ != SEARCH_TEAM, players = kind_ == SEARCH_PLAYER;

    // The toolbar: back, the title, Only differences and Export CSV.
    ImGui::SetCursorScreenPos(ImVec2(at.x + 12.0f, at.y + 10.0f));
    if (icon_button("##back", ICON_CHEVRON_LEFT))
        compare_open_ = false;
    tip("Back to the results\nEsc");
    float x = at.x + 12.0f + 28.0f + 10.0f;
    put(fonts.count, ImVec2(x, at.y + (BAR - fsize(fonts.count)) * 0.5f), INK, "Compare");
    x += measure(fonts.count, "Compare").x + 6.0f;
    std::string two = std::string("2 ") + KIND_ROWS[kind_];
    put(fonts.body, ImVec2(x, at.y + (BAR - fsize(fonts.body)) * 0.5f + 1.0f), MUTE, two.c_str());
    x += measure(fonts.body, two.c_str()).x + 16.0f;
    if (players) {
        static const char *const NAMES[] = {"Attributes", "All values"};
        ImGui::SetCursorScreenPos(ImVec2(x, at.y + 10.0f));
        int t = segmented("compare tabs", NAMES, nullptr, 2, compare_tab_);
        if (t >= 0)
            compare_tab_ = t;
    }
    float export_w = 10.0f + measure(fonts.medium, ICON_DOWNLOAD).x + 6.0f + measure(fonts.medium, "Export CSV").x +
                     10.0f;
    float only_w = 10.0f + measure(fonts.medium, ICON_LIST_FILTER).x + 6.0f + measure(fonts.medium, "Only differences").x +
                   8.0f + 26.0f + 10.0f;
    float ex = at.x + w - 12.0f - export_w, ox = ex - 8.0f - only_w;
    {
        ImVec2 o(ox, at.y + 10.0f);
        ImGui::SetCursorScreenPos(o);
        if (ImGui::InvisibleButton("##only", ImVec2(only_w, 28.0f)))
            compare_only_different_ = !compare_only_different_;
        bool hover = ImGui::IsItemHovered();
        dl->AddRectFilled(o, ImVec2(o.x + only_w, o.y + 28.0f), hover ? HOVER : PANE, 7.0f);
        dl->AddRect(o, ImVec2(o.x + only_w, o.y + 28.0f), LINE, 7.0f);
        float ty = o.y + (28.0f - fsize(fonts.medium)) * 0.5f;
        put(fonts.medium, ImVec2(o.x + 10.0f, ty), MUTE, ICON_LIST_FILTER);
        float tx = o.x + 10.0f + measure(fonts.medium, ICON_LIST_FILTER).x + 6.0f;
        put(fonts.medium, ImVec2(tx, ty), INK2, "Only differences");
        float sx = o.x + only_w - 10.0f - 26.0f;
        dl->AddRectFilled(ImVec2(sx, o.y + 6.0f), ImVec2(sx + 26.0f, o.y + 22.0f),
                          compare_only_different_ ? ACC : IM_COL32(0xd5, 0xd8, 0xdf, 255), 8.0f);
        dl->AddCircleFilled(ImVec2(compare_only_different_ ? sx + 18.0f : sx + 8.0f, o.y + 14.0f), 6.0f, PANE);
    }
    ImGui::SetCursorScreenPos(ImVec2(ex, at.y + 10.0f));
    if (button(ICON_DOWNLOAD, "Export CSV##compare"))
        open_export();
    tip("Every value of the two, side by side\n" SHORTCUT "E");
    dl->AddLine(ImVec2(at.x, at.y + BAR - 0.5f), ImVec2(at.x + w, at.y + BAR - 0.5f), LINE);

    // The two cards and the swap button.
    float y = at.y + BAR + 16.0f, card_w = (w - 40.0f - 56.0f) * 0.5f;
    for (int k = 0; k < 2; k++) {
        long row = compare_[k];
        float cx = at.x + 20.0f + (float)k * (card_w + 56.0f);
        dl->AddRect(ImVec2(cx, y), ImVec2(cx + card_w, y + 64.0f), LINE, 10.0f);
        std::string name = row_label(row);
        std::string sub = people ? value_text("club", row) : value_text("division", row);
        float nums = 0.0f;
        if (people && all_index_.count("current_ability")) {
            const char *keys[2] = {"potential_ability", "current_ability"};
            const char *words[2] = {"Potential", "Current"};
            float rx = cx + card_w - 14.0f;
            for (int i = 0; i < 2; i++) {
                std::string v = value_text(keys[i], row);
                float vw = std::max(measure(fonts.kpi, v.c_str()).x, measure(fonts.small, words[i]).x);
                put(fonts.small, ImVec2(rx - measure(fonts.small, words[i]).x, y + 12.0f), MUTE, words[i]);
                put(fonts.kpi, ImVec2(rx - measure(fonts.kpi, v.c_str()).x, y + 27.0f), INK, v.c_str());
                rx -= vw + 18.0f;
            }
            nums = cx + card_w - 14.0f - rx;
        }
        ImGui::SetCursorScreenPos(ImVec2(cx + 14.0f, y + 13.0f));
        clipped(fonts.card, INK, name.c_str(), cx + card_w - 14.0f - nums - 8.0f);
        ImGui::SetCursorScreenPos(ImVec2(cx + 14.0f, y + 37.0f));
        clipped(fonts.body, MUTE, sub.c_str(), cx + card_w - 14.0f - nums - 8.0f);
    }
    ImGui::SetCursorScreenPos(ImVec2(at.x + 20.0f + card_w + 13.0f, y + 17.0f));
    if (icon_button("##swap", ICON_COMPARE, true, 30.0f))
        std::swap(compare_[0], compare_[1]);
    tip("Swap sides");
    y += 64.0f + 14.0f;
    if (players) {
        // Who is better in how many attributes (a low value is the better one for dirtiness and injury proneness).
        int better[2] = {0, 0}, same = 0;
        for (int g = 0; g < ATTR_GROUP_COUNT; g++)
            for (int i = 0; ATTR_GROUPS[g].fields[i]; i++) {
                const char *f = ATTR_GROUPS[g].fields[i];
                std::string a, b;
                double na = 0, nb = 0;
                bool numa = false, numb = false;
                if (!value_of(f, compare_[0], a, na, numa) || !value_of(f, compare_[1], b, nb, numb) || !numa || !numb)
                    continue;
                if (na == nb)
                    same++;
                else
                    better[(lower_is_better(f) ? na < nb : na > nb) ? 0 : 1]++;
            }
        auto last = [](const std::string &n) {
            size_t sp = n.find_last_of(' ');
            return sp == std::string::npos ? n : n.substr(sp + 1);
        };
        std::string line = last(row_label(compare_[0])) + " better in " + std::to_string(better[0]) + ", " +
                           last(row_label(compare_[1])) + " in " + std::to_string(better[1]) + ", level in " +
                           std::to_string(same) + " of " + std::to_string(better[0] + better[1] + same) +
                           " attributes";
        float lw = measure(fonts.small, line.c_str()).x;
        put(fonts.small, ImVec2(at.x + (w - lw) * 0.5f, y - 8.0f), MUTE, line.c_str());
        y += 12.0f;
    }
    dl->AddLine(ImVec2(at.x, y), ImVec2(at.x + w, y), LINE2);

    // Key facts: "a vs b".
    static const char *const PLAYER[] = {"age", "nation", "value", "contract.wage", "contract.end_date",
                                         "current_reputation", nullptr};
    static const char *const TEAM[] = {"nation", "division", "reputation", nullptr};
    static const char *const STAFF[] = {"age", "nation", "club", "contract.wage", "contract.end_date",
                                        "current_reputation", nullptr};
    const char *const *list = players ? PLAYER : people ? STAFF : TEAM;
    std::vector<const char *> keys;
    for (int i = 0; list[i]; i++) {
        const char *key = list[i];
        if (!all_index_.count(key))
            key = std::strcmp(key, "contract.wage") == 0 ? "wage" : std::strcmp(key, "contract.end_date") == 0 ? "contract_end" : nullptr;
        if (key && all_index_.count(key))
            keys.push_back(key);
    }
    keys.push_back(nullptr);
    float fw = (w - 40.0f) / 6.0f;
    int n = 0;
    for (int i = 0; keys[i]; i++) {
        float fx = at.x + 20.0f + (float)n * fw;
        std::string label = column_label(keys[i]);
        put(fonts.small, ImVec2(fx, y + 10.0f), FAINT, label.c_str());
        std::string a = value_text(keys[i], compare_[0]), b = value_text(keys[i], compare_[1]);
        if (std::strcmp(keys[i], "contract_end") == 0 || std::strcmp(keys[i], "contract.end_date") == 0) {
            a = a.size() >= 4 ? a.substr(a.size() - 4) : a; // the year
            b = b.size() >= 4 ? b.substr(b.size() - 4) : b;
        }
        float tx = fx;
        put(fonts.medium, ImVec2(tx, y + 27.0f), INK, a.c_str());
        tx += measure(fonts.medium, a.c_str()).x + 6.0f;
        put(fonts.body, ImVec2(tx, y + 27.0f), FAINT, "vs");
        tx += measure(fonts.body, "vs").x + 6.0f;
        put(fonts.medium, ImVec2(tx, y + 27.0f), INK, b.c_str());
        n++;
    }
    y += 52.0f;
    dl->AddLine(ImVec2(at.x, y), ImVec2(at.x + w, y), LINE2);
    ImGui::SetCursorScreenPos(ImVec2(at.x, y + 1.0f));
    if (players && compare_tab_ == 0)
        draw_compare_groups();
    else
        draw_compare_values();
}

// One row of the compare view: the label, the first value with its bar, the difference and the second.
static void compare_row(const char *label, const char *a, const char *b, double na, double nb, bool numbers,
                        bool attribute, bool lower_better, float x, float y, float w) {
    ImDrawList *dl = ImGui::GetWindowDrawList();
    bool same = std::strcmp(a, b) == 0;
    float label_w = 130.0f, diff_w = 46.0f, gap = 10.0f, side = (w - label_w - diff_w - gap * 3.0f) * 0.5f;
    put(fonts.body, ImVec2(x, y + 4.0f), same ? FAINT : INK2, label);
    float ax = x + label_w + gap, dx = ax + side + gap, bx = dx + diff_w + gap;
    bool left_wins = numbers && !same && (lower_better ? na < nb : na > nb);
    bool right_wins = numbers && !same && !left_wins;
    ImFont *vf = same ? fonts.body : fonts.chip;
    ImU32 vc = same ? FAINT : INK;
    if (attribute) {
        // Each side: the number, then its bar. The left bar grows from the Diff column outwards, as the mockup's
        // row-reverse does; the right bar grows from its number.
        const ImU32 grey = IM_COL32(0xc8, 0xcc, 0xd4, 255);
        float track = side - 20.0f - 8.0f;
        float by = y + fsize(fonts.body) * 0.5f;
        ImVec2 m = measure(vf, a);
        put(vf, ImVec2(ax + 10.0f - m.x * 0.5f, y + 4.0f), vc, a);
        float lx = ax + 28.0f;
        dl->AddRectFilled(ImVec2(lx, by), ImVec2(lx + track, by + 5.0f), SEG_BG, 3.0f);
        float fa = (float)std::min(1.0, std::max(0.0, na / 20.0)) * track;
        dl->AddRectFilled(ImVec2(lx + track - fa, by), ImVec2(lx + track, by + 5.0f), left_wins ? ACC : grey, 3.0f);
        m = measure(vf, b);
        put(vf, ImVec2(bx + 10.0f - m.x * 0.5f, y + 4.0f), vc, b);
        float rx = bx + 28.0f;
        dl->AddRectFilled(ImVec2(rx, by), ImVec2(rx + track, by + 5.0f), SEG_BG, 3.0f);
        float fb = (float)std::min(1.0, std::max(0.0, nb / 20.0)) * track;
        dl->AddRectFilled(ImVec2(rx, by), ImVec2(rx + fb, by + 5.0f), right_wins ? ACC : grey, 3.0f);
    } else {
        ImGui::SetCursorScreenPos(ImVec2(ax, y + 4.0f));
        clipped(vf, vc, a, ax + side, true);
        ImGui::SetCursorScreenPos(ImVec2(bx, y + 4.0f));
        clipped(vf, vc, b, bx + side);
    }
    // The difference, first less second.
    char d[32] = "";
    if (numbers && !same) {
        double diff = na - nb;
        if (std::fabs(diff) >= 1000.0)
            std::snprintf(d, sizeof d, "%s%s", diff > 0 ? "+" : "\xE2\x88\x92", thousands((long)std::fabs(diff)).c_str());
        else
            std::snprintf(d, sizeof d, "%s%g", diff > 0 ? "+" : "\xE2\x88\x92", std::fabs(diff));
    } else if (same)
        std::snprintf(d, sizeof d, "=");
    if (d[0]) {
        ImVec2 m = measure(fonts.chip, d);
        float chip_w = std::max(diff_w, m.x + 8.0f), cx = dx + (diff_w - chip_w) * 0.5f;
        if (numbers && !same) {
            bool plus = na - nb > 0;
            dl->AddRectFilled(ImVec2(cx, y + 3.0f), ImVec2(cx + chip_w, y + 20.0f),
                              plus ? IM_COL32(0xee, 0xf2, 0xfd, 255) : IM_COL32(0xfd, 0xf1, 0xe6, 255), 4.0f);
            put(fonts.chip, ImVec2(cx + (chip_w - m.x) * 0.5f, y + 4.0f),
                plus ? IM_COL32(0x2a, 0x4f, 0xc9, 255) : IM_COL32(0xb4, 0x54, 0x0a, 255), d);
        } else {
            put(fonts.chip, ImVec2(cx + (chip_w - m.x) * 0.5f, y + 4.0f), FAINT, d);
        }
    }
}

void ScoutApp::draw_compare_groups() {
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(20, 4));
    ImGui::BeginChild("##compare groups", ImVec2(0, 0), ImGuiChildFlags_AlwaysUseWindowPadding);
    ImGui::PopStyleVar();
    float w = ImGui::GetContentRegionAvail().x, half = (w - 32.0f) * 0.5f;
    ImVec2 top = ImGui::GetCursorScreenPos();
    std::string an = row_label(compare_[0]), bn = row_label(compare_[1]);
    auto last_word = [](const std::string &s) {
        size_t sp = s.find_last_of(' ');
        return sp == std::string::npos ? s : s.substr(sp + 1);
    };
    std::string a_short = last_word(an), b_short = last_word(bn);
    if (a_short == b_short) {
        a_short = an;
        b_short = bn;
    }
    float col_y[2] = {top.y, top.y};
    // Technical and Mental on the left, Physical and Hidden on the right.
    for (int g = 0; g < ATTR_GROUP_COUNT; g++) {
        int side = g < 2 ? 0 : 1;
        float x = top.x + (float)side * (half + 32.0f), y = col_y[side];
        std::vector<const char *> rows;
        for (int i = 0; ATTR_GROUPS[g].fields[i]; i++) {
            const char *f = ATTR_GROUPS[g].fields[i];
            if (!all_index_.count(f))
                continue;
            if (compare_only_different_ && value_text(f, compare_[0]) == value_text(f, compare_[1]))
                continue;
            rows.push_back(f);
        }
        if (rows.empty())
            continue;
        // The heading of the group: GROUP, the two names and Diff over their columns.
        y += 12.0f;
        std::string title = ATTR_GROUPS[g].title;
        for (char &c : title)
            c = (char)(c >= 'a' && c <= 'z' ? c - 32 : c);
        float hx = x;
        if (ATTR_GROUPS[g].hidden) {
            put(fonts.label, ImVec2(hx, y), MUTE, ICON_EYE_OFF);
            hx += measure(fonts.label, ICON_EYE_OFF).x + 4.0f;
        }
        put(fonts.label, ImVec2(hx, y), MUTE, title.c_str());
        float label_w = 130.0f, diff_w = 46.0f, gap = 10.0f, sidew = (half - label_w - diff_w - gap * 3.0f) * 0.5f;
        float ax = x + label_w + gap, dx = ax + sidew + gap, bx = dx + diff_w + gap;
        put(fonts.label, ImVec2(ax + sidew - measure(fonts.label, a_short.c_str()).x, y), MUTE, a_short.c_str());
        put(fonts.label, ImVec2(dx + (diff_w - measure(fonts.label, "Diff").x) * 0.5f, y), MUTE, "Diff");
        put(fonts.label, ImVec2(bx, y), MUTE, b_short.c_str());
        y += 20.0f;
        for (const char *f : rows) {
            std::string a, b, label = column_label(f);
            double na = 0, nb = 0;
            bool numa = false, numb = false;
            value_of(f, compare_[0], a, na, numa);
            value_of(f, compare_[1], b, nb, numb);
            compare_row(label.c_str(), a.c_str(), b.c_str(), na, nb, numa && numb, true, lower_is_better(f), x, y,
                        half);
            ImGui::SetCursorScreenPos(ImVec2(x, y));
            ImGui::PushID(f);
            ImGui::Dummy(ImVec2(130.0f, 23.0f));
            ImGui::PopID();
            tip(column_tip(f));
            y += 23.0f;
        }
        col_y[side] = y;
    }
    ImGui::SetCursorScreenPos(ImVec2(top.x, std::max(col_y[0], col_y[1]) + 12.0f));
    ImGui::Dummy(ImVec2(0, 0));
    ImGui::EndChild();
}

void ScoutApp::draw_compare_values() {
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(20, 8));
    ImGui::BeginChild("##compare values", ImVec2(0, 0), ImGuiChildFlags_AlwaysUseWindowPadding);
    ImGui::PopStyleVar();
    float w = std::min(ImGui::GetContentRegionAvail().x, 900.0f);
    std::vector<int> list;
    for (int c = 0; c < all_count_; c++) {
        const char *name = all_cols_[c].name;
        if (hide_column(name) || all_cols_[c].special == COLUMN_ROW)
            continue;
        if (compare_only_different_ && value_text(name, compare_[0]) == value_text(name, compare_[1]))
            continue;
        list.push_back(c);
    }
    ImGuiListClipper clip;
    clip.Begin((int)list.size(), 23.0f);
    while (clip.Step())
        for (int i = clip.DisplayStart; i < clip.DisplayEnd; i++) {
            const char *name = all_cols_[list[i]].name;
            ImVec2 p = ImGui::GetCursorScreenPos();
            std::string a, b, label = column_label(name);
            double na = 0, nb = 0;
            bool numa = false, numb = false;
            value_of(name, compare_[0], a, na, numa);
            value_of(name, compare_[1], b, nb, numb);
            bool money = is_money(name);
            std::string as = money && numa ? money_text(na) : date_text(a);
            std::string bs = money && numb ? money_text(nb) : date_text(b);
            compare_row(label.c_str(), as.c_str(), bs.c_str(), na, nb, numa && numb, false, lower_is_better(name),
                        p.x, p.y, w);
            ImGui::SetCursorScreenPos(p);
            ImGui::PushID(list[i]);
            ImGui::Dummy(ImVec2(130.0f, 23.0f));
            ImGui::PopID();
            const char *meaning = column_tip(name);
            std::string t = meaning ? std::string(meaning) + "\n" + name : std::string(name);
            tip(t.c_str());
        }
    ImGui::EndChild();
}

// The questions in a box: replace a saved search, delete one, replace a CSV file, save the search.

void ScoutApp::draw_modals() {
    draw_write_modal();
    draw_leave_modal();
    if (opened_ && !opened_->d.is_save) {
        draw_dbcheck_modal();
        draw_create_modal();
        draw_delete_modal();
        draw_names_modal();
    }
    if (ask_save_) {
        ImGui::OpenPopup("Save search##modal");
        ask_save_ = false;
    }
    if (confirm_replace_) {
        ImGui::OpenPopup("Replace the saved search?##modal");
        confirm_replace_ = false;
    }
    if (!confirm_delete_.empty() && !ImGui::IsPopupOpen("Delete the saved search?##modal"))
        ImGui::OpenPopup("Delete the saved search?##modal");
    if (confirm_csv_) {
        ImGui::OpenPopup("Replace the file?##modal");
        confirm_csv_ = false;
    }
    if (begin_modal("Save search##modal")) {
        if (ImGui::IsWindowAppearing())
            ImGui::SetKeyboardFocusHere();
        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(9, 6));
        ImGui::SetNextItemWidth(320);
        bool enter = ImGui::InputTextWithHint("##save name", "Name", save_name_, sizeof save_name_,
                                              ImGuiInputTextFlags_EnterReturnsTrue);
        ImGui::PopStyleVar();
        int a = modal_buttons("Save", "Cancel");
        if (a == 1 || enter) {
            ImGui::CloseCurrentPopup();
            save_search(false);
        } else if (a == 2) {
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }
    if (begin_modal("Replace the saved search?##modal")) {
        std::string q = "\"" + trim(save_name_) + "\" is there already.";
        text(fonts.body, INK2, q.c_str());
        int a = modal_buttons("Replace", "Cancel");
        if (a == 1) {
            ImGui::CloseCurrentPopup();
            save_search(true);
        } else if (a == 2) {
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }
    if (begin_modal("Delete the saved search?##modal")) {
        std::string q = "\"" + confirm_delete_ + "\" goes from the list.";
        text(fonts.body, INK2, q.c_str());
        int a = modal_buttons("Delete", "Cancel");
        if (a == 1) {
            ImGui::CloseCurrentPopup();
            std::string name = confirm_delete_;
            confirm_delete_.clear();
            delete_saved(name);
            if (active_saved_ == name)
                active_saved_.clear();
        } else if (a == 2) {
            ImGui::CloseCurrentPopup();
            confirm_delete_.clear();
        }
        ImGui::EndPopup();
    }
    if (begin_modal("Replace the file?##modal")) {
        std::string q = base_name(csv_path_) + " is there already.";
        text(fonts.body, INK2, q.c_str());
        int a = modal_buttons("Replace", "Cancel");
        if (a == 1) {
            ImGui::CloseCurrentPopup();
            if (csv_is_list_)
                export_list(csv_path_, true);
            else if (csv_is_compare_)
                export_compare_csv(csv_path_, true);
            else
                export_csv(csv_path_, true);
        } else if (a == 2) {
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }
}
