#ifndef REACH_FEATURES_SWITCHER_INTERNAL_H
#define REACH_FEATURES_SWITCHER_INTERNAL_H

#include "reach/features/switcher.h"

#ifdef __cplusplus
extern "C"
{
#endif

    typedef struct reach_switcher_state
    {
        int32_t open;
        int32_t fse_bypass_active;
        reach_rect_f32 bounds;
        size_t selected_index;
        uintptr_t windows[REACH_MAX_OPEN_WINDOWS];
        size_t window_count;
        size_t visible_count;
    } reach_switcher_state;

    size_t reach_switcher_preview_generation(const reach_switcher *switcher);

    typedef struct reach_switcher_arrange_context
    {
        const reach_theme *theme;
        reach_rect_f32 monitor_bounds;
        float dpi_scale;
        int32_t transition_visible;
        int32_t bounds_valid;
    } reach_switcher_arrange_context;

    const reach_switcher_state *reach_switcher_state_ptr(const reach_switcher *switcher);
    int32_t reach_switcher_is_open(const reach_switcher *switcher);
    int32_t reach_switcher_arrange(reach_switcher *switcher,
                                   const reach_switcher_arrange_context *ctx);

    typedef struct reach_switcher_render_context
    {
        const reach_theme *theme;
        int32_t icon_size_px;
        reach_text_measure_port text_measure;
    } reach_switcher_render_context;

    int32_t reach_switcher_set_open(reach_switcher *switcher, int32_t open);
    void reach_switcher_notify_windows_changed(reach_switcher *switcher,
                                               reach_feature_tick_result *out);
    reach_result reach_switcher_append_render_commands(reach_switcher *switcher,
                                                       const reach_switcher_render_context *ctx,
                                                       reach_render_command_buffer *out_commands);

#ifdef __cplusplus
}
#endif

#endif
