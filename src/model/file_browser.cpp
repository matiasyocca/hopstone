/*
 * SPDX-FileCopyrightText: 2026 Hopstone contributors
 *
 * SPDX-License-Identifier: GPL-3.0-only
 */

#include "file_browser.h"

#include "text.h"

#include <algorithm>
#include <cctype>
#include <filesystem>

namespace model {
namespace {

std::string parent_of(const std::string& path) {
    const auto slash = path.find_last_of('/');
    return slash == std::string::npos || slash == 0 ? "/" : path.substr(0, slash);
}

std::string normalize(const std::string& path) {
    auto result = std::filesystem::path(path).lexically_normal().string();
    while (result.size() > 1 && result.back() == '/') {
        result.pop_back();
    }
    return result.empty() || result.front() != '/' ? "/" : result;
}

bool name_less(const std::string& left, const std::string& right) {
    const auto lower = [](char c) { return std::tolower(static_cast<unsigned char>(c)); };
    const bool less = std::lexicographical_compare(
        left.begin(), left.end(), right.begin(), right.end(), [&](char a, char b) {
            return lower(a) < lower(b);
        });
    const bool greater = std::lexicographical_compare(
        right.begin(), right.end(), left.begin(), left.end(), [&](char a, char b) {
            return lower(a) < lower(b);
        });
    return less || (!greater && left < right);
}

} // namespace

FileBrowser::FileBrowser(Show show) : show_(show) {
}

void FileBrowser::start(const std::string& path) {
    auto candidate = normalize(path);
    while (!open(candidate) && candidate != "/") {
        candidate = parent_of(candidate);
    }
    start_path_ = path_;
}

bool FileBrowser::open(const std::string& path) {
    const auto target = normalize(path);
    std::vector<FileEntry> entries;
    if (!read(target, entries)) {
        return false;
    }
    path_ = target;
    entries_ = std::move(entries);
    // Start on the first real entry, so that Enter does not go straight back up.
    cursor_ = entries_.size() > 1 && entries_.front().parent ? 1 : 0;
    return true;
}

bool FileBrowser::open_selected() {
    const auto* entry = selected();
    if (!entry || !entry->directory) {
        return false;
    }
    return entry->parent ? go_up() : open(path_of(*entry));
}

bool FileBrowser::go_up() {
    if (path_ == "/") {
        return false;
    }
    const auto child = text::file_name(path_);
    if (!open(parent_of(path_))) {
        return false;
    }
    focus(child);
    return true;
}

void FileBrowser::reload() {
    const auto* entry = selected();
    const std::string name = entry && !entry->parent ? entry->name : std::string{};
    const auto cursor = cursor_;
    auto candidate = path_;
    while (!open(candidate) && candidate != "/") {
        candidate = parent_of(candidate);
    }
    cursor_ = entries_.empty() ? 0 : std::min(cursor, entries_.size() - 1);
    focus(name);
}

void FileBrowser::toggle_hidden() {
    hidden_ = !hidden_;
    reload();
}

void FileBrowser::move(int delta) {
    if (entries_.empty()) {
        return;
    }
    const auto last = static_cast<long long>(entries_.size()) - 1;
    cursor_ = static_cast<std::size_t>(std::clamp(static_cast<long long>(cursor_) + delta, 0LL, last));
}

void FileBrowser::move_to_start() {
    cursor_ = 0;
}

void FileBrowser::move_to_end() {
    cursor_ = entries_.empty() ? 0 : entries_.size() - 1;
}

bool FileBrowser::at_exit() const {
    return path_ == start_path_ || path_ == "/";
}

bool FileBrowser::hidden_shown() const {
    return hidden_;
}

std::size_t FileBrowser::cursor() const {
    return cursor_;
}

const std::string& FileBrowser::path() const {
    return path_;
}

const std::vector<FileEntry>& FileBrowser::entries() const {
    return entries_;
}

const FileEntry* FileBrowser::selected() const {
    return cursor_ < entries_.size() ? &entries_[cursor_] : nullptr;
}

std::string FileBrowser::path_of(const FileEntry& entry) const {
    if (entry.parent) {
        return parent_of(path_);
    }
    return path_ == "/" ? "/" + entry.name : path_ + "/" + entry.name;
}

bool FileBrowser::read(const std::string& path, std::vector<FileEntry>& entries) const {
    std::error_code error;
    std::filesystem::directory_iterator iterator(path, error);
    if (error) {
        return false;
    }

    for (const std::filesystem::directory_iterator end; iterator != end; iterator.increment(error)) {
        if (error) {
            break;
        }
        FileEntry entry;
        entry.name = iterator->path().filename().string();
        if (!hidden_ && !entry.name.empty() && entry.name.front() == '.') {
            continue;
        }
        std::error_code entry_error;
        entry.directory = iterator->is_directory(entry_error);
        if (!entry.directory) {
            if (show_ == Show::FoldersOnly || !iterator->is_regular_file(entry_error)) {
                continue;
            }
            const auto size = iterator->file_size(entry_error);
            entry.size = entry_error ? 0 : size;
        }
        entries.push_back(std::move(entry));
    }

    std::sort(entries.begin(), entries.end(), [](const FileEntry& left, const FileEntry& right) {
        return left.directory != right.directory ? left.directory : name_less(left.name, right.name);
    });
    if (path != "/") {
        FileEntry parent;
        parent.name = "..";
        parent.directory = true;
        parent.parent = true;
        entries.insert(entries.begin(), std::move(parent));
    }
    return true;
}

void FileBrowser::focus(const std::string& name) {
    if (name.empty()) {
        return;
    }
    const auto found = std::find_if(entries_.begin(), entries_.end(), [&](const FileEntry& entry) {
        return !entry.parent && entry.name == name;
    });
    if (found != entries_.end()) {
        cursor_ = static_cast<std::size_t>(found - entries_.begin());
    }
}

} // namespace model
