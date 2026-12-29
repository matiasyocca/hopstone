/*
 * SPDX-FileCopyrightText: 2026 Hopstone contributors
 *
 * SPDX-License-Identifier: GPL-3.0-only
 */

#include "send_screens.h"

#include "text.h"
#include "ui_const.h"

namespace screen {
namespace {

using view::widgets::ButtonRow;
using view::widgets::Cut;
using view::widgets::ListItem;
using view::widgets::ListView;
using view::widgets::make_label;
using view::widgets::set_line;
using view::widgets::set_lines;
using view::widgets::set_shown;

constexpr int32_t kWide = view::kScreenWidth - 20;
constexpr int32_t kRowHeight = 19;
constexpr int32_t kStatusY = kRowHeight * model::Session::kPageRows + 2;

const char* device_icon(engine::DeviceKind kind) {
    switch (kind) {
    case engine::DeviceKind::Phone:
        return view::ICON_PHONE;
    case engine::DeviceKind::Tablet:
        return view::ICON_TABLET;
    case engine::DeviceKind::Laptop:
        return view::ICON_LAPTOP;
    case engine::DeviceKind::Unknown:
        break;
    }
    return view::ICON_DEVICES;
}

std::string selection_text(const model::FileSelection& selection) {
    return model::text::format_count(selection.count(), "file", "files") + ", " +
           model::text::format_size(selection.bytes());
}

} // namespace

// ---------------------------------------------------------------------------
// Files
// ---------------------------------------------------------------------------

void FilesScreen::build_content(lv_obj_t* content) {
    list_ = std::make_unique<ListView>(content, assets(), model::Session::kPageRows, kRowHeight);
    list_->build();
    empty_ = make_label(content, regular_font(13));
    lv_obj_align(empty_, LV_ALIGN_TOP_MID, 0, 48);
    status_ = make_label(content, bold_font(12));
    lv_obj_set_pos(status_, 8, kStatusY);
    keys_ = make_label(content, regular_font(12));
    lv_obj_align(keys_, LV_ALIGN_TOP_RIGHT, -8, kStatusY);
}

void FilesScreen::refresh(const view::ThemePalette& colors) {
    const bool choosing_folder = session().page() == model::Page::Folder;
    const auto& browser = choosing_folder ? session().folder_browser() : session().browser();
    const auto& selection = session().selection();
    const auto& entries = browser.entries();

    list_->show(entries.size(), browser.cursor(), colors, [&](std::size_t index) {
        const auto& entry = entries[index];
        ListItem item;
        if (entry.parent) {
            item.icon = view::ICON_ARROW_UP;
            item.text = "Folder above";
            return item;
        }
        item.text = model::text::sanitize(entry.name);
        if (item.text.empty()) {
            item.text = "(unreadable name)";
        }
        item.cut = Cut::Middle;
        if (entry.directory) {
            item.icon = view::ICON_FOLDER;
            return item;
        }
        item.marked = selection.contains(browser.path_of(entry));
        item.icon = item.marked ? view::ICON_CHECK_SQUARE : view::ICON_FILE;
        item.detail = model::text::format_size(entry.size);
        return item;
    });

    const bool only_parent = entries.empty() || (entries.size() == 1 && entries.front().parent);
    set_shown(empty_, only_parent);
    lv_obj_set_style_text_color(empty_, colors.text_muted, 0);
    lv_label_set_text(empty_, choosing_folder ? "No folders in here" : "Nothing in this folder");

    const auto* entry = browser.selected();
    std::string action = "OK open";
    if (entry && !entry->directory) {
        action = selection.contains(browser.path_of(*entry)) ? "OK remove" : "OK choose";
    }
    lv_obj_set_style_text_color(status_, colors.primary, 0);
    lv_obj_set_style_text_color(keys_, colors.text_muted, 0);
    set_line(keys_, "F/X move   " + action, 150);
    std::string status = choosing_folder ? "Save files here?" : "No files chosen";
    if (!choosing_folder && !selection.empty()) {
        status = selection_text(selection);
    }
    set_line(status_, status, 150);
}

// ---------------------------------------------------------------------------
// Devices
// ---------------------------------------------------------------------------

void DevicesScreen::build_content(lv_obj_t* content) {
    list_ = std::make_unique<ListView>(content, assets(), model::Session::kPageRows, kRowHeight);
    list_->build();
    search_icon_ = make_label(content, icon_font(22));
    lv_obj_align(search_icon_, LV_ALIGN_TOP_MID, 0, 4);
    search_title_ = make_label(content, bold_font(14));
    lv_obj_set_style_text_align(search_title_, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_pos(search_title_, 10, 28);
    search_tip_ = make_label(content, regular_font(12));
    lv_obj_set_style_text_align(search_tip_, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_pos(search_tip_, 10, 50);
    status_ = make_label(content, bold_font(12));
    lv_obj_set_pos(status_, 8, kStatusY);
    keys_ = make_label(content, regular_font(12));
    lv_obj_align(keys_, LV_ALIGN_TOP_RIGHT, -8, kStatusY);
}

void DevicesScreen::refresh(const view::ThemePalette& colors) {
    const auto& devices = session().devices();
    list_->show(devices.size(), session().device_cursor(), colors, [&](std::size_t index) {
        const auto& device = devices[index];
        ListItem item;
        item.icon = device_icon(device.kind);
        item.text = device.name;
        item.detail = device.via == engine::Via::Wifi ? "Wi-Fi" : "Bluetooth";
        return item;
    });

    const bool searching = devices.empty();
    set_shown(search_icon_, searching);
    set_shown(search_title_, searching);
    set_shown(search_tip_, searching);
    if (searching) {
        const bool ready = session().engine_state() == model::EngineState::Ready;
        const bool bluetooth_off = ready && !session().network().bluetooth;
        lv_label_set_text(search_icon_, bluetooth_off ? view::ICON_BLUETOOTH_OFF : view::ICON_BROADCAST);
        lv_obj_set_style_text_color(search_icon_, bluetooth_off ? colors.error : colors.primary, 0);
        lv_obj_set_style_text_color(search_title_, colors.text, 0);
        lv_obj_set_style_text_color(search_tip_, colors.text_muted, 0);
        set_lines(search_title_,
                  !ready          ? "Starting the transfer engine..."
                  : bluetooth_off ? "Bluetooth is off"
                                  : "Looking for devices...",
                  kWide,
                  1);
        set_lines(search_tip_,
                  bluetooth_off
                      ? "Turn Bluetooth on in the Cardputer's settings, or phones cannot be found."
                      : "On the phone, open Quick Share, set it to receive from Everyone, and keep the "
                        "screen on.",
                  kWide,
                  2);
    }

    lv_obj_set_style_text_color(status_, colors.primary, 0);
    lv_obj_set_style_text_color(keys_, colors.text_muted, 0);
    set_line(status_, selection_text(session().selection()), 150);
    set_line(keys_, searching ? "" : "F/X move   OK send", 150);
}

// ---------------------------------------------------------------------------
// Wi-Fi warning
// ---------------------------------------------------------------------------

void WifiWarningScreen::build_content(lv_obj_t* content) {
    icon_ = make_label(content, icon_font(20));
    lv_obj_set_pos(icon_, 10, 5);
    title_ = make_label(content, bold_font(14));
    lv_obj_set_pos(title_, 36, 6);
    text_ = make_label(content, regular_font(13));
    lv_obj_set_pos(text_, 10, 28);
    buttons_ = std::make_unique<ButtonRow>(content, assets());
    buttons_->build();
    lv_obj_set_y(buttons_->root(), view::kContentHeight - 27);
}

void WifiWarningScreen::refresh(const view::ThemePalette& colors) {
    const auto* device = session().chosen_device();
    const auto name = device ? device->name : std::string("this device");
    lv_label_set_text(icon_, view::ICON_WARNING);
    lv_obj_set_style_text_color(icon_, colors.warning, 0);
    lv_obj_set_style_text_color(title_, colors.text, 0);
    lv_obj_set_style_text_color(text_, colors.text, 0);
    set_line(title_, "To " + name, view::kScreenWidth - 46);
    set_lines(
        text_,
        "There is no shared Wi-Fi for this, so the devices connect directly. Wi-Fi, including SSH, will drop "
        "until the transfer ends.",
        kWide,
        3);
    buttons_->show("Do not send", "Send anyway", session().button_focus(), colors);
}

} // namespace screen
