#include "host_internal.h"
#include "reach/features/widgets.h"

#include "reach/features/battery.h"
#include "reach/features/clipboard.h"
#include "reach/features/context_menu.h"
#include "reach/features/dock.h"
#include "reach/features/launcher.h"
#include "reach/features/open_with.h"
#include "reach/features/quick_settings.h"
#include "reach/features/screenshot.h"
#include "reach/features/window_snap.h"
#include "reach/features/stage.h"
#include "reach/features/switcher.h"
#include "reach/features/system_hud.h"
#include "reach/features/top_bar.h"
#include "reach/features/workspace_slide.h"

static reach_result reach_feature_attach_launcher(void *capsule,
                                                  const reach_feature_dependencies *dependencies)
{
    reach_launcher *launcher = static_cast<reach_launcher *>(capsule);
    reach_launcher_attach_search(launcher,
                                 dependencies != nullptr ? dependencies->search : nullptr);
    reach_launcher_attach_layouts(launcher,
                                  dependencies != nullptr ? dependencies->window_layout : nullptr);
    reach_launcher_attach_icons(launcher, dependencies != nullptr ? dependencies->icons : nullptr);
    reach_launcher_set_terminal_icon_ref(
        launcher, dependencies != nullptr ? dependencies->terminal_icon_ref : nullptr);
    return REACH_OK;
}

static reach_result reach_feature_attach_dock(void *capsule,
                                              const reach_feature_dependencies *dependencies)
{
    auto *dock = static_cast<reach_dock *>(capsule);
    reach_dock_attach_services(dock, dependencies != nullptr ? dependencies->icons : nullptr,
                               dependencies != nullptr ? dependencies->windows : nullptr);

    reach_dock_size_writer writer = {};
    if (dependencies != nullptr && dependencies->config != nullptr)
    {
        writer = {dependencies->config, [](void *context, int32_t size_percent)
                  {
                      return reach_config_service_set_dock_size(
                          static_cast<reach_config_service *>(context), size_percent);
                  }};
    }
    reach_dock_bind_size_writer(dock, writer);
    reach_dock_attach_recycle_bin(dock,
                                  dependencies != nullptr ? dependencies->recycle_bin : nullptr);
    return REACH_OK;
}

static reach_result reach_feature_attach_top_bar(void *capsule,
                                                 const reach_feature_dependencies *dependencies)
{
    reach_top_bar *top_bar = static_cast<reach_top_bar *>(capsule);
    reach_top_bar_attach_services(top_bar,
                                  dependencies != nullptr ? dependencies->now_playing : nullptr,
                                  dependencies != nullptr ? dependencies->icons : nullptr,
                                  dependencies != nullptr ? dependencies->windows : nullptr,
                                  dependencies != nullptr ? dependencies->clock : nullptr,
                                  dependencies != nullptr ? dependencies->input_language : nullptr,
                                  dependencies != nullptr ? dependencies->tray : nullptr);
    reach_top_bar_attach_app_control(top_bar,
                                     dependencies != nullptr ? dependencies->app_control : nullptr);
    reach_top_bar_attach_status(top_bar,
                                dependencies != nullptr ? dependencies->system_status : nullptr);
    reach_top_bar_attach_wallpaper_tone(
        top_bar, dependencies != nullptr ? dependencies->wallpaper_tone : nullptr);
    return REACH_OK;
}

static reach_result reach_feature_attach_stage(void *capsule,
                                               const reach_feature_dependencies *dependencies)
{
    reach_stage_attach_services(static_cast<reach_stage *>(capsule),
                                dependencies != nullptr ? dependencies->windows : nullptr,
                                dependencies != nullptr ? dependencies->icons : nullptr,
                                dependencies != nullptr ? dependencies->app_control : nullptr);
    return REACH_OK;
}

static reach_result
reach_feature_attach_context_menu(void *capsule, const reach_feature_dependencies *dependencies)
{
    reach_context_menu_attach_services(static_cast<reach_context_menu *>(capsule),
                                       dependencies != nullptr ? dependencies->windows : nullptr,
                                       dependencies != nullptr ? dependencies->icons : nullptr);
    return REACH_OK;
}

static reach_result reach_feature_attach_switcher(void *capsule,
                                                  const reach_feature_dependencies *dependencies)
{
    reach_switcher_attach_services(static_cast<reach_switcher *>(capsule),
                                   dependencies != nullptr ? dependencies->icons : nullptr,
                                   dependencies != nullptr ? dependencies->windows : nullptr);
    return REACH_OK;
}

static reach_result
reach_feature_attach_quick_settings(void *capsule, const reach_feature_dependencies *dependencies)
{
    reach_quick_settings_attach_services(
        static_cast<reach_quick_settings *>(capsule),
        dependencies != nullptr ? dependencies->system_status : nullptr,
        dependencies != nullptr ? dependencies->wifi : nullptr,
        dependencies != nullptr ? dependencies->bluetooth : nullptr,
        dependencies != nullptr ? dependencies->profile : nullptr,
        dependencies != nullptr ? dependencies->night_light : nullptr,
        dependencies != nullptr ? dependencies->power_session : nullptr);
    return REACH_OK;
}

static reach_result reach_feature_attach_battery(void *capsule,
                                                 const reach_feature_dependencies *dependencies)
{
    reach_battery_attach_services(static_cast<reach_battery *>(capsule),
                                  dependencies != nullptr ? dependencies->system_status : nullptr);
    return REACH_OK;
}

static reach_result reach_feature_attach_widgets(void *capsule,
                                                 const reach_feature_dependencies *dependencies)
{
    auto *widgets = static_cast<reach_widgets *>(capsule);
    reach_widgets_attach_services(widgets,
                                  dependencies != nullptr ? dependencies->system_stats : nullptr,
                                  dependencies != nullptr ? dependencies->now_playing : nullptr,
                                  dependencies != nullptr ? dependencies->clock : nullptr,
                                  dependencies != nullptr ? dependencies->icons : nullptr);

    reach_widget_placement_writer writer = {};
    if (dependencies != nullptr && dependencies->config != nullptr)
    {
        writer = {
            dependencies->config, [](void *context, const reach_widget_placement_intent *intent)
            {
                return reach_config_service_set_widget_placement(
                    static_cast<reach_config_service *>(context), intent->index, intent->placement);
            }};
    }
    reach_widgets_bind_placement_writer(widgets, writer);
    return REACH_OK;
}

static reach_result reach_feature_attach_system_hud(void *capsule,
                                                    const reach_feature_dependencies *dependencies)
{
    reach_system_hud_attach_now_playing(static_cast<reach_system_hud *>(capsule),
                                        dependencies != nullptr ? dependencies->now_playing
                                                                : nullptr);
    return REACH_OK;
}

static reach_result reach_feature_attach_clipboard(void *capsule,
                                                   const reach_feature_dependencies *dependencies)
{
    if (dependencies != nullptr &&
        (dependencies->clipboard == nullptr || dependencies->clipboard->provider == nullptr))
    {
        return REACH_INVALID_ARGUMENT;
    }
    reach_clipboard_feature_attach_port(
        static_cast<reach_clipboard_feature *>(capsule),
        dependencies != nullptr ? dependencies->clipboard : nullptr,
        dependencies != nullptr ? dependencies->request_update : nullptr,
        dependencies != nullptr ? dependencies->request_update_user : nullptr);
    return REACH_OK;
}

static reach_result reach_feature_attach_open_with(void *capsule,
                                                   const reach_feature_dependencies *dependencies)
{
    reach_open_with_attach(static_cast<reach_open_with *>(capsule),
                           dependencies != nullptr ? dependencies->file_open : nullptr,
                           dependencies != nullptr ? dependencies->icons : nullptr);
    return REACH_OK;
}

static reach_result reach_feature_attach_screenshot(void *capsule,
                                                    const reach_feature_dependencies *dependencies)
{
    reach_screenshot_attach_ports(static_cast<reach_screenshot *>(capsule),
                                  dependencies != nullptr ? dependencies->screen_capture : nullptr,
                                  dependencies != nullptr ? dependencies->clipboard : nullptr);
    return REACH_OK;
}

template <reach_result (*Attach)(void *, const reach_feature_dependencies *)>
static void reach_feature_detach(void *capsule)
{
    (void)Attach(capsule, nullptr);
}

static reach_result reach_feature_start_clipboard(void *capsule)
{
    return reach_clipboard_feature_start(static_cast<reach_clipboard_feature *>(capsule));
}

static void reach_feature_stop_clipboard(void *capsule)
{
    reach_clipboard_feature_stop(static_cast<reach_clipboard_feature *>(capsule));
}

static reach_result reach_feature_start_context_menu(void *capsule)
{
    reach_context_menu_force_close(static_cast<reach_context_menu *>(capsule));
    return REACH_OK;
}

static reach_result reach_feature_start_quick_settings(void *capsule)
{
    reach_quick_settings_force_close(static_cast<reach_quick_settings *>(capsule));
    return REACH_OK;
}

static reach_result reach_feature_start_launcher(void *capsule)
{
    return reach_launcher_start(static_cast<reach_launcher *>(capsule));
}

static void reach_feature_stop_launcher(void *capsule)
{
    reach_launcher_cancel_search(static_cast<reach_launcher *>(capsule));
}

static void reach_feature_stop_tray(void *capsule)
{
    reach_top_bar_set_tray_popup_open(static_cast<reach_top_bar *>(capsule), 0);
}

static void reach_feature_stop_switcher(void *capsule)
{
    reach_switcher_force_close(static_cast<reach_switcher *>(capsule));
}

static void reach_feature_stop_stage(void *capsule)
{
    reach_stage_force_close(static_cast<reach_stage *>(capsule));
}

static void reach_feature_stop_context_menu(void *capsule)
{
    reach_context_menu_force_close(static_cast<reach_context_menu *>(capsule));
}

static void reach_feature_stop_quick_settings(void *capsule)
{
    reach_quick_settings_force_close(static_cast<reach_quick_settings *>(capsule));
}

static void reach_feature_stop_battery(void *capsule)
{
    reach_battery_force_close(static_cast<reach_battery *>(capsule));
}

static void reach_feature_stop_system_hud(void *capsule)
{
    reach_system_hud_force_close(static_cast<reach_system_hud *>(capsule));
}

static int32_t reach_feature_control_stage_open(void *capsule, int32_t open,
                                                reach_feature_tick_result *out)
{
    int32_t changed = reach_stage_set_open(static_cast<reach_stage *>(capsule), open);
    if (out != nullptr)
    {
        out->redraw = 1;
        out->request_update = 1;
    }
    return changed;
}

static void reach_feature_notify_stage(void *capsule,
                                       const reach_feature_notification *notification,
                                       reach_feature_tick_result *out)
{
    reach_stage *stage = static_cast<reach_stage *>(capsule);
    if (stage == nullptr || notification == nullptr || out == nullptr)
    {
        return;
    }
    if (notification->kind == REACH_FEATURE_NOTIFICATION_DISPLAY_CHANGED)
    {
        reach_stage_set_display(stage, &notification->display);
    }
    else if (notification->kind == REACH_FEATURE_NOTIFICATION_CONFIG_CHANGED &&
             notification->config != nullptr && notification->config->stage_animation_ms > 0)
    {
        reach_stage_set_animation_seconds(stage, (float)notification->config->stage_animation_ms /
                                                     1000.0f);
    }
    else if (notification->kind == REACH_FEATURE_NOTIFICATION_WINDOWS_CHANGED &&
             reach_stage_sync_windows(stage))
    {
        out->redraw = 1;
        out->request_update = 1;
    }
}

static int32_t reach_feature_control_context_menu_open(void *capsule, int32_t open,
                                                       reach_feature_tick_result *out)
{
    int32_t changed = reach_context_menu_set_open(static_cast<reach_context_menu *>(capsule), open);
    if (changed && out != nullptr)
    {
        out->redraw = 1;
        out->relayout = 1;
        out->request_update = 1;
    }
    return changed;
}

static void reach_feature_notify_dock(void *capsule, const reach_feature_notification *notification,
                                      reach_feature_tick_result *out)
{
    reach_dock *dock = static_cast<reach_dock *>(capsule);
    if (dock == nullptr || notification == nullptr || out == nullptr)
    {
        return;
    }
    if (notification->kind == REACH_FEATURE_NOTIFICATION_WINDOWS_CHANGED)
    {
        if (notification->windows.items_changed)
        {
            reach_dock_mark_items_changed(dock);
        }
        if (notification->windows.icon_identity_changed)
        {
            out->redraw = 1;
        }
    }
    else if (notification->kind == REACH_FEATURE_NOTIFICATION_MEDIA_ACTION)
    {
        out->redraw = 1;
    }
    else if (notification->kind == REACH_FEATURE_NOTIFICATION_PINNED_APPS_CHANGED)
    {
        reach_dock_apply_pinned_apps(dock, notification->pinned_apps,
                                     notification->pinned_app_count);
    }
    else if (notification->kind == REACH_FEATURE_NOTIFICATION_ICONS_RETAIN)
    {
        reach_dock_touch_icons(dock, notification->icon_size_px);
    }
    else if (notification->kind == REACH_FEATURE_NOTIFICATION_CONFIG_CHANGED &&
             notification->config != nullptr)
    {
        reach_dock_apply_config(dock, notification->config->dock_height,
                                notification->config->dock_size);
        reach_dock_set_auto_hide(dock, notification->config->dock_auto_hide);
        reach_dock_set_recycle_bin_shown(dock, notification->config->dock_recycle_bin);
        out->relayout = 1;
        out->redraw = 1;
    }
    else if (notification->kind == REACH_FEATURE_NOTIFICATION_POPUPS_CLOSED &&
             reach_dock_clear_context_feedback(dock))
    {
        out->redraw = 1;
    }
}

