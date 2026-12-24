#ifndef REACH_FEATURES_WORKSPACE_SLIDE_H
#define REACH_FEATURES_WORKSPACE_SLIDE_H

#include "reach/core/render_commands.h"
#include "reach/features/common/display_environment.h"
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

    reach_result reach_workspace_slide_create(reach_workspace_slide **out_slide);
    void reach_workspace_slide_destroy(reach_workspace_slide *slide);
    const reach_feature_capsule_ops *reach_workspace_slide_capsule_ops(void);
    void reach_workspace_slide_attach_services(reach_workspace_slide *slide,
                                               reach_window_tracking *windows,
                                               reach_icon_service *icons);
    void reach_workspace_slide_force_close(reach_workspace_slide *slide);
    const reach_feature_control_ops *reach_workspace_slide_control_ops(void);
    const reach_feature_surface_ops *reach_workspace_slide_surface_ops(void);
    reach_surface_traits reach_workspace_slide_surface_traits(void);

#ifdef __cplusplus
}
#endif

#endif
