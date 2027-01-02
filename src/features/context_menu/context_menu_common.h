#ifndef REACH_FEATURES_CONTEXT_MENU_COMMON_H
#define REACH_FEATURES_CONTEXT_MENU_COMMON_H

#include <vector>
#include <memory>
#include "context_menu_metrics.h"
#include "context_menu_internal.h"
#include "reach/features/common/pressable.h"

typedef struct reach_context_menu_render_input
{
    const reach_theme *theme;
    reach_rect_f32 bounds;
    reach_rect_f32 item_viewport;
    const reach_rect_f32 *item_slots;
    const uint32_t *item_commands;
    const uint32_t *item_icon_ids;
    size_t item_count;
    size_t hovered_index;
    float notch_center_x;
    int32_t notch_side;
    int32_t top_bar_dropdown;
    int32_t at_pointer;
    float dpi_scale;
    int32_t text_alignment_leading;
    reach_text_measure_port text_measure;
} reach_context_menu_render_input;

typedef struct reach_context_menu_shortcut
{
    const uint16_t *prefix;
    uint32_t icon_id;
    const uint16_t *suffix;
} reach_context_menu_shortcut;

reach_result reach_context_menu_build_render_commands(const reach_context_menu_render_input *input,
                                                      reach_render_command_buffer *out_commands);

typedef struct reach_context_menu_hit_result
{
    int32_t hit;
    size_t index;
} reach_context_menu_hit_result;

typedef struct reach_context_menu_action
{
    uint32_t command;
} reach_context_menu_action;

reach_context_menu_hit_result reach_context_menu_hit_test_items(const reach_rect_f32 *item_slots,
                                                                size_t item_count, int32_t x,
                                                                int32_t y);
reach_context_menu_hit_result
reach_context_menu_hit_test_close_buttons(const reach_context_menu *menu, int32_t x, int32_t y);
int32_t reach_context_menu_set_hovered(reach_context_menu *menu, size_t index);
int32_t reach_context_menu_set_close_hovered(reach_context_menu *menu, size_t index);
void reach_context_menu_sync_sampled_state(reach_context_menu *menu);

typedef struct reach_context_menu_preview_card
{
    reach_window_id window;
    size_t index;
    float slot_width;
    float height;
    float header_height;
    float thumb_height;
    float thumb_x;
    float thumb_y;
    float source_width;
    float source_height;
    reach_rect_f32 close_local;
    reach_rect_motion motion;
    reach_motion size;
    uint64_t render_id;
    int32_t live;
} reach_context_menu_preview_card;

typedef struct reach_context_menu_preview_placement
{
    reach_window_id window;
    size_t index;
    reach_rect_f32 preview;
    reach_rect_f32 close;
    int32_t live;
} reach_context_menu_preview_placement;

typedef struct reach_context_menu_preview_layout
{
    std::vector<reach_context_menu_preview_card> cards;
    size_t count;
    size_t page_start;
    size_t prev_start;
    size_t next_start;
    int32_t paginated;
    float nav_size;
    float nav_gap;
    reach_rect_motion body;
    reach_rect_motion viewport;
    reach_rect_f32 envelope;
    reach_rect_f32 body_envelope;
    reach_motion notch;
    float header_y;
    float border;
    float card_scale;
    reach_motion card_size;
    int32_t label_mode;
    float label_width;
    float label_height;
} reach_context_menu_preview_layout;

typedef struct reach_context_menu_preview_origin
{
    reach_window_id window;
    float screen_x;
} reach_context_menu_preview_origin;

typedef struct reach_context_menu_closing_window
{
    reach_window_id window;
    double closed_seconds;
} reach_context_menu_closing_window;

typedef struct reach_context_menu_aim_sample
{
    float x;
    float y;
    double seconds;
} reach_context_menu_aim_sample;

typedef struct reach_context_menu_aim
{
    reach_context_menu_aim_sample samples[reach_context_menu_aim_sample_count];
    size_t sample_count;
    reach_context_menu_aim_sample pointer;
    float popup_distance;
    float anchor_distance;
    double deadline;
} reach_context_menu_aim;

