#ifndef REACH_FEATURES_NOTIFICATION_LIST_H
#define REACH_FEATURES_NOTIFICATION_LIST_H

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

    typedef struct reach_notification_list_panel reach_notification_list_panel;

    reach_result reach_notification_list_panel_create(reach_notification_list_panel **out_panel);
    void reach_notification_list_panel_destroy(reach_notification_list_panel *panel);
    const reach_feature_capsule_ops *reach_notification_list_panel_capsule_ops(void);
    void reach_notification_list_panel_attach_services(reach_notification_list_panel *panel,
                                                       reach_notification_service *notifications,
                                                       reach_icon_service *icons,
                                                       reach_window_tracking *windows);
    void reach_notification_list_panel_force_close(reach_notification_list_panel *panel);
    const reach_feature_control_ops *reach_notification_list_panel_control_ops(void);
    const reach_feature_surface_ops *reach_notification_list_panel_surface_ops(void);
    reach_surface_traits reach_notification_list_panel_surface_traits(void);

#ifdef __cplusplus
}
#endif

#endif
