#ifndef REACH_SERVICES_SAVED_LAYOUT_CONFIG_H
#define REACH_SERVICES_SAVED_LAYOUT_CONFIG_H

#include <stdint.h>

#include "reach/core/config.h"
#include "reach/support/util.h"

#ifdef __cplusplus
extern "C"
{
#endif

    int32_t reach_saved_app_empty(const reach_saved_app *app);
    int32_t reach_saved_app_matches(const reach_saved_app *app,
                                    const reach_application_identity *identity);

    reach_result reach_saved_layout_config_add(reach_config_snapshot *snapshot,
                                               const reach_saved_layout *layout,
                                               int32_t *out_changed);
    reach_result reach_saved_layout_config_remove(reach_config_snapshot *snapshot, uint32_t id,
                                                  int32_t *out_changed);
    reach_result reach_window_place_config_set(reach_config_snapshot *snapshot,
                                               const reach_window_place *place,
                                               int32_t *out_changed);
    reach_result reach_window_place_config_clear(reach_config_snapshot *snapshot,
                                                 const reach_saved_app *app, int32_t *out_changed);

#ifdef __cplusplus
}
#endif

#endif
