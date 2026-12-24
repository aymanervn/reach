#ifndef REACH_FEATURES_SCREENSHOT_H
#define REACH_FEATURES_SCREENSHOT_H

#include <stddef.h>
#include <stdint.h>

#include "reach/core/render_commands.h"
#include "reach/core/theme.h"
#include "reach/core/ui_events.h"
#include "reach/features/common/display_environment.h"
#include "reach/features/feature_capsule.h"
#include "reach/features/feature_contract.h"
#include "reach/services/clipboard.h"
#include "reach/services/screen_capture.h"
#include "reach/support/util.h"

#ifdef __cplusplus
extern "C"
{
#endif

    typedef struct reach_screenshot reach_screenshot;

    typedef struct reach_screenshot_routes
    {
        void *user;
        void (*copied)(void *user);
    } reach_screenshot_routes;

    reach_result reach_screenshot_create(reach_screenshot **out_screenshot);
    void reach_screenshot_destroy(reach_screenshot *screenshot);
    const reach_feature_capsule_ops *reach_screenshot_capsule_ops(void);
    void reach_screenshot_attach_services(reach_screenshot *screenshot,
                                          reach_screen_capture_service *capture,
                                          reach_clipboard_service *clipboard);
    void reach_screenshot_set_routes(reach_screenshot *screenshot,
                                     const reach_screenshot_routes *routes);
    const reach_ui_event_type *reach_screenshot_activation_events(size_t *out_count);
    const reach_ui_event_type *reach_screenshot_routed_events(size_t *out_count);
    const reach_feature_control_ops *reach_screenshot_control_ops(void);
    const reach_feature_surface_ops *reach_screenshot_surface_ops(void);
    reach_surface_traits reach_screenshot_surface_traits(void);

#ifdef __cplusplus
}
#endif

#endif
