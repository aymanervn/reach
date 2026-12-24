#ifndef REACH_FEATURES_NOTIFICATION_LIST_INTERNAL_H
#define REACH_FEATURES_NOTIFICATION_LIST_INTERNAL_H

#include "reach/core/render_commands.h"
#include "reach/core/theme.h"
#include "reach/features/common/scroll_view.h"
#include "reach/features/notification_list.h"
#include "reach/ports/text_measure.h"

#ifdef __cplusplus
extern "C"
{
#endif

#define REACH_NOTIFICATION_LIST_ROW_CAPACITY (REACH_NOTIFICATION_LIST_CAPACITY * 2)

    typedef enum reach_notification_list_row_kind
    {
        REACH_NOTIFICATION_LIST_ROW_APP = 0,
        REACH_NOTIFICATION_LIST_ROW_ITEM = 1,
        REACH_NOTIFICATION_LIST_ROW_MORE = 2
    } reach_notification_list_row_kind;

    typedef struct reach_notification_list_row
    {
        reach_notification_list_row_kind kind;
        uint64_t key;
        uint64_t app_key;
        uint32_t record_index;
        uint32_t hidden_count;
        uint32_t app_count;
        float y;
        float height;
    } reach_notification_list_row;

    typedef struct reach_notification_list_state
    {
        int32_t open;
        reach_notification_list_status status;
        uint32_t record_count;
        const reach_notification_list_row *rows;
        uint32_t row_count;
        float content_height;
        reach_rect_f32 bounds;
        reach_rect_f32 title;
        reach_rect_f32 clear_all;
        reach_rect_f32 viewport;
        reach_scroll_view scroll;
        uint64_t hovered_key;
        float notch_anchor_x;
        int32_t drop_direction;
        float scale;
    } reach_notification_list_state;

    typedef struct reach_notification_list_arrange_context
    {
        reach_rect_f32 monitor;
        reach_rect_f32 anchor_button;
        float bar_edge_y;
        float dpi_scale;
        int32_t drop_direction;
    } reach_notification_list_arrange_context;

    typedef struct reach_notification_list_render_context
    {
        const reach_theme *theme;
        int32_t icon_size_px;
        reach_text_measure_port text_measure;
    } reach_notification_list_render_context;

    const reach_notification_list_state *
    reach_notification_list_panel_state_ptr(const reach_notification_list_panel *panel);
    int32_t reach_notification_list_panel_is_open(const reach_notification_list_panel *panel);
    int32_t reach_notification_list_panel_set_open(reach_notification_list_panel *panel,
                                                   int32_t open);
    int32_t reach_notification_list_panel_expand(reach_notification_list_panel *panel,
                                                 uint64_t app_key);
    int32_t
    reach_notification_list_panel_arrange(reach_notification_list_panel *panel,
                                          const reach_notification_list_arrange_context *ctx);
    reach_result reach_notification_list_panel_append_render_commands(
        const reach_notification_list_panel *panel,
        const reach_notification_list_render_context *ctx,
        reach_render_command_buffer *out_commands);
    void reach_notification_list_panel_touch_icons(reach_notification_list_panel *panel,
                                                   int32_t icon_size_px);
    void reach_notification_list_panel_prefetch_icons(reach_notification_list_panel *panel,
                                                      int32_t icon_size_px);

#ifdef __cplusplus
}
#endif

#endif