struct reach_context_menu
{
    reach_context_menu_state state;
    reach_context_menu_state submenu;
    size_t submenu_row;
    float left_room;
    size_t held_row;
    reach_motion width;
    int32_t layout_initialized;
    int32_t layout_cleanup_pending;
    uint64_t next_card_id = UINT64_C(0x10000);
    reach_motion hover;
    reach_motion close_hover;
    reach_motion reflow;
    reach_feature_transition popup_transition;
    reach_pressable pressable;
    uint64_t pressable_identity;
    reach_menu_request request;
    std::vector<uintptr_t> request_windows;
    std::vector<reach_rect_f32> slots;
    std::vector<reach_rect_f32> submenu_slots;
    std::vector<uintptr_t> preview_windows;
    using title = uint16_t[REACH_MENU_TEXT_CAPACITY];
    std::unique_ptr<title[]> titles;
    size_t title_capacity;
    float hover_margin;
    reach_context_menu_routes routes;
    reach_context_menu_aim aim;
    reach_window_tracking *windows;
    reach_icon_service *icons;
    reach_context_menu_preview_layout previews;
    reach_context_menu_open_context preview_context;
    size_t preview_generation;
    size_t preview_page_start;
    int32_t nav_hovered;
    std::vector<reach_context_menu_preview_origin> preview_origins;
    size_t preview_origin_count;
    std::vector<reach_context_menu_closing_window> closing_windows;
};

reach_context_menu_preview_placement
reach_context_menu_preview_card_at(const reach_context_menu *menu, size_t index,
                                   double now_seconds);
void reach_context_menu_preview_nav_at(const reach_context_menu *menu, double now_seconds,
                                       reach_rect_f32 *out_prev, reach_rect_f32 *out_next);
int32_t reach_context_menu_hit_test_nav(const reach_context_menu *menu, int32_t x, int32_t y);
reach_context_menu_hit_result reach_context_menu_hit_test_menu_items(const reach_context_menu *menu,
                                                                     int32_t x, int32_t y);

void reach_context_menu_stop_preview_reflow(reach_context_menu *menu);
void reach_context_menu_reset_preview_layout(reach_context_menu *menu);
void reach_context_menu_anchor_presentation(reach_context_menu *menu);

reach_rect_f32 reach_context_menu_surface_bounds(const reach_context_menu *menu);
int32_t reach_context_menu_heads_for_submenu(reach_context_menu *menu, float x, float y);

static inline int32_t reach_context_menu_opens_submenu(uint32_t command)
{
    return command == REACH_CONTEXT_MENU_COMMAND_DESKTOP_MORE ||
           command == REACH_CONTEXT_MENU_COMMAND_DESKTOP_SORT_BY ||
           command == REACH_CONTEXT_MENU_COMMAND_DESKTOP_ICON_SIZE;
}

