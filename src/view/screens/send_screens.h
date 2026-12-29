/*
 * SPDX-FileCopyrightText: 2026 Hopstone contributors
 *
 * SPDX-License-Identifier: GPL-3.0-only
 */

#pragma once

#include "base_screen.h"
#include "button_row.h"
#include "list_view.h"

#include <memory>

namespace screen {

// Serves both the file chooser and the download folder chooser.
class FilesScreen : public BaseScreen {
public:
    using BaseScreen::BaseScreen;

private:
    void build_content(lv_obj_t* content) override;
    void refresh(const view::ThemePalette& colors) override;

    std::unique_ptr<view::widgets::ListView> list_;
    lv_obj_t* empty_{nullptr};
    lv_obj_t* status_{nullptr};
    lv_obj_t* keys_{nullptr};
};

class DevicesScreen : public BaseScreen {
public:
    using BaseScreen::BaseScreen;

private:
    void build_content(lv_obj_t* content) override;
    void refresh(const view::ThemePalette& colors) override;

    std::unique_ptr<view::widgets::ListView> list_;
    lv_obj_t* search_icon_{nullptr};
    lv_obj_t* search_title_{nullptr};
    lv_obj_t* search_tip_{nullptr};
    lv_obj_t* status_{nullptr};
    lv_obj_t* keys_{nullptr};
};

class WifiWarningScreen : public BaseScreen {
public:
    using BaseScreen::BaseScreen;

private:
    void build_content(lv_obj_t* content) override;
    void refresh(const view::ThemePalette& colors) override;

    lv_obj_t* icon_{nullptr};
    lv_obj_t* title_{nullptr};
    lv_obj_t* text_{nullptr};
    std::unique_ptr<view::widgets::ButtonRow> buttons_;
};

} // namespace screen
