/*
 * SPDX-FileCopyrightText: 2026 Hopstone contributors
 *
 * SPDX-License-Identifier: GPL-3.0-only
 */

#include "transfer_screens.h"

#include "text.h"
#include "ui_const.h"

#include <algorithm>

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
constexpr int32_t kPinWidth = 78;
constexpr int32_t kRequestWidth = kWide - kPinWidth - 8;
constexpr int32_t kResultFileRows = 4;
constexpr int32_t kTextBoxHeight = 78;

lv_color_t tone_color(model::Tone tone, const view::ThemePalette& colors) {
    switch (tone) {
    case model::Tone::Success:
        return colors.success;
    case model::Tone::Warning:
        return colors.warning;
    case model::Tone::Error:
        return colors.error;
    case model::Tone::Info:
        break;
    }
    return colors.text;
}

const char* tone_icon(model::Tone tone) {
    switch (tone) {
    case model::Tone::Success:
        return view::ICON_CHECK_CIRCLE;
    case model::Tone::Warning:
        return view::ICON_PROHIBIT;
    case model::Tone::Error:
    case model::Tone::Info:
        break;
    }
    return view::ICON_X_CIRCLE;
}

std::string request_summary(const model::IncomingRequest& request) {
    switch (request.kind) {
    case engine::PayloadKind::Text:
        return "Wants to send text";
    case engine::PayloadKind::Link:
        return "Wants to send a link";
    case engine::PayloadKind::Wifi:
        return "Wants to share a Wi-Fi login";
    case engine::PayloadKind::Files:
        break;
    }
    return model::text::format_count(request.files.size(), "file", "files") + ", " +
           model::text::format_size(request.bytes);
}

std::string request_names(const model::IncomingRequest& request) {
    if (request.files.empty()) {
        return request.preview;
    }
    // More than this never fits, and measuring a thousand names would be slow.
    constexpr std::size_t kNamed = 6;
    std::string names;
    for (std::size_t index = 0; index < std::min(kNamed, request.files.size()); ++index) {
        names += (index ? ", " : "") + request.files[index];
    }
    return names;
}

} // namespace

// ---------------------------------------------------------------------------
// Transfer
// ---------------------------------------------------------------------------

void TransferScreen::build_content(lv_obj_t* content) {
    peer_ = make_label(content, bold_font(14));
    lv_obj_set_pos(peer_, 10, 4);
    files_ = make_label(content, regular_font(12));
    lv_obj_set_pos(files_, 10, 23);

    headline_ = make_label(content, regular_font(13));
    lv_obj_set_pos(headline_, 10, 48);
    pin_ = make_label(content, bold_font(26));
    lv_obj_set_pos(pin_, 44, 38);
    note_ = make_label(content, regular_font(12));
    lv_obj_set_pos(note_, 10, 80);

    percent_ = make_label(content, bold_font(24));
    lv_obj_set_pos(percent_, 10, 40);
    speed_ = make_label(content, regular_font(13));
    lv_obj_align(speed_, LV_ALIGN_TOP_RIGHT, -10, 40);
    remaining_ = make_label(content, regular_font(13));
    lv_obj_align(remaining_, LV_ALIGN_TOP_RIGHT, -10, 56);
    bar_ = lv_bar_create(content);
    lv_obj_remove_style_all(bar_);
    lv_obj_set_size(bar_, kWide, 10);
    lv_obj_set_pos(bar_, 10, 78);
    lv_bar_set_range(bar_, 0, 1000);
    for (const auto part : {LV_PART_MAIN, LV_PART_INDICATOR}) {
        lv_obj_set_style_bg_opa(bar_, LV_OPA_COVER, part);
        lv_obj_set_style_radius(bar_, view::kControlRadius, part);
    }
    amount_ = make_label(content, regular_font(12));
    lv_obj_set_pos(amount_, 10, 92);
}

