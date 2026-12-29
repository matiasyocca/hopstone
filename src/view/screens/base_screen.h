/*
 * SPDX-FileCopyrightText: 2026 M5Stack Technology CO LTD
 *
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include "app_viewmodel.h"
#include "asset_manager.h"
#include "navbar.h"
#include "session.h"
#include "theme.h"
#include "titlebar.h"
#include "lvgl.h"

#include <memory>

namespace screen {

class BaseScreen {
public:
    BaseScreen(viewmodel::AppViewModel& view_model, app::AssetManager& assets);
    virtual ~BaseScreen();

    BaseScreen(const BaseScreen&) = delete;
    BaseScreen& operator=(const BaseScreen&) = delete;

    void init();
    lv_obj_t* root() const;

protected:
    virtual void build_content(lv_obj_t* content) = 0;
    // Draws the current state. Runs once after build_content and after every change.
    virtual void refresh(const view::ThemePalette& colors) = 0;

    const model::Session& session() const;
    viewmodel::AppViewModel& view_model();
    app::AssetManager& assets();
    const lv_font_t* icon_font(uint32_t size);
    const lv_font_t* regular_font(uint32_t size);
    const lv_font_t* bold_font(uint32_t size);

private:
    void refresh_all();
    static void revision_observer(lv_observer_t* observer, lv_subject_t* subject);

    viewmodel::AppViewModel& view_model_;
    app::AssetManager& assets_;
    model::Page page_;
    lv_obj_t* root_{nullptr};
    lv_obj_t* content_{nullptr};
    std::unique_ptr<view::widgets::TitleBar> title_bar_;
    std::unique_ptr<view::widgets::NavBar> nav_bar_;
};

} // namespace screen
