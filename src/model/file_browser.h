/*
 * SPDX-FileCopyrightText: 2026 Hopstone contributors
 *
 * SPDX-License-Identifier: GPL-3.0-only
 */

#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace model {

struct FileEntry {
    std::string name;
    bool directory{false};
    bool parent{false};
    uint64_t size{0};
};

class FileBrowser {
public:
    enum class Show {
        FilesAndFolders,
        FoldersOnly,
    };

    explicit FileBrowser(Show show);

    // Opens path as the starting folder. Falls back to the nearest folder that can be read.
    void start(const std::string& path);
    bool open(const std::string& path);
    bool open_selected();
    bool go_up();
    void reload();
    void toggle_hidden();
    void move(int delta);
    void move_to_start();
    void move_to_end();

    // True where Esc should leave the browser instead of going up.
    bool at_exit() const;
    bool hidden_shown() const;
    std::size_t cursor() const;
    const std::string& path() const;
    const std::vector<FileEntry>& entries() const;
    const FileEntry* selected() const;
    std::string path_of(const FileEntry& entry) const;

private:
    bool read(const std::string& path, std::vector<FileEntry>& entries) const;
    void focus(const std::string& name);

    Show show_;
    bool hidden_{false};
    std::string start_path_;
    std::string path_{"/"};
    std::vector<FileEntry> entries_;
    std::size_t cursor_{0};
};

} // namespace model
