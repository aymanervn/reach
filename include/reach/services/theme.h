#ifndef REACH_SERVICES_THEME_H
#define REACH_SERVICES_THEME_H

#include <stdint.h>

#include "reach/core/config.h"
#include "reach/core/theme.h"

#ifdef __cplusplus
extern "C"
{
#endif

    typedef struct reach_theme_service reach_theme_service;

    typedef enum reach_theme_change
    {
        REACH_THEME_CHANGE_NONE = 0,
        REACH_THEME_CHANGE_GLASS = 1,
        REACH_THEME_CHANGE_COLORS = 2
    } reach_theme_change;

    reach_result reach_theme_service_create(reach_theme_service **out_service);
    void reach_theme_service_destroy(reach_theme_service *service);
    reach_theme_change reach_theme_service_apply_config(reach_theme_service *service,
                                                        const reach_config_snapshot *config);
    const reach_theme *reach_theme_service_theme(const reach_theme_service *service);
    uint32_t reach_theme_service_revision(const reach_theme_service *service);

#ifdef __cplusplus
}
#endif

#endif
