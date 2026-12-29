/*
 * SPDX-FileCopyrightText: 2026 Hopstone contributors
 *
 * SPDX-License-Identifier: GPL-3.0-only
 */

#include "list_view.h"

#include "asset_manager.h"

#include <algorithm>

namespace view::widgets {
namespace {

constexpr int32_t kTileWidth = 24;
constexpr int32_t kTextX = 28;
constexpr int32_t kRightPadding = 10;
constexpr int32_t kGap = 8;
constexpr int32_t kMaxDetailWidth = 170;

} // namespace

ListView::ListView(lv_obj_t* parent, app::AssetManager& assets, int32_t rows, int32_t row_height)
    : BaseWidgets(parent), assets_(assets), row_height_(row_height), rows_(static_cast<std::size_t>(rows)) {
}

void ListView::build() {
    if (core_obj_) {
        return;
    }
    core_obj_ = lv_obj_create(parent_);
    lv_obj_remove_style_all(core_obj_);
    lv_obj_set_size(core_obj_, kScreenWidth, row_height_ * static_cast<int32_t>(rows_.size()));
    lv_obj_clear_flag(core_obj_, LV_OBJ_FLAG_SCROLLABLE);

    const auto* icon_font = assets_.load_font("Phosphor-Fill.ttf", 16);
    text_font_ = assets_.load_standard_font(14, app::StandardFontWeight::Regular);
    marked_font_ = assets_.load_standard_font(14);
    const auto* detail_font = assets_.load_standard_font(12, app::StandardFontWeight::Regular);
    int32_t y = 0;
    for (auto& row : rows_) {
        row.box = lv_obj_create(core_obj_);
        lv_obj_remove_style_all(row.box);
        lv_obj_set_size(row.box, kScreenWidth, row_height_);
        lv_obj_set_pos(row.box, 0, y);
        lv_obj_clear_flag(row.box, LV_OBJ_FLAG_SCROLLABLE);
        row.tile = lv_obj_create(row.box);
        lv_obj_remove_style_all(row.tile);
        lv_obj_set_size(row.tile, kTileWidth, row_height_);
        lv_obj_clear_flag(row.tile, LV_OBJ_FLAG_SCROLLABLE);
        row.icon = make_label(row.tile, icon_font ? icon_font : text_font_);
        lv_obj_center(row.icon);
        row.text = make_label(row.box, text_font_);
        lv_obj_align(row.text, LV_ALIGN_LEFT_MID, kTextX, 0);
        row.detail = make_label(row.box, detail_font);
        lv_obj_align(row.detail, LV_ALIGN_RIGHT_MID, -kRightPadding, 0);
        y += row_height_;
    }

    scrollbar_ = lv_obj_create(core_obj_);
    lv_obj_remove_style_all(scrollbar_);
    lv_obj_set_style_bg_opa(scrollbar_, LV_OPA_COVER, 0);
}

void ListView::show(std::size_t count,
                    std::size_t cursor,
                    const ThemePalette& colors,
                    const std::function<ListItem(std::size_t)>& item) {
    const auto visible = rows_.size();
    const auto last_top = count > visible ? count - visible : 0;
    const auto top = std::min(cursor > visible / 2 ? cursor - visible / 2 : 0, last_top);

    for (std::size_t position = 0; position < visible; ++position) {
        auto& row = rows_[position];
        const auto index = top + position;
        set_shown(row.box, index < count);
        if (index >= count) {
            continue;
        }
        const auto content = item(index);
        const bool focused = index == cursor;
        lv_obj_set_style_bg_color(row.box, colors.selection, 0);
        lv_obj_set_style_bg_opa(row.box, focused ? LV_OPA_COVER : LV_OPA_TRANSP, 0);

        lv_label_set_text(row.icon, content.icon);
        // The selection is too pale on white to show focus by itself, so the icon sits on a dark tile.
        lv_obj_set_style_bg_color(row.tile, colors.brand, 0);
        lv_obj_set_style_bg_opa(row.tile, focused ? LV_OPA_COVER : LV_OPA_TRANSP, 0);
        const auto plain = content.marked ? colors.primary : colors.text;
        const auto plain_icon = content.marked ? colors.primary : colors.text_muted;
        lv_obj_set_style_text_color(row.icon, focused ? colors.selection : plain_icon, 0);
        lv_obj_set_style_text_color(row.text, focused ? colors.on_selection : plain, 0);
        lv_obj_set_style_text_font(row.text, content.marked ? marked_font_ : text_font_, 0);
        lv_obj_set_style_text_color(row.detail, focused ? colors.on_selection : colors.text_muted, 0);

        set_line(row.detail, content.detail, kMaxDetailWidth, content.detail_cut);
        const auto* detail_font = lv_obj_get_style_text_font(row.detail, LV_PART_MAIN);
        const auto detail_width = text_width(lv_label_get_text(row.detail), detail_font);
        const auto taken = detail_width > 0 ? detail_width + kGap : 0;
        set_line(row.text, content.text, kScreenWidth - kTextX - kRightPadding - taken, content.cut);
    }

    set_shown(scrollbar_, count > visible);
    if (count > visible) {
        const auto height = lv_obj_get_style_height(core_obj_, LV_PART_MAIN);
        const auto bar =
            std::max<int32_t>(10, static_cast<int32_t>(static_cast<std::size_t>(height) * visible / count));
        lv_obj_set_size(scrollbar_, 3, bar);
        lv_obj_set_pos(scrollbar_,
                       kScreenWidth - 4,
                       static_cast<int32_t>(static_cast<std::size_t>(height - bar) * top / last_top));
        lv_obj_set_style_bg_color(scrollbar_, colors.edge, 0);
    }
}

} // namespace view::widgets
