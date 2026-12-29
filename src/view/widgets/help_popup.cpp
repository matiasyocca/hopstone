/*
 * SPDX-FileCopyrightText: 2026 M5Stack Technology CO LTD
 *
 * SPDX-License-Identifier: MIT
 */

#include "help_popup.h"

#include "asset_manager.h"
#include "app_viewmodel.h"
#include "text_fit.h"
#include "theme.h"
#include "ui_const.h"

#include <array>
#include <cstddef>
#include <vector>

namespace view::widgets {
namespace {

struct HelpRow {
    const char* key;
    const char* action;
};

std::vector<HelpRow> rows_for(model::Page page) {
    switch (page) {
        case model::Page::Home:
            return {{"F / X", "Move"},
                    {"OK", "Open"},
                    {"5 6 7", "Send, Receive, Settings"},
                    {"HOLD ESC", "Exit"}};
        case model::Page::Files:
            return {{"F / X", "Move"},
                    {"OK", "Choose a file or open a folder"},
                    {"Z / ESC", "Folder above"},
                    {"6 / 7", "Choose all here / clear all"},
                    {"8", "Go on to nearby devices"}};
        case model::Page::Folder:
            return {{"F / X", "Move"},
                    {"OK", "Open the folder"},
                    {"Z / ESC", "Folder above"},
                    {"6", "Use Downloads/Hopstone"},
                    {"8", "Save files in this folder"}};
        case model::Page::Devices:
            return {{"F / X", "Move"}, {"OK / 8", "Send to this device"}, {"ESC / 4", "Back to the files"}};
        case model::Page::WifiWarning:
            return {{"Z / C", "Move between buttons"},
                    {"OK", "Press the marked button"},
                    {"8", "Send anyway"},
                    {"ESC / 4", "Do not send"}};
        case model::Page::Request:
            return {{"Z / C", "Move between buttons"},
                    {"OK", "Press the marked button"},
                    {"8", "Accept"},
                    {"ESC / 4", "Decline"}};
        case model::Page::Transfer:
            return {{"ESC / 4", "Cancel; twice once data moves"}};
        case model::Page::Result:
            return {{"F / X", "Scroll"}, {"OK / 8", "Shown at the bottom right"}, {"ESC / 4", "Home"}};
        case model::Page::Settings:
            return {{"F / X", "Move"}, {"OK / 8", "Change"}, {"ESC / 4", "Home"}};
        case model::Page::EditName:
            return {{"OK", "Save"}, {"DEL", "Erase one letter"}, {"ESC", "Keep the old name"}};
        case model::Page::Receive:
            return {{"ESC / 4", "Home, and hide this device"}};
        case model::Page::EngineDown:
            return {{"OK / 8", "Restart the engine"}, {"ESC / 4", "Home"}};
    }
    return {};
}

} // namespace

HelpPopup::HelpPopup(lv_obj_t* parent,
                     viewmodel::AppViewModel& view_model,
                     app::AssetManager& assets)
    : BaseWidgets(parent), view_model_(view_model), assets_(assets) {}

void HelpPopup::build() {
    if (core_obj_ || !parent_) {
        return;
    }

    core_obj_ = lv_obj_create(parent_);
    lv_obj_remove_style_all(core_obj_);
    lv_obj_set_size(core_obj_, LV_PCT(100), LV_PCT(100));
    lv_obj_set_style_bg_color(core_obj_, lv_color_black(), 0);
    lv_obj_set_style_bg_opa(core_obj_, LV_OPA_50, 0);
    lv_obj_clear_flag(core_obj_, LV_OBJ_FLAG_SCROLLABLE);

    panel_ = lv_obj_create(core_obj_);
    lv_obj_remove_style_all(panel_);
    lv_obj_set_size(panel_, 292, 146);
    lv_obj_center(panel_);
    lv_obj_set_style_radius(panel_, kControlRadius, 0);
    lv_obj_set_style_bg_opa(panel_, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(panel_, 1, 0);
    lv_obj_set_style_pad_all(panel_, 0, 0);
    lv_obj_clear_flag(panel_, LV_OBJ_FLAG_SCROLLABLE);

    title_ = lv_label_create(panel_);
    lv_label_set_text(title_, "Keyboard help");
    auto* title_font = assets_.load_standard_font(15);
    lv_obj_set_style_text_font(title_, title_font, 0);
    lv_obj_align(title_, LV_ALIGN_TOP_LEFT, 12, 7);

    auto* rows = lv_obj_create(panel_);
    lv_obj_remove_style_all(rows);
    lv_obj_set_size(rows, 268, 88);
    lv_obj_align(rows, LV_ALIGN_TOP_MID, 0, 32);
    lv_obj_set_flex_flow(rows, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(rows, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);
    lv_obj_set_style_pad_row(rows, 1, 0);
    lv_obj_clear_flag(rows, LV_OBJ_FLAG_SCROLLABLE);

    auto* key_font = assets_.load_standard_font(11);
    auto* action_font = assets_.load_standard_font(12, app::StandardFontWeight::Regular);
    for (auto& widgets : rows_) {
        widgets.row = lv_obj_create(rows);
        lv_obj_remove_style_all(widgets.row);
        lv_obj_set_size(widgets.row, LV_PCT(100), 17);
        lv_obj_clear_flag(widgets.row, LV_OBJ_FLAG_SCROLLABLE);

        widgets.key = lv_label_create(widgets.row);
        lv_obj_set_width(widgets.key, 70);
        lv_obj_set_style_text_font(widgets.key, key_font, 0);
        lv_obj_set_style_text_align(widgets.key, LV_TEXT_ALIGN_LEFT, 0);
        lv_obj_align(widgets.key, LV_ALIGN_LEFT_MID, 0, 0);

        widgets.action = lv_label_create(widgets.row);
        lv_obj_set_width(widgets.action, 196);
        lv_obj_set_style_text_font(widgets.action,
                                   action_font,
                                   0);
        lv_obj_align(widgets.action, LV_ALIGN_RIGHT_MID, 0, 0);
    }

    footer_ = lv_label_create(panel_);
    lv_label_set_text(footer_, "Fn+H or ESC closes   Fn+J saves a screenshot");
    lv_label_set_long_mode(footer_, LV_LABEL_LONG_CLIP);
    auto* footer_font = assets_.load_standard_font(10);
    lv_obj_set_style_text_font(footer_, footer_font, 0);
    lv_obj_set_style_text_align(footer_, LV_TEXT_ALIGN_LEFT, 0);
    lv_obj_set_size(footer_, LV_SIZE_CONTENT, 14);
    lv_obj_align(footer_, LV_ALIGN_BOTTOM_LEFT, 12, -7);

    lv_subject_add_observer_obj(view_model_.dark_mode_subject(),
                                theme_observer_cb,
                                core_obj_,
                                this);
    apply_theme();
    hide();
}

void HelpPopup::show(model::Page page) {
    if (!core_obj_) {
        build();
    }
    if (!core_obj_) {
        return;
    }
    update_rows(page);
    apply_theme();
    lv_obj_move_foreground(core_obj_);
    lv_obj_remove_flag(core_obj_, LV_OBJ_FLAG_HIDDEN);
}

void HelpPopup::hide() {
    if (core_obj_ && lv_obj_is_valid(core_obj_)) {
        lv_obj_add_flag(core_obj_, LV_OBJ_FLAG_HIDDEN);
    }
}

bool HelpPopup::visible() const {
    return core_obj_ && lv_obj_is_valid(core_obj_) &&
           !lv_obj_has_flag(core_obj_, LV_OBJ_FLAG_HIDDEN);
}

void HelpPopup::update_rows(model::Page page) {
    const auto rows = rows_for(page);
    for (std::size_t i = 0; i < rows_.size(); ++i) {
        set_shown(rows_[i].row, i < rows.size());
        if (i < rows.size()) {
            lv_label_set_text(rows_[i].key, rows[i].key);
            lv_label_set_text(rows_[i].action, rows[i].action);
        }
    }
}

void HelpPopup::apply_theme() {
    if (!panel_) {
        return;
    }
    const auto colors = view::palette(view_model_.is_dark_mode());
    lv_obj_set_style_bg_color(panel_, colors.surface, 0);
    lv_obj_set_style_border_color(panel_, colors.edge, 0);
    lv_obj_set_style_text_color(title_, colors.text, 0);
    lv_obj_set_style_text_color(footer_, colors.text_muted, 0);
    for (auto& row : rows_) {
        lv_obj_set_style_text_color(row.key, colors.primary, 0);
        lv_obj_set_style_text_color(row.action, colors.text, 0);
    }
}

void HelpPopup::theme_observer_cb(lv_observer_t* observer, lv_subject_t*) {
    auto* popup = static_cast<HelpPopup*>(lv_observer_get_user_data(observer));
    if (popup) {
        popup->apply_theme();
    }
}

} // namespace view::widgets
