/*
 * SPDX-FileCopyrightText: 2026 Hopstone contributors
 *
 * SPDX-License-Identifier: GPL-3.0-only
 */

#include "text.h"

#include <algorithm>
#include <array>
#include <cstdio>

namespace model::text {
namespace {

constexpr uint32_t kReplacement = 0xFFFD;
constexpr const char* kEllipsis = "\xE2\x80\xA6";

struct Decoded {
    uint32_t codepoint;
    std::size_t length;
    bool valid;
};

Decoded decode(std::string_view input, std::size_t position) {
    const auto byte = [&](std::size_t offset) -> uint32_t {
        return position + offset < input.size() ? static_cast<unsigned char>(input[position + offset]) : 0U;
    };
    const uint32_t lead = byte(0);
    if (lead < 0x80) {
        return {lead, 1, true};
    }

    std::size_t length = 0;
    uint32_t codepoint = 0;
    uint32_t minimum = 0;
    if (lead >= 0xC2 && lead <= 0xDF) {
        length = 2;
        codepoint = lead & 0x1FU;
        minimum = 0x80;
    }
    else if (lead >= 0xE0 && lead <= 0xEF) {
        length = 3;
        codepoint = lead & 0x0FU;
        minimum = 0x800;
    }
    else if (lead >= 0xF0 && lead <= 0xF4) {
        length = 4;
        codepoint = lead & 0x07U;
        minimum = 0x10000;
    }
    else {
        return {kReplacement, 1, false};
    }

    for (std::size_t offset = 1; offset < length; ++offset) {
        const uint32_t next = byte(offset);
        if ((next & 0xC0U) != 0x80U) {
            return {kReplacement, offset, false};
        }
        codepoint = (codepoint << 6U) | (next & 0x3FU);
    }
    if (codepoint < minimum || codepoint > 0x10FFFF || (codepoint >= 0xD800 && codepoint <= 0xDFFF)) {
        return {kReplacement, length, false};
    }
    return {codepoint, length, true};
}

void append(std::string& output, uint32_t codepoint) {
    if (codepoint < 0x80) {
        output += static_cast<char>(codepoint);
    }
    else if (codepoint < 0x800) {
        output += static_cast<char>(0xC0U | (codepoint >> 6U));
        output += static_cast<char>(0x80U | (codepoint & 0x3FU));
    }
    else if (codepoint < 0x10000) {
        output += static_cast<char>(0xE0U | (codepoint >> 12U));
        output += static_cast<char>(0x80U | ((codepoint >> 6U) & 0x3FU));
        output += static_cast<char>(0x80U | (codepoint & 0x3FU));
    }
    else {
        output += static_cast<char>(0xF0U | (codepoint >> 18U));
        output += static_cast<char>(0x80U | ((codepoint >> 12U) & 0x3FU));
        output += static_cast<char>(0x80U | ((codepoint >> 6U) & 0x3FU));
        output += static_cast<char>(0x80U | (codepoint & 0x3FU));
    }
}

bool in_range(uint32_t value, uint32_t first, uint32_t last) {
    return value >= first && value <= last;
}

bool is_space(uint32_t c) {
    return c == ' ' || c == '\t' || c == '\r' || c == '\n' || c == 0x0B || c == 0x0C || c == 0x85 ||
           c == 0xA0 || c == 0x1680 || in_range(c, 0x2000, 0x200A) || c == 0x2028 || c == 0x2029 ||
           c == 0x202F || c == 0x205F || c == 0x3000;
}

bool is_removed(uint32_t c) {
    return c < 0x20 || in_range(c, 0x7F, 0x9F) || c == 0xAD || c == 0x034F || c == 0x061C ||
           in_range(c, 0x115F, 0x1160) || in_range(c, 0x17B4, 0x17B5) || in_range(c, 0x180B, 0x180F) ||
           in_range(c, 0x200B, 0x200F) || in_range(c, 0x202A, 0x202E) || in_range(c, 0x2060, 0x206F) ||
           c == 0x3164 || in_range(c, 0xFE00, 0xFE0F) || c == 0xFEFF || c == 0xFFA0 ||
           in_range(c, 0xFFF0, 0xFFFB) ||
           // Private use: the icon font lives here, so a name could otherwise draw our icons.
           in_range(c, 0xE000, 0xF8FF) || in_range(c, 0xE0000, 0x10FFFF) || (c & 0xFFFEU) == 0xFFFEU;
}

bool is_combining(uint32_t c) {
    return in_range(c, 0x0300, 0x036F) || in_range(c, 0x0483, 0x0489) || in_range(c, 0x1AB0, 0x1AFF) ||
           in_range(c, 0x1DC0, 0x1DFF) || in_range(c, 0x20D0, 0x20FF) || in_range(c, 0xFE20, 0xFE2F);
}

struct Composition {
    char base;
    uint32_t mark;
    uint32_t composed;
};

// macOS and some phones store accents as separate marks, which LVGL cannot
// position. These cover Spanish, Portuguese, French, Italian and German.
constexpr std::array<Composition, 54> kCompositions = {{
    {'A', 0x300, 0xC0}, {'A', 0x301, 0xC1}, {'A', 0x302, 0xC2}, {'A', 0x303, 0xC3},  {'A', 0x308, 0xC4},
    {'A', 0x30A, 0xC5}, {'C', 0x327, 0xC7}, {'E', 0x300, 0xC8}, {'E', 0x301, 0xC9},  {'E', 0x302, 0xCA},
    {'E', 0x308, 0xCB}, {'I', 0x300, 0xCC}, {'I', 0x301, 0xCD}, {'I', 0x302, 0xCE},  {'I', 0x308, 0xCF},
    {'N', 0x303, 0xD1}, {'O', 0x300, 0xD2}, {'O', 0x301, 0xD3}, {'O', 0x302, 0xD4},  {'O', 0x303, 0xD5},
    {'O', 0x308, 0xD6}, {'U', 0x300, 0xD9}, {'U', 0x301, 0xDA}, {'U', 0x302, 0xDB},  {'U', 0x308, 0xDC},
    {'Y', 0x301, 0xDD}, {'a', 0x300, 0xE0}, {'a', 0x301, 0xE1}, {'a', 0x302, 0xE2},  {'a', 0x303, 0xE3},
    {'a', 0x308, 0xE4}, {'a', 0x30A, 0xE5}, {'c', 0x327, 0xE7}, {'e', 0x300, 0xE8},  {'e', 0x301, 0xE9},
    {'e', 0x302, 0xEA}, {'e', 0x308, 0xEB}, {'i', 0x300, 0xEC}, {'i', 0x301, 0xED},  {'i', 0x302, 0xEE},
    {'i', 0x308, 0xEF}, {'n', 0x303, 0xF1}, {'o', 0x300, 0xF2}, {'o', 0x301, 0xF3},  {'o', 0x302, 0xF4},
    {'o', 0x303, 0xF5}, {'o', 0x308, 0xF6}, {'u', 0x300, 0xF9}, {'u', 0x301, 0xFA},  {'u', 0x302, 0xFB},
    {'u', 0x308, 0xFC}, {'y', 0x301, 0xFD}, {'y', 0x308, 0xFF}, {'Y', 0x308, 0x178},
}};

uint32_t compose(uint32_t base, uint32_t mark) {
    const auto found = std::find_if(kCompositions.begin(), kCompositions.end(), [&](const Composition& item) {
        return static_cast<uint32_t>(item.base) == base && item.mark == mark;
    });
    return found == kCompositions.end() ? 0 : found->composed;
}

} // namespace

std::string repair_utf8(std::string_view input) {
    std::string output;
    output.reserve(input.size());
    for (std::size_t position = 0; position < input.size();) {
        const auto decoded = decode(input, position);
        if (decoded.valid) {
            output.append(input.substr(position, decoded.length));
        }
        else {
            append(output, kReplacement);
        }
        position += decoded.length;
    }
    return output;
}

bool valid_utf8(std::string_view input) {
    for (std::size_t position = 0; position < input.size();) {
        const auto decoded = decode(input, position);
        if (!decoded.valid) {
            return false;
        }
        position += decoded.length;
    }
    return true;
}

std::string sanitize(std::string_view input, std::size_t max_codepoints, Lines lines) {
    std::string output;
    std::size_t count = 0;
    std::size_t marks = 0;
    std::size_t newlines = 0;
    std::size_t last_length = 0;
    uint32_t last = 0;
    bool pending_space = false;

    const auto emit = [&](uint32_t codepoint) {
        const auto before = output.size();
        append(output, codepoint);
        last_length = output.size() - before;
        last = codepoint;
        ++count;
    };

    for (std::size_t position = 0; position < input.size();) {
        const auto decoded = decode(input, position);
        position += decoded.length;
        const uint32_t c = decoded.codepoint;

        if (lines == Lines::Multi && (c == '\n' || c == 0x2028 || c == 0x2029)) {
            ++newlines;
            pending_space = false;
            continue;
        }
        if (is_space(c)) {
            pending_space = true;
            continue;
        }
        if (is_removed(c)) {
            continue;
        }

        if (is_combining(c)) {
            if (output.empty() || pending_space || newlines > 0 || ++marks > 2) {
                continue;
            }
            if (const uint32_t composed = compose(last, c)) {
                output.resize(output.size() - last_length);
                append(output, composed);
                last_length = 2;
                last = composed;
                continue;
            }
        }
        else {
            marks = 0;
        }

        if (count >= max_codepoints) {
            output += kEllipsis;
            return output;
        }
        if (!output.empty()) {
            if (newlines > 0) {
                output.append(std::min<std::size_t>(newlines, 2), '\n');
                count += std::min<std::size_t>(newlines, 2);
            }
            else if (pending_space) {
                emit(' ');
            }
        }
        newlines = 0;
        pending_space = false;
        emit(c);
    }
    return output;
}

std::size_t codepoint_count(std::string_view input) {
    return static_cast<std::size_t>(std::count_if(
        input.begin(), input.end(), [](char c) { return (static_cast<unsigned char>(c) & 0xC0U) != 0x80U; }));
}

void pop_codepoint(std::string& input) {
    while (!input.empty()) {
        const auto last = static_cast<unsigned char>(input.back());
        input.pop_back();
        if ((last & 0xC0U) != 0x80U) {
            break;
        }
    }
}

void cut_to_bytes(std::string& input, std::size_t max_bytes) {
    while (input.size() > max_bytes) {
        pop_codepoint(input);
    }
}

std::string format_size(uint64_t bytes) {
    if (bytes < 1000) {
        return std::to_string(bytes) + " B";
    }
    constexpr std::array<const char*, 5> kUnits = {"kB", "MB", "GB", "TB", "PB"};
    double value = static_cast<double>(bytes) / 1000.0;
    std::size_t unit = 0;
    // 999.95 would print as "1000.0", so move to the next unit before that.
    while (value >= 999.5 && unit + 1 < kUnits.size()) {
        value /= 1000.0;
        ++unit;
    }
    std::array<char, 32> buffer{};
    std::snprintf(buffer.data(), buffer.size(), value < 99.95 ? "%.1f %s" : "%.0f %s", value, kUnits[unit]);
    return buffer.data();
}

std::string format_speed(double bytes_per_second) {
    return format_size(bytes_per_second > 0.0 ? static_cast<uint64_t>(bytes_per_second) : 0) + "/s";
}

std::string format_remaining(uint64_t seconds) {
    if (seconds < 60) {
        return std::to_string(seconds) + " s left";
    }
    const uint64_t minutes = (seconds + 59) / 60;
    if (minutes < 60) {
        return std::to_string(minutes) + " min left";
    }
    if (minutes >= 24 * 60) {
        return "over a day left";
    }
    return std::to_string(minutes / 60) + " h " + std::to_string(minutes % 60) + " min left";
}

std::string format_count(std::size_t count, const char* singular, const char* plural) {
    return std::to_string(count) + " " + (count == 1 ? singular : plural);
}

std::string abbreviate_home(const std::string& path, const std::string& home) {
    if (home.empty() || home == "/" || path.compare(0, home.size(), home) != 0) {
        return path;
    }
    if (path.size() == home.size()) {
        return "~";
    }
    return path[home.size()] == '/' ? "~" + path.substr(home.size()) : path;
}

std::string file_name(const std::string& path) {
    const auto slash = path.find_last_of('/');
    return slash == std::string::npos ? path : path.substr(slash + 1);
}

} // namespace model::text
