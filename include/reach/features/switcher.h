#ifndef REACH_FEATURES_SWITCHER_H
#define REACH_FEATURES_SWITCHER_H

#include <stddef.h>
#include <stdint.h>

#include "reach/core/render_commands.h"
#include "reach/features/feature_capsule.h"
#include "reach/features/feature_contract.h"
#include "reach/services/icon_service.h"
#include "reach/services/window_tracking.h"
#include "reach/core/theme.h"
#include "reach/core/ui_events.h"
#include "reach/ports/text_measure.h"

#ifdef __cplusplus
extern "C"
{
#endif

    typedef struct reach_switcher reach_switcher;

    reach_result reach_switcher_create(reach_switcher **out_switcher);
    void reach_switcher_attach_services(reach_switcher *switcher, reach_icon_service *icons,
                                        reach_window_tracking *windows);
    const reach_feature_capsule_ops *reach_switcher_capsule_ops(void);
    const reach_ui_event_type *reach_switcher_routed_events(size_t *out_count);
    void reach_switcher_destroy(reach_switcher *switcher);
    void reach_switcher_force_close(reach_switcher *switcher);
    const reach_feature_control_ops *reach_switcher_control_ops(void);
    const reach_feature_surface_ops *reach_switcher_surface_ops(void);
    reach_surface_traits reach_switcher_surface_traits(void);

#ifdef __cplusplus
}
#endif

#endif
