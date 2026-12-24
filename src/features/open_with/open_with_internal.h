#ifndef REACH_FEATURES_OPEN_WITH_INTERNAL_H
#define REACH_FEATURES_OPEN_WITH_INTERNAL_H

#include "reach/features/open_with.h"

#ifdef __cplusplus
extern "C"
{
#endif

    int32_t reach_open_with_set_open(reach_open_with *open_with, int32_t open);
    int32_t reach_open_with_arrange(reach_open_with *open_with, const reach_theme *theme,
                                    reach_rect_f32 monitor_bounds, float dpi_scale);
    reach_result reach_open_with_append_render_commands(reach_open_with *open_with,
                                                        const reach_theme *theme, float dpi_scale,
                                                        reach_render_command_buffer *out_commands);

#ifdef __cplusplus
}
#endif

#endif
