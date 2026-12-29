/*
 * SPDX-FileCopyrightText: 2026 M5Stack Technology CO LTD
 *
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include "app_viewmodel.h"
#include "asset_manager.h"
#include "base_screen.h"
#include "lvgl.h"

#include <memory>
#include <optional>

namespace app {

class ScreenManager {
public:
    ScreenManager(viewmodel::AppViewModel& view_model, AssetManager& assets);
    ~ScreenManager();

    ScreenManager(const ScreenManager&) = delete;
    ScreenManager& operator=(const ScreenManager&) = delete;

    void start();
    void request_page_switch();
    void flush_page_switch();

private:
    std::unique_ptr<screen::BaseScreen> make_screen(model::Page page);

    viewmodel::AppViewModel& view_model_;
    AssetManager& assets_;
    std::unique_ptr<screen::BaseScreen> current_screen_;
    lv_observer_t* page_observer_ = nullptr;
    std::optional<model::Page> loaded_page_;
    bool page_switch_scheduled_ = false;
};

} // namespace app
