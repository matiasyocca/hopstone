/*
 * SPDX-FileCopyrightText: 2026 M5Stack Technology CO LTD
 *
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include "base_widget.h"
#include "session.h"

#include <array>

namespace app {
class AssetManager;
}

namespace viewmodel {
class AppViewModel;
}

namespace view::widgets {

class HelpPopup : public BaseWidgets {
public:
    HelpPopup(lv_obj_t* parent,
              viewmodel::AppViewModel& view_model,
              app::AssetManager& assets);

    void build() override;
    void show(model::Page page);
    void hide();
    bool visible() const;

private:
    struct RowWidgets {
        lv_obj_t* row{nullptr};
        lv_obj_t* key{nullptr};
        lv_obj_t* action{nullptr};
    };

    void update_rows(model::Page page);
    void apply_theme();
    static void theme_observer_cb(lv_observer_t* observer, lv_subject_t* subject);

    viewmodel::AppViewModel& view_model_;
    app::AssetManager& assets_;
    lv_obj_t* panel_{nullptr};
    lv_obj_t* title_{nullptr};
    lv_obj_t* footer_{nullptr};
    std::array<RowWidgets, 5> rows_{};
};

} // namespace view::widgets
