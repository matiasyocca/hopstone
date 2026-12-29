/*
 * SPDX-FileCopyrightText: 2026 Hopstone contributors
 *
 * SPDX-License-Identifier: GPL-3.0-only
 */

#pragma once

#include "base_widget.h"
#include "text_fit.h"
#include "theme.h"

#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace app {
class AssetManager;
}

namespace view::widgets {

struct ListItem {
    const char* icon{""};
    std::string text;
    std::string detail;
    Cut cut{Cut::End};
    Cut detail_cut{Cut::End};
    bool marked{false};
};

// A keyboard list. It draws only the rows on screen, so its cost does not grow with the folder.
class ListView : public BaseWidgets {
public:
    ListView(lv_obj_t* parent, app::AssetManager& assets, int32_t rows, int32_t row_height);

    void build() override;
    void show(std::size_t count,
              std::size_t cursor,
              const ThemePalette& colors,
              const std::function<ListItem(std::size_t)>& item);

private:
    struct Row {
        lv_obj_t* box{nullptr};
        lv_obj_t* tile{nullptr};
        lv_obj_t* icon{nullptr};
        lv_obj_t* text{nullptr};
        lv_obj_t* detail{nullptr};
    };

    app::AssetManager& assets_;
    int32_t row_height_;
    std::vector<Row> rows_;
    const lv_font_t* text_font_{nullptr};
    const lv_font_t* marked_font_{nullptr};
    lv_obj_t* scrollbar_{nullptr};
};

} // namespace view::widgets
