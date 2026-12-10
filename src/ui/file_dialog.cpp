// A file dialog drawn with Dear ImGui. See file_dialog.h.
// Copyright (C) 2026 Bosman Editor authors. GPL v3 or later (LICENSE).
#include "file_dialog.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "imgui.h"
#include "theme.h"

extern "C" {
#include "files.h"
#include "schema.h"
#include "squash.h"
}

static bool is_separator(char c) { return c == '/' || c == '\\'; }

// The folder above path, or "" when path is a root ("/", "C:\").
static std::string parent_of(const std::string &path) {
    std::string p = path;
    while (p.size() > 1 && is_separator(p.back()) && !(p.size() == 3 && p[1] == ':'))
        p.pop_back();
    if (p == "/" || (p.size() <= 3 && p.size() >= 2 && p[1] == ':'))
        return "";
    // A share, \\server\share, has no folder above it that the dialog can list.
    if (p.size() > 2 && is_separator(p[0]) && is_separator(p[1])) {
        size_t a = p.find_first_of("/\\", 2);
        size_t b = a == std::string::npos ? a : p.find_first_of("/\\", a + 1);
        if (b == std::string::npos)
            return "";
    }
    size_t cut = p.find_last_of("/\\");
    if (cut == std::string::npos)
        return "";
    if (cut == 0)
        return "/";
    if (cut == 2 && p[1] == ':')
        return p.substr(0, 3);
    return p.substr(0, cut);
}

static bool ends_with_nocase(const std::string &s, const std::string &end) {
    if (s.size() < end.size())
        return false;
    for (size_t i = 0; i < end.size(); i++) {
        char a = s[s.size() - end.size() + i], b = end[i];
        if (a >= 'A' && a <= 'Z')
            a = (char)(a + 32);
        if (b >= 'A' && b <= 'Z')
            b = (char)(b + 32);
        if (a != b)
            return false;
    }
    return true;
}

static std::string join(const std::string &folder, const std::string &name) {
    char *p = path_join(folder.c_str(), name.c_str());
    std::string out = p ? p : folder;
    std::free(p);
    return out;
}

void FileDialog::show(Mode mode, const std::string &title, const std::string &start, const std::string &extension,
                      const std::string &marker, std::function<void(const std::string &)> chosen,
                      const std::string &file_name) {
    mode_ = mode;
    title_ = title;
    extension_ = extension;
    marker_ = marker;
    chosen_ = std::move(chosen);
    selected_.clear();
    std::snprintf(name_, sizeof name_, "%s", file_name.c_str());
    std::string folder = start;
    // A file, or a game app (a folder that is chosen as it is): start in its folder, with it chosen.
    bool game_app = mode == CHOOSE_GAME && path_kind(folder.c_str()) == PATH_FOLDER && folder.size() > 4 &&
                    ends_with_nocase(folder.substr(0, folder.find_last_not_of("/\\") + 1), ".app");
    if (game_app) {
        folder = folder.substr(0, folder.find_last_not_of("/\\") + 1);
        selected_ = folder.substr(folder.find_last_of("/\\") + 1);
        folder = parent_of(folder);
    } else if (path_kind(folder.c_str()) == PATH_FILE) {
        if (mode == SAVE_FILE)
            std::snprintf(name_, sizeof name_, "%s", folder.substr(folder.find_last_of("/\\") + 1).c_str());
        else
            selected_ = folder.substr(folder.find_last_of("/\\") + 1);
        folder = parent_of(folder);
    }
    while (!folder.empty() && path_kind(folder.c_str()) != PATH_FOLDER)
        folder = parent_of(folder);
    if (folder.empty()) {
        char *home = home_folder();
#ifdef _WIN32
        folder = home ? home : "C:\\";
#else
        folder = home ? home : "/";
#endif
        std::free(home);
    }
    open_ = true;
    popup_ = close_ = false;
    std::string keep = selected_;
    go(folder);
    selected_ = keep;
}

void FileDialog::go(const std::string &folder) {
    folder_ = folder;
    selected_.clear();
    std::snprintf(path_, sizeof path_, "%s", folder.c_str());
    read_folder();
}

