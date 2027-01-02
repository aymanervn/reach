#include "settings_app.h"
#include "reach/support/diagnostics_log.h"
#include "reach/support/workload.h"
#include "reach/adapters/windows/diagnostics_log.h"
#include "reach/adapters/windows/deploy.h"
#include "reach/adapters/windows/watchdog_retirement.h"

#include "reach/core/theme.h"
#include "reach/apps/settings/settings.h"
#include "reach/adapters/windows/config_adapters.h"
#include "reach/adapters/windows/render_adapters.h"
#include "reach/adapters/windows/system_adapters.h"
#include "reach/adapters/windows/app_adapters.h"
#include "reach/ports/port_contract.h"
#include "reach/services/bluetooth.h"
#include "reach/services/config.h"
#include "reach/services/icon_service.h"
#include "reach/services/installed_apps.h"
#include "reach/services/monitor_refresh_retry.h"
#include "reach/services/monitor_topology.h"
#include "reach/services/system_status.h"
#include "reach/core/frame_clock.h"
#include "reach/services/wifi.h"

#include <windows.h>
#include <shlwapi.h>
#include <shellapi.h>

#include <atomic>
#include <condition_variable>
#include <deque>
#include <math.h>
#include <memory>
#include <mutex>
#include <new>
#include <string>
#include <string.h>
#include <thread>
#include <vector>

static const size_t REACH_SETTINGS_DIAGNOSTICS_READ_BYTES = 640u * 1024u;

enum reach_settings_update_work_type
{
    REACH_SETTINGS_UPDATE_WORK_NONE = 0,
    REACH_SETTINGS_UPDATE_WORK_SCAN,
    REACH_SETTINGS_UPDATE_WORK_INSTALL,
    REACH_SETTINGS_UPDATE_WORK_VERIFY,
    REACH_SETTINGS_UPDATE_WORK_RESUME
};

enum reach_settings_reach_work_type
{
    REACH_SETTINGS_REACH_WORK_NONE = 0,
    REACH_SETTINGS_REACH_WORK_CHECK,
    REACH_SETTINGS_REACH_WORK_DOWNLOAD,
    REACH_SETTINGS_REACH_WORK_STAGE,
    REACH_SETTINGS_REACH_WORK_RETRIEVER_REFRESH,
    REACH_SETTINGS_REACH_WORK_RETRIEVER_TOGGLE,
    REACH_SETTINGS_REACH_WORK_RETRIEVER_RESCAN,
    REACH_SETTINGS_REACH_WORK_INSTALL_ROLLBACK
};

enum reach_settings_startup_work_type
{
    REACH_SETTINGS_STARTUP_WORK_NONE = 0,
    REACH_SETTINGS_STARTUP_WORK_ENUMERATE,
    REACH_SETTINGS_STARTUP_WORK_SET_ENABLED
};

struct reach_settings_startup_worker
{
    std::thread thread;
    std::mutex mutex;
    std::condition_variable cv;
    int32_t thread_started;
    int32_t stop;
    int32_t pending;
    int32_t in_flight;
    int32_t completed;
    int32_t retriever_refresh_queued;
    reach_settings_startup_work_type pending_work;
    reach_settings_startup_work_type completed_work;
    reach_startup_app_entry target;
    int32_t target_enabled;
    size_t target_index;
    reach_startup_app_list list;
    reach_result work_result;
};

struct reach_settings_reach_worker
{
    std::thread thread;
    std::mutex mutex;
    std::condition_variable cv;
    int32_t thread_started;
    int32_t stop;
    int32_t pending;
    int32_t in_flight;
    int32_t completed;
    int32_t retriever_refresh_queued;
    reach_settings_reach_work_type pending_work;
    reach_settings_reach_work_type completed_work;
    uint16_t url[REACH_APP_UPDATE_URL_CAPACITY];
    uint16_t digest[REACH_APP_UPDATE_DIGEST_CAPACITY];
    uint16_t dest[260];
    reach_app_update_info info;
    int32_t stage_outcome;
    int32_t retriever_installed;
    int32_t retriever_running;
    int32_t retriever_start;
    int32_t rescan_ok;
    int32_t rollback_outcome;
    char retriever_version[64];
    reach_result work_result;
    std::atomic<uint64_t> received;
    std::atomic<uint64_t> total;
};

struct reach_settings_update_worker
{
    std::thread thread;
    std::mutex mutex;
    std::condition_variable cv;
    int32_t thread_started;
    int32_t stop;
    int32_t pending;
    int32_t in_flight;
    int32_t completed;
    int32_t retriever_refresh_queued;
    reach_settings_update_work_type pending_work;
    reach_settings_update_work_type completed_work;
    reach_windows_update_identity selected[REACH_WINDOWS_UPDATE_MAX_UPDATES];
    size_t selected_count;
    reach_windows_update_list scan_result;
    reach_windows_update_operation_result operation_result;
    int32_t scan_hresult;
    reach_result work_result;
    std::atomic<int32_t> progress_state;
};

struct reach_settings_app
{
    reach_settings_app_notify_fn_any_thread notify;
    void *notify_user;
    reach_platform_window_port window;
    reach_render_device *render_device;
    reach_render_device_port render_device_port;
    reach_render_backend_port renderer;
    int32_t motion_fallback_active;
    int32_t diagnostics_notice_pending;
    reach_monitor_port monitors;
    reach_power_session_port power_session;
    reach_windows_update_port windows_update;
    reach_app_update_port app_update;
    reach_config_store_port config_store;
    reach_config_service *config_service;
    reach_user_account_port user_account;
    reach_startup_apps_port startup_apps;
    reach_icon_service *icon_service;
    reach_icon_service *picture_service;
    reach_system_controls_port system_controls;
    reach_system_status *system_status;
    reach_wifi_service *wifi_service;
    reach_bluetooth_service *bluetooth_service;
    reach_installed_apps_port installed_apps_port;
    reach_app_launcher_port installed_apps_launcher;
    reach_system_sound_port system_sound;
    reach_file_picker_port file_picker;
    reach_file_picker_port wallpaper_picker;
    reach_wallpaper_library_port wallpaper_library;
    reach_wallpaper_listing wallpaper_listing;
    size_t wallpapers_to_show;
    size_t wallpapers_to_add;
    uint64_t wallpaper_show_generation;
    std::deque<uint64_t> wallpaper_show_generations;
    std::deque<uint64_t> wallpaper_add_generations;
    size_t wallpaper_picker_monitor;
    float last_dpi_scale;
    reach_installed_apps_service *installed_apps_service;
    std::atomic<int32_t> async_notify;
    std::atomic<int32_t> config_refresh;
    reach_windows_config_watch *config_watch;
    std::atomic<uint32_t> system_controls_change_flags;
    reach_settings_model model;
    reach_settings_layout layout;
    reach_render_command_buffer_storage render_commands;
    reach_rect_f32 bounds;
    reach_theme theme;
    reach_settings_update_worker update_worker;
    reach_settings_reach_worker reach_worker;
    reach_settings_startup_worker startup_worker;
    std::atomic<int32_t> reach_cancel_requested;
    uint16_t app_update_zip[260];
    int32_t running;
    int32_t dirty;
    reach_monitor_refresh_retry monitor_refresh_retry;
    reach_monitor_topology monitor_topology;
};

static void reach_settings_app_request_close(reach_settings_app *app)
{
    if (app != nullptr)
    {
        app->running = 0;
    }
}

static float reach_settings_monitor_scale(const reach_monitor_info *monitor)
{
    if (monitor == nullptr)
    {
        return 1.0f;
    }
    int32_t dpi = monitor->dpi_y > 0 ? monitor->dpi_y : monitor->dpi_x;
    return dpi > 0 ? (float)dpi / 96.0f : 1.0f;
}

static float reach_settings_intersection_area(reach_rect_f32 bounds,
                                              const reach_monitor_info *monitor)
{
    if (monitor == nullptr)
    {
        return 0.0f;
    }
    float left = bounds.x > (float)monitor->bounds.left ? bounds.x : (float)monitor->bounds.left;
    float top = bounds.y > (float)monitor->bounds.top ? bounds.y : (float)monitor->bounds.top;
    float right = bounds.x + bounds.width < (float)monitor->bounds.right
                      ? bounds.x + bounds.width
                      : (float)monitor->bounds.right;
    float bottom = bounds.y + bounds.height < (float)monitor->bounds.bottom
                       ? bounds.y + bounds.height
                       : (float)monitor->bounds.bottom;
    float width = right - left;
    float height = bottom - top;
    return width > 0.0f && height > 0.0f ? width * height : 0.0f;
}

static float reach_settings_app_scale(const reach_settings_app *app)
{
    if (app == nullptr)
    {
        return 1.0f;
    }

    if (app->window.ops.dpi_scale != nullptr)
    {
        float scale = app->window.ops.dpi_scale(app->window.window);
        if (scale > 0.0f)
        {
            return scale;
        }
    }

    if (app->monitors.list == nullptr || app->monitors.ops.count == nullptr ||
        app->monitors.ops.get == nullptr)
    {
        return 1.0f;
    }

    reach_monitor_info best = {};
    int32_t has_best = 0;
    float best_area = 0.0f;
    size_t count = app->monitors.ops.count(app->monitors.list);
    for (size_t index = 0; index < count; ++index)
    {
        reach_monitor_info monitor = {};
        if (!app->monitors.ops.get(app->monitors.list, index, &monitor))
        {
            continue;
        }
        float area = reach_settings_intersection_area(app->bounds, &monitor);
        if (area > best_area)
        {
            best = monitor;
            has_best = 1;
            best_area = area;
        }
    }
    if (!has_best && app->monitors.ops.primary != nullptr)
    {
        has_best = app->monitors.ops.primary(app->monitors.list, &best);
    }
    return reach_settings_monitor_scale(has_best ? &best : nullptr);
}

static reach_rect_f32 reach_settings_default_bounds(const reach_settings_app *app)
{
    reach_monitor_info monitor = {};
    const int32_t has_monitor = app != nullptr && app->monitors.list != nullptr &&
                                app->monitors.ops.primary != nullptr &&
                                app->monitors.ops.primary(app->monitors.list, &monitor);
    reach_rect_f32 monitor_bounds = {0.0f, 0.0f, 1280.0f, 720.0f};
    if (has_monitor)
    {
        monitor_bounds.x = (float)monitor.bounds.left;
        monitor_bounds.y = (float)monitor.bounds.top;
        monitor_bounds.width = (float)(monitor.bounds.right - monitor.bounds.left);
        monitor_bounds.height = (float)(monitor.bounds.bottom - monitor.bounds.top);
    }

    float scale = reach_settings_monitor_scale(has_monitor ? &monitor : nullptr);
    float available_width = monitor_bounds.width - 48.0f * scale;
    float available_height = monitor_bounds.height - 48.0f * scale;
    if (available_width < 1.0f)
    {
        available_width = monitor_bounds.width;
    }
    if (available_height < 1.0f)
    {
        available_height = monitor_bounds.height;
    }

    float width = 780.0f * scale;
    float height = 780.0f * scale;
    float minimum_width = 520.0f * scale;
    float minimum_height = 360.0f * scale;
    if (width > available_width)
    {
        width = available_width;
    }
    if (height > available_height)
    {
        height = available_height;
    }
    if (width < minimum_width && minimum_width <= available_width)
    {
        width = minimum_width;
    }
    if (height < minimum_height && minimum_height <= available_height)
    {
        height = minimum_height;
    }

    return {monitor_bounds.x + (monitor_bounds.width - width) * 0.5f,
            monitor_bounds.y + (monitor_bounds.height - height) * 0.5f, width, height};
}

static void reach_settings_refresh_bounds(reach_settings_app *app)
{
    if (app == nullptr || app->window.ops.get_bounds == nullptr ||
        app->window.ops.is_minimized == nullptr || app->window.ops.is_minimized(app->window.window))
    {
        return;
    }
    reach_rect_f32 bounds = {};
    if (app->window.ops.get_bounds(app->window.window, &bounds) == REACH_OK &&
        bounds.width > 0.0f && bounds.height > 0.0f)
    {
        app->bounds = bounds;
    }
}

static void reach_settings_constrain_to_displays(reach_settings_app *app)
{
    if (app == nullptr || app->monitors.list == nullptr || app->monitors.ops.count == nullptr ||
        app->monitors.ops.get == nullptr || app->window.ops.set_bounds == nullptr)
    {
        return;
    }

    reach_monitor_info best = {};
    int32_t has_best = 0;
    float best_area = 0.0f;
    size_t count = app->monitors.ops.count(app->monitors.list);
    for (size_t index = 0; index < count; ++index)
    {
        reach_monitor_info monitor = {};
        if (!app->monitors.ops.get(app->monitors.list, index, &monitor))
        {
            continue;
        }
        float area = reach_settings_intersection_area(app->bounds, &monitor);
        if (area > best_area)
        {
            best = monitor;
            has_best = 1;
            best_area = area;
        }
    }
    if (!has_best && app->monitors.ops.primary != nullptr)
    {
        has_best = app->monitors.ops.primary(app->monitors.list, &best);
    }
    if (!has_best)
    {
        return;
    }

    reach_rect_i32 available = best.work_area;
    if (available.right <= available.left || available.bottom <= available.top)
    {
        available = best.bounds;
    }
    float scale = reach_settings_monitor_scale(&best);
    float margin = 16.0f * scale;
    reach_rect_f32 constrained = app->bounds;
    float left = (float)available.left + margin;
    float top = (float)available.top + margin;
    float width = (float)(available.right - available.left) - margin * 2.0f;
    float height = (float)(available.bottom - available.top) - margin * 2.0f;
    if (width <= 0.0f || height <= 0.0f)
    {
        left = (float)available.left;
        top = (float)available.top;
        width = (float)(available.right - available.left);
        height = (float)(available.bottom - available.top);
    }
    if (constrained.width > width)
    {
        constrained.width = width;
    }
    if (constrained.height > height)
    {
        constrained.height = height;
    }
    if (constrained.x < left)
    {
        constrained.x = left;
    }
    if (constrained.y < top)
    {
        constrained.y = top;
    }
    if (constrained.x + constrained.width > left + width)
    {
        constrained.x = left + width - constrained.width;
    }
    if (constrained.y + constrained.height > top + height)
    {
        constrained.y = top + height - constrained.height;
    }

    app->bounds = constrained;
    (void)app->window.ops.set_bounds(app->window.window, constrained);
}

static void reach_settings_apply_caption(reach_settings_app *app)
{
    if (app == nullptr || app->window.ops.set_caption == nullptr)
    {
        return;
    }
    const reach_settings_layout *layout = &app->layout;
    reach_platform_window_caption caption = {};
    caption.bounds = {layout->content.x, layout->content.y, layout->content.width,
                      layout->content_title.y + layout->content_title.height - layout->content.y};
    caption.exclusions[0] = layout->close_button;
    caption.exclusions[1] = layout->minimize_button;
    caption.exclusion_count = 2;
    (void)app->window.ops.set_caption(app->window.window, &caption);
}

static void reach_settings_refresh_layout(reach_settings_app *app)
{
    if (app == nullptr)
    {
        return;
    }
    reach_rect_f32 local = {0.0f, 0.0f, app->bounds.width, app->bounds.height};
    reach_workload_add(REACH_WORKLOAD_LAYOUTS, 1);
    app->layout = reach_settings_layout_for_bounds(local, &app->theme,
                                                   reach_settings_app_scale(app), &app->model);
    reach_settings_apply_caption(app);
}

static void reach_settings_log_time_to_local(reach_log_timestamp *stamp)
{
    SYSTEMTIME utc = {};
    utc.wYear = stamp->year;
    utc.wMonth = stamp->month;
    utc.wDay = stamp->day;
    utc.wHour = stamp->hour;
    utc.wMinute = stamp->minute;
    utc.wSecond = stamp->second;
    SYSTEMTIME local = {};
    if (!SystemTimeToTzSpecificLocalTime(nullptr, &utc, &local))
    {
        return;
    }
    stamp->year = local.wYear;
    stamp->month = local.wMonth;
    stamp->day = local.wDay;
    stamp->hour = local.wHour;
    stamp->minute = local.wMinute;
    stamp->second = local.wSecond;
}

static void reach_settings_format_fallback_notice(char *out, size_t capacity,
                                                  const reach_log_timestamp *stamp)
{
    if (stamp != nullptr)
    {
        snprintf(out, capacity,
                 "Reach fell back to Windows Explorer on %04u-%02u-%02u; crash log saved",
                 (unsigned)stamp->year, (unsigned)stamp->month, (unsigned)stamp->day);
        return;
    }
    snprintf(out, capacity, "Reach fell back to Windows Explorer; crash log saved");
}

static void reach_settings_load_diagnostics(reach_settings_app *app)
{
    if (app == nullptr)
    {
        return;
    }

    std::unique_ptr<char[]> log(new (std::nothrow) char[REACH_SETTINGS_DIAGNOSTICS_READ_BYTES]);
    reach_diagnostics_summary summary = {};
    if (log != nullptr)
    {
        size_t length =
            reach_diagnostics_read_log(log.get(), REACH_SETTINGS_DIAGNOSTICS_READ_BYTES);
        reach_diagnostics_summarize(log.get(), length, &summary);
    }
    if (summary.has_first)
    {
        reach_settings_log_time_to_local(&summary.first);
    }
    if (summary.has_recovery)
    {
        reach_settings_log_time_to_local(&summary.last_recovery);
    }
    char text[REACH_SETTINGS_DIAGNOSTICS_TEXT_CAPACITY] = {};
    reach_diagnostics_format_summary(text, sizeof(text), &summary);
    reach_settings_model_set_diagnostics_summary(&app->model, text);

    char notice[96] = {};
    size_t notice_length = reach_diagnostics_read_notice(notice, sizeof(notice));
    if (notice_length == 0)
    {
        return;
    }
    reach_log_timestamp stamp = {};
    const char *space = (const char *)memchr(notice, ' ', notice_length);
    int32_t has_stamp =
        space != nullptr &&
        reach_log_parse_timestamp(space + 1, notice_length - (size_t)(space + 1 - notice), &stamp);
    if (has_stamp)
    {
        reach_settings_log_time_to_local(&stamp);
    }
    reach_settings_format_fallback_notice(text, sizeof(text), has_stamp ? &stamp : nullptr);
    reach_settings_model_set_diagnostics_notice(&app->model, text);
    app->diagnostics_notice_pending = 1;
}

static reach_result reach_settings_render(reach_settings_app *app)
{
    if (app == nullptr || app->renderer.ops.begin_frame == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }

    if (app->window.ops.is_minimized != nullptr && app->window.ops.is_minimized(app->window.window))
    {
        if (app->renderer.ops.suspend != nullptr)
            app->renderer.ops.suspend(app->renderer.backend);
        reach_render_command_buffer_clear(app->render_commands.get());
        app->motion_fallback_active = 0;
        return REACH_OK;
    }

    reach_settings_render_input input = {};
    input.theme = &app->theme;
    input.model = &app->model;
    input.layout = &app->layout;
    input.dpi_scale = reach_settings_app_scale(app);
    input.text_alignment_leading = REACH_TEXT_ALIGNMENT_LEADING;
    input.retained_supported = app->renderer.ops.retained_supported != nullptr &&
                               app->renderer.ops.retained_supported(app->renderer.backend);

    reach_render_command_buffer_clear(app->render_commands.get());
    reach_workload_add(REACH_WORKLOAD_COMMAND_BUILDS, 1);
    reach_result result = reach_settings_build_render_commands(&input, app->render_commands.get());
    if (result != REACH_OK)
    {
        return result;
    }
    result = app->renderer.ops.begin_frame(app->renderer.backend);
    if (result != REACH_OK)
    {
        return result;
    }
    result = app->renderer.ops.execute(app->renderer.backend, app->render_commands.get());
    reach_result end_result = app->renderer.ops.end_frame(app->renderer.backend);
    app->motion_fallback_active =
        reach_render_backend_content_sampling_active(&app->renderer, app->render_commands.get());
    if (result == REACH_OK && end_result == REACH_OK && app->diagnostics_notice_pending &&
        app->model.selected_page == REACH_SETTINGS_PAGE_UPDATE)
    {
        reach_diagnostics_clear_notice();
        app->diagnostics_notice_pending = 0;
    }
    return result != REACH_OK ? result : end_result;
}

static void reach_settings_load_power_config(reach_settings_app *app)
{
    if (app == nullptr || app->config_service == nullptr)
    {
        return;
    }
    std::unique_ptr<reach_config_snapshot> snapshot(new (std::nothrow) reach_config_snapshot());
    if (snapshot == nullptr ||
        reach_config_service_snapshot(app->config_service, snapshot.get()) != REACH_OK)
    {
        return;
    }
    (void)reach_settings_model_apply_power_snapshot(&app->model, snapshot.get());
}

static void reach_settings_save_power_config(reach_settings_app *app)
{
    if (app == nullptr || app->config_service == nullptr)
    {
        return;
    }
    reach_config_power_settings settings = {};
    settings.screen_off_minutes =
        reach_settings_model_power_minutes(&app->model, REACH_SETTINGS_POWER_TIMER_SCREEN_OFF);
    settings.sleep_minutes =
        reach_settings_model_power_minutes(&app->model, REACH_SETTINGS_POWER_TIMER_SLEEP);
    settings.lock_minutes =
        reach_settings_model_power_minutes(&app->model, REACH_SETTINGS_POWER_TIMER_LOCK);
    settings.shutdown_minutes =
        reach_settings_model_power_minutes(&app->model, REACH_SETTINGS_POWER_TIMER_SHUTDOWN);
    settings.restart_minutes =
        reach_settings_model_power_minutes(&app->model, REACH_SETTINGS_POWER_TIMER_RESTART);
    settings.sleep_wait_apps =
        reach_settings_model_power_wait_apps(&app->model, REACH_SETTINGS_POWER_TIMER_SLEEP);
    settings.shutdown_wait_apps =
        reach_settings_model_power_wait_apps(&app->model, REACH_SETTINGS_POWER_TIMER_SHUTDOWN);
    settings.restart_wait_apps =
        reach_settings_model_power_wait_apps(&app->model, REACH_SETTINGS_POWER_TIMER_RESTART);
    (void)reach_config_service_set_power(app->config_service, &settings);
}

static void reach_settings_apply_ui_font(reach_settings_app *app)
{
    if (app == nullptr || app->renderer.ops.set_ui_font == nullptr)
    {
        return;
    }
    app->renderer.ops.set_ui_font(app->renderer.backend,
                                  reach_settings_model_bundled_font(&app->model));
    app->dirty = 1;
}

static void reach_settings_apply_theme(reach_settings_app *app)
{
    if (app == nullptr)
    {
        return;
    }
    const reach_accent_pair accent = reach_accent_preset_pair(
        reach_accent_preset_clamp(reach_settings_model_accent_preset(&app->model)));
    reach_theme_resolve(reach_settings_model_light_theme(&app->model) ? REACH_THEME_MODE_LIGHT
                                                                      : REACH_THEME_MODE_DARK,
                        &accent, &app->theme);
    reach_settings_refresh_layout(app);
    app->dirty = 1;
}

static void reach_settings_load_theme_config(reach_settings_app *app)
{
    if (app == nullptr || app->config_service == nullptr)
    {
        return;
    }
    std::unique_ptr<reach_config_snapshot> snapshot(new (std::nothrow) reach_config_snapshot());
    if (snapshot == nullptr ||
        reach_config_service_snapshot(app->config_service, snapshot.get()) != REACH_OK)
    {
        return;
    }
    reach_settings_model_set_high_refresh_rate(&app->model, snapshot->high_refresh_rate);
    reach_settings_model_set_bundled_font(&app->model, snapshot->bundled_font);
    reach_settings_apply_ui_font(app);
    reach_settings_model_set_light_theme(&app->model, snapshot->light_theme);
    reach_settings_model_set_accent_preset(&app->model, snapshot->accent_preset);
    reach_settings_model_set_glass(&app->model, &snapshot->glass);
    reach_settings_model_set_night_light_schedule(&app->model, &snapshot->night_light_schedule, 0);
    reach_settings_model_set_windows_system_theme(&app->model, snapshot->windows_system_theme);
    reach_settings_model_set_windows_app_theme(&app->model, snapshot->windows_app_theme);
    reach_settings_apply_theme(app);
}

static void reach_settings_save_theme_config(reach_settings_app *app)
{
    if (app == nullptr || app->config_service == nullptr)
    {
        return;
    }
    reach_config_display_settings settings = {};
    settings.high_refresh_rate = reach_settings_model_high_refresh_rate(&app->model);
    settings.bundled_font = reach_settings_model_bundled_font(&app->model);
    settings.light_theme = reach_settings_model_light_theme(&app->model);
    settings.accent_preset = reach_settings_model_accent_preset(&app->model);
    settings.windows_system_theme = reach_settings_model_windows_system_theme(&app->model);
    settings.windows_app_theme = reach_settings_model_windows_app_theme(&app->model);
    (void)reach_config_service_set_display(app->config_service, &settings);
}

