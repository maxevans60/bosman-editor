// A file dialog drawn with Dear ImGui: it chooses a folder, a file to open, or a name for a file to write.
// Copyright (C) 2026 Bosman Editor authors. GPL v3 or later (LICENSE).
#pragma once

#include <functional>
#include <string>
#include <vector>

class FileDialog {
  public:
    enum Mode { CHOOSE_FOLDER, OPEN_FILE, SAVE_FILE };

    // Opens the dialog. extension: the files it lists in OPEN_FILE and SAVE_FILE mode, such as ".sav" ("" lists
    // all). marker: in CHOOSE_FOLDER mode, a file name that the right folder holds (schema.json, index.dat).
    void show(Mode mode, const std::string &title, const std::string &start, const std::string &extension,
              const std::string &marker, std::function<void(const std::string &)> chosen,
              const std::string &file_name = "");
    // Draws the dialog while it is open. Call once a frame.
    void draw();
    bool is_open() const { return open_; }
    // Closes the dialog with no choice (the screenshot tour).
    void close() { close_ = true; }

    // For the screenshot tour: goes into a folder.
    void go(const std::string &folder);

  private:
    struct Entry {
        std::string name;
        bool folder;
    };
    void read_folder();
    void choose(const std::string &path);

    bool open_ = false, popup_ = false, close_ = false;
    Mode mode_ = OPEN_FILE;
    std::string title_, folder_, extension_, marker_, error_, selected_;
    std::vector<Entry> entries_;
    std::vector<std::string> drives_;
    bool marker_here_ = false;
    char path_[2048] = "";
    char name_[512] = "";
    std::function<void(const std::string &)> chosen_;
};
