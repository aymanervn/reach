#ifndef REACH_SERVICES_WINDOW_TRACKING_H
#define REACH_SERVICES_WINDOW_TRACKING_H

#include <stdint.h>

#include "reach/core/pinned_app.h"
#include "reach/core/workspace_id.h"
#include "reach/ports/window_manager.h"

#ifdef __cplusplus
extern "C"
{
#endif

    typedef struct reach_window_tracking reach_window_tracking;

    typedef struct reach_window_tracking_refresh_report
    {
        int32_t changed;
        int32_t items_changed;
        int32_t icon_identity_changed;
    } reach_window_tracking_refresh_report;

    reach_result reach_window_tracking_create(reach_window_manager_port window_manager,
                                              reach_window_tracking **out_service);
    void reach_window_tracking_destroy(reach_window_tracking *service);

    reach_result reach_window_tracking_refresh(reach_window_tracking *service,
                                               reach_window_tracking_refresh_report *out_report);
    const reach_window_snapshot *
    reach_window_tracking_windows(const reach_window_tracking *service);
    size_t reach_window_tracking_window_count(const reach_window_tracking *service);
    int32_t reach_window_tracking_window_is_minimized(const reach_window_tracking *service,
                                                      uintptr_t window_id);
    int32_t reach_window_tracking_window_is_offscreen(const reach_window_tracking *service,
                                                      uintptr_t window_id);
    const reach_window_snapshot *
    reach_window_tracking_window_by_id(const reach_window_tracking *service, uintptr_t window_id);
    reach_result reach_window_tracking_window_frame_bounds(const reach_window_tracking *service,
                                                           uintptr_t window_id,
                                                           reach_rect_f32 *out_bounds);

    int32_t reach_window_tracking_window_matches_app(const reach_pinned_app_model *app,
                                                     const reach_window_snapshot *window);
    void reach_window_tracking_app_display_name(const reach_window_snapshot *window,
                                                uint16_t *out_name, size_t out_name_count);
    int32_t reach_window_tracking_windows_same_app(const reach_window_snapshot *a,
                                                   const reach_window_snapshot *b);
    const uint32_t *reach_window_tracking_window_group_ids(const reach_window_tracking *service);
    uint32_t reach_window_tracking_window_group_id(const reach_window_tracking *service,
                                                   uintptr_t window_id);
    size_t reach_window_tracking_collect_parkable(const reach_window_tracking *service,
                                                  uintptr_t *out_windows, size_t out_window_count);
    size_t reach_window_tracking_collect_parked(const reach_window_tracking *service,
                                                uintptr_t *out_windows, size_t out_window_count);
    reach_workspace_id reach_window_tracking_active_workspace(const reach_window_tracking *service);
    reach_workspace_id reach_window_tracking_window_workspace(const reach_window_tracking *service,
                                                              uintptr_t window_id);
    int32_t reach_window_tracking_window_on_every_workspace(const reach_window_snapshot *window);
    int32_t reach_window_tracking_window_in_active_workspace(const reach_window_tracking *service,
                                                             const reach_window_snapshot *window);
    int32_t reach_window_tracking_window_shown(const reach_window_tracking *service,
                                               uintptr_t window_id);
    size_t reach_window_tracking_workspace_count(const reach_window_tracking *service);
    reach_workspace_id reach_window_tracking_workspace_at(const reach_window_tracking *service,
                                                          size_t index);
    size_t reach_window_tracking_workspace_index(const reach_window_tracking *service,
                                                 reach_workspace_id workspace);
    reach_result reach_window_tracking_create_workspace(reach_window_tracking *service,
                                                        reach_workspace_id *out_workspace);
    reach_result reach_window_tracking_close_workspace(reach_window_tracking *service,
                                                       reach_workspace_id workspace,
                                                       reach_workspace_id *out_target_workspace);
    reach_result reach_window_tracking_move_workspace(reach_window_tracking *service,
                                                      reach_workspace_id workspace,
                                                      size_t target_index);
    reach_result reach_window_tracking_set_active_workspace(reach_window_tracking *service,
                                                            reach_workspace_id workspace);
    reach_result reach_window_tracking_move_window_to_workspace(
        reach_window_tracking *service, uintptr_t window_id, reach_workspace_id target_workspace);
    size_t reach_window_tracking_collect_workspace_windows(const reach_window_tracking *service,
                                                           reach_workspace_id workspace,
                                                           uintptr_t *out_windows, size_t cap);
    size_t reach_window_tracking_collect_presented_every_workspace(
        const reach_window_tracking *service, uintptr_t *out_windows, size_t out_window_count);
    size_t reach_window_tracking_collect_restorable_in(const reach_window_tracking *service,
                                                       reach_workspace_id workspace,
                                                       uintptr_t *out_windows, size_t cap);
    size_t reach_window_tracking_collect_parkable_outside(const reach_window_tracking *service,
                                                          reach_workspace_id workspace,
                                                          uintptr_t *out_windows, size_t cap);
    int32_t reach_window_tracking_any_trespassing(const reach_window_tracking *service,
                                                  reach_rect_f32 monitor_bounds,
                                                  reach_rect_f32 protected_band,
                                                  uintptr_t excluded_window);
    int32_t reach_window_tracking_front_non_game_fullscreen(const reach_window_tracking *service,
                                                            reach_rect_f32 monitor_bounds);

    void reach_window_tracking_note_foreground(reach_window_tracking *service,
                                               uintptr_t foreground_window);
    void reach_window_tracking_note_current_foreground(reach_window_tracking *service,
                                                       uintptr_t window);
    uintptr_t reach_window_tracking_current_foreground(const reach_window_tracking *service);
    int32_t reach_window_tracking_window_is_foreground(const reach_window_tracking *service,
                                                       uintptr_t window);
    uintptr_t reach_window_tracking_foreground(const reach_window_tracking *service);
    int32_t reach_window_tracking_note_attention(reach_window_tracking *service, uintptr_t window,
                                                 uintptr_t root_owner);
    uint32_t reach_window_tracking_attention_request(const reach_window_tracking *service,
                                                     uintptr_t window);
    uint32_t reach_window_tracking_attention_generation(const reach_window_tracking *service);
    const uintptr_t *reach_window_tracking_focus_history(const reach_window_tracking *service);
    size_t reach_window_tracking_focus_history_count(const reach_window_tracking *service);

#ifdef __cplusplus
}
#endif

#endif
