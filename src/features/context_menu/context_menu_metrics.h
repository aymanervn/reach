#ifndef REACH_FEATURES_CONTEXT_MENU_METRICS_H
#define REACH_FEATURES_CONTEXT_MENU_METRICS_H

#include "reach/core/typography.h"

static constexpr float reach_context_menu_screen_margin = 8.0f;
static constexpr float reach_context_menu_label_text_size = REACH_TEXT_SIZE_SMALL;
static constexpr float reach_context_menu_text_size = REACH_TEXT_SIZE_SMALL;
static constexpr float reach_context_menu_shortcut_text_size = REACH_TEXT_SIZE_SMALL;
static constexpr float reach_context_menu_shortcut_icon_size = REACH_TEXT_SIZE_XSMALL;
static constexpr float reach_context_menu_shortcut_part_gap = 4.0f;
static constexpr float reach_context_menu_shortcut_gap = 24.0f;
static constexpr float reach_context_menu_label_height = 14.0f;
static constexpr float reach_context_menu_label_padding_x = 8.0f;
static constexpr float reach_context_menu_label_padding_y = 4.8f;
static constexpr float reach_context_menu_preview_padding = reach_context_menu_label_padding_y;
static constexpr float reach_context_menu_row_height = 28.0f;
static constexpr float reach_context_menu_padding = 5.0f;
static constexpr float reach_context_menu_item_inset = 10.0f;
static constexpr float reach_context_menu_icon_size = 15.0f;
static constexpr float reach_context_menu_icon_gap = 8.0f;
static constexpr float reach_context_menu_icon_text_inset =
    reach_context_menu_item_inset + reach_context_menu_icon_size + reach_context_menu_icon_gap;
static constexpr float reach_context_menu_separator_gap = 10.0f;
static constexpr float reach_context_menu_submenu_room = 240.0f;
static constexpr float reach_context_menu_pointer_min_width = 188.0f;
static constexpr float reach_context_menu_submenu_min_width = 160.0f;
static constexpr float reach_context_menu_power_width_ratio = 1.15f;
static constexpr float reach_context_menu_power_anchor_ratio = 0.72f;
static constexpr float reach_context_menu_item_anchor_ratio = 0.30f;
static constexpr float reach_context_menu_aim_progress = 2.0f;
static constexpr double reach_context_menu_aim_hold_seconds = 0.2;
static constexpr double reach_context_menu_aim_heading_seconds = 0.08;
static constexpr double reach_context_menu_aim_sample_seconds = 0.008;
static constexpr size_t reach_context_menu_aim_sample_count = 12;

#endif
