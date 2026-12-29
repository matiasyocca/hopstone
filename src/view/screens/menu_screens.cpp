/*
 * SPDX-FileCopyrightText: 2026 Hopstone contributors
 *
 * SPDX-License-Identifier: GPL-3.0-only
 */

#include "menu_screens.h"

#include "text.h"
#include "ui_const.h"

#include <array>

namespace screen {
namespace {

using view::widgets::Cut;
using view::widgets::ListItem;
using view::widgets::ListView;
using view::widgets::make_label;
using view::widgets::set_line;
using view::widgets::set_lines;
using view::widgets::set_shown;

constexpr int32_t kWide = view::kScreenWidth - 20;

} // namespace

// ---------------------------------------------------------------------------
// Home
// ---------------------------------------------------------------------------

void HomeScreen::build_content(lv_obj_t* content) {
    list_ = std::make_unique<ListView>(content, assets(), 3, 24);
    list_->build();
    lv_obj_set_y(list_->root(), 2);

    wifi_icon_ = make_label(content, icon_font(16));
    lv_obj_set_pos(wifi_icon_, 4, 80);
    wifi_text_ = make_label(content, regular_font(12));
    lv_obj_set_pos(wifi_text_, 28, 79);
    bluetooth_icon_ = make_label(content, icon_font(16));
    lv_obj_set_pos(bluetooth_icon_, 4, 98);
    bluetooth_text_ = make_label(content, regular_font(12));
    lv_obj_set_pos(bluetooth_text_, 28, 97);
}

void HomeScreen::refresh(const view::ThemePalette& colors) {
    static constexpr std::array<const char*, 3> kIcons = {
        view::ICON_SEND, view::ICON_RECEIVE, view::ICON_SETTINGS};
    static constexpr std::array<const char*, 3> kNames = {"Send", "Receive", "Settings"};
    static constexpr std::array<const char*, 3> kNotes = {
        "Files to a nearby device", "Files, text and links", ""};
    list_->show(kNames.size(), session().home_cursor(), colors, [&](std::size_t index) {
        ListItem item;
        item.icon = kIcons[index];
        item.text = kNames[index];
        item.detail = kNotes[index];
        if (index == 0 && !session().selection().empty()) {
            item.detail =
                model::text::format_count(session().selection().count(), "file", "files") + " chosen";
        }
        return item;
    });

    constexpr int32_t kStatusWidth = view::kScreenWidth - 40;
    const auto& network = session().network();
    const auto state = session().engine_state();
    const bool ready = state == model::EngineState::Ready;
    set_shown(bluetooth_icon_, ready && !network.bluetooth);
    set_shown(bluetooth_text_, ready && !network.bluetooth);
    lv_obj_set_style_text_color(wifi_text_, colors.text, 0);
    lv_obj_set_style_text_color(wifi_icon_, colors.text_muted, 0);

    if (!ready) {
        const bool down = state == model::EngineState::Down;
        lv_label_set_text(wifi_icon_, down ? view::ICON_WARNING : view::ICON_HOURGLASS);
        lv_obj_set_style_text_color(wifi_icon_, down ? colors.error : colors.text_muted, 0);
        set_lines(wifi_text_,
                  down ? session().engine_message() + " Press 8 to restart it."
                       : "Starting the transfer engine...",
                  kStatusWidth,
                  2);
        return;
    }

    std::string wifi = network.lan ? "Wired network" : "No Wi-Fi";
    if (network.wifi) {
        const auto name = model::text::sanitize(*network.wifi, 64);
        wifi = "Wi-Fi: " + (name.empty() ? std::string("hidden network") : name);
    }
    lv_label_set_text(wifi_icon_, network.wifi || network.lan ? view::ICON_WIFI_HIGH : view::ICON_WIFI_NONE);
    lv_obj_set_style_text_color(wifi_icon_, network.lan ? colors.success : colors.warning, 0);
    set_line(wifi_text_, wifi, kStatusWidth);

    lv_label_set_text(bluetooth_icon_, view::ICON_BLUETOOTH_OFF);
    lv_obj_set_style_text_color(bluetooth_icon_, colors.error, 0);
    lv_obj_set_style_text_color(bluetooth_text_, colors.error, 0);
    set_line(bluetooth_text_, "Bluetooth is off. Phones cannot be found.", kStatusWidth);
}

// ---------------------------------------------------------------------------
// Settings
// ---------------------------------------------------------------------------

void SettingsScreen::build_content(lv_obj_t* content) {
    list_ = std::make_unique<ListView>(content, assets(), 3, 24);
    list_->build();
    lv_obj_set_y(list_->root(), 2);
    note_ = make_label(content, regular_font(11));
    lv_obj_set_pos(note_, 10, 80);
}

void SettingsScreen::refresh(const view::ThemePalette& colors) {
    list_->show(3, session().settings_cursor(), colors, [&](std::size_t index) {
        ListItem item;
        if (index == 0) {
            item.icon = view::ICON_NAME;
            item.text = "Device name";
            item.detail = model::text::sanitize(session().device_name(), 64);
        }
        else if (index == 1) {
            item.icon = view::ICON_FOLDER;
            item.text = "Save files in";
            item.detail = model::text::sanitize(
                model::text::abbreviate_home(session().download_dir(), session().home()));
            item.detail_cut = Cut::Start;
        }
        else {
            item.icon = view::ICON_MOON;
            item.text = "Theme";
            item.detail = session().settings().dark_mode ? "Dark" : "Light";
        }
        return item;
    });
    lv_obj_set_style_text_color(note_, colors.text_muted, 0);
    set_lines(note_,
              "Engine log: " + model::text::sanitize(
                                   model::text::abbreviate_home(view_model().log_path(), session().home())),
              kWide,
              2);
}

// ---------------------------------------------------------------------------
// Device name
// ---------------------------------------------------------------------------

void EditNameScreen::build_content(lv_obj_t* content) {
    box_ = lv_obj_create(content);
    lv_obj_remove_style_all(box_);
    lv_obj_set_size(box_, kWide, 30);
    lv_obj_set_pos(box_, 10, 14);
    lv_obj_set_style_radius(box_, view::kControlRadius, 0);
    lv_obj_set_style_border_width(box_, 2, 0);
    lv_obj_clear_flag(box_, LV_OBJ_FLAG_SCROLLABLE);

    text_ = make_label(box_, regular_font(15));
    lv_obj_align(text_, LV_ALIGN_LEFT_MID, 6, 0);
    caret_ = lv_obj_create(box_);
    lv_obj_remove_style_all(caret_);
    lv_obj_set_size(caret_, 2, 18);
    lv_obj_set_style_bg_opa(caret_, LV_OPA_COVER, 0);

    note_ = make_label(content, regular_font(12));
    lv_obj_set_pos(note_, 12, 52);
    count_ = make_label(content, regular_font(12));
    lv_obj_align(count_, LV_ALIGN_TOP_RIGHT, -12, 52);
}

void EditNameScreen::refresh(const view::ThemePalette& colors) {
    lv_obj_set_style_border_color(box_, colors.primary, 0);
    lv_obj_set_style_text_color(text_, colors.text, 0);
    lv_obj_set_style_bg_color(caret_, colors.primary, 0);
    lv_obj_set_style_text_color(note_, colors.text_muted, 0);
    lv_obj_set_style_text_color(count_, colors.text_muted, 0);

    set_line(text_, session().edit_text(), kWide - 20, Cut::Start);
    const auto* font = lv_obj_get_style_text_font(text_, LV_PART_MAIN);
    lv_obj_align(caret_, LV_ALIGN_LEFT_MID, 7 + view::widgets::text_width(lv_label_get_text(text_), font), 0);
    set_line(note_, "Phones nearby see this name.", 230);
    set_line(count_,
             std::to_string(session().edit_text().size()) + "/" +
                 std::to_string(model::Session::kMaxNameBytes),
             60);
}

// ---------------------------------------------------------------------------
// Engine down
// ---------------------------------------------------------------------------

void EngineDownScreen::build_content(lv_obj_t* content) {
    icon_ = make_label(content, icon_font(24));
    lv_obj_align(icon_, LV_ALIGN_TOP_MID, 0, 8);
    message_ = make_label(content, bold_font(13));
    lv_obj_set_style_text_align(message_, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_pos(message_, 10, 36);
    log_ = make_label(content, regular_font(11));
    lv_obj_set_style_text_align(log_, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_pos(log_, 10, 76);
}

void EngineDownScreen::refresh(const view::ThemePalette& colors) {
    lv_label_set_text(icon_, view::ICON_WARNING);
    lv_obj_set_style_text_color(icon_, colors.error, 0);
    lv_obj_set_style_text_color(message_, colors.text, 0);
    set_lines(message_, session().engine_message(), kWide, 2);
    lv_obj_set_style_text_color(log_, colors.text_muted, 0);
    set_lines(log_,
              "Details: " + model::text::sanitize(
                                model::text::abbreviate_home(view_model().log_path(), session().home())),
              kWide,
              2);
}

} // namespace screen
