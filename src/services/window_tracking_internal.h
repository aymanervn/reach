#ifndef REACH_WINDOW_TRACKING_INTERNAL_H
#define REACH_WINDOW_TRACKING_INTERNAL_H

#include "reach/services/window_tracking.h"

#ifdef __cplusplus
extern "C"
{
#endif

    reach_result reach_window_tracking_set_active_workspace(reach_window_tracking *service,
                                                            reach_workspace_id workspace);
    size_t reach_window_tracking_collect_parkable_outside(const reach_window_tracking *service,
                                                          reach_workspace_id workspace,
                                                          uintptr_t *out_windows, size_t cap);
    size_t reach_window_tracking_collect_parked(const reach_window_tracking *service,
                                                uintptr_t *out_windows, size_t out_window_count);
    uint32_t reach_window_tracking_window_group_id(const reach_window_tracking *service,
                                                   uintptr_t window_id);
    int32_t reach_window_tracking_windows_same_app(const reach_window_snapshot *a,
                                                   const reach_window_snapshot *b);

#ifdef __cplusplus
}
#endif

#endif
