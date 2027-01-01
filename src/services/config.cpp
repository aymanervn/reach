#include "reach/services/config.h"

#include "reach/ports/port_contract.h"
#include "config_internal.h"

#include "reach/core/theme.h"
#include "pin_config.h"
#include "saved_layout_config.h"

#include <condition_variable>
#include <cstring>
#include <memory>
#include <mutex>
#include <new>
#include <thread>
#include <vector>

enum reach_config_work_type
{
    REACH_CONFIG_WORK_NONE = 0,
    REACH_CONFIG_WORK_SAVE,
    REACH_CONFIG_WORK_RELOAD
};

enum reach_config_operation_type
{
    REACH_CONFIG_OPERATION_ENSURE_DEFAULTS = 1,
    REACH_CONFIG_OPERATION_PIN_PATH,
    REACH_CONFIG_OPERATION_PIN_APP,
    REACH_CONFIG_OPERATION_UNPIN_ID,
    REACH_CONFIG_OPERATION_UNPIN_PATH,
    REACH_CONFIG_OPERATION_MOVE_PIN,
    REACH_CONFIG_OPERATION_SET_POWER,
    REACH_CONFIG_OPERATION_SET_DISPLAY,
    REACH_CONFIG_OPERATION_TOGGLE_GLASS,
    REACH_CONFIG_OPERATION_SET_NIGHT_LIGHT,
    REACH_CONFIG_OPERATION_SET_NIGHT_LIGHT_SCHEDULE,
    REACH_CONFIG_OPERATION_FOLLOW_NIGHT_LIGHT_SCHEDULE,
    REACH_CONFIG_OPERATION_SET_TOP_BAR,
    REACH_CONFIG_OPERATION_SET_NOTIFICATIONS,
    REACH_CONFIG_OPERATION_SET_DO_NOT_DISTURB,
    REACH_CONFIG_OPERATION_SET_DESKTOP_WIDGET,
    REACH_CONFIG_OPERATION_SET_WIDGET_GLASS,
    REACH_CONFIG_OPERATION_SET_WIDGETS_FREE_SIZE,
    REACH_CONFIG_OPERATION_RESET_WIDGET_POSITIONS,
    REACH_CONFIG_OPERATION_SET_WIDGET_PLACEMENT,
    REACH_CONFIG_OPERATION_SET_DOCK_SIZE,
    REACH_CONFIG_OPERATION_SET_DOCK_AUTO_HIDE,
    REACH_CONFIG_OPERATION_SET_DOCK_RECYCLE_BIN,
    REACH_CONFIG_OPERATION_SET_DOCK_POSITION,
    REACH_CONFIG_OPERATION_SET_DESKTOP_ICONS,
    REACH_CONFIG_OPERATION_SET_DESKTOP_ICON_SIZE,
    REACH_CONFIG_OPERATION_SET_DESKTOP_ICONS_SIDE,
    REACH_CONFIG_OPERATION_SET_WALLPAPERS,
    REACH_CONFIG_OPERATION_SET_MONITOR_WALLPAPER,
    REACH_CONFIG_OPERATION_SET_VERSION,
    REACH_CONFIG_OPERATION_SAVE_LAYOUT,
    REACH_CONFIG_OPERATION_REMOVE_LAYOUT,
    REACH_CONFIG_OPERATION_SET_WINDOW_PLACE,
    REACH_CONFIG_OPERATION_CLEAR_WINDOW_PLACE
};

struct reach_config_operation
{
    reach_config_operation_type type;
    reach_pinned_app_model app;
    uint16_t path[260];
    uint16_t monitor_wallpaper_paths[REACH_MAX_WALLPAPER_MONITORS][260];
    reach_wallpaper_look wallpaper_look;
    reach_wallpaper_look monitor_wallpaper_looks[REACH_MAX_WALLPAPER_MONITORS];
    reach_config_power_settings power;
    reach_config_display_settings display;
    int32_t night_light;
    int32_t night_light_kelvin;
    reach_config_night_light_schedule night_light_schedule;
    int32_t night_light_next_change;
    reach_config_top_bar_settings top_bar;
    reach_config_notification_settings notifications;
    int32_t do_not_disturb;
    int32_t dock_size;
    int32_t dock_auto_hide;
    int32_t dock_recycle_bin;
    reach_config_dock_position dock_position;
    int32_t desktop_icons;
    int32_t desktop_icon_size;
    reach_config_desktop_icons_side desktop_icons_side;
    uint32_t pin_id;
    size_t target_index;
    reach_config_widget_placement widget_placement;
    int32_t widget_enabled;
    int32_t widgets_free_size;
    size_t monitor_count;
    reach_saved_layout layout;
    uint32_t layout_id;
    reach_window_place place;
};

struct reach_config_service
{
    reach_config_store_port store;
    reach_config_service_notify_any_thread notify;
    void *notify_user;
    std::thread thread;
    std::mutex mutex;
    std::condition_variable cv;
    int32_t thread_started;
    int32_t stop;
    int32_t save_pending;
    int32_t reload_pending;
    int32_t in_flight;
    int32_t dirty;
    reach_result last_persist_result;
    uint64_t generation;
    uint64_t published_generation;
    uint64_t consumed_generation;
    reach_config_snapshot snapshot;
    std::vector<reach_config_operation> pending_operations;
};