void FileDialog::read_folder() {
    entries_.clear();
    error_.clear();
    marker_here_ = false;
    drives_.clear();
#ifdef _WIN32
    folder_entry *d = nullptr;
    int dn = 0;
    if (list_drives(&d, &dn) == 0)
        for (int i = 0; i < dn; i++)
            drives_.push_back(d[i].name);
    folder_entries_free(d, dn);
#endif
    folder_entry *e = nullptr;
    int n = 0;
    char why[512];
    if (list_folder(folder_.c_str(), &e, &n, why, sizeof why)) {
        error_ = std::string("This folder cannot be read: ") + why + ".";
        return;
    }
    if (mode_ == CHOOSE_GAME)
        marker_here_ = schema_game_has(folder_.c_str()) != 0;
    for (int i = 0; i < n; i++) {
        std::string name = e[i].name;
        if (!marker_.empty() && !e[i].is_folder && ends_with_nocase(name, marker_) && name.size() == marker_.size())
            marker_here_ = true;
        bool game = false;
        if (mode_ == CHOOSE_GAME) {
            // Only cheap checks here: a folder can hold many files. Open says what is wrong with a game it cannot read.
            std::string path = join(folder_, name);
            if (e[i].is_folder)
                game = ends_with_nocase(name, ".app") && schema_game_has(path.c_str());
            else
                game = (ends_with_nocase(name, "schema.json") && name.size() == 11) ||
                       (ends_with_nocase(name, ".AppImage") && is_appimage(path.c_str()));
        }
        entries_.push_back({name, e[i].is_folder != 0, game});
    }
    folder_entries_free(e, n);
}

void FileDialog::choose(const std::string &path) {
    open_ = false;
    ImGui::CloseCurrentPopup();
    if (chosen_)
        chosen_(path);
}

