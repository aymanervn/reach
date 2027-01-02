#ifndef REACH_FEATURES_TOP_BAR_H
#define REACH_FEATURES_TOP_BAR_H

#include <stddef.h>
#include <stdint.h>

#include "reach/features/common/bar_visibility.h"
#include "reach/features/common/menu_commands.h"
#include "reach/features/feature_capsule.h"
#include "reach/features/feature_contract.h"
#include "reach/services/app_control.h"
#include "reach/services/clock.h"
#include "reach/services/icon_service.h"
#include "reach/services/input_language.h"
#include "reach/services/now_playing.h"
#include "reach/services/notifications.h"
#include "reach/services/system_status.h"
#include "reach/services/tray.h"
#include "reach/services/wallpaper_tone.h"
#include "reach/services/window_tracking.h"

#ifdef __cplusplus
extern "C"
{
#endif

    typedef enum reach_top_bar_control_slot
    {
        REACH_TOP_BAR_CONTROL_NONE = 0,
        REACH_TOP_BAR_CONTROL_TRAY = 1,
        REACH_TOP_BAR_CONTROL_QUICK_SETTINGS = 2,
        REACH_TOP_BAR_CONTROL_BATTERY = 3,
        REACH_TOP_BAR_CONTROL_POWER = 4,
        REACH_TOP_BAR_CONTROL_NOTIFICATIONS = 5,
        REACH_TOP_BAR_CONTROL_COUNT = 6
    } reach_top_bar_control_slot;

    typedef struct reach_top_bar reach_top_bar;

    typedef struct reach_top_bar_tray_popup reach_top_bar_tray_popup;

    typedef struct reach_top_bar_shade reach_top_bar_shade;

    reach_result reach_top_bar_create(reach_top_bar **out_top_bar);
    void reach_top_bar_destroy(reach_top_bar *top_bar);
    void reach_top_bar_attach_services(reach_top_bar *top_bar,
                                       reach_now_playing_service *now_playing,
                                       reach_icon_service *icons, reach_window_tracking *windows,
                                       reach_clock *clock,
                                       reach_input_language_service *input_language,
                                       reach_tray_service *tray);
    void reach_top_bar_attach_app_control(reach_top_bar *top_bar, reach_app_control *apps);
    void reach_top_bar_attach_notifications(reach_top_bar *top_bar,
                                            reach_notification_service *notifications);
    void reach_top_bar_attach_status(reach_top_bar *top_bar, reach_system_status *status);
    void reach_top_bar_attach_wallpaper_tone(reach_top_bar *top_bar,
                                             reach_wallpaper_tone_service *wallpaper_tone);

    typedef struct reach_top_bar_routes
    {
        void *user;

        void (*power_menu)(void *user, const reach_menu_request *request);
        void (*quick_settings_activated)(void *user);
        void (*battery_activated)(void *user);
        void (*notifications_activated)(void *user);
        void (*tray_overflow_activated)(void *user);
    } reach_top_bar_routes;

    void reach_top_bar_set_routes(reach_top_bar *top_bar, const reach_top_bar_routes *routes);
    const reach_feature_capsule_ops *reach_top_bar_capsule_ops(void);
    void reach_top_bar_set_battery_saver_pending(reach_top_bar *top_bar, int32_t pending,
                                                 int32_t pending_enabled);
    const reach_feature_capsule_ops *reach_top_bar_tray_capsule_ops(void);
    const reach_feature_capsule_ops *reach_top_bar_shade_capsule_ops(void);
    const reach_feature_surface_ops *reach_top_bar_shade_surface_ops(void);
    reach_surface_traits reach_top_bar_shade_surface_traits(void);
    int32_t reach_top_bar_set_tray_popup_open(reach_top_bar *top_bar, int32_t open);
    const reach_bar_reveal_ops *reach_top_bar_reveal_ops(void);
    const reach_feature_control_ops *reach_top_bar_control_ops(void);
    const reach_feature_control_ops *reach_top_bar_tray_control_ops(void);
    const reach_feature_surface_ops *reach_top_bar_surface_ops(void);
    reach_surface_traits reach_top_bar_surface_traits(void);
    int32_t reach_top_bar_resolve_anchor(const void *capsule, uint32_t slot, size_t index,
                                         uint64_t identity, reach_feature_anchor *out);
    const reach_feature_surface_ops *reach_top_bar_tray_surface_ops(void);
    reach_surface_traits reach_top_bar_tray_surface_traits(void);

#ifdef __cplusplus
}
#endif

#endif