static reach_result reach_config_apply_operation(reach_config_snapshot *snapshot,
                                                 const reach_config_operation *operation,
                                                 int32_t *out_changed)
{
    if (snapshot == nullptr || operation == nullptr || out_changed == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }
    *out_changed = 0;
    switch (operation->type)
    {
    case REACH_CONFIG_OPERATION_ENSURE_DEFAULTS:
        return reach_pin_config_ensure_defaults(snapshot, out_changed);
    case REACH_CONFIG_OPERATION_PIN_PATH:
        return reach_pin_config_pin_path(snapshot, operation->path, out_changed);
    case REACH_CONFIG_OPERATION_PIN_APP:
        return reach_pin_config_pin_app(snapshot, &operation->app, operation->target_index,
                                        out_changed);
    case REACH_CONFIG_OPERATION_UNPIN_ID:
        return reach_pin_config_unpin_id(snapshot, operation->pin_id, out_changed);
    case REACH_CONFIG_OPERATION_UNPIN_PATH:
        return reach_pin_config_unpin_path(snapshot, operation->path, out_changed);
    case REACH_CONFIG_OPERATION_MOVE_PIN:
        return reach_pin_config_move_id(snapshot, operation->pin_id, operation->target_index,
                                        out_changed);
    case REACH_CONFIG_OPERATION_SET_POWER:
        *out_changed = snapshot->power_screen_off_minutes != operation->power.screen_off_minutes ||
                       snapshot->power_sleep_minutes != operation->power.sleep_minutes ||
                       snapshot->power_lock_minutes != operation->power.lock_minutes ||
                       snapshot->power_shutdown_minutes != operation->power.shutdown_minutes ||
                       snapshot->power_restart_minutes != operation->power.restart_minutes ||
                       snapshot->power_sleep_wait_apps != operation->power.sleep_wait_apps ||
                       snapshot->power_shutdown_wait_apps != operation->power.shutdown_wait_apps ||
                       snapshot->power_restart_wait_apps != operation->power.restart_wait_apps;
        snapshot->power_screen_off_minutes = operation->power.screen_off_minutes;
        snapshot->power_sleep_minutes = operation->power.sleep_minutes;
        snapshot->power_lock_minutes = operation->power.lock_minutes;
        snapshot->power_shutdown_minutes = operation->power.shutdown_minutes;
        snapshot->power_restart_minutes = operation->power.restart_minutes;
        snapshot->power_sleep_wait_apps = operation->power.sleep_wait_apps;
        snapshot->power_shutdown_wait_apps = operation->power.shutdown_wait_apps;
        snapshot->power_restart_wait_apps = operation->power.restart_wait_apps;
        return REACH_OK;
    case REACH_CONFIG_OPERATION_SET_DISPLAY:
        *out_changed = snapshot->high_refresh_rate != operation->display.high_refresh_rate ||
                       snapshot->bundled_font != operation->display.bundled_font ||
                       snapshot->light_theme != operation->display.light_theme ||
                       snapshot->accent_preset != operation->display.accent_preset ||
                       snapshot->windows_system_theme != operation->display.windows_system_theme ||
                       snapshot->windows_app_theme != operation->display.windows_app_theme;
        snapshot->high_refresh_rate = operation->display.high_refresh_rate;
        snapshot->bundled_font = operation->display.bundled_font;
        snapshot->light_theme = operation->display.light_theme;
        snapshot->accent_preset = operation->display.accent_preset;
        snapshot->windows_system_theme = operation->display.windows_system_theme;
        snapshot->windows_app_theme = operation->display.windows_app_theme;
        return REACH_OK;
    case REACH_CONFIG_OPERATION_TOGGLE_GLASS:
        snapshot->glass.enabled = !snapshot->glass.enabled;
        *out_changed = 1;
        return REACH_OK;
    case REACH_CONFIG_OPERATION_SET_NIGHT_LIGHT:
        *out_changed = snapshot->night_light != operation->night_light ||
                       snapshot->night_light_kelvin != operation->night_light_kelvin;
        snapshot->night_light = operation->night_light;
        snapshot->night_light_kelvin = operation->night_light_kelvin;
        return REACH_OK;
    case REACH_CONFIG_OPERATION_SET_NIGHT_LIGHT_SCHEDULE:
        *out_changed =
            snapshot->night_light_schedule.enabled != operation->night_light_schedule.enabled ||
            snapshot->night_light_schedule.from_minute !=
                operation->night_light_schedule.from_minute ||
            snapshot->night_light_schedule.to_minute != operation->night_light_schedule.to_minute;
        if (*out_changed)
        {
            snapshot->night_light_schedule = operation->night_light_schedule;
            snapshot->night_light_next_change = 0;
        }
        return REACH_OK;
    case REACH_CONFIG_OPERATION_FOLLOW_NIGHT_LIGHT_SCHEDULE:
        if (!snapshot->night_light_schedule.enabled)
        {
            *out_changed = 0;
            return REACH_OK;
        }
        *out_changed = snapshot->night_light != operation->night_light ||
                       snapshot->night_light_next_change != operation->night_light_next_change;
        snapshot->night_light = operation->night_light;
        snapshot->night_light_next_change = operation->night_light_next_change;
        return REACH_OK;
    case REACH_CONFIG_OPERATION_SET_TOP_BAR:
    {
        const uint16_t *target = operation->top_bar.now_playing_target[0] != 0
                                     ? operation->top_bar.now_playing_target
                                     : (const uint16_t *)u"last";
        const reach_config_top_bar_transparent_text transparent_text =
            operation->top_bar.transparent_text >= REACH_CONFIG_TOP_BAR_TRANSPARENT_TEXT_AUTO &&
                    operation->top_bar.transparent_text <=
                        REACH_CONFIG_TOP_BAR_TRANSPARENT_TEXT_DARK
                ? operation->top_bar.transparent_text
                : REACH_CONFIG_TOP_BAR_TRANSPARENT_TEXT_AUTO;
        *out_changed = snapshot->top_bar_style != operation->top_bar.style ||
                       snapshot->top_bar_mode != operation->top_bar.mode ||
                       snapshot->top_bar_overlay != operation->top_bar.overlay ||
                       snapshot->top_bar_transparent_text != transparent_text ||
                       !reach_utf16_equal(snapshot->top_bar_now_playing_target, target);
        snapshot->top_bar_style = operation->top_bar.style;
        snapshot->top_bar_mode = operation->top_bar.mode;
        snapshot->top_bar_overlay = operation->top_bar.overlay;
        snapshot->top_bar_transparent_text = transparent_text;
        reach_copy_utf16(snapshot->top_bar_now_playing_target, 260, target);
        return REACH_OK;
    }
    case REACH_CONFIG_OPERATION_SET_NOTIFICATIONS:
        *out_changed = snapshot->notification_sound != operation->notifications.sound ||
                       !reach_utf16_equal(snapshot->notification_sound_path,
                                          operation->notifications.sound_path);
        snapshot->notification_sound = operation->notifications.sound;
        reach_copy_utf16(snapshot->notification_sound_path, 260,
                         operation->notifications.sound_path);
        return REACH_OK;
    case REACH_CONFIG_OPERATION_SET_DO_NOT_DISTURB:
        *out_changed = snapshot->do_not_disturb != operation->do_not_disturb;
        snapshot->do_not_disturb = operation->do_not_disturb;
        return REACH_OK;
    case REACH_CONFIG_OPERATION_RESET_WIDGET_POSITIONS:
        *out_changed = 0;
        for (auto &placement : snapshot->widget_placements)
        {
            *out_changed |= placement.x != -1 || placement.y != -1;
            placement.x = -1;
            placement.y = -1;
        }
        return REACH_OK;
    case REACH_CONFIG_OPERATION_SET_WIDGET_PLACEMENT:
        if (operation->target_index >= REACH_MAX_DESKTOP_WIDGETS)
        {
            return REACH_INVALID_ARGUMENT;
        }
        *out_changed =
            std::memcmp(&snapshot->widget_placements[operation->target_index],
                        &operation->widget_placement, sizeof(operation->widget_placement)) != 0;
        snapshot->widget_placements[operation->target_index] = operation->widget_placement;
        return REACH_OK;
    case REACH_CONFIG_OPERATION_SET_DESKTOP_WIDGET:
    {
        const uint32_t bit = 1u << operation->target_index;
        const uint32_t next = operation->widget_enabled ? snapshot->desktop_widgets | bit
                                                        : snapshot->desktop_widgets & ~bit;
        *out_changed = next != snapshot->desktop_widgets;
        snapshot->desktop_widgets = next;
        return REACH_OK;
    }
    case REACH_CONFIG_OPERATION_SET_WIDGET_GLASS:
    {
        const uint32_t bit = 1u << operation->target_index;
        const uint32_t next = operation->widget_enabled ? snapshot->glass_widgets | bit
                                                        : snapshot->glass_widgets & ~bit;
        *out_changed = next != snapshot->glass_widgets;
        snapshot->glass_widgets = next;
        return REACH_OK;
    }
    case REACH_CONFIG_OPERATION_SET_WIDGETS_FREE_SIZE:
        *out_changed = snapshot->widgets_free_size != operation->widgets_free_size;
        snapshot->widgets_free_size = operation->widgets_free_size;
        return REACH_OK;
    case REACH_CONFIG_OPERATION_SET_DOCK_SIZE:
        *out_changed = snapshot->dock_size != operation->dock_size;
        snapshot->dock_size = operation->dock_size;
        return REACH_OK;
    case REACH_CONFIG_OPERATION_SET_DOCK_AUTO_HIDE:
        *out_changed = snapshot->dock_auto_hide != operation->dock_auto_hide;
        snapshot->dock_auto_hide = operation->dock_auto_hide;
        return REACH_OK;
    case REACH_CONFIG_OPERATION_SET_DOCK_RECYCLE_BIN:
        *out_changed = snapshot->dock_recycle_bin != operation->dock_recycle_bin;
        snapshot->dock_recycle_bin = operation->dock_recycle_bin;
        return REACH_OK;
    case REACH_CONFIG_OPERATION_SET_DOCK_POSITION:
        *out_changed = snapshot->dock_position != operation->dock_position;
        snapshot->dock_position = operation->dock_position;
        return REACH_OK;
    case REACH_CONFIG_OPERATION_SET_DESKTOP_ICONS:
        *out_changed = snapshot->desktop_icons != operation->desktop_icons;
        snapshot->desktop_icons = operation->desktop_icons;
        return REACH_OK;
    case REACH_CONFIG_OPERATION_SET_DESKTOP_ICON_SIZE:
        *out_changed = snapshot->desktop_icon_size != operation->desktop_icon_size;
        snapshot->desktop_icon_size = operation->desktop_icon_size;
        return REACH_OK;
    case REACH_CONFIG_OPERATION_SET_DESKTOP_ICONS_SIDE:
        *out_changed = snapshot->desktop_icons_side != operation->desktop_icons_side;
        snapshot->desktop_icons_side = operation->desktop_icons_side;
        return REACH_OK;
    case REACH_CONFIG_OPERATION_SET_WALLPAPERS:
        *out_changed =
            !reach_path_equals(snapshot->wallpaper_path, operation->path) ||
            !reach_wallpaper_look_equal(&snapshot->wallpaper_look, &operation->wallpaper_look);
        snapshot->wallpaper_look = operation->wallpaper_look;
        (void)reach_copy_utf16(snapshot->wallpaper_path, 260, operation->path);
        for (size_t index = 0; index < REACH_MAX_WALLPAPER_MONITORS; ++index)
        {
            const uint16_t empty[] = {0};
            const uint16_t *path = index < operation->monitor_count
                                       ? operation->monitor_wallpaper_paths[index]
                                       : empty;
            *out_changed =
                *out_changed || !reach_path_equals(snapshot->monitor_wallpaper_paths[index], path);
            (void)reach_copy_utf16(snapshot->monitor_wallpaper_paths[index], 260, path);
            if (path[0] != 0)
            {
                *out_changed = *out_changed || !reach_wallpaper_look_equal(
                                                   &snapshot->monitor_wallpaper_looks[index],
                                                   &operation->monitor_wallpaper_looks[index]);
                snapshot->monitor_wallpaper_looks[index] =
                    operation->monitor_wallpaper_looks[index];
            }
        }
        return REACH_OK;
    case REACH_CONFIG_OPERATION_SET_MONITOR_WALLPAPER:
        if (operation->target_index >= REACH_MAX_WALLPAPER_MONITORS)
        {
            return REACH_INVALID_ARGUMENT;
        }
        *out_changed = !reach_path_equals(
            snapshot->monitor_wallpaper_paths[operation->target_index], operation->path);
        if (snapshot->monitor_wallpaper_paths[operation->target_index][0] == 0)
        {
            snapshot->monitor_wallpaper_looks[operation->target_index] = snapshot->wallpaper_look;
        }
        (void)reach_copy_utf16(snapshot->monitor_wallpaper_paths[operation->target_index], 260,
                               operation->path);
        return REACH_OK;
    case REACH_CONFIG_OPERATION_SET_VERSION:
        *out_changed = !reach_path_equals(snapshot->version, operation->path);
        (void)reach_copy_utf16(snapshot->version, 32, operation->path);
        return REACH_OK;
    case REACH_CONFIG_OPERATION_SAVE_LAYOUT:
        return reach_saved_layout_config_add(snapshot, &operation->layout, out_changed);
    case REACH_CONFIG_OPERATION_REMOVE_LAYOUT:
        return reach_saved_layout_config_remove(snapshot, operation->layout_id, out_changed);
    case REACH_CONFIG_OPERATION_SET_WINDOW_PLACE:
        return reach_window_place_config_set(snapshot, &operation->place, out_changed);
    case REACH_CONFIG_OPERATION_CLEAR_WINDOW_PLACE:
        return reach_window_place_config_clear(snapshot, &operation->place.app, out_changed);
    default:
        return REACH_INVALID_ARGUMENT;
    }
}