void FileDialog::draw() {
    if (!open_)
        return;
    if (!popup_) {
        ImGui::OpenPopup("##file dialog");
        popup_ = true;
    }
    const ImGuiViewport *vp = ImGui::GetMainViewport();
    ImGui::SetNextWindowSize(ImVec2(vp->WorkSize.x * 0.7f, vp->WorkSize.y * 0.75f), ImGuiCond_Appearing);
    ImGui::SetNextWindowPos(ImVec2(vp->WorkPos.x + vp->WorkSize.x * 0.5f, vp->WorkPos.y + vp->WorkSize.y * 0.5f),
                            ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    bool keep = true;
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(18, 16));
    bool shown = ImGui::BeginPopupModal("##file dialog", &keep, ImGuiWindowFlags_NoTitleBar);
    ImGui::PopStyleVar();
    if (!shown) {
        open_ = close_ = false;
        return;
    }
    if (close_) {
        open_ = close_ = false;
        ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
        return;
    }
    theme::text(theme::fonts.count, theme::INK, title_.c_str());
    ImGui::Spacing();

    // The folder: Up, Home, the drives on Windows, and a path to type.
    if (theme::icon_button("##up", ICON_ARROW_UP)) {
        std::string up = parent_of(folder_);
        if (!up.empty())
            go(up);
    }
    theme::tip("Folder above");
    ImGui::SameLine(0, 6);
    if (theme::icon_button("##home", ICON_HOUSE)) {
        char *home = home_folder();
        if (home)
            go(home);
        std::free(home);
    }
    theme::tip("Home folder");
    for (const std::string &drive : drives_) {
        ImGui::SameLine(0, 6);
        if (theme::button(ICON_DRIVE, drive.c_str()))
            go(drive);
    }
    ImGui::SameLine(0, 8);
    ImGui::SetNextItemWidth(-1);
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(9, 6));
    ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 7.0f);
    bool typed = ImGui::InputText("##path", path_, sizeof path_, ImGuiInputTextFlags_EnterReturnsTrue);
    ImGui::PopStyleVar(2);
    if (typed) {
        int kind = path_kind(path_);
        if (kind == PATH_FOLDER) {
            go(path_);
        } else if (kind == PATH_FILE && mode_ != CHOOSE_FOLDER) { // CHOOSE_GAME: Open says when it is no game
            choose(path_);
            ImGui::EndPopup();
            return;
        } else if (kind == PATH_FILE) {
            error_ = std::string(path_) + " is a file. Type a folder.";
        } else {
            error_ = std::string("There is no folder ") + path_ + ".";
        }
    }
    theme::tip("Type a folder, then Enter");
    ImGui::Spacing();

    float bottom = mode_ == SAVE_FILE ? 92.0f : 56.0f;
    ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, 8.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(6, 6));
    ImGui::BeginChild("##entries", ImVec2(0, -bottom), ImGuiChildFlags_Borders | ImGuiChildFlags_AlwaysUseWindowPadding);
    ImGui::PopStyleVar(2);
    if (!error_.empty())
        theme::text(nullptr, theme::RED, error_.c_str());
    std::string enter;
    int listed_count = 0;
    for (const Entry &e : entries_) {
        bool listed = e.folder || mode_ == CHOOSE_FOLDER || mode_ == CHOOSE_GAME || extension_.empty() ||
                      ends_with_nocase(e.name, extension_);
        if (!listed)
            continue;
        listed_count++;
        std::string label = std::string(e.game ? ICON_CIRCLE_CHECK : e.folder ? ICON_FOLDER : ICON_FILE) + "   " + e.name;
        if (!e.folder && (mode_ == CHOOSE_FOLDER || (mode_ == CHOOSE_GAME && !e.game))) {
            theme::text(nullptr, theme::FAINT, label.c_str());
            continue;
        }
        bool sel = (!e.folder || e.game) && e.name == selected_;
        if (ImGui::Selectable(label.c_str(), sel, ImGuiSelectableFlags_AllowDoubleClick, ImVec2(0, 22))) {
            if (e.game) {
                selected_ = e.name;
                if (ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) {
                    ImGui::EndChild();
                    choose(join(folder_, e.name));
                    ImGui::EndPopup();
                    return;
                }
            } else if (e.folder) {
                if (ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left) || mode_ != CHOOSE_FOLDER)
                    enter = e.name;
            } else {
                selected_ = e.name;
                if (mode_ == SAVE_FILE)
                    std::snprintf(name_, sizeof name_, "%s", e.name.c_str());
                if (mode_ == OPEN_FILE && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) {
                    ImGui::EndChild();
                    choose(join(folder_, e.name));
                    ImGui::EndPopup();
                    return;
                }
            }
        }
    }
    if (listed_count == 0 && error_.empty()) {
        const char *none = "No folders or files here";
        ImVec2 m = ImGui::CalcTextSize(none), room = ImGui::GetContentRegionAvail();
        ImGui::SetCursorPos(ImVec2((room.x - m.x) * 0.5f, ImGui::GetCursorPosY() + room.y * 0.4f));
        theme::text(nullptr, theme::FAINT, none);
    }
    ImGui::EndChild();
    if (!enter.empty())
        go(join(folder_, enter));

    // The file name, what the folder holds, and the buttons.
    ImGui::Spacing();
    if (mode_ == SAVE_FILE) {
        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(9, 6));
        ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 7.0f);
        ImGui::SetNextItemWidth(-1);
        ImGui::InputTextWithHint("##name", "File name", name_, sizeof name_);
        ImGui::PopStyleVar(2);
        ImGui::Spacing();
    }
    ImGui::Dummy(ImVec2(0, 4));
    float y = ImGui::GetCursorPosY();
    if (mode_ == CHOOSE_FOLDER && !marker_.empty()) {
        ImGui::SetCursorPosY(y + 6.0f);
        std::string holds = (marker_here_ ? "Holds " : "No ") + marker_;
        theme::icon_text(marker_here_ ? ICON_CIRCLE_CHECK : ICON_ALERT, marker_here_ ? theme::GREEN : theme::FAINT,
                         theme::fonts.small, marker_here_ ? theme::GREEN : theme::MUTE, holds.c_str());
    }
    if (mode_ == CHOOSE_GAME) {
        ImGui::SetCursorPosY(y + 6.0f);
        bool any = marker_here_ || !selected_.empty();
        std::string holds = !selected_.empty() ? "Game: " + selected_
                            : marker_here_      ? std::string("This folder holds a game")
                                                : std::string("Choose the game app, its AppImage or its folder");
        theme::icon_text(any ? ICON_CIRCLE_CHECK : ICON_ALERT, any ? theme::GREEN : theme::FAINT, theme::fonts.small,
                         any ? theme::GREEN : theme::MUTE, holds.c_str());
    }
    const char *ok = mode_ == CHOOSE_FOLDER ? "Use this folder"
                     : mode_ == CHOOSE_GAME ? "Use this game"
                     : mode_ == OPEN_FILE   ? "Open"
                                            : "Save";
    bool can = mode_ == CHOOSE_FOLDER || (mode_ == CHOOSE_GAME && (marker_here_ || !selected_.empty())) ||
               (mode_ == OPEN_FILE ? !selected_.empty() : mode_ == SAVE_FILE && name_[0] != 0);
    float right = ImGui::GetWindowContentRegionMax().x;
    ImGui::SetCursorPos(ImVec2(right - 150.0f - 8.0f - 90.0f, y));
    bool cancel = theme::button(nullptr, "Cancel", true, false, 90.0f);
    ImGui::SameLine(0, 8);
    if (theme::button(nullptr, ok, can, true, 150.0f)) {
        std::string path = mode_ == CHOOSE_FOLDER                     ? folder_
                           : mode_ == CHOOSE_GAME && selected_.empty() ? folder_
                                                                         : join(folder_, mode_ == SAVE_FILE ? name_ : selected_);
        choose(path);
        ImGui::EndPopup();
        return;
    }
    if (cancel || ImGui::IsKeyPressed(ImGuiKey_Escape) || !keep) {
        open_ = false;
        ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
}
