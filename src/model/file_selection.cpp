/*
 * SPDX-FileCopyrightText: 2026 Hopstone contributors
 *
 * SPDX-License-Identifier: GPL-3.0-only
 */

#include "file_selection.h"

#include <filesystem>
#include <limits>

namespace model {

void FileSelection::add(const std::string& path, uint64_t size) {
    files_[path] = size;
}

void FileSelection::remove(const std::string& path) {
    files_.erase(path);
}

void FileSelection::toggle(const std::string& path, uint64_t size) {
    if (files_.erase(path) == 0) {
        files_.emplace(path, size);
    }
}

void FileSelection::clear() {
    files_.clear();
}

std::size_t FileSelection::refresh() {
    std::size_t dropped = 0;
    for (auto file = files_.begin(); file != files_.end();) {
        std::error_code status_error;
        std::error_code size_error;
        const bool regular = std::filesystem::is_regular_file(file->first, status_error);
        const auto size = regular ? std::filesystem::file_size(file->first, size_error) : 0;
        if (!regular || size_error) {
            file = files_.erase(file);
            ++dropped;
            continue;
        }
        file->second = size;
        ++file;
    }
    return dropped;
}

bool FileSelection::contains(const std::string& path) const {
    return files_.count(path) != 0;
}

bool FileSelection::empty() const {
    return files_.empty();
}

std::size_t FileSelection::count() const {
    return files_.size();
}

uint64_t FileSelection::bytes() const {
    uint64_t total = 0;
    for (const auto& file : files_) {
        total = file.second > std::numeric_limits<uint64_t>::max() - total
                    ? std::numeric_limits<uint64_t>::max()
                    : total + file.second;
    }
    return total;
}

std::vector<std::string> FileSelection::paths() const {
    std::vector<std::string> result;
    result.reserve(files_.size());
    for (const auto& file : files_) {
        result.push_back(file.first);
    }
    return result;
}

} // namespace model
