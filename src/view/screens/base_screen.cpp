/*
 * SPDX-FileCopyrightText: 2026 M5Stack Technology CO LTD
 *
 * SPDX-License-Identifier: MIT
 */

#include "base_screen.h"

#include "bindings.h"

namespace screen {

BaseScreen::BaseScreen(viewmodel::AppViewModel& view_model, app::AssetManager& assets)
    : view_model_(view_model), assets_(assets), page_(view_model.current_page()) {}

BaseScreen::~BaseScreen() {
    title_bar_.reset();
    nav_bar_.reset();

    if (root_ && lv_obj_is_valid(root_)) {
        lv_obj_delete(root_);
    }
}

void BaseScreen::init() {
    if (root_) {
        return;
    }

    root_ = lv_obj_create(nullptr);
    lv_obj_remove_style_all(root_);
    lv_obj_clear_flag(root_, LV_OBJ_FLAG_SCROLLABLE);

    lv_obj_set_size(root_, view::kScreenWidth, view::kScreenHeight);
    reactive::bind_theme(root_, view_model_.dark_mode_subject(), reactive::ThemeRole::Screen);

    title_bar_ = std::make_unique<view::widgets::TitleBar>(root_, view_model_, assets_);
    title_bar_->build();

    nav_bar_ = std::make_unique<view::widgets::NavBar>(root_, view_model_, assets_);
    nav_bar_->build();

    content_ = lv_obj_create(root_);
    lv_obj_remove_style_all(content_);
    lv_obj_set_size(content_, LV_PCT(100), view::kContentHeight);
    lv_obj_align(content_, LV_ALIGN_TOP_MID, 0, view::kTitleBarHeight);
    lv_obj_clear_flag(content_, LV_OBJ_FLAG_SCROLLABLE);
    reactive::bind_theme(content_, view_model_.dark_mode_subject(), reactive::ThemeRole::Surface);

    build_content(content_);
    // Adding the observer also draws the first state.
    reactive::observe_obj(root_, view_model_.revision_subject(), revision_observer, this);
}

lv_obj_t* BaseScreen::root() const {
    return root_;
}

const model::Session& BaseScreen::session() const {
    return view_model_.session();
}

viewmodel::AppViewModel& BaseScreen::view_model() {
    return view_model_;
}

app::AssetManager& BaseScreen::assets() {
    return assets_;
}

const lv_font_t* BaseScreen::icon_font(uint32_t size) {
    const auto* font = assets_.load_font("Phosphor-Fill.ttf", size);
    return font ? font : LV_FONT_DEFAULT;
}

const lv_font_t* BaseScreen::regular_font(uint32_t size) {
    return assets_.load_standard_font(size, app::StandardFontWeight::Regular);
}

const lv_font_t* BaseScreen::bold_font(uint32_t size) {
    return assets_.load_standard_font(size);
}

void BaseScreen::refresh_all() {
    // Screen switches are deferred, so an old screen can still hear about the next page's state.
    if (view_model_.current_page() != page_) {
        return;
    }
    const auto colors = view::palette(view_model_.is_dark_mode());
    title_bar_->refresh(colors);
    nav_bar_->refresh(colors);
    refresh(colors);
}

void BaseScreen::revision_observer(lv_observer_t* observer, lv_subject_t*) {
    auto* screen = static_cast<BaseScreen*>(lv_observer_get_user_data(observer));
    if (screen) {
        screen->refresh_all();
    }
}

} // namespace screen