static void reach_settings_load_widget_config(reach_settings_app *app, int32_t animate)
{
    auto snapshot =
        std::unique_ptr<reach_config_snapshot>(new (std::nothrow) reach_config_snapshot());
    if (snapshot != nullptr &&
        reach_config_service_snapshot(app->config_service, snapshot.get()) == REACH_OK)
    {
        reach_settings_model_set_desktop_widgets(&app->model, snapshot->desktop_widgets, animate);
        reach_settings_model_set_glass_widgets(&app->model, snapshot->glass_widgets, animate);
        reach_settings_model_set_widgets_free_size(&app->model, snapshot->widgets_free_size,
                                                   animate);
    }
}

static void reach_settings_load_top_bar_config(reach_settings_app *app)
{
    if (app == nullptr || app->config_service == nullptr)
    {
        return;
    }
    std::unique_ptr<reach_config_snapshot> snapshot(new (std::nothrow) reach_config_snapshot());
    if (snapshot == nullptr ||
        reach_config_service_snapshot(app->config_service, snapshot.get()) != REACH_OK)
    {
        return;
    }
    reach_settings_model_set_top_bar_style(&app->model, snapshot->top_bar_style);
    reach_settings_model_set_top_bar_transparent_text(&app->model,
                                                      snapshot->top_bar_transparent_text);
    reach_settings_model_set_top_bar_mode(&app->model, snapshot->top_bar_mode);
    reach_settings_model_set_top_bar_overlay(&app->model, snapshot->top_bar_overlay);
    if (!app->model.top_bar_now_playing_target_focused)
    {
        reach_settings_model_set_top_bar_now_playing_target(&app->model,
                                                            snapshot->top_bar_now_playing_target);
    }
    (void)reach_settings_model_set_dock_size(&app->model, snapshot->dock_size);
    reach_settings_model_set_dock_auto_hide(&app->model, snapshot->dock_auto_hide);
    reach_settings_model_set_dock_recycle_bin(&app->model, snapshot->dock_recycle_bin);
    reach_settings_model_set_notification_sound(&app->model, snapshot->notification_sound,
                                                snapshot->notification_sound_path);
    reach_settings_model_set_wallpapers(&app->model, snapshot.get());
    reach_settings_model_set_desktop_icons(&app->model, snapshot->desktop_icons);
    reach_settings_model_set_desktop_icons_side(&app->model, snapshot->desktop_icons_side);
    reach_settings_model_set_dock_position(&app->model, snapshot->dock_position);
}

static void reach_settings_on_config_file_changed_on_worker(void *user)
{
    reach_settings_app *app = static_cast<reach_settings_app *>(user);
    if (app != nullptr && app->config_service != nullptr)
    {
        (void)reach_config_service_reload(app->config_service);
    }
}

static int32_t reach_settings_model_shows_config(const reach_settings_app *app,
                                                 const reach_config_snapshot *snapshot)
{
    const reach_settings_model *model = &app->model;
    if (!reach_settings_model_power_dirty(model))
    {
        const int32_t power_minutes[] = {
            snapshot->power_screen_off_minutes, snapshot->power_sleep_minutes,
            snapshot->power_lock_minutes, snapshot->power_shutdown_minutes,
            snapshot->power_restart_minutes};
        const size_t power_minute_timers[] = {
            REACH_SETTINGS_POWER_TIMER_SCREEN_OFF, REACH_SETTINGS_POWER_TIMER_SLEEP,
            REACH_SETTINGS_POWER_TIMER_LOCK, REACH_SETTINGS_POWER_TIMER_SHUTDOWN,
            REACH_SETTINGS_POWER_TIMER_RESTART};
        for (size_t index = 0; index < 5; ++index)
        {
            if (reach_settings_model_power_minutes(model, power_minute_timers[index]) !=
                power_minutes[index])
            {
                return 0;
            }
        }
        if (reach_settings_model_power_wait_apps(model, REACH_SETTINGS_POWER_TIMER_SLEEP) !=
                snapshot->power_sleep_wait_apps ||
            reach_settings_model_power_wait_apps(model, REACH_SETTINGS_POWER_TIMER_SHUTDOWN) !=
                snapshot->power_shutdown_wait_apps ||
            reach_settings_model_power_wait_apps(model, REACH_SETTINGS_POWER_TIMER_RESTART) !=
                snapshot->power_restart_wait_apps)
        {
            return 0;
        }
    }
    return reach_settings_model_high_refresh_rate(model) == snapshot->high_refresh_rate &&
           reach_settings_model_bundled_font(model) == snapshot->bundled_font &&
           reach_settings_model_light_theme(model) == snapshot->light_theme &&
           reach_settings_model_accent_preset(model) == snapshot->accent_preset &&
           reach_settings_model_windows_system_theme(model) == snapshot->windows_system_theme &&
           reach_settings_model_windows_app_theme(model) == snapshot->windows_app_theme &&
           model->desktop_widgets == snapshot->desktop_widgets &&
           model->glass_widgets == snapshot->glass_widgets &&
           model->widgets_free_size == snapshot->widgets_free_size &&
           reach_settings_model_top_bar_style(model) == snapshot->top_bar_style &&
           reach_settings_model_top_bar_transparent_text(model) ==
               snapshot->top_bar_transparent_text &&
           reach_settings_model_top_bar_mode(model) == snapshot->top_bar_mode &&
           reach_settings_model_top_bar_overlay(model) == snapshot->top_bar_overlay &&
           (model->top_bar_now_playing_target_focused ||
            lstrcmpW(reinterpret_cast<const wchar_t *>(
                         reach_settings_model_top_bar_now_playing_target(model)),
                     reinterpret_cast<const wchar_t *>(snapshot->top_bar_now_playing_target)) ==
                0) &&
           reach_settings_model_dock_size(model) == snapshot->dock_size &&
           reach_settings_model_dock_auto_hide(model) == snapshot->dock_auto_hide &&
           reach_settings_model_dock_recycle_bin(model) == snapshot->dock_recycle_bin &&
           reach_settings_model_notification_sound(model) == snapshot->notification_sound &&
           reach_utf16_equal(reach_settings_model_notification_sound_path(model),
                             snapshot->notification_sound_path) &&
           reach_settings_model_shows_wallpapers(model, snapshot) &&
           reach_settings_model_desktop_icons(model) == snapshot->desktop_icons &&
           reach_settings_model_desktop_icons_side(model) == snapshot->desktop_icons_side &&
           reach_settings_model_dock_position(model) == snapshot->dock_position &&
           model->glass.enabled == snapshot->glass.enabled &&
           model->glass.intensity == snapshot->glass.intensity &&
           model->night_light_schedule.enabled == snapshot->night_light_schedule.enabled &&
           model->night_light_schedule.from_minute == snapshot->night_light_schedule.from_minute &&
           model->night_light_schedule.to_minute == snapshot->night_light_schedule.to_minute;
}

static void reach_settings_list_wallpapers(reach_settings_app *app);

static void reach_settings_apply_config_refresh(reach_settings_app *app)
{
    if (app->model.dragging_slider != REACH_SETTINGS_HIT_NONE ||
        app->config_refresh.exchange(0) == 0)
    {
        return;
    }
    std::unique_ptr<reach_config_snapshot> snapshot(new (std::nothrow) reach_config_snapshot());
    if (snapshot == nullptr ||
        reach_config_service_snapshot(app->config_service, snapshot.get()) != REACH_OK)
    {
        return;
    }
    if (!reach_settings_model_shows_config(app, snapshot.get()))
    {
        const int32_t wallpapers_changed =
            !reach_settings_model_shows_wallpapers(&app->model, snapshot.get());
        reach_settings_load_power_config(app);
        reach_settings_load_theme_config(app);
        reach_settings_load_widget_config(app, 1);
        reach_settings_load_top_bar_config(app);
        if (wallpapers_changed)
        {
            reach_settings_list_wallpapers(app);
        }
        app->dirty = 1;
    }
}

static void reach_settings_save_top_bar_config(reach_settings_app *app)
{
    if (app == nullptr || app->config_service == nullptr)
    {
        return;
    }
    reach_config_top_bar_settings settings = {};
    settings.style = reach_settings_model_top_bar_style(&app->model);
    settings.transparent_text = reach_settings_model_top_bar_transparent_text(&app->model);
    settings.mode = reach_settings_model_top_bar_mode(&app->model);
    settings.overlay = reach_settings_model_top_bar_overlay(&app->model);
    reach_copy_utf16(settings.now_playing_target, 260,
                     reach_settings_model_top_bar_now_playing_target(&app->model));
    (void)reach_config_service_set_top_bar(app->config_service, &settings);
}

static void reach_settings_save_notification_config(reach_settings_app *app)
{
    if (app == nullptr || app->config_service == nullptr)
    {
        return;
    }
    reach_config_notification_settings settings = {};
    settings.sound = reach_settings_model_notification_sound(&app->model);
    reach_copy_utf16(settings.sound_path, 260,
                     reach_settings_model_notification_sound_path(&app->model));
    (void)reach_config_service_set_notifications(app->config_service, &settings);
}

static void reach_settings_async_notify_any_thread(void *user);

static void reach_settings_on_config_service_event_any_thread(void *user,
                                                              reach_config_service_event event)
{
    reach_settings_app *app = static_cast<reach_settings_app *>(user);
    if (event == REACH_CONFIG_SERVICE_SNAPSHOT_CHANGED && app != nullptr &&
        !reach_ui_thread_is_current())
    {
        app->config_refresh.store(1);
        reach_settings_async_notify_any_thread(app);
    }
    else if (event == REACH_CONFIG_SERVICE_PERSISTED)
    {
        (void)reach_windows_notify_config_changed();
    }
    else if (event == REACH_CONFIG_SERVICE_PERSIST_FAILED)
    {
        reach_log_error("Could not persist Reach settings.");
    }
}

static void reach_settings_update_progress_on_worker(void *user,
                                                     reach_windows_update_progress progress)
{
    reach_settings_app *app = static_cast<reach_settings_app *>(user);
    if (app != nullptr)
    {
        app->update_worker.progress_state = (int32_t)progress;
        reach_settings_async_notify_any_thread(app);
    }
}

static void reach_settings_update_worker_main(reach_settings_app *app)
{
    reach_settings_update_worker *worker = &app->update_worker;
    for (;;)
    {
        reach_settings_update_work_type work = REACH_SETTINGS_UPDATE_WORK_NONE;
        std::unique_ptr<reach_windows_update_identity[]> selected(
            new (std::nothrow) reach_windows_update_identity[REACH_WINDOWS_UPDATE_MAX_UPDATES]());
        size_t selected_count = 0;

        {
            std::unique_lock<std::mutex> lock(worker->mutex);
            worker->cv.wait(lock, [worker] { return worker->stop || worker->pending; });
            if (worker->stop)
            {
                return;
            }

            work = worker->pending_work;

            selected_count = worker->selected_count;
            if (selected_count > REACH_WINDOWS_UPDATE_MAX_UPDATES)
            {
                selected_count = REACH_WINDOWS_UPDATE_MAX_UPDATES;
            }

            if (selected == nullptr)
            {
                selected_count = 0;
            }

            for (size_t index = 0; index < selected_count; ++index)
            {
                selected[index] = worker->selected[index];
            }

            worker->pending = 0;
            worker->in_flight = 1;
        }

        std::unique_ptr<reach_windows_update_list> scan(new (std::nothrow)
                                                            reach_windows_update_list());
        std::unique_ptr<reach_windows_update_operation_result> operation(
            new (std::nothrow) reach_windows_update_operation_result());
        int32_t scan_hresult = 0;
        reach_result result = REACH_ERROR;
        if (scan != nullptr && operation != nullptr)
        {
            if (work == REACH_SETTINGS_UPDATE_WORK_SCAN && app->windows_update.scan != nullptr)
            {
                result = app->windows_update.scan(app->windows_update.userdata, scan.get(),
                                                  &scan_hresult);
            }
            else if (work == REACH_SETTINGS_UPDATE_WORK_INSTALL &&
                     app->windows_update.install != nullptr)
            {
                result = app->windows_update.install(
                    app->windows_update.userdata, selected.get(), selected_count,
                    reach_settings_update_progress_on_worker, app, operation.get());
            }
            else if (work == REACH_SETTINGS_UPDATE_WORK_VERIFY &&
                     app->windows_update.verify != nullptr)
            {
                result = app->windows_update.verify(app->windows_update.userdata, selected.get(),
                                                    selected_count, operation.get());
            }
            else if (work == REACH_SETTINGS_UPDATE_WORK_RESUME &&
                     app->windows_update.wait_for_install != nullptr &&
                     app->windows_update.verify != nullptr)
            {
                std::unique_ptr<reach_windows_update_journal> journal(
                    new (std::nothrow) reach_windows_update_journal());
                if (journal != nullptr &&
                    app->windows_update.wait_for_install(app->windows_update.userdata,
                                                         journal.get()) == REACH_OK)
                {
                    selected_count = journal->count < REACH_WINDOWS_UPDATE_MAX_UPDATES
                                         ? journal->count
                                         : REACH_WINDOWS_UPDATE_MAX_UPDATES;
                    for (size_t index = 0; index < selected_count; ++index)
                    {
                        selected[index] = journal->updates[index];
                    }

                    result = selected_count > 0
                                 ? app->windows_update.verify(app->windows_update.userdata,
                                                              selected.get(), selected_count,
                                                              operation.get())
                                 : REACH_OK;

                    if (app->windows_update.clear_journal != nullptr)
                    {
                        app->windows_update.clear_journal(app->windows_update.userdata);
                    }
                }
            }
        }

        {
            std::lock_guard<std::mutex> lock(worker->mutex);
            if (scan != nullptr)
            {
                worker->scan_result = *scan;
            }
            else
            {
                memset(&worker->scan_result, 0, sizeof(worker->scan_result));
            }
            if (operation != nullptr)
            {
                worker->operation_result = *operation;
            }
            else
            {
                memset(&worker->operation_result, 0, sizeof(worker->operation_result));
            }
            worker->scan_hresult = scan_hresult;
            worker->work_result = result;
            worker->completed_work = work;
            worker->completed = 1;
            worker->in_flight = 0;
        }
        reach_settings_async_notify_any_thread(app);
    }
}

static reach_result reach_settings_ensure_worker(reach_settings_app *app)
{
    if (app->update_worker.thread_started)
    {
        return REACH_OK;
    }
    try
    {
        app->update_worker.stop = 0;
        app->update_worker.thread = std::thread(reach_settings_update_worker_main, app);
        app->update_worker.thread_started = 1;
        return REACH_OK;
    }
    catch (...)
    {
        return REACH_ERROR;
    }
}

static void reach_settings_schedule_scan(reach_settings_app *app)
{
    if (app == nullptr || app->windows_update.scan == nullptr ||
        reach_settings_model_update_busy(&app->model) ||
        reach_settings_ensure_worker(app) != REACH_OK)
    {
        return;
    }
    reach_settings_model_begin_update_scan(&app->model);
    {
        std::lock_guard<std::mutex> lock(app->update_worker.mutex);
        app->update_worker.selected_count = 0;
        app->update_worker.pending_work = REACH_SETTINGS_UPDATE_WORK_SCAN;
        app->update_worker.pending = 1;
    }
    app->update_worker.cv.notify_one();
    app->dirty = 1;
}

static void reach_settings_schedule_install(reach_settings_app *app)
{
    if (app == nullptr || app->windows_update.install == nullptr ||
        reach_settings_model_update_busy(&app->model) ||
        reach_settings_ensure_worker(app) != REACH_OK)
    {
        return;
    }

    {
        std::lock_guard<std::mutex> lock(app->update_worker.mutex);
        app->update_worker.selected_count = 0;
        for (size_t index = 0; index < app->model.update_list.count &&
                               app->update_worker.selected_count < REACH_WINDOWS_UPDATE_MAX_UPDATES;
             ++index)
        {
            if (app->model.update_list.updates[index].selected &&
                app->model.update_list.updates[index].state == REACH_WINDOWS_UPDATE_SELECTED)
            {
                app->update_worker.selected[app->update_worker.selected_count++] =
                    app->model.update_list.updates[index].identity;
            }
        }
        if (app->update_worker.selected_count == 0)
        {
            return;
        }
        app->update_worker.pending_work = REACH_SETTINGS_UPDATE_WORK_INSTALL;
        app->update_worker.pending = 1;
    }
    reach_settings_model_begin_update_install(&app->model);
    app->update_worker.cv.notify_one();
    app->dirty = 1;
}

static int32_t reach_settings_schedule_resume(reach_settings_app *app)
{
    if (app == nullptr || app->windows_update.load_journal == nullptr ||
        app->windows_update.wait_for_install == nullptr || app->windows_update.verify == nullptr)
    {
        return 0;
    }

    std::unique_ptr<reach_windows_update_journal> journal(new (std::nothrow)
                                                              reach_windows_update_journal());
    if (journal == nullptr ||
        app->windows_update.load_journal(app->windows_update.userdata, journal.get()) != REACH_OK ||
        journal->state == REACH_WINDOWS_UPDATE_JOURNAL_IDLE || journal->count == 0 ||
        reach_settings_ensure_worker(app) != REACH_OK)
    {
        return 0;
    }

    reach_settings_model_begin_update_resume(&app->model, journal.get());

    {
        std::lock_guard<std::mutex> lock(app->update_worker.mutex);
        app->update_worker.selected_count = 0;
        app->update_worker.pending_work = REACH_SETTINGS_UPDATE_WORK_RESUME;
        app->update_worker.pending = 1;
    }
    app->update_worker.cv.notify_one();
    app->dirty = 1;
    return 1;
}

static void reach_settings_schedule_verification(reach_settings_app *app)
{
    if (app == nullptr || app->windows_update.load_pending_verification == nullptr ||
        app->windows_update.verify == nullptr)
    {
        return;
    }
    std::unique_ptr<reach_windows_update_identity[]> pending(
        new (std::nothrow) reach_windows_update_identity[REACH_WINDOWS_UPDATE_MAX_UPDATES]());
    if (pending == nullptr)
    {
        return;
    }
    size_t count = 0;
    if (app->windows_update.load_pending_verification(app->windows_update.userdata, pending.get(),
                                                      REACH_WINDOWS_UPDATE_MAX_UPDATES,
                                                      &count) != REACH_OK ||
        count == 0 || reach_settings_ensure_worker(app) != REACH_OK)
    {
        return;
    }

    if (count > REACH_WINDOWS_UPDATE_MAX_UPDATES)
    {
        count = REACH_WINDOWS_UPDATE_MAX_UPDATES;
    }

    {
        std::lock_guard<std::mutex> lock(app->update_worker.mutex);
        app->update_worker.selected_count = count;
        for (size_t index = 0; index < count; ++index)
        {
            app->update_worker.selected[index] = pending[index];
        }
        app->update_worker.pending_work = REACH_SETTINGS_UPDATE_WORK_VERIFY;
        app->update_worker.pending = 1;
    }
    app->model.update_page_state = REACH_SETTINGS_UPDATE_VERIFYING;
    app->update_worker.cv.notify_one();
    app->dirty = 1;
}

static void reach_settings_apply_progress(reach_settings_app *app)
{
    int32_t encoded = app->update_worker.progress_state.exchange(0);
    if (encoded == 0)
    {
        return;
    }
    reach_windows_update_progress progress = (reach_windows_update_progress)encoded;
    if (progress == REACH_WINDOWS_UPDATE_PROGRESS_DOWNLOADING)
    {
        app->model.update_page_state = REACH_SETTINGS_UPDATE_DOWNLOADING;
    }
    else if (progress == REACH_WINDOWS_UPDATE_PROGRESS_INSTALLING)
    {
        app->model.update_page_state = REACH_SETTINGS_UPDATE_INSTALLING;
    }
    else if (progress == REACH_WINDOWS_UPDATE_PROGRESS_VERIFYING)
    {
        app->model.update_page_state = REACH_SETTINGS_UPDATE_VERIFYING;
    }
    if (progress != REACH_WINDOWS_UPDATE_PROGRESS_VERIFYING)
    {
        for (size_t index = 0; index < app->model.update_list.count; ++index)
        {
            if (app->model.update_list.updates[index].selected)
            {
                app->model.update_list.updates[index].state =
                    progress == REACH_WINDOWS_UPDATE_PROGRESS_DOWNLOADING
                        ? REACH_WINDOWS_UPDATE_DOWNLOADING
                        : REACH_WINDOWS_UPDATE_INSTALLING;
            }
        }
    }
    app->dirty = 1;
}

static void reach_settings_apply_result(reach_settings_app *app)
{
    reach_settings_update_worker *worker = &app->update_worker;
    reach_settings_update_work_type work = REACH_SETTINGS_UPDATE_WORK_NONE;
    std::unique_ptr<reach_windows_update_list> scan(new (std::nothrow) reach_windows_update_list());
    std::unique_ptr<reach_windows_update_operation_result> operation(
        new (std::nothrow) reach_windows_update_operation_result());
    if (scan == nullptr || operation == nullptr)
    {
        return;
    }
    int32_t scan_hresult = 0;
    reach_result result = REACH_ERROR;
    {
        std::lock_guard<std::mutex> lock(worker->mutex);
        if (!worker->completed)
        {
            return;
        }
        work = worker->completed_work;
        *scan = worker->scan_result;
        *operation = worker->operation_result;
        scan_hresult = worker->scan_hresult;
        result = worker->work_result;
        worker->completed = 0;
    }

    if (work != REACH_SETTINGS_UPDATE_WORK_SCAN)
    {
        for (size_t result_index = 0; result_index < operation->per_update_result_count;
             ++result_index)
        {
            for (size_t update_index = 0; update_index < app->model.update_list.count;
                 ++update_index)
            {
                const reach_windows_update_identity *left =
                    &operation->per_update_results[result_index].identity;
                const reach_windows_update_identity *right =
                    &app->model.update_list.updates[update_index].identity;
                int32_t equal = left->revision_number == right->revision_number;
                for (size_t character = 0; equal && character < REACH_WINDOWS_UPDATE_ID_CAPACITY;
                     ++character)
                {
                    if (left->update_id[character] != right->update_id[character])
                    {
                        equal = 0;
                    }
                    if (left->update_id[character] == 0)
                    {
                        break;
                    }
                }
                if (equal)
                {
                    reach_copy_utf16(operation->per_update_results[result_index].selected_reason,
                                     REACH_WINDOWS_UPDATE_TEXT_CAPACITY,
                                     app->model.update_list.updates[update_index].selected_reason);
                }
            }
        }
    }
    if (result != REACH_OK && operation->failure_class == REACH_WINDOWS_UPDATE_FAILURE_NONE)
    {
        operation->failure_class =
            work == REACH_SETTINGS_UPDATE_WORK_VERIFY || work == REACH_SETTINGS_UPDATE_WORK_RESUME
                ? REACH_WINDOWS_UPDATE_VERIFICATION_FAILED
                : REACH_WINDOWS_UPDATE_INSTALL_FAILED;
        if (operation->overall_install_hresult == 0)
        {
            operation->overall_install_hresult = -1;
        }
    }
    if (work == REACH_SETTINGS_UPDATE_WORK_SCAN)
    {
        reach_settings_model_apply_update_scan(
            &app->model, result == REACH_OK ? scan.get() : nullptr,
            result == REACH_OK ? scan_hresult : (scan_hresult != 0 ? scan_hresult : -1));
    }
    else
    {
        reach_settings_model_apply_update_operation(&app->model, operation.get());
    }
    app->dirty = 1;
}

static const wchar_t REACH_SETTINGS_RETRIEVER_PIPE[] = L"\\\\.\\pipe\\retriever";