static reach_result
reach_config_apply_operations(reach_config_snapshot *snapshot,
                              const std::vector<reach_config_operation> &operations)
{
    for (const reach_config_operation &operation : operations)
    {
        int32_t changed = 0;
        reach_result result = reach_config_apply_operation(snapshot, &operation, &changed);
        if (result != REACH_OK)
        {
            return result;
        }
    }
    return REACH_OK;
}

static reach_result reach_config_service_load_store(reach_config_service *service,
                                                    reach_config_snapshot *out_snapshot)
{
    reach_result result = service->store.ops.begin_transaction(service->store.store);
    int32_t transaction_locked = result == REACH_OK;
    if (result == REACH_OK)
    {
        result = service->store.ops.load(service->store.store, out_snapshot);
    }
    if (transaction_locked)
    {
        service->store.ops.end_transaction(service->store.store);
    }
    return result;
}

static void reach_config_service_emit(reach_config_service *service,
                                      reach_config_service_event event)
{
    reach_config_service_notify_any_thread notify = nullptr;
    void *notify_user = nullptr;
    {
        std::lock_guard<std::mutex> lock(service->mutex);
        if (!service->stop)
        {
            notify = service->notify;
            notify_user = service->notify_user;
        }
    }
    if (notify != nullptr)
    {
        notify(notify_user, event);
    }
}

