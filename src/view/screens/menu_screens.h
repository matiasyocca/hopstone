/*
 * SPDX-FileCopyrightText: 2026 Hopstone contributors
 *
 * SPDX-License-Identifier: GPL-3.0-only
 */

#pragma once

#include "base_screen.h"
#include "list_view.h"

#include <memory>

namespace screen {

class HomeScreen : public BaseScreen {
public:
    using BaseScreen::BaseScreen;

private:
    void build_content(lv_obj_t* content) override;
    void refresh(const view::ThemePalette& colors) override;

    std::unique_ptr<view::widgets::ListView> list_;
    lv_obj_t* wifi_icon_{nullptr};
    lv_obj_t* wifi_text_{nullptr};
    lv_obj_t* bluetooth_icon_{nullptr};
    lv_obj_t* bluetooth_text_{nullptr};
};

class SettingsScreen : public BaseScreen {
public:
    using BaseScreen::BaseScreen;

private:
    void build_content(lv_obj_t* content) override;
    void refresh(const view::ThemePalette& colors) override;

    std::unique_ptr<view::widgets::ListView> list_;
    lv_obj_t* note_{nullptr};
};

class EditNameScreen : public BaseScreen {
public:
    using BaseScreen::BaseScreen;

private:
    void build_content(lv_obj_t* content) override;
    void refresh(const view::ThemePalette& colors) override;

    lv_obj_t* box_{nullptr};
    lv_obj_t* text_{nullptr};
    lv_obj_t* caret_{nullptr};
    lv_obj_t* note_{nullptr};
    lv_obj_t* count_{nullptr};
};

class EngineDownScreen : public BaseScreen {
public:
    using BaseScreen::BaseScreen;

private:
    void build_content(lv_obj_t* content) override;
    void refresh(const view::ThemePalette& colors) override;

    lv_obj_t* icon_{nullptr};
    lv_obj_t* message_{nullptr};
    lv_obj_t* log_{nullptr};
};

} // namespace screen
