/*
 * SPDX-FileCopyrightText: 2026 Hopstone contributors
 *
 * SPDX-License-Identifier: GPL-3.0-only
 */

#include "line_framer.h"

#include <utility>

namespace engine {

LineFramer::LineFramer(std::size_t limit) : limit_(limit) {
}

std::vector<std::string> LineFramer::feed(std::string_view bytes) {
    std::vector<std::string> lines;
    while (!bytes.empty()) {
        const auto newline = bytes.find('\n');
        const auto part = bytes.substr(0, newline);

        if (!discarding_ && buffer_.size() + part.size() > limit_) {
            discarding_ = true;
            ++dropped_;
            std::string{}.swap(buffer_);
        }
        if (!discarding_) {
            buffer_.append(part);
        }
        if (newline == std::string_view::npos) {
            break;
        }

        if (!discarding_) {
            if (!buffer_.empty() && buffer_.back() == '\r') {
                buffer_.pop_back();
            }
            if (!buffer_.empty()) {
                lines.push_back(std::exchange(buffer_, {}));
            }
        }
        discarding_ = false;
        bytes.remove_prefix(newline + 1);
    }
    return lines;
}

void LineFramer::reset() {
    buffer_.clear();
    dropped_ = 0;
    discarding_ = false;
}

std::size_t LineFramer::take_dropped() {
    return std::exchange(dropped_, 0);
}

} // namespace engine