static void reach_feature_notify_top_bar(void *capsule,
                                         const reach_feature_notification *notification,
                                         reach_feature_tick_result *out)
{
    if (capsule == nullptr || notification == nullptr || out == nullptr)
    {
        return;
    }

    if (notification->kind == REACH_FEATURE_NOTIFICATION_ICONS_RETAIN)
    {
        reach_top_bar_touch_icons(static_cast<reach_top_bar *>(capsule), notification->icon_size_px,
                                  notification->dpi_scale);
        return;
    }
    if (notification->kind == REACH_FEATURE_NOTIFICATION_SYSTEM_STATS_CHANGED)
    {
        int32_t layout_changed = 0;
        if (reach_top_bar_apply_stats(static_cast<reach_top_bar *>(capsule),
                                      &notification->system_stats, &notification->text_measure,
                                      notification->dpi_scale, &layout_changed))
        {
            out->redraw = 1;
            out->relayout = layout_changed;
        }
        return;
    }
    if (notification->kind == REACH_FEATURE_NOTIFICATION_WINDOWS_CHANGED)
    {
        int32_t relayout = 0;
        int32_t synced =
            reach_top_bar_sync_windows(static_cast<reach_top_bar *>(capsule), &relayout);
        if (synced || notification->windows.icon_identity_changed)
        {
            out->redraw = 1;
            out->relayout = relayout;
            out->request_update = 1;
        }
        return;
    }

    if (notification->kind != REACH_FEATURE_NOTIFICATION_CONFIG_CHANGED ||
        notification->config == nullptr)
    {
        return;
    }

    reach_top_bar *top_bar = static_cast<reach_top_bar *>(capsule);
    int32_t config_changed = reach_top_bar_apply_config(
        top_bar, notification->config->top_bar_style, notification->config->top_bar_mode);
    int32_t overlay_changed =
        reach_top_bar_set_overlay(top_bar, notification->config->top_bar_overlay);
    if (config_changed || overlay_changed)
    {
        out->redraw = 1;
        out->relayout = 1;
        out->request_update = 1;
    }
    if (reach_top_bar_apply_transparent_text(top_bar,
                                             notification->config->top_bar_transparent_text))
    {
        out->redraw = 1;
        out->request_update = 1;
    }
    (void)reach_top_bar_apply_now_playing_target(top_bar,
                                                 notification->config->top_bar_now_playing_target);
}

static int32_t reach_feature_control_launcher_open(void *capsule, int32_t open,
                                                   reach_feature_tick_result *out)
{
    int32_t changed = reach_launcher_set_open(static_cast<reach_launcher *>(capsule), open);
    if (changed && out != nullptr)
    {
        out->redraw = 1;
        out->relayout = 1;
        out->request_update = 1;
    }
    return changed;
}

static void reach_feature_control_launcher_hidden(void *capsule, reach_feature_tick_result *out)
{
    reach_launcher_surface_hidden(static_cast<reach_launcher *>(capsule));
    if (out != nullptr)
    {
        out->redraw = 1;
        out->relayout = 1;
    }
}

static int32_t reach_feature_control_switcher_open(void *capsule, int32_t open,
                                                   reach_feature_tick_result *out)
{
    int32_t changed = reach_switcher_set_open(static_cast<reach_switcher *>(capsule), open);
    if (changed && out != nullptr)
    {
        out->redraw = 1;
        out->request_update = 1;
    }
    return changed;
}

static void reach_feature_notify_context_menu(void *capsule,
                                              const reach_feature_notification *notification,
                                              reach_feature_tick_result *out)
{
    if (notification != nullptr &&
        notification->kind == REACH_FEATURE_NOTIFICATION_WINDOWS_CHANGED &&
        notification->windows.changed)
    {
        reach_context_menu_notify_windows_changed(static_cast<reach_context_menu *>(capsule), out);
    }
    else if (notification != nullptr &&
             notification->kind == REACH_FEATURE_NOTIFICATION_ICONS_RETAIN)
    {
        reach_context_menu_touch_icons(static_cast<reach_context_menu *>(capsule),
                                       notification->icon_size_px);
    }
}

static void reach_feature_notify_switcher(void *capsule,
                                          const reach_feature_notification *notification,
                                          reach_feature_tick_result *out)
{
    if (notification == nullptr || notification->kind != REACH_FEATURE_NOTIFICATION_WINDOWS_CHANGED)
    {
        return;
    }
    if (notification->windows.changed)
    {
        reach_switcher_notify_windows_changed(static_cast<reach_switcher *>(capsule), out);
    }
    if (notification->windows.icon_identity_changed && out != nullptr)
    {
        out->redraw = 1;
    }
}

static int32_t reach_feature_control_clipboard_open(void *capsule, int32_t open,
                                                    reach_feature_tick_result *out)
{
    int32_t changed =
        reach_clipboard_set_open(static_cast<reach_clipboard_feature *>(capsule), open);
    if (changed && out != nullptr)
    {
        out->redraw = 1;
        out->relayout = 1;
        out->request_update = 1;
    }
    return changed;
}

static int32_t reach_feature_control_open_with_open(void *capsule, int32_t open,
                                                    reach_feature_tick_result *out)
{
    int32_t changed = reach_open_with_set_open(static_cast<reach_open_with *>(capsule), open);
    if (changed && out != nullptr)
    {
        out->redraw = 1;
        out->relayout = 1;
        out->request_update = 1;
    }
    return changed;
}

static int32_t reach_feature_control_screenshot_open(void *capsule, int32_t open,
                                                     reach_feature_tick_result *out)
{
    int32_t changed = reach_screenshot_set_open(static_cast<reach_screenshot *>(capsule), open);
    if (changed && out != nullptr)
    {
        out->redraw = 1;
        out->relayout = 1;
        out->request_update = 1;
    }
    return changed;
}

static void reach_feature_notify_screenshot(void *capsule,
                                            const reach_feature_notification *notification,
                                            reach_feature_tick_result *out)
{
    (void)out;
    if (notification != nullptr && notification->kind == REACH_FEATURE_NOTIFICATION_DISPLAY_CHANGED)
    {
        reach_screenshot_set_display(static_cast<reach_screenshot *>(capsule),
                                     &notification->display);
    }
}

static int32_t reach_feature_control_tray_open(void *capsule, int32_t open,
                                               reach_feature_tick_result *out)
{
    int32_t changed =
        reach_top_bar_set_tray_popup_open(static_cast<reach_top_bar *>(capsule), open);
    if (changed && out != nullptr)
    {
        out->redraw = 1;
        out->relayout = 1;
        out->request_update = 1;
    }
    return changed;
}

static int32_t reach_feature_control_quick_settings_open(void *capsule, int32_t open,
                                                         reach_feature_tick_result *out)
{
    int32_t changed =
        reach_quick_settings_set_open(static_cast<reach_quick_settings *>(capsule), open);
    if (changed && out != nullptr)
    {
        out->redraw = 1;
        out->relayout = 1;
        out->request_update = 1;
    }
    return changed;
}

static int32_t reach_feature_control_battery_open(void *capsule, int32_t open,
                                                  reach_feature_tick_result *out)
{
    int32_t changed = reach_battery_set_open(static_cast<reach_battery *>(capsule), open);
    if (changed && out != nullptr)
    {
        out->redraw = 1;
        out->relayout = 1;
        out->request_update = 1;
    }
    return changed;
}

static void reach_feature_notify_quick_settings(void *capsule,
                                                const reach_feature_notification *notification,
                                                reach_feature_tick_result *out)
{
    reach_quick_settings *quick_settings = static_cast<reach_quick_settings *>(capsule);
    if (quick_settings == nullptr || notification == nullptr || out == nullptr)
    {
        return;
    }
    if (notification->kind == REACH_FEATURE_NOTIFICATION_CONFIG_CHANGED &&
        notification->config != nullptr)
    {
        if (reach_quick_settings_apply_config(quick_settings, notification->config->light_theme,
                                              notification->config->night_light))
        {
            out->redraw = 1;
        }
        return;
    }
    if (!reach_quick_settings_is_open(quick_settings))
    {
        return;
    }
    if (notification->kind == REACH_FEATURE_NOTIFICATION_MAIN_VOLUME)
    {
        reach_quick_settings_apply_main_volume(quick_settings, notification->volume.level,
                                               notification->volume.muted);
        out->redraw = 1;
        out->request_update = 1;
    }
    else if (notification->kind == REACH_FEATURE_NOTIFICATION_BRIGHTNESS)
    {
        const reach_quick_settings_model *model =
            &reach_quick_settings_state_ptr(quick_settings)->model;
        reach_quick_settings_system_apply_result applied = {};
        reach_quick_settings_apply_system_states(quick_settings, &model->network, &model->bluetooth,
                                                 &notification->brightness, 0, 0, &applied);
        out->redraw = 1;
        out->relayout = applied.relayout;
        out->request_update = 1;
    }
}

static void reach_feature_notify_system_hud(void *capsule,
                                            const reach_feature_notification *notification,
                                            reach_feature_tick_result *out)
{
    reach_system_hud *hud = static_cast<reach_system_hud *>(capsule);
    if (hud == nullptr || notification == nullptr || out == nullptr)
    {
        return;
    }
    if (notification->kind == REACH_FEATURE_NOTIFICATION_MEDIA_ACTION)
    {
        reach_system_hud_show_media(hud, notification->media_action);
    }
    else if (notification->kind == REACH_FEATURE_NOTIFICATION_MAIN_VOLUME)
    {
        reach_system_hud_show_volume(hud, &notification->volume);
    }
    else if (notification->kind == REACH_FEATURE_NOTIFICATION_BRIGHTNESS)
    {
        reach_system_hud_show_brightness(hud, &notification->brightness);
    }
    else if (notification->kind == REACH_FEATURE_NOTIFICATION_NOW_PLAYING_CHANGED)
    {
        reach_system_hud_refresh_media(hud);
    }
    else if (notification->kind == REACH_FEATURE_NOTIFICATION_APP_LAUNCH_FAILED)
    {
        if (notification->app_unpinned)
        {
            reach_system_hud_show_app_removed(hud, notification->app_name);
        }
        else
        {
            reach_system_hud_show_app_launch_failed(hud, notification->app_name);
        }
    }
    else
    {
        return;
    }
    out->redraw = 1;
    out->relayout = 1;
    out->request_update = 1;
}

static size_t reach_feature_quick_settings_take_retired(void *capsule,
                                                        reach_feature_render_resource *out,
                                                        size_t cap)
{
    if (out == nullptr)
    {
        return 0;
    }
    uint64_t ids[REACH_AUDIO_VOLUME_MAX_SESSIONS + REACH_AUDIO_VOLUME_MAX_OUTPUT_DEVICES] = {};
    size_t count = reach_quick_settings_take_retired_render_icons(
        static_cast<reach_quick_settings *>(capsule), ids,
        cap < REACH_AUDIO_VOLUME_MAX_SESSIONS + REACH_AUDIO_VOLUME_MAX_OUTPUT_DEVICES
            ? cap
            : REACH_AUDIO_VOLUME_MAX_SESSIONS + REACH_AUDIO_VOLUME_MAX_OUTPUT_DEVICES);
    for (size_t index = 0; index < count; ++index)
    {
        out[index].render_icon_id = ids[index];
    }
    return count;
}

static size_t reach_feature_quick_settings_active_count(const void *capsule)
{
    const reach_quick_settings_state *state = reach_quick_settings_state_ptr(
        const_cast<reach_quick_settings *>(static_cast<const reach_quick_settings *>(capsule)));
    return state != nullptr ? state->model.sessions.count + state->model.output_devices.count : 0;
}

static int32_t reach_feature_quick_settings_active_at(const void *capsule, size_t index,
                                                      reach_feature_render_resource *out)
{
    const reach_quick_settings_state *state = reach_quick_settings_state_ptr(
        const_cast<reach_quick_settings *>(static_cast<const reach_quick_settings *>(capsule)));
    if (state == nullptr || out == nullptr)
    {
        return 0;
    }
    if (index < state->model.sessions.count)
    {
        out->render_icon_id = state->model.sessions.sessions[index].icon_id;
        return 1;
    }
    index -= state->model.sessions.count;
    if (index < state->model.output_devices.count)
    {
        out->render_icon_id = state->model.output_devices.devices[index].icon_id;
        return 1;
    }
    return 0;
}

static size_t reach_feature_tray_take_retired(void *capsule, reach_feature_render_resource *out,
                                              size_t cap)
{
    reach_top_bar *top_bar = static_cast<reach_top_bar *>(capsule);
    size_t count = 0;
    while (count < cap && reach_top_bar_take_retired_tray_icon(top_bar, &out[count].render_icon_id))
    {
        out[count].source_id = out[count].render_icon_id;
        out[count].release_source = 1;
        ++count;
    }
    return count;
}

static size_t reach_feature_tray_active_count(const void *capsule)
{
    return reach_top_bar_tray_item_count(static_cast<const reach_top_bar *>(capsule));
}

static int32_t reach_feature_tray_active_at(const void *capsule, size_t index,
                                            reach_feature_render_resource *out)
{
    if (out == nullptr ||
        index >= reach_top_bar_tray_item_count(static_cast<const reach_top_bar *>(capsule)))
    {
        return 0;
    }
    out->render_icon_id =
        reach_top_bar_tray_item_icon_id(static_cast<const reach_top_bar *>(capsule), index);
    return 1;
}

static void reach_feature_tray_release_source(void *capsule,
                                              const reach_feature_render_resource *resource)
{
    if (resource != nullptr && resource->release_source)
    {
        reach_top_bar_release_retired_tray_icon(static_cast<reach_top_bar *>(capsule),
                                                resource->source_id);
    }
}

static size_t reach_feature_clipboard_take_retired(void *capsule,
                                                   reach_feature_render_resource *out, size_t cap)
{
    if (out == nullptr)
    {
        return 0;
    }
    reach_clipboard_retired_resource resources[REACH_CLIPBOARD_MAX_ITEMS * 2] = {};
    size_t count = reach_clipboard_feature_take_retired_resources(
        static_cast<reach_clipboard_feature *>(capsule), resources,
        cap < REACH_CLIPBOARD_MAX_ITEMS * 2 ? cap : REACH_CLIPBOARD_MAX_ITEMS * 2);
    for (size_t index = 0; index < count; ++index)
    {
        out[index] = {resources[index].thumbnail_id, resources[index].item_id, 1};
    }
    return count;
}