static void reach_config_service_thread_main(reach_config_service *service)
{
    for (;;)
    {
        reach_config_work_type work = REACH_CONFIG_WORK_NONE;
        std::vector<reach_config_operation> operations;
        {
            std::unique_lock<std::mutex> lock(service->mutex);
            service->cv.wait(
                lock, [service]()
                { return service->stop || service->save_pending || service->reload_pending; });
            if (service->stop && !service->save_pending && !service->reload_pending)
            {
                return;
            }
            if (service->save_pending)
            {
                work = REACH_CONFIG_WORK_SAVE;
                operations.swap(service->pending_operations);
                service->save_pending = 0;
            }
            else if (service->reload_pending)
            {
                work = REACH_CONFIG_WORK_RELOAD;
                service->reload_pending = 0;
            }
            service->in_flight = 1;
        }

        reach_result result = REACH_INVALID_ARGUMENT;
        int32_t publish_snapshot = 0;
        std::unique_ptr<reach_config_snapshot> snapshot(new (std::nothrow) reach_config_snapshot{});
        if (snapshot == nullptr)
        {
            result = REACH_ERROR;
        }
        if (work == REACH_CONFIG_WORK_SAVE)
        {
            int32_t transaction_locked = 0;
            result = snapshot == nullptr
                         ? REACH_ERROR
                         : service->store.ops.begin_transaction(service->store.store);
            transaction_locked = result == REACH_OK;
            if (result == REACH_OK && snapshot != nullptr)
            {
                result = service->store.ops.load(service->store.store, snapshot.get());
            }
            if (result == REACH_OK)
            {
                result = reach_config_apply_operations(snapshot.get(), operations);
            }
            if (result == REACH_OK)
            {
                result = service->store.ops.save(service->store.store, snapshot.get());
            }
            if (transaction_locked)
            {
                service->store.ops.end_transaction(service->store.store);
            }
            {
                std::lock_guard<std::mutex> lock(service->mutex);
                service->last_persist_result = result;
                if (result == REACH_OK)
                {
                    std::unique_ptr<reach_config_snapshot> current(
                        new (std::nothrow) reach_config_snapshot(*snapshot));
                    if (current != nullptr &&
                        reach_config_apply_operations(current.get(), service->pending_operations) ==
                            REACH_OK &&
                        std::memcmp(current.get(), &service->snapshot, sizeof(*current)) != 0)
                    {
                        service->snapshot = *current;
                        ++service->generation;
                        service->published_generation = service->generation;
                        publish_snapshot = 1;
                    }
                    service->dirty = !service->pending_operations.empty();
                    service->save_pending = service->dirty;
                }
                else
                {
                    std::vector<reach_config_operation> pending;
                    pending.reserve(operations.size() + service->pending_operations.size());
                    pending.insert(pending.end(), operations.begin(), operations.end());
                    pending.insert(pending.end(), service->pending_operations.begin(),
                                   service->pending_operations.end());
                    service->pending_operations.swap(pending);
                    service->dirty = 1;
                }
            }
        }
        else if (work == REACH_CONFIG_WORK_RELOAD)
        {
            result = snapshot != nullptr ? reach_config_service_load_store(service, snapshot.get())
                                         : REACH_ERROR;
            if (result == REACH_OK)
            {
                std::lock_guard<std::mutex> lock(service->mutex);
                result = reach_config_apply_operations(snapshot.get(), service->pending_operations);
                if (result == REACH_OK)
                {
                    service->snapshot = *snapshot;
                    ++service->generation;
                    service->published_generation = service->generation;
                    service->dirty = !service->pending_operations.empty();
                    service->save_pending = service->dirty;
                    publish_snapshot = 1;
                }
            }
        }

        {
            std::lock_guard<std::mutex> lock(service->mutex);
            service->in_flight = 0;
        }
        if (publish_snapshot)
        {
            reach_config_service_emit(service, REACH_CONFIG_SERVICE_SNAPSHOT_CHANGED);
        }
        if (work == REACH_CONFIG_WORK_SAVE)
        {
            reach_config_service_emit(service, result == REACH_OK
                                                   ? REACH_CONFIG_SERVICE_PERSISTED
                                                   : REACH_CONFIG_SERVICE_PERSIST_FAILED);
        }
        service->cv.notify_all();
    }
}

