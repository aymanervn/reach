#ifndef REACH_FEATURES_QUICK_SETTINGS_H
#define REACH_FEATURES_QUICK_SETTINGS_H

#include "reach/core/render_commands.h"
#include "reach/core/theme.h"
#include "reach/core/wifi.h"
#include "reach/features/common/blink.h"
#include "reach/core/bluetooth.h"
#include "reach/features/common/keyed_rows.h"
#include "reach/features/common/scroll_view.h"
#include "reach/features/common/text_edit.h"
#include "reach/features/feature_capsule.h"
#include "reach/features/feature_contract.h"
#include "reach/ports/text_measure.h"
#include "reach/services/bluetooth.h"
#include "reach/services/mobile_hotspot.h"
#include "reach/services/night_light.h"
#include "reach/services/power.h"
#include "reach/services/profile.h"
#include "reach/services/system_status.h"
#include "reach/services/wifi.h"
#include "reach/support/util.h"

#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

    typedef struct reach_quick_settings reach_quick_settings;

    reach_result reach_quick_settings_create(reach_quick_settings **out_quick_settings);
    void reach_quick_settings_destroy(reach_quick_settings *quick_settings);
    const reach_feature_capsule_ops *reach_quick_settings_capsule_ops(void);
    void reach_quick_settings_force_close(reach_quick_settings *quick_settings);

    typedef struct reach_quick_settings_routes
    {
        void *user;
        void (*set_light_theme)(void *user, int32_t light_theme);
        void (*set_night_light)(void *user, int32_t enabled, int32_t kelvin);
        void (*set_do_not_disturb)(void *user, int32_t enabled);
    } reach_quick_settings_routes;

    void reach_quick_settings_attach_services(reach_quick_settings *quick_settings,
                                              reach_system_status *status, reach_wifi_service *wifi,
                                              reach_bluetooth_service *bluetooth,
                                              reach_mobile_hotspot_service *mobile_hotspot,
                                              reach_profile_service *profile,
                                              reach_night_light_service *night_light,
                                              reach_power_service *power);
    void reach_quick_settings_set_routes(reach_quick_settings *quick_settings,
                                         const reach_quick_settings_routes *routes);
    const reach_ui_event_type *reach_quick_settings_window_events(size_t *out_count);
    const reach_feature_control_ops *reach_quick_settings_control_ops(void);
    const reach_feature_surface_ops *reach_quick_settings_surface_ops(void);
    reach_surface_traits reach_quick_settings_surface_traits(void);

#ifdef __cplusplus
}
#endif

#endif
