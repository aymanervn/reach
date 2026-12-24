#ifndef REACH_CONFIG_INTERNAL_H
#define REACH_CONFIG_INTERNAL_H

#include "reach/services/config.h"

#ifdef __cplusplus
extern "C"
{
#endif

    reach_result reach_config_service_save_layout(reach_config_service *service,
                                                  const reach_saved_layout *layout);
    reach_result reach_config_service_remove_layout(reach_config_service *service, uint32_t id);
    reach_result reach_config_service_set_window_place(reach_config_service *service,
                                                       const reach_window_place *place);
    reach_result reach_config_service_clear_window_place(reach_config_service *service,
                                                         const reach_saved_app *app);
    int32_t reach_config_service_dirty(const reach_config_service *service);

#ifdef __cplusplus
}
#endif

#endif
