/*
 * SPDX-FileCopyrightText: 2026 Hopstone contributors
 *
 * SPDX-License-Identifier: GPL-3.0-only
 */

#pragma once

#include <cstddef>
#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace model {

// The files chosen for sending, kept while the user moves between folders.
class FileSelection {
public:
    void add(const std::string& path, uint64_t size);
    void remove(const std::string& path);
    void toggle(const std::string& path, uint64_t size);
    void clear();

    // Reads the sizes again and drops files that are gone. Returns how many were dropped.
    std::size_t refresh();

    bool contains(const std::string& path) const;
    bool empty() const;
    std::size_t count() const;
    uint64_t bytes() const;
    std::vector<std::string> paths() const;

private:
    std::map<std::string, uint64_t> files_;
};

} // namespace model
