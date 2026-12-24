#ifndef REACH_SERVICES_WINDOW_PARKING_H
#define REACH_SERVICES_WINDOW_PARKING_H

#include <stdint.h>

#include "reach/core/workspace_id.h"
#include "reach/ports/desktop_host.h"
#include "reach/services/app_control.h"
#include "reach/services/window_tracking.h"

#ifdef __cplusplus
extern "C"
{
#endif

    typedef struct reach_window_parking reach_window_parking;

    reach_result reach_window_parking_create(reach_window_tracking *windows,
                                             reach_app_control *apps,
                                             reach_desktop_host_port desktop,
                                             reach_window_parking **out_service);
    void reach_window_parking_destroy(reach_window_parking *service);

    reach_result reach_window_parking_show_desktop(reach_window_parking *service,
                                                   uint64_t *out_request_id);
    reach_result reach_window_parking_toggle_desktop(reach_window_parking *service,
                                                     uint64_t *out_request_id);
    reach_result reach_window_parking_park_window(reach_window_parking *service, uintptr_t window,
                                                  uint64_t *out_request_id);
    reach_result reach_window_parking_replace_window(reach_window_parking *service,
                                                     uintptr_t parked_window,
                                                     uintptr_t raised_window,
                                                     uint64_t *out_request_id);
    reach_result reach_window_parking_restack_active_workspace(reach_window_parking *service,
                                                               uint64_t *out_request_id);
    reach_result reach_window_parking_switch_workspace(reach_window_parking *service,
                                                       reach_workspace_id target,
                                                       uintptr_t focus_window,
                                                       int32_t restore_focus_window,
                                                       uint64_t *out_request_id);

    int32_t reach_window_parking_pending(const reach_window_parking *service);
    void reach_window_parking_complete_one(reach_window_parking *service);
    void reach_window_parking_forget_pending(reach_window_parking *service);

#ifdef __cplusplus
}
#endif

#endif
