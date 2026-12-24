#ifndef REACH_FEATURES_WORKSPACE_SLIDE_H
#define REACH_FEATURES_WORKSPACE_SLIDE_H

#include "reach/core/render_commands.h"
#include "reach/core/display_environment.h"
#include "reach/core/workspace_id.h"
#include "reach/features/feature_capsule.h"
#include "reach/features/feature_contract.h"
#include "reach/services/icon_service.h"
#include "reach/services/window_tracking.h"

#ifdef __cplusplus
extern "C"
{
#endif

    typedef struct reach_workspace_slide reach_workspace_slide;

    typedef enum reach_workspace_slide_cover
    {
        REACH_WORKSPACE_SLIDE_DECLINED = 0,
        REACH_WORKSPACE_SLIDE_READY = 1,
        REACH_WORKSPACE_SLIDE_PENDING = 2
    } reach_workspace_slide_cover;

    reach_result reach_workspace_slide_create(reach_workspace_slide **out_slide);
    void reach_workspace_slide_destroy(reach_workspace_slide *slide);
    const reach_feature_capsule_ops *reach_workspace_slide_capsule_ops(void);

    void reach_workspace_slide_attach_services(reach_workspace_slide *slide,
                                               reach_window_tracking *windows,
                                               reach_icon_service *icons);
    void reach_workspace_slide_set_display(reach_workspace_slide *slide,
                                           const reach_display_environment *display);
    void reach_workspace_slide_set_animation_seconds(reach_workspace_slide *slide, float seconds);
    void reach_workspace_slide_set_desktop_layers(reach_workspace_slide *slide,
                                                  const reach_desktop_layer *layers, size_t count);
    void reach_workspace_slide_force_close(reach_workspace_slide *slide);

    reach_workspace_slide_cover reach_workspace_slide_cover_switch(reach_workspace_slide *slide,
                                                                   reach_workspace_id target,
                                                                   int32_t direction);
    reach_workspace_slide_cover reach_workspace_slide_cover_edge(reach_workspace_slide *slide,
                                                                 int32_t direction);
    int32_t reach_workspace_slide_surface_hidden(reach_workspace_slide *slide);

    reach_result reach_workspace_slide_append_render_commands(reach_workspace_slide *slide,
                                                              reach_rect_f32 bounds,
                                                              reach_render_command_buffer *out);

    const reach_feature_control_ops *reach_workspace_slide_control_ops(void);
    const reach_feature_surface_ops *reach_workspace_slide_surface_ops(void);

#ifdef __cplusplus
}
#endif

#endif