static int32_t reach_settings_retriever_rescan(void)
{
    HANDLE pipe = CreateFileW(REACH_SETTINGS_RETRIEVER_PIPE, GENERIC_READ | GENERIC_WRITE, 0,
                              nullptr, OPEN_EXISTING, FILE_FLAG_OVERLAPPED, nullptr);
    if (pipe == INVALID_HANDLE_VALUE)
    {
        return 0;
    }
    HANDLE done = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    if (done == nullptr)
    {
        CloseHandle(pipe);
        return 0;
    }
    int32_t ok = 0;
    const char request[] = "RESCAN\n";
    DWORD written = 0;
    OVERLAPPED write_over = {};
    write_over.hEvent = done;
    if (WriteFile(pipe, request, (DWORD)(sizeof(request) - 1), nullptr, &write_over) ||
        GetLastError() == ERROR_IO_PENDING)
    {
        if (WaitForSingleObject(done, 5000) != WAIT_OBJECT_0)
        {
            (void)CancelIoEx(pipe, &write_over);
        }
        (void)GetOverlappedResult(pipe, &write_over, &written, TRUE);
    }
    if (written == sizeof(request) - 1)
    {
        ULONGLONG deadline = GetTickCount64() + 120000;
        char carry[160] = {};
        size_t carry_length = 0;
        int32_t finished = 0;
        while (!finished)
        {
            char chunk[512] = {};
            DWORD read = 0;
            OVERLAPPED read_over = {};
            read_over.hEvent = done;
            ResetEvent(done);
            if (!ReadFile(pipe, chunk, (DWORD)sizeof(chunk), nullptr, &read_over) &&
                GetLastError() != ERROR_IO_PENDING)
            {
                break;
            }
            ULONGLONG remaining = deadline > GetTickCount64() ? deadline - GetTickCount64() : 0;
            if (WaitForSingleObject(done, (DWORD)remaining) != WAIT_OBJECT_0)
            {
                (void)CancelIoEx(pipe, &read_over);
                (void)GetOverlappedResult(pipe, &read_over, &read, TRUE);
                break;
            }
            if (!GetOverlappedResult(pipe, &read_over, &read, FALSE) || read == 0)
            {
                break;
            }
            for (DWORD index = 0; index < read && !finished; ++index)
            {
                if (carry_length + 1 < sizeof(carry))
                {
                    carry[carry_length++] = (char)chunk[index];
                }
                if (chunk[index] == '\n')
                {
                    size_t end = carry_length;
                    while (end > 0 && (carry[end - 1] == '\n' || carry[end - 1] == '\r' ||
                                       carry[end - 1] == ' '))
                    {
                        --end;
                    }
                    carry[end] = 0;
                    if (strcmp(carry, ".") == 0)
                    {
                        ok = 1;
                        finished = 1;
                    }
                    carry_length = 0;
                }
            }
        }
    }
    CloseHandle(done);
    CloseHandle(pipe);
    return ok;
}

static void reach_settings_reach_progress_on_worker(void *user, uint64_t received, uint64_t total)
{
    reach_settings_app *app = static_cast<reach_settings_app *>(user);
    if (app != nullptr)
    {
        app->reach_worker.received = received;
        app->reach_worker.total = total;
        reach_settings_async_notify_any_thread(app);
    }
}

static void reach_settings_reach_worker_main(reach_settings_app *app)
{
    reach_settings_reach_worker *worker = &app->reach_worker;
    for (;;)
    {
        reach_settings_reach_work_type work = REACH_SETTINGS_REACH_WORK_NONE;
        int32_t retriever_start = 0;
        uint16_t url[REACH_APP_UPDATE_URL_CAPACITY] = {};
        uint16_t digest[REACH_APP_UPDATE_DIGEST_CAPACITY] = {};
        uint16_t dest[260] = {};
        {
            std::unique_lock<std::mutex> lock(worker->mutex);
            worker->cv.wait(lock, [worker] { return worker->stop || worker->pending; });
            if (worker->stop)
            {
                return;
            }
            work = worker->pending_work;
            reach_copy_utf16(url, REACH_APP_UPDATE_URL_CAPACITY, worker->url);
            reach_copy_utf16(digest, REACH_APP_UPDATE_DIGEST_CAPACITY, worker->digest);
            reach_copy_utf16(dest, 260, worker->dest);
            retriever_start = worker->retriever_start;
            worker->pending = 0;
            worker->in_flight = 1;
        }

        reach_app_update_info info = {};
        reach_result result = REACH_ERROR;
        int32_t stage_outcome = 0;
        int32_t retriever_installed = 0;
        int32_t retriever_running = 0;
        int32_t rescan_ok = 0;
        int32_t rollback_outcome = 0;
        char retriever_version[64] = {};
        if (work == REACH_SETTINGS_REACH_WORK_CHECK && app->app_update.check != nullptr)
        {
            result = app->app_update.check(app->app_update.userdata, (const uint16_t *)u"aymanervn",
                                           (const uint16_t *)u"reach", &info);
        }
        else if (work == REACH_SETTINGS_REACH_WORK_DOWNLOAD && app->app_update.download != nullptr)
        {
            result = app->app_update.download(app->app_update.userdata, url, digest, dest,
                                              reach_settings_reach_progress_on_worker, app);
        }
        else if (work == REACH_SETTINGS_REACH_WORK_STAGE)
        {
            wchar_t setup_exe[MAX_PATH] = {};
            wchar_t arguments[560] = {};
            if (reach_deploy_locate_elevate_exe(setup_exe, MAX_PATH) &&
                swprintf_s(arguments, L"--stage-update \"%ls\"",
                           reinterpret_cast<const wchar_t *>(dest)) > 0)
            {
                uint32_t exit_code = 1;
                reach_elevate_outcome outcome =
                    reach_windows_run_reach_elevate(setup_exe, arguments, &exit_code);
                stage_outcome = outcome == REACH_ELEVATE_RAN && exit_code == 0 ? 2
                                : outcome == REACH_ELEVATE_DECLINED            ? 1
                                                                               : 3;
                result = REACH_OK;
            }
        }
        else if (work == REACH_SETTINGS_REACH_WORK_RETRIEVER_REFRESH)
        {
            result = reach_deploy_retriever_query_state(&retriever_installed, &retriever_running,
                                                        nullptr, nullptr, nullptr);
            if (result == REACH_OK && retriever_running)
            {
                if (reach_deploy_retriever_ping(retriever_version, sizeof(retriever_version)) == 0)
                {
                    retriever_version[0] = 0;
                }
            }
        }
        else if (work == REACH_SETTINGS_REACH_WORK_RETRIEVER_TOGGLE)
        {
            reach_result toggle_result = retriever_start ? reach_deploy_retriever_start()
                                                         : reach_deploy_retriever_stop(5000);
            result = reach_deploy_retriever_query_state(&retriever_installed, &retriever_running,
                                                        nullptr, nullptr, nullptr);
            if (result == REACH_OK && retriever_running)
            {
                if (reach_deploy_retriever_ping(retriever_version, sizeof(retriever_version)) == 0)
                {
                    retriever_version[0] = 0;
                }
            }
            if (result == REACH_OK)
            {
                result = toggle_result;
            }
        }
        else if (work == REACH_SETTINGS_REACH_WORK_RETRIEVER_RESCAN)
        {
            rescan_ok = reach_settings_retriever_rescan();
            result = rescan_ok ? REACH_OK : REACH_ERROR;
        }
        else if (work == REACH_SETTINGS_REACH_WORK_INSTALL_ROLLBACK)
        {
            wchar_t elevate_exe[MAX_PATH] = {};
            if (reach_deploy_locate_elevate_exe(elevate_exe, MAX_PATH))
            {
                uint32_t exit_code = 1;
                reach_elevate_outcome outcome =
                    reach_windows_run_reach_elevate(elevate_exe, L"--rollback", &exit_code);
                rollback_outcome = outcome == REACH_ELEVATE_RAN && exit_code == 0 ? 2
                                   : outcome == REACH_ELEVATE_DECLINED            ? 1
                                                                                  : 3;
            }
            else
            {
                rollback_outcome = 3;
            }
            result = REACH_OK;
        }

        {
            std::lock_guard<std::mutex> lock(worker->mutex);
            worker->info = info;
            worker->stage_outcome = stage_outcome;
            worker->retriever_installed = retriever_installed;
            worker->retriever_running = retriever_running;
            worker->rescan_ok = rescan_ok;
            worker->rollback_outcome = rollback_outcome;
            strncpy(worker->retriever_version, retriever_version,
                    sizeof(worker->retriever_version));
            worker->work_result = result;
            worker->completed_work = work;
            worker->completed = 1;
            worker->in_flight = 0;
        }
        reach_settings_async_notify_any_thread(app);
    }
}

static reach_result reach_settings_ensure_reach_worker(reach_settings_app *app)
{
    if (app->reach_worker.thread_started)
    {
        return REACH_OK;
    }
    try
    {
        app->reach_worker.stop = 0;
        app->reach_worker.thread = std::thread(reach_settings_reach_worker_main, app);
        app->reach_worker.thread_started = 1;
        return REACH_OK;
    }
    catch (...)
    {
        return REACH_ERROR;
    }
}

static int32_t reach_settings_reach_worker_busy(reach_settings_app *app)
{
    std::lock_guard<std::mutex> lock(app->reach_worker.mutex);
    return app->reach_worker.pending || app->reach_worker.in_flight;
}

static void reach_settings_schedule_reach_check(reach_settings_app *app)
{
    if (app == nullptr || app->app_update.check == nullptr ||
        reach_settings_reach_worker_busy(app) ||
        reach_settings_ensure_reach_worker(app) != REACH_OK)
    {
        return;
    }
    reach_settings_model_begin_reach_check(&app->model);
    {
        std::lock_guard<std::mutex> lock(app->reach_worker.mutex);
        app->reach_worker.pending_work = REACH_SETTINGS_REACH_WORK_CHECK;
        app->reach_worker.pending = 1;
    }
    app->reach_worker.cv.notify_one();
    app->dirty = 1;
}

static void reach_settings_schedule_reach_download(reach_settings_app *app)
{
    if (app == nullptr || app->app_update.download == nullptr ||
        app->model.reach_update_info.download_url[0] == 0 ||
        app->model.reach_update_info.digest[0] == 0 || reach_settings_reach_worker_busy(app) ||
        reach_settings_ensure_reach_worker(app) != REACH_OK)
    {
        return;
    }

    wchar_t temp[MAX_PATH] = {};
    GetTempPathW(MAX_PATH, temp);
    std::wstring dir = std::wstring(temp) + L"reach_update";
    CreateDirectoryW(dir.c_str(), nullptr);
    std::wstring zip = dir + L"\\reach_update.zip";
    reach_copy_utf16(app->app_update_zip, 260, reinterpret_cast<const uint16_t *>(zip.c_str()));

    reach_settings_model_begin_reach_download(&app->model);
    app->reach_cancel_requested.store(0);
    {
        std::lock_guard<std::mutex> lock(app->reach_worker.mutex);
        app->reach_worker.received = 0;
        app->reach_worker.total = 0;
        reach_copy_utf16(app->reach_worker.url, REACH_APP_UPDATE_URL_CAPACITY,
                         app->model.reach_update_info.download_url);
        reach_copy_utf16(app->reach_worker.digest, REACH_APP_UPDATE_DIGEST_CAPACITY,
                         app->model.reach_update_info.digest);
        reach_copy_utf16(app->reach_worker.dest, 260,
                         reinterpret_cast<const uint16_t *>(zip.c_str()));
        app->reach_worker.pending_work = REACH_SETTINGS_REACH_WORK_DOWNLOAD;
        app->reach_worker.pending = 1;
    }
    app->reach_worker.cv.notify_one();
    app->dirty = 1;
}

static void reach_settings_schedule_reach_stage(reach_settings_app *app)
{
    if (app == nullptr || reach_settings_reach_worker_busy(app) ||
        reach_settings_ensure_reach_worker(app) != REACH_OK)
    {
        return;
    }
    reach_settings_model_begin_reach_staging(&app->model);
    {
        std::lock_guard<std::mutex> lock(app->reach_worker.mutex);
        app->reach_worker.pending_work = REACH_SETTINGS_REACH_WORK_STAGE;
        app->reach_worker.pending = 1;
    }
    app->reach_worker.cv.notify_one();
    app->dirty = 1;
}

static void reach_settings_schedule_retriever_refresh(reach_settings_app *app)
{
    if (app == nullptr || reach_settings_ensure_reach_worker(app) != REACH_OK)
    {
        return;
    }
    if (reach_settings_reach_worker_busy(app))
    {
        std::lock_guard<std::mutex> lock(app->reach_worker.mutex);
        app->reach_worker.retriever_refresh_queued = 1;
        return;
    }
    {
        std::lock_guard<std::mutex> lock(app->reach_worker.mutex);
        app->reach_worker.retriever_refresh_queued = 0;
        app->reach_worker.pending_work = REACH_SETTINGS_REACH_WORK_RETRIEVER_REFRESH;
        app->reach_worker.pending = 1;
    }
    app->reach_worker.cv.notify_one();
    app->dirty = 1;
}

static void reach_settings_schedule_retriever_toggle(reach_settings_app *app)
{
    if (app == nullptr || reach_settings_reach_worker_busy(app) ||
        reach_settings_ensure_reach_worker(app) != REACH_OK)
    {
        return;
    }
    reach_settings_model_set_retriever_busy(&app->model, 1);
    {
        std::lock_guard<std::mutex> lock(app->reach_worker.mutex);
        app->reach_worker.retriever_start = app->model.retriever_running ? 0 : 1;
        app->reach_worker.pending_work = REACH_SETTINGS_REACH_WORK_RETRIEVER_TOGGLE;
        app->reach_worker.pending = 1;
    }
    app->reach_worker.cv.notify_one();
    app->dirty = 1;
}

static void reach_settings_schedule_retriever_rescan(reach_settings_app *app)
{
    if (app == nullptr || reach_settings_reach_worker_busy(app) ||
        reach_settings_ensure_reach_worker(app) != REACH_OK)
    {
        return;
    }
    reach_settings_model_set_retriever_rescanning(&app->model, 1);
    {
        std::lock_guard<std::mutex> lock(app->reach_worker.mutex);
        app->reach_worker.pending_work = REACH_SETTINGS_REACH_WORK_RETRIEVER_RESCAN;
        app->reach_worker.pending = 1;
    }
    app->reach_worker.cv.notify_one();
    app->dirty = 1;
}

static void reach_settings_schedule_install_rollback(reach_settings_app *app)
{
    if (app == nullptr || app->model.install_rollback_busy ||
        reach_settings_reach_worker_busy(app) ||
        reach_settings_ensure_reach_worker(app) != REACH_OK)
    {
        return;
    }
    reach_settings_model_set_install_rollback_state(&app->model, 1, nullptr);
    {
        std::lock_guard<std::mutex> lock(app->reach_worker.mutex);
        app->reach_worker.pending_work = REACH_SETTINGS_REACH_WORK_INSTALL_ROLLBACK;
        app->reach_worker.pending = 1;
    }
    app->reach_worker.cv.notify_one();
    app->dirty = 1;
}

static void reach_settings_refresh_install_actions(reach_settings_app *app)
{
    if (app == nullptr)
    {
        return;
    }
    wchar_t uninstaller[MAX_PATH] = {};
    const int32_t uninstall_available = reach_deploy_locate_uninstaller_exe(uninstaller, MAX_PATH);
    int32_t rollback_available = 0;
    wchar_t root[MAX_PATH] = {};
    if (reach_deploy_query_installed(root, ARRAYSIZE(root), nullptr, 0) != 0)
    {
        wchar_t old_exe[MAX_PATH] = {};
        if (swprintf_s(old_exe, L"%ls\\app.old\\reach.exe", root) > 0)
        {
            const DWORD attributes = GetFileAttributesW(old_exe);
            rollback_available = attributes != INVALID_FILE_ATTRIBUTES &&
                                 (attributes & FILE_ATTRIBUTE_DIRECTORY) == 0;
        }
    }
    reach_settings_model_set_install_actions(&app->model, uninstall_available, rollback_available);
}

static void reach_settings_apply_reach_progress(reach_settings_app *app)
{
    uint64_t received = app->reach_worker.received.load();
    uint64_t total = app->reach_worker.total.load();
    if (received != app->model.reach_download_received || total != app->model.reach_download_total)
    {
        app->model.reach_download_received = received;
        app->model.reach_download_total = total;
        app->dirty = 1;
    }
}

static void reach_settings_apply_reach_result(reach_settings_app *app)
{
    reach_settings_reach_worker *worker = &app->reach_worker;
    reach_settings_reach_work_type work = REACH_SETTINGS_REACH_WORK_NONE;
    reach_app_update_info info = {};
    reach_result result = REACH_ERROR;
    int32_t stage_outcome = 0;
    int32_t retriever_installed = 0;
    int32_t retriever_running = 0;
    int32_t rescan_ok = 0;
    int32_t rollback_outcome = 0;
    char retriever_version[64] = {};
    {
        std::lock_guard<std::mutex> lock(worker->mutex);
        if (!worker->completed)
        {
            return;
        }
        work = worker->completed_work;
        info = worker->info;
        result = worker->work_result;
        stage_outcome = worker->stage_outcome;
        retriever_installed = worker->retriever_installed;
        retriever_running = worker->retriever_running;
        rescan_ok = worker->rescan_ok;
        rollback_outcome = worker->rollback_outcome;
        strncpy(retriever_version, worker->retriever_version, sizeof(retriever_version));
        worker->completed = 0;
    }

    if (work == REACH_SETTINGS_REACH_WORK_CHECK)
    {
        reach_settings_model_apply_reach_check(&app->model, result == REACH_OK ? &info : nullptr,
                                               result == REACH_OK ? 1 : 0);
    }
    else if (work == REACH_SETTINGS_REACH_WORK_DOWNLOAD)
    {
        if (result == REACH_OK)
        {
            reach_settings_schedule_reach_stage(app);
        }
        else if (app->reach_cancel_requested.exchange(0) != 0)
        {
            reach_settings_model_apply_reach_stage(&app->model,
                                                   REACH_SETTINGS_REACH_UPDATE_CANCELLED);
        }
        else
        {
            reach_settings_model_apply_reach_stage(&app->model, REACH_SETTINGS_REACH_UPDATE_FAILED);
        }
    }
    else if (work == REACH_SETTINGS_REACH_WORK_STAGE)
    {
        reach_settings_reach_update_state state =
            stage_outcome == 2   ? REACH_SETTINGS_REACH_UPDATE_LAUNCHED
            : stage_outcome == 1 ? REACH_SETTINGS_REACH_UPDATE_CANCELLED
                                 : REACH_SETTINGS_REACH_UPDATE_FAILED;
        reach_settings_model_apply_reach_stage(&app->model, state);
    }
    else if (work == REACH_SETTINGS_REACH_WORK_RETRIEVER_REFRESH ||
             work == REACH_SETTINGS_REACH_WORK_RETRIEVER_TOGGLE)
    {
        if (work == REACH_SETTINGS_REACH_WORK_RETRIEVER_TOGGLE)
        {
            reach_settings_model_set_retriever_busy(&app->model, 0);
        }
        if (result == REACH_OK)
        {
            reach_settings_model_apply_retriever_state(&app->model, retriever_installed,
                                                       retriever_running);
            if (retriever_running && retriever_version[0] != 0)
            {
                reach_settings_model_set_retriever_version(&app->model, retriever_version);
            }
            reach_settings_model_set_retriever_notice(
                &app->model,
                retriever_installed ? "" : "Run Reach installer to enable File Search");
        }
        else if (work == REACH_SETTINGS_REACH_WORK_RETRIEVER_TOGGLE)
        {
            reach_settings_model_apply_retriever_state(&app->model, retriever_installed,
                                                       retriever_running);
            reach_settings_model_set_retriever_notice(&app->model,
                                                      "Could not toggle File Search service");
        }
    }
    else if (work == REACH_SETTINGS_REACH_WORK_RETRIEVER_RESCAN)
    {
        reach_settings_model_set_retriever_rescanning(&app->model, 0);
        reach_settings_model_set_retriever_notice(&app->model, rescan_ok ? "Index rebuilt"
                                                                         : "Index rebuild failed");
    }
    else if (work == REACH_SETTINGS_REACH_WORK_INSTALL_ROLLBACK)
    {
        reach_settings_model_set_install_rollback_state(&app->model, 0,
                                                        rollback_outcome == 1 ? "Rollback canceled."
                                                        : rollback_outcome == 3 ? "Rollback failed."
                                                                                : nullptr);
    }

    int32_t run_queued_retriever = 0;
    {
        std::lock_guard<std::mutex> lock(worker->mutex);
        if (worker->retriever_refresh_queued && !worker->pending && !worker->in_flight)
        {
            worker->retriever_refresh_queued = 0;
            run_queued_retriever = 1;
        }
    }
    if (run_queued_retriever)
    {
        reach_settings_schedule_retriever_refresh(app);
    }
    app->dirty = 1;
}

static void reach_settings_startup_worker_main(reach_settings_app *app)
{
    reach_settings_startup_worker *worker = &app->startup_worker;
    for (;;)
    {
        reach_settings_startup_work_type work = REACH_SETTINGS_STARTUP_WORK_NONE;
        reach_startup_app_entry target = {};
        int32_t target_enabled = 0;
        {
            std::unique_lock<std::mutex> lock(worker->mutex);
            worker->cv.wait(lock, [worker] { return worker->stop || worker->pending; });
            if (worker->stop)
            {
                return;
            }
            work = worker->pending_work;
            target = worker->target;
            target_enabled = worker->target_enabled;
            worker->pending = 0;
            worker->in_flight = 1;
        }

        reach_startup_app_list list = {};
        reach_result result = REACH_ERROR;
        if (work == REACH_SETTINGS_STARTUP_WORK_ENUMERATE)
        {
            if (app->startup_apps.ops.enumerate != nullptr)
            {
                result = app->startup_apps.ops.enumerate(app->startup_apps.apps, &list);
            }
        }
        else if (work == REACH_SETTINGS_STARTUP_WORK_SET_ENABLED)
        {
            if (app->startup_apps.ops.set_enabled != nullptr)
            {
                result = app->startup_apps.ops.set_enabled(app->startup_apps.apps, &target,
                                                           target_enabled);
            }
        }

        {
            std::lock_guard<std::mutex> lock(worker->mutex);
            worker->in_flight = 0;
            worker->completed = 1;
            worker->completed_work = work;
            worker->work_result = result;
            worker->list = list;
        }
        reach_settings_async_notify_any_thread(app);
    }
}

static reach_result reach_settings_ensure_startup_worker(reach_settings_app *app)
{
    if (app->startup_worker.thread_started)
    {
        return REACH_OK;
    }
    app->startup_worker.thread = std::thread(reach_settings_startup_worker_main, app);
    app->startup_worker.thread_started = 1;
    return REACH_OK;
}

static int32_t reach_settings_startup_worker_busy(reach_settings_app *app)
{
    std::lock_guard<std::mutex> lock(app->startup_worker.mutex);
    return app->startup_worker.pending || app->startup_worker.in_flight ||
           app->startup_worker.completed;
}

static void reach_settings_schedule_startup_refresh(reach_settings_app *app)
{
    if (app->startup_apps.ops.enumerate == nullptr || reach_settings_startup_worker_busy(app))
    {
        return;
    }
    if (reach_settings_ensure_startup_worker(app) != REACH_OK)
    {
        return;
    }
    {
        std::lock_guard<std::mutex> lock(app->startup_worker.mutex);
        app->startup_worker.pending = 1;
        app->startup_worker.pending_work = REACH_SETTINGS_STARTUP_WORK_ENUMERATE;
    }
    reach_settings_model_set_startup_status(&app->model, REACH_SETTINGS_STARTUP_STATUS_LOADING);
    app->startup_worker.cv.notify_one();
    app->dirty = 1;
}

static void reach_settings_schedule_startup_toggle(reach_settings_app *app, size_t index)
{
    if (app->startup_apps.ops.set_enabled == nullptr || index >= app->model.startup_apps.count ||
        app->model.startup_busy || reach_settings_startup_worker_busy(app))
    {
        return;
    }
    if (reach_settings_ensure_startup_worker(app) != REACH_OK)
    {
        return;
    }

    int32_t enabled = reach_settings_model_startup_enabled(&app->model, index) ? 0 : 1;
    {
        std::lock_guard<std::mutex> lock(app->startup_worker.mutex);
        app->startup_worker.pending = 1;
        app->startup_worker.pending_work = REACH_SETTINGS_STARTUP_WORK_SET_ENABLED;
        app->startup_worker.target = app->model.startup_apps.entries[index];
        app->startup_worker.target_enabled = enabled;
        app->startup_worker.target_index = index;
    }
    reach_settings_model_set_startup_enabled(&app->model, index, enabled);
    reach_settings_model_set_startup_busy(&app->model, 1);
    reach_settings_model_set_startup_status(&app->model, REACH_SETTINGS_STARTUP_STATUS_NONE);
    app->startup_worker.cv.notify_one();
    app->dirty = 1;
}

static void reach_settings_refresh_startup_icons(reach_settings_app *app)
{
    if (app->icon_service == nullptr)
    {
        return;
    }

    int32_t size_px = (int32_t)(32.0f * reach_settings_app_scale(app));
    for (size_t index = 0; index < app->model.startup_apps.count; ++index)
    {
        const reach_startup_app_entry *entry = &app->model.startup_apps.entries[index];
        const uint16_t *path = entry->executable[0] != 0 ? entry->executable : entry->command;
        reach_settings_model_set_startup_icon(
            &app->model, index, reach_icon_service_get(app->icon_service, path, size_px));
    }
}

static void reach_settings_refresh_retriever_icon(reach_settings_app *app)
{
    if (app == nullptr || app->icon_service == nullptr)
    {
        return;
    }

    wchar_t module_path[MAX_PATH] = {};
    DWORD length = GetModuleFileNameW(nullptr, module_path, MAX_PATH);
    if (length == 0 || length >= MAX_PATH)
    {
        return;
    }

    wchar_t ref[MAX_PATH + 16] = {};
    if (swprintf_s(ref, L"%ls,-103", module_path) <= 0)
    {
        return;
    }

    int32_t size_px = (int32_t)(32.0f * reach_settings_app_scale(app));
    app->model.retriever_icon_id =
        reach_icon_service_get(app->icon_service, reinterpret_cast<const uint16_t *>(ref), size_px);
}