static reach_result reach_config_service_ensure_thread(reach_config_service *service)
{
    if (service == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }
    std::lock_guard<std::mutex> lock(service->mutex);
    if (service->thread_started)
    {
        return REACH_OK;
    }
    service->stop = 0;
    try
    {
        service->thread = std::thread(reach_config_service_thread_main, service);
    }
    catch (...)
    {
        return REACH_ERROR;
    }
    service->thread_started = 1;
    return REACH_OK;
}

static reach_result reach_config_service_commit(reach_config_service *service,
                                                const reach_config_operation *operation)
{
    reach_result result = reach_config_service_ensure_thread(service);
    if (result != REACH_OK || operation == nullptr)
    {
        return result != REACH_OK ? result : REACH_INVALID_ARGUMENT;
    }
    int32_t changed = 0;
    {
        std::lock_guard<std::mutex> lock(service->mutex);
        std::unique_ptr<reach_config_snapshot> candidate(
            new (std::nothrow) reach_config_snapshot(service->snapshot));
        if (candidate == nullptr)
        {
            return REACH_ERROR;
        }
        result = reach_config_apply_operation(candidate.get(), operation, &changed);
        if (result != REACH_OK || !changed)
        {
            return result;
        }
        try
        {
            service->pending_operations.push_back(*operation);
        }
        catch (...)
        {
            return REACH_ERROR;
        }
        service->snapshot = *candidate;
        ++service->generation;
        service->published_generation = service->generation;
        service->save_pending = 1;
        service->dirty = 1;
    }
    reach_config_service_emit(service, REACH_CONFIG_SERVICE_SNAPSHOT_CHANGED);
    service->cv.notify_one();
    return REACH_OK;
}

reach_result reach_config_service_create(reach_config_store_port store,
                                         reach_config_service_notify_any_thread notify_any_thread,
                                         void *notify_user, reach_config_service **out_service)
{
    REACH_ASSERT_UI_THREAD();
    if (out_service == nullptr || store.store == nullptr || !REACH_PORT_PRESENT(store))
    {
        return REACH_INVALID_ARGUMENT;
    }
    *out_service = nullptr;
    reach_config_service *service = new (std::nothrow) reach_config_service;
    if (service == nullptr)
    {
        return REACH_ERROR;
    }
    service->thread_started = 0;
    service->stop = 0;
    service->save_pending = 0;
    service->reload_pending = 0;
    service->in_flight = 0;
    service->dirty = 0;
    service->generation = 0;
    service->published_generation = 0;
    service->consumed_generation = 0;
    std::memset(&service->snapshot, 0, sizeof(service->snapshot));
    service->store = store;
    service->notify = notify_any_thread;
    service->notify_user = notify_user;
    service->last_persist_result = REACH_OK;

    reach_result result = reach_config_service_load_store(service, &service->snapshot);
    if (result != REACH_OK)
    {
        delete service;
        return result;
    }

    service->generation = 1;
    service->published_generation = 1;
    service->consumed_generation = 1;
    *out_service = service;
    return REACH_OK;
}

void reach_config_service_destroy(reach_config_service *service)
{
    REACH_ASSERT_UI_THREAD();
    if (service == nullptr)
    {
        return;
    }
    reach_config_service_stop(service);
    delete service;
}

void reach_config_service_stop(reach_config_service *service)
{
    REACH_ASSERT_UI_THREAD();
    if (service == nullptr || !service->thread_started)
    {
        return;
    }
    {
        std::lock_guard<std::mutex> lock(service->mutex);
        service->stop = 1;
        service->reload_pending = 0;
    }
    service->cv.notify_all();
    if (service->thread.joinable())
    {
        service->thread.join();
    }
    service->thread_started = 0;
}

reach_result reach_config_service_flush(reach_config_service *service)
{
    REACH_ASSERT_UI_THREAD();
    if (service == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }
    std::unique_lock<std::mutex> lock(service->mutex);
    service->cv.wait(lock, [service]() { return !service->save_pending && !service->in_flight; });
    return service->dirty ? service->last_persist_result : REACH_OK;
}

reach_result reach_config_service_snapshot(const reach_config_service *service,
                                           reach_config_snapshot *out_snapshot)
{
    REACH_ASSERT_UI_THREAD();
    if (service == nullptr || out_snapshot == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }
    reach_config_service *mutable_service = const_cast<reach_config_service *>(service);
    std::lock_guard<std::mutex> lock(mutable_service->mutex);
    *out_snapshot = mutable_service->snapshot;
    return REACH_OK;
}

int32_t reach_config_service_take_snapshot_update(reach_config_service *service,
                                                  reach_config_snapshot *out_snapshot)
{
    REACH_ASSERT_UI_THREAD();
    if (service == nullptr || out_snapshot == nullptr)
    {
        return 0;
    }
    std::lock_guard<std::mutex> lock(service->mutex);
    if (service->published_generation == service->consumed_generation)
    {
        return 0;
    }
    *out_snapshot = service->snapshot;
    service->consumed_generation = service->published_generation;
    return 1;
}

reach_result reach_config_service_reload(reach_config_service *service)
{
    reach_result result = reach_config_service_ensure_thread(service);
    if (result != REACH_OK)
    {
        return result;
    }
    {
        std::lock_guard<std::mutex> lock(service->mutex);
        service->reload_pending = 1;
    }
    service->cv.notify_one();
    return REACH_OK;
}

