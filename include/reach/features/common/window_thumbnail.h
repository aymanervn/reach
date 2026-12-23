#ifndef REACH_FEATURES_COMMON_WINDOW_THUMBNAIL_H
#define REACH_FEATURES_COMMON_WINDOW_THUMBNAIL_H

#include "reach/core/render_commands.h"
#include "reach/support/motion.h"

#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

    typedef struct reach_window_thumbnail
    {
        uintptr_t window;
        uint64_t icon_id;
        reach_color placeholder;
        reach_rect_f32 content;
        reach_rect_f32 source_screen;
        int32_t source_whole;
        int32_t frozen;
    } reach_window_thumbnail;

    reach_result reach_render_group_round_clip(reach_render_group *group, reach_rect_f32 container,
                                               float content_width, float content_height,
                                               float radius);
    reach_result reach_window_thumbnail_push(reach_render_command_buffer *commands,
                                             const reach_render_group *group,
                                             const reach_window_thumbnail *thumbnail);

#ifdef __cplusplus
}
#endif

#endif
