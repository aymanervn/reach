#include "reach/composition/composition_root.h"
#include "reach/ports/port_contract.h"

#include "reach/adapters/windows/watchdog_retirement.h"
#include "reach/core/app_update.h"
#include "reach/adapters/windows/config_adapters.h"
#include "reach/adapters/windows/render_adapters.h"
#include "reach/adapters/windows/system_adapters.h"
#include "reach/adapters/windows/app_adapters.h"
#include "reach/protocol/version.h"
#include "reach/services/clock.h"
#include "reach/support/workload.h"
#include "host_internal.h"

#include <new>

static size_t reach_app_collect_workload_metrics(void *user, reach_workload_metric *out,
                                                 size_t capacity)
{
    const reach_app *app = static_cast<const reach_app *>(user);
    if (app == nullptr || out == nullptr || capacity == 0)
    {
        return 0;
    }
    size_t count = 0;
    auto push = [&](const char *name, uint64_t value)
    {
        if (count < capacity)
        {
            out[count++] = {name, value};
        }
    };
    if (app->render_device != nullptr)
    {
        reach_render_device_stats stats = {};
        reach_windows_render_device_query_stats(app->render_device, &stats);
        push("gpu_local_bytes", stats.gpu_local_bytes);
        push("gpu_shared_bytes", stats.gpu_shared_bytes);
        push("active_surfaces", stats.active_surfaces);
        push("d2d_icon_cache_count", stats.icon_cache_count);
        push("d2d_shadow_cache_count", stats.shadow_cache_count);
        push("d2d_cover_cache_count", stats.cover_cache_count);
    }
    if (app->host != nullptr && count < capacity)
    {
        count += reach_host_collect_workload_metrics(app->host, &out[count], capacity - count);
    }
    return count;
}

static reach_result reach_app_create_surface_ports(void *user, uint32_t window_flags,
                                                   reach_window_id owner,
                                                   reach_platform_window_port *window,
                                                   reach_render_backend_port *renderer)
{
    auto *app = static_cast<reach_app *>(user);
    const reach_result result = reach_windows_create_platform_window(window_flags, owner, window);
    return result == REACH_OK
               ? reach_windows_create_dcomp_render_backend(app->render_device,
                                                           window->ops.native_id(window->window),
                                                           window_flags, renderer)
               : result;
}

static reach_result reach_app_create_input_window(void *user, uint32_t window_flags,
                                                  reach_platform_window_port *window)
{
    (void)user;
    return reach_windows_create_platform_window(window_flags, 0, window);
}

