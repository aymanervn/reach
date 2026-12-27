#ifndef REACH_FEATURES_COMMON_NOTIFICATION_TEXT_H
#define REACH_FEATURES_COMMON_NOTIFICATION_TEXT_H

#include <stddef.h>
#include <stdint.h>

#include "reach/core/notification.h"
#include "reach/core/render_commands.h"
#include "reach/core/theme.h"
#include "reach/ports/text_measure.h"
#include "reach/services/icon_service.h"
#include "reach/services/notifications.h"
#include "reach/services/window_tracking.h"

#ifdef __cplusplus
extern "C"
{
#endif

#define REACH_NOTIFICATION_BODY_LINE_COUNT 2

    typedef struct reach_notification_body
    {
        uint16_t lines[REACH_NOTIFICATION_BODY_LINE_COUNT][REACH_NOTIFICATION_LINE_CAPACITY];
        uint32_t line_count;
    } reach_notification_body;

    void reach_notification_clean_record(reach_notification_record *record);
    void reach_notification_format_age(int64_t created_unix_ms, uint16_t *out, size_t capacity);
    double reach_notification_next_age_change(int64_t created_unix_ms, double now_seconds);
    reach_result reach_notification_push_icon(reach_render_command_buffer *commands,
                                              const reach_icon_service *icons,
                                              const uint16_t *aumid, int32_t icon_size_px,
                                              reach_rect_f32 bounds, const reach_theme *theme);
    void reach_notification_prefetch_icon(reach_icon_service *icons, const uint16_t *aumid,
                                          int32_t icon_size_px);
    void reach_notification_touch_icon(reach_icon_service *icons, const uint16_t *aumid,
                                       int32_t icon_size_px);
    uint32_t reach_notification_wrap_body(const reach_notification_record *record,
                                          const reach_text_measure_port *measure, float text_size,
                                          float width, reach_notification_body *out);
    reach_result reach_notification_push_text(reach_render_command_buffer *commands,
                                              reach_rect_f32 rect, const uint16_t *text, float size,
                                              int32_t weight, int32_t alignment, reach_color color);
    reach_result reach_notification_push_close_glyph(reach_render_command_buffer *commands,
                                                     reach_rect_f32 bounds, float glyph_size,
                                                     const reach_theme *theme);
    reach_result reach_notification_push_close(reach_render_command_buffer *commands,
                                               reach_rect_f32 bounds, float radius,
                                               float glyph_size, const reach_theme *theme);
    uintptr_t reach_notification_find_window(reach_notification_service *notifications,
                                             const reach_window_tracking *windows,
                                             const uint16_t *aumid);

#ifdef __cplusplus
}
#endif

#endif
