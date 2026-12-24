#ifndef REACH_FEATURES_CONTEXT_MENU_H
#define REACH_FEATURES_CONTEXT_MENU_H

#include <stddef.h>
#include <stdint.h>

#include "reach/core/menu_commands.h"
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
    } reach_context_menu_routes;

    reach_result reach_context_menu_create(reach_context_menu **out_menu);
    void reach_context_menu_destroy(reach_context_menu *menu);
    const reach_feature_capsule_ops *reach_context_menu_capsule_ops(void);
    void reach_context_menu_set_routes(reach_context_menu *menu,
                                       const reach_context_menu_routes *routes);
    void reach_context_menu_attach_services(reach_context_menu *menu,
                                            reach_window_tracking *windows,
                                            reach_icon_service *icons);
    void reach_context_menu_refresh_window_list(reach_context_menu *menu,
                                                const reach_menu_request *request);
    void reach_context_menu_force_close(reach_context_menu *menu);

    typedef struct reach_context_menu_open_context
    {
        const reach_theme *theme;
        reach_rect_f32 monitor;
        float dpi_scale;
        reach_rect_f32 anchor_button;
        float bar_edge_y;
        int32_t drop_direction;
        int32_t anchored;
        float pointer_x;
        float pointer_y;
        const uint32_t *item_commands;
        size_t item_count;
        const reach_menu_request *request;
        reach_text_measure_port text_measure;
    } reach_context_menu_open_context;

    void reach_context_menu_open_power(reach_context_menu *menu,
                                       const reach_context_menu_open_context *ctx);
    void reach_context_menu_open_for_item(reach_context_menu *menu, size_t target_index,
                                          const reach_context_menu_open_context *ctx);
    void reach_context_menu_open_window_list(reach_context_menu *menu, size_t target_index,
                                             const reach_context_menu_open_context *ctx);

#define REACH_CONTEXT_MENU_NO_TARGET ((size_t)-1)

    int32_t reach_context_menu_window_list_is_open(const reach_context_menu *menu);
    size_t reach_context_menu_window_list_target(const reach_context_menu *menu);
    int32_t reach_context_menu_window_list_holds_pointer(const reach_context_menu *menu,
                                                         float screen_x, float screen_y);
    int32_t reach_context_menu_window_list_hold_shape(const reach_context_menu *menu,
                                                      reach_rect_union *out_shape);
    int32_t reach_context_menu_window_list_track_pointer(reach_context_menu *menu, float screen_x,
                                                         float screen_y);
    double reach_context_menu_window_list_takeover_seconds(const reach_context_menu *menu);
    const reach_feature_control_ops *reach_context_menu_control_ops(void);
    const reach_feature_surface_ops *reach_context_menu_surface_ops(void);
    const reach_feature_surface_ops *reach_window_preview_surface_ops(void);

#ifdef __cplusplus
}
#endif

#endif