reach_result reach_config_service_ensure_defaults(reach_config_service *service)
{
    REACH_ASSERT_UI_THREAD();
    reach_config_operation operation = {};
    operation.type = REACH_CONFIG_OPERATION_ENSURE_DEFAULTS;
    return reach_config_service_commit(service, &operation);
}

reach_result reach_config_service_set_version(reach_config_service *service,
                                              const uint16_t *version)
{
    REACH_ASSERT_UI_THREAD();
    if (version == nullptr || version[0] == 0)
    {
        return REACH_INVALID_ARGUMENT;
    }
    reach_config_operation operation = {};
    operation.type = REACH_CONFIG_OPERATION_SET_VERSION;
    (void)reach_copy_utf16(operation.path, 32, version);
    return reach_config_service_commit(service, &operation);
}

reach_result reach_config_service_pin_path(reach_config_service *service, const uint16_t *path)
{
    REACH_ASSERT_UI_THREAD();
    if (path == nullptr || path[0] == 0)
    {
        return REACH_INVALID_ARGUMENT;
    }
    reach_config_operation operation = {};
    operation.type = REACH_CONFIG_OPERATION_PIN_PATH;
    (void)reach_copy_utf16(operation.path, 260, path);
    return reach_config_service_commit(service, &operation);
}

reach_result reach_config_service_pin_app_at(reach_config_service *service,
                                             const reach_pinned_app_model *app, size_t insert_index)
{
    REACH_ASSERT_UI_THREAD();
    if (app == nullptr || app->application.launch.path[0] == 0)
    {
        return REACH_INVALID_ARGUMENT;
    }
    reach_config_operation operation = {};
    operation.type = REACH_CONFIG_OPERATION_PIN_APP;
    operation.app = *app;
    operation.target_index = insert_index;
    return reach_config_service_commit(service, &operation);
}

reach_result reach_config_service_unpin_id(reach_config_service *service, uint32_t pin_id)
{
    REACH_ASSERT_UI_THREAD();
    if (pin_id == 0)
    {
        return REACH_INVALID_ARGUMENT;
    }
    reach_config_operation operation = {};
    operation.type = REACH_CONFIG_OPERATION_UNPIN_ID;
    operation.pin_id = pin_id;
    return reach_config_service_commit(service, &operation);
}

reach_result reach_config_service_move_pin(reach_config_service *service, uint32_t pin_id,
                                           size_t target_index)
{
    REACH_ASSERT_UI_THREAD();
    if (pin_id == 0)
    {
        return REACH_INVALID_ARGUMENT;
    }
    reach_config_operation operation = {};
    operation.type = REACH_CONFIG_OPERATION_MOVE_PIN;
    operation.pin_id = pin_id;
    operation.target_index = target_index;
    return reach_config_service_commit(service, &operation);
}

reach_result reach_config_service_set_power(reach_config_service *service,
                                            const reach_config_power_settings *settings)
{
    REACH_ASSERT_UI_THREAD();
    if (settings == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }
    reach_config_operation operation = {};
    operation.type = REACH_CONFIG_OPERATION_SET_POWER;
    operation.power = *settings;
    return reach_config_service_commit(service, &operation);
}

reach_result reach_config_service_set_display(reach_config_service *service,
                                              const reach_config_display_settings *settings)
{
    REACH_ASSERT_UI_THREAD();
    if (settings == nullptr || settings->accent_preset < 0 ||
        settings->accent_preset >= REACH_ACCENT_PRESET_COUNT ||
        settings->windows_system_theme < REACH_CONFIG_THEME_FOLLOW_REACH ||
        settings->windows_system_theme > REACH_CONFIG_THEME_DARK ||
        settings->windows_app_theme < REACH_CONFIG_THEME_FOLLOW_REACH ||
        settings->windows_app_theme > REACH_CONFIG_THEME_DARK)
    {
        return REACH_INVALID_ARGUMENT;
    }
    reach_config_operation operation = {};
    operation.type = REACH_CONFIG_OPERATION_SET_DISPLAY;
    operation.display = *settings;
    return reach_config_service_commit(service, &operation);
}

reach_result reach_config_service_toggle_glass(reach_config_service *service)
{
    REACH_ASSERT_UI_THREAD();
    reach_config_operation operation = {};
    operation.type = REACH_CONFIG_OPERATION_TOGGLE_GLASS;
    return reach_config_service_commit(service, &operation);
}

reach_result reach_config_service_set_night_light(reach_config_service *service, int32_t enabled,
                                                  int32_t kelvin)
{
    REACH_ASSERT_UI_THREAD();
    if (kelvin < REACH_CONFIG_NIGHT_LIGHT_KELVIN_MIN ||
        kelvin > REACH_CONFIG_NIGHT_LIGHT_KELVIN_MAX)
    {
        return REACH_INVALID_ARGUMENT;
    }
    reach_config_operation operation = {};
    operation.type = REACH_CONFIG_OPERATION_SET_NIGHT_LIGHT;
    operation.night_light = enabled ? 1 : 0;
    operation.night_light_kelvin = kelvin;
    return reach_config_service_commit(service, &operation);
}

reach_result
reach_config_service_set_night_light_schedule(reach_config_service *service,
                                              const reach_config_night_light_schedule *schedule)
{
    REACH_ASSERT_UI_THREAD();
    if (schedule == nullptr || schedule->from_minute < 0 ||
        schedule->from_minute >= REACH_CONFIG_MINUTES_PER_DAY || schedule->to_minute < 0 ||
        schedule->to_minute >= REACH_CONFIG_MINUTES_PER_DAY)
    {
        return REACH_INVALID_ARGUMENT;
    }
    reach_config_operation operation = {};
    operation.type = REACH_CONFIG_OPERATION_SET_NIGHT_LIGHT_SCHEDULE;
    operation.night_light_schedule = *schedule;
    operation.night_light_schedule.enabled = schedule->enabled ? 1 : 0;
    return reach_config_service_commit(service, &operation);
}

