#ifndef REACH_FEATURES_NOTIFICATION_POPUPS_H
#define REACH_FEATURES_NOTIFICATION_POPUPS_H

#include "reach/features/feature_capsule.h"
#include "reach/features/feature_contract.h"
#include "reach/services/icon_service.h"
#include "reach/services/notifications.h"
#include "reach/services/window_tracking.h"
#include "reach/support/util.h"

#ifdef __cplusplus
extern "C"
{
#endif

    typedef struct reach_notification_popups reach_notification_popups;

    reach_result reach_notification_popups_create(reach_notification_popups **out_popups);
    void reach_notification_popups_destroy(reach_notification_popups *popups);
    void reach_notification_popups_reset(reach_notification_popups *popups);
    const reach_feature_capsule_ops *reach_notification_popups_capsule_ops(void);
    void reach_notification_popups_attach_services(reach_notification_popups *popups,
                                                   reach_notification_service *notifications,
                                                   reach_icon_service *icons,
                                                   reach_window_tracking *windows);
    const reach_feature_control_ops *reach_notification_popups_control_ops(void);
    const reach_feature_surface_ops *reach_notification_popups_surface_ops(void);
    reach_surface_traits reach_notification_popups_surface_traits(void);

#ifdef __cplusplus
}
#endif

#endif
