#ifndef REACH_FEATURES_CLIPBOARD_H
#define REACH_FEATURES_CLIPBOARD_H

#include "reach/core/render_commands.h"
#include "reach/core/ui_events.h"
#include "reach/features/feature_capsule.h"
#include "reach/features/feature_contract.h"
#include "reach/core/theme.h"
#include "reach/core/clipboard.h"
#include "reach/features/common/keyed_rows.h"
#include "reach/features/common/pressable.h"
#include "reach/features/common/scroll_view.h"
#include "reach/ports/clipboard.h"
#include "reach/support/util.h"

#ifdef __cplusplus
extern "C"
{
#endif

    typedef struct reach_clipboard_feature reach_clipboard_feature;

    reach_result reach_clipboard_feature_create(reach_clipboard_feature **out_clipboard);
    void reach_clipboard_feature_destroy(reach_clipboard_feature *clipboard);
    const reach_feature_capsule_ops *reach_clipboard_feature_capsule_ops(void);
    const reach_ui_event_type *reach_clipboard_activation_events(size_t *out_count);
    void reach_clipboard_feature_attach_port(reach_clipboard_feature *clipboard,
                                             const reach_clipboard_port *port,
                                             void (*request_update)(void *user), void *user);
    reach_result reach_clipboard_feature_start(reach_clipboard_feature *clipboard);
    void reach_clipboard_feature_stop(reach_clipboard_feature *clipboard);
    const reach_feature_control_ops *reach_clipboard_control_ops(void);
    const reach_feature_surface_ops *reach_clipboard_surface_ops(void);

#ifdef __cplusplus
}
#endif

#endif
