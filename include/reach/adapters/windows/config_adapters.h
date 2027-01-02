#ifndef REACH_ADAPTERS_WINDOWS_CONFIG_ADAPTERS_H
#define REACH_ADAPTERS_WINDOWS_CONFIG_ADAPTERS_H

#include <stddef.h>
#include <stdint.h>

#include "reach/core/pinned_app.h"
#include "reach/ports/config_store.h"
#include "reach/ports/wallpaper_library.h"
#include "reach/support/util.h"

#ifdef __cplusplus
extern "C"
{
#endif

    reach_result reach_windows_create_config_store(const uint16_t *path,
                                                   reach_config_store_port *out_port);
    reach_result reach_windows_default_config_path(uint16_t *path, uint32_t path_count);
    reach_result
    reach_windows_create_wallpaper_library(reach_wallpaper_library_callback_any_thread notify,
                                           void *notify_user,
                                           reach_wallpaper_library_port *out_port);
    int32_t reach_windows_is_wallpaper_file(const uint16_t *path);
    reach_wallpaper_keep_result reach_windows_keep_wallpaper(const uint16_t *source);
    reach_result reach_windows_notify_config_changed(void);

    typedef struct reach_windows_config_watch reach_windows_config_watch;
    reach_result reach_windows_config_watch_create(const uint16_t *config_path,
                                                   void (*changed_on_worker)(void *user),
                                                   void *user,
                                                   reach_windows_config_watch **out_watch);
    void reach_windows_config_watch_destroy(reach_windows_config_watch *watch);

    void reach_windows_resolve_pinned_shortcut(reach_application *application);
    reach_result reach_windows_collect_taskbar_pins(reach_pinned_app_model *out_pins,
                                                    size_t capacity, size_t *out_count);

#ifdef __cplusplus
}
#endif

#endif