static size_t reach_feature_clipboard_active_count(const void *capsule)
{
    return reach_clipboard_item_count(const_cast<reach_clipboard_feature *>(
        static_cast<const reach_clipboard_feature *>(capsule)));
}

static int32_t reach_feature_clipboard_active_at(const void *capsule, size_t index,
                                                 reach_feature_render_resource *out)
{
    const reach_clipboard_item *item =
        reach_clipboard_item_at(const_cast<reach_clipboard_feature *>(
                                    static_cast<const reach_clipboard_feature *>(capsule)),
                                index);
    if (item == nullptr || out == nullptr)
    {
        return 0;
    }
    *out = {item->thumbnail_id, item->id, 1};
    return 1;
}

static void reach_feature_clipboard_release_source(void *capsule,
                                                   const reach_feature_render_resource *resource)
{
    if (resource != nullptr && resource->release_source)
    {
        reach_clipboard_retired_resource retired = {resource->source_id, resource->render_icon_id};
        reach_clipboard_feature_release_resource(static_cast<reach_clipboard_feature *>(capsule),
                                                 &retired);
    }
}

static void reach_feature_clipboard_clear_active(void *capsule)
{
    reach_clipboard_reset_items(static_cast<reach_clipboard_feature *>(capsule));
}

static size_t reach_feature_screenshot_take_retired(void *capsule,
                                                    reach_feature_render_resource *out, size_t cap)
{
    if (out == nullptr)
    {
        return 0;
    }
    uint64_t ids[REACH_DISPLAY_MAX_MONITORS * 2] = {};
    size_t count = reach_screenshot_take_retired_images(
        static_cast<reach_screenshot *>(capsule), ids,
        cap < REACH_DISPLAY_MAX_MONITORS * 2 ? cap : REACH_DISPLAY_MAX_MONITORS * 2);
    for (size_t index = 0; index < count; ++index)
    {
        out[index] = {ids[index], ids[index], 1};
    }
    return count;
}

static size_t reach_feature_screenshot_active_count(const void *capsule)
{
    return reach_screenshot_image_count(static_cast<const reach_screenshot *>(capsule));
}

static int32_t reach_feature_screenshot_active_at(const void *capsule, size_t index,
                                                  reach_feature_render_resource *out)
{
    uint64_t image_id =
        reach_screenshot_image_at(static_cast<const reach_screenshot *>(capsule), index);
    if (out == nullptr || image_id == 0)
    {
        return 0;
    }
    *out = {image_id, image_id, 1};
    return 1;
}

static void reach_feature_screenshot_release_source(void *capsule,
                                                    const reach_feature_render_resource *resource)
{
    if (resource != nullptr && resource->release_source)
    {
        reach_screenshot_release_image(static_cast<reach_screenshot *>(capsule),
                                       resource->source_id);
    }
}

static void reach_feature_screenshot_clear_active(void *capsule)
{
    reach_screenshot_forget_images(static_cast<reach_screenshot *>(capsule));
}

static const reach_feature_render_resource_ops reach_screenshot_resource_ops = {
    reach_feature_screenshot_take_retired, reach_feature_screenshot_active_count,
    reach_feature_screenshot_active_at, reach_feature_screenshot_release_source,
    reach_feature_screenshot_clear_active};

static const reach_feature_render_resource_ops reach_quick_settings_resource_ops = {
    reach_feature_quick_settings_take_retired, reach_feature_quick_settings_active_count,
    reach_feature_quick_settings_active_at, nullptr, nullptr};

static const reach_feature_render_resource_ops reach_tray_resource_ops = {
    reach_feature_tray_take_retired, reach_feature_tray_active_count, reach_feature_tray_active_at,
    reach_feature_tray_release_source, nullptr};

static const reach_feature_render_resource_ops reach_clipboard_resource_ops = {
    reach_feature_clipboard_take_retired, reach_feature_clipboard_active_count,
    reach_feature_clipboard_active_at, reach_feature_clipboard_release_source,
    reach_feature_clipboard_clear_active};

static void reach_feature_notify_widgets(void *capsule,
                                         const reach_feature_notification *notification,
                                         reach_feature_tick_result *out)
{
    if (capsule == nullptr || notification == nullptr || out == nullptr)
    {
        return;
    }
    auto *widgets = static_cast<reach_widgets *>(capsule);
    switch (notification->kind)
    {
    case REACH_FEATURE_NOTIFICATION_ICONS_RETAIN:
        reach_widgets_touch_icons(widgets, notification->dpi_scale);
        break;
    case REACH_FEATURE_NOTIFICATION_SYSTEM_STATS_CHANGED:
        out->redraw = reach_widgets_set_stats(widgets, &notification->system_stats);
        break;
    case REACH_FEATURE_NOTIFICATION_NOW_PLAYING_CHANGED:
        out->redraw = reach_widgets_refresh_media(widgets);
        break;
    case REACH_FEATURE_NOTIFICATION_CONFIG_CHANGED:
        if (notification->config != nullptr)
        {
            int32_t changed =
                reach_widgets_set_enabled(widgets, notification->config->desktop_widgets) |
                reach_widgets_set_glass(widgets, notification->config->glass_widgets) |
                reach_widgets_set_free_size(widgets, notification->config->widgets_free_size) |
                reach_widgets_set_top_bar_style(widgets, notification->config->top_bar_style);
            for (size_t index = 0; index < REACH_MAX_DESKTOP_WIDGETS; ++index)
            {
                changed |= reach_widgets_set_placement(
                    widgets, index, notification->config->widget_placements[index]);
            }
            out->relayout = changed;
            out->redraw = changed;
        }
        break;
    default:
        break;
    }
}

static const reach_feature_control_ops reach_widgets_control_ops = {
    nullptr, nullptr, reach_feature_notify_widgets, nullptr, nullptr};

static reach_feature_workspace_cover
reach_feature_cover_stage_workspace(void *capsule, const reach_feature_workspace_change *change,
                                    reach_feature_tick_result *out)
{
    if (!reach_stage_cover_workspace_change(static_cast<reach_stage *>(capsule), change->direction,
                                            change->edge))
    {
        return REACH_FEATURE_WORKSPACE_UNCOVERED;
    }
    out->redraw = 1;
    out->request_update = 1;
    return REACH_FEATURE_WORKSPACE_COVERED;
}

static const reach_feature_control_ops reach_stage_control_ops = {
    reach_feature_control_stage_open,   nullptr, reach_feature_notify_stage, nullptr, nullptr,
    reach_feature_cover_stage_workspace};

static reach_result
reach_feature_attach_workspace_slide(void *capsule, const reach_feature_dependencies *dependencies)
{
    reach_workspace_slide_attach_services(static_cast<reach_workspace_slide *>(capsule),
                                          dependencies != nullptr ? dependencies->windows : nullptr,
                                          dependencies != nullptr ? dependencies->icons : nullptr);
    return REACH_OK;
}

static void reach_feature_stop_workspace_slide(void *capsule)
{
    reach_workspace_slide_force_close(static_cast<reach_workspace_slide *>(capsule));
}

static void reach_feature_notify_workspace_slide(void *capsule,
                                                 const reach_feature_notification *notification,
                                                 reach_feature_tick_result *out)
{
    (void)out;
    reach_workspace_slide *slide = static_cast<reach_workspace_slide *>(capsule);
    if (slide == nullptr || notification == nullptr)
    {
        return;
    }
    if (notification->kind == REACH_FEATURE_NOTIFICATION_DISPLAY_CHANGED)
    {
        reach_workspace_slide_set_display(slide, &notification->display);
    }
    else if (notification->kind == REACH_FEATURE_NOTIFICATION_CONFIG_CHANGED &&
             notification->config != nullptr && notification->config->stage_animation_ms > 0)
    {
        reach_workspace_slide_set_animation_seconds(
            slide, (float)notification->config->stage_animation_ms / 1000.0f);
    }
}

static void reach_feature_workspace_slide_hidden(void *capsule, reach_feature_tick_result *out)
{
    if (reach_workspace_slide_surface_hidden(static_cast<reach_workspace_slide *>(capsule)))
    {
        out->workspace_change_ready = 1;
    }
}

static reach_feature_workspace_cover
reach_feature_cover_workspace_slide(void *capsule, const reach_feature_workspace_change *change,
                                    reach_feature_tick_result *out)
{
    reach_workspace_slide *slide = static_cast<reach_workspace_slide *>(capsule);
    reach_workspace_slide_set_desktop_layers(slide, change->desktop_layers,
                                             change->desktop_layer_count);
    reach_workspace_slide_cover cover =
        change->edge ? reach_workspace_slide_cover_edge(slide, change->direction)
                     : reach_workspace_slide_cover_switch(slide, change->target, change->direction);
    if (cover == REACH_WORKSPACE_SLIDE_DECLINED)
    {
        return REACH_FEATURE_WORKSPACE_UNCOVERED;
    }
    out->redraw = 1;
    out->request_update = 1;
    return cover == REACH_WORKSPACE_SLIDE_PENDING ? REACH_FEATURE_WORKSPACE_COVER_PENDING
                                                  : REACH_FEATURE_WORKSPACE_COVERED;
}

static const reach_feature_control_ops reach_workspace_slide_control_ops = {
    nullptr, reach_feature_workspace_slide_hidden, reach_feature_notify_workspace_slide, nullptr,
    nullptr, reach_feature_cover_workspace_slide};

static reach_result reach_feature_attach_window_snap(void *capsule,
                                                     const reach_feature_dependencies *dependencies)
{
    reach_window_snap_attach_services(static_cast<reach_window_snap *>(capsule),
                                      dependencies != nullptr ? dependencies->window_layout
                                                              : nullptr,
                                      dependencies != nullptr ? dependencies->windows : nullptr,
                                      dependencies != nullptr ? dependencies->app_control : nullptr,
                                      dependencies != nullptr ? dependencies->icons : nullptr);
    return REACH_OK;
}

static void reach_feature_stop_window_snap(void *capsule)
{
    reach_window_snap_force_close(static_cast<reach_window_snap *>(capsule));
}

static void reach_feature_notify_window_snap(void *capsule,
                                             const reach_feature_notification *notification,
                                             reach_feature_tick_result *out)
{
    reach_window_snap *snap = static_cast<reach_window_snap *>(capsule);
    if (notification->kind == REACH_FEATURE_NOTIFICATION_WINDOW_MANIPULATION)
    {
        reach_window_snap_note_manipulation(snap, &notification->manipulation, out);
    }
    else if (notification->kind == REACH_FEATURE_NOTIFICATION_WINDOW_LAYOUT_CHANGED)
    {
        reach_window_snap_note_layout_changed(snap, out);
    }
    else if (notification->kind == REACH_FEATURE_NOTIFICATION_MENU_COMMAND)
    {
        (void)reach_window_snap_menu_command(snap, notification->menu_command);
    }
}

static void reach_feature_notify_window_snap_fill(void *capsule,
                                                  const reach_feature_notification *notification,
                                                  reach_feature_tick_result *out)
{
    if (notification->kind == REACH_FEATURE_NOTIFICATION_WINDOW_MANIPULATION ||
        notification->kind == REACH_FEATURE_NOTIFICATION_WINDOW_LAYOUT_CHANGED)
    {
        reach_window_snap_fill_sync(static_cast<reach_window_snap *>(capsule), out);
    }
}

static int32_t reach_feature_control_window_snap_fill_open(void *capsule, int32_t open,
                                                           reach_feature_tick_result *out)
{
    return reach_window_snap_fill_set_open(static_cast<reach_window_snap *>(capsule), open, out);
}

static const reach_feature_control_ops reach_window_snap_control_ops = {
    nullptr, nullptr, reach_feature_notify_window_snap, nullptr, nullptr};
static const reach_feature_control_ops reach_window_snap_fill_control_ops = {
    reach_feature_control_window_snap_fill_open, nullptr, reach_feature_notify_window_snap_fill,
    nullptr, nullptr};
static const reach_feature_control_ops reach_context_menu_control_ops = {
    reach_feature_control_context_menu_open, nullptr, reach_feature_notify_context_menu, nullptr,
    nullptr};
static const reach_feature_control_ops reach_dock_control_ops = {
    nullptr, nullptr, reach_feature_notify_dock, nullptr, nullptr};
static const reach_feature_control_ops reach_top_bar_control_ops = {
    nullptr, nullptr, reach_feature_notify_top_bar, nullptr, &reach_tray_resource_ops};
static const reach_feature_control_ops reach_launcher_control_ops = {
    reach_feature_control_launcher_open, reach_feature_control_launcher_hidden, nullptr, nullptr,
    nullptr};
static const reach_feature_control_ops reach_switcher_control_ops = {
    reach_feature_control_switcher_open, nullptr, reach_feature_notify_switcher, nullptr, nullptr};
static const reach_feature_control_ops reach_clipboard_control_ops = {
    reach_feature_control_clipboard_open, nullptr, nullptr, nullptr, &reach_clipboard_resource_ops};
static const reach_feature_control_ops reach_tray_control_ops = {
    reach_feature_control_tray_open, nullptr, nullptr, nullptr, nullptr};
static const reach_feature_control_ops reach_quick_settings_control_ops = {
    reach_feature_control_quick_settings_open, nullptr, reach_feature_notify_quick_settings,
    nullptr, &reach_quick_settings_resource_ops};
static const reach_feature_control_ops reach_battery_control_ops = {
    reach_feature_control_battery_open, nullptr, nullptr, nullptr, nullptr};
static const reach_feature_control_ops reach_open_with_control_ops = {
    reach_feature_control_open_with_open, nullptr, nullptr, nullptr, nullptr};
