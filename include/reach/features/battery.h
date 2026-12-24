#ifndef REACH_FEATURES_BATTERY_H
#define REACH_FEATURES_BATTERY_H

#include "reach/core/render_commands.h"
#include "reach/core/theme.h"
#include "reach/features/feature_capsule.h"
#include "reach/features/feature_contract.h"
#include "reach/features/common/popup.h"
#include "reach/services/system_status.h"
#include "reach/support/util.h"

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

    typedef struct reach_battery reach_battery;

    typedef struct reach_battery_routes
    {
        void *user;
        void (*saver_pending_changed)(void *user, int32_t pending, int32_t pending_enabled);
    } reach_battery_routes;

    reach_result reach_battery_create(reach_battery **out_battery);
    void reach_battery_destroy(reach_battery *battery);
    const reach_feature_capsule_ops *reach_battery_capsule_ops(void);
    void reach_battery_attach_services(reach_battery *battery, reach_system_status *status);
    void reach_battery_set_routes(reach_battery *battery, const reach_battery_routes *routes);
    void reach_battery_force_close(reach_battery *battery);
    const reach_feature_control_ops *reach_battery_control_ops(void);
    const reach_feature_surface_ops *reach_battery_surface_ops(void);
    reach_surface_traits reach_battery_surface_traits(void);

#ifdef __cplusplus
}
#endif

#endif