void TransferScreen::refresh(const view::ThemePalette& colors) {
    using Phase = model::Transfer::Phase;
    const auto& transfer = session().transfer();
    const bool sending = transfer.direction == engine::Direction::Send;
    const bool moving = transfer.done > 0 || transfer.phase == Phase::Active;

    for (auto* label : {peer_, headline_, percent_, speed_, remaining_}) {
        lv_obj_set_style_text_color(label, colors.text, 0);
    }
    for (auto* label : {files_, note_, amount_}) {
        lv_obj_set_style_text_color(label, colors.text_muted, 0);
    }
    lv_obj_set_style_text_color(pin_, colors.primary, 0);
    lv_obj_set_style_bg_color(bar_, colors.border, LV_PART_MAIN);
    lv_obj_set_style_bg_color(bar_, colors.primary, LV_PART_INDICATOR);

    set_line(peer_, (sending ? "To " : "From ") + transfer.peer, kWide);
    set_line(files_,
             transfer.files > 0 ? model::text::format_count(transfer.files, "file", "files") + ", " +
                                      model::text::format_size(transfer.total)
                                : model::text::format_size(transfer.total),
             kWide);

    for (auto* object : {headline_, pin_, note_}) {
        set_shown(object, !moving);
    }
    for (auto* object : {percent_, speed_, remaining_, bar_, amount_}) {
        set_shown(object, moving);
    }

    if (!moving) {
        std::string headline = sending ? "Connecting..." : "Getting ready...";
        std::string note;
        const bool waiting = transfer.phase == Phase::Waiting;
        if (waiting) {
            set_line(peer_, "Waiting for " + transfer.peer, kWide);
            headline = transfer.pin.empty() ? "" : "PIN";
            note = transfer.pin.empty() ? "Accept on the other device."
                                        : "Accept on the other device if its PIN is the same.";
        }
        else if (transfer.phase == Phase::Cancelling) {
            headline = "Cancelling...";
        }
        set_line(headline_, headline, kWide);
        set_line(pin_, waiting ? transfer.pin : "", 200);
        set_line(note_, note, kWide);
        return;
    }

    set_line(percent_, std::to_string(transfer.percent()) + "%", 90);
    const bool cancelling = transfer.phase == Phase::Cancelling;
    const auto speed = transfer.rate.bytes_per_second(session().now());
    const auto left = transfer.rate.seconds_left(session().now(), transfer.done, transfer.total);
    std::string speed_text;
    if (!cancelling && speed) {
        speed_text = *speed < 1.0 ? "Stalled" : model::text::format_speed(*speed);
    }
    set_line(speed_, speed_text, 180);
    set_line(remaining_,
             cancelling ? "Cancelling..."
             : left     ? model::text::format_remaining(*left)
                        : "",
             180);
    const auto permille =
        transfer.total == 0
            ? 0.0
            : std::min(1000.0,
                       static_cast<double>(transfer.done) * 1000.0 / static_cast<double>(transfer.total));
    lv_bar_set_value(bar_, static_cast<int32_t>(permille), LV_ANIM_OFF);

    if (session().stop_armed()) {
        lv_obj_set_style_text_color(amount_, colors.warning, 0);
        set_line(amount_, "Press ESC again to stop the transfer.", kWide);
    }
    else {
        set_line(amount_,
                 model::text::format_size(transfer.done) + " of " + model::text::format_size(transfer.total),
                 kWide);
    }
}

// ---------------------------------------------------------------------------
// Receive
// ---------------------------------------------------------------------------

void ReceiveScreen::build_content(lv_obj_t* content) {
    icon_ = make_label(content, icon_font(24));
    lv_obj_align(icon_, LV_ALIGN_TOP_MID, 0, 4);
    title_ = make_label(content, regular_font(13));
    lv_obj_align(title_, LV_ALIGN_TOP_MID, 0, 29);
    name_ = make_label(content, bold_font(15));
    lv_obj_align(name_, LV_ALIGN_TOP_MID, 0, 45);
    tip_ = make_label(content, regular_font(12));
    lv_obj_align(tip_, LV_ALIGN_TOP_MID, 0, 72);
    folder_ = make_label(content, regular_font(12));
    lv_obj_align(folder_, LV_ALIGN_TOP_MID, 0, 91);
}