reach_result reach_app_create(const reach_host_desc *desc, reach_app **out_app)
{
    REACH_ASSERT(out_app != nullptr);
    if (out_app == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }

    *out_app = nullptr;
    reach_app *app = new (std::nothrow) reach_app();
    if (app == nullptr)
    {
        return REACH_ERROR;
    }

    reach_host_dependencies dependencies = {};
    dependencies.surface_factory_user = app;
    dependencies.create_surface_ports = reach_app_create_surface_ports;
    dependencies.create_input_window = reach_app_create_input_window;
    reach_workload_record_phase("before_graphics");
    reach_result result = reach_windows_create_render_device(&app->render_device);
    reach_windows_render_device_port(app->render_device, &app->render_device_port);
    if (result == REACH_OK)
    {
        reach_workload_register_metrics(reach_app_collect_workload_metrics, app);
        reach_workload_record_phase("after_graphics");
    }

    if (result == REACH_OK)
    {
        result = reach_windows_create_tray_provider(&dependencies.tray_provider);
    }

    if (result == REACH_OK)
    {
        result = reach_windows_create_screen_hotspot_factory(&dependencies.screen_hotspots);
    }

    if (result == REACH_OK)
    {
        result = reach_windows_create_surface_stack(&dependencies.surface_stack);
    }

    if (result == REACH_OK)
    {
        result = reach_windows_create_desktop_host(&dependencies.desktop_host);
    }

    if (result == REACH_OK)
    {
        result = reach_windows_create_wallpaper_surface(
            app->render_device, &dependencies.desktop_host, &dependencies.wallpaper_surface);
    }

    if (result == REACH_OK)
    {
        result = reach_windows_create_image_loader(&dependencies.image_loader);
    }
    if (result == REACH_OK)
    {
        result = reach_windows_create_clock(&dependencies.clock);
    }
    if (result == REACH_OK)
    {
        result = reach_windows_create_input_language(&dependencies.input_language);
    }
    if (result == REACH_OK)
    {
        result = reach_windows_create_system_stats(&dependencies.system_stats);
    }
    if (result == REACH_OK)
    {
        result = reach_windows_create_screen_capture(&dependencies.screen_capture);
    }
    if (result == REACH_OK)
    {
        result = reach_windows_create_wallpaper_luminance(&dependencies.desktop_host,
                                                          &dependencies.wallpaper_luminance);
    }
    if (result == REACH_OK)
    {
        result = reach_windows_create_search_provider(&dependencies.search_provider);
    }
    if (result == REACH_OK &&
        reach_windows_create_recycle_bin(&dependencies.recycle_bin) != REACH_OK)
    {
        dependencies.recycle_bin = {};
    }
    if (result == REACH_OK &&
        reach_windows_create_desktop_items(&dependencies.desktop_items) != REACH_OK)
    {
        dependencies.desktop_items = {};
    }
    if (result == REACH_OK && reach_windows_create_item_menu(&dependencies.item_menu) != REACH_OK)
    {
        dependencies.item_menu = {};
    }
    if (result == REACH_OK && reach_windows_create_item_drag(&dependencies.item_drag) != REACH_OK)
    {
        dependencies.item_drag = {};
    }
    if (result == REACH_OK)
    {
        result = reach_windows_create_app_launcher(&dependencies.app_launcher);
    }
    if (result == REACH_OK)
    {
        result = reach_windows_create_application_resolver(&dependencies.application_resolver);
    }
    if (result == REACH_OK)
    {
        result = reach_windows_create_terminal_launcher(&dependencies.terminal_launcher);
    }
    if (result == REACH_OK)
    {
        result = reach_windows_create_settings_launcher(&dependencies.settings_launcher);
    }
    if (result == REACH_OK)
    {
        result = reach_windows_create_input_source(&dependencies.input_source);
    }
    if (result == REACH_OK)
    {
        result = reach_windows_create_monitor_list(&dependencies.monitors);
    }
    if (result == REACH_OK)
    {
        result = reach_windows_create_window_manager(&dependencies.window_manager);
    }
    if (result == REACH_OK)
    {
        uint16_t default_path[260] = {};
        const uint16_t *config_path =
            desc != nullptr && desc->config_path != nullptr ? desc->config_path : default_path;
        if (desc == nullptr || desc->config_path == nullptr)
        {
            result = reach_windows_default_config_path(default_path, 260);
        }
        if (result == REACH_OK)
        {
            result = reach_windows_create_config_store(config_path, &dependencies.config_store);
        }
    }
    if (result == REACH_OK)
    {
        result = reach_windows_create_icon_provider(&dependencies.icon_provider);
    }
    if (result == REACH_OK)
    {
        result = reach_windows_create_file_browser(&dependencies.file_browser);
    }
    if (result == REACH_OK)
    {
        result = reach_windows_create_wallpaper_service(&dependencies.wallpaper_service);
    }
    if (result == REACH_OK)
    {
        result = reach_windows_create_popup_capture(&dependencies.popup_capture);
    }
    if (result == REACH_OK)
    {
        result = reach_windows_create_power_session(&dependencies.power_session);
    }
    uint16_t screen_time_path[260] = {};
    if (result == REACH_OK && (reach_windows_screen_time_path(screen_time_path, 260) != REACH_OK ||
                               reach_windows_create_screen_time_store(
                                   screen_time_path, &dependencies.screen_time_store) != REACH_OK))
    {
        dependencies.screen_time_store = {};
    }
    if (result == REACH_OK)
    {
        result = reach_windows_create_audio_volume(&dependencies.audio_volume);
    }
    if (result == REACH_OK)
    {
        result = reach_windows_create_system_controls(&dependencies.system_controls);
    }
    if (result == REACH_OK && reach_windows_create_wifi(&dependencies.wifi) != REACH_OK)
    {
        dependencies.wifi = {};
    }
    if (result == REACH_OK && reach_windows_create_bluetooth(&dependencies.bluetooth) != REACH_OK)
    {
        dependencies.bluetooth = {};
    }
    if (result == REACH_OK &&
        reach_windows_create_notification_listener(&dependencies.notification_listener) != REACH_OK)
    {
        dependencies.notification_listener = {};
    }
    if (result == REACH_OK &&
        reach_windows_create_system_sound(&dependencies.system_sound) != REACH_OK)
    {
        dependencies.system_sound = {};
    }
    if (result == REACH_OK &&
        reach_windows_create_user_account(&dependencies.user_account) != REACH_OK)
    {
        dependencies.user_account = {};
    }
    if (result == REACH_OK)
    {
        result = reach_windows_create_display_tint(&dependencies.display_tint);
    }
    if (result == REACH_OK)
    {
        result = reach_windows_create_media_controls(&dependencies.media_controls);
    }
    if (result == REACH_OK)
    {
        result = reach_windows_create_clipboard_provider(&dependencies.clipboard);
    }
    if (result == REACH_OK &&
        reach_windows_create_file_handlers(&dependencies.file_handlers) != REACH_OK)
    {
        dependencies.file_handlers = {};
    }
    if (result == REACH_OK && desc != nullptr && desc->owns_shell &&
        reach_windows_create_uwp_host(&dependencies.uwp_host) != REACH_OK)
    {
        reach_log_error("uwp host unavailable");
        dependencies.uwp_host = {};
    }
    if (result == REACH_OK)
    {
        result = reach_windows_create_foreground_watcher(&dependencies.foreground_watcher);
    }
    if (result == REACH_OK &&
        reach_windows_create_attention_watcher(&dependencies.attention_watcher) != REACH_OK)
    {
        dependencies.attention_watcher = {};
    }
    if (result == REACH_OK)
    {
        result = reach_host_create_with_dependencies(desc, &dependencies, &app->host);
        if (result == REACH_OK)
        {
            reach_host_set_initial_foreground(app->host, reach_windows_get_current_foreground());
        }
    }
    if (result != REACH_OK)
    {
        if (REACH_PORT_PRESENT(dependencies.clipboard))
        {
            dependencies.clipboard.ops.destroy(dependencies.clipboard.provider);
        }
        if (REACH_PORT_PRESENT(dependencies.surface_stack))
        {
            dependencies.surface_stack.ops.destroy(dependencies.surface_stack.stack);
        }
        if (REACH_PORT_PRESENT(dependencies.file_handlers))
        {
            dependencies.file_handlers.ops.destroy(dependencies.file_handlers.provider);
        }
        if (REACH_PORT_PRESENT(dependencies.uwp_host))
        {
            dependencies.uwp_host.ops.destroy(dependencies.uwp_host.host);
        }
        if (REACH_PORT_PRESENT(dependencies.screen_capture))
        {
            dependencies.screen_capture.ops.destroy(dependencies.screen_capture.capture);
        }
        if (REACH_PORT_PRESENT(dependencies.wallpaper_luminance))
        {
            dependencies.wallpaper_luminance.ops.destroy(dependencies.wallpaper_luminance.impl);
        }
        if (REACH_PORT_PRESENT(dependencies.input_source))
        {
            dependencies.input_source.ops.destroy(dependencies.input_source.source);
        }
        if (REACH_PORT_PRESENT(dependencies.monitors))
        {
            dependencies.monitors.ops.destroy(dependencies.monitors.list);
        }
        if (REACH_PORT_PRESENT(dependencies.window_manager))
        {
            dependencies.window_manager.ops.destroy(dependencies.window_manager.manager);
        }
        if (REACH_PORT_PRESENT(dependencies.attention_watcher))
        {
            dependencies.attention_watcher.ops.destroy(dependencies.attention_watcher.watcher);
        }
        if (REACH_PORT_PRESENT(dependencies.foreground_watcher))
        {
            dependencies.foreground_watcher.ops.destroy(dependencies.foreground_watcher.watcher);
        }
        if (REACH_PORT_PRESENT(dependencies.config_store))
        {
            dependencies.config_store.ops.destroy(dependencies.config_store.store);
        }
        if (REACH_PORT_PRESENT(dependencies.tray_provider))
        {
            dependencies.tray_provider.ops.destroy(dependencies.tray_provider.provider);
        }
        if (REACH_PORT_PRESENT(dependencies.recycle_bin))
        {
            dependencies.recycle_bin.ops.destroy(dependencies.recycle_bin.source);
        }
        if (REACH_PORT_PRESENT(dependencies.desktop_items))
        {
            dependencies.desktop_items.ops.destroy(dependencies.desktop_items.source);
        }
        if (REACH_PORT_PRESENT(dependencies.item_menu))
        {
            dependencies.item_menu.ops.destroy(dependencies.item_menu.menu);
        }
        if (REACH_PORT_PRESENT(dependencies.item_drag))
        {
            dependencies.item_drag.ops.destroy(dependencies.item_drag.drag);
        }
        if (REACH_PORT_PRESENT(dependencies.search_provider))
        {
            dependencies.search_provider.ops.destroy(dependencies.search_provider.provider);
        }
        if (REACH_PORT_PRESENT(dependencies.app_launcher))
        {
            dependencies.app_launcher.ops.destroy(dependencies.app_launcher.launcher);
        }
        if (REACH_PORT_PRESENT(dependencies.terminal_launcher))
        {
            dependencies.terminal_launcher.ops.destroy(dependencies.terminal_launcher.launcher);
        }
        if (REACH_PORT_PRESENT(dependencies.settings_launcher))
        {
            dependencies.settings_launcher.ops.destroy(dependencies.settings_launcher.launcher);
        }
        if (REACH_PORT_PRESENT(dependencies.icon_provider))
        {
            dependencies.icon_provider.ops.destroy(dependencies.icon_provider.provider);
        }
        if (REACH_PORT_PRESENT(dependencies.file_browser))
        {
            dependencies.file_browser.ops.destroy(dependencies.file_browser.browser);
        }
        if (REACH_PORT_PRESENT(dependencies.wallpaper_service))
        {
            dependencies.wallpaper_service.ops.destroy(dependencies.wallpaper_service.service);
        }
        if (REACH_PORT_PRESENT(dependencies.wallpaper_surface))
        {
            dependencies.wallpaper_surface.ops.destroy(dependencies.wallpaper_surface.surface);
        }
        if (REACH_FLAT_PORT_PRESENT(dependencies.popup_capture, sync_mouse_hook))
        {
            dependencies.popup_capture.destroy(dependencies.popup_capture.userdata);
        }
        if (REACH_PORT_PRESENT(dependencies.power_session))
        {
            dependencies.power_session.ops.destroy(dependencies.power_session.session);
        }
        if (REACH_PORT_PRESENT(dependencies.screen_time_store))
        {
            dependencies.screen_time_store.ops.destroy(dependencies.screen_time_store.store);
        }
        if (REACH_FLAT_PORT_PRESENT(dependencies.audio_volume, get_state))
        {
            dependencies.audio_volume.destroy(dependencies.audio_volume.userdata);
        }
        if (REACH_FLAT_PORT_PRESENT(dependencies.system_controls, get_network_state))
        {
            dependencies.system_controls.destroy(dependencies.system_controls.userdata);
        }
        if (REACH_FLAT_PORT_PRESENT(dependencies.wifi, thread_attach_on_worker))
        {
            dependencies.wifi.destroy(dependencies.wifi.userdata);
        }
        if (REACH_FLAT_PORT_PRESENT(dependencies.bluetooth, thread_attach_on_worker))
        {
            dependencies.bluetooth.destroy(dependencies.bluetooth.userdata);
        }
        if (REACH_FLAT_PORT_PRESENT(dependencies.notification_listener, start))
        {
            dependencies.notification_listener.destroy(dependencies.notification_listener.userdata);
        }
        if (REACH_FLAT_PORT_PRESENT(dependencies.system_sound, play))
        {
            dependencies.system_sound.destroy(dependencies.system_sound.userdata);
        }
        if (REACH_PORT_PRESENT(dependencies.user_account))
        {
            dependencies.user_account.ops.destroy(dependencies.user_account.account);
        }
        if (REACH_FLAT_PORT_PRESENT(dependencies.media_controls, get_state))
        {
            dependencies.media_controls.destroy(dependencies.media_controls.userdata);
        }
        if (REACH_PORT_PRESENT(dependencies.image_loader))
        {
            dependencies.image_loader.ops.destroy(dependencies.image_loader.loader);
        }
        if (REACH_PORT_PRESENT(dependencies.application_resolver))
        {
            dependencies.application_resolver.ops.destroy(
                dependencies.application_resolver.resolver);
        }
        if (REACH_PORT_PRESENT(dependencies.clock))
        {
            dependencies.clock.ops.destroy(dependencies.clock.source);
        }
        if (REACH_PORT_PRESENT(dependencies.input_language))
        {
            dependencies.input_language.ops.destroy(dependencies.input_language.language);
        }
        if (REACH_PORT_PRESENT(dependencies.system_stats))
        {
            dependencies.system_stats.ops.destroy(dependencies.system_stats.source);
        }
        if (REACH_PORT_PRESENT(dependencies.desktop_host))
        {
            dependencies.desktop_host.ops.destroy(dependencies.desktop_host.host);
        }
        reach_workload_unregister_metrics(reach_app_collect_workload_metrics, app);
        reach_windows_destroy_render_device(app->render_device);
        delete app;
        return result;
    }

    *out_app = app;
    return REACH_OK;
}

