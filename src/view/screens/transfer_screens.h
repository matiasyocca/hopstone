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

class TransferScreen : public BaseScreen {
public:
    using BaseScreen::BaseScreen;

private:
    void build_content(lv_obj_t* content) override;
    void refresh(const view::ThemePalette& colors) override;

    lv_obj_t* peer_{nullptr};
    lv_obj_t* files_{nullptr};
    lv_obj_t* headline_{nullptr};
    lv_obj_t* pin_{nullptr};
    lv_obj_t* note_{nullptr};
    lv_obj_t* percent_{nullptr};
    lv_obj_t* speed_{nullptr};
    lv_obj_t* remaining_{nullptr};
    lv_obj_t* bar_{nullptr};
    lv_obj_t* amount_{nullptr};
};

class ReceiveScreen : public BaseScreen {
public:
    using BaseScreen::BaseScreen;

private:
    void build_content(lv_obj_t* content) override;
    void refresh(const view::ThemePalette& colors) override;

    lv_obj_t* icon_{nullptr};
    lv_obj_t* title_{nullptr};
    lv_obj_t* name_{nullptr};
    lv_obj_t* tip_{nullptr};
    lv_obj_t* folder_{nullptr};
};

class RequestScreen : public BaseScreen {
public:
    using BaseScreen::BaseScreen;

private:
    void build_content(lv_obj_t* content) override;
    void refresh(const view::ThemePalette& colors) override;

    lv_obj_t* from_{nullptr};
    lv_obj_t* summary_{nullptr};
    lv_obj_t* names_{nullptr};
    lv_obj_t* warning_{nullptr};
    lv_obj_t* pin_box_{nullptr};
    lv_obj_t* pin_label_{nullptr};
    lv_obj_t* pin_{nullptr};
    std::unique_ptr<view::widgets::ButtonRow> buttons_;
};

class ResultScreen : public BaseScreen {
public:
    using BaseScreen::BaseScreen;

private:
    void build_content(lv_obj_t* content) override;
    void refresh(const view::ThemePalette& colors) override;

    lv_obj_t* icon_{nullptr};
    lv_obj_t* title_{nullptr};
    lv_obj_t* detail_{nullptr};
    lv_obj_t* text_box_{nullptr};
    lv_obj_t* text_{nullptr};
    lv_obj_t* scroll_hint_{nullptr};
    std::unique_ptr<view::widgets::ListView> files_;
};

} // namespace screen