static const reach_feature_control_ops reach_screenshot_control_ops = {
    reach_feature_control_screenshot_open, nullptr, reach_feature_notify_screenshot, nullptr,
    &reach_screenshot_resource_ops};
static const reach_feature_control_ops reach_system_hud_control_ops = {
    nullptr, nullptr, reach_feature_notify_system_hud, nullptr, nullptr};

enum reach_host_surface_layer : int32_t
{
    REACH_HOST_LAYER_SYSTEM_HUD = 220,
    REACH_HOST_LAYER_SCREENSHOT = 210,
    REACH_HOST_LAYER_SWITCHER = 200,
    REACH_HOST_LAYER_OPEN_WITH = 195,
    REACH_HOST_LAYER_CLIPBOARD = 190,
    REACH_HOST_LAYER_TRAY_POPUP = 180,
    REACH_HOST_LAYER_BATTERY = 175,
    REACH_HOST_LAYER_QUICK_SETTINGS = 170,
    REACH_HOST_LAYER_CONTEXT_MENU = 165,
    REACH_HOST_LAYER_WINDOW_PREVIEW = 160,
    REACH_HOST_LAYER_STAGE_EDGE_REVEAL = 150,
    REACH_HOST_LAYER_TOP_BAR_EDGE_REVEAL = 140,
    REACH_HOST_LAYER_TOP_BAR = 130,
    REACH_HOST_LAYER_DOCK_EDGE_REVEAL = 120,
    REACH_HOST_LAYER_DOCK = 110,
    REACH_HOST_LAYER_LAUNCHER = 100,
    REACH_HOST_LAYER_WINDOW_SNAP_PICKER = 90,
    REACH_HOST_LAYER_WINDOW_SNAP_LANDING = 60,
    REACH_HOST_LAYER_WINDOW_SNAP_FILL = 58,
    REACH_HOST_LAYER_WORKSPACE_SLIDE = 55,
    REACH_HOST_LAYER_STAGE = 50,
    REACH_HOST_LAYER_WIDGETS = 10,
    REACH_HOST_LAYER_WINDOW_SNAP_EDGES = 6,
    REACH_HOST_LAYER_WINDOW_SNAP_GLASS = 5,
};

enum reach_host_layout_priority : int32_t
{
    REACH_HOST_LAYOUT_PRIORITY_LAUNCHER = 10,
    REACH_HOST_LAYOUT_PRIORITY_OPEN_WITH = 15,
    REACH_HOST_LAYOUT_PRIORITY_CLIPBOARD = 20,
    REACH_HOST_LAYOUT_PRIORITY_DOCK = 30,
    REACH_HOST_LAYOUT_PRIORITY_TOP_BAR = 35,
    REACH_HOST_LAYOUT_PRIORITY_WIDGETS = 36,
    REACH_HOST_LAYOUT_PRIORITY_TRAY_POPUP = 40,
    REACH_HOST_LAYOUT_PRIORITY_QUICK_SETTINGS = 50,
    REACH_HOST_LAYOUT_PRIORITY_BATTERY = 55,
    REACH_HOST_LAYOUT_PRIORITY_SWITCHER = 60,
    REACH_HOST_LAYOUT_PRIORITY_STAGE = 65,
    REACH_HOST_LAYOUT_PRIORITY_WORKSPACE_SLIDE = 66,
    REACH_HOST_LAYOUT_PRIORITY_WINDOW_SNAP_GLASS = 67,
    REACH_HOST_LAYOUT_PRIORITY_WINDOW_SNAP_LANDING = 68,
    REACH_HOST_LAYOUT_PRIORITY_WINDOW_SNAP_PICKER = 69,
    REACH_HOST_LAYOUT_PRIORITY_CONTEXT_MENU = 70,
    REACH_HOST_LAYOUT_PRIORITY_WINDOW_PREVIEW = 72,
    REACH_HOST_LAYOUT_PRIORITY_WINDOW_SNAP_EDGES = 74,
    REACH_HOST_LAYOUT_PRIORITY_WINDOW_SNAP_FILL = 75,
    REACH_HOST_LAYOUT_PRIORITY_SYSTEM_HUD = 80,
    REACH_HOST_LAYOUT_PRIORITY_SCREENSHOT = 85,
};

static reach_result reach_dock_surface_render(void *capsule,
                                              const reach_feature_surface_context *ctx,
                                              reach_render_command_buffer *out_commands)
{
    reach_dock_surface_render_context render = {};
    render.theme = ctx->theme;
    render.bounds = ctx->visible_bounds;
    render.icon_size_px = ctx->icon_size_px;
    render.dpi_scale = ctx->dpi_scale;
    return reach_dock_append_surface_render_commands(static_cast<reach_dock *>(capsule), &render,
                                                     out_commands);
}

static int32_t reach_dock_surface_arrange(void *capsule, const reach_feature_surface_context *ctx)
{
    reach_dock_arrange_context arrange = {};
    arrange.theme = ctx->theme;
    arrange.monitor_bounds = ctx->monitor_bounds;
    arrange.dpi_scale = ctx->dpi_scale;
    return reach_dock_arrange(static_cast<reach_dock *>(capsule), &arrange);
}

static const reach_feature_surface_ops reach_dock_surface_ops = {
    reach_dock_surface_arrange,
    reach_dock_surface_render,
};

static int32_t reach_dock_resolve_anchor(const void *capsule, uint32_t slot, size_t index,
                                         uint64_t identity, reach_feature_anchor *out)
{
    if (slot != REACH_DOCK_CONTROL_ITEM || out == nullptr)
    {
        return 0;
    }
    const reach_dock *dock = static_cast<const reach_dock *>(capsule);
    if (identity != 0)
    {
        if (identity > UINT32_MAX)
            return 0;
        index = reach_dock_index_for_key(dock, (uint32_t)identity);
    }
    reach_rect_f32 button = {};
    float bar_edge_y = 0.0f;
    if (!reach_dock_item_anchor(dock, index, &button, &bar_edge_y))
    {
        return 0;
    }
    out->button = button;
    out->bar_edge_y = bar_edge_y;
    out->direction = REACH_POPUP_DROP_UP;
    return 1;
}

static int32_t reach_top_bar_surface_arrange(void *capsule,
                                             const reach_feature_surface_context *ctx)
{
    reach_top_bar *top_bar = static_cast<reach_top_bar *>(capsule);
    reach_rect_f32 before = reach_top_bar_state_ptr(top_bar)->layout.bounds;
    reach_top_bar_build_context build = {};
    build.theme = ctx->theme;
    build.monitor_bounds = ctx->monitor_bounds;
    build.dpi_scale = ctx->dpi_scale;
    build.text_measure = ctx->text_measure;
    reach_top_bar_build_layout(top_bar, &build);
    return !reach_rect_equal(before, reach_top_bar_state_ptr(top_bar)->layout.bounds);
}

static reach_result reach_top_bar_surface_render(void *capsule,
                                                 const reach_feature_surface_context *ctx,
                                                 reach_render_command_buffer *out_commands)
{
    reach_top_bar_render_context render = {};
    render.retained_supported = ctx->retained_supported;
    render.theme = ctx->theme;
    render.dpi_scale = ctx->dpi_scale;
    render.icon_size_px = ctx->icon_size_px;
    return reach_top_bar_append_render_commands(static_cast<reach_top_bar *>(capsule), &render,
                                                out_commands);
}

static const reach_feature_surface_ops reach_top_bar_surface_ops = {
    reach_top_bar_surface_arrange,
    reach_top_bar_surface_render,
};

static int32_t reach_launcher_surface_arrange(void *capsule,
                                              const reach_feature_surface_context *ctx)
{
    reach_launcher_arrange_context arrange = {};
    arrange.theme = ctx->theme;
    arrange.monitor_bounds = ctx->monitor_bounds;
    arrange.dpi_scale = ctx->dpi_scale;
    arrange.text_measure = ctx->text_measure;
    return reach_launcher_arrange(static_cast<reach_launcher *>(capsule), &arrange);
}

static reach_result reach_launcher_surface_render(void *capsule,
                                                  const reach_feature_surface_context *ctx,
                                                  reach_render_command_buffer *out_commands)
{
    return reach_launcher_append_surface_render_commands(
        static_cast<reach_launcher *>(capsule), ctx->theme, ctx->dpi_scale, ctx->retained_supported,
        &ctx->text_measure, out_commands);
}

static const reach_feature_surface_ops reach_launcher_surface_ops = {
    reach_launcher_surface_arrange,
    reach_launcher_surface_render,
};

static int32_t reach_context_menu_surface_arrange(void *capsule,
                                                  const reach_feature_surface_context *ctx)
{
    if (!ctx->anchor_valid)
    {
        return 0;
    }
    reach_context_menu *menu = static_cast<reach_context_menu *>(capsule);
    reach_context_menu_open_context arrange = {};
    arrange.theme = ctx->theme;
    arrange.monitor = ctx->monitor_bounds;
    arrange.dpi_scale = ctx->dpi_scale;
    arrange.anchor_button = ctx->anchor_button;
    arrange.bar_edge_y = ctx->anchor_bar_edge_y;
    arrange.drop_direction = ctx->anchor_direction;
    arrange.anchored = 1;
    arrange.text_measure = ctx->text_measure;
    return reach_context_menu_reanchor(menu, &arrange);
}

static reach_result reach_context_menu_surface_render(void *capsule,
                                                      const reach_feature_surface_context *ctx,
                                                      reach_render_command_buffer *out_commands)
{
    reach_context_menu_render_context render = {};
    render.theme = ctx->theme;
    render.icon_size_px = ctx->icon_size_px;
    render.dpi_scale = ctx->dpi_scale;
    render.text_measure = ctx->text_measure;
    return reach_context_menu_append_render_commands(static_cast<reach_context_menu *>(capsule),
                                                     &render, out_commands);
}

static int32_t reach_context_menu_pointer_observation(const void *capsule, reach_rect_union *out)
{
    return reach_context_menu_window_list_hold_shape(
        static_cast<const reach_context_menu *>(capsule), out);
}

static const reach_feature_surface_ops reach_context_menu_surface_ops = {
    reach_context_menu_surface_arrange,
    reach_context_menu_surface_render,
    nullptr,
    reach_context_menu_monitor,
};

static const reach_feature_surface_ops reach_window_preview_surface_ops = {
    reach_context_menu_surface_arrange,
    reach_context_menu_surface_render,
    reach_context_menu_pointer_observation,
};

static reach_result reach_stage_surface_render(void *capsule,
                                               const reach_feature_surface_context *ctx,
                                               reach_render_command_buffer *out_commands)
{
    reach_stage_render_context render = {};
    render.theme = ctx->theme;
    render.bounds = ctx->visible_bounds;
    render.dpi_scale = ctx->dpi_scale;
    render.preferred_front_window = ctx->preferred_front_source;
    render.text_measure = ctx->text_measure;
    return reach_stage_append_render_commands(static_cast<reach_stage *>(capsule), &render,
                                              out_commands);
}

static int32_t reach_stage_surface_arrange(void *capsule, const reach_feature_surface_context *ctx)
{
    reach_stage *stage = static_cast<reach_stage *>(capsule);
    return reach_stage_set_available_bounds(stage, ctx->available_bounds);
}

static const reach_feature_surface_ops reach_stage_surface_ops = {
    reach_stage_surface_arrange,
    reach_stage_surface_render,
};

static int32_t reach_system_hud_surface_arrange(void *capsule,
                                                const reach_feature_surface_context *ctx)
{
    reach_system_hud_arrange_context arrange = {};
    arrange.theme = ctx->theme;
    arrange.monitor_bounds = ctx->monitor_bounds;
    arrange.dock_shown_bounds = ctx->anchor_bounds;
    arrange.dpi_scale = ctx->dpi_scale;
    arrange.text_measure = ctx->text_measure;
    return reach_system_hud_arrange(static_cast<reach_system_hud *>(capsule), &arrange);
}

static reach_result reach_system_hud_surface_render(void *capsule,
                                                    const reach_feature_surface_context *ctx,
                                                    reach_render_command_buffer *out_commands)
{
    reach_system_hud_render_context render = {};
    render.theme = ctx->theme;
    render.dpi_scale = ctx->dpi_scale;
    return reach_system_hud_append_render_commands(static_cast<const reach_system_hud *>(capsule),
                                                   &render, out_commands);
}

static const reach_feature_surface_ops reach_system_hud_surface_ops = {
    reach_system_hud_surface_arrange,
    reach_system_hud_surface_render,
};

static reach_result reach_workspace_slide_surface_render(void *capsule,
                                                         const reach_feature_surface_context *ctx,
                                                         reach_render_command_buffer *out_commands)
{
    return reach_workspace_slide_append_render_commands(
        static_cast<reach_workspace_slide *>(capsule), ctx->visible_bounds, out_commands);
}

static int32_t reach_workspace_slide_surface_arrange(void *capsule,
                                                     const reach_feature_surface_context *ctx)
{
    (void)capsule;
    (void)ctx;
    return 0;
}

static const reach_feature_surface_ops reach_workspace_slide_surface_ops = {
    reach_workspace_slide_surface_arrange,
    reach_workspace_slide_surface_render,
};

static reach_window_snap_render_context
reach_window_snap_context(const reach_feature_surface_context *ctx)
{
    reach_window_snap_render_context render = {};
    render.theme = ctx->theme;
    render.dpi_scale = ctx->dpi_scale;
    render.icon_size_px = ctx->icon_size_px;
    return render;
}

static int32_t reach_window_snap_picker_surface_arrange(void *capsule,
                                                        const reach_feature_surface_context *ctx)
{
    return reach_window_snap_picker_arrange(static_cast<reach_window_snap *>(capsule), ctx->theme,
                                            ctx->dpi_scale);
}

static int32_t reach_window_snap_fill_surface_arrange(void *capsule,
                                                      const reach_feature_surface_context *ctx)
{
    return reach_window_snap_fill_arrange(static_cast<reach_window_snap *>(capsule), ctx->theme,
                                          ctx->dpi_scale);
}

