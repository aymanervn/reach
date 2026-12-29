#ifndef REACH_FEATURES_CONTEXT_MENU_H
#define REACH_FEATURES_CONTEXT_MENU_H

#include <stddef.h>
#include <stdint.h>

#include "reach/features/common/menu_commands.h"
#include "reach/core/render_commands.h"
#include "reach/core/theme.h"
#include "reach/features/feature_capsule.h"
#include "reach/features/feature_contract.h"
#include "reach/features/common/popup.h"
#include "reach/ports/text_measure.h"
#include "reach/services/window_tracking.h"
#include "reach/services/icon_service.h"

#ifdef __cplusplus
extern "C"
{
#endif

    typedef struct reach_context_menu reach_context_menu;

    typedef struct reach_window_preview reach_window_preview;

    typedef struct reach_context_menu_routes
    {
        void *user;
        void (*aim_expired)(void *user);
        void (*open_submenu)(void *user, uint32_t command);
    } reach_context_menu_routes;

    reach_result reach_context_menu_create(reach_context_menu **out_menu);
    void reach_context_menu_destroy(reach_context_menu *menu);
    const reach_feature_capsule_ops *reach_context_menu_capsule_ops(void);
    void reach_context_menu_set_routes(reach_context_menu *menu,
                                       const reach_context_menu_routes *routes);
    void reach_context_menu_attach_services(reach_context_menu *menu,
                                            reach_window_tracking *windows,
                                            reach_icon_service *icons);
    void reach_context_menu_force_close(reach_context_menu *menu);

    double reach_context_menu_window_list_takeover_seconds(const reach_context_menu *menu);
    const reach_feature_control_ops *reach_context_menu_control_ops(void);
    const reach_feature_control_ops *reach_window_preview_control_ops(void);
    const reach_feature_surface_ops *reach_context_menu_surface_ops(void);
    reach_surface_traits reach_context_menu_surface_traits(void);
    const reach_feature_surface_ops *reach_window_preview_surface_ops(void);
    reach_surface_traits reach_window_preview_surface_traits(void);

#ifdef __cplusplus
}
#endif

#endif