static void reach_settings_refresh_installed_app_icons(reach_settings_app *app)
{
    if (app->icon_service == nullptr)
    {
        return;
    }

    int32_t size_px = (int32_t)(32.0f * reach_settings_app_scale(app));
    for (size_t index = 0; index < app->model.installed_apps.count; ++index)
    {
        const reach_installed_app *entry = &app->model.installed_apps.entries[index];
        app->model.installed_app_icons[index] =
            reach_icon_service_get(app->icon_service, entry->icon_ref, size_px);
    }
}

static void reach_settings_apply_installed_apps_snapshot(reach_settings_app *app)
{
    std::unique_ptr<reach_installed_apps_snapshot> snapshot(new (std::nothrow)
                                                                reach_installed_apps_snapshot());
    if (snapshot == nullptr || app->installed_apps_service == nullptr ||
        !reach_installed_apps_service_take(app->installed_apps_service, snapshot.get()))
    {
        return;
    }
    reach_settings_model_apply_installed_apps(&app->model, &snapshot->apps);
    reach_settings_refresh_installed_app_icons(app);
    if (snapshot->completed_command != REACH_INSTALLED_APPS_COMMAND_REFRESH &&
        !snapshot->command_succeeded)
    {
        reach_settings_model_set_installed_apps_status(
            &app->model, REACH_SETTINGS_APPLICATIONS_STATUS_ACTION_FAILED);
    }
    app->dirty = 1;
}

static void reach_settings_apply_startup_result(reach_settings_app *app)
{
    reach_settings_startup_worker *worker = &app->startup_worker;
    reach_settings_startup_work_type work = REACH_SETTINGS_STARTUP_WORK_NONE;
    reach_startup_app_list list = {};
    reach_result result = REACH_ERROR;
    size_t index = 0;
    int32_t enabled = 0;
    {
        std::lock_guard<std::mutex> lock(worker->mutex);
        if (!worker->completed)
        {
            return;
        }
        work = worker->completed_work;
        list = worker->list;
        result = worker->work_result;
        index = worker->target_index;
        enabled = worker->target_enabled;
        worker->completed = 0;
    }

    if (work == REACH_SETTINGS_STARTUP_WORK_ENUMERATE)
    {
        if (result == REACH_OK)
        {
            reach_settings_model_apply_startup_apps(&app->model, &list);
            reach_settings_refresh_startup_icons(app);
        }
        else
        {
            reach_settings_model_apply_startup_apps(&app->model, nullptr);
            reach_settings_model_set_startup_status(&app->model,
                                                    REACH_SETTINGS_STARTUP_STATUS_FAILED);
        }
    }
    else if (work == REACH_SETTINGS_STARTUP_WORK_SET_ENABLED)
    {
        reach_settings_model_set_startup_busy(&app->model, 0);
        if (result != REACH_OK)
        {
            reach_settings_model_set_startup_enabled(&app->model, index, !enabled);
            reach_settings_model_set_startup_status(&app->model,
                                                    REACH_SETTINGS_STARTUP_STATUS_FAILED);
        }
    }
    app->dirty = 1;
}

static void reach_settings_async_notify_any_thread(void *user)
{
    reach_settings_app *app = static_cast<reach_settings_app *>(user);
    if (app != nullptr)
    {
        int32_t pending = app->async_notify.exchange(1);
        if (!pending && app->notify != nullptr)
            app->notify(app->notify_user);
    }
}

static void reach_settings_request_bluetooth_radio(reach_settings_app *app)
{
    if (app->system_status != nullptr)
    {
        reach_system_status_refresh_system(app->system_status,
                                           REACH_SYSTEM_CONTROLS_CHANGE_BLUETOOTH);
    }
}

static void reach_settings_apply_bluetooth_radio(reach_settings_app *app,
                                                 const reach_bluetooth_state *state)
{
    int32_t stop_scan = app->model.bluetooth.scanning ||
                        app->model.bluetooth.status == REACH_BLUETOOTH_SESSION_STATUS_SCANNING;
    reach_settings_model_set_bluetooth_radio(&app->model, *state);
    if ((!state->available || !state->enabled) && app->bluetooth_service != nullptr && stop_scan)
    {
        reach_bluetooth_service_set_scan_enabled(app->bluetooth_service, 0);
    }
}

static void reach_settings_on_system_controls_changed_any_thread(void *user, uint32_t change_flags)
{
    reach_settings_app *app = static_cast<reach_settings_app *>(user);
    if (app != nullptr && change_flags != 0)
    {
        app->system_controls_change_flags.fetch_or(change_flags);
        reach_settings_async_notify_any_thread(app);
    }
}

static void reach_settings_enter_wifi_page(reach_settings_app *app)
{
    if (app->wifi_service == nullptr)
    {
        return;
    }
    reach_bluetooth_service_set_scan_enabled(app->bluetooth_service, 0);
    reach_wifi_service_refresh(app->wifi_service);
    app->dirty = 1;
}

static void reach_settings_enter_bluetooth_page(reach_settings_app *app)
{
    if (app->bluetooth_service == nullptr)
    {
        return;
    }
    reach_settings_request_bluetooth_radio(app);
    reach_bluetooth_service_refresh(app->bluetooth_service);
    app->dirty = 1;
}

static void reach_settings_enter_applications_page(reach_settings_app *app)
{
    if (app->installed_apps_service == nullptr)
    {
        reach_settings_model_set_installed_apps_status(&app->model,
                                                       REACH_SETTINGS_APPLICATIONS_STATUS_FAILED);
        return;
    }
    reach_settings_model_set_installed_apps_busy(&app->model, 1);
    reach_settings_model_set_installed_apps_status(&app->model,
                                                   REACH_SETTINGS_APPLICATIONS_STATUS_LOADING);
    reach_installed_apps_service_refresh(app->installed_apps_service);
    app->dirty = 1;
}

static void reach_settings_handle_applications_action(reach_settings_app *app,
                                                      reach_settings_hit_result hit)
{
    if (app->installed_apps_service == nullptr || app->model.installed_apps_busy ||
        hit.installed_app_index >= app->model.installed_apps.count)
    {
        return;
    }
    const reach_installed_app *entry = &app->model.installed_apps.entries[hit.installed_app_index];
    if (hit.type == REACH_SETTINGS_HIT_APPLICATION_UNINSTALL && entry->can_uninstall)
    {
        reach_installed_apps_service_uninstall(app->installed_apps_service,
                                               hit.installed_app_index);
    }
    else
    {
        return;
    }
    reach_settings_model_set_installed_apps_busy(&app->model, 1);
    reach_settings_model_set_installed_apps_status(&app->model,
                                                   REACH_SETTINGS_APPLICATIONS_STATUS_LOADING);
    app->dirty = 1;
}

static void reach_settings_leave_radio_pages(reach_settings_app *app, reach_settings_page page)
{
    if (page != REACH_SETTINGS_PAGE_BLUETOOTH && app->bluetooth_service != nullptr &&
        app->model.bluetooth.scanning)
    {
        reach_bluetooth_service_set_scan_enabled(app->bluetooth_service, 0);
        reach_settings_model_set_bluetooth_status(&app->model, REACH_BLUETOOTH_SESSION_STATUS_IDLE,
                                                  nullptr);
    }
    if (page != REACH_SETTINGS_PAGE_WIFI)
    {
        reach_settings_model_wifi_clear_secrets(&app->model);
    }
}

static void reach_settings_apply_wifi_snapshot(reach_settings_app *app)
{
    reach_wifi_snapshot snapshot = {};
    if (app->wifi_service == nullptr || !reach_wifi_service_take(app->wifi_service, &snapshot))
    {
        return;
    }
    reach_settings_model_apply_wifi_snapshot(&app->model, &snapshot);
    app->dirty = 1;
}

static void reach_settings_refresh_bluetooth_icons(reach_settings_app *app)
{
    if (app->icon_service == nullptr)
    {
        return;
    }

    int32_t size_px = (int32_t)(32.0f * reach_settings_app_scale(app));
    for (size_t index = 0; index < app->model.bluetooth.devices.count; ++index)
    {
        const uint16_t *path = app->model.bluetooth.devices.devices[index].icon_path;
        reach_settings_model_set_bluetooth_icon(
            &app->model, index, reach_icon_service_get(app->icon_service, path, size_px));
    }
}

static void reach_settings_apply_bluetooth_snapshot(reach_settings_app *app)
{
    reach_bluetooth_snapshot snapshot = {};
    if (app->bluetooth_service == nullptr ||
        !reach_bluetooth_service_take(app->bluetooth_service, &snapshot))
    {
        return;
    }
    reach_settings_model_apply_bluetooth_snapshot(&app->model, &snapshot);
    reach_settings_refresh_bluetooth_icons(app);
    app->dirty = 1;
}

static void reach_settings_submit_password_change(reach_settings_app *app)
{
    if (app->user_account.ops.verify_password != nullptr)
    {
        int32_t current_valid = 1;
        if (app->user_account.ops.verify_password(
                app->user_account.account,
                app->model.account_password_edits[REACH_SETTINGS_ACCOUNT_FIELD_CURRENT].text,
                &current_valid) == REACH_OK &&
            !current_valid)
        {
            reach_settings_model_account_apply_status(&app->model,
                                                      REACH_SETTINGS_ACCOUNT_STATUS_WRONG_CURRENT);
            return;
        }
    }
    if (!reach_settings_model_account_submit_ready(&app->model))
    {
        return;
    }
    if (app->user_account.ops.change_password == nullptr)
    {
        reach_settings_model_account_apply_status(&app->model, REACH_SETTINGS_ACCOUNT_STATUS_ERROR);
        return;
    }
    reach_user_account_password_status status = REACH_USER_ACCOUNT_PASSWORD_FAILED;
    reach_result result = app->user_account.ops.change_password(
        app->user_account.account,
        app->model.account_password_edits[REACH_SETTINGS_ACCOUNT_FIELD_CURRENT].text,
        app->model.account_password_edits[REACH_SETTINGS_ACCOUNT_FIELD_NEW].text, &status);
    int32_t model_status = REACH_SETTINGS_ACCOUNT_STATUS_ERROR;
    if (result == REACH_OK && status == REACH_USER_ACCOUNT_PASSWORD_CHANGED)
    {
        model_status = REACH_SETTINGS_ACCOUNT_STATUS_SUCCESS;
    }
    else if (status == REACH_USER_ACCOUNT_PASSWORD_WRONG_CURRENT)
    {
        model_status = REACH_SETTINGS_ACCOUNT_STATUS_WRONG_CURRENT;
    }
    else if (status == REACH_USER_ACCOUNT_PASSWORD_POLICY)
    {
        model_status = REACH_SETTINGS_ACCOUNT_STATUS_POLICY;
    }
    reach_settings_model_account_apply_status(&app->model, model_status);
}

static int32_t reach_settings_hit_is_button(reach_settings_hit_type type)
{
    return type == REACH_SETTINGS_HIT_UPDATE_REFRESH || type == REACH_SETTINGS_HIT_UPDATE_INSTALL ||
           type == REACH_SETTINGS_HIT_UPDATE_RESTART || type == REACH_SETTINGS_HIT_REACH_UPDATE ||
           type == REACH_SETTINGS_HIT_RETRIEVER_RESCAN ||
           type == REACH_SETTINGS_HIT_INSTALL_UNINSTALL ||
           type == REACH_SETTINGS_HIT_INSTALL_ROLLBACK ||
           type == REACH_SETTINGS_HIT_DIAGNOSTICS_OPEN ||
           type == REACH_SETTINGS_HIT_DIAGNOSTICS_CLEAR || type == REACH_SETTINGS_HIT_POWER_APPLY ||
           type == REACH_SETTINGS_HIT_ACCOUNT_PASSWORD ||
           type == REACH_SETTINGS_HIT_APPLICATION_UNINSTALL ||
           type == REACH_SETTINGS_HIT_TOP_BAR_NOW_PLAYING_PICKER_OPEN ||
           type == REACH_SETTINGS_HIT_TOP_BAR_NOW_PLAYING_PICKER_BACK ||
           type == REACH_SETTINGS_HIT_TOP_BAR_NOW_PLAYING_PICKER_SELECT ||
           type == REACH_SETTINGS_HIT_NOTIFICATION_SOUND_PLAY ||
           type == REACH_SETTINGS_HIT_NOTIFICATION_SOUND_BROWSE ||
           type == REACH_SETTINGS_HIT_WALLPAPER_BROWSE ||
           type == REACH_SETTINGS_HIT_WALLPAPER_DISMISS ||
           type == REACH_SETTINGS_HIT_WALLPAPER_REMOVE || type == REACH_SETTINGS_HIT_WIFI_SCAN ||
           type == REACH_SETTINGS_HIT_WIFI_ADD || type == REACH_SETTINGS_HIT_WIFI_KNOWN ||
           type == REACH_SETTINGS_HIT_WIFI_BACK || type == REACH_SETTINGS_HIT_WIFI_SHOW_KEY ||
           type == REACH_SETTINGS_HIT_WIFI_CONNECT || type == REACH_SETTINGS_HIT_WIFI_DISCONNECT ||
           type == REACH_SETTINGS_HIT_WIFI_FORGET || type == REACH_SETTINGS_HIT_WIFI_ADD_SHOW_KEY ||
           type == REACH_SETTINGS_HIT_WIFI_ADD_SUBMIT ||
           type == REACH_SETTINGS_HIT_BLUETOOTH_SCAN ||
           type == REACH_SETTINGS_HIT_BLUETOOTH_ACTION ||
           type == REACH_SETTINGS_HIT_BLUETOOTH_PIN_ACCEPT ||
           type == REACH_SETTINGS_HIT_BLUETOOTH_PIN_REJECT;
}

static int32_t reach_settings_hit_is_window_button(reach_settings_hit_type type)
{
    return type == REACH_SETTINGS_HIT_CLOSE || type == REACH_SETTINGS_HIT_MINIMIZE;
}

static void reach_settings_play_notification_sound(reach_settings_app *app)
{
    const reach_config_notification_sound sound =
        reach_settings_model_notification_sound(&app->model);
    if (!REACH_FLAT_PORT_PRESENT(app->system_sound, play) ||
        sound == REACH_CONFIG_NOTIFICATION_SOUND_NONE)
    {
        return;
    }
    app->system_sound.play(app->system_sound.userdata, REACH_SYSTEM_SOUND_NOTIFICATION,
                           sound == REACH_CONFIG_NOTIFICATION_SOUND_CUSTOM
                               ? reach_settings_model_notification_sound_path(&app->model)
                               : nullptr);
}

static void reach_settings_browse_notification_sound(reach_settings_app *app)
{
    if (REACH_FLAT_PORT_PRESENT(app->file_picker, open))
    {
        reach_file_picker_request request = {};
        request.owner = app->window.ops.native_id(app->window.window);
        request.title = (const uint16_t *)u"Choose a notification sound";
        request.filter_label = (const uint16_t *)u"Sounds (*.wav)";
        request.filter_pattern = (const uint16_t *)u"*.wav";
        request.folder = REACH_FILE_PICKER_FOLDER_SYSTEM_SOUNDS;
        (void)app->file_picker.open(app->file_picker.userdata, &request,
                                    reach_settings_async_notify_any_thread, app);
    }
}

static void reach_settings_select_notification_sound(reach_settings_app *app,
                                                     reach_config_notification_sound sound)
{
    if (sound == REACH_CONFIG_NOTIFICATION_SOUND_CUSTOM &&
        reach_settings_model_notification_sound_path(&app->model)[0] == 0)
    {
        reach_settings_browse_notification_sound(app);
        return;
    }
    if (reach_settings_model_select_notification_sound(&app->model, sound))
    {
        reach_settings_save_notification_config(app);
        app->dirty = 1;
    }
}

static void reach_settings_apply_picked_sound(reach_settings_app *app)
{
    uint16_t path[260] = {};
    if (!REACH_FLAT_PORT_PRESENT(app->file_picker, open) ||
        !app->file_picker.take(app->file_picker.userdata, path, 260))
    {
        return;
    }
    reach_settings_model_pick_notification_sound(&app->model, path);
    reach_settings_save_notification_config(app);
    reach_settings_play_notification_sound(app);
    app->dirty = 1;
}

static void reach_settings_browse_wallpaper(reach_settings_app *app)
{
    if (REACH_FLAT_PORT_PRESENT(app->wallpaper_picker, open))
    {
        reach_file_picker_request request = {};
        request.owner = app->window.ops.native_id(app->window.window);
        request.title = (const uint16_t *)u"Add wallpaper pictures";
        const size_t monitor_index = app->model.wallpaper_monitor_index;
        request.filter_label = (const uint16_t *)u"Pictures";
        request.filter_pattern =
            (const uint16_t *)u"*.jpg;*.jpeg;*.jfif;*.png;*.bmp;*.webp;*.tif;*.tiff;*.gif;"
                              u"*.heic;*.heif;*.avif;*.wdp;*.jxr";
        request.multiple = 1;
        if (app->wallpaper_picker.open(app->wallpaper_picker.userdata, &request,
                                       reach_settings_async_notify_any_thread, app) == REACH_OK)
        {
            app->wallpaper_picker_monitor = monitor_index;
        }
    }
}

static void reach_settings_release_evicted_pictures(reach_settings_app *app)
{
    uint64_t image_ids[32] = {};
    size_t count = 0;
    while ((count = reach_icon_service_take_evicted(app->picture_service, image_ids, 32)) > 0)
    {
        for (size_t image = 0; image < count; ++image)
        {
            app->renderer.ops.release_icon(app->renderer.backend, image_ids[image]);
        }
    }
}

static void reach_settings_load_wallpaper_thumbnails(reach_settings_app *app)
{
    const float scale = reach_settings_app_scale(app);
    const int32_t preview_px = (int32_t)(REACH_SETTINGS_WALLPAPER_PREVIEW_WIDTH * scale);
    const int32_t thumbnail_px = (int32_t)(REACH_SETTINGS_WALLPAPER_THUMBNAIL_WIDTH * scale);
    for (size_t index = 0; index < app->model.wallpaper_monitor_count; ++index)
    {
        app->model.wallpaper_monitors[index].preview = reach_icon_service_get(
            app->picture_service, reach_settings_model_monitor_wallpaper(&app->model, index),
            preview_px);
    }
    for (size_t index = 0; index < app->model.wallpaper_picture_count; ++index)
    {
        reach_settings_wallpaper_picture *picture = &app->model.wallpaper_pictures[index];
        picture->thumbnail =
            reach_icon_service_get(app->picture_service, picture->path, thumbnail_px);
    }
}

static void reach_settings_load_wallpaper_monitors(reach_settings_app *app)
{
    if (!REACH_PORT_PRESENT(app->monitors))
    {
        return;
    }
    reach_rect_i32 bounds[REACH_MAX_WALLPAPER_MONITORS] = {};
    size_t count = 0;
    reach_monitor_info monitor = {};
    while (count < REACH_MAX_WALLPAPER_MONITORS &&
           app->monitors.ops.get(app->monitors.list, count, &monitor))
    {
        bounds[count++] = monitor.bounds;
    }
    if (app->model.wallpaper_monitor_count != count)
    {
        ++app->wallpaper_show_generation;
    }
    reach_settings_model_set_wallpaper_monitors(&app->model, bounds, count);
}

static void reach_settings_list_wallpapers(reach_settings_app *app)
{
    if (app->model.selected_page != REACH_SETTINGS_PAGE_WALLPAPER)
    {
        return;
    }
    reach_settings_load_wallpaper_monitors(app);
    reach_settings_load_wallpaper_thumbnails(app);
    if (REACH_FLAT_PORT_PRESENT(app->wallpaper_library, keep))
    {
        const uint16_t *shown[REACH_MAX_WALLPAPER_MONITORS] = {
            reach_settings_model_wallpaper(&app->model)};
        const size_t count = app->model.wallpaper_monitor_count;
        for (size_t index = 0; index < count; ++index)
        {
            shown[index] = reach_settings_model_monitor_wallpaper(&app->model, index);
        }
        (void)app->wallpaper_library.list(app->wallpaper_library.userdata, shown,
                                          count > 0 ? count : 1);
    }
}

static void reach_settings_cancel_press(reach_settings_app *app);

static void reach_settings_apply_wallpaper_listing(reach_settings_app *app)
{
    if (!REACH_FLAT_PORT_PRESENT(app->wallpaper_library, keep) ||
        !app->wallpaper_library.take_listing(app->wallpaper_library.userdata,
                                             &app->wallpaper_listing))
    {
        return;
    }
    std::vector<std::u16string> prev_paths;
    prev_paths.reserve(app->model.wallpaper_picture_count);
    for (size_t index = 0; index < app->model.wallpaper_picture_count; ++index)
    {
        prev_paths.emplace_back(
            reinterpret_cast<const char16_t *>(app->model.wallpaper_pictures[index].path));
    }
    const uint64_t target = app->model.button_pressable.target;
    const size_t pressed = (uint32_t)target;
    const uint64_t type = target >> 32;
    uint16_t path[260] = {};
    if ((type == REACH_SETTINGS_HIT_WALLPAPER_PICTURE ||
         type == REACH_SETTINGS_HIT_WALLPAPER_REMOVE) &&
        pressed < app->model.wallpaper_picture_count)
    {
        (void)reach_copy_utf16(path, 260, app->model.wallpaper_pictures[pressed].path);
    }
    reach_settings_model_set_wallpaper_pictures(&app->model, &app->wallpaper_listing);
    for (const std::u16string &prev_path : prev_paths)
    {
        const uint16_t *prev = reinterpret_cast<const uint16_t *>(prev_path.c_str());
        if (reach_settings_model_uses_wallpaper(&app->model, prev))
        {
            continue;
        }
        int32_t still_listed = 0;
        for (size_t cur = 0; cur < app->model.wallpaper_picture_count; ++cur)
        {
            if (reach_path_equals(app->model.wallpaper_pictures[cur].path, prev))
            {
                still_listed = 1;
                break;
            }
        }
        if (!still_listed)
        {
            reach_icon_service_forget(app->picture_service, prev);
        }
    }
    reach_settings_release_evicted_pictures(app);
    if (path[0] != 0 && (pressed >= app->model.wallpaper_picture_count ||
                         !reach_path_equals(app->model.wallpaper_pictures[pressed].path, path)))
    {
        reach_settings_cancel_press(app);
    }
    reach_settings_load_wallpaper_thumbnails(app);
    app->dirty = 1;
}

static int32_t reach_settings_keep_wallpaper(reach_settings_app *app, const uint16_t *path,
                                             reach_wallpaper_keep_reason reason,
                                             size_t monitor_index)
{
    if (!REACH_FLAT_PORT_PRESENT(app->wallpaper_library, keep) ||
        app->wallpaper_library.keep(app->wallpaper_library.userdata, path, reason, monitor_index) !=
            REACH_OK)
    {
        return 0;
    }
    if (reason == REACH_WALLPAPER_KEEP_TO_SHOW)
    {
        ++app->wallpaper_show_generation;
        app->wallpaper_show_generations.push_back(app->wallpaper_show_generation);
        ++app->wallpapers_to_show;
    }
    else if (reason == REACH_WALLPAPER_KEEP_TO_ADD)
    {
        app->wallpaper_add_generations.push_back(app->wallpaper_show_generation);
        ++app->wallpapers_to_add;
    }
    return 1;
}

static void reach_settings_keep_replaced_wallpaper(reach_settings_app *app, const uint16_t *path)
{
    if (path[0] != 0 && !reach_settings_model_uses_wallpaper(&app->model, path) &&
        !reach_settings_model_keeps_wallpaper(&app->model, path))
    {
        (void)reach_settings_keep_wallpaper(app, path, REACH_WALLPAPER_KEEP_REPLACED, 0);
    }
}

static void reach_settings_save_wallpapers(reach_settings_app *app, int32_t relist)
{
    std::unique_ptr<reach_config_snapshot> replaced(new (std::nothrow) reach_config_snapshot());
    if (replaced != nullptr &&
        reach_config_service_snapshot(app->config_service, replaced.get()) == REACH_OK)
    {
        reach_settings_keep_replaced_wallpaper(app, replaced->wallpaper_path);
        for (const auto &path : replaced->monitor_wallpaper_paths)
        {
            reach_settings_keep_replaced_wallpaper(app, path);
        }
    }
    (void)reach_config_service_set_wallpapers(
        app->config_service, app->model.wallpaper_path, app->model.monitor_wallpaper_paths,
        &app->model.wallpaper_look, app->model.monitor_wallpaper_looks,
        REACH_MAX_WALLPAPER_MONITORS);
    if (relist)
    {
        reach_settings_list_wallpapers(app);
    }
    app->dirty = 1;
}

