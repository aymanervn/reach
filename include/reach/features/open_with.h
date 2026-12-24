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

    int32_t reach_open_with_set_open(reach_open_with *open_with, int32_t open);
    int32_t reach_open_with_arrange(reach_open_with *open_with, const reach_theme *theme,
                                    reach_rect_f32 monitor_bounds, float dpi_scale);
    reach_result reach_open_with_append_render_commands(reach_open_with *open_with,
                                                        const reach_theme *theme, float dpi_scale,
                                                        reach_render_command_buffer *out_commands);

    const reach_feature_control_ops *reach_open_with_control_ops(void);
    const reach_feature_surface_ops *reach_open_with_surface_ops(void);

#ifdef __cplusplus
}
#endif

#endif
