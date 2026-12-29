/*
 * SPDX-FileCopyrightText: 2026 Hopstone contributors
 *
 * SPDX-License-Identifier: GPL-3.0-only
 */

#pragma once

#include "lvgl.h"

#include <cstdint>
#include <string>

namespace view::widgets {

enum class Cut {
    Start,
    Middle,
    End,
};

int32_t text_width(const std::string& text, const lv_font_t* font);

// Shortens text with an ellipsis until it fits on one line.
std::string fit_line(const std::string& text, const lv_font_t* font, int32_t width, Cut cut = Cut::End);

// Shortens text with an ellipsis until it wraps into at most this many lines.
std::string
fit_lines(const std::string& text, const lv_font_t* font, int32_t width, int32_t lines, Cut cut = Cut::End);

lv_obj_t* make_label(lv_obj_t* parent, const lv_font_t* font);
void set_line(lv_obj_t* label, const std::string& text, int32_t width, Cut cut = Cut::End);
void set_lines(lv_obj_t* label, const std::string& text, int32_t width, int32_t lines, Cut cut = Cut::End);
void set_shown(lv_obj_t* object, bool shown);

} // namespace view::widgets
