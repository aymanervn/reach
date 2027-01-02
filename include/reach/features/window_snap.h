#ifndef REACH_FEATURES_WINDOW_SNAP_H
#define REACH_FEATURES_WINDOW_SNAP_H

#include "reach/features/common/menu_commands.h"
#include "reach/core/render_commands.h"
#include "reach/core/theme.h"
#include "reach/features/feature_capsule.h"
#include "reach/features/feature_contract.h"
#include "reach/core/window.h"
#include "reach/services/app_control.h"
#include "reach/services/icon_service.h"
#include "reach/services/window_layout.h"
#include "reach/services/window_tracking.h"

#ifdef __cplusplus
extern "C"
{
#endif

    typedef struct reach_window_snap reach_window_snap;

    typedef struct reach_window_snap_glass reach_window_snap_glass;

    typedef struct reach_window_snap_backing reach_window_snap_backing;

    typedef struct reach_window_snap_landing reach_window_snap_landing;

    typedef struct reach_window_snap_fill reach_window_snap_fill;

    typedef struct reach_window_snap_routes
    {
        void *user;
        void (*edge_menu)(void *user, const reach_menu_request *request);
        void (*layout_saved)(void *user);
        void (*snap_started)(void *user, reach_window_id window);
    } reach_window_snap_routes;

    reach_result reach_window_snap_create(reach_window_snap **out_snap);
    void reach_window_snap_destroy(reach_window_snap *snap);
    void reach_window_snap_attach_services(reach_window_snap *snap, reach_window_layout *layout,
                                           reach_window_tracking *windows, reach_app_control *apps,
                                           reach_icon_service *icons);
    void reach_window_snap_set_routes(reach_window_snap *snap,
                                      const reach_window_snap_routes *routes);
    void reach_window_snap_force_close(reach_window_snap *snap);
    const reach_feature_capsule_ops *reach_window_snap_picker_capsule_ops(void);
    const reach_feature_capsule_ops *reach_window_snap_glass_capsule_ops(void);
    const reach_feature_capsule_ops *reach_window_snap_backing_capsule_ops(void);
    const reach_feature_capsule_ops *reach_window_snap_landing_capsule_ops(void);
    const reach_feature_capsule_ops *reach_window_snap_fill_capsule_ops(void);
    const reach_ui_event_type *reach_window_snap_glass_events(size_t *out_count);
    const reach_ui_event_type *reach_window_snap_landing_events(size_t *out_count);
    const reach_ui_event_type *reach_window_snap_fill_events(size_t *out_count);
    const reach_feature_control_ops *reach_window_snap_control_ops(void);
    const reach_feature_control_ops *reach_window_snap_backing_control_ops(void);
    const reach_feature_control_ops *reach_window_snap_fill_control_ops(void);
    const reach_feature_surface_ops *reach_window_snap_picker_surface_ops(void);
    reach_surface_traits reach_window_snap_picker_surface_traits(void);
    const reach_feature_surface_ops *reach_window_snap_glass_surface_ops(void);
    reach_surface_traits reach_window_snap_glass_surface_traits(void);
    const reach_feature_surface_ops *reach_window_snap_backing_surface_ops(void);
    reach_surface_traits reach_window_snap_backing_surface_traits(void);
    const reach_feature_surface_ops *reach_window_snap_fill_surface_ops(void);
    reach_surface_traits reach_window_snap_fill_surface_traits(void);
    const reach_feature_surface_ops *reach_window_snap_landing_surface_ops(void);
    reach_surface_traits reach_window_snap_landing_surface_traits(void);

#ifdef __cplusplus
}
#endif

#endif
