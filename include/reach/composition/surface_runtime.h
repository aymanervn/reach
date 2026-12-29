#ifndef REACH_HOST_SURFACE_RUNTIME_H
#define REACH_HOST_SURFACE_RUNTIME_H

#include <stdint.h>

#include "reach/core/ui_events.h"
#include "reach/ports/platform_window.h"
#include "reach/ports/render_backend.h"

#ifdef __cplusplus
extern "C"
{
#endif

    typedef struct reach_surface_runtime
    {
        reach_platform_window_port window;
        reach_render_backend_port renderer;
        reach_rect_f32 last_bounds;
        int32_t bounds_valid;
        reach_rect_f32 last_clip_bounds;
        int32_t clip_bounds_valid;
        reach_rect_f32 pending_clip_bounds;
        uint64_t pending_clip_fence;
        int32_t clip_shrink_pending;
        int32_t activated;
        int32_t native_visibility_invalidated;
        uint64_t close_handoff_request_id;
        uintptr_t close_handoff_window;
        reach_result close_handoff_result;
        int32_t close_handoff_pending;
        int32_t close_handoff_completed;
        uint32_t dirty_flags;
        reach_rect_f32 render_content_rect;
        reach_transform_f32 render_transform;
        int32_t retained_presentation;
        int32_t fallback_animation_active;
        int32_t commands_require_content_sampling;
    } reach_surface_runtime;

    int32_t reach_close_handoff_ready(int32_t completed, reach_result result,
                                      int32_t target_offscreen);
    void reach_surface_runtime_init(reach_surface_runtime *runtime);
    void reach_surface_runtime_mark_dirty(reach_surface_runtime *runtime, uint32_t dirty_flags);

#ifdef __cplusplus
}
#endif

#endif
