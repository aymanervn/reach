#ifndef REACH_SERVICES_APP_CONTROL_H
#define REACH_SERVICES_APP_CONTROL_H

#include <stdint.h>

#include "reach/ports/app_launcher.h"
#include "reach/ports/explorer_service.h"
#include "reach/ports/terminal_launcher.h"
#include "reach/ports/window_manager.h"
#include "reach/support/layout.h"

#ifdef __cplusplus
extern "C"
{
#endif

    typedef struct reach_app_control reach_app_control;

    typedef enum reach_window_control_action
    {
        REACH_WINDOW_CONTROL_ACTIVATE = 0,
        REACH_WINDOW_CONTROL_MINIMIZE = 1,
        REACH_WINDOW_CONTROL_CLOSE = 2,
        REACH_WINDOW_CONTROL_SNAP = 3,
        REACH_WINDOW_CONTROL_LOWER_BELOW = 4,
        REACH_WINDOW_CONTROL_RAISE_BATCH = 5
    } reach_window_control_action;

    typedef struct reach_window_control_completion
    {
        uint64_t request_id;
        reach_window_control_action action;
        reach_result result;
    } reach_window_control_completion;

    typedef struct reach_app_launch_completion
    {
        uint64_t request_id;
        reach_result result;
        reach_app_launch_failure failure;
    } reach_app_launch_completion;

    reach_result reach_app_control_create(reach_app_launcher_port launcher,
                                          reach_terminal_launcher_port terminal_launcher,
                                          reach_explorer_service_port explorer,
                                          reach_window_manager_port window_manager,
                                          void (*notify_any_thread)(void *user), void *notify_user,
                                          reach_app_control **out_service);
    void reach_app_control_destroy(reach_app_control *service);

    void reach_app_control_stop(reach_app_control *service);

    reach_result reach_app_control_schedule_launch(reach_app_control *service,
                                                   const reach_app_launch_request *request,
                                                   uint64_t *out_request_id);
    int32_t reach_app_control_take_launch_completion(reach_app_control *service,
                                                     reach_app_launch_completion *out_completion);

    reach_result
    reach_app_control_schedule_terminal_launch(reach_app_control *service,
                                               const reach_terminal_launch_request *request);

    typedef enum reach_app_control_location_kind
    {
        REACH_APP_CONTROL_LOCATION_DEFAULT = 0,
        REACH_APP_CONTROL_LOCATION_PATH = 1,
        REACH_APP_CONTROL_LOCATION_SHELL = 2
    } reach_app_control_location_kind;

    reach_result reach_app_control_schedule_open_location(reach_app_control *service,
                                                          reach_app_control_location_kind kind,
                                                          const uint16_t *path);

    int32_t reach_app_control_reveal_available(const reach_app_control *service);
    reach_result reach_app_control_schedule_reveal(reach_app_control *service,
                                                   const uint16_t *path);

    reach_result reach_app_control_schedule_window(reach_app_control *service,
                                                   reach_window_control_action action,
                                                   uintptr_t window_id, uint64_t *out_request_id);
    reach_result reach_app_control_schedule_windows(reach_app_control *service,
                                                    reach_window_control_action action,
                                                    const uintptr_t *window_ids,
                                                    size_t window_count, uint64_t *out_request_id);
    reach_result reach_app_control_schedule_covered_activation(reach_app_control *service,
                                                               uintptr_t window_id,
                                                               uint64_t *out_request_id);
    reach_result reach_app_control_schedule_snap(reach_app_control *service, uintptr_t window_id,
                                                 reach_split_mode mode, uint64_t *out_request_id);
    reach_result reach_app_control_schedule_lower_below(reach_app_control *service,
                                                        uintptr_t reference_window,
                                                        const uintptr_t *window_ids,
                                                        size_t window_count,
                                                        uint64_t *out_request_id);
    reach_result reach_app_control_schedule_raise_batch(reach_app_control *service,
                                                        const uintptr_t *window_ids,
                                                        size_t window_count,
                                                        uint64_t *out_request_id);

    reach_result reach_app_control_window_bounds(const reach_app_control *service,
                                                 uintptr_t window_id, reach_rect_f32 *out_bounds);
    reach_result reach_app_control_window_frame_bounds(const reach_app_control *service,
                                                       uintptr_t window_id,
                                                       reach_rect_f32 *out_bounds);
    reach_result reach_app_control_move_windows(reach_app_control *service,
                                                const reach_window_move *windows, size_t count);
    int32_t
    reach_app_control_take_window_completion(reach_app_control *service,
                                             reach_window_control_completion *out_completion);

#ifdef __cplusplus
}
#endif

#endif