static void reach_app_run_install_cleanup_once(reach_app *app)
{
    const uint16_t *start_version = reach_host_config_version_at_start(app->host);
    char previous[32] = {};
    for (size_t index = 0; start_version != nullptr && index + 1 < sizeof(previous); ++index)
    {
        uint16_t c = start_version[index];
        if (c == 0)
        {
            break;
        }
        previous[index] = c < 0x80 ? (char)c : '?';
    }
    if (reach_app_version_compare(previous, REACH_VERSION_STRING) >= 0)
    {
        return;
    }

    uint16_t current[32] = {};
    for (size_t index = 0; index + 1 < 32 && REACH_VERSION_STRING[index] != 0; ++index)
    {
        current[index] = (uint16_t)(unsigned char)REACH_VERSION_STRING[index];
    }
    (void)reach_host_set_config_version(app->host, current);
    reach_windows_start_install_cleanup();
}

reach_result reach_app_start(reach_app *app)
{
    REACH_ASSERT(app != nullptr);
    if (app == nullptr || app->host == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }

    if (reach_host_is_running(app->host))
    {
        return REACH_OK;
    }

    reach_result result = reach_host_start(app->host);
    if (result != REACH_OK)
    {
        return result;
    }

    reach_app_launch_request startup_requests[32] = {};
    size_t startup_count = reach_windows_collect_startup_apps(startup_requests, 32);
    for (size_t index = 0; index < startup_count; ++index)
    {
        (void)reach_host_schedule_app_launch(app->host, &startup_requests[index]);
    }

    reach_app_run_install_cleanup_once(app);
    return REACH_OK;
}

