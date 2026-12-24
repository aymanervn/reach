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

    void reach_context_menu_build_power_commands(uint32_t *out_commands, uint32_t *out_icon_ids,
                                                 size_t *out_count);
    const uint16_t *reach_context_menu_command_text(uint32_t command);

    typedef struct reach_context_menu_state
    {
        int32_t open;
        int32_t power_open;
        int32_t window_list_open;
        size_t target_index;
        reach_rect_f32 bounds;
        reach_rect_f32 item_viewport;
        reach_rect_f32 item_slots[REACH_MENU_MAX_WINDOWS];
        uint32_t item_commands[REACH_CONTEXT_MENU_MAX_ITEMS];
        uint32_t item_icon_ids[REACH_CONTEXT_MENU_MAX_ITEMS];
        uintptr_t item_windows[REACH_MENU_MAX_WINDOWS];
        uint16_t item_titles[REACH_MENU_MAX_WINDOWS][260];
        size_t item_count;
        size_t visible_count;
        size_t page_start;
        int32_t paginated;
        size_t hovered_index;
        size_t close_hovered_index;
        float dpi_scale;

        int32_t anchored;
        int32_t drop_direction;
        float anchor_ratio;
        float notch_anchor_x;
    } reach_context_menu_state;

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
    void reach_context_menu_touch_icons(reach_context_menu *menu, int32_t icon_size_px);
    void reach_context_menu_notify_windows_changed(reach_context_menu *menu,
                                                   reach_feature_tick_result *out);
    void reach_context_menu_refresh_window_list(reach_context_menu *menu,
                                                const reach_menu_request *request);
    size_t reach_context_menu_preview_generation(const reach_context_menu *menu);

    int32_t reach_context_menu_is_open(const reach_context_menu *menu);
    void reach_context_menu_force_close(reach_context_menu *menu);
    void reach_context_menu_reset(reach_context_menu *menu);
    int32_t reach_context_menu_set_open(reach_context_menu *menu, int32_t open);

    void reach_context_menu_command_action(const reach_menu_request *request,
                                           const uintptr_t *request_windows, uint32_t command,
                                           reach_capsule_action *out);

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

    uint32_t reach_context_menu_monitor(const void *capsule);
    int32_t reach_context_menu_reanchor(reach_context_menu *menu,
                                        const reach_context_menu_open_context *ctx);
    void reach_context_menu_open_for_item(reach_context_menu *menu, size_t target_index,
                                          const reach_context_menu_open_context *ctx);
    void reach_context_menu_open_window_list(reach_context_menu *menu, size_t target_index,
                                             const reach_context_menu_open_context *ctx);

#define REACH_CONTEXT_MENU_NO_TARGET ((size_t)-1)
#define REACH_CONTEXT_MENU_NO_ITEM ((size_t)-1)

    int32_t reach_context_menu_window_list_is_open(const reach_context_menu *menu);
    size_t reach_context_menu_window_list_target(const reach_context_menu *menu);
    int32_t reach_context_menu_window_list_holds_pointer(const reach_context_menu *menu,
                                                         float screen_x, float screen_y);
    int32_t reach_context_menu_window_list_hold_shape(const reach_context_menu *menu,
                                                      reach_rect_union *out_shape);

    int32_t reach_context_menu_window_list_track_pointer(reach_context_menu *menu, float screen_x,
                                                         float screen_y);
    double reach_context_menu_window_list_takeover_seconds(const reach_context_menu *menu);

    size_t reach_context_menu_window_list_remove(reach_context_menu *menu, uintptr_t window);

    reach_rect_union reach_context_menu_hover_shape(reach_rect_f32 popup_bounds,
                                                    reach_rect_f32 anchor_slot, float bar_edge_y,
                                                    int32_t drop_direction, float margin);

    const reach_context_menu_state *reach_context_menu_state_ptr(const reach_context_menu *menu);

    typedef struct reach_context_menu_render_context
    {
        const reach_theme *theme;
        float dpi_scale;
        int32_t icon_size_px;
        reach_text_measure_port text_measure;
    } reach_context_menu_render_context;

    reach_result
    reach_context_menu_append_render_commands(reach_context_menu *menu,
                                              const reach_context_menu_render_context *ctx,
                                              reach_render_command_buffer *out_commands);

    const reach_feature_control_ops *reach_context_menu_control_ops(void);
    const reach_feature_surface_ops *reach_context_menu_surface_ops(void);
    const reach_feature_surface_ops *reach_window_preview_surface_ops(void);

#ifdef __cplusplus
}
#endif

#endif