static void reach_settings_remove_wallpaper(reach_settings_app *app, size_t index)
{
    std::unique_ptr<reach_config_snapshot> snapshot(new (std::nothrow) reach_config_snapshot());
    if (index >= app->model.wallpaper_picture_count || app->wallpapers_to_show > 0 ||
        !REACH_FLAT_PORT_PRESENT(app->wallpaper_library, keep) || snapshot == nullptr ||
        reach_config_service_snapshot(app->config_service, snapshot.get()) != REACH_OK ||
        reach_settings_wallpaper_in_use(snapshot.get(), app->model.wallpaper_pictures[index].path))
    {
        return;
    }
    uint16_t path[260] = {};
    reach_copy_utf16(path, 260, app->model.wallpaper_pictures[index].path);
    reach_settings_model_remove_wallpaper_picture(&app->model, index);
    reach_icon_service_forget(app->picture_service, path);
    reach_settings_release_evicted_pictures(app);
    (void)app->wallpaper_library.remove(app->wallpaper_library.userdata, path);
    reach_settings_list_wallpapers(app);
    app->dirty = 1;
}

static void reach_settings_keep_picked_wallpapers(reach_settings_app *app)
{
    if (!REACH_FLAT_PORT_PRESENT(app->wallpaper_picker, open))
    {
        return;
    }
    uint16_t path[260] = {};
    reach_wallpaper_keep_reason reason = REACH_WALLPAPER_KEEP_TO_SHOW;
    while (app->wallpaper_picker.take(app->wallpaper_picker.userdata, path, 260))
    {
        if (reason == REACH_WALLPAPER_KEEP_TO_SHOW)
        {
            reach_settings_model_set_wallpaper_problem(&app->model, REACH_WALLPAPER_KEEP_OK,
                                                       nullptr);
        }
        if (!reach_settings_keep_wallpaper(app, path, reason, app->wallpaper_picker_monitor))
        {
            reach_settings_model_set_wallpaper_problem(&app->model,
                                                       REACH_WALLPAPER_KEEP_COPY_FAILED, path);
        }
        reason = REACH_WALLPAPER_KEEP_TO_ADD;
        app->dirty = 1;
    }
}

static void reach_settings_apply_kept_wallpapers(reach_settings_app *app)
{
    if (!REACH_FLAT_PORT_PRESENT(app->wallpaper_library, keep))
    {
        return;
    }
    int32_t needs_list = 0;
    int32_t dirty = 0;
    reach_wallpaper_keep_result kept = {};
    while (app->wallpaper_library.take_kept(app->wallpaper_library.userdata, &kept))
    {
        dirty = 1;
        int32_t show_current = 1;
        int32_t add_current = 1;
        if (kept.reason == REACH_WALLPAPER_KEEP_TO_SHOW)
        {
            if (app->wallpapers_to_show > 0)
            {
                --app->wallpapers_to_show;
            }
            if (!app->wallpaper_show_generations.empty())
            {
                const uint64_t generation = app->wallpaper_show_generations.front();
                app->wallpaper_show_generations.pop_front();
                show_current = generation == app->wallpaper_show_generation;
            }
            else
            {
                show_current = 0;
            }
        }
        else if (kept.reason == REACH_WALLPAPER_KEEP_TO_ADD)
        {
            if (app->wallpapers_to_add > 0)
            {
                --app->wallpapers_to_add;
            }
            if (!app->wallpaper_add_generations.empty())
            {
                const uint64_t generation = app->wallpaper_add_generations.front();
                app->wallpaper_add_generations.pop_front();
                add_current = generation == app->wallpaper_show_generation;
            }
            else
            {
                add_current = 0;
            }
        }

        const size_t monitor_limit =
            app->model.wallpaper_monitor_count > 0 ? app->model.wallpaper_monitor_count : 1;
        if (kept.status == REACH_WALLPAPER_KEEP_OK && kept.reason == REACH_WALLPAPER_KEEP_TO_SHOW)
        {
            if (show_current && kept.monitor_index < monitor_limit)
            {
                reach_settings_model_replace_wallpaper(&app->model, kept.source, kept.path);
                reach_settings_model_choose_wallpaper(&app->model, kept.monitor_index, kept.path);
                reach_settings_save_wallpapers(app, 0);
                needs_list = 1;
            }
        }
        else if (kept.status == REACH_WALLPAPER_KEEP_OK &&
                 kept.reason == REACH_WALLPAPER_KEEP_TO_ADD)
        {
            if (app->wallpapers_to_add == 0)
            {
                needs_list = 1;
            }
        }
        else if (kept.status != REACH_WALLPAPER_KEEP_OK &&
                 kept.reason != REACH_WALLPAPER_KEEP_REPLACED)
        {
            if (kept.reason == REACH_WALLPAPER_KEEP_TO_SHOW)
            {
                if (show_current)
                {
                    reach_settings_model_set_wallpaper_problem(&app->model, kept.status,
                                                               kept.source);
                }
            }
            else if (add_current && app->wallpapers_to_show == 0)
            {
                reach_settings_model_set_wallpaper_problem(&app->model, kept.status, kept.source);
            }
            if (app->wallpapers_to_add == 0)
            {
                needs_list = 1;
            }
        }
    }
    if (needs_list)
    {
        reach_settings_list_wallpapers(app);
    }
    if (dirty)
    {
        app->dirty = 1;
    }
}

static uint64_t reach_settings_pressable_target(reach_settings_hit_result hit)
{
    uint32_t detail = 0;
    switch (hit.type)
    {
    case REACH_SETTINGS_HIT_NAV_ITEM:
        detail = (uint32_t)hit.page;
        break;
    case REACH_SETTINGS_HIT_UPDATE_CHECKBOX:
        detail = (uint32_t)hit.update_index;
        break;
    case REACH_SETTINGS_HIT_POWER_OPTION:
        detail = ((uint32_t)hit.power_timer << 16) | ((uint32_t)hit.power_option << 8) |
                 (uint32_t)hit.power_custom_field;
        break;
    case REACH_SETTINGS_HIT_POWER_WAIT_TOGGLE:
        detail = (uint32_t)hit.power_timer;
        break;
    case REACH_SETTINGS_HIT_ACCOUNT_PASSWORD_FIELD:
        detail = (uint32_t)hit.account_field;
        break;
    case REACH_SETTINGS_HIT_WIDGET_CHECKBOX:
    case REACH_SETTINGS_HIT_WIDGET_GLASS_TOGGLE:
        detail = (uint32_t)hit.widget_index;
        break;
    case REACH_SETTINGS_HIT_STARTUP_TOGGLE:
        detail = (uint32_t)hit.startup_index;
        break;
    case REACH_SETTINGS_HIT_APPLICATION_UNINSTALL:
    case REACH_SETTINGS_HIT_TOP_BAR_NOW_PLAYING_PICKER_SELECT:
        detail = (uint32_t)hit.installed_app_index;
        break;
    case REACH_SETTINGS_HIT_THEME_WINDOWS_SYSTEM_THEME:
    case REACH_SETTINGS_HIT_THEME_WINDOWS_APP_THEME:
        detail = (uint32_t)hit.theme_preference;
        break;
    case REACH_SETTINGS_HIT_THEME_REACH:
        detail = (uint32_t)hit.theme_light;
        break;
    case REACH_SETTINGS_HIT_THEME_ACCENT:
        detail = (uint32_t)hit.accent_preset;
        break;
    case REACH_SETTINGS_HIT_TOP_BAR_STYLE:
        detail = (uint32_t)hit.top_bar_style;
        break;
    case REACH_SETTINGS_HIT_TOP_BAR_TRANSPARENT_TEXT:
        detail = (uint32_t)hit.top_bar_transparent_text;
        break;
    case REACH_SETTINGS_HIT_NOTIFICATION_SOUND:
        detail = (uint32_t)hit.notification_sound;
        break;
    case REACH_SETTINGS_HIT_WALLPAPER_MONITOR:
    case REACH_SETTINGS_HIT_WALLPAPER_FIT:
    case REACH_SETTINGS_HIT_WALLPAPER_COLOR:
    case REACH_SETTINGS_HIT_WALLPAPER_PICTURE:
    case REACH_SETTINGS_HIT_WALLPAPER_REMOVE:
        detail = (uint32_t)hit.wallpaper_index;
        break;
    case REACH_SETTINGS_HIT_WIFI_ROW:
        detail = (uint32_t)hit.wifi_index;
        break;
    case REACH_SETTINGS_HIT_WIFI_ADD_SECURITY:
        detail = (uint32_t)hit.wifi_security_option;
        break;
    case REACH_SETTINGS_HIT_BLUETOOTH_ROW:
        detail = (uint32_t)hit.bluetooth_index;
        break;
    case REACH_SETTINGS_HIT_NIGHT_LIGHT_PART:
        detail = (uint32_t)hit.night_light_part;
        break;
    case REACH_SETTINGS_HIT_NIGHT_LIGHT_STEP:
        detail = (uint32_t)(hit.night_light_part * 2 + (hit.night_light_step > 0 ? 1 : 0));
        break;
    case REACH_SETTINGS_HIT_NONE:
    case REACH_SETTINGS_HIT_PAGE_SCROLLBAR_TRACK:
    case REACH_SETTINGS_HIT_PAGE_SCROLLBAR_THUMB:
    case REACH_SETTINGS_HIT_TOP_BAR_NOW_PLAYING_PICKER_SCROLLBAR_TRACK:
    case REACH_SETTINGS_HIT_TOP_BAR_NOW_PLAYING_PICKER_SCROLLBAR_THUMB:
    case REACH_SETTINGS_HIT_UPDATE_SCROLLBAR_TRACK:
    case REACH_SETTINGS_HIT_UPDATE_SCROLLBAR_THUMB:
    case REACH_SETTINGS_HIT_STARTUP_SCROLLBAR_TRACK:
    case REACH_SETTINGS_HIT_STARTUP_SCROLLBAR_THUMB:
    case REACH_SETTINGS_HIT_APPLICATION_SCROLLBAR_TRACK:
    case REACH_SETTINGS_HIT_APPLICATION_SCROLLBAR_THUMB:
    case REACH_SETTINGS_HIT_WIFI_SCROLLBAR_TRACK:
    case REACH_SETTINGS_HIT_WIFI_SCROLLBAR_THUMB:
    case REACH_SETTINGS_HIT_BLUETOOTH_SCROLLBAR_TRACK:
    case REACH_SETTINGS_HIT_BLUETOOTH_SCROLLBAR_THUMB:
    case REACH_SETTINGS_HIT_WALLPAPER_SCROLLBAR_TRACK:
    case REACH_SETTINGS_HIT_WALLPAPER_SCROLLBAR_THUMB:
    case REACH_SETTINGS_HIT_DOCK_SIZE:
        return REACH_PRESSABLE_TARGET_NONE;
    default:
        break;
    }
    return ((uint64_t)hit.type << 32) | detail;
}

static size_t reach_settings_pressable_feedback_index(reach_settings_hit_result hit,
                                                      uint64_t target)
{
    if (!reach_settings_hit_is_button(hit.type))
    {
        return REACH_PRESSABLE_FEEDBACK_NONE;
    }
    return (hit.type == REACH_SETTINGS_HIT_APPLICATION_UNINSTALL ||
            hit.type == REACH_SETTINGS_HIT_WALLPAPER_REMOVE ||
            hit.type == REACH_SETTINGS_HIT_TOP_BAR_NOW_PLAYING_PICKER_SELECT)
               ? static_cast<size_t>(target)
               : static_cast<size_t>(hit.type);
}

static reach_pressable_feedback_style reach_settings_pressable_feedback(reach_settings_app *app)
{
    reach_pressable_feedback_style feedback = {};
    feedback.motion = app != nullptr ? &app->model.button_press_feedback : nullptr;
    feedback.pressed_value = 1.0f;
    if (app != nullptr)
        reach_pressable_settle_feedback(&app->model.button_pressable, &feedback);
    return feedback;
}

static void reach_settings_apply_pressable_result(reach_settings_app *app,
                                                  const reach_pressable_result *result)
{
    if (app == nullptr || result == nullptr)
    {
        return;
    }
    app->dirty |= result->redraw;
    if (result->capture != 0 && app->window.ops.set_pointer_capture != nullptr)
    {
        (void)app->window.ops.set_pointer_capture(app->window.window, result->capture > 0);
    }
}

static void reach_settings_handle_wifi_action(reach_settings_app *app,
                                              reach_settings_hit_result hit)
{
    reach_settings_model *model = &app->model;
    switch (hit.type)
    {
    case REACH_SETTINGS_HIT_WIFI_RADIO_TOGGLE:
        if (model->wifi.radio != REACH_WIFI_RADIO_UNAVAILABLE)
        {
            int32_t enable = model->wifi.radio == REACH_WIFI_RADIO_ON ? 0 : 1;
            (void)reach_settings_model_toggle_wifi_radio(model);
            reach_wifi_service_set_radio_enabled(app->wifi_service, enable);
        }
        break;
    case REACH_SETTINGS_HIT_WIFI_SCAN:
        if (model->wifi.radio == REACH_WIFI_RADIO_ON && !reach_wifi_session_busy(&model->wifi))
        {
            reach_settings_model_set_wifi_status(model, REACH_WIFI_SESSION_STATUS_SCANNING,
                                                 nullptr);
            reach_wifi_service_scan(app->wifi_service);
        }
        break;
    case REACH_SETTINGS_HIT_WIFI_ADD:
        reach_settings_model_wifi_expand_row(model, REACH_SETTINGS_WIFI_ROW_ADD);
        break;
    case REACH_SETTINGS_HIT_WIFI_KNOWN:
        reach_settings_model_set_wifi_view(model, REACH_SETTINGS_WIFI_VIEW_KNOWN);
        break;
    case REACH_SETTINGS_HIT_WIFI_BACK:
        reach_settings_model_set_wifi_view(model, REACH_SETTINGS_WIFI_VIEW_AVAILABLE);
        break;
    case REACH_SETTINGS_HIT_WIFI_ROW:
        reach_settings_model_wifi_expand_row(model, (int32_t)hit.wifi_index);
        break;
    case REACH_SETTINGS_HIT_WIFI_KEY_FIELD:
        reach_settings_model_wifi_focus_field(model, REACH_SETTINGS_WIFI_FIELD_KEY);
        break;
    case REACH_SETTINGS_HIT_WIFI_ADD_NAME_FIELD:
        reach_settings_model_wifi_focus_field(model, REACH_SETTINGS_WIFI_FIELD_ADD_NAME);
        break;
    case REACH_SETTINGS_HIT_WIFI_ADD_KEY_FIELD:
        reach_settings_model_wifi_focus_field(model, REACH_SETTINGS_WIFI_FIELD_ADD_KEY);
        break;
    case REACH_SETTINGS_HIT_WIFI_SHOW_KEY:
    case REACH_SETTINGS_HIT_WIFI_ADD_SHOW_KEY:
        (void)reach_settings_model_wifi_toggle_show_key(model);
        break;
    case REACH_SETTINGS_HIT_WIFI_AUTO_TOGGLE:
    case REACH_SETTINGS_HIT_WIFI_ADD_AUTO_TOGGLE:
        (void)reach_settings_model_wifi_toggle_auto(model);
        break;
    case REACH_SETTINGS_HIT_WIFI_ADD_SECURITY:
        reach_settings_model_wifi_select_security(model, hit.wifi_security_option);
        break;
    case REACH_SETTINGS_HIT_WIFI_CONNECT:
    {
        reach_wifi_connect_request request = {};
        if (!reach_wifi_session_busy(&model->wifi) &&
            reach_wifi_session_connect_ready(&model->wifi) &&
            reach_wifi_session_build_connect(&model->wifi, (size_t)model->wifi.selected, &request))
        {
            reach_settings_model_wifi_blur(model);
            reach_settings_model_set_wifi_status(model, REACH_WIFI_SESSION_STATUS_CONNECTING,
                                                 request.ssid);
            reach_wifi_service_connect(app->wifi_service, &request);
        }
        break;
    }
    case REACH_SETTINGS_HIT_WIFI_ADD_SUBMIT:
    {
        reach_wifi_connect_request request = {};
        if (reach_settings_model_wifi_build_add(model, &request))
        {
            reach_settings_model_wifi_blur(model);
            reach_settings_model_set_wifi_status(model, REACH_WIFI_SESSION_STATUS_CONNECTING,
                                                 request.ssid);
            reach_wifi_service_connect(app->wifi_service, &request);
        }
        break;
    }
    case REACH_SETTINGS_HIT_WIFI_DISCONNECT:
        reach_wifi_service_disconnect(app->wifi_service);
        break;
    case REACH_SETTINGS_HIT_WIFI_FORGET:
        if (model->wifi.selected >= 0 && (size_t)model->wifi.selected < model->wifi.networks.count)
        {
            reach_wifi_service_forget(app->wifi_service,
                                      model->wifi.networks.networks[model->wifi.selected].ssid);
            reach_settings_model_wifi_expand_row(model, REACH_WIFI_SESSION_SELECTION_NONE);
        }
        break;
    default:
        reach_settings_model_wifi_blur(model);
        break;
    }
    app->dirty = 1;
}

static void reach_settings_handle_bluetooth_action(reach_settings_app *app,
                                                   reach_settings_hit_result hit)
{
    reach_settings_model *model = &app->model;
    switch (hit.type)
    {
    case REACH_SETTINGS_HIT_BLUETOOTH_RADIO_TOGGLE:
        if (model->bluetooth.radio.available)
        {
            int32_t enabled = model->bluetooth.radio.enabled ? 0 : 1;
            reach_system_status_bluetooth_outcome outcome =
                reach_system_status_set_bluetooth_enabled(app->system_status, enabled);
            if (outcome == REACH_SYSTEM_STATUS_BLUETOOTH_PENDING)
            {
                (void)reach_settings_model_toggle_bluetooth_radio(model);
                if (!enabled)
                {
                    reach_bluetooth_service_set_scan_enabled(app->bluetooth_service, 0);
                }
            }
        }
        break;
    case REACH_SETTINGS_HIT_BLUETOOTH_SCAN:
    {
        if (!model->bluetooth.radio.available || !model->bluetooth.radio.enabled)
        {
            break;
        }
        int32_t enable = model->bluetooth.scanning ? 0 : 1;
        reach_settings_model_set_bluetooth_status(model,
                                                  enable ? REACH_BLUETOOTH_SESSION_STATUS_SCANNING
                                                         : REACH_BLUETOOTH_SESSION_STATUS_IDLE,
                                                  nullptr);
        reach_bluetooth_service_set_scan_enabled(app->bluetooth_service, enable);
        break;
    }
    case REACH_SETTINGS_HIT_BLUETOOTH_ROW:
        reach_settings_model_bluetooth_expand_row(model, (int32_t)hit.bluetooth_index);
        break;
    case REACH_SETTINGS_HIT_BLUETOOTH_ACTION:
        if (model->bluetooth.selected >= 0 &&
            (size_t)model->bluetooth.selected < model->bluetooth.devices.count)
        {
            const reach_bluetooth_device *device =
                &model->bluetooth.devices.devices[model->bluetooth.selected];
            if (device->paired)
            {
                reach_bluetooth_service_unpair(app->bluetooth_service, device->id);
            }
            else
            {
                reach_settings_model_set_bluetooth_status(
                    model, REACH_BLUETOOTH_SESSION_STATUS_PAIRING, device->id);
                reach_bluetooth_service_pair(app->bluetooth_service, device->id);
            }
        }
        break;
    case REACH_SETTINGS_HIT_BLUETOOTH_PIN_ACCEPT:
        reach_settings_model_set_bluetooth_status(model, REACH_BLUETOOTH_SESSION_STATUS_PAIRING,
                                                  nullptr);
        reach_bluetooth_service_respond_pairing(app->bluetooth_service, 1);
        break;
    case REACH_SETTINGS_HIT_BLUETOOTH_PIN_REJECT:
        reach_bluetooth_service_respond_pairing(app->bluetooth_service, 0);
        break;
    default:
        break;
    }
    app->dirty = 1;
}

static void reach_settings_drag_slider(reach_settings_app *app, float x)
{
    int32_t changed = 0;
    if (app->model.dragging_slider == REACH_SETTINGS_HIT_DOCK_SIZE)
    {
        float ratio = reach_settings_slider_ratio_at(&app->layout.dock_size, x);
        changed = reach_settings_model_set_dock_size(
            &app->model, REACH_CONFIG_DOCK_SIZE_MIN +
                             (int32_t)lroundf(ratio * (float)(REACH_CONFIG_DOCK_SIZE_MAX -
                                                              REACH_CONFIG_DOCK_SIZE_MIN)));
    }
    if (changed)
    {
        app->dirty = 1;
    }
}

static void reach_settings_end_slider_drag(reach_settings_app *app)
{
    if (app->model.dragging_slider == REACH_SETTINGS_HIT_DOCK_SIZE &&
        app->config_service != nullptr)
    {
        (void)reach_config_service_set_dock_size(app->config_service,
                                                 reach_settings_model_dock_size(&app->model));
    }
    app->model.dragging_slider = REACH_SETTINGS_HIT_NONE;
    if (app->window.ops.set_pointer_capture != nullptr)
    {
        (void)app->window.ops.set_pointer_capture(app->window.window, 0);
    }
}

static void reach_settings_save_night_light_schedule(
    reach_settings_app *app, const reach_config_night_light_schedule *schedule, int32_t animate)
{
    reach_settings_model_set_night_light_schedule(&app->model, schedule, animate);
    if (app->config_service != nullptr)
    {
        (void)reach_config_service_set_night_light_schedule(app->config_service, schedule);
    }
}

static void reach_settings_focus_night_light_part(reach_settings_app *app, int32_t part)
{
    const int32_t previous = app->model.night_light_focused_part;
    if (previous == part)
    {
        return;
    }
    const int32_t *times = app->model.night_light_times;
    const bool leaves_field =
        previous >= 0 && (part < 0 || part / REACH_SETTINGS_TIME_PART_COUNT !=
                                          previous / REACH_SETTINGS_TIME_PART_COUNT);
    if (leaves_field &&
        times[REACH_SETTINGS_NIGHT_LIGHT_FROM] != times[REACH_SETTINGS_NIGHT_LIGHT_TO])
    {
        reach_config_night_light_schedule schedule = app->model.night_light_schedule;
        schedule.from_minute = times[REACH_SETTINGS_NIGHT_LIGHT_FROM];
        schedule.to_minute = times[REACH_SETTINGS_NIGHT_LIGHT_TO];
        reach_settings_save_night_light_schedule(app, &schedule, 1);
    }
    reach_settings_model_focus_night_light_part(&app->model, part);
    app->dirty = 1;
}

static void reach_settings_move_night_light_focus(reach_settings_app *app, int32_t step)
{
    constexpr int32_t count =
        REACH_SETTINGS_NIGHT_LIGHT_TIME_COUNT * REACH_SETTINGS_TIME_PART_COUNT;
    const int32_t focused = app->model.night_light_focused_part;
    const int32_t next = focused < 0 && step < 0 ? count - 1 : focused + step;
    reach_settings_focus_night_light_part(app, next < count ? next : -1);
}

static int32_t reach_settings_handle_night_light_input(reach_settings_app *app,
                                                       const reach_ui_event *event)
{
    if (event->type == REACH_UI_EVENT_WINDOW_FOCUS_LOST ||
        event->type == REACH_UI_EVENT_WINDOW_CLOSE_REQUESTED)
    {
        reach_settings_focus_night_light_part(app, -1);
        return 0;
    }
    if (app->model.selected_page != REACH_SETTINGS_PAGE_DISPLAY ||
        !app->model.night_light_schedule.enabled)
    {
        return 0;
    }
    if (event->type == REACH_UI_EVENT_TAB)
    {
        reach_settings_move_night_light_focus(
            app, (event->modifiers & REACH_UI_EVENT_MODIFIER_SHIFT) ? -1 : 1);
        return 1;
    }
    const int32_t focused = app->model.night_light_focused_part;
    if (focused < 0)
    {
        return 0;
    }
    switch (event->type)
    {
    case REACH_UI_EVENT_ESCAPE:
        reach_settings_model_reset_night_light_times(&app->model);
        break;
    case REACH_UI_EVENT_TEXT_CHAR:
        reach_settings_model_type_night_light_part(&app->model, event->id);
        break;
    case REACH_UI_EVENT_TEXT_EDIT:
        if (event->id == REACH_UI_EDIT_KEY_LEFT && focused > 0)
        {
            reach_settings_move_night_light_focus(app, -1);
        }
        else if (event->id == REACH_UI_EDIT_KEY_RIGHT &&
                 focused <
                     REACH_SETTINGS_NIGHT_LIGHT_TIME_COUNT * REACH_SETTINGS_TIME_PART_COUNT - 1)
        {
            reach_settings_move_night_light_focus(app, 1);
        }
        break;
    case REACH_UI_EVENT_ARROW_UP:
        reach_settings_model_step_night_light_part(&app->model, 1);
        break;
    case REACH_UI_EVENT_ARROW_DOWN:
        reach_settings_model_step_night_light_part(&app->model, -1);
        break;
    case REACH_UI_EVENT_ENTER:
        reach_settings_focus_night_light_part(app, -1);
        break;
    case REACH_UI_EVENT_POINTER_WHEEL:
        if (!reach_rect_contains(
                app->layout.night_light_times[focused / REACH_SETTINGS_TIME_PART_COUNT].field,
                (float)event->x - app->bounds.x, (float)event->y - app->bounds.y))
        {
            return 0;
        }
        reach_settings_model_wheel_night_light_part(&app->model, event->wheel_delta);
        break;
    default:
        return 0;
    }
    app->dirty = 1;
    return 1;
}