reach_result reach_app_stop(reach_app *app)
{
    REACH_ASSERT(app != nullptr);
    if (app == nullptr || app->host == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }
    return reach_host_stop(app->host);
}

reach_result reach_app_update(reach_app *app, double delta_seconds)
{
    REACH_ASSERT(app != nullptr);
    if (app == nullptr || app->host == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }

    return reach_host_update(app->host, delta_seconds);
}

const reach_render_device_port *reach_app_render_device(const reach_app *app)
{
    return app != nullptr ? &app->render_device_port : nullptr;
}

reach_result reach_app_recover_render_device(reach_app *app)
{
    REACH_ASSERT(app != nullptr);
    if (app == nullptr || app->host == nullptr || !REACH_PORT_PRESENT(app->render_device_port))
    {
        return REACH_INVALID_ARGUMENT;
    }

    const reach_render_device_port &port = app->render_device_port;
    uint64_t generation = port.ops.status(port.device).generation;
    reach_result result = port.ops.recover(port.device);
    if (result == REACH_OK && port.ops.status(port.device).generation != generation)
    {
        reach_host_render_device_recovered(app->host);
    }
    return result;
}

reach_result reach_app_dispatch_events(reach_app *app)
{
    REACH_ASSERT(app != nullptr);
    if (app == nullptr || app->host == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }

    return reach_host_dispatch_events(app->host);
}

