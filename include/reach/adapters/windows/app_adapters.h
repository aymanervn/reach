#ifndef REACH_ADAPTERS_WINDOWS_APP_ADAPTERS_H
#define REACH_ADAPTERS_WINDOWS_APP_ADAPTERS_H

#include <stddef.h>
#include <stdint.h>

#include "reach/ports/app_launcher.h"
#include "reach/ports/application_resolver.h"
#include "reach/ports/attention_watcher.h"
#include "reach/ports/file_browser.h"
#include "reach/ports/file_handlers.h"
#include "reach/ports/foreground_watcher.h"
#include "reach/ports/installed_apps.h"
#include "reach/ports/search_provider.h"
#include "reach/ports/settings_launcher.h"
#include "reach/ports/startup_apps.h"
#include "reach/ports/terminal_launcher.h"
#include "reach/ports/uwp_host.h"
#include "reach/ports/window_manager.h"
#include "reach/support/util.h"

#ifdef __cplusplus
extern "C"
{
#endif

    int32_t reach_windows_verified_launcher(uint32_t process_id, const uint16_t *runtime_path,
                                            const uint16_t *app_user_model_id, uint16_t *out_path);
    int32_t reach_windows_packaged_aumid(const uint16_t *app_user_model_id);
    reach_result reach_windows_create_window_manager(reach_window_manager_port *out_port);
    reach_result reach_windows_create_foreground_watcher(reach_foreground_watcher_port *out_port);
    reach_result reach_windows_create_attention_watcher(reach_attention_watcher_port *out_port);
    reach_result reach_windows_create_uwp_host(reach_uwp_host_port *out_port);
    reach_result reach_windows_create_app_launcher(reach_app_launcher_port *out_port);
    reach_result
    reach_windows_create_application_resolver(reach_application_resolver_port *out_port);
    reach_result reach_windows_create_terminal_launcher(reach_terminal_launcher_port *out_port);
    reach_result reach_windows_create_settings_launcher(reach_settings_launcher_port *out_port);
    reach_result reach_windows_create_file_browser(reach_file_browser_port *out_port);
    reach_result reach_windows_create_file_handlers(reach_file_handlers_port *out_port);
    reach_result reach_windows_create_search_provider(reach_search_provider_port *out_port);
    reach_result reach_windows_create_startup_apps(reach_startup_apps_port *out_port);
    reach_result reach_windows_create_installed_apps(reach_installed_apps_port *out_port);
    reach_result reach_windows_collect_installed_apps(reach_installed_app_list *out_list,
                                                      int32_t include_management);
    size_t reach_windows_collect_startup_apps(reach_app_launch_request *out_requests,
                                              size_t capacity);
    uintptr_t reach_windows_get_current_foreground(void);

#ifdef __cplusplus
}
#endif

#endif