static int32_t reach_window_snap_surface_arrange(void *capsule,
                                                 const reach_feature_surface_context *ctx)
{
    (void)capsule;
    (void)ctx;
    return 0;
}

template <reach_result (*Append)(reach_window_snap *, const reach_window_snap_render_context *,
                                 reach_render_command_buffer *)>
static reach_result reach_window_snap_surface_render(void *capsule,
                                                     const reach_feature_surface_context *ctx,
                                                     reach_render_command_buffer *out_commands)
{
    const reach_window_snap_render_context render = reach_window_snap_context(ctx);
    return Append(static_cast<reach_window_snap *>(capsule), &render, out_commands);
}

static const reach_feature_surface_ops reach_window_snap_picker_surface_ops = {
    reach_window_snap_picker_surface_arrange,
    reach_window_snap_surface_render<reach_window_snap_picker_append_render_commands>, nullptr,
    reach_window_snap_picker_monitor};

static const reach_feature_surface_ops reach_window_snap_glass_surface_ops = {
    reach_window_snap_surface_arrange,
    reach_window_snap_surface_render<reach_window_snap_glass_append_render_commands>};

static const reach_feature_surface_ops reach_window_snap_edges_surface_ops = {
    reach_window_snap_surface_arrange,
    reach_window_snap_surface_render<reach_window_snap_edges_append_render_commands>};

static const reach_feature_surface_ops reach_window_snap_fill_surface_ops = {
    reach_window_snap_fill_surface_arrange,
    reach_window_snap_surface_render<reach_window_snap_fill_append_render_commands>, nullptr,
    reach_window_snap_fill_monitor};

static const reach_feature_surface_ops reach_window_snap_landing_surface_ops = {
    reach_window_snap_surface_arrange,
    reach_window_snap_surface_render<reach_window_snap_landing_append_render_commands>};

static int32_t reach_switcher_surface_arrange(void *capsule,
                                              const reach_feature_surface_context *ctx)
{
    reach_switcher_arrange_context arrange = {};
    arrange.theme = ctx->theme;
    arrange.monitor_bounds = ctx->monitor_bounds;
    arrange.dpi_scale = ctx->dpi_scale;
    arrange.transition_visible = ctx->transition_visible;
    arrange.bounds_valid = ctx->bounds_valid;
    return reach_switcher_arrange(static_cast<reach_switcher *>(capsule), &arrange);
}

static reach_result reach_switcher_surface_render(void *capsule,
                                                  const reach_feature_surface_context *ctx,
                                                  reach_render_command_buffer *out_commands)
{
    reach_switcher_render_context render = {};
    render.theme = ctx->theme;
    render.icon_size_px = ctx->icon_size_px;
    render.text_measure = ctx->text_measure;
    return reach_switcher_append_render_commands(static_cast<reach_switcher *>(capsule), &render,
                                                 out_commands);
}

static const reach_feature_surface_ops reach_switcher_surface_ops = {
    reach_switcher_surface_arrange,
    reach_switcher_surface_render,
};

static int32_t reach_clipboard_surface_arrange(void *capsule,
                                               const reach_feature_surface_context *ctx)
{
    return reach_clipboard_feature_relayout(static_cast<reach_clipboard_feature *>(capsule),
                                            ctx->theme, ctx->monitor_bounds, ctx->anchor_bounds,
                                            ctx->dpi_scale);
}

static reach_result reach_clipboard_surface_render(void *capsule,
                                                   const reach_feature_surface_context *ctx,
                                                   reach_render_command_buffer *out_commands)
{
    return reach_clipboard_append_render_commands(static_cast<reach_clipboard_feature *>(capsule),
                                                  ctx->theme, ctx->dpi_scale, out_commands);
}

static int32_t reach_open_with_surface_arrange(void *capsule,
                                               const reach_feature_surface_context *ctx)
{
    return reach_open_with_arrange(static_cast<reach_open_with *>(capsule), ctx->theme,
                                   ctx->monitor_bounds, ctx->dpi_scale);
}

static reach_result reach_open_with_surface_render(void *capsule,
                                                   const reach_feature_surface_context *ctx,
                                                   reach_render_command_buffer *out_commands)
{
    return reach_open_with_append_render_commands(static_cast<reach_open_with *>(capsule),
                                                  ctx->theme, ctx->dpi_scale, out_commands);
}

static const reach_feature_surface_ops reach_open_with_surface_ops = {
    reach_open_with_surface_arrange,
    reach_open_with_surface_render,
};

static int32_t reach_screenshot_surface_arrange(void *capsule,
                                                const reach_feature_surface_context *ctx)
{
    return reach_screenshot_arrange(static_cast<reach_screenshot *>(capsule), ctx->monitor_bounds);
}

static reach_result reach_screenshot_surface_render(void *capsule,
                                                    const reach_feature_surface_context *ctx,
                                                    reach_render_command_buffer *out_commands)
{
    return reach_screenshot_append_render_commands(static_cast<const reach_screenshot *>(capsule),
                                                   ctx->theme, ctx->dpi_scale, out_commands);
}

static const reach_feature_surface_ops reach_screenshot_surface_ops = {
    reach_screenshot_surface_arrange,
    reach_screenshot_surface_render,
};

static const reach_feature_surface_ops reach_clipboard_surface_ops = {
    reach_clipboard_surface_arrange,
    reach_clipboard_surface_render,
};

static int32_t reach_top_bar_resolve_anchor(const void *capsule, uint32_t slot, size_t index,
                                            uint64_t identity, reach_feature_anchor *out)
{
    (void)index;
    const reach_top_bar *top_bar = static_cast<const reach_top_bar *>(capsule);
    const reach_top_bar_state *state = reach_top_bar_state_ptr(top_bar);
    if (state == nullptr || out == nullptr || identity != 0)
    {
        return 0;
    }

    reach_rect_f32 button = {};
    if (slot == REACH_TOP_BAR_CONTROL_TRAY)
    {
        button = state->layout.tray_overflow_button;
    }
    else if (slot == REACH_TOP_BAR_CONTROL_QUICK_SETTINGS)
    {
        button = state->layout.quick_settings_button;
    }
    else if (slot == REACH_TOP_BAR_CONTROL_BATTERY)
    {
        button = state->layout.battery_button;
    }
    else if (slot == REACH_TOP_BAR_CONTROL_POWER)
    {
        button = state->layout.power_button;
    }
    else
    {
        return 0;
    }

    out->button = reach_top_bar_rect_to_screen(&state->layout, button);
    out->bar_edge_y = state->layout.bounds.y + state->layout.bounds.height;
    out->bar_height = state->layout.bounds.height;
    out->direction = REACH_POPUP_DROP_DOWN;
    return 1;
}

static int32_t reach_quick_settings_surface_arrange(void *capsule,
                                                    const reach_feature_surface_context *ctx)
{
    if (!ctx->anchor_valid)
    {
        return 0;
    }
    reach_quick_settings *quick_settings = static_cast<reach_quick_settings *>(capsule);
    reach_rect_f32 before = reach_quick_settings_state_ptr(quick_settings)->bounds;
    reach_quick_settings_layout_context layout = {};
    layout.theme = ctx->theme;
    layout.dpi_scale = ctx->dpi_scale;
    layout.anchor_button = ctx->anchor_button;
    layout.monitor = ctx->monitor_bounds;
    layout.bar_edge_y = ctx->anchor_bar_edge_y;
    layout.drop_direction = ctx->anchor_direction;
    reach_quick_settings_refresh_layout(quick_settings, &layout);
    return !reach_rect_equal(before, reach_quick_settings_state_ptr(quick_settings)->bounds);
}

static reach_result reach_quick_settings_surface_render(void *capsule,
                                                        const reach_feature_surface_context *ctx,
                                                        reach_render_command_buffer *out_commands)
{
    return reach_quick_settings_append_render_commands(static_cast<reach_quick_settings *>(capsule),
                                                       ctx->theme, ctx->dpi_scale,
                                                       &ctx->text_measure, out_commands);
}

static const reach_feature_surface_ops reach_quick_settings_surface_ops = {
    reach_quick_settings_surface_arrange,
    reach_quick_settings_surface_render,
};

static int32_t reach_battery_surface_arrange(void *capsule,
                                             const reach_feature_surface_context *ctx)
{
    if (!ctx->anchor_valid)
    {
        return 0;
    }
    reach_battery *battery = static_cast<reach_battery *>(capsule);
    reach_rect_f32 before = reach_battery_state_ptr(battery)->bounds;
    reach_battery_open_context layout = {};
    layout.theme = ctx->theme;
    layout.monitor = ctx->monitor_bounds;
    layout.anchor_button = ctx->anchor_button;
    layout.bar_edge_y = ctx->anchor_bar_edge_y;
    layout.dpi_scale = ctx->dpi_scale;
    layout.drop_direction = ctx->anchor_direction;
    reach_battery_relayout(battery, &layout);
    return !reach_rect_equal(before, reach_battery_state_ptr(battery)->bounds);
}

static reach_result reach_battery_surface_render(void *capsule,
                                                 const reach_feature_surface_context *ctx,
                                                 reach_render_command_buffer *out_commands)
{
    reach_battery_render_context render = {};
    render.theme = ctx->theme;
    render.dpi_scale = ctx->dpi_scale;
    return reach_battery_append_render_commands(static_cast<const reach_battery *>(capsule),
                                                &render, out_commands);
}

static const reach_feature_surface_ops reach_battery_surface_ops = {
    reach_battery_surface_arrange,
    reach_battery_surface_render,
};

static int32_t reach_tray_surface_arrange(void *capsule, const reach_feature_surface_context *ctx)
{
    if (!ctx->anchor_valid)
    {
        return 0;
    }
    reach_top_bar *top_bar = static_cast<reach_top_bar *>(capsule);
    reach_feature_surface_geometry before = {};
    reach_top_bar_tray_capsule_ops()->surface_geometry(top_bar, &before);
    reach_popup_anchor anchor = {};
    anchor.button = ctx->anchor_button;
    anchor.monitor = ctx->monitor_bounds;
    anchor.bar_edge_y = ctx->anchor_bar_edge_y;
    anchor.bar_height = ctx->anchor_bar_height;
    anchor.direction = ctx->anchor_direction;
    reach_rect_f32 bounds = {};
    reach_top_bar_layout_tray_popup(top_bar, ctx->theme, &anchor, ctx->dpi_scale, &bounds);
    return !reach_rect_equal(before.visible_bounds, bounds);
}

static reach_result reach_tray_surface_render(void *capsule,
                                              const reach_feature_surface_context *ctx,
                                              reach_render_command_buffer *out_commands)
{
    reach_top_bar_tray_render_context render = {};
    render.theme = ctx->theme;
    render.bounds = ctx->visible_bounds;
    render.dpi_scale = ctx->dpi_scale;
    return reach_top_bar_append_tray_render_commands(static_cast<reach_top_bar *>(capsule), &render,
                                                     out_commands);
}

static const reach_feature_surface_ops reach_tray_surface_ops = {
    reach_tray_surface_arrange,
    reach_tray_surface_render,
};

template <typename Feature, reach_result (*Create)(Feature **)>
static reach_result reach_feature_create(void **out_capsule)
{
    if (out_capsule == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }
    Feature *capsule = nullptr;
    reach_result result = Create(&capsule);
    *out_capsule = capsule;
    return result;
}

template <typename Feature, void (*Destroy)(Feature *)>
static void reach_feature_destroy(void *capsule)
{
    Destroy(static_cast<Feature *>(capsule));
}

static int32_t reach_widgets_desktop_surface_arrange(void *capsule,
                                                     const reach_feature_surface_context *ctx)
{
    return reach_widgets_arrange_desktop(static_cast<reach_widgets *>(capsule), ctx->monitor_bounds,
                                         ctx->available_bounds, ctx->theme, ctx->dpi_scale);
}

static reach_result reach_widgets_desktop_surface_render(void *capsule,
                                                         const reach_feature_surface_context *ctx,
                                                         reach_render_command_buffer *out_commands)
{
    return reach_widgets_render_desktop(static_cast<reach_widgets *>(capsule), ctx->theme,
                                        ctx->dpi_scale, &ctx->text_measure, out_commands);
}

static const reach_feature_surface_ops reach_widgets_desktop_surface_ops = {
    reach_widgets_desktop_surface_arrange, reach_widgets_desktop_surface_render};

static reach_surface_id reach_find_registered_surface(const reach_feature_definition *definitions,
                                                      size_t count, const reach_surface_key *key)
{
    if (key != nullptr)
    {
        for (size_t index = 0; index < count; ++index)
        {
            if (definitions[index].key == key)
            {
                return static_cast<reach_surface_id>(index);
            }
        }
    }
    return REACH_SURFACE_ID_INVALID;
}

reach_surface_id reach_host_find_surface(const reach_host *host, const reach_surface_key &key)
{
    return host == nullptr ? REACH_SURFACE_ID_INVALID
                           : reach_find_registered_surface(host->feature_definitions,
                                                           host->surface_count, &key);
}

static bool reach_compile_surface_order(const reach_feature_runtime *runtimes, size_t count,
                                        bool layout, reach_surface_id *order)
{
    bool placed[REACH_HOST_SURFACE_CAPACITY] = {};
    for (size_t position = 0; position < count; ++position)
    {
        reach_surface_id next = REACH_SURFACE_ID_INVALID;
        for (reach_surface_id id = 0; id < count; ++id)
        {
            const auto &runtime = runtimes[id];
            const reach_surface_id dependency =
                layout ? runtime.links->layout_anchor : runtime.links->capsule_owner;
            if (placed[id] || (dependency != REACH_SURFACE_ID_INVALID && !placed[dependency]))
            {
                continue;
            }
            if (next == REACH_SURFACE_ID_INVALID ||
                (layout &&
                 runtime.definition->layout.priority < runtimes[next].definition->layout.priority))
            {
                next = id;
            }
        }
        if (next == REACH_SURFACE_ID_INVALID)
        {
            return false;
        }
        order[position] = next;
        placed[next] = true;
    }
    return true;
}