static void reach_settings_handle_pointer_up(reach_settings_app *app, const reach_ui_event *event)
{
    if (app->model.dragging_slider != REACH_SETTINGS_HIT_NONE)
    {
        reach_settings_end_slider_drag(app);
        return;
    }
    reach_scroll_view *dragging = reach_settings_model_dragging_scroll(&app->model);
    if (dragging != nullptr)
    {
        (void)reach_scroll_view_pointer_up(dragging);
        if (app->window.ops.set_pointer_capture != nullptr)
        {
            (void)app->window.ops.set_pointer_capture(app->window.window, 0);
        }
        return;
    }
    reach_settings_refresh_bounds(app);
    reach_settings_refresh_layout(app);
    float x = (float)event->x - app->bounds.x;
    float y = (float)event->y - app->bounds.y;
    reach_settings_hit_result hit = reach_settings_hit_test(&app->layout, x, y);
    reach_pressable_feedback_style feedback = reach_settings_pressable_feedback(app);
    reach_pressable_result pressable_result = {};
    reach_pressable_release(&app->model.button_pressable, REACH_POINTER_BUTTON_PRIMARY,
                            reach_settings_pressable_target(hit), &feedback, &pressable_result);
    reach_settings_apply_pressable_result(app, &pressable_result);
    if (!pressable_result.activated || (hit.type != REACH_SETTINGS_HIT_NIGHT_LIGHT_PART &&
                                        hit.type != REACH_SETTINGS_HIT_NIGHT_LIGHT_STEP &&
                                        hit.type != REACH_SETTINGS_HIT_NIGHT_LIGHT_SCHEDULE_TOGGLE))
    {
        reach_settings_focus_night_light_part(app, -1);
    }
    if (!pressable_result.activated)
    {
        if (app->model.selected_page == REACH_SETTINGS_PAGE_ACCOUNT)
        {
            reach_settings_model_account_blur(&app->model);
            app->dirty = 1;
        }
        else if (app->model.selected_page == REACH_SETTINGS_PAGE_POWER_SLEEP)
        {
            reach_settings_model_power_blur(&app->model);
            app->dirty = 1;
        }
        else if (app->model.selected_page == REACH_SETTINGS_PAGE_WIFI)
        {
            reach_settings_model_wifi_blur(&app->model);
            app->dirty = 1;
        }
        else if (app->model.selected_page == REACH_SETTINGS_PAGE_DESKTOP)
        {
            if (app->model.top_bar_now_playing_target_focused)
            {
                reach_settings_model_top_bar_now_playing_blur(&app->model);
                reach_settings_save_top_bar_config(app);
                app->dirty = 1;
            }
            if (app->model.top_bar_now_playing_picker_search_focused)
            {
                reach_settings_model_top_bar_now_playing_picker_blur_search(&app->model);
                app->dirty = 1;
            }
        }
        return;
    }
    if (app->model.top_bar_now_playing_target_focused &&
        hit.type != REACH_SETTINGS_HIT_TOP_BAR_NOW_PLAYING_TARGET)
    {
        reach_settings_model_top_bar_now_playing_blur(&app->model);
        reach_settings_save_top_bar_config(app);
        app->dirty = 1;
    }
    if (app->model.top_bar_now_playing_picker_search_focused &&
        hit.type != REACH_SETTINGS_HIT_TOP_BAR_NOW_PLAYING_PICKER_SEARCH)
    {
        reach_settings_model_top_bar_now_playing_picker_blur_search(&app->model);
        app->dirty = 1;
    }
    if (hit.type == REACH_SETTINGS_HIT_CLOSE)
    {
        reach_settings_app_request_close(app);
    }
    else if (hit.type == REACH_SETTINGS_HIT_MINIMIZE)
    {
        if (app->window.ops.minimize != nullptr)
        {
            (void)app->window.ops.minimize(app->window.window);
        }
    }
    else if (hit.type == REACH_SETTINGS_HIT_NAV_ITEM)
    {
        reach_settings_leave_radio_pages(app, hit.page);
        reach_settings_model_select_page(&app->model, hit.page);
        if (hit.page == REACH_SETTINGS_PAGE_STARTUP_APPS && !app->model.startup_loaded)
        {
            reach_settings_schedule_startup_refresh(app);
        }
        else if (hit.page == REACH_SETTINGS_PAGE_WIFI)
        {
            reach_settings_enter_wifi_page(app);
        }
        else if (hit.page == REACH_SETTINGS_PAGE_BLUETOOTH)
        {
            reach_settings_enter_bluetooth_page(app);
        }
        else if (hit.page == REACH_SETTINGS_PAGE_APPLICATIONS)
        {
            reach_settings_enter_applications_page(app);
        }
        else if (hit.page == REACH_SETTINGS_PAGE_UPDATE)
        {
            reach_settings_load_diagnostics(app);
            reach_settings_refresh_install_actions(app);
            reach_settings_refresh_retriever_icon(app);
            reach_settings_schedule_retriever_refresh(app);
        }
        else if (hit.page == REACH_SETTINGS_PAGE_WALLPAPER)
        {
            reach_settings_list_wallpapers(app);
        }
        app->dirty = 1;
    }
    else if (app->model.selected_page == REACH_SETTINGS_PAGE_WIFI)
    {
        reach_settings_handle_wifi_action(app, hit);
    }
    else if (app->model.selected_page == REACH_SETTINGS_PAGE_BLUETOOTH)
    {
        reach_settings_handle_bluetooth_action(app, hit);
    }
    else if (app->model.selected_page == REACH_SETTINGS_PAGE_APPLICATIONS)
    {
        reach_settings_handle_applications_action(app, hit);
    }
    else if (app->model.selected_page == REACH_SETTINGS_PAGE_UPDATE)
    {
        if (hit.type == REACH_SETTINGS_HIT_UPDATE_REFRESH)
        {
            reach_settings_schedule_scan(app);
            reach_settings_schedule_reach_check(app);
            reach_settings_refresh_install_actions(app);
        }
        else if (hit.type == REACH_SETTINGS_HIT_REACH_UPDATE)
        {
            if (app->model.reach_update_state == REACH_SETTINGS_REACH_UPDATE_DOWNLOADING ||
                app->model.reach_update_state == REACH_SETTINGS_REACH_UPDATE_STAGING)
            {
                app->reach_cancel_requested.store(1);
                if (app->app_update.cancel != nullptr)
                {
                    app->app_update.cancel(app->app_update.userdata);
                }
            }
            else if (app->model.reach_update_state == REACH_SETTINGS_REACH_UPDATE_AVAILABLE)
            {
                reach_settings_schedule_reach_download(app);
            }
            else
            {
                reach_settings_schedule_reach_check(app);
            }
        }
        else if (hit.type == REACH_SETTINGS_HIT_RETRIEVER_TOGGLE)
        {
            if (!app->model.retriever_busy && !app->model.retriever_rescanning)
            {
                reach_settings_schedule_retriever_toggle(app);
            }
        }
        else if (hit.type == REACH_SETTINGS_HIT_RETRIEVER_RESCAN)
        {
            if (app->model.retriever_running && !app->model.retriever_busy &&
                !app->model.retriever_rescanning)
            {
                reach_settings_schedule_retriever_rescan(app);
            }
        }
        else if (hit.type == REACH_SETTINGS_HIT_INSTALL_ROLLBACK)
        {
            if (!app->model.install_rollback_busy)
            {
                reach_settings_schedule_install_rollback(app);
            }
        }
        else if (hit.type == REACH_SETTINGS_HIT_INSTALL_UNINSTALL)
        {
            wchar_t uninstaller[MAX_PATH] = {};
            if (reach_deploy_locate_uninstaller_exe(uninstaller, MAX_PATH))
            {
                (void)reach_deploy_run_process(uninstaller, nullptr, nullptr, 0, 0, nullptr);
            }
        }
        else if (hit.type == REACH_SETTINGS_HIT_DIAGNOSTICS_OPEN)
        {
            (void)reach_diagnostics_open_folder();
        }
        else if (hit.type == REACH_SETTINGS_HIT_DIAGNOSTICS_CLEAR)
        {
            reach_diagnostics_clear_all();
            reach_settings_load_diagnostics(app);
            app->dirty = 1;
        }
        else if (hit.type == REACH_SETTINGS_HIT_UPDATE_INSTALL)
        {
            reach_settings_schedule_install(app);
        }
        else if (hit.type == REACH_SETTINGS_HIT_UPDATE_RESTART &&
                 !reach_settings_model_update_busy(&app->model) &&
                 reach_settings_model_restart_required_count(&app->model) > 0 &&
                 app->power_session.ops.restart != nullptr)
        {
            (void)app->power_session.ops.restart(app->power_session.session);
        }
        else if (hit.type == REACH_SETTINGS_HIT_UPDATE_CHECKBOX)
        {
            reach_settings_model_toggle_update(&app->model, hit.update_index);
            app->dirty = 1;
        }
    }
    else if (app->model.selected_page == REACH_SETTINGS_PAGE_ACCOUNT)
    {
        if (hit.type == REACH_SETTINGS_HIT_ACCOUNT_PASSWORD_FIELD)
        {
            reach_settings_model_account_focus_password(&app->model, hit.account_field);
        }
        else if (hit.type == REACH_SETTINGS_HIT_ACCOUNT_PASSWORD)
        {
            reach_settings_submit_password_change(app);
        }
        else
        {
            reach_settings_model_account_blur(&app->model);
        }
        app->dirty = 1;
    }
    else if (app->model.selected_page == REACH_SETTINGS_PAGE_POWER_SLEEP)
    {
        if (hit.type == REACH_SETTINGS_HIT_POWER_OPTION)
        {
            if (hit.power_option == REACH_SETTINGS_POWER_CUSTOM_OPTION)
            {
                reach_settings_model_power_focus_custom(&app->model, hit.power_timer,
                                                        hit.power_custom_field);
            }
            else
            {
                reach_settings_model_power_blur(&app->model);
                reach_settings_model_select_power_option(&app->model, hit.power_timer,
                                                         hit.power_option);
            }
        }
        else if (hit.type == REACH_SETTINGS_HIT_POWER_WAIT_TOGGLE)
        {
            reach_settings_model_power_blur(&app->model);
            (void)reach_settings_model_toggle_power_wait_apps(&app->model, hit.power_timer);
        }
        else if (hit.type == REACH_SETTINGS_HIT_POWER_APPLY)
        {
            reach_settings_model_power_blur(&app->model);
            if (reach_settings_model_power_dirty(&app->model))
            {
                reach_settings_save_power_config(app);
                reach_settings_model_power_mark_applied(&app->model);
            }
        }
        else
        {
            reach_settings_model_power_blur(&app->model);
        }
        app->dirty = 1;
    }
    else if (app->model.selected_page == REACH_SETTINGS_PAGE_STARTUP_APPS)
    {
        if (hit.type == REACH_SETTINGS_HIT_STARTUP_TOGGLE)
        {
            reach_settings_schedule_startup_toggle(app, hit.startup_index);
        }
    }
    else if (app->model.selected_page == REACH_SETTINGS_PAGE_WIDGETS)
    {
        if (hit.type == REACH_SETTINGS_HIT_WIDGET_CHECKBOX)
        {
            const int32_t enabled = (app->model.desktop_widgets & (1u << hit.widget_index)) == 0;
            (void)reach_config_service_set_desktop_widget(app->config_service, hit.widget_index,
                                                          enabled);
            reach_settings_load_widget_config(app, 1);
            app->dirty = 1;
        }
        else if (hit.type == REACH_SETTINGS_HIT_WIDGET_GLASS_TOGGLE)
        {
            const int32_t enabled = (app->model.glass_widgets & (1u << hit.widget_index)) == 0;
            (void)reach_config_service_set_widget_glass(app->config_service, hit.widget_index,
                                                        enabled);
            reach_settings_load_widget_config(app, 1);
            app->dirty = 1;
        }
        else if (hit.type == REACH_SETTINGS_HIT_WIDGET_FREE_SIZE_TOGGLE)
        {
            (void)reach_config_service_set_widgets_free_size(app->config_service,
                                                             !app->model.widgets_free_size);
            reach_settings_load_widget_config(app, 1);
            app->dirty = 1;
        }
        else if (hit.type == REACH_SETTINGS_HIT_WIDGET_RESET)
        {
            (void)reach_config_service_reset_widget_positions(app->config_service);
        }
    }
    else if (app->model.selected_page == REACH_SETTINGS_PAGE_DISPLAY)
    {
        if (hit.type == REACH_SETTINGS_HIT_NIGHT_LIGHT_SCHEDULE_TOGGLE)
        {
            reach_config_night_light_schedule schedule = app->model.night_light_schedule;
            schedule.enabled = !schedule.enabled;
            reach_settings_save_night_light_schedule(app, &schedule, 1);
        }
        else if (hit.type == REACH_SETTINGS_HIT_NIGHT_LIGHT_PART)
        {
            reach_settings_focus_night_light_part(app, hit.night_light_part);
            if (hit.night_light_part % REACH_SETTINGS_TIME_PART_COUNT == REACH_SETTINGS_TIME_PERIOD)
            {
                reach_settings_model_step_night_light_part(&app->model, 1);
            }
        }
        else if (hit.type == REACH_SETTINGS_HIT_NIGHT_LIGHT_STEP)
        {
            const int32_t focused = app->model.night_light_focused_part;
            if (focused < 0 || focused / REACH_SETTINGS_TIME_PART_COUNT !=
                                   hit.night_light_part / REACH_SETTINGS_TIME_PART_COUNT)
            {
                reach_settings_focus_night_light_part(app, hit.night_light_part);
            }
            reach_settings_model_step_night_light_part(&app->model, hit.night_light_step);
        }
        app->dirty = 1;
    }
    else if (app->model.selected_page == REACH_SETTINGS_PAGE_WALLPAPER)
    {
        if (hit.type == REACH_SETTINGS_HIT_WALLPAPER_BROWSE)
        {
            reach_settings_browse_wallpaper(app);
        }
        else if (hit.type == REACH_SETTINGS_HIT_WALLPAPER_DISMISS)
        {
            reach_settings_model_set_wallpaper_problem(&app->model, REACH_WALLPAPER_KEEP_OK,
                                                       nullptr);
        }
        else if (hit.type == REACH_SETTINGS_HIT_WALLPAPER_SAME_TOGGLE)
        {
            ++app->wallpaper_show_generation;
            reach_settings_model_toggle_same_wallpaper(&app->model);
            reach_settings_save_wallpapers(app, 1);
        }
        else if ((hit.type == REACH_SETTINGS_HIT_WALLPAPER_FIT &&
                  reach_settings_model_select_wallpaper_fit(&app->model, hit.wallpaper_index)) ||
                 (hit.type == REACH_SETTINGS_HIT_WALLPAPER_COLOR &&
                  reach_settings_model_select_wallpaper_color(&app->model, hit.wallpaper_index)))
        {
            reach_settings_save_wallpapers(app, 1);
        }
        else if (hit.type == REACH_SETTINGS_HIT_WALLPAPER_MONITOR)
        {
            const size_t previous = app->model.wallpaper_monitor_index;
            reach_settings_model_select_wallpaper_monitor(&app->model, hit.wallpaper_index);
            if (reach_settings_model_wallpaper_per_monitor(&app->model) &&
                app->model.wallpaper_monitor_index != previous)
            {
                reach_settings_list_wallpapers(app);
            }
        }
        else if (hit.type == REACH_SETTINGS_HIT_WALLPAPER_REMOVE)
        {
            reach_settings_remove_wallpaper(app, hit.wallpaper_index);
        }
        else if (hit.type == REACH_SETTINGS_HIT_WALLPAPER_PICTURE &&
                 hit.wallpaper_index < app->model.wallpaper_picture_count)
        {
            (void)reach_settings_keep_wallpaper(
                app, app->model.wallpaper_pictures[hit.wallpaper_index].path,
                REACH_WALLPAPER_KEEP_TO_SHOW, app->model.wallpaper_monitor_index);
        }
        app->dirty = 1;
    }
    else if (app->model.selected_page == REACH_SETTINGS_PAGE_DESKTOP)
    {
        if (hit.type == REACH_SETTINGS_HIT_DESKTOP_ICONS_TOGGLE)
        {
            (void)reach_settings_model_toggle_desktop_icons(&app->model);
            if (app->config_service != nullptr)
            {
                (void)reach_config_service_set_desktop_icons(
                    app->config_service, reach_settings_model_desktop_icons(&app->model));
            }
            app->dirty = 1;
        }
        else if (hit.type == REACH_SETTINGS_HIT_DESKTOP_ICONS_SIDE)
        {
            if (reach_settings_model_select_desktop_icons_side(&app->model,
                                                               hit.desktop_icons_side) &&
                app->config_service != nullptr)
            {
                (void)reach_config_service_set_desktop_icons_side(
                    app->config_service, reach_settings_model_desktop_icons_side(&app->model));
            }
            app->dirty = 1;
        }
        else if (hit.type == REACH_SETTINGS_HIT_DOCK_POSITION)
        {
            if (reach_settings_model_select_dock_position(&app->model, hit.dock_position) &&
                app->config_service != nullptr)
            {
                (void)reach_config_service_set_dock_position(
                    app->config_service, reach_settings_model_dock_position(&app->model));
            }
            app->dirty = 1;
        }
        else if (hit.type == REACH_SETTINGS_HIT_TOP_BAR_STYLE)
        {
            if (reach_settings_model_select_top_bar_style(&app->model, hit.top_bar_style))
            {
                reach_settings_save_top_bar_config(app);
                app->dirty = 1;
            }
        }
        else if (hit.type == REACH_SETTINGS_HIT_TOP_BAR_TRANSPARENT_TEXT)
        {
            if (reach_settings_model_select_top_bar_transparent_text(&app->model,
                                                                     hit.top_bar_transparent_text))
            {
                reach_settings_save_top_bar_config(app);
                app->dirty = 1;
            }
        }
        else if (hit.type == REACH_SETTINGS_HIT_TOP_BAR_AUTO_HIDE_TOGGLE)
        {
            (void)reach_settings_model_toggle_top_bar_mode(&app->model);
            reach_settings_save_top_bar_config(app);
            app->dirty = 1;
        }
        else if (hit.type == REACH_SETTINGS_HIT_TOP_BAR_PUSH_TOGGLE)
        {
            (void)reach_settings_model_toggle_top_bar_overlay(&app->model);
            reach_settings_save_top_bar_config(app);
            app->dirty = 1;
        }
        else if (hit.type == REACH_SETTINGS_HIT_TOP_BAR_NOW_PLAYING_TARGET)
        {
            reach_settings_model_top_bar_now_playing_focus(&app->model);
            app->dirty = 1;
        }
        else if (hit.type == REACH_SETTINGS_HIT_TOP_BAR_NOW_PLAYING_PICKER_OPEN)
        {
            reach_settings_model_top_bar_now_playing_picker_open(&app->model);
            if (!app->model.installed_apps_loaded && !app->model.installed_apps_busy)
            {
                reach_settings_enter_applications_page(app);
            }
            app->dirty = 1;
        }
        else if (hit.type == REACH_SETTINGS_HIT_TOP_BAR_NOW_PLAYING_PICKER_BACK)
        {
            reach_settings_model_top_bar_now_playing_picker_close(&app->model);
            app->dirty = 1;
        }
        else if (hit.type == REACH_SETTINGS_HIT_TOP_BAR_NOW_PLAYING_PICKER_SEARCH)
        {
            reach_settings_model_top_bar_now_playing_picker_focus_search(&app->model);
            app->dirty = 1;
        }
        else if (hit.type == REACH_SETTINGS_HIT_TOP_BAR_NOW_PLAYING_PICKER_SELECT)
        {
            if (hit.installed_app_index < app->model.installed_apps.count)
            {
                const reach_installed_app *entry =
                    &app->model.installed_apps.entries[hit.installed_app_index];
                if (entry->app_user_model_id[0] != 0)
                {
                    reach_settings_model_set_top_bar_now_playing_target(&app->model,
                                                                        entry->app_user_model_id);
                    reach_settings_model_top_bar_now_playing_picker_close(&app->model);
                    reach_settings_save_top_bar_config(app);
                    app->dirty = 1;
                }
            }
        }
        else if (hit.type == REACH_SETTINGS_HIT_DOCK_AUTO_HIDE_TOGGLE)
        {
            (void)reach_settings_model_toggle_dock_auto_hide(&app->model);
            if (app->config_service != nullptr)
            {
                (void)reach_config_service_set_dock_auto_hide(
                    app->config_service, reach_settings_model_dock_auto_hide(&app->model));
            }
            app->dirty = 1;
        }
        else if (hit.type == REACH_SETTINGS_HIT_DOCK_RECYCLE_BIN_TOGGLE)
        {
            (void)reach_settings_model_toggle_dock_recycle_bin(&app->model);
            if (app->config_service != nullptr)
            {
                (void)reach_config_service_set_dock_recycle_bin(
                    app->config_service, reach_settings_model_dock_recycle_bin(&app->model));
            }
            app->dirty = 1;
        }
        else if (hit.type == REACH_SETTINGS_HIT_NOTIFICATION_SOUND)
        {
            reach_settings_select_notification_sound(app, hit.notification_sound);
        }
        else if (hit.type == REACH_SETTINGS_HIT_NOTIFICATION_SOUND_PLAY)
        {
            reach_settings_play_notification_sound(app);
        }
        else if (hit.type == REACH_SETTINGS_HIT_NOTIFICATION_SOUND_BROWSE)
        {
            reach_settings_browse_notification_sound(app);
        }
        else if (hit.type == REACH_SETTINGS_HIT_ADAPTIVE_ANIMATIONS_TOGGLE)
        {
            (void)reach_settings_model_toggle_high_refresh_rate(&app->model);
            reach_settings_save_theme_config(app);
            app->dirty = 1;
        }
    }
    else if (app->model.selected_page == REACH_SETTINGS_PAGE_THEME)
    {
        if (hit.type == REACH_SETTINGS_HIT_THEME_GLASS_TOGGLE)
        {
            reach_settings_model_set_glass_enabled(&app->model, !app->model.glass.enabled);
            if (app->config_service != nullptr)
            {
                (void)reach_config_service_toggle_glass(app->config_service);
            }
            app->dirty = 1;
        }
        else if (hit.type == REACH_SETTINGS_HIT_THEME_FONT_TOGGLE)
        {
            (void)reach_settings_model_toggle_bundled_font(&app->model);
            reach_settings_save_theme_config(app);
            reach_settings_apply_ui_font(app);
        }
        else if (hit.type == REACH_SETTINGS_HIT_THEME_REACH)
        {
            if (reach_settings_model_select_light_theme(&app->model, hit.theme_light))
            {
                reach_settings_save_theme_config(app);
                reach_settings_apply_theme(app);
            }
        }
        else if (hit.type == REACH_SETTINGS_HIT_THEME_ACCENT)
        {
            if (reach_settings_model_select_accent_preset(&app->model, hit.accent_preset))
            {
                reach_settings_save_theme_config(app);
                reach_settings_apply_theme(app);
            }
        }
        else if (hit.type == REACH_SETTINGS_HIT_THEME_WINDOWS_SYSTEM_THEME)
        {
            if (reach_settings_model_select_windows_system_theme(&app->model, hit.theme_preference))
            {
                reach_settings_save_theme_config(app);
                app->dirty = 1;
            }
        }
        else if (hit.type == REACH_SETTINGS_HIT_THEME_WINDOWS_APP_THEME)
        {
            if (reach_settings_model_select_windows_app_theme(&app->model, hit.theme_preference))
            {
                reach_settings_save_theme_config(app);
                app->dirty = 1;
            }
        }
    }
}

static reach_text_edit_key reach_settings_map_edit_key(const reach_ui_event *event,
                                                       int32_t *out_select_all)
{
    *out_select_all = 0;
    switch ((reach_ui_edit_key)event->id)
    {
    case REACH_UI_EDIT_KEY_BACKSPACE:
        return REACH_TEXT_EDIT_KEY_BACKSPACE;
    case REACH_UI_EDIT_KEY_DELETE:
        return REACH_TEXT_EDIT_KEY_DELETE;
    case REACH_UI_EDIT_KEY_LEFT:
        return REACH_TEXT_EDIT_KEY_LEFT;
    case REACH_UI_EDIT_KEY_RIGHT:
        return REACH_TEXT_EDIT_KEY_RIGHT;
    case REACH_UI_EDIT_KEY_HOME:
        return REACH_TEXT_EDIT_KEY_HOME;
    case REACH_UI_EDIT_KEY_END:
        return REACH_TEXT_EDIT_KEY_END;
    case REACH_UI_EDIT_KEY_SELECT_ALL:
        *out_select_all = 1;
        return REACH_TEXT_EDIT_KEY_NONE;
    case REACH_UI_EDIT_KEY_NONE:
    default:
        return REACH_TEXT_EDIT_KEY_NONE;
    }
}

