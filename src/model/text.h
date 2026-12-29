/*
 * SPDX-FileCopyrightText: 2026 Hopstone contributors
 *
 * SPDX-License-Identifier: GPL-3.0-only
 */

#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

namespace model::text {

enum class Lines {
    Single,
    Multi,
};

// Replaces every invalid UTF-8 sequence with U+FFFD.
std::string repair_utf8(std::string_view input);
bool valid_utf8(std::string_view input);

// Makes text from a phone or a file name safe to draw: repairs UTF-8, removes
// control, bidi, zero-width and private-use characters, limits stacked marks,
// and cuts after max_codepoints.
std::string sanitize(std::string_view input, std::size_t max_codepoints = 256, Lines lines = Lines::Single);

std::size_t codepoint_count(std::string_view input);
void pop_codepoint(std::string& input);
// Removes whole characters from the end until the text fits.
void cut_to_bytes(std::string& input, std::size_t max_bytes);

std::string format_size(uint64_t bytes);
std::string format_speed(double bytes_per_second);
std::string format_remaining(uint64_t seconds);
std::string format_count(std::size_t count, const char* singular, const char* plural);

// "/home/pi/a" becomes "~/a" when home is "/home/pi".
std::string abbreviate_home(const std::string& path, const std::string& home);
std::string file_name(const std::string& path);

} // namespace model::text
