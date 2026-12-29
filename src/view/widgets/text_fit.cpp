/*
 * SPDX-FileCopyrightText: 2026 Hopstone contributors
 *
 * SPDX-License-Identifier: GPL-3.0-only
 */

#include "text_fit.h"

#include <cstring>
#include <vector>

namespace view::widgets {
namespace {

constexpr const char* kEllipsis = "\xE2\x80\xA6";

std::vector<std::size_t> codepoint_starts(const std::string& text) {
    std::vector<std::size_t> starts;
    for (std::size_t index = 0; index < text.size(); ++index) {
        if ((static_cast<unsigned char>(text[index]) & 0xC0U) != 0x80U) {
            starts.push_back(index);
        }
    }
    starts.push_back(text.size());
    return starts;
}

std::string
shortened(const std::string& text, const std::vector<std::size_t>& starts, std::size_t keep, Cut cut) {
    const std::size_t count = starts.size() - 1;
    // The end of a file name matters: it holds the extension.
    const std::size_t tail = cut == Cut::End ? 0 : cut == Cut::Start ? keep : keep * 2 / 5;
    const std::size_t head = keep - tail;
    return text.substr(0, starts[head]) + kEllipsis + text.substr(starts[count - tail]);
}

template <typename Fits> std::string fit(const std::string& text, Cut cut, Fits fits) {
    if (fits(text)) {
        return text;
    }
    const auto starts = codepoint_starts(text);
    std::size_t low = 0;
    std::size_t high = starts.size() - 1;
    while (low + 1 < high) {
        const auto middle = (low + high) / 2;
        (fits(shortened(text, starts, middle, cut)) ? low : high) = middle;
    }
    return shortened(text, starts, low, cut);
}

} // namespace

int32_t text_width(const std::string& text, const lv_font_t* font) {
    lv_point_t size{};
    lv_text_get_size(&size, text.c_str(), font, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_EXPAND);
    return size.x;
}

std::string fit_line(const std::string& text, const lv_font_t* font, int32_t width, Cut cut) {
    return fit(text, cut, [&](const std::string& candidate) { return text_width(candidate, font) <= width; });
}

std::string fit_lines(const std::string& text, const lv_font_t* font, int32_t width, int32_t lines, Cut cut) {
    return fit(text, cut, [&](const std::string& candidate) {
        lv_point_t size{};
        lv_text_get_size(&size, candidate.c_str(), font, 0, 0, width, LV_TEXT_FLAG_NONE);
        return size.y <= lines * lv_font_get_line_height(font);
    });
}

lv_obj_t* make_label(lv_obj_t* parent, const lv_font_t* font) {
    auto* label = lv_label_create(parent);
    lv_label_set_text(label, "");
    lv_obj_set_style_text_font(label, font, 0);
    return label;
}

void set_line(lv_obj_t* label, const std::string& text, int32_t width, Cut cut) {
    const auto* font = lv_obj_get_style_text_font(label, LV_PART_MAIN);
    const auto fitted = fit_line(text, font, width, cut);
    // Setting the same text still redraws the label.
    if (std::strcmp(lv_label_get_text(label), fitted.c_str()) != 0) {
        lv_label_set_text(label, fitted.c_str());
    }
}

void set_lines(lv_obj_t* label, const std::string& text, int32_t width, int32_t lines, Cut cut) {
    const auto* font = lv_obj_get_style_text_font(label, LV_PART_MAIN);
    lv_obj_set_width(label, width);
    const auto fitted = fit_lines(text, font, width, lines, cut);
    if (std::strcmp(lv_label_get_text(label), fitted.c_str()) != 0) {
        lv_label_set_text(label, fitted.c_str());
    }
}

void set_shown(lv_obj_t* object, bool shown) {
    if (shown) {
        lv_obj_remove_flag(object, LV_OBJ_FLAG_HIDDEN);
    }
    else {
        lv_obj_add_flag(object, LV_OBJ_FLAG_HIDDEN);
    }
}

} // namespace view::widgets