static bool reach_feature_event_is_shared(reach_ui_event_type event)
{
    return event == REACH_UI_EVENT_ESCAPE;
}

static bool reach_feature_definition_owns_event(const reach_feature_definition &entry,
                                                reach_ui_event_type event)
{
    const auto has = [&](const reach_ui_event_type *events, size_t count)
    {
        for (size_t index = 0; index < count; ++index)
        {
            if (events[index] == event)
            {
                return true;
            }
        }
        return false;
    };
    return has(entry.toggle_events, entry.toggle_event_count) ||
           has(entry.open_events, entry.open_event_count) ||
           has(entry.close_events, entry.close_event_count) ||
           has(entry.routed_events, entry.routed_event_count);
}

static bool reach_feature_event_conflicts(const reach_feature_definition &left,
                                          const reach_feature_definition &right)
{
    const auto check_list = [&](const reach_ui_event_type *events, size_t count)
    {
        for (size_t index = 0; index < count; ++index)
        {
            if (!reach_feature_event_is_shared(events[index]) &&
                reach_feature_definition_owns_event(right, events[index]))
            {
                return true;
            }
        }
        return false;
    };
    return check_list(left.toggle_events, left.toggle_event_count) ||
           check_list(left.open_events, left.open_event_count) ||
           check_list(left.close_events, left.close_event_count) ||
           check_list(left.routed_events, left.routed_event_count);
}

static bool reach_feature_registry_contracts_valid(const reach_feature_definition *definitions,
                                                   size_t count)
{
    for (size_t index = 0; index < count; ++index)
    {
        const auto &entry = definitions[index];
        if (entry.surface.plane != REACH_SURFACE_PLANE_DESKTOP &&
            entry.surface.plane != REACH_SURFACE_PLANE_APPS &&
            entry.surface.plane != REACH_SURFACE_PLANE_SHELL)
        {
            return false;
        }
        if (entry.surface.edge_reveal.enabled && entry.surface.plane == REACH_SURFACE_PLANE_SHELL &&
            entry.surface.edge_reveal.layer == entry.surface.layer)
        {
            return false;
        }
        for (size_t other_index = 0; other_index < index; ++other_index)
        {
            const auto &other = definitions[other_index];
            if (entry.surface.plane == other.surface.plane &&
                entry.surface.layer == other.surface.layer)
            {
                return false;
            }
            if (entry.layout.priority == other.layout.priority)
            {
                return false;
            }
            if (entry.surface.edge_reveal.enabled)
            {
                if (other.surface.plane == REACH_SURFACE_PLANE_SHELL &&
                    other.surface.layer == entry.surface.edge_reveal.layer)
                {
                    return false;
                }
                if (other.surface.edge_reveal.enabled &&
                    other.surface.edge_reveal.layer == entry.surface.edge_reveal.layer)
                {
                    return false;
                }
            }
            if (other.surface.edge_reveal.enabled &&
                entry.surface.plane == REACH_SURFACE_PLANE_SHELL &&
                entry.surface.layer == other.surface.edge_reveal.layer)
            {
                return false;
            }
            if (reach_feature_event_conflicts(entry, other))
            {
                return false;
            }
        }
    }
    return true;
}

reach_result reach_host_set_feature_registry(reach_host *host,
                                             const reach_feature_definition *definitions,
                                             size_t count)
{
    if (host == nullptr || definitions == nullptr || count > REACH_HOST_SURFACE_CAPACITY)
    {
        return REACH_INVALID_ARGUMENT;
    }
    host->surface_count = 0;

    for (reach_surface_id id = 0; id < count; ++id)
    {
        const auto &entry = definitions[id];
        const bool owns_capsule = entry.capsule_owner == nullptr;
        const auto &lifecycle = entry.lifecycle;
        if (entry.key == nullptr ||
            reach_find_registered_surface(host->feature_definitions, id, entry.key) !=
                REACH_SURFACE_ID_INVALID ||
            entry.capsule_ops == nullptr || entry.capsule_ops->surface_geometry == nullptr ||
            entry.surface_ops == nullptr || entry.surface_ops->arrange == nullptr ||
            entry.surface_ops->append_render_commands == nullptr ||
            (owns_capsule &&
             (entry.factory.create == nullptr || entry.factory.destroy == nullptr)) ||
            (!owns_capsule &&
             (entry.factory.create != nullptr || entry.factory.destroy != nullptr)) ||
            ((lifecycle.attach == nullptr) != (lifecycle.detach == nullptr)) ||
            (lifecycle.start != nullptr && lifecycle.stop == nullptr) ||
            (entry.toggle_event_count != 0 && entry.toggle_events == nullptr) ||
            (entry.open_event_count != 0 && entry.open_events == nullptr) ||
            (entry.close_event_count != 0 && entry.close_events == nullptr) ||
            (entry.routed_event_count != 0 && entry.routed_events == nullptr) ||
            (entry.window_event_count != 0 && entry.window_events == nullptr))
        {
            return REACH_INVALID_ARGUMENT;
        }
        host->feature_definitions[id] = entry;
        host->feature_definitions[id].id = id;
    }
    for (reach_surface_id id = 0; id < count; ++id)
    {
        const auto &entry = host->feature_definitions[id];
        auto &links = host->feature_links[id];
        auto &runtime = host->feature_runtimes[id];
        runtime = {};
        runtime.surface = &host->surfaces[id];
        reach_surface_runtime_init(runtime.surface);
        runtime.definition = &entry;
        runtime.links = &links;
        const auto resolve = [&](const reach_surface_key *key, reach_surface_id *target)
        {
            *target = reach_find_registered_surface(host->feature_definitions, count, key);
            return key == nullptr || (*target < count && *target != id);
        };
        if (!resolve(entry.capsule_owner, &links.capsule_owner) ||
            !resolve(entry.layout.anchor, &links.layout_anchor) ||
            !resolve(entry.surface.dismiss_guard_surface, &links.dismiss_guard_surface) ||
            !resolve(entry.surface.opening_origin, &links.opening_origin) ||
            (links.capsule_owner < count &&
             host->feature_definitions[links.capsule_owner].capsule_owner != nullptr))
        {
            return REACH_INVALID_ARGUMENT;
        }
    }
    if (!reach_feature_registry_contracts_valid(host->feature_definitions, count) ||
        !reach_compile_surface_order(host->feature_runtimes, count, false,
                                     host->feature_lifecycle_order) ||
        !reach_compile_surface_order(host->feature_runtimes, count, true,
                                     host->feature_layout_order))
    {
        return REACH_INVALID_ARGUMENT;
    }
    host->surface_count = count;
    return REACH_OK;
}

