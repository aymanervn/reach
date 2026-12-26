#ifndef REACH_FEATURES_STAGE_H
#define REACH_FEATURES_STAGE_H

#include <stddef.h>
#include <stdint.h>

#include "reach/core/geometry.h"
#include "reach/core/limits.h"
#include "reach/services/window_tracking.h"
#include "reach/services/icon_service.h"
#include "reach/services/app_control.h"
#include "reach/services/wallpaper_tone.h"
#include "reach/features/common/display_environment.h"
#include "reach/core/render_commands.h"
#include "reach/core/theme.h"
#include "reach/ports/text_measure.h"
#include "reach/core/ui_events.h"
#include "reach/features/feature_capsule.h"
#include "reach/features/feature_contract.h"
#include "reach/support/util.h"

#ifdef __cplusplus
extern "C"
{
#endif

    typedef struct reach_stage reach_stage;

    typedef struct reach_stage_routes
    {
        void *user;
        void (*desktop_hidden)(void *user, int32_t hidden);
    } reach_stage_routes;

    reach_result reach_stage_create(reach_stage **out_stage);
    void reach_stage_destroy(reach_stage *stage);
    void reach_stage_attach_services(reach_stage *stage, reach_window_tracking *windows,
                                     reach_icon_service *icons, reach_app_control *apps);
    void reach_stage_attach_wallpaper_tone(reach_stage *stage,
                                           reach_wallpaper_tone_service *wallpaper_tone);
    void reach_stage_set_routes(reach_stage *stage, const reach_stage_routes *routes);
    void reach_stage_force_close(reach_stage *stage);
    const reach_feature_capsule_ops *reach_stage_capsule_ops(void);
    const reach_ui_event_type *reach_stage_open_events(size_t *out_count);
    const reach_ui_event_type *reach_stage_close_events(size_t *out_count);
    const reach_feature_control_ops *reach_stage_control_ops(void);
    const reach_feature_surface_ops *reach_stage_surface_ops(void);
    reach_surface_traits reach_stage_surface_traits(void);

#ifdef __cplusplus
}
#endif

#endif