static inline int32_t reach_context_menu_command_group(uint32_t command)
{
    switch (command)
    {
    case REACH_CONTEXT_MENU_COMMAND_SYSTEM_INFORMATION:
    case REACH_CONTEXT_MENU_COMMAND_TASK_MANAGER:
    case REACH_CONTEXT_MENU_COMMAND_DEVICE_MANAGER:
        return 1;
    case REACH_CONTEXT_MENU_COMMAND_REACH_SETTINGS:
    case REACH_CONTEXT_MENU_COMMAND_CONTROL_PANEL:
    case REACH_CONTEXT_MENU_COMMAND_ENVIRONMENT_VARIABLES:
    case REACH_CONTEXT_MENU_COMMAND_SERVICES:
        return 2;
    case REACH_CONTEXT_MENU_COMMAND_POWER_SLEEP:
    case REACH_CONTEXT_MENU_COMMAND_POWER_RESTART:
    case REACH_CONTEXT_MENU_COMMAND_POWER_SHUTDOWN:
        return 3;
    case REACH_CONTEXT_MENU_COMMAND_POWER_LOCK:
    case REACH_CONTEXT_MENU_COMMAND_POWER_SIGN_OUT:
        return 4;
    case REACH_CONTEXT_MENU_COMMAND_DESKTOP_OPEN:
    case REACH_CONTEXT_MENU_COMMAND_DESKTOP_OPEN_WITH:
    case REACH_CONTEXT_MENU_COMMAND_DESKTOP_SET_WALLPAPER:
    case REACH_CONTEXT_MENU_COMMAND_DESKTOP_NEW_FOLDER:
    case REACH_CONTEXT_MENU_COMMAND_DESKTOP_NEW_FILE:
    case REACH_CONTEXT_MENU_COMMAND_DESKTOP_PASTE:
        return 5;
    case REACH_CONTEXT_MENU_COMMAND_DESKTOP_RECYCLE:
    case REACH_CONTEXT_MENU_COMMAND_DESKTOP_UNDO:
    case REACH_CONTEXT_MENU_COMMAND_DESKTOP_RUN_AS_ADMIN:
    case REACH_CONTEXT_MENU_COMMAND_DESKTOP_OPEN_LOCATION:
    case REACH_CONTEXT_MENU_COMMAND_DESKTOP_PRINT:
    case REACH_CONTEXT_MENU_COMMAND_EMPTY_RECYCLE_BIN:
        return 6;
    case REACH_CONTEXT_MENU_COMMAND_DESKTOP_PROPERTIES:
    case REACH_CONTEXT_MENU_COMMAND_DESKTOP_RENAME:
    case REACH_CONTEXT_MENU_COMMAND_DESKTOP_DUPLICATE:
    case REACH_CONTEXT_MENU_COMMAND_DESKTOP_COMPRESS:
    case REACH_CONTEXT_MENU_COMMAND_DESKTOP_CREATE_SHORTCUT:
    case REACH_CONTEXT_MENU_COMMAND_DESKTOP_COPY_PATH:
    case REACH_CONTEXT_MENU_COMMAND_DESKTOP_SORT_BY:
    case REACH_CONTEXT_MENU_COMMAND_DESKTOP_ICON_SIZE:
    case REACH_CONTEXT_MENU_COMMAND_DESKTOP_SORT_NAME:
    case REACH_CONTEXT_MENU_COMMAND_DESKTOP_SORT_TYPE:
    case REACH_CONTEXT_MENU_COMMAND_DESKTOP_SORT_SIZE:
    case REACH_CONTEXT_MENU_COMMAND_DESKTOP_SORT_DATE:
    case REACH_CONTEXT_MENU_COMMAND_DESKTOP_ICONS_SMALL:
    case REACH_CONTEXT_MENU_COMMAND_DESKTOP_ICONS_MEDIUM:
    case REACH_CONTEXT_MENU_COMMAND_DESKTOP_ICONS_LARGE:
        return 7;
    case REACH_CONTEXT_MENU_COMMAND_DESKTOP_ALIGN_RIGHT:
    case REACH_CONTEXT_MENU_COMMAND_DESKTOP_ALIGN_LEFT:
        return 10;
    case REACH_CONTEXT_MENU_COMMAND_DESKTOP_CUT:
    case REACH_CONTEXT_MENU_COMMAND_DESKTOP_COPY:
        return 8;
    case REACH_CONTEXT_MENU_COMMAND_DESKTOP_MORE:
        return 9;
    default:
        return 0;
    }
}

static inline int32_t reach_context_menu_separator_before(const uint32_t *commands, size_t index)
{
    if (commands == nullptr || index == 0)
        return 0;
    int32_t group = reach_context_menu_command_group(commands[index]);
    int32_t previous = reach_context_menu_command_group(commands[index - 1]);
    return group != 0 && previous != 0 && group != previous;
}

static inline int32_t reach_context_menu_has_icons(const uint32_t *icon_ids, size_t count)
{
    for (size_t index = 0; icon_ids != nullptr && index < count; ++index)
    {
        if (icon_ids[index] != 0)
        {
            return 1;
        }
    }
    return 0;
}

reach_rect_f32 reach_context_menu_preview_bounds_at(const reach_context_menu *menu,
                                                    const reach_rect_motion *bounds, double now);
reach_result reach_context_menu_reflow_previews(reach_context_menu *menu,
                                                reach_context_menu_preview_layout *layout,
                                                double now, int32_t restart, int32_t cut);

int32_t reach_context_menu_arrange_previews(reach_context_menu *menu,
                                            const reach_context_menu_open_context *ctx);
int32_t reach_context_menu_settle_previews(reach_context_menu *menu);
int32_t reach_context_menu_command_shortcut(uint32_t command,
                                            reach_context_menu_shortcut *out_shortcut);
const uint16_t *reach_context_menu_preview_icon_path(const reach_context_menu *menu,
                                                     reach_window_id window);
reach_result reach_context_menu_render_previews(reach_context_menu *menu,
                                                const reach_context_menu_render_context *ctx,
                                                reach_render_command_buffer *out_commands);

#endif