reach_result reach_config_service_follow_night_light_schedule(reach_config_service *service,
                                                              int32_t enabled, int32_t next_change)
{
    REACH_ASSERT_UI_THREAD();
    reach_config_operation operation = {};
    operation.type = REACH_CONFIG_OPERATION_FOLLOW_NIGHT_LIGHT_SCHEDULE;
    operation.night_light = enabled ? 1 : 0;
    operation.night_light_next_change = next_change;
    return reach_config_service_commit(service, &operation);
}

reach_result reach_config_service_set_top_bar(reach_config_service *service,
                                              const reach_config_top_bar_settings *settings)
{
    REACH_ASSERT_UI_THREAD();
    if (settings == nullptr || settings->style < REACH_CONFIG_TOP_BAR_STYLE_SPLIT ||
        settings->style > REACH_CONFIG_TOP_BAR_STYLE_TRANSPARENT ||
        settings->mode < REACH_CONFIG_TOP_BAR_MODE_DYNAMIC ||
        settings->mode > REACH_CONFIG_TOP_BAR_MODE_STATIC || settings->overlay < 0 ||
        settings->overlay > 1)
    {
        return REACH_INVALID_ARGUMENT;
    }
    reach_config_operation operation = {};
    operation.type = REACH_CONFIG_OPERATION_SET_TOP_BAR;
    operation.top_bar = *settings;
    return reach_config_service_commit(service, &operation);
}

reach_result
reach_config_service_set_notifications(reach_config_service *service,
                                       const reach_config_notification_settings *settings)
{
    REACH_ASSERT_UI_THREAD();
    if (settings == nullptr || settings->sound < REACH_CONFIG_NOTIFICATION_SOUND_WINDOWS ||
        settings->sound > REACH_CONFIG_NOTIFICATION_SOUND_NONE)
    {
        return REACH_INVALID_ARGUMENT;
    }
    reach_config_operation operation = {};
    operation.type = REACH_CONFIG_OPERATION_SET_NOTIFICATIONS;
    operation.notifications = *settings;
    return reach_config_service_commit(service, &operation);
}

reach_result reach_config_service_set_do_not_disturb(reach_config_service *service, int32_t enabled)
{
    REACH_ASSERT_UI_THREAD();
    reach_config_operation operation = {};
    operation.type = REACH_CONFIG_OPERATION_SET_DO_NOT_DISTURB;
    operation.do_not_disturb = enabled ? 1 : 0;
    return reach_config_service_commit(service, &operation);
}

reach_result reach_config_service_reset_widget_positions(reach_config_service *service)
{
    REACH_ASSERT_UI_THREAD();
    reach_config_operation operation = {};
    operation.type = REACH_CONFIG_OPERATION_RESET_WIDGET_POSITIONS;
    return reach_config_service_commit(service, &operation);
}

reach_result reach_config_service_set_widget_placement(reach_config_service *service, size_t index,
                                                       reach_config_widget_placement placement)
{
    REACH_ASSERT_UI_THREAD();
    const auto *definition = reach_widget_definition_at(index);
    if (definition == nullptr ||
        !reach_widget_accepts_dimensions(definition, placement.width, placement.height))
    {
        return REACH_INVALID_ARGUMENT;
    }
    reach_config_operation operation = {};
    operation.type = REACH_CONFIG_OPERATION_SET_WIDGET_PLACEMENT;
    operation.target_index = index;
    operation.widget_placement = placement;
    return reach_config_service_commit(service, &operation);
}

reach_result reach_config_service_set_desktop_widget(reach_config_service *service, size_t index,
                                                     int32_t enabled)
{
    REACH_ASSERT_UI_THREAD();
    if (index >= REACH_MAX_DESKTOP_WIDGETS)
    {
        return REACH_INVALID_ARGUMENT;
    }
    reach_config_operation operation = {};
    operation.type = REACH_CONFIG_OPERATION_SET_DESKTOP_WIDGET;
    operation.target_index = index;
    operation.widget_enabled = enabled != 0;
    return reach_config_service_commit(service, &operation);
}

reach_result reach_config_service_set_widget_glass(reach_config_service *service, size_t index,
                                                   int32_t enabled)
{
    REACH_ASSERT_UI_THREAD();
    if (index >= REACH_MAX_DESKTOP_WIDGETS)
    {
        return REACH_INVALID_ARGUMENT;
    }
    reach_config_operation operation = {};
    operation.type = REACH_CONFIG_OPERATION_SET_WIDGET_GLASS;
    operation.target_index = index;
    operation.widget_enabled = enabled != 0;
    return reach_config_service_commit(service, &operation);
}

reach_result reach_config_service_set_widgets_free_size(reach_config_service *service,
                                                        int32_t free_size)
{
    REACH_ASSERT_UI_THREAD();
    reach_config_operation operation = {};
    operation.type = REACH_CONFIG_OPERATION_SET_WIDGETS_FREE_SIZE;
    operation.widgets_free_size = free_size != 0;
    return reach_config_service_commit(service, &operation);
}

reach_result reach_config_service_set_dock_size(reach_config_service *service, int32_t size)
{
    REACH_ASSERT_UI_THREAD();
    if (size < REACH_CONFIG_DOCK_SIZE_MIN || size > REACH_CONFIG_DOCK_SIZE_MAX)
    {
        return REACH_INVALID_ARGUMENT;
    }
    reach_config_operation operation = {};
    operation.type = REACH_CONFIG_OPERATION_SET_DOCK_SIZE;
    operation.dock_size = size;
    return reach_config_service_commit(service, &operation);
}

reach_result reach_config_service_set_dock_auto_hide(reach_config_service *service,
                                                     int32_t auto_hide)
{
    REACH_ASSERT_UI_THREAD();
    reach_config_operation operation = {};
    operation.type = REACH_CONFIG_OPERATION_SET_DOCK_AUTO_HIDE;
    operation.dock_auto_hide = auto_hide ? 1 : 0;
    return reach_config_service_commit(service, &operation);
}

reach_result reach_config_service_set_dock_recycle_bin(reach_config_service *service, int32_t shown)
{
    REACH_ASSERT_UI_THREAD();
    reach_config_operation operation = {};
    operation.type = REACH_CONFIG_OPERATION_SET_DOCK_RECYCLE_BIN;
    operation.dock_recycle_bin = shown ? 1 : 0;
    return reach_config_service_commit(service, &operation);
}

