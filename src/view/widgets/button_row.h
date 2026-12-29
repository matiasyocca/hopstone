/*
 * SPDX-FileCopyrightText: 2026 Hopstone contributors
 *
 * SPDX-License-Identifier: GPL-3.0-only
 */

#pragma once

#include "base_widget.h"
#include "theme.h"

#include <array>
#include <cstddef>
#include <string>

namespace app {
class AssetManager;
}

namespace view::widgets {

// Two buttons side by side; the safe one is first and has the focus at the start.
class ButtonRow : public BaseWidgets {
public:
    ButtonRow(lv_obj_t* parent, app::AssetManager& assets);

    void build() override;
    // An empty second label hides that button.
    void
    show(const std::string& safe, const std::string& other, std::size_t focus, const ThemePalette& colors);

private:
    app::AssetManager& assets_;
    std::array<lv_obj_t*, 2> buttons_{};
    std::array<lv_obj_t*, 2> labels_{};
};

} // namespace view::widgets
