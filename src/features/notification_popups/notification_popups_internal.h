#ifndef REACH_FEATURES_NOTIFICATION_POPUPS_INTERNAL_H
#define REACH_FEATURES_NOTIFICATION_POPUPS_INTERNAL_H

#include "reach/core/notification.h"
#include "reach/core/render_commands.h"
#include "reach/core/theme.h"
#include "reach/features/notification_popups.h"
#include "reach/ports/text_measure.h"
#include "reach/support/motion.h"

#ifdef __cplusplus
extern "C"
{
#endif

#define REACH_NOTIFICATION_POPUPS_CARD_CAPACITY 3
#define REACH_NOTIFICATION_POPUPS_BODY_LINE_CAPACITY 2
#define REACH_NOTIFICATION_POPUPS_LABEL_CAPACITY 32

    typedef struct reach_notification_card_layout
    {
        reach_rect_f32 bounds;
        reach_rect_f32 close;
        reach_rect_f32 icon;
        reach_rect_f32 app_name;
        reach_rect_f32 time;
        reach_rect_f32 title;
        reach_rect_f32 body[REACH_NOTIFICATION_POPUPS_BODY_LINE_CAPACITY];
        reach_rect_f32 folded;
        uint32_t body_line_count;
        uint16_t body_text[REACH_NOTIFICATION_POPUPS_BODY_LINE_CAPACITY]
                          [REACH_NOTIFICATION_LINE_CAPACITY];
        uint16_t time_text[REACH_NOTIFICATION_POPUPS_LABEL_CAPACITY];
        uint16_t folded_text[REACH_NOTIFICATION_POPUPS_LABEL_CAPACITY];
    } reach_notification_card_layout;

    typedef struct reach_notification_card
    {
        reach_notification_record record;
        uint64_t render_id;
        double deadline_seconds;
        double time_refresh_seconds;
        double moved_seconds;
        int32_t hovered;
        reach_motion enter_progress;
        reach_motion exit_progress;
        reach_motion y;
        reach_notification_card_layout layout;
    } reach_notification_card;

    typedef struct reach_notification_popups_state
    {
        reach_notification_card cards[REACH_NOTIFICATION_POPUPS_CARD_CAPACITY];
        uint32_t card_count;
        uint32_t folded_count;
        reach_rect_f32 bounds;
        float scale;
    } reach_notification_popups_state;

    typedef struct reach_notification_popups_arrange_context
    {
        reach_rect_f32 monitor_bounds;
        float bar_edge_y;
        int32_t bar_edge_valid;
        float dpi_scale;
        reach_text_measure_port text_measure;
    } reach_notification_popups_arrange_context;

    typedef struct reach_notification_popups_render_context
    {
        const reach_theme *theme;
        int32_t icon_size_px;
    } reach_notification_popups_render_context;

    const reach_notification_popups_state *
    reach_notification_popups_state_ptr(const reach_notification_popups *popups);
    int32_t reach_notification_popups_set_enabled(reach_notification_popups *popups,
                                                  int32_t enabled);
    int32_t reach_notification_popups_set_monitor(reach_notification_popups *popups,
                                                  reach_rect_f32 monitor_bounds);
    int32_t reach_notification_popups_sync_windows(reach_notification_popups *popups);
    int32_t reach_notification_popups_set_hovered(reach_notification_popups *popups, uint32_t index,
                                                  int32_t hovered);
    void reach_notification_popups_touch_icons(reach_notification_popups *popups,
                                               int32_t icon_size_px);
    int32_t reach_notification_popups_arrange(reach_notification_popups *popups,
                                              const reach_notification_popups_arrange_context *ctx);
    reach_result reach_notification_popups_append_render_commands(
        const reach_notification_popups *popups,
        const reach_notification_popups_render_context *ctx,
        reach_render_command_buffer *out_commands);
    void reach_notification_popups_prefetch_icons(reach_notification_popups *popups,
                                                  int32_t icon_size_px);

#ifdef __cplusplus
}
#endif

#endif
