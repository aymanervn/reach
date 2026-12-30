#ifndef REACH_FEATURES_WORKSPACE_SLIDE_INTERNAL_H
#define REACH_FEATURES_WORKSPACE_SLIDE_INTERNAL_H

#include "reach/core/theme.h"
#include "reach/features/workspace_slide.h"

#ifdef __cplusplus
extern "C"
{
#endif

    typedef enum reach_workspace_slide_cover
    {
        REACH_WORKSPACE_SLIDE_DECLINED = 0,
        REACH_WORKSPACE_SLIDE_READY = 1,
        REACH_WORKSPACE_SLIDE_PENDING = 2
    } reach_workspace_slide_cover;

    void reach_workspace_slide_set_display(reach_workspace_slide *slide,
                                           const reach_display_environment *display,
                                           reach_feature_tick_result *out);
    void reach_workspace_slide_set_animation_seconds(reach_workspace_slide *slide, float seconds);
    reach_workspace_slide_cover reach_workspace_slide_cover_switch(reach_workspace_slide *slide,
                                                                   reach_workspace_id target,
                                                                   int32_t direction);
    reach_workspace_slide_cover reach_workspace_slide_cover_edge(reach_workspace_slide *slide,
                                                                 int32_t direction);
    int32_t reach_workspace_slide_surface_hidden(reach_workspace_slide *slide);
    reach_result reach_workspace_slide_append_render_commands(const reach_workspace_slide *slide,
                                                              const reach_theme *theme,
                                                              reach_rect_f32 bounds,
                                                              reach_render_command_buffer *out);

#ifdef __cplusplus
}
#endif

#endif