void ReceiveScreen::refresh(const view::ThemePalette& colors) {
    const bool ready = session().engine_state() == model::EngineState::Ready;
    const bool bluetooth_off = ready && !session().network().bluetooth;
    lv_label_set_text(icon_,
                      !ready          ? view::ICON_HOURGLASS
                      : bluetooth_off ? view::ICON_BLUETOOTH_OFF
                                      : view::ICON_BROADCAST);
    lv_obj_set_style_text_color(icon_,
                                bluetooth_off ? colors.error
                                : ready       ? colors.primary
                                              : colors.text_muted,
                                0);
    lv_obj_set_style_text_color(title_, colors.text, 0);
    lv_obj_set_style_text_color(name_, colors.text, 0);
    lv_obj_set_style_text_color(tip_, bluetooth_off ? colors.error : colors.text_muted, 0);
    lv_obj_set_style_text_color(folder_, colors.text_muted, 0);

    set_line(title_, ready ? "Visible to nearby devices as" : "Starting the transfer engine...", kWide);
    set_line(name_, ready ? model::text::sanitize(session().device_name(), 64) : "", kWide);
    set_line(tip_,
             bluetooth_off ? "Bluetooth is off, so phones may not find it."
                           : "Hidden again when you leave this screen.",
             kWide);
    const auto folder =
        model::text::sanitize(model::text::abbreviate_home(session().download_dir(), session().home()));
    set_line(folder_, "Saves in " + folder, kWide, Cut::Middle);
}

// ---------------------------------------------------------------------------
// Request
// ---------------------------------------------------------------------------

void RequestScreen::build_content(lv_obj_t* content) {
    from_ = make_label(content, bold_font(14));
    lv_obj_set_pos(from_, 10, 2);
    summary_ = make_label(content, regular_font(13));
    lv_obj_set_pos(summary_, 10, 20);
    names_ = make_label(content, regular_font(12));
    lv_obj_set_pos(names_, 10, 37);
    warning_ = make_label(content, bold_font(11));
    lv_obj_set_pos(warning_, 10, 55);

    pin_box_ = lv_obj_create(content);
    lv_obj_remove_style_all(pin_box_);
    lv_obj_set_size(pin_box_, kPinWidth, 46);
    lv_obj_align(pin_box_, LV_ALIGN_TOP_RIGHT, -10, 5);
    lv_obj_set_style_radius(pin_box_, view::kControlRadius, 0);
    lv_obj_set_style_border_width(pin_box_, 1, 0);
    lv_obj_clear_flag(pin_box_, LV_OBJ_FLAG_SCROLLABLE);
    pin_label_ = make_label(pin_box_, regular_font(11));
    lv_obj_align(pin_label_, LV_ALIGN_TOP_MID, 0, 0);
    pin_ = make_label(pin_box_, bold_font(22));
    lv_obj_align(pin_, LV_ALIGN_BOTTOM_MID, 0, 2);

    buttons_ = std::make_unique<ButtonRow>(content, assets());
    buttons_->build();
    lv_obj_set_y(buttons_->root(), view::kContentHeight - 27);
}

void RequestScreen::refresh(const view::ThemePalette& colors) {
    const auto& request = session().request();
    lv_obj_set_style_text_color(from_, colors.text, 0);
    lv_obj_set_style_text_color(summary_, colors.text, 0);
    lv_obj_set_style_text_color(names_, colors.text_muted, 0);
    lv_obj_set_style_border_color(pin_box_, colors.edge, 0);
    lv_obj_set_style_text_color(pin_label_, colors.text_muted, 0);
    lv_obj_set_style_text_color(pin_, colors.primary, 0);

    set_shown(pin_box_, !request.pin.empty());
    const auto width = request.pin.empty() ? kWide : kRequestWidth;
    set_line(from_, request.from, width);
    set_line(summary_, request_summary(request), width);
    set_line(pin_label_, "Same PIN?", kPinWidth - 6);
    set_line(pin_, request.pin, kPinWidth - 6);

    std::string warning;
    if (!request.fits) {
        lv_obj_set_style_text_color(warning_, colors.error, 0);
        warning = "Not enough space: needs " + model::text::format_size(request.bytes) + ", " +
                  model::text::format_size(request.free_bytes) +
                  " free. Free some space or change the folder.";
    }
    else if (!session().network().lan) {
        lv_obj_set_style_text_color(warning_, colors.warning, 0);
        warning = "No shared Wi-Fi: if you accept, Wi-Fi, including SSH, will drop until the transfer ends.";
    }
    set_lines(warning_, warning, kWide, 2);
    set_lines(names_,
              request_names(request),
              width,
              warning.empty() ? 2 : 1,
              request.files.size() == 1 ? Cut::Middle : Cut::End);
    buttons_->show("Decline", request.fits ? "Accept" : "", session().button_focus(), colors);
}

