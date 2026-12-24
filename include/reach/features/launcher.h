#ifndef REACH_FEATURES_LAUNCHER_H
#define REACH_FEATURES_LAUNCHER_H

#include <stddef.h>
#include <stdint.h>

#include "reach/core/render_commands.h"
#include "reach/core/theme.h"
#include "reach/core/ui_events.h"
#include "reach/features/common/keyed_rows.h"
#include "reach/features/common/layout_input.h"
#include "reach/features/common/scroll_view.h"
#include "reach/features/common/selection_pill.h"
#include "reach/features/common/text_edit.h"
#include "reach/features/common/pressable.h"
#include "reach/features/feature_capsule.h"
#include "reach/features/feature_contract.h"
#include "reach/ports/text_measure.h"
#include "reach/services/icon_service.h"
#include "reach/services/search.h"
#include "reach/services/window_layout.h"
#include "reach/core/geometry.h"
#include "reach/core/search.h"

#ifdef __cplusplus
extern "C"
{
#endif

    typedef struct reach_launcher reach_launcher;

    reach_result reach_launcher_create(reach_launcher **out_launcher);
    void reach_launcher_destroy(reach_launcher *launcher);
    const reach_feature_capsule_ops *reach_launcher_capsule_ops(void);
    void reach_launcher_attach_search(reach_launcher *launcher, reach_search_service *search);
    void reach_launcher_attach_layouts(reach_launcher *launcher, reach_window_layout *layouts);
    void reach_launcher_attach_icons(reach_launcher *launcher, reach_icon_service *icons);
    void reach_launcher_set_terminal_icon_ref(reach_launcher *launcher, const uint16_t *icon_ref);
    reach_result reach_launcher_start(reach_launcher *launcher);
    void reach_launcher_cancel_search(reach_launcher *launcher);
    const reach_ui_event_type *reach_launcher_activation_events(size_t *out_count);
    const reach_ui_event_type *reach_launcher_window_events(size_t *out_count);
    const reach_feature_control_ops *reach_launcher_control_ops(void);
    const reach_feature_surface_ops *reach_launcher_surface_ops(void);
    reach_surface_traits reach_launcher_surface_traits(void);

#ifdef __cplusplus
}
#endif

#endif
