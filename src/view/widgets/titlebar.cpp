/*
 * SPDX-FileCopyrightText: 2026 M5Stack Technology CO LTD
 *
 * SPDX-License-Identifier: MIT
 */

#include "titlebar.h"

#include <array>
#include <ctime>

#include "asset_manager.h"
#include "bindings.h"
#include "device_status.h"
#include "text_fit.h"
#include "theme.h"
#include "ui_const.h"

namespace view::widgets {
namespace {

constexpr uint32_t kDeviceRefreshTicks = 5;
constexpr int32_t kStatusWidth = 84;
constexpr int32_t kTitleX = 8;
constexpr int32_t kMarkSize = 12;
constexpr int32_t kMarkGap = 6;

const char* wifi_icon(int32_t strength_percent, bool connected) {
    if (!connected || strength_percent < 0) {
        return ICON_WIFI_NONE;
    }
    if (strength_percent < 35) {
        return ICON_WIFI_LOW;
    }
    if (strength_percent < 70) {
        return ICON_WIFI_MEDIUM;
    }
    return ICON_WIFI_HIGH;
}

const char* battery_icon(int32_t capacity_percent, bool charging) {
    if (charging) {
        return ICON_BAT_CHARGING;
    }
    if (capacity_percent >= 95) {
        return ICON_BAT_FULL;
    }
    if (capacity_percent >= 70) {
        return ICON_BAT_HIGH;
    }
    if (capacity_percent >= 35) {
        return ICON_BAT_MEDIUM;
    }
    if (capacity_percent >= 10) {
        return ICON_BAT_LOW;
    }
    return ICON_BAT_EMPTY;
}

void configure_label(lv_obj_t* label,
                     lv_subject_t* dark_mode_subject,
                     const lv_font_t* font,
                     int32_t width) {
    lv_obj_set_width(label, width);
    lv_obj_set_style_text_font(label, font, 0);
    lv_obj_set_style_text_align(label, LV_TEXT_ALIGN_CENTER, 0);
    reactive::bind_theme(label, dark_mode_subject, reactive::ThemeRole::TitleText);
}

// The mark on its 24-unit grid at half size: an h whose arch is the hop, and the stone where it lands.
lv_obj_t* make_mark(lv_obj_t* parent) {
    struct Part {
        int32_t x, y, width, height;
        uint32_t color;
        int32_t radius;
    };
    static constexpr std::array<Part, 5> kParts = {{
        {0, 0, 3, 12, color::light::kOnBrand, 0},
        {3, 3, 6, 3, color::light::kOnBrand, 0},
        {8, 4, 3, 3, color::light::kOnBrand, 0},
        {9, 5, 3, 3, color::light::kOnBrand, 0},
        {7, 9, 5, 3, color::light::kSelection, 1},
    }};
    auto* mark = lv_obj_create(parent);
    lv_obj_remove_style_all(mark);
    lv_obj_set_size(mark, kMarkSize, kMarkSize);
    lv_obj_clear_flag(mark, LV_OBJ_FLAG_SCROLLABLE);
    for (const auto& part : kParts) {
        auto* box = lv_obj_create(mark);
        lv_obj_remove_style_all(box);
        lv_obj_set_pos(box, part.x, part.y);
        lv_obj_set_size(box, part.width, part.height);
        lv_obj_set_style_bg_opa(box, LV_OPA_COVER, 0);
        lv_obj_set_style_bg_color(box, lv_color_hex(part.color), 0);
        lv_obj_set_style_radius(box, part.radius, 0);
    }
    return mark;
}

} // namespace

TitleBar::TitleBar(lv_obj_t* parent, viewmodel::AppViewModel& view_model, app::AssetManager& assets)
    : BaseWidgets(parent), view_model_(view_model), assets_(assets) {}

TitleBar::~TitleBar() {
    if (refresh_timer_) {
        lv_timer_delete(refresh_timer_);
        refresh_timer_ = nullptr;
    }
}

void TitleBar::build() {
    if (core_obj_) {
        return;
    }

    core_obj_ = lv_obj_create(parent_);
    lv_obj_remove_style_all(core_obj_);
    lv_obj_set_size(core_obj_, LV_PCT(100), kTitleBarHeight);
    lv_obj_align(core_obj_, LV_ALIGN_TOP_MID, 0, 0);
    lv_obj_clear_flag(core_obj_, LV_OBJ_FLAG_SCROLLABLE);
    reactive::bind_theme(core_obj_, view_model_.dark_mode_subject(), reactive::ThemeRole::Title);

    mark_ = make_mark(core_obj_);
    lv_obj_align(mark_, LV_ALIGN_LEFT_MID, kTitleX, 0);

    title_label_ = make_label(core_obj_, assets_.load_standard_font(14));
    lv_obj_align(title_label_, LV_ALIGN_LEFT_MID, kTitleX, 0);
    reactive::bind_theme(title_label_, view_model_.dark_mode_subject(), reactive::ThemeRole::TitleText);

    auto* status = lv_obj_create(core_obj_);
    lv_obj_remove_style_all(status);
    lv_obj_set_size(status, kStatusWidth, LV_PCT(100));
    lv_obj_align(status, LV_ALIGN_RIGHT_MID, -5, 0);
    lv_obj_set_flex_flow(status, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(status, LV_FLEX_ALIGN_END, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(status, 3, 0);
    lv_obj_clear_flag(status, LV_OBJ_FLAG_SCROLLABLE);

    const lv_font_t* icon_font = assets_.load_font("Phosphor-Fill.ttf", 16);
    if (!icon_font) {
        icon_font = &lv_font_montserrat_14;
    }
    const lv_font_t* status_font = assets_.load_standard_font(13, app::StandardFontWeight::Regular);
    wifi_label_ = lv_label_create(status);
    configure_label(wifi_label_, view_model_.dark_mode_subject(), icon_font, 18);
    battery_icon_label_ = lv_label_create(status);
    configure_label(battery_icon_label_, view_model_.dark_mode_subject(), icon_font, 18);
    time_label_ = lv_label_create(status);
    configure_label(time_label_, view_model_.dark_mode_subject(), status_font, 42);

    refresh_time();
    refresh_device_status();
    refresh_timer_ = lv_timer_create(refresh_timer_cb, 1000, this);
}

void TitleBar::refresh_time() {
    const std::time_t now = std::time(nullptr);
    std::tm local_time{};
#if defined(_WIN32)
    localtime_s(&local_time, &now);
#else
    localtime_r(&now, &local_time);
#endif
    std::array<char, 6> text{};
    std::strftime(text.data(), text.size(), "%H:%M", &local_time);
    lv_label_set_text(time_label_, text.data());
}

void TitleBar::refresh_device_status() {
    const auto status = platform::read_device_status();
    wifi_strength_ = status.wifi_strength_percent;
    lv_label_set_text(battery_icon_label_, battery_icon(status.battery_percent, status.battery_charging));
    set_shown(battery_icon_label_, status.battery_present);
}

void TitleBar::refresh(const ThemePalette& colors) {
    const auto& session = view_model_.session();
    // The mark goes with the app's name, so only on Home.
    const bool home = session.page() == model::Page::Home;
    const int32_t title_x = home ? kTitleX + kMarkSize + kMarkGap : kTitleX;
    set_shown(mark_, home);
    lv_obj_align(title_label_, LV_ALIGN_LEFT_MID, title_x, 0);
    // The start of a path is the part that can go; everything else reads from the left.
    const bool path = session.page() == model::Page::Files || session.page() == model::Page::Folder;
    set_line(title_label_, session.title(), kScreenWidth - kStatusWidth - 12 - title_x, path ? Cut::Start : Cut::End);

    // The engine's view of the network, so the icon cannot contradict the page below it.
    const bool connected = session.network().wifi.has_value();
    set_shown(wifi_label_, session.engine_state() == model::EngineState::Ready);
    lv_label_set_text(wifi_label_, wifi_icon(wifi_strength_ < 0 ? 100 : wifi_strength_, connected));
    lv_obj_set_style_text_color(wifi_label_, colors.on_brand, 0);
}

void TitleBar::refresh_timer_cb(lv_timer_t* timer) {
    auto* title_bar = static_cast<TitleBar*>(lv_timer_get_user_data(timer));
    if (!title_bar) {
        return;
    }
    title_bar->refresh_time();
    if (++title_bar->refresh_tick_ >= kDeviceRefreshTicks) {
        title_bar->refresh_tick_ = 0;
        title_bar->refresh_device_status();
    }
}

} // namespace view::widgets
