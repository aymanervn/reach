#ifndef REACH_APP_CONTROL_INTERNAL_H
#define REACH_APP_CONTROL_INTERNAL_H

#include "reach/services/app_control.h"

#ifdef __cplusplus
extern "C"
{
#endif

    reach_result reach_app_control_schedule_place(reach_app_control *service,
                                                  const reach_window_placement *placements,
                                                  size_t count, uint64_t *out_request_id);
    reach_result reach_app_control_schedule_measure(reach_app_control *service,
                                                    const uintptr_t *window_ids, size_t count,
                                                    uint64_t *out_request_id);
    reach_result reach_app_control_schedule_restack(reach_app_control *service,
                                                    const reach_window_restack_request *request,
                                                    uint64_t *out_request_id);

#ifdef __cplusplus
}
#endif

#endif
