// A file dialog drawn with Dear ImGui. See file_dialog.h.
// Copyright (C) 2026 Bosman Editor authors. GPL v3 or later (LICENSE).
#include "file_dialog.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "imgui.h"

extern "C" {
#include "files.h"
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
    // A file: start in its folder, with the file chosen.
    if (path_kind(folder.c_str()) == PATH_FILE) {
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
    for (int i = 0; i < n; i++) {
        std::string name = e[i].name;
        if (!marker_.empty() && !e[i].is_folder && ends_with_nocase(name, marker_) && name.size() == marker_.size())
            marker_here_ = true;
        entries_.push_back({name, e[i].is_folder != 0});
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
    if (!ImGui::BeginPopupModal("##file dialog", &keep, ImGuiWindowFlags_NoTitleBar)) {
        open_ = close_ = false;
        return;
    }
    if (close_) {
        open_ = close_ = false;
        ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
        return;
    }
    ImGui::TextUnformatted(title_.c_str());
    ImGui::Separator();

    // The folder: Up, Home, the drives on Windows, and a path to type.
    if (ImGui::Button("Up")) {
        std::string up = parent_of(folder_);
        if (!up.empty())
            go(up);
    }
    ImGui::SetItemTooltip("Go to the folder above this one.");
    ImGui::SameLine();
    if (ImGui::Button("Home")) {
        char *home = home_folder();
        if (home)
            go(home);
        std::free(home);
    }
    ImGui::SetItemTooltip("Go to your home folder.");
    for (const std::string &drive : drives_) {
        ImGui::SameLine();
        if (ImGui::Button(drive.c_str()))
            go(drive);
    }
    ImGui::SameLine();
    ImGui::SetNextItemWidth(-1);
    if (ImGui::InputText("##path", path_, sizeof path_, ImGuiInputTextFlags_EnterReturnsTrue)) {
        int kind = path_kind(path_);
        if (kind == PATH_FOLDER) {
            go(path_);
        } else if (kind == PATH_FILE && mode_ != CHOOSE_FOLDER) {
            choose(path_);
            ImGui::EndPopup();
            return;
        } else if (kind == PATH_FILE) {
            error_ = std::string(path_) + " is a file. Type a folder.";
        } else {
            error_ = std::string("There is no folder ") + path_ + ".";
        }
    }
    ImGui::SetItemTooltip("Type a folder and press Enter to go to it.");

    float bottom = ImGui::GetFrameHeightWithSpacing() * (mode_ == SAVE_FILE ? 3.2f : 2.2f);
    ImGui::BeginChild("##entries", ImVec2(0, -bottom), ImGuiChildFlags_Borders);
    if (!error_.empty())
        ImGui::TextColored(ImVec4(1.0f, 0.55f, 0.45f, 1.0f), "%s", error_.c_str());
    std::string enter;
    for (const Entry &e : entries_) {
        bool listed = e.folder || mode_ == CHOOSE_FOLDER || extension_.empty() || ends_with_nocase(e.name, extension_);
        if (!listed)
            continue;
        std::string label = (e.folder ? "[folder]  " : "          ") + e.name;
        if (!e.folder && mode_ == CHOOSE_FOLDER) {
            ImGui::TextDisabled("%s", label.c_str());
            continue;
        }
        bool sel = !e.folder && e.name == selected_;
        if (ImGui::Selectable(label.c_str(), sel, ImGuiSelectableFlags_AllowDoubleClick)) {
            if (e.folder) {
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
    ImGui::EndChild();
    if (!enter.empty())
        go(join(folder_, enter));

    // What the folder holds, and the buttons.
    if (mode_ == CHOOSE_FOLDER && !marker_.empty()) {
        if (marker_here_)
            ImGui::TextColored(ImVec4(0.5f, 0.9f, 0.55f, 1.0f), "This folder holds %s.", marker_.c_str());
        else
            ImGui::TextDisabled("This folder has no %s. Double-click a folder to go into it.", marker_.c_str());
    } else if (mode_ == OPEN_FILE) {
        ImGui::TextDisabled("Click a file, then Open. A double-click opens it at once.");
    }
    if (mode_ == SAVE_FILE) {
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted("File name");
        ImGui::SameLine();
        ImGui::SetNextItemWidth(-1);
        ImGui::InputText("##name", name_, sizeof name_);
    }
    const char *ok = mode_ == CHOOSE_FOLDER ? "Use this folder" : mode_ == OPEN_FILE ? "Open" : "Save";
    bool can = mode_ == CHOOSE_FOLDER || (mode_ == OPEN_FILE ? !selected_.empty() : name_[0] != 0);
    ImGui::BeginDisabled(!can);
    if (ImGui::Button(ok, ImVec2(150, 0))) {
        std::string path = mode_ == CHOOSE_FOLDER ? folder_ : join(folder_, mode_ == OPEN_FILE ? selected_ : name_);
        ImGui::EndDisabled();
        choose(path);
        ImGui::EndPopup();
        return;
    }
    ImGui::EndDisabled();
    ImGui::SameLine();
    if (ImGui::Button("Cancel", ImVec2(110, 0)) || ImGui::IsKeyPressed(ImGuiKey_Escape) || !keep) {
        open_ = false;
        ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
}
