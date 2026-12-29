/*
 * SPDX-FileCopyrightText: 2026 Hopstone contributors
 *
 * SPDX-License-Identifier: GPL-3.0-only
 */

#pragma once

#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

namespace engine {

// Splits a byte stream into lines. A line longer than the limit is dropped
// whole and counted, so a broken engine cannot exhaust the device's memory.
class LineFramer {
public:
    static constexpr std::size_t kDefaultLimit = 4U * 1024U * 1024U;

    explicit LineFramer(std::size_t limit = kDefaultLimit);

    std::vector<std::string> feed(std::string_view bytes);
    void reset();

    // Number of dropped lines since the last call.
    std::size_t take_dropped();

private:
    std::size_t limit_;
    std::string buffer_;
    std::size_t dropped_{0};
    bool discarding_{false};
};

} // namespace engine
