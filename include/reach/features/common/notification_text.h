#ifndef REACH_FEATURES_COMMON_NOTIFICATION_TEXT_H
#define REACH_FEATURES_COMMON_NOTIFICATION_TEXT_H

#include <stddef.h>
#include <stdint.h>

#include "reach/core/notification.h"
#include "reach/core/render_commands.h"
#include "reach/core/theme.h"
#include "reach/services/icon_service.h"
#include "reach/services/notifications.h"
#include "reach/services/window_tracking.h"

#ifdef __cplusplus
extern "C"
{
#endif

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
    uintptr_t reach_notification_find_window(reach_notification_service *notifications,
                                             const reach_window_tracking *windows,
                                             const uint16_t *aumid);

#ifdef __cplusplus
}
#endif

#endif