int32_t reach_app_has_pending_events(const reach_app *app)
{
    return app != nullptr && app->host != nullptr && reach_host_has_pending_events(app->host);
}

int32_t reach_app_needs_frame(const reach_app *app)
{
    return app != nullptr && app->host != nullptr && reach_host_needs_frame(app->host);
}

int32_t reach_app_frame_rate_hz(const reach_app *app)
{
    return app != nullptr && app->host != nullptr ? reach_host_frame_rate_hz(app->host) : 60;
}

uint32_t reach_app_idle_wait_ms(const reach_app *app)
{
    if (app == nullptr || app->host == nullptr)
    {
        return REACH_APP_WAIT_FOREVER;
    }

    uint32_t wait_ms = reach_host_idle_wait_ms(app->host);
    return wait_ms == REACH_CLOCK_WAIT_FOREVER ? REACH_APP_WAIT_FOREVER : wait_ms;
}

void reach_app_destroy(reach_app *app)
{
    if (app == nullptr)
    {
        return;
    }

    if (app->host != nullptr && reach_host_is_running(app->host))
    {
        (void)reach_app_stop(app);
    }
    reach_workload_unregister_metrics(reach_app_collect_workload_metrics, app);
    reach_host_destroy(app->host);
    reach_windows_destroy_render_device(app->render_device);
    delete app;
}