// ---------------------------------------------------------------------------
// Result
// ---------------------------------------------------------------------------

void ResultScreen::build_content(lv_obj_t* content) {
    icon_ = make_label(content, icon_font(20));
    lv_obj_set_pos(icon_, 10, 4);
    title_ = make_label(content, bold_font(15));
    lv_obj_set_pos(title_, 36, 3);
    detail_ = make_label(content, regular_font(13));
    lv_obj_set_pos(detail_, 10, 30);

    files_ = std::make_unique<ListView>(content, assets(), kResultFileRows, 18);
    files_->build();
    lv_obj_set_y(files_->root(), 43);

    text_box_ = lv_obj_create(content);
    lv_obj_remove_style_all(text_box_);
    lv_obj_set_size(text_box_, kWide, kTextBoxHeight);
    lv_obj_set_pos(text_box_, 10, 26);
    lv_obj_set_style_radius(text_box_, view::kControlRadius, 0);
    lv_obj_set_style_border_width(text_box_, 1, 0);
    lv_obj_clear_flag(text_box_, LV_OBJ_FLAG_SCROLLABLE);
    text_ = make_label(text_box_, regular_font(13));
    lv_obj_set_width(text_, kWide - 14);
    scroll_hint_ = make_label(content, regular_font(10));
    lv_obj_align(scroll_hint_, LV_ALIGN_BOTTOM_RIGHT, -10, 1);
}

void ResultScreen::refresh(const view::ThemePalette& colors) {
    const auto& outcome = session().outcome();
    const bool has_text = outcome.text.has_value();
    const bool has_files = !has_text && !outcome.files.empty();
    const auto accent = tone_color(outcome.tone, colors);

    lv_label_set_text(icon_, tone_icon(outcome.tone));
    lv_obj_set_style_text_color(icon_, accent, 0);
    lv_obj_set_style_text_color(title_, colors.text, 0);
    set_line(title_, outcome.title, view::kScreenWidth - 46);

    lv_obj_set_style_text_color(detail_, has_files ? colors.text_muted : colors.text, 0);
    lv_obj_set_y(detail_, has_files ? 24 : 30);
    set_shown(detail_, !has_text);
    if (has_files) {
        set_line(detail_, "in " + outcome.folder, kWide, Cut::Middle);
    }
    else if (!has_text) {
        set_lines(detail_, outcome.detail, kWide, 4);
    }

    set_shown(files_->root(), has_files);
    if (has_files) {
        const auto count = outcome.files.size();
        view_model().limit_scroll(count - 1);
        files_->show(count, session().scroll(), colors, [&](std::size_t index) {
            ListItem item;
            item.icon = view::ICON_FILE;
            item.text = outcome.files[index];
            item.cut = Cut::Middle;
            return item;
        });
    }

    set_shown(text_box_, has_text);
    set_shown(scroll_hint_, false);
    if (!has_text) {
        return;
    }
    lv_obj_set_style_border_color(text_box_, colors.edge, 0);
    lv_obj_set_style_text_color(text_, colors.text, 0);
    if (*outcome.text != lv_label_get_text(text_)) {
        lv_label_set_text(text_, outcome.text->c_str());
    }
    const auto* font = lv_obj_get_style_text_font(text_, LV_PART_MAIN);
    const auto line = lv_font_get_line_height(font);
    lv_point_t size{};
    lv_text_get_size(&size, outcome.text->c_str(), font, 0, 0, kWide - 14, LV_TEXT_FLAG_NONE);
    const auto lines = size.y / line;
    const auto shown = (kTextBoxHeight - 6) / line;
    const auto last = std::max<int32_t>(0, lines - shown);
    view_model().limit_scroll(static_cast<std::size_t>(last));
    lv_obj_set_pos(text_, 6, 3 - static_cast<int32_t>(session().scroll()) * line);
    if (last > 0) {
        set_shown(scroll_hint_, true);
        lv_obj_set_style_text_color(scroll_hint_, colors.text_muted, 0);
        set_line(scroll_hint_,
                 "F/X scroll   line " + std::to_string(session().scroll() + 1) + " of " +
                     std::to_string(lines),
                 kWide);
    }
}

} // namespace screen
