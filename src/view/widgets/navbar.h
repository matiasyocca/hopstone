/*
 * SPDX-FileCopyrightText: 2026 Hopstone contributors
 *
 * SPDX-License-Identifier: GPL-3.0-only
 */

#pragma once

#include "app_viewmodel.h"
#include "base_widget.h"
#include "theme.h"

#include <array>

namespace app {
class AssetManager;
}

namespace view::widgets {

// Shows what the keys 4 to 8, right below the screen, do on this page.
class NavBar : public BaseWidgets {
public:
    NavBar(lv_obj_t* parent, viewmodel::AppViewModel& view_model, app::AssetManager& assets);

    void build() override;
    void refresh(const ThemePalette& colors);

private:
    struct Slot {
        lv_obj_t* action{nullptr};
        lv_obj_t* key{nullptr};
    };

    viewmodel::AppViewModel& view_model_;
    app::AssetManager& assets_;
    std::array<Slot, 5> slots_{};
};

} // namespace view::widgets
