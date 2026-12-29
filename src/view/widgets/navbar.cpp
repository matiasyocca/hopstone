/*
 * SPDX-FileCopyrightText: 2026 Hopstone contributors
 *
 * SPDX-License-Identifier: GPL-3.0-only
 */

#include "navbar.h"

#include "asset_manager.h"
#include "bindings.h"
#include "text_fit.h"

namespace view::widgets {
namespace {

// Centres of the physical keys 4 to 8 below the display, in screen pixels.
constexpr std::array<int32_t, 5> kKeyCentres = {49, 106, 163, 220, 277};
constexpr int32_t kSlotWidth = 57;

} // namespace

NavBar::NavBar(lv_obj_t* parent, viewmodel::AppViewModel& view_model, app::AssetManager& assets)
    : BaseWidgets(parent), view_model_(view_model), assets_(assets) {
}

void NavBar::build() {
    if (core_obj_) {
        return;
    }

    core_obj_ = lv_obj_create(parent_);
    lv_obj_remove_style_all(core_obj_);
    lv_obj_set_size(core_obj_, LV_PCT(100), kNavBarHeight);
    lv_obj_align(core_obj_, LV_ALIGN_BOTTOM_MID, 0, 0);
    lv_obj_clear_flag(core_obj_, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_border_side(core_obj_, LV_BORDER_SIDE_TOP, 0);
    lv_obj_set_style_border_width(core_obj_, 1, 0);
    reactive::bind_theme(core_obj_, view_model_.dark_mode_subject(), reactive::ThemeRole::Bar);

    for (std::size_t index = 0; index < slots_.size(); ++index) {
        const auto place = [&](lv_obj_t* label, int32_t y) {
            lv_obj_set_width(label, kSlotWidth);
            lv_label_set_long_mode(label, LV_LABEL_LONG_MODE_CLIP);
            lv_obj_set_style_text_align(label, LV_TEXT_ALIGN_CENTER, 0);
            lv_obj_set_pos(label, kKeyCentres[index] - kSlotWidth / 2, y);
        };
        slots_[index].action = make_label(core_obj_, assets_.load_standard_font(12));
        place(slots_[index].action, -1);
        slots_[index].key = make_label(core_obj_, assets_.load_standard_font(10));
        place(slots_[index].key, 14);
    }
}

void NavBar::refresh(const ThemePalette& colors) {
    const auto hints = view_model_.session().hints();
    lv_obj_set_style_border_color(core_obj_, colors.border, 0);
    for (std::size_t index = 0; index < slots_.size(); ++index) {
        const auto& hint = hints.slots[index];
        set_line(slots_[index].action, hint.action, kSlotWidth);
        set_line(slots_[index].key, hint.key, kSlotWidth);
        lv_obj_set_style_text_color(slots_[index].action, colors.text, 0);
        lv_obj_set_style_text_color(slots_[index].key, colors.primary, 0);
    }
}

} // namespace view::widgets