reach_result reach_host_init_feature_registry(reach_host *host)
{
    static constexpr reach_ui_event_type escape_events[] = {REACH_UI_EVENT_ESCAPE};
    static const reach_feature_definition definitions[] = {
        []
        {
            reach_feature_definition definition = {};
            definition.key = &reach_surface_key_for<reach_dock>();
            definition.factory = {reach_feature_create<reach_dock, reach_dock_create>,
                                  reach_feature_destroy<reach_dock, reach_dock_destroy>};
            definition.lifecycle.attach = reach_feature_attach_dock;
            definition.lifecycle.detach = reach_feature_detach<reach_feature_attach_dock>;
            definition.capsule_ops = reach_dock_capsule_ops();
            definition.surface_ops = &reach_dock_surface_ops;
            definition.control_ops = &reach_dock_control_ops;
            definition.resolve_anchor = reach_dock_resolve_anchor;
            definition.surface.shadow = REACH_SURFACE_SHADOW_BAR;
            definition.surface.plane = REACH_SURFACE_PLANE_SHELL;
            definition.surface.layer = REACH_HOST_LAYER_DOCK;
            definition.surface.edge_reveal = {1, REACH_HOST_LAYER_DOCK_EDGE_REVEAL, {}, 0};
            definition.surface.bar_reveal = {reach_dock_reveal_ops(), 0.0f};
            definition.surface.behavior_flags = REACH_SURFACE_BEHAVIOR_CLIP_TO_MONITOR;
            definition.surface.pointer_flags =
                REACH_SURFACE_POINTER_SOURCE_GATED | REACH_SURFACE_POINTER_CAPTURE_CONSUMES_RELEASE;
            definition.surface.window_flags = REACH_WINDOW_COMPOSITION_BACKED |
                                              REACH_WINDOW_SESSION_EVENTS |
                                              REACH_WINDOW_DESKTOP_MINIMIZE_SUPPORT;
            definition.surface.redraw_on = REACH_SURFACE_REDRAW_OPEN_WINDOWS |
                                           REACH_SURFACE_REDRAW_FOREGROUND |
                                           REACH_SURFACE_REDRAW_ACTIVATION_REQUESTED |
                                           REACH_SURFACE_REDRAW_ACTIVATION_COMPLETED;
            definition.layout.priority = REACH_HOST_LAYOUT_PRIORITY_DOCK;
            definition.layout.reservation_edge = REACH_LAYOUT_RESERVATION_BOTTOM;
            return definition;
        }(),
        []
        {
            reach_feature_definition definition = {};
            definition.key = &reach_surface_key_for<reach_top_bar>();
            definition.factory = {reach_feature_create<reach_top_bar, reach_top_bar_create>,
                                  reach_feature_destroy<reach_top_bar, reach_top_bar_destroy>};
            definition.lifecycle.attach = reach_feature_attach_top_bar;
            definition.lifecycle.detach = reach_feature_detach<reach_feature_attach_top_bar>;
            definition.capsule_ops = reach_top_bar_capsule_ops();
            definition.surface_ops = &reach_top_bar_surface_ops;
            definition.control_ops = &reach_top_bar_control_ops;
            definition.resolve_anchor = reach_top_bar_resolve_anchor;
            definition.surface.shadow = REACH_SURFACE_SHADOW_BAR;
            definition.surface.plane = REACH_SURFACE_PLANE_SHELL;
            definition.surface.layer = REACH_HOST_LAYER_TOP_BAR;
            definition.surface.edge_reveal = {1, REACH_HOST_LAYER_TOP_BAR_EDGE_REVEAL, {}, 0};
            definition.surface.bar_reveal = {reach_top_bar_reveal_ops(), 4.0f};
            definition.surface.behavior_flags = REACH_SURFACE_BEHAVIOR_CLIP_TO_MONITOR;
            definition.surface.pointer_flags = REACH_SURFACE_POINTER_SOURCE_GATED;
            definition.surface.redraw_on =
                REACH_SURFACE_REDRAW_OPEN_WINDOWS | REACH_SURFACE_REDRAW_FOREGROUND |
                REACH_SURFACE_REDRAW_CLOCK | REACH_SURFACE_REDRAW_INPUT_LANGUAGE |
                REACH_SURFACE_REDRAW_WALLPAPER_TONE;
            definition.layout.priority = REACH_HOST_LAYOUT_PRIORITY_TOP_BAR;
            definition.layout.reservation_edge = REACH_LAYOUT_RESERVATION_TOP;
            return definition;
        }(),
        []
        {
            reach_feature_definition definition = {};
            definition.key = &reach_surface_key_for<reach_launcher>();
            definition.factory = {reach_feature_create<reach_launcher, reach_launcher_create>,
                                  reach_feature_destroy<reach_launcher, reach_launcher_destroy>};
            definition.lifecycle.attach = reach_feature_attach_launcher;
            definition.lifecycle.detach = reach_feature_detach<reach_feature_attach_launcher>;
            definition.lifecycle.start = reach_feature_start_launcher;
            definition.lifecycle.stop = reach_feature_stop_launcher;
            definition.capsule_ops = reach_launcher_capsule_ops();
            definition.surface_ops = &reach_launcher_surface_ops;
            definition.control_ops = &reach_launcher_control_ops;
            definition.surface.shadow = REACH_SURFACE_SHADOW_POPUP;
            definition.surface.plane = REACH_SURFACE_PLANE_SHELL;
            definition.surface.layer = REACH_HOST_LAYER_LAUNCHER;
            definition.surface.dismiss_guard_surface = &reach_surface_key_for<reach_dock>();
            definition.surface.dismiss_guard_any_control = 1;
            definition.surface.restores_focus_on_close = 1;
            definition.surface.close_on_persistent_press = 1;
            definition.surface.behavior_flags = REACH_SURFACE_BEHAVIOR_EXCLUSIVE;
            definition.surface.cls = REACH_SURFACE_CLASS_TRANSIENT;
            definition.surface.pointer_flags = REACH_SURFACE_POINTER_RELAYOUT_REDRAWS |
                                               REACH_SURFACE_POINTER_DOWN_CLOSES_ON_UNHANDLED;
            definition.surface.window_flags = REACH_WINDOW_COMPOSITION_BACKED |
                                              REACH_WINDOW_ACTIVATE | REACH_WINDOW_TEXT_INPUT |
                                              REACH_WINDOW_FOCUS_LOST_EVENT;
            definition.layout.priority = REACH_HOST_LAYOUT_PRIORITY_LAUNCHER;
            definition.toggle_events =
                reach_launcher_activation_events(&definition.toggle_event_count);
            definition.routed_events = escape_events;
            definition.routed_event_count = std::size(escape_events);
            definition.window_events = reach_launcher_window_events(&definition.window_event_count);
            return definition;
        }(),
        []
        {
            reach_feature_definition definition = {};
            definition.key = &reach_surface_key_for<reach_clipboard_feature>();
            definition.factory = {
                reach_feature_create<reach_clipboard_feature, reach_clipboard_feature_create>,
                reach_feature_destroy<reach_clipboard_feature, reach_clipboard_feature_destroy>};
            definition.lifecycle.attach = reach_feature_attach_clipboard;
            definition.lifecycle.detach = reach_feature_detach<reach_feature_attach_clipboard>;
            definition.lifecycle.start = reach_feature_start_clipboard;
            definition.lifecycle.stop = reach_feature_stop_clipboard;
            definition.capsule_ops = reach_clipboard_feature_capsule_ops();
            definition.surface_ops = &reach_clipboard_surface_ops;
            definition.control_ops = &reach_clipboard_control_ops;
            definition.surface.shadow = REACH_SURFACE_SHADOW_POPUP;
            definition.surface.plane = REACH_SURFACE_PLANE_SHELL;
            definition.surface.layer = REACH_HOST_LAYER_CLIPBOARD;
            definition.surface.cls = REACH_SURFACE_CLASS_TRANSIENT;
            definition.surface.pointer_flags =
                REACH_SURFACE_POINTER_SOURCE_GATED | REACH_SURFACE_POINTER_CANCEL_BEFORE_DOWN;
            definition.surface.behavior_flags = REACH_SURFACE_BEHAVIOR_DISMISS_ON_ESCAPE;
            definition.layout.priority = REACH_HOST_LAYOUT_PRIORITY_CLIPBOARD;
            definition.layout.anchor = &reach_surface_key_for<reach_launcher>();
            definition.toggle_events =
                reach_clipboard_activation_events(&definition.toggle_event_count);
            return definition;
        }(),
        []
        {
            reach_feature_definition definition = {};
            definition.key = &reach_surface_key_for<reach_open_with>();
            definition.factory = {reach_feature_create<reach_open_with, reach_open_with_create>,
                                  reach_feature_destroy<reach_open_with, reach_open_with_destroy>};
            definition.lifecycle.attach = reach_feature_attach_open_with;
            definition.lifecycle.detach = reach_feature_detach<reach_feature_attach_open_with>;
            definition.capsule_ops = reach_open_with_capsule_ops();
            definition.surface_ops = &reach_open_with_surface_ops;
            definition.control_ops = &reach_open_with_control_ops;
            definition.surface.shadow = REACH_SURFACE_SHADOW_POPUP;
            definition.surface.plane = REACH_SURFACE_PLANE_SHELL;
            definition.surface.layer = REACH_HOST_LAYER_OPEN_WITH;
            definition.surface.restores_focus_on_close = 1;
            definition.surface.close_on_persistent_press = 1;
            definition.surface.behavior_flags =
                REACH_SURFACE_BEHAVIOR_EXCLUSIVE | REACH_SURFACE_BEHAVIOR_DISMISS_ON_ESCAPE;
            definition.surface.cls = REACH_SURFACE_CLASS_TRANSIENT;
            definition.surface.pointer_flags = REACH_SURFACE_POINTER_RELAYOUT_REDRAWS |
                                               REACH_SURFACE_POINTER_DOWN_CLOSES_ON_UNHANDLED;
            definition.surface.window_flags = REACH_WINDOW_COMPOSITION_BACKED |
                                              REACH_WINDOW_ACTIVATE | REACH_WINDOW_FOCUS_LOST_EVENT;
            definition.layout.priority = REACH_HOST_LAYOUT_PRIORITY_OPEN_WITH;
            definition.window_events =
                reach_open_with_window_events(&definition.window_event_count);
            definition.routed_events =
                reach_open_with_request_events(&definition.routed_event_count);
            definition.open_events = reach_open_with_request_events(&definition.open_event_count);
            return definition;
        }(),
        []
        {
            reach_feature_definition definition = {};
            definition.key = &reach_surface_key_for<reach_top_bar_tray_popup>();
            definition.capsule_owner = &reach_surface_key_for<reach_top_bar>();
            definition.lifecycle.stop = reach_feature_stop_tray;
            definition.capsule_ops = reach_top_bar_tray_capsule_ops();
            definition.surface_ops = &reach_tray_surface_ops;
            definition.control_ops = &reach_tray_control_ops;
            definition.surface.shadow = REACH_SURFACE_SHADOW_POPUP;
            definition.surface.plane = REACH_SURFACE_PLANE_SHELL;
            definition.surface.layer = REACH_HOST_LAYER_TRAY_POPUP;
            definition.surface.opening_origin = &reach_surface_key_for<reach_top_bar>();
            definition.surface.cls = REACH_SURFACE_CLASS_POPUP;
            definition.surface.pointer_flags = REACH_SURFACE_POINTER_DOWN_APPLIES_UNHANDLED;
            definition.layout.anchor = &reach_surface_key_for<reach_top_bar>();
            definition.layout.anchor_slot = REACH_TOP_BAR_CONTROL_TRAY;
            definition.layout.priority = REACH_HOST_LAYOUT_PRIORITY_TRAY_POPUP;
            return definition;
        }(),
        []
        {
            reach_feature_definition definition = {};
            definition.key = &reach_surface_key_for<reach_quick_settings>();
            definition.factory = {
                reach_feature_create<reach_quick_settings, reach_quick_settings_create>,
                reach_feature_destroy<reach_quick_settings, reach_quick_settings_destroy>};
            definition.lifecycle.attach = reach_feature_attach_quick_settings;
            definition.lifecycle.detach = reach_feature_detach<reach_feature_attach_quick_settings>;
            definition.lifecycle.start = reach_feature_start_quick_settings;
            definition.lifecycle.stop = reach_feature_stop_quick_settings;
            definition.capsule_ops = reach_quick_settings_capsule_ops();
            definition.surface_ops = &reach_quick_settings_surface_ops;
            definition.control_ops = &reach_quick_settings_control_ops;
            definition.surface.shadow = REACH_SURFACE_SHADOW_POPUP;
            definition.surface.plane = REACH_SURFACE_PLANE_SHELL;
            definition.surface.layer = REACH_HOST_LAYER_QUICK_SETTINGS;
            definition.surface.opening_origin = &reach_surface_key_for<reach_top_bar>();
            definition.surface.cls = REACH_SURFACE_CLASS_POPUP;
            definition.surface.pointer_flags = REACH_SURFACE_POINTER_CAPTURE_CONSUMES_RELEASE |
                                               REACH_SURFACE_POINTER_CAPTURE_OWNS_MOVE;
            definition.surface.window_flags =
                REACH_WINDOW_COMPOSITION_BACKED | REACH_WINDOW_TEXT_INPUT;
            definition.layout.anchor = &reach_surface_key_for<reach_top_bar>();
            definition.layout.anchor_slot = REACH_TOP_BAR_CONTROL_QUICK_SETTINGS;
            definition.layout.priority = REACH_HOST_LAYOUT_PRIORITY_QUICK_SETTINGS;
            definition.routed_events = escape_events;
            definition.routed_event_count = std::size(escape_events);
            definition.window_events =
                reach_quick_settings_window_events(&definition.window_event_count);
            return definition;
        }(),
        []
        {
            reach_feature_definition definition = {};
            definition.key = &reach_surface_key_for<reach_context_menu>();
            definition.factory = {
                reach_feature_create<reach_context_menu, reach_context_menu_create>,
                reach_feature_destroy<reach_context_menu, reach_context_menu_destroy>};
            definition.lifecycle.attach = reach_feature_attach_context_menu;
            definition.lifecycle.detach = reach_feature_detach<reach_feature_attach_context_menu>;
            definition.lifecycle.start = reach_feature_start_context_menu;
            definition.lifecycle.stop = reach_feature_stop_context_menu;
            definition.capsule_ops = reach_context_menu_capsule_ops();
            definition.surface_ops = &reach_context_menu_surface_ops;
            definition.control_ops = &reach_context_menu_control_ops;
            definition.surface.shadow = REACH_SURFACE_SHADOW_POPUP;
            definition.surface.plane = REACH_SURFACE_PLANE_SHELL;
            definition.surface.layer = REACH_HOST_LAYER_CONTEXT_MENU;
            definition.surface.window_flags = REACH_WINDOW_COMPOSITION_BACKED;
            definition.surface.cls = REACH_SURFACE_CLASS_POPUP;
            definition.surface.pointer_flags = REACH_SURFACE_POINTER_EXCLUSIVE_WHILE_OPEN;
            definition.layout.priority = REACH_HOST_LAYOUT_PRIORITY_CONTEXT_MENU;
            return definition;
        }(),
        []
        {
            reach_feature_definition definition = {};
            definition.key = &reach_surface_key_for<reach_window_preview>();
            definition.factory = {
                reach_feature_create<reach_context_menu, reach_context_menu_create>,
                reach_feature_destroy<reach_context_menu, reach_context_menu_destroy>};
            definition.lifecycle.attach = reach_feature_attach_context_menu;
            definition.lifecycle.detach = reach_feature_detach<reach_feature_attach_context_menu>;
            definition.lifecycle.start = reach_feature_start_context_menu;
            definition.lifecycle.stop = reach_feature_stop_context_menu;
            definition.capsule_ops = reach_context_menu_capsule_ops();
            definition.surface_ops = &reach_window_preview_surface_ops;
            definition.control_ops = &reach_context_menu_control_ops;
            definition.surface.shadow = REACH_SURFACE_SHADOW_POPUP;
            definition.surface.plane = REACH_SURFACE_PLANE_SHELL;
            definition.surface.layer = REACH_HOST_LAYER_WINDOW_PREVIEW;
            definition.surface.window_flags =
                REACH_WINDOW_COMPOSITION_BACKED | REACH_WINDOW_HOSTS_WINDOW_THUMBNAILS;
            definition.surface.cls = REACH_SURFACE_CLASS_POPUP;
            definition.surface.pointer_flags = REACH_SURFACE_POINTER_EXCLUSIVE_WHILE_OPEN;
            definition.layout.priority = REACH_HOST_LAYOUT_PRIORITY_WINDOW_PREVIEW;
            return definition;
        }(),
        []
        {
            reach_feature_definition definition = {};
            definition.key = &reach_surface_key_for<reach_switcher>();
            definition.factory = {reach_feature_create<reach_switcher, reach_switcher_create>,
                                  reach_feature_destroy<reach_switcher, reach_switcher_destroy>};
            definition.lifecycle.attach = reach_feature_attach_switcher;
            definition.lifecycle.detach = reach_feature_detach<reach_feature_attach_switcher>;
            definition.lifecycle.stop = reach_feature_stop_switcher;
            definition.capsule_ops = reach_switcher_capsule_ops();
            definition.surface_ops = &reach_switcher_surface_ops;
            definition.control_ops = &reach_switcher_control_ops;
            definition.surface.shadow = REACH_SURFACE_SHADOW_POPUP;
            definition.surface.plane = REACH_SURFACE_PLANE_SHELL;
            definition.surface.layer = REACH_HOST_LAYER_SWITCHER;
            definition.surface.window_flags =
                REACH_WINDOW_COMPOSITION_BACKED | REACH_WINDOW_HOSTS_WINDOW_THUMBNAILS;
            definition.surface.behavior_flags =
                REACH_SURFACE_BEHAVIOR_EXCLUSIVE | REACH_SURFACE_BEHAVIOR_GAME_MODE_VISIBLE;
            definition.surface.cls = REACH_SURFACE_CLASS_OVERLAY;
            definition.surface.redraw_on =
                REACH_SURFACE_REDRAW_FOREGROUND | REACH_SURFACE_REDRAW_ACTIVATION_REQUESTED;
            definition.layout.priority = REACH_HOST_LAYOUT_PRIORITY_SWITCHER;
            definition.routed_events = reach_switcher_routed_events(&definition.routed_event_count);
            definition.refresh_world_before_event = REACH_UI_EVENT_APP_SWITCH_BEGIN;
            return definition;
        }(),
        []
        {
            reach_feature_definition definition = {};
            definition.key = &reach_surface_key_for<reach_stage>();
            definition.factory = {reach_feature_create<reach_stage, reach_stage_create>,
                                  reach_feature_destroy<reach_stage, reach_stage_destroy>};
            definition.lifecycle.attach = reach_feature_attach_stage;
            definition.lifecycle.detach = reach_feature_detach<reach_feature_attach_stage>;
            definition.lifecycle.stop = reach_feature_stop_stage;
            definition.capsule_ops = reach_stage_capsule_ops();
            definition.surface_ops = &reach_stage_surface_ops;
            definition.control_ops = &reach_stage_control_ops;
            definition.open_events = reach_stage_open_events(&definition.open_event_count);
            definition.close_events = reach_stage_close_events(&definition.close_event_count);
            definition.surface.refresh_world_on_open = 1;
            definition.surface.dismiss_guard_surface = &reach_surface_key_for<reach_dock>();
            definition.surface.dismiss_guard_slot = REACH_DOCK_CONTROL_TRIGGER;
            definition.surface.plane = REACH_SURFACE_PLANE_SHELL;
            definition.surface.layer = REACH_HOST_LAYER_STAGE;
            definition.surface.bar_shown_while_open = 1;
            definition.surface.behavior_flags =
                REACH_SURFACE_BEHAVIOR_EXCLUSIVE | REACH_SURFACE_BEHAVIOR_DISMISS_ON_ESCAPE;
            definition.surface.edge_reveal = {1,
                                              REACH_HOST_LAYER_STAGE_EDGE_REVEAL,
                                              {REACH_EDGE_REVEAL_ANCHOR_TOP_LEFT, 4.0f, 4.0f, 1},
                                              1};
            definition.surface.cls = REACH_SURFACE_CLASS_TRANSIENT;
            definition.surface.window_flags =
                REACH_WINDOW_COMPOSITION_BACKED | REACH_WINDOW_HOSTS_WINDOW_THUMBNAILS;
            definition.layout.priority = REACH_HOST_LAYOUT_PRIORITY_STAGE;
            definition.layout.uses_reserved_bounds = 1;
            return definition;
        }(),
        []
        {
            reach_feature_definition definition = {};
            definition.key = &reach_surface_key_for<reach_workspace_slide>();
            definition.factory = {
                reach_feature_create<reach_workspace_slide, reach_workspace_slide_create>,
                reach_feature_destroy<reach_workspace_slide, reach_workspace_slide_destroy>};
            definition.lifecycle.attach = reach_feature_attach_workspace_slide;
            definition.lifecycle.detach =
                reach_feature_detach<reach_feature_attach_workspace_slide>;
            definition.lifecycle.stop = reach_feature_stop_workspace_slide;
            definition.capsule_ops = reach_workspace_slide_capsule_ops();
            definition.surface_ops = &reach_workspace_slide_surface_ops;
            definition.control_ops = &reach_workspace_slide_control_ops;
            definition.surface.plane = REACH_SURFACE_PLANE_SHELL;
            definition.surface.layer = REACH_HOST_LAYER_WORKSPACE_SLIDE;
            definition.surface.behavior_flags = REACH_SURFACE_BEHAVIOR_INPUT_PASSTHROUGH;
            definition.surface.pointer_flags = REACH_SURFACE_POINTER_SOURCE_GATED;
            definition.surface.window_flags =
                REACH_WINDOW_COMPOSITION_BACKED | REACH_WINDOW_HOSTS_WINDOW_THUMBNAILS;
            definition.layout.priority = REACH_HOST_LAYOUT_PRIORITY_WORKSPACE_SLIDE;
            return definition;
        }(),
        []
        {
            reach_feature_definition definition = {};
            definition.key = &reach_surface_key_for<reach_window_snap>();
            definition.factory = {
                reach_feature_create<reach_window_snap, reach_window_snap_create>,
                reach_feature_destroy<reach_window_snap, reach_window_snap_destroy>};
            definition.lifecycle.attach = reach_feature_attach_window_snap;
            definition.lifecycle.detach = reach_feature_detach<reach_feature_attach_window_snap>;
            definition.lifecycle.stop = reach_feature_stop_window_snap;
            definition.capsule_ops = reach_window_snap_picker_capsule_ops();
            definition.surface_ops = &reach_window_snap_picker_surface_ops;
            definition.control_ops = &reach_window_snap_control_ops;
            definition.surface.shadow = REACH_SURFACE_SHADOW_POPUP;
            definition.surface.plane = REACH_SURFACE_PLANE_SHELL;
            definition.surface.layer = REACH_HOST_LAYER_WINDOW_SNAP_PICKER;
            definition.surface.behavior_flags = REACH_SURFACE_BEHAVIOR_INPUT_PASSTHROUGH;
            definition.surface.pointer_flags = REACH_SURFACE_POINTER_SOURCE_GATED;
            definition.surface.window_flags =
                REACH_WINDOW_COMPOSITION_BACKED | REACH_WINDOW_CLICK_THROUGH;
            definition.layout.priority = REACH_HOST_LAYOUT_PRIORITY_WINDOW_SNAP_PICKER;
            return definition;
        }(),
        []
        {
            reach_feature_definition definition = {};
            definition.key = &reach_surface_key_for<reach_window_snap_glass>();
            definition.capsule_owner = &reach_surface_key_for<reach_window_snap>();
            definition.capsule_ops = reach_window_snap_glass_capsule_ops();
            definition.surface_ops = &reach_window_snap_glass_surface_ops;
            definition.surface.plane = REACH_SURFACE_PLANE_APPS;
            definition.surface.layer = REACH_HOST_LAYER_WINDOW_SNAP_GLASS;
            definition.surface.behavior_flags = REACH_SURFACE_BEHAVIOR_INPUT_PASSTHROUGH;
            definition.surface.pointer_flags = REACH_SURFACE_POINTER_SOURCE_GATED;
            definition.surface.window_flags =
                REACH_WINDOW_COMPOSITION_BACKED | REACH_WINDOW_CLICK_THROUGH;
            definition.layout.priority = REACH_HOST_LAYOUT_PRIORITY_WINDOW_SNAP_GLASS;
            return definition;
        }(),
        []
        {
            reach_feature_definition definition = {};
            definition.key = &reach_surface_key_for<reach_window_snap_landing>();
            definition.capsule_owner = &reach_surface_key_for<reach_window_snap>();
            definition.capsule_ops = reach_window_snap_landing_capsule_ops();
            definition.surface_ops = &reach_window_snap_landing_surface_ops;
            definition.surface.plane = REACH_SURFACE_PLANE_SHELL;
            definition.surface.layer = REACH_HOST_LAYER_WINDOW_SNAP_LANDING;
            definition.surface.pointer_flags = REACH_SURFACE_POINTER_SOURCE_GATED;
            definition.surface.window_flags = REACH_WINDOW_COMPOSITION_BACKED |
                                              REACH_WINDOW_HOSTS_WINDOW_THUMBNAILS |
                                              REACH_WINDOW_SHAPED_BY_INPUT;
            definition.layout.priority = REACH_HOST_LAYOUT_PRIORITY_WINDOW_SNAP_LANDING;
            definition.routed_events =
                reach_window_snap_landing_events(&definition.routed_event_count);
            return definition;
        }(),
        []
        {
            reach_feature_definition definition = {};
            definition.key = &reach_surface_key_for<reach_window_snap_edges>();
            definition.capsule_owner = &reach_surface_key_for<reach_window_snap>();
            definition.capsule_ops = reach_window_snap_edges_capsule_ops();
            definition.surface_ops = &reach_window_snap_edges_surface_ops;
            definition.surface.plane = REACH_SURFACE_PLANE_APPS;
            definition.surface.layer = REACH_HOST_LAYER_WINDOW_SNAP_EDGES;
            definition.surface.pointer_flags = REACH_SURFACE_POINTER_SOURCE_GATED |
                                               REACH_SURFACE_POINTER_CAPTURE_CONSUMES_RELEASE |
                                               REACH_SURFACE_POINTER_CAPTURE_OWNS_MOVE;
            definition.surface.window_flags =
                REACH_WINDOW_COMPOSITION_BACKED | REACH_WINDOW_SHAPED_BY_INPUT;
            definition.layout.priority = REACH_HOST_LAYOUT_PRIORITY_WINDOW_SNAP_EDGES;
            definition.routed_events =
                reach_window_snap_edges_events(&definition.routed_event_count);
            return definition;
        }(),
        []
        {
            reach_feature_definition definition = {};
            definition.key = &reach_surface_key_for<reach_window_snap_fill>();
            definition.capsule_owner = &reach_surface_key_for<reach_window_snap>();
            definition.capsule_ops = reach_window_snap_fill_capsule_ops();
            definition.surface_ops = &reach_window_snap_fill_surface_ops;
            definition.control_ops = &reach_window_snap_fill_control_ops;
            definition.surface.plane = REACH_SURFACE_PLANE_SHELL;
            definition.surface.layer = REACH_HOST_LAYER_WINDOW_SNAP_FILL;
            definition.surface.restores_focus_on_close = 1;
            definition.surface.close_on_persistent_press = 1;
            definition.surface.behavior_flags =
                REACH_SURFACE_BEHAVIOR_EXCLUSIVE | REACH_SURFACE_BEHAVIOR_DISMISS_ON_ESCAPE;
            definition.surface.cls = REACH_SURFACE_CLASS_TRANSIENT;
            definition.surface.pointer_flags = REACH_SURFACE_POINTER_RELAYOUT_REDRAWS |
                                               REACH_SURFACE_POINTER_DOWN_CLOSES_ON_UNHANDLED;
            definition.surface.window_flags = REACH_WINDOW_COMPOSITION_BACKED |
                                              REACH_WINDOW_HOSTS_WINDOW_THUMBNAILS |
                                              REACH_WINDOW_ACTIVATE | REACH_WINDOW_FOCUS_LOST_EVENT;
            definition.layout.priority = REACH_HOST_LAYOUT_PRIORITY_WINDOW_SNAP_FILL;
            definition.window_events =
                reach_window_snap_fill_events(&definition.window_event_count);
            return definition;
        }(),
        []
        {
            reach_feature_definition definition = {};
            definition.key = &reach_surface_key_for<reach_battery>();
            definition.factory = {reach_feature_create<reach_battery, reach_battery_create>,
                                  reach_feature_destroy<reach_battery, reach_battery_destroy>};
            definition.lifecycle.attach = reach_feature_attach_battery;
            definition.lifecycle.detach = reach_feature_detach<reach_feature_attach_battery>;
            definition.lifecycle.stop = reach_feature_stop_battery;
            definition.capsule_ops = reach_battery_capsule_ops();
            definition.surface_ops = &reach_battery_surface_ops;
            definition.control_ops = &reach_battery_control_ops;
            definition.surface.shadow = REACH_SURFACE_SHADOW_POPUP;
            definition.surface.plane = REACH_SURFACE_PLANE_SHELL;
            definition.surface.layer = REACH_HOST_LAYER_BATTERY;
            definition.surface.opening_origin = &reach_surface_key_for<reach_top_bar>();
            definition.surface.popup_chrome = 1;
            definition.surface.cls = REACH_SURFACE_CLASS_POPUP;
            definition.layout.anchor = &reach_surface_key_for<reach_top_bar>();
            definition.layout.anchor_slot = REACH_TOP_BAR_CONTROL_BATTERY;
            definition.layout.priority = REACH_HOST_LAYOUT_PRIORITY_BATTERY;
            return definition;
        }(),
        []
        {
            reach_feature_definition definition = {};
            definition.key = &reach_surface_key_for<reach_system_hud>();
            definition.factory = {
                reach_feature_create<reach_system_hud, reach_system_hud_create>,
                reach_feature_destroy<reach_system_hud, reach_system_hud_destroy>};
            definition.lifecycle.attach = reach_feature_attach_system_hud;
            definition.lifecycle.detach = reach_feature_detach<reach_feature_attach_system_hud>;
            definition.lifecycle.stop = reach_feature_stop_system_hud;
            definition.capsule_ops = reach_system_hud_capsule_ops();
            definition.surface_ops = &reach_system_hud_surface_ops;
            definition.control_ops = &reach_system_hud_control_ops;
            definition.surface.shadow = REACH_SURFACE_SHADOW_POPUP;
            definition.surface.plane = REACH_SURFACE_PLANE_SHELL;
            definition.surface.layer = REACH_HOST_LAYER_SYSTEM_HUD;
            definition.surface.behavior_flags =
                REACH_SURFACE_BEHAVIOR_GAME_MODE_VISIBLE | REACH_SURFACE_BEHAVIOR_INPUT_PASSTHROUGH;
            definition.surface.pointer_flags = REACH_SURFACE_POINTER_SOURCE_GATED;
            definition.layout.priority = REACH_HOST_LAYOUT_PRIORITY_SYSTEM_HUD;
            definition.layout.anchor = &reach_surface_key_for<reach_dock>();
            return definition;
        }(),
        []
        {
            reach_feature_definition definition = {};
            definition.key = &reach_surface_key_for<reach_screenshot>();
            definition.factory = {
                reach_feature_create<reach_screenshot, reach_screenshot_create>,
                reach_feature_destroy<reach_screenshot, reach_screenshot_destroy>};
            definition.lifecycle.attach = reach_feature_attach_screenshot;
            definition.lifecycle.detach = reach_feature_detach<reach_feature_attach_screenshot>;
            definition.capsule_ops = reach_screenshot_capsule_ops();
            definition.surface_ops = &reach_screenshot_surface_ops;
            definition.control_ops = &reach_screenshot_control_ops;
            definition.surface.plane = REACH_SURFACE_PLANE_SHELL;
            definition.surface.layer = REACH_HOST_LAYER_SCREENSHOT;
            definition.surface.refresh_world_on_open = 1;
            definition.surface.restores_focus_on_close = 1;
            definition.surface.behavior_flags = REACH_SURFACE_BEHAVIOR_EXCLUSIVE;
            definition.surface.cls = REACH_SURFACE_CLASS_OVERLAY;
            definition.surface.pointer_flags = REACH_SURFACE_POINTER_CAPTURE_CONSUMES_RELEASE;
            definition.surface.window_flags = REACH_WINDOW_COMPOSITION_BACKED |
                                              REACH_WINDOW_ACTIVATE | REACH_WINDOW_CROSSHAIR_CURSOR;
            definition.layout.priority = REACH_HOST_LAYOUT_PRIORITY_SCREENSHOT;
            definition.toggle_events =
                reach_screenshot_activation_events(&definition.toggle_event_count);
            definition.routed_events =
                reach_screenshot_routed_events(&definition.routed_event_count);
            return definition;
        }(),
        []
        {
            reach_feature_definition definition = {};
            definition.key = &reach_surface_key_for<reach_widgets>();
            definition.factory = {reach_feature_create<reach_widgets, reach_widgets_create>,
                                  reach_feature_destroy<reach_widgets, reach_widgets_destroy>};
            definition.lifecycle.attach = reach_feature_attach_widgets;
            definition.lifecycle.detach = reach_feature_detach<reach_feature_attach_widgets>;
            definition.capsule_ops = reach_widgets_desktop_capsule_ops();
            definition.surface_ops = &reach_widgets_desktop_surface_ops;
            definition.control_ops = &reach_widgets_control_ops;
            definition.commit_config = [](void *capsule)
            { return reach_widgets_commit_placement(static_cast<reach_widgets *>(capsule)); };
            definition.surface.cls = REACH_SURFACE_CLASS_PERSISTENT;
            definition.surface.plane = REACH_SURFACE_PLANE_DESKTOP;
            definition.surface.layer = REACH_HOST_LAYER_WIDGETS;
            definition.surface.window_flags = REACH_WINDOW_COMPOSITION_BACKED;
            definition.surface.redraw_on = REACH_SURFACE_REDRAW_CLOCK;
            definition.surface.pointer_flags = REACH_SURFACE_POINTER_SOURCE_GATED |
                                               REACH_SURFACE_POINTER_CAPTURE_CONSUMES_RELEASE |
                                               REACH_SURFACE_POINTER_CAPTURE_OWNS_MOVE;
            definition.layout.priority = REACH_HOST_LAYOUT_PRIORITY_WIDGETS;
            definition.layout.uses_reserved_bounds = 1;
            return definition;
        }(),
    };
    static_assert(std::size(definitions) <= REACH_HOST_SURFACE_CAPACITY);
    return reach_host_set_feature_registry(host, definitions, std::size(definitions));
}
