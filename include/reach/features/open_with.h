#ifndef REACH_FEATURES_OPEN_WITH_H
#define REACH_FEATURES_OPEN_WITH_H

#include "reach/core/render_commands.h"
#include "reach/core/theme.h"
#include "reach/core/ui_events.h"
#include "reach/features/feature_capsule.h"
#include "reach/features/feature_contract.h"
#include "reach/services/file_open.h"
#include "reach/services/icon_service.h"
#include "reach/support/util.h"

#ifdef __cplusplus
extern "C"
{
#endif

    typedef struct reach_open_with reach_open_with;

    reach_result reach_open_with_create(reach_open_with **out_open_with);
    void reach_open_with_destroy(reach_open_with *open_with);
    const reach_feature_capsule_ops *reach_open_with_capsule_ops(void);
    const reach_ui_event_type *reach_open_with_window_events(size_t *out_count);
    const reach_ui_event_type *reach_open_with_request_events(size_t *out_count);
    void reach_open_with_attach(reach_open_with *open_with, reach_file_open_service *file_open,
                                reach_icon_service *icons);
    const reach_feature_control_ops *reach_open_with_control_ops(void);
    const reach_feature_surface_ops *reach_open_with_surface_ops(void);
    reach_surface_traits reach_open_with_surface_traits(void);

#ifdef __cplusplus
}
#endif

#endif