static int32_t reach_settings_read_clipboard_text(uint16_t *out_text, size_t capacity)
{
    if (out_text == nullptr || capacity == 0)
    {
        return 0;
    }
    out_text[0] = 0;
    if (!OpenClipboard(nullptr))
    {
        return 0;
    }
    int32_t ok = 0;
    HANDLE handle = GetClipboardData(CF_UNICODETEXT);
    if (handle != nullptr)
    {
        const wchar_t *src = static_cast<const wchar_t *>(GlobalLock(handle));
        if (src != nullptr)
        {
            size_t len = 0;
            while (src[len] != 0 && len + 1 < capacity)
            {
                out_text[len] = static_cast<uint16_t>(src[len]);
                ++len;
            }
            out_text[len] = 0;
            ok = len > 0 ? 1 : 0;
            GlobalUnlock(handle);
        }
    }
    CloseClipboard();
    return ok;
}

static void reach_settings_handle_text_event(reach_settings_app *app, const reach_ui_event *event)
{
    int32_t power_focused = app->model.selected_page == REACH_SETTINGS_PAGE_POWER_SLEEP &&
                            app->model.power_focused_timer >= 0;
    int32_t account_focused = app->model.selected_page == REACH_SETTINGS_PAGE_ACCOUNT &&
                              app->model.account_focused_field >= 0;
    int32_t wifi_focused = app->model.selected_page == REACH_SETTINGS_PAGE_WIFI &&
                           app->model.wifi_focused_field != REACH_SETTINGS_WIFI_FIELD_NONE;
    int32_t now_playing_focused = app->model.selected_page == REACH_SETTINGS_PAGE_DESKTOP &&
                                  !app->model.top_bar_now_playing_picker_open &&
                                  app->model.top_bar_now_playing_target_focused;
    int32_t now_playing_picker_focused = app->model.selected_page == REACH_SETTINGS_PAGE_DESKTOP &&
                                         app->model.top_bar_now_playing_picker_open &&
                                         app->model.top_bar_now_playing_picker_search_focused;
    if (!power_focused && !account_focused && !wifi_focused && !now_playing_focused &&
        !now_playing_picker_focused)
    {
        return;
    }
    if (now_playing_picker_focused)
    {
        int32_t handled = 0;
        if (event->type == REACH_UI_EVENT_TEXT_CHAR)
        {
            handled = reach_settings_model_top_bar_now_playing_picker_insert_char(
                &app->model, (uint16_t)event->id);
        }
        else if (event->id == REACH_UI_EDIT_KEY_PASTE)
        {
            uint16_t pasted[260] = {};
            if (reach_settings_read_clipboard_text(pasted, 260))
            {
                handled =
                    reach_settings_model_top_bar_now_playing_picker_paste(&app->model, pasted);
            }
        }
        else
        {
            reach_text_edit_modifiers modifiers = {};
            modifiers.shift = (event->modifiers & REACH_UI_EVENT_MODIFIER_SHIFT) ? 1 : 0;
            modifiers.ctrl = (event->modifiers & REACH_UI_EVENT_MODIFIER_CTRL) ? 1 : 0;
            int32_t select_all = 0;
            reach_text_edit_key key = reach_settings_map_edit_key(event, &select_all);
            if (select_all)
            {
                reach_text_edit_select_all(&app->model.top_bar_now_playing_picker_search_edit);
                handled = 1;
            }
            else if (key != REACH_TEXT_EDIT_KEY_NONE)
            {
                handled = reach_settings_model_top_bar_now_playing_picker_handle_edit_key(
                    &app->model, key, modifiers);
            }
        }
        if (handled)
        {
            app->dirty = 1;
        }
        return;
    }
    if (now_playing_focused)
    {
        int32_t handled = 0;
        if (event->type == REACH_UI_EVENT_TEXT_CHAR)
        {
            handled = reach_settings_model_top_bar_now_playing_insert_char(&app->model,
                                                                           (uint16_t)event->id);
        }
        else if (event->id == REACH_UI_EDIT_KEY_PASTE)
        {
            uint16_t pasted[260] = {};
            if (reach_settings_read_clipboard_text(pasted, 260))
            {
                handled = reach_settings_model_top_bar_now_playing_paste(&app->model, pasted);
            }
        }
        else
        {
            reach_text_edit_modifiers modifiers = {};
            modifiers.shift = (event->modifiers & REACH_UI_EVENT_MODIFIER_SHIFT) ? 1 : 0;
            modifiers.ctrl = (event->modifiers & REACH_UI_EVENT_MODIFIER_CTRL) ? 1 : 0;
            int32_t select_all = 0;
            reach_text_edit_key key = reach_settings_map_edit_key(event, &select_all);
            if (select_all)
            {
                reach_text_edit_select_all(&app->model.top_bar_now_playing_target_edit);
                handled = 1;
            }
            else if (key != REACH_TEXT_EDIT_KEY_NONE)
            {
                handled = reach_settings_model_top_bar_now_playing_handle_edit_key(&app->model, key,
                                                                                   modifiers);
            }
        }
        if (handled)
        {
            app->dirty = 1;
        }
        return;
    }
    if (wifi_focused)
    {
        int32_t handled = 0;
        if (event->type == REACH_UI_EVENT_TEXT_CHAR)
        {
            handled = reach_settings_model_wifi_insert_char(&app->model, (uint16_t)event->id);
        }
        else
        {
            reach_text_edit_modifiers modifiers = {};
            modifiers.shift = (event->modifiers & REACH_UI_EVENT_MODIFIER_SHIFT) ? 1 : 0;
            modifiers.ctrl = (event->modifiers & REACH_UI_EVENT_MODIFIER_CTRL) ? 1 : 0;
            int32_t select_all = 0;
            reach_text_edit_key key = reach_settings_map_edit_key(event, &select_all);
            if (key != REACH_TEXT_EDIT_KEY_NONE)
            {
                handled = reach_settings_model_wifi_handle_edit_key(&app->model, key, modifiers);
            }
        }
        if (handled)
        {
            app->dirty = 1;
        }
        return;
    }
    int32_t handled = 0;
    if (event->type == REACH_UI_EVENT_TEXT_CHAR)
    {
        handled = power_focused
                      ? reach_settings_model_power_insert_char(&app->model, (uint16_t)event->id)
                      : reach_settings_model_account_insert_char(&app->model, (uint16_t)event->id);
    }
    else
    {
        reach_text_edit_modifiers modifiers = {};
        modifiers.shift = (event->modifiers & REACH_UI_EVENT_MODIFIER_SHIFT) ? 1 : 0;
        modifiers.ctrl = (event->modifiers & REACH_UI_EVENT_MODIFIER_CTRL) ? 1 : 0;
        int32_t select_all = 0;
        reach_text_edit_key key = reach_settings_map_edit_key(event, &select_all);
        if (select_all)
        {
            if (power_focused)
            {
                reach_text_edit_select_all(
                    &app->model.power_custom_edits[app->model.power_focused_timer]
                                                  [app->model.power_focused_field]);
            }
            else
            {
                reach_text_edit_select_all(
                    &app->model.account_password_edits[app->model.account_focused_field]);
            }
            handled = 1;
        }
        if (key != REACH_TEXT_EDIT_KEY_NONE)
        {
            handled =
                power_focused
                    ? reach_settings_model_power_handle_edit_key(&app->model, key, modifiers)
                    : reach_settings_model_account_handle_edit_key(&app->model, key, modifiers);
        }
    }
    if (handled)
    {
        app->dirty = 1;
    }
}

static void reach_settings_cancel_press(reach_settings_app *app)
{
    reach_pressable_feedback_style feedback = reach_settings_pressable_feedback(app);
    reach_pressable_result result = {};
    reach_pressable_cancel(&app->model.button_pressable, &feedback, &result);
    reach_settings_apply_pressable_result(app, &result);
}

static void reach_settings_handle_pointer_down(reach_settings_app *app, const reach_ui_event *event)
{
    if (app == nullptr || event == nullptr)
    {
        return;
    }
    reach_settings_refresh_bounds(app);
    reach_settings_refresh_layout(app);
    float x = (float)event->x - app->bounds.x;
    float y = (float)event->y - app->bounds.y;
    reach_settings_hit_result hit = reach_settings_hit_test(&app->layout, x, y);
    if (hit.type == REACH_SETTINGS_HIT_DOCK_SIZE)
    {
        app->model.dragging_slider = hit.type;
        if (app->window.ops.set_pointer_capture != nullptr)
        {
            (void)app->window.ops.set_pointer_capture(app->window.window, 1);
        }
        reach_settings_drag_slider(app, x);
        return;
    }
    uint64_t target = reach_settings_pressable_target(hit);
    if (target != REACH_PRESSABLE_TARGET_NONE)
    {
        reach_pressable_feedback_style feedback = reach_settings_pressable_feedback(app);
        reach_pressable_result result = {};
        size_t feedback_index = reach_settings_pressable_feedback_index(hit, target);
        reach_pressable_press(&app->model.button_pressable, REACH_POINTER_BUTTON_PRIMARY, target,
                              feedback_index, &feedback, &result);
        reach_settings_apply_pressable_result(app, &result);
    }
    reach_scroll_view *scroll = reach_settings_model_scroll_for_hit(&app->model, hit.type);
    if (scroll == nullptr ||
        reach_scroll_view_pointer_down(scroll, x, y, reach_motion_now_seconds()) == 0)
    {
        return;
    }
    if (app->window.ops.set_pointer_capture != nullptr)
    {
        (void)app->window.ops.set_pointer_capture(app->window.window, 1);
    }
    app->dirty = 1;
}

static void reach_settings_handle_pointer_move(reach_settings_app *app, const reach_ui_event *event)
{
    if (app == nullptr || event == nullptr)
    {
        return;
    }
    reach_settings_refresh_bounds(app);
    reach_settings_refresh_layout(app);
    if (app->model.dragging_slider != REACH_SETTINGS_HIT_NONE)
    {
        reach_settings_drag_slider(app, (float)event->x - app->bounds.x);
        return;
    }

    reach_settings_hit_result hover = reach_settings_hit_test(
        &app->layout, (float)event->x - app->bounds.x, (float)event->y - app->bounds.y);
    reach_pressable_result result = {};
    reach_pressable_update(&app->model.button_pressable, reach_settings_pressable_target(hover),
                           &result);
    reach_settings_apply_pressable_result(app, &result);
    int32_t hovered = reach_settings_hit_is_window_button(hover.type) ? (int32_t)hover.type
                                                                      : REACH_SETTINGS_HIT_NONE;
    if (reach_settings_model_set_hovered_button(&app->model, hovered))
    {
        app->dirty = 1;
    }

    reach_scroll_view *dragging = reach_settings_model_dragging_scroll(&app->model);
    if (dragging == nullptr)
    {
        return;
    }
    reach_settings_refresh_layout(app);
    float y = (float)event->y - app->bounds.y;
    (void)reach_scroll_view_pointer_move(dragging, y, reach_motion_now_seconds());
    app->dirty = 1;
}

static reach_monitor_topology_result reach_settings_refresh_monitors(reach_settings_app *app)
{
    reach_monitor_topology_result result = reach_monitor_topology_refresh(&app->monitors);
    if (result == REACH_MONITOR_TOPOLOGY_FAILED)
    {
        (void)reach_monitor_refresh_retry_defer(&app->monitor_refresh_retry);
        return result;
    }
    reach_monitor_refresh_retry_reset(&app->monitor_refresh_retry);
    if (result == REACH_MONITOR_TOPOLOGY_CHANGED)
    {
        reach_settings_list_wallpapers(app);
    }
    return result;
}

static int32_t reach_settings_reconcile_topology_hint(reach_settings_app *app)
{
    reach_monitor_topology_result result = reach_settings_refresh_monitors(app);
    if (result == REACH_MONITOR_TOPOLOGY_FAILED)
    {
        if (!app->monitor_refresh_retry.scheduled)
        {
            reach_monitor_topology_cancel(&app->monitor_topology);
        }
        return 0;
    }
    if (result == REACH_MONITOR_TOPOLOGY_CHANGED)
    {
        reach_monitor_topology_cancel(&app->monitor_topology);
        return 1;
    }
    if (!app->monitor_topology.confirmation_attempted)
    {
        reach_monitor_topology_confirm_later(&app->monitor_topology);
    }
    else
    {
        reach_monitor_topology_cancel(&app->monitor_topology);
    }
    return 0;
}

static void reach_settings_handle_event(void *user, const reach_ui_event *event)
{
    reach_settings_app *app = static_cast<reach_settings_app *>(user);
    if (app == nullptr || event == nullptr || reach_settings_handle_night_light_input(app, event))
    {
        return;
    }
    else if (event->type == REACH_UI_EVENT_WINDOW_CLOSE_REQUESTED)
    {
        reach_settings_app_request_close(app);
    }
    else if (event->type == REACH_UI_EVENT_POINTER_DOWN &&
             event->button == REACH_POINTER_BUTTON_PRIMARY)
    {
        reach_settings_handle_pointer_down(app, event);
    }
    else if (event->type == REACH_UI_EVENT_POINTER_MOVE)
    {
        reach_settings_handle_pointer_move(app, event);
    }
    else if (event->type == REACH_UI_EVENT_POINTER_UP &&
             event->button == REACH_POINTER_BUTTON_PRIMARY)
    {
        reach_settings_handle_pointer_up(app, event);
    }
    else if (event->type == REACH_UI_EVENT_POINTER_LEAVE)
    {
        reach_pressable_result result = {};
        reach_pressable_update(&app->model.button_pressable, REACH_PRESSABLE_TARGET_NONE, &result);
        reach_settings_apply_pressable_result(app, &result);
        if (reach_settings_model_set_hovered_button(&app->model, REACH_SETTINGS_HIT_NONE))
        {
            app->dirty = 1;
        }
    }
    else if (event->type == REACH_UI_EVENT_POINTER_CANCEL)
    {
        reach_settings_cancel_press(app);
        reach_scroll_view *dragging = reach_settings_model_dragging_scroll(&app->model);
        if (dragging != nullptr)
            (void)reach_scroll_view_pointer_up(dragging);
        if (app->model.dragging_slider != REACH_SETTINGS_HIT_NONE)
            reach_settings_end_slider_drag(app);
        if (reach_settings_model_set_hovered_button(&app->model, REACH_SETTINGS_HIT_NONE))
        {
            app->dirty = 1;
        }
    }
    else if (event->type == REACH_UI_EVENT_TEXT_CHAR || event->type == REACH_UI_EVENT_TEXT_EDIT)
    {
        reach_settings_handle_text_event(app, event);
    }
    else if (event->type == REACH_UI_EVENT_ENTER || event->type == REACH_UI_EVENT_ESCAPE)
    {
        if (app->model.power_focused_timer >= 0)
        {
            reach_settings_model_power_blur(&app->model);
            app->dirty = 1;
        }
        if (app->model.account_focused_field >= 0)
        {
            if (event->type == REACH_UI_EVENT_ENTER)
            {
                reach_settings_submit_password_change(app);
            }
            else
            {
                reach_settings_model_account_blur(&app->model);
            }
            app->dirty = 1;
        }
        if (app->model.selected_page == REACH_SETTINGS_PAGE_DESKTOP &&
            app->model.top_bar_now_playing_picker_open)
        {
            if (event->type == REACH_UI_EVENT_ESCAPE)
            {
                reach_settings_model_top_bar_now_playing_picker_close(&app->model);
            }
            else if (app->layout.top_bar_now_playing_picker_row_count == 1)
            {
                size_t app_index = app->layout.top_bar_now_playing_picker_indices[0];
                if (app_index < app->model.installed_apps.count &&
                    app->model.installed_apps.entries[app_index].app_user_model_id[0] != 0)
                {
                    reach_settings_model_set_top_bar_now_playing_target(
                        &app->model,
                        app->model.installed_apps.entries[app_index].app_user_model_id);
                    reach_settings_model_top_bar_now_playing_picker_close(&app->model);
                    reach_settings_save_top_bar_config(app);
                }
            }
            else
            {
                reach_settings_model_top_bar_now_playing_picker_blur_search(&app->model);
            }
            app->dirty = 1;
        }
        else if (app->model.top_bar_now_playing_target_focused)
        {
            reach_settings_model_top_bar_now_playing_blur(&app->model);
            if (event->type == REACH_UI_EVENT_ENTER)
            {
                reach_settings_save_top_bar_config(app);
            }
            else
            {
                reach_settings_load_top_bar_config(app);
            }
            app->dirty = 1;
        }
    }
    else if (event->type == REACH_UI_EVENT_POINTER_WHEEL &&
             app->model.selected_page == REACH_SETTINGS_PAGE_UPDATE && event->wheel_delta != 0)
    {
        reach_settings_model_scroll_updates(
            &app->model, event->wheel_delta > 0 ? -86.0f * reach_settings_app_scale(app)
                                                : 86.0f * reach_settings_app_scale(app));
        app->dirty = 1;
    }
    else if (event->type == REACH_UI_EVENT_POINTER_WHEEL &&
             app->model.selected_page == REACH_SETTINGS_PAGE_STARTUP_APPS &&
             event->wheel_delta != 0)
    {
        reach_settings_model_scroll_startup(
            &app->model, event->wheel_delta > 0 ? -86.0f * reach_settings_app_scale(app)
                                                : 86.0f * reach_settings_app_scale(app));
        app->dirty = 1;
    }
    else if (event->type == REACH_UI_EVENT_POINTER_WHEEL &&
             app->model.selected_page == REACH_SETTINGS_PAGE_APPLICATIONS &&
             event->wheel_delta != 0)
    {
        reach_settings_model_scroll_installed_apps(
            &app->model, event->wheel_delta > 0 ? -86.0f * reach_settings_app_scale(app)
                                                : 86.0f * reach_settings_app_scale(app));
        app->dirty = 1;
    }
    else if (event->type == REACH_UI_EVENT_POINTER_WHEEL &&
             (app->model.selected_page == REACH_SETTINGS_PAGE_THEME ||
              app->model.selected_page == REACH_SETTINGS_PAGE_DESKTOP) &&
             event->wheel_delta != 0)
    {
        float delta = event->wheel_delta > 0 ? -86.0f * reach_settings_app_scale(app)
                                             : 86.0f * reach_settings_app_scale(app);
        if (app->model.top_bar_now_playing_picker_open)
        {
            reach_settings_model_scroll_now_playing_picker(&app->model, delta);
        }
        else
        {
            reach_settings_model_scroll_page(&app->model, delta);
        }
        app->dirty = 1;
    }
    else if (event->type == REACH_UI_EVENT_POINTER_WHEEL &&
             app->model.selected_page == REACH_SETTINGS_PAGE_WIFI && event->wheel_delta != 0)
    {
        reach_settings_model_scroll_wifi(&app->model, event->wheel_delta > 0
                                                          ? -86.0f * reach_settings_app_scale(app)
                                                          : 86.0f * reach_settings_app_scale(app));
        app->dirty = 1;
    }
    else if (event->type == REACH_UI_EVENT_POINTER_WHEEL &&
             app->model.selected_page == REACH_SETTINGS_PAGE_BLUETOOTH && event->wheel_delta != 0)
    {
        reach_settings_model_scroll_bluetooth(
            &app->model, event->wheel_delta > 0 ? -86.0f * reach_settings_app_scale(app)
                                                : 86.0f * reach_settings_app_scale(app));
        app->dirty = 1;
    }
    else if (event->type == REACH_UI_EVENT_POINTER_WHEEL &&
             app->model.selected_page == REACH_SETTINGS_PAGE_WALLPAPER && event->wheel_delta != 0)
    {
        reach_settings_model_scroll_wallpaper(
            &app->model, event->wheel_delta > 0 ? -86.0f * reach_settings_app_scale(app)
                                                : 86.0f * reach_settings_app_scale(app));
        app->dirty = 1;
    }
    else if (event->type == REACH_UI_EVENT_DISPLAY_CHANGED ||
             event->type == REACH_UI_EVENT_MONITOR_TOPOLOGY_HINT ||
             event->type == REACH_UI_EVENT_WINDOW_BOUNDS_CHANGED)
    {
        if (event->type == REACH_UI_EVENT_DISPLAY_CHANGED)
        {
            reach_monitor_topology_cancel(&app->monitor_topology);
            reach_monitor_refresh_retry_reset(&app->monitor_refresh_retry);
            (void)reach_settings_refresh_monitors(app);
        }
        else if (event->type == REACH_UI_EVENT_MONITOR_TOPOLOGY_HINT)
        {
            if (app->monitor_refresh_retry.scheduled && !app->monitor_topology.hint_active)
            {
                return;
            }
            reach_monitor_topology_request(&app->monitor_topology);
            reach_monitor_refresh_retry_reset(&app->monitor_refresh_retry);
            if (!reach_settings_reconcile_topology_hint(app))
            {
                return;
            }
        }
        reach_settings_refresh_bounds(app);
        if (event->type == REACH_UI_EVENT_DISPLAY_CHANGED ||
            event->type == REACH_UI_EVENT_MONITOR_TOPOLOGY_HINT)
        {
            reach_settings_constrain_to_displays(app);
        }
        reach_settings_refresh_layout(app);
        const float scale = reach_settings_app_scale(app);
        if (fabsf(scale - app->last_dpi_scale) > 0.001f)
        {
            const float previous_scale = app->last_dpi_scale;
            app->last_dpi_scale = scale;
            if (previous_scale > 0.0f)
            {
                reach_icon_service_trim(app->picture_service, 0.0);
                reach_settings_release_evicted_pictures(app);
            }
            if (app->model.selected_page == REACH_SETTINGS_PAGE_WALLPAPER)
            {
                reach_settings_load_wallpaper_thumbnails(app);
            }
        }
        app->dirty = 1;
        if (reach_settings_render(app) == REACH_OK)
        {
            app->dirty = 0;
        }
    }
}

static reach_icon_service *
reach_settings_create_image_service(reach_settings_app *app,
                                    reach_result (*create_provider)(reach_icon_provider_port *))
{
    reach_icon_provider_port provider = {};
    reach_icon_service *service = nullptr;
    if (create_provider(&provider) != REACH_OK)
    {
        return nullptr;
    }
    if (reach_icon_service_create(provider, &service) != REACH_OK)
    {
        provider.ops.destroy(provider.provider);
        return nullptr;
    }
    reach_icon_service_set_notify(service, reach_settings_async_notify_any_thread, app);
    return service;
}