reach_result reach_config_service_set_desktop_icons(reach_config_service *service, int32_t shown)
{
    REACH_ASSERT_UI_THREAD();
    reach_config_operation operation = {};
    operation.type = REACH_CONFIG_OPERATION_SET_DESKTOP_ICONS;
    operation.desktop_icons = shown ? 1 : 0;
    return reach_config_service_commit(service, &operation);
}

reach_result reach_config_service_set_desktop_icon_size(reach_config_service *service, int32_t size)
{
    REACH_ASSERT_UI_THREAD();
    if (size != REACH_CONFIG_DESKTOP_ICON_SIZE_SMALL &&
        size != REACH_CONFIG_DESKTOP_ICON_SIZE_MEDIUM &&
        size != REACH_CONFIG_DESKTOP_ICON_SIZE_LARGE)
    {
        return REACH_INVALID_ARGUMENT;
    }
    reach_config_operation operation = {};
    operation.type = REACH_CONFIG_OPERATION_SET_DESKTOP_ICON_SIZE;
    operation.desktop_icon_size = size;
    return reach_config_service_commit(service, &operation);
}

reach_result reach_config_service_set_desktop_icons_side(reach_config_service *service,
                                                         reach_config_desktop_icons_side side)
{
    REACH_ASSERT_UI_THREAD();
    if (side != REACH_CONFIG_DESKTOP_ICONS_SIDE_RIGHT &&
        side != REACH_CONFIG_DESKTOP_ICONS_SIDE_LEFT)
    {
        return REACH_INVALID_ARGUMENT;
    }
    reach_config_operation operation = {};
    operation.type = REACH_CONFIG_OPERATION_SET_DESKTOP_ICONS_SIDE;
    operation.desktop_icons_side = side;
    return reach_config_service_commit(service, &operation);
}

reach_result reach_config_service_set_dock_position(reach_config_service *service,
                                                    reach_config_dock_position position)
{
    REACH_ASSERT_UI_THREAD();
    if (position < REACH_CONFIG_DOCK_POSITION_BOTTOM || position > REACH_CONFIG_DOCK_POSITION_RIGHT)
    {
        return REACH_INVALID_ARGUMENT;
    }
    reach_config_operation operation = {};
    operation.type = REACH_CONFIG_OPERATION_SET_DOCK_POSITION;
    operation.dock_position = position;
    return reach_config_service_commit(service, &operation);
}

reach_result reach_config_service_set_wallpapers(reach_config_service *service,
                                                 const uint16_t *wallpaper_path,
                                                 const uint16_t monitor_wallpaper_paths[][260],
                                                 const reach_wallpaper_look *wallpaper_look,
                                                 const reach_wallpaper_look *monitor_looks,
                                                 size_t monitor_count)
{
    REACH_ASSERT_UI_THREAD();
    if (wallpaper_path == nullptr || monitor_wallpaper_paths == nullptr ||
        wallpaper_look == nullptr || monitor_looks == nullptr ||
        monitor_count > REACH_MAX_WALLPAPER_MONITORS)
    {
        return REACH_INVALID_ARGUMENT;
    }
    reach_config_operation operation = {};
    operation.type = REACH_CONFIG_OPERATION_SET_WALLPAPERS;
    operation.monitor_count = monitor_count;
    operation.wallpaper_look = *wallpaper_look;
    (void)reach_copy_utf16(operation.path, 260, wallpaper_path);
    for (size_t index = 0; index < monitor_count; ++index)
    {
        operation.monitor_wallpaper_looks[index] = monitor_looks[index];
        (void)reach_copy_utf16(operation.monitor_wallpaper_paths[index], 260,
                               monitor_wallpaper_paths[index]);
    }
    return reach_config_service_commit(service, &operation);
}

reach_result reach_config_service_set_monitor_wallpaper(reach_config_service *service,
                                                        size_t monitor_index, const uint16_t *path)
{
    REACH_ASSERT_UI_THREAD();
    if (path == nullptr || monitor_index >= REACH_MAX_WALLPAPER_MONITORS)
    {
        return REACH_INVALID_ARGUMENT;
    }
    reach_config_operation operation = {};
    operation.type = REACH_CONFIG_OPERATION_SET_MONITOR_WALLPAPER;
    operation.target_index = monitor_index;
    (void)reach_copy_utf16(operation.path, 260, path);
    return reach_config_service_commit(service, &operation);
}

reach_result reach_config_service_save_layout(reach_config_service *service,
                                              const reach_saved_layout *layout)
{
    if (layout == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }
    reach_config_operation operation = {};
    operation.type = REACH_CONFIG_OPERATION_SAVE_LAYOUT;
    operation.layout = *layout;
    return reach_config_service_commit(service, &operation);
}

reach_result reach_config_service_remove_layout(reach_config_service *service, uint32_t id)
{
    reach_config_operation operation = {};
    operation.type = REACH_CONFIG_OPERATION_REMOVE_LAYOUT;
    operation.layout_id = id;
    return reach_config_service_commit(service, &operation);
}

reach_result reach_config_service_set_window_place(reach_config_service *service,
                                                   const reach_window_place *place)
{
    if (place == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }
    reach_config_operation operation = {};
    operation.type = REACH_CONFIG_OPERATION_SET_WINDOW_PLACE;
    operation.place = *place;
    return reach_config_service_commit(service, &operation);
}

reach_result reach_config_service_clear_window_place(reach_config_service *service,
                                                     const reach_saved_app *app)
{
    if (app == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }
    reach_config_operation operation = {};
    operation.type = REACH_CONFIG_OPERATION_CLEAR_WINDOW_PLACE;
    operation.place.app = *app;
    return reach_config_service_commit(service, &operation);
}

int32_t reach_config_service_dirty(const reach_config_service *service)
{
    if (service == nullptr)
    {
        return 0;
    }
    reach_config_service *mutable_service = const_cast<reach_config_service *>(service);
    std::lock_guard<std::mutex> lock(mutable_service->mutex);
    return mutable_service->dirty;
}
