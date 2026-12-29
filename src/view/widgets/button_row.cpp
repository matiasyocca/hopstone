/*
 * SPDX-FileCopyrightText: 2026 Hopstone contributors
 *
 * SPDX-License-Identifier: GPL-3.0-only
 */

#include "button_row.h"

#include "asset_manager.h"
#include "text_fit.h"
#include "ui_const.h"

namespace view::widgets {
namespace {

constexpr int32_t kHeight = 24;
constexpr int32_t kWidth = 146;
constexpr int32_t kMargin = 10;

} // namespace

ButtonRow::ButtonRow(lv_obj_t* parent, app::AssetManager& assets) : BaseWidgets(parent), assets_(assets) {
}

void ButtonRow::build() {
    if (core_obj_) {
        return;
    }
    core_obj_ = lv_obj_create(parent_);
    lv_obj_remove_style_all(core_obj_);
    lv_obj_set_size(core_obj_, kScreenWidth, kHeight);
    lv_obj_clear_flag(core_obj_, LV_OBJ_FLAG_SCROLLABLE);
    for (std::size_t index = 0; index < buttons_.size(); ++index) {
        auto* button = lv_obj_create(core_obj_);
        lv_obj_remove_style_all(button);
        lv_obj_set_size(button, kWidth, kHeight);
        lv_obj_align(
            button, index == 0 ? LV_ALIGN_LEFT_MID : LV_ALIGN_RIGHT_MID, index == 0 ? kMargin : -kMargin, 0);
        lv_obj_set_style_radius(button, kControlRadius, 0);
        lv_obj_set_style_bg_opa(button, LV_OPA_COVER, 0);
        lv_obj_clear_flag(button, LV_OBJ_FLAG_SCROLLABLE);
        buttons_[index] = button;
        labels_[index] = make_label(button, assets_.load_standard_font(13));
        lv_obj_center(labels_[index]);
    }
}

void ButtonRow::show(const std::string& safe,
                     const std::string& other,
                     std::size_t focus,
                     const ThemePalette& colors) {
    set_line(labels_[0], safe, kWidth - 12);
    set_line(labels_[1], other, kWidth - 12);
    set_shown(buttons_[1], !other.empty());
    for (std::size_t index = 0; index < buttons_.size(); ++index) {
        const bool focused = index == focus;
        lv_obj_set_style_bg_color(buttons_[index], focused ? colors.selection : colors.button, 0);
        lv_obj_set_style_border_color(buttons_[index], focused ? colors.on_selection : colors.edge, 0);
        lv_obj_set_style_border_width(buttons_[index], focused ? 2 : 1, 0);
        lv_obj_set_style_text_color(labels_[index], focused ? colors.on_selection : colors.text, 0);
    }
}

} // namespace view::widgets
