#ifndef REACH_FEATURES_CONTEXT_MENU_INTERNAL_H
#define REACH_FEATURES_CONTEXT_MENU_INTERNAL_H

#include "reach/features/context_menu.h"

#ifdef __cplusplus
extern "C"
{
#endif
    void reach_context_menu_refresh_window_list(reach_context_menu *menu,
                                                const reach_menu_request *request);

    typedef struct reach_context_menu_open_context
    {
        reach_rect_f32 monitor;
        float dpi_scale;
        reach_rect_f32 anchor_button;
        float bar_edge_y;
        float bar_edge_x;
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
    void reach_context_menu_open_submenu(reach_context_menu *menu,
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

    void reach_context_menu_build_power_commands(uint32_t *out_commands, uint32_t *out_icon_ids,
                                                 size_t *out_count);
    const uint16_t *reach_context_menu_command_text(uint32_t command);

    typedef struct reach_context_menu_state
    {
        int32_t open;
        int32_t power_open;
        int32_t window_list_open;
        int32_t at_pointer;
        size_t target_index;
        reach_rect_f32 bounds;
        reach_rect_f32 item_viewport;
        reach_rect_f32 *item_slots;
        uint32_t item_commands[REACH_CONTEXT_MENU_MAX_ITEMS];
        uint32_t item_icon_ids[REACH_CONTEXT_MENU_MAX_ITEMS];
        uintptr_t *item_windows;
        uint16_t (*item_titles)[REACH_MENU_TEXT_CAPACITY];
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

    void reach_context_menu_touch_icons(reach_context_menu *menu, int32_t icon_size_px);
    void reach_context_menu_notify_windows_changed(reach_context_menu *menu,
                                                   reach_feature_tick_result *out);
    size_t reach_context_menu_preview_generation(const reach_context_menu *menu);
    int32_t reach_context_menu_is_open(const reach_context_menu *menu);
    void reach_context_menu_reset(reach_context_menu *menu);
    int32_t reach_context_menu_set_open(reach_context_menu *menu, int32_t open);
    void reach_context_menu_command_action(const reach_menu_request *request,
                                           const uintptr_t *request_windows, uint32_t command,
                                           reach_capsule_action *out);
    uint32_t reach_context_menu_monitor(const void *capsule);
    int32_t reach_context_menu_reanchor(reach_context_menu *menu,
                                        const reach_context_menu_open_context *ctx);

#define REACH_CONTEXT_MENU_NO_ITEM ((size_t)-1)

    size_t reach_context_menu_window_list_remove(reach_context_menu *menu, uintptr_t window);
    size_t reach_context_menu_window_list_close(reach_context_menu *menu, uintptr_t window);
    reach_rect_union reach_context_menu_hover_shape(reach_rect_f32 popup_bounds,
                                                    reach_rect_f32 anchor_slot, float bar_edge,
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

#ifdef __cplusplus
}
#endif

#endif