reach_result reach_settings_app_create(reach_settings_app **out_app,
                                       reach_settings_app_notify_fn_any_thread notify,
                                       void *notify_user)
{
    if (out_app == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }
    *out_app = nullptr;

    reach_settings_app *app = new (std::nothrow) reach_settings_app();
    if (app == nullptr)
    {
        return REACH_ERROR;
    }
    app->notify = notify;
    app->notify_user = notify_user;
    reach_ui_thread_bind();
    app->theme = *reach_theme_for_mode(REACH_THEME_MODE_DARK);
    reach_settings_model_init(&app->model);

    reach_result result = reach_windows_create_render_device(&app->render_device);
    reach_windows_render_device_port(app->render_device, &app->render_device_port);
    if (result == REACH_OK)
    {
        result = reach_windows_create_settings_window(
            REACH_WINDOW_ACTIVATE | REACH_WINDOW_COMPOSITION_BACKED | REACH_WINDOW_APPLICATION |
                REACH_WINDOW_SESSION_EVENTS | REACH_WINDOW_CLOSE_REQUEST_EVENT |
                REACH_WINDOW_BOUNDS_EVENTS | REACH_WINDOW_TEXT_INPUT |
                REACH_WINDOW_FOCUS_LOST_EVENT,
            &app->window);
    }
    if (result == REACH_OK)
    {
        result = reach_windows_create_dcomp_render_backend(
            app->render_device, app->window.ops.native_id(app->window.window), 0, &app->renderer);
    }
    if (result == REACH_OK)
    {
        result = reach_windows_create_monitor_list(&app->monitors);
    }
    if (result == REACH_OK)
    {
        result = reach_windows_create_power_session(&app->power_session);
    }
    if (result == REACH_OK)
    {
        result = reach_windows_create_windows_update(&app->windows_update);
    }
    if (result != REACH_OK)
    {
        reach_settings_app_destroy(app);
        return result;
    }

    (void)reach_windows_create_app_update(&app->app_update);
    (void)reach_windows_create_startup_apps(&app->startup_apps);
    (void)reach_windows_create_system_sound(&app->system_sound);
    (void)reach_windows_create_file_picker(&app->file_picker);
    (void)reach_windows_create_file_picker(&app->wallpaper_picker);
    (void)reach_windows_create_wallpaper_library(reach_settings_async_notify_any_thread, app,
                                                 &app->wallpaper_library);
    app->picture_service =
        reach_settings_create_image_service(app, reach_windows_create_picture_provider);
    app->icon_service =
        reach_settings_create_image_service(app, reach_windows_create_icon_provider);
    reach_result installed_apps_result =
        reach_windows_create_installed_apps(&app->installed_apps_port);
    if (installed_apps_result == REACH_OK)
    {
        installed_apps_result = reach_windows_create_app_launcher(&app->installed_apps_launcher);
    }
    if (installed_apps_result == REACH_OK)
    {
        installed_apps_result = reach_installed_apps_service_create(
            app->installed_apps_port, app->installed_apps_launcher,
            reach_settings_async_notify_any_thread, app, &app->installed_apps_service);
    }
    if (installed_apps_result != REACH_OK)
    {
        if (app->installed_apps_port.ops.destroy != nullptr)
        {
            app->installed_apps_port.ops.destroy(app->installed_apps_port.apps);
        }
        if (app->installed_apps_launcher.ops.destroy != nullptr)
        {
            app->installed_apps_launcher.ops.destroy(app->installed_apps_launcher.launcher);
        }
        app->installed_apps_port = {};
        app->installed_apps_launcher = {};
    }
    (void)reach_windows_create_system_controls(&app->system_controls);
    reach_audio_volume_port settings_audio_volume = {};
    (void)reach_system_status_create(settings_audio_volume, app->system_controls,
                                     reach_settings_async_notify_any_thread, app,
                                     &app->system_status);

    reach_wifi_port wifi_port = {};
    if (reach_windows_create_wifi(&wifi_port) == REACH_OK)
    {
        (void)reach_wifi_service_create(wifi_port, reach_settings_async_notify_any_thread, app,
                                        &app->wifi_service);
    }
    reach_bluetooth_port bluetooth_port = {};
    if (reach_windows_create_bluetooth(&bluetooth_port) == REACH_OK)
    {
        (void)reach_bluetooth_service_create(bluetooth_port, reach_settings_async_notify_any_thread,
                                             app, &app->bluetooth_service);
    }

    if (reach_windows_create_user_account(&app->user_account) == REACH_OK &&
        app->user_account.ops.query != nullptr)
    {
        reach_user_account_info info = {};
        if (app->user_account.ops.query(app->user_account.account, &info) == REACH_OK)
        {
            reach_settings_model_set_account(&app->model, info.display_name, info.user_name,
                                             info.is_administrator, info.picture_icon_id);
        }
    }

    uint16_t config_path[260] = {};
    if (reach_windows_default_config_path(config_path, 260) == REACH_OK &&
        reach_windows_create_config_store(config_path, &app->config_store) == REACH_OK &&
        reach_config_service_create(app->config_store,
                                    reach_settings_on_config_service_event_any_thread, app,
                                    &app->config_service) == REACH_OK)
    {
        if (reach_windows_config_watch_create(config_path,
                                              reach_settings_on_config_file_changed_on_worker, app,
                                              &app->config_watch) != REACH_OK)
        {
            reach_log_error("Could not watch the Reach config; Settings will not update live.");
        }
        reach_settings_load_power_config(app);
        reach_settings_load_theme_config(app);
        reach_settings_load_widget_config(app, 0);
        reach_settings_load_top_bar_config(app);
    }

    app->bounds = reach_settings_default_bounds(app);
    reach_settings_refresh_layout(app);
    *out_app = app;
    return REACH_OK;
}

reach_result reach_settings_app_start(reach_settings_app *app)
{
    if (app == nullptr || app->window.ops.set_bounds == nullptr ||
        app->window.ops.set_event_callback == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }
    reach_result result =
        app->window.ops.set_event_callback(app->window.window, reach_settings_handle_event, app);
    if (result == REACH_OK)
    {
        result = app->window.ops.set_bounds(app->window.window, app->bounds);
    }
    if (result == REACH_OK && app->window.ops.show != nullptr)
    {
        result = app->window.ops.show(app->window.window);
    }
    if (result != REACH_OK)
    {
        return result;
    }
    app->running = 1;
    app->dirty = 1;
    if (app->system_controls.start_watching != nullptr)
    {
        (void)app->system_controls.start_watching(
            app->system_controls.userdata, reach_settings_on_system_controls_changed_any_thread,
            app);
    }
    reach_settings_request_bluetooth_radio(app);
    if (!reach_settings_schedule_resume(app))
    {
        reach_settings_schedule_verification(app);
    }
    reach_settings_schedule_reach_check(app);
    reach_settings_refresh_install_actions(app);
    reach_settings_refresh_retriever_icon(app);
    reach_settings_schedule_retriever_refresh(app);
    if (app->model.selected_page == REACH_SETTINGS_PAGE_WIFI)
    {
        reach_settings_enter_wifi_page(app);
    }
    else if (app->model.selected_page == REACH_SETTINGS_PAGE_UPDATE)
    {
        reach_settings_load_diagnostics(app);
    }
    return REACH_OK;
}

static double reach_settings_app_caret_deadline(const reach_settings_app *app)
{
    if (app == nullptr || (app->window.ops.is_minimized != nullptr &&
                           app->window.ops.is_minimized(app->window.window)))
        return 0.0;
    if (app->renderer.ops.retained_supported != nullptr &&
        app->renderer.ops.retained_supported(app->renderer.backend))
        return 0.0;
    double deadline = reach_settings_model_caret_deadline(&app->model);
    if (deadline <= 0.0)
        return 0.0;
    reach_rect_f32 field = {}, viewport = {0.0f, 0.0f, app->bounds.width, app->bounds.height};
    const reach_settings_model *model = &app->model;
    if (model->selected_page == REACH_SETTINGS_PAGE_ACCOUNT)
        field = app->layout.account_password_fields[model->account_focused_field];
    else if (model->selected_page == REACH_SETTINGS_PAGE_POWER_SLEEP)
    {
        if (model->power_focused_field < 0 ||
            model->power_focused_field >= REACH_SETTINGS_POWER_FIELD_COUNT)
            return 0.0;
        field =
            app->layout.power_custom_fields[model->power_focused_timer][model->power_focused_field];
    }
    else if (model->selected_page == REACH_SETTINGS_PAGE_WIFI)
    {
        if (model->wifi.radio != REACH_WIFI_RADIO_ON)
            return 0.0;
        viewport = app->layout.wifi_viewport;
        if (model->wifi_focused_field == REACH_SETTINGS_WIFI_FIELD_KEY)
            field = app->layout.wifi_key_field;
        else if (model->wifi_focused_field == REACH_SETTINGS_WIFI_FIELD_ADD_NAME)
            field = app->layout.wifi_add_name_field;
        else if (model->wifi_focused_field == REACH_SETTINGS_WIFI_FIELD_ADD_KEY)
            field = app->layout.wifi_add_key_field;
    }
    else if (model->selected_page == REACH_SETTINGS_PAGE_DESKTOP &&
             model->top_bar_now_playing_picker_open &&
             model->top_bar_now_playing_picker_search_focused)
    {
        field = app->layout.top_bar_now_playing_picker_search_field;
        viewport = field;
    }
    else if (model->selected_page == REACH_SETTINGS_PAGE_DESKTOP &&
             !model->top_bar_now_playing_picker_open && model->top_bar_now_playing_target_focused)
    {
        viewport = app->layout.page_viewport;
        field = app->layout.top_bar_now_playing_target_field;
    }
    if (field.width <= 0.0f || field.height <= 0.0f || viewport.width <= 0.0f ||
        viewport.height <= 0.0f || field.x >= viewport.x + viewport.width ||
        field.x + field.width <= viewport.x || field.y >= viewport.y + viewport.height ||
        field.y + field.height <= viewport.y)
        return 0.0;
    return deadline;
}

reach_result reach_settings_app_update(reach_settings_app *app, double delta_seconds)
{
    if (app == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }
    if (app->async_notify.exchange(0) != 0)
    {
        app->dirty = 1;
    }
    reach_settings_apply_config_refresh(app);
    reach_workload_add(REACH_WORKLOAD_APP_UPDATES, 1);
    if (reach_monitor_refresh_retry_due(&app->monitor_refresh_retry) ||
        reach_monitor_topology_confirmation_due(&app->monitor_topology))
    {
        app->monitor_refresh_retry.scheduled = 0;
        app->monitor_topology.confirmation_scheduled = 0;
        int32_t redraw =
            app->monitor_topology.hint_active
                ? reach_settings_reconcile_topology_hint(app)
                : reach_settings_refresh_monitors(app) != REACH_MONITOR_TOPOLOGY_FAILED;
        if (redraw)
        {
            reach_settings_refresh_bounds(app);
            reach_settings_constrain_to_displays(app);
            app->dirty = 1;
        }
    }
    reach_settings_apply_progress(app);
    reach_settings_apply_result(app);
    reach_settings_apply_reach_progress(app);
    reach_settings_apply_reach_result(app);
    reach_settings_apply_startup_result(app);
    reach_settings_apply_installed_apps_snapshot(app);
    reach_settings_apply_picked_sound(app);
    reach_settings_keep_picked_wallpapers(app);
    reach_settings_apply_kept_wallpapers(app);
    reach_settings_apply_wallpaper_listing(app);
    if (reach_icon_service_take_loads_completed(app->picture_service))
    {
        reach_settings_release_evicted_pictures(app);
        reach_settings_load_wallpaper_thumbnails(app);
        app->dirty = 1;
    }
    if (reach_icon_service_take_loads_completed(app->icon_service))
    {
        uint64_t retired[32] = {};
        while (size_t count = reach_icon_service_take_evicted(app->icon_service, retired, 32))
        {
            for (size_t i = 0; i < count; ++i)
                app->renderer.ops.release_icon(app->renderer.backend, retired[i]);
        }
        reach_settings_refresh_startup_icons(app);
        reach_settings_refresh_installed_app_icons(app);
        reach_settings_refresh_bluetooth_icons(app);
        reach_settings_refresh_retriever_icon(app);
        app->dirty = 1;
    }
    uint32_t system_changes = app->system_controls_change_flags.exchange(0);
    if ((system_changes & REACH_SYSTEM_CONTROLS_CHANGE_BLUETOOTH) != 0)
    {
        reach_settings_request_bluetooth_radio(app);
    }
    if ((system_changes & REACH_SYSTEM_CONTROLS_CHANGE_POWER) != 0)
    {
        reach_system_status_refresh_system(app->system_status, REACH_SYSTEM_CONTROLS_CHANGE_POWER);
    }
    reach_system_status_system_snapshot system_snapshot = {};
    if (app->system_status != nullptr &&
        reach_system_status_take_system(app->system_status, &system_snapshot) &&
        system_snapshot.bluetooth_valid)
    {
        reach_settings_apply_bluetooth_radio(app, &system_snapshot.bluetooth);
        app->dirty = 1;
    }
    reach_settings_apply_wifi_snapshot(app);
    reach_settings_apply_bluetooth_snapshot(app);
    if (reach_settings_model_advance_scroll(&app->model, reach_motion_now_seconds()))
    {
        app->dirty = 1;
    }
    double animation_now = reach_motion_now_seconds();
    if (reach_settings_model_sample_wifi_animations_at(&app->model, animation_now))
    {
        app->dirty = 1;
    }
    if (reach_settings_model_sample_bluetooth_animations_at(&app->model, animation_now))
    {
        app->dirty = 1;
    }
    if (reach_settings_model_finish_visual_motion_at(&app->model, animation_now))
    {
        app->dirty = 1;
    }
    if (reach_settings_app_caret_deadline(app) > 0.0 &&
        reach_settings_model_update_caret(&app->model, reach_motion_now_seconds()))
        app->dirty = 1;
    int32_t motion_fallback =
        reach_render_backend_content_sampling_active(&app->renderer, app->render_commands.get());
    if (!app->dirty && !app->render_commands->requires_content_sampling &&
        app->renderer.ops.sample_content != nullptr &&
        app->renderer.ops.content_sampling_required != nullptr &&
        app->renderer.ops.content_sampling_required(app->renderer.backend))
    {
        reach_result result = app->renderer.ops.sample_content(app->renderer.backend);
        app->motion_fallback_active = reach_render_backend_content_sampling_active(
            &app->renderer, app->render_commands.get());
        return result;
    }
    if (motion_fallback || app->motion_fallback_active)
        app->dirty = 1;
    app->motion_fallback_active = motion_fallback;
    if (app->dirty)
    {
        reach_settings_refresh_bounds(app);
        reach_settings_refresh_layout(app);
        if (reach_settings_app_caret_deadline(app) > 0.0)
            reach_settings_model_update_caret(&app->model, reach_motion_now_seconds());
        reach_result result = reach_settings_render(app);
        if (result != REACH_OK)
        {
            return result;
        }
        app->dirty = 0;
    }
    return REACH_OK;
}

reach_result reach_settings_app_dispatch_events(reach_settings_app *app)
{
    if (app == nullptr || app->window.ops.dispatch_events == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }
    return app->window.ops.dispatch_events(app->window.window);
}

const reach_render_device_port *reach_settings_app_render_device(const reach_settings_app *app)
{
    return app != nullptr ? &app->render_device_port : nullptr;
}

reach_result reach_settings_app_recover_render_device(reach_settings_app *app)
{
    if (app == nullptr || app->render_device_port.ops.recover == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }

    const reach_render_device_port &port = app->render_device_port;
    uint64_t generation = port.ops.status(port.device).generation;
    reach_result result = port.ops.recover(port.device);
    if (result == REACH_OK && port.ops.status(port.device).generation != generation)
    {
        app->dirty = 1;
    }
    return result;
}

int32_t reach_settings_app_has_pending_events(const reach_settings_app *app)
{
    return app != nullptr && app->window.ops.has_pending_events != nullptr &&
           app->window.ops.has_pending_events(app->window.window);
}

int32_t reach_settings_app_needs_frame(const reach_settings_app *app)
{
    if (app == nullptr)
    {
        return 0;
    }
    if (reach_monitor_refresh_retry_due(&app->monitor_refresh_retry))
    {
        return 1;
    }
    if (reach_monitor_topology_confirmation_due(&app->monitor_topology))
    {
        return 1;
    }
    reach_settings_reach_worker *reach_worker =
        const_cast<reach_settings_reach_worker *>(&app->reach_worker);
    int32_t reach_busy = 0;
    {
        std::lock_guard<std::mutex> reach_lock(reach_worker->mutex);
        reach_busy = reach_worker->completed;
    }
    reach_settings_startup_worker *startup_worker =
        const_cast<reach_settings_startup_worker *>(&app->startup_worker);
    int32_t startup_busy = 0;
    {
        std::lock_guard<std::mutex> startup_lock(startup_worker->mutex);
        startup_busy = startup_worker->completed;
    }
    reach_settings_update_worker *worker =
        const_cast<reach_settings_update_worker *>(&app->update_worker);
    std::lock_guard<std::mutex> lock(worker->mutex);
    double caret_deadline = reach_settings_app_caret_deadline(app);
    int32_t visible = app->window.ops.is_minimized == nullptr ||
                      !app->window.ops.is_minimized(app->window.window);
    int32_t sampled_visual =
        visible && (app->motion_fallback_active || reach_render_backend_content_sampling_active(
                                                       &app->renderer, app->render_commands.get()));
    double visual_deadline = visible ? reach_settings_model_visual_deadline(&app->model) : 0;
    return (visual_deadline > 0 && reach_motion_wait_ms(visual_deadline) == 0) ||
           (caret_deadline > 0.0 && reach_motion_wait_ms(caret_deadline) == 0) || sampled_visual ||
           app->dirty || reach_busy || startup_busy || worker->completed ||
           app->update_worker.progress_state.load() != 0 ||
           reach_settings_model_scroll_pending(&app->model) || app->async_notify.load() != 0 ||
           app->system_controls_change_flags.load() != 0 ||
           reach_settings_model_wifi_animations_active(&app->model) ||
           reach_settings_model_bluetooth_animations_active(&app->model);
}

int32_t reach_settings_app_frame_rate_hz(const reach_settings_app *app)
{
    if (app == nullptr)
    {
        return 60;
    }
    reach_system_status_system_snapshot power = {};
    reach_system_status_read_system(app->system_status, &power);
    reach_monitor_info primary = {};
    const int32_t has_primary = app->monitors.list != nullptr &&
                                app->monitors.ops.primary != nullptr &&
                                app->monitors.ops.primary(app->monitors.list, &primary);
    return reach_frame_rate_resolve(reach_settings_model_high_refresh_rate(&app->model),
                                    has_primary ? primary.refresh_rate_hz : 0,
                                    power.power_valid && power.power.battery_saver_on);
}

uint32_t reach_settings_app_idle_wait_ms(const reach_settings_app *app)
{
    if (app == nullptr)
    {
        return INFINITE;
    }
    uint32_t wait_ms = app->monitor_refresh_retry.scheduled
                           ? reach_monitor_refresh_retry_wait_ms(&app->monitor_refresh_retry)
                           : INFINITE;
    if (app->monitor_topology.confirmation_scheduled)
    {
        uint32_t confirmation_wait =
            reach_monitor_topology_confirmation_wait_ms(&app->monitor_topology);
        if (wait_ms == INFINITE || confirmation_wait < wait_ms)
        {
            wait_ms = confirmation_wait;
        }
    }
    double caret_deadline = reach_settings_app_caret_deadline(app);
    if (caret_deadline > 0.0)
    {
        uint32_t caret_wait = reach_motion_wait_ms(caret_deadline);
        if (caret_wait < wait_ms)
            wait_ms = caret_wait;
    }
    int32_t visible = app->window.ops.is_minimized == nullptr ||
                      !app->window.ops.is_minimized(app->window.window);
    double visual_deadline = visible ? reach_settings_model_visual_deadline(&app->model) : 0;
    if (visual_deadline > 0)
    {
        uint32_t visual_wait = reach_motion_wait_ms(visual_deadline);
        if (visual_wait < wait_ms)
            wait_ms = visual_wait;
    }
    return wait_ms;
}

int32_t reach_settings_app_running(const reach_settings_app *app)
{
    return app != nullptr && app->running;
}

void reach_settings_app_activate(reach_settings_app *app)
{
    if (app != nullptr && app->window.ops.raise != nullptr)
    {
        (void)app->window.ops.raise(app->window.window);
    }
}

void reach_settings_app_open_section(reach_settings_app *app, const wchar_t *section)
{
    if (app == nullptr || section == nullptr || section[0] == 0)
    {
        return;
    }
    if (lstrcmpiW(section, L"top-bar-now-playing") == 0)
    {
        reach_settings_model_select_page(&app->model, REACH_SETTINGS_PAGE_DESKTOP);
        reach_settings_model_top_bar_now_playing_picker_close(&app->model);
        reach_settings_refresh_bounds(app);
        reach_settings_refresh_layout(app);
        const float scroll_offset =
            reach_scroll_view_value_at(&app->model.desktop_scroll, app->layout.scroll_time);
        const float target_scroll = scroll_offset + app->layout.top_bar_now_playing_target_card.y -
                                    app->layout.page_viewport.y - 24.0f;
        (void)reach_scroll_view_set_position(&app->model.desktop_scroll, target_scroll);
        (void)reach_scroll_view_sync(&app->model.desktop_scroll, REACH_SCROLL_VIEW_SET,
                                     reach_motion_now_seconds());
        reach_settings_model_top_bar_now_playing_focus(&app->model);
        app->dirty = 1;
    }
}

void reach_settings_app_destroy(reach_settings_app *app)
{
    if (app == nullptr)
    {
        return;
    }
    if (app->system_controls.stop_watching != nullptr)
    {
        app->system_controls.stop_watching(app->system_controls.userdata);
    }
    if (app->update_worker.thread_started)
    {
        {
            std::lock_guard<std::mutex> lock(app->update_worker.mutex);
            app->update_worker.stop = 1;
            app->update_worker.pending = 0;
        }
        if (app->windows_update.cancel != nullptr)
        {
            app->windows_update.cancel(app->windows_update.userdata);
        }
        app->update_worker.cv.notify_one();
    }
    if (app->reach_worker.thread_started)
    {
        {
            std::lock_guard<std::mutex> lock(app->reach_worker.mutex);
            app->reach_worker.stop = 1;
            app->reach_worker.pending = 0;
        }
        if (app->app_update.cancel != nullptr)
        {
            app->app_update.cancel(app->app_update.userdata);
        }
        app->reach_worker.cv.notify_one();
    }
    if (app->startup_worker.thread_started)
    {
        {
            std::lock_guard<std::mutex> lock(app->startup_worker.mutex);
            app->startup_worker.stop = 1;
            app->startup_worker.pending = 0;
        }
        app->startup_worker.cv.notify_one();
    }
    reach_icon_service_stop(app->icon_service);
    reach_icon_service_stop(app->picture_service);

    if (REACH_FLAT_PORT_PRESENT(app->file_picker, open))
    {
        app->file_picker.destroy(app->file_picker.userdata);
        app->file_picker = {};
    }
    if (REACH_FLAT_PORT_PRESENT(app->wallpaper_picker, open))
    {
        app->wallpaper_picker.destroy(app->wallpaper_picker.userdata);
        app->wallpaper_picker = {};
    }
    if (REACH_FLAT_PORT_PRESENT(app->wallpaper_library, keep))
    {
        app->wallpaper_library.destroy(app->wallpaper_library.userdata);
        app->wallpaper_library = {};
    }
    if (REACH_FLAT_PORT_PRESENT(app->system_sound, play))
    {
        app->system_sound.destroy(app->system_sound.userdata);
        app->system_sound = {};
    }

    if (app->renderer.ops.destroy != nullptr)
    {
        app->renderer.ops.destroy(app->renderer.backend);
        app->renderer.ops.destroy = nullptr;
    }
    if (app->window.ops.destroy != nullptr)
    {
        app->window.ops.destroy(app->window.window);
        app->window.ops.destroy = nullptr;
    }

    if (app->update_worker.thread_started)
    {
        app->update_worker.thread.join();
    }
    if (app->reach_worker.thread_started)
    {
        app->reach_worker.thread.join();
    }
    if (app->startup_worker.thread_started)
    {
        app->startup_worker.thread.join();
    }
    reach_settings_model_wifi_clear_secrets(&app->model);
    reach_wifi_service_destroy(app->wifi_service);
    app->wifi_service = nullptr;
    reach_bluetooth_service_destroy(app->bluetooth_service);
    app->bluetooth_service = nullptr;
    reach_system_status_destroy(app->system_status);
    app->system_status = nullptr;
    if (app->system_controls.destroy != nullptr)
    {
        app->system_controls.destroy(app->system_controls.userdata);
    }
    reach_installed_apps_service_destroy(app->installed_apps_service);
    app->installed_apps_service = nullptr;
    if (app->installed_apps_port.ops.destroy != nullptr)
    {
        app->installed_apps_port.ops.destroy(app->installed_apps_port.apps);
    }
    if (app->installed_apps_launcher.ops.destroy != nullptr)
    {
        app->installed_apps_launcher.ops.destroy(app->installed_apps_launcher.launcher);
    }
    app->installed_apps_port = {};
    app->installed_apps_launcher = {};
    if (app->startup_apps.ops.destroy != nullptr)
    {
        app->startup_apps.ops.destroy(app->startup_apps.apps);
    }
    reach_icon_service_destroy(app->icon_service);
    app->icon_service = nullptr;
    reach_icon_service_destroy(app->picture_service);
    app->picture_service = nullptr;
    if (app->app_update.destroy != nullptr)
    {
        app->app_update.destroy(app->app_update.userdata);
    }
    if (app->windows_update.destroy != nullptr)
    {
        app->windows_update.destroy(app->windows_update.userdata);
    }
    reach_windows_config_watch_destroy(app->config_watch);
    app->config_watch = nullptr;
    (void)reach_config_service_flush(app->config_service);
    reach_config_service_destroy(app->config_service);
    app->config_service = nullptr;
    if (app->config_store.ops.destroy != nullptr)
    {
        app->config_store.ops.destroy(app->config_store.store);
    }
    if (app->user_account.ops.destroy != nullptr)
    {
        app->user_account.ops.destroy(app->user_account.account);
    }
    if (app->power_session.ops.destroy != nullptr)
    {
        app->power_session.ops.destroy(app->power_session.session);
    }
    if (app->monitors.ops.destroy != nullptr)
    {
        app->monitors.ops.destroy(app->monitors.list);
    }
    if (app->renderer.ops.destroy != nullptr)
    {
        app->renderer.ops.destroy(app->renderer.backend);
    }
    if (app->window.ops.destroy != nullptr)
    {
        app->window.ops.destroy(app->window.window);
    }
    reach_windows_destroy_render_device(app->render_device);
    delete app;
}
