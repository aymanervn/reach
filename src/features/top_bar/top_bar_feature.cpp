#include "top_bar_internal.h"

#include "top_bar_common.h"
#include "top_bar_metrics.h"
#include "top_bar_now_playing.h"

#include <math.h>
#include <new>
#include <stdio.h>
#include <string.h>
#include "reach/core/metrics.h"
#include "reach/core/motion_presets.h"
#include "reach/features/common/ui_controls.h"

static const reach_bar_edge REACH_TOP_BAR_EDGE = REACH_BAR_EDGE_TOP;

static void reach_top_bar_invalidate_trespass(reach_top_bar *top_bar);

const reach_top_bar_state *reach_top_bar_state_ptr(const reach_top_bar *top_bar)
{
    return top_bar != nullptr ? &top_bar->state : nullptr;
}

reach_top_bar_state *reach_top_bar_state_mut(reach_top_bar *top_bar)
{
    return top_bar != nullptr ? &top_bar->state : nullptr;
}

static reach_wallpaper_tone_mode
reach_top_bar_resolved_tone_mode(reach_config_top_bar_style style,
                                 reach_config_top_bar_transparent_text transparent_text)
{
    if (style != REACH_CONFIG_TOP_BAR_STYLE_TRANSPARENT)
    {
        return REACH_WALLPAPER_TONE_MODE_DISABLED;
    }
    if (transparent_text == REACH_CONFIG_TOP_BAR_TRANSPARENT_TEXT_LIGHT)
    {
        return REACH_WALLPAPER_TONE_MODE_LIGHT_TEXT;
    }
    if (transparent_text == REACH_CONFIG_TOP_BAR_TRANSPARENT_TEXT_DARK)
    {
        return REACH_WALLPAPER_TONE_MODE_DARK_TEXT;
    }
    return REACH_WALLPAPER_TONE_MODE_AUTO;
}

static void reach_top_bar_sync_wallpaper_tone_mode(reach_top_bar *top_bar)
{
    if (top_bar != nullptr && top_bar->wallpaper_tone != nullptr)
    {
        reach_wallpaper_tone_service_set_mode(
            top_bar->wallpaper_tone, reach_top_bar_resolved_tone_mode(
                                         top_bar->state.style, top_bar->state.transparent_text));
    }
}

static void reach_top_bar_sync_wallpaper_tone_visibility(reach_top_bar *top_bar)
{
    if (top_bar != nullptr && top_bar->wallpaper_tone != nullptr &&
        top_bar->wallpaper_tone_target != 0)
    {
        reach_wallpaper_tone_service_set_target_hidden(top_bar->wallpaper_tone,
                                                       top_bar->wallpaper_tone_target,
                                                       top_bar->state.visibility.target_hidden);
    }
}

int32_t reach_top_bar_apply_config(reach_top_bar *top_bar, reach_config_top_bar_style style,
                                   reach_config_top_bar_mode mode)
{
    if (top_bar == nullptr || style < REACH_CONFIG_TOP_BAR_STYLE_SPLIT ||
        style > REACH_CONFIG_TOP_BAR_STYLE_TRANSPARENT ||
        mode < REACH_CONFIG_TOP_BAR_MODE_DYNAMIC || mode > REACH_CONFIG_TOP_BAR_MODE_STATIC)
    {
        return 0;
    }

    int32_t changed = top_bar->state.style != style || top_bar->state.mode != mode;
    top_bar->state.style = style;
    top_bar->state.mode = mode;
    reach_top_bar_sync_wallpaper_tone_mode(top_bar);
    if (changed)
    {
        reach_bar_visibility_reset(&top_bar->state.visibility);
        reach_motion_set(&top_bar->shade_opacity, 1.0f);
        reach_top_bar_sync_wallpaper_tone_visibility(top_bar);
        if (mode == REACH_CONFIG_TOP_BAR_MODE_STATIC)
        {
            reach_motion_set(&top_bar->motions[REACH_TOP_BAR_ANIM_Y],
                             top_bar->state.layout.bounds.y);
        }
        reach_top_bar_window_push_release(top_bar->window_push);
        reach_top_bar_invalidate_trespass(top_bar);
    }
    return changed;
}

int32_t reach_top_bar_apply_transparent_text(reach_top_bar *top_bar,
                                             reach_config_top_bar_transparent_text transparent_text)
{
    if (top_bar == nullptr || transparent_text < REACH_CONFIG_TOP_BAR_TRANSPARENT_TEXT_AUTO ||
        transparent_text > REACH_CONFIG_TOP_BAR_TRANSPARENT_TEXT_DARK)
    {
        return 0;
    }
    int32_t changed = top_bar->state.transparent_text != transparent_text;
    top_bar->state.transparent_text = transparent_text;
    reach_top_bar_sync_wallpaper_tone_mode(top_bar);
    return changed;
}

static void reach_top_bar_normalize_now_playing_target(const uint16_t *target, uint16_t *out,
                                                       size_t capacity)
{
    if (out == nullptr || capacity == 0)
    {
        return;
    }
    if (target == nullptr)
    {
        reach_copy_utf16(out, capacity, (const uint16_t *)u"last");
        return;
    }
    size_t start = 0;
    while (target[start] == u' ' || target[start] == u'\t' || target[start] == u'\r' ||
           target[start] == u'\n')
    {
        ++start;
    }
    size_t end = start;
    while (target[end] != 0)
    {
        ++end;
    }
    while (end > start && (target[end - 1] == u' ' || target[end - 1] == u'\t' ||
                           target[end - 1] == u'\r' || target[end - 1] == u'\n'))
    {
        --end;
    }
    if (end - start >= 2 && target[start] == u'"' && target[end - 1] == u'"')
    {
        ++start;
        --end;
    }
    if (end <= start)
    {
        reach_copy_utf16(out, capacity, (const uint16_t *)u"last");
        return;
    }
    size_t length = end - start;
    if (length >= capacity)
    {
        length = capacity - 1;
    }
    for (size_t index = 0; index < length; ++index)
    {
        out[index] = target[start + index];
    }
    out[length] = 0;
}

int32_t reach_top_bar_apply_now_playing_target(reach_top_bar *top_bar, const uint16_t *target)
{
    if (top_bar == nullptr)
    {
        return 0;
    }
    uint16_t normalized[260] = {};
    reach_top_bar_normalize_now_playing_target(target, normalized, 260);
    if (reach_utf16_equal(top_bar->state.now_playing_target, normalized))
    {
        return 0;
    }
    reach_copy_utf16(top_bar->state.now_playing_target, 260, normalized);
    return 1;
}

int32_t reach_top_bar_set_overlay(reach_top_bar *top_bar, int32_t overlay)
{
    if (top_bar == nullptr)
    {
        return 0;
    }

    int32_t resolved = overlay != 0 ? 1 : 0;
    if (top_bar->state.overlay == resolved)
    {
        return 0;
    }
    top_bar->state.overlay = resolved;
    reach_top_bar_window_push_release(top_bar->window_push);
    reach_top_bar_invalidate_trespass(top_bar);
    return 1;
}

static void reach_top_bar_reset_workspace_motion(reach_top_bar *top_bar);

reach_result reach_top_bar_create(reach_top_bar **out_top_bar)
{
    if (out_top_bar == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }

    reach_top_bar *top_bar = new (std::nothrow) reach_top_bar();
    if (top_bar == nullptr)
    {
        return REACH_ERROR;
    }

    if (reach_top_bar_now_playing_create(&top_bar->now_playing_subfeature) != REACH_OK ||
        reach_top_bar_window_push_create(&top_bar->window_push) != REACH_OK ||
        reach_top_bar_tray_popup_create(&top_bar->tray_popup) != REACH_OK)
    {
        reach_top_bar_now_playing_destroy(top_bar->now_playing_subfeature);
        reach_top_bar_window_push_destroy(top_bar->window_push);
        reach_top_bar_tray_popup_destroy(top_bar->tray_popup);
        delete top_bar;
        return REACH_ERROR;
    }

    for (reach_motion &motion : top_bar->motions)
        reach_motion_set(&motion, 0.0f);
    for (reach_motion &motion : top_bar->workspace_scale)
        reach_motion_set(&motion, 1.0f);
    reach_top_bar_reset_workspace_motion(top_bar);
    top_bar->pressed_workspace_slot = SIZE_MAX;
    top_bar->state.pending_workspace_hint = REACH_WORKSPACE_INVALID;
    reach_pressable_init(&top_bar->state.pressable);
    reach_motion_set(&top_bar->shade_opacity, 1.0f);
    reach_motion_set(&top_bar->press_feedback, 0.0f);
    reach_top_bar_reset_menu_backgrounds(top_bar);
    reach_reorder_slides_reset(top_bar->tray_slides, REACH_TOP_BAR_MAX_TRAY_ICONS);
    reach_reorder_drag_reset(&top_bar->tray_drag);
    *out_top_bar = top_bar;
    return REACH_OK;
}

void reach_top_bar_destroy(reach_top_bar *top_bar)
{
    if (top_bar != nullptr)
    {
        if (top_bar->wallpaper_tone != nullptr && top_bar->wallpaper_tone_target != 0)
        {
            reach_wallpaper_tone_service_unregister_target(top_bar->wallpaper_tone,
                                                           top_bar->wallpaper_tone_target);
            top_bar->wallpaper_tone_target = 0;
        }
        reach_top_bar_window_push_release(top_bar->window_push);
        reach_top_bar_window_push_destroy(top_bar->window_push);
        reach_top_bar_now_playing_destroy(top_bar->now_playing_subfeature);
        reach_top_bar_tray_popup_destroy(top_bar->tray_popup);
    }
    delete top_bar;
}

void reach_top_bar_attach_services(reach_top_bar *top_bar, reach_now_playing_service *now_playing,
                                   reach_icon_service *icons, reach_window_tracking *windows,
                                   reach_clock *clock, reach_input_language_service *input_language,
                                   reach_tray_service *tray)
{
    if (top_bar != nullptr)
    {
        top_bar->now_playing = now_playing;
        top_bar->icons = icons;
        top_bar->windows = windows;
        top_bar->clock = clock;
        top_bar->input_language = input_language;
        top_bar->tray = tray;
        reach_top_bar_window_push_attach(top_bar->window_push, top_bar->apps, top_bar->windows);
    }
}

void reach_top_bar_attach_app_control(reach_top_bar *top_bar, reach_app_control *apps)
{
    if (top_bar != nullptr)
    {
        top_bar->apps = apps;
        reach_top_bar_window_push_attach(top_bar->window_push, top_bar->apps, top_bar->windows);
    }
}

void reach_top_bar_set_battery_saver_pending(reach_top_bar *top_bar, int32_t pending,
                                             int32_t pending_enabled)
{
    if (top_bar == nullptr)
    {
        return;
    }
    top_bar->state.battery_saver_pending = pending ? 1 : 0;
    top_bar->state.battery_saver_pending_enabled = pending_enabled ? 1 : 0;
}

int32_t reach_top_bar_apply_do_not_disturb(reach_top_bar *top_bar, int32_t enabled)
{
    const int32_t next = enabled ? 1 : 0;
    if (top_bar == nullptr || top_bar->state.do_not_disturb == next)
    {
        return 0;
    }
    top_bar->state.do_not_disturb = next;
    return 1;
}

void reach_top_bar_attach_notifications(reach_top_bar *top_bar,
                                        reach_notification_service *notifications)
{
    if (top_bar != nullptr)
    {
        top_bar->notifications = notifications;
    }
}

void reach_top_bar_attach_status(reach_top_bar *top_bar, reach_system_status *status)
{
    if (top_bar != nullptr)
    {
        top_bar->status = status;
    }
}

void reach_top_bar_attach_wallpaper_tone(reach_top_bar *top_bar,
                                         reach_wallpaper_tone_service *wallpaper_tone)
{
    if (top_bar != nullptr)
    {
        if (top_bar->wallpaper_tone != nullptr && top_bar->wallpaper_tone_target != 0)
        {
            reach_wallpaper_tone_service_unregister_target(top_bar->wallpaper_tone,
                                                           top_bar->wallpaper_tone_target);
            top_bar->wallpaper_tone_target = 0;
        }
        top_bar->wallpaper_tone = wallpaper_tone;
        if (wallpaper_tone != nullptr)
        {
            top_bar->wallpaper_tone_target =
                reach_wallpaper_tone_service_register_target(wallpaper_tone);
        }
        reach_top_bar_sync_wallpaper_tone_mode(top_bar);
        reach_top_bar_sync_wallpaper_tone_visibility(top_bar);
    }
}

void reach_top_bar_touch_icons(reach_top_bar *top_bar, int32_t icon_size_px, float dpi_scale)
{
    if (top_bar == nullptr || top_bar->icons == nullptr)
    {
        return;
    }
    if (top_bar->state.current_app_icon_ref[0] != 0)
    {
        reach_icon_service_touch(top_bar->icons, top_bar->state.current_app_icon_ref, icon_size_px);
    }
    const uint16_t *media_icon_ref =
        reach_top_bar_now_playing_icon_ref(top_bar->now_playing_subfeature);
    if (media_icon_ref != nullptr && media_icon_ref[0] != 0)
    {
        reach_icon_service_touch_monochrome(top_bar->icons, media_icon_ref,
                                            reach_top_bar_now_playing_icon_size_px(dpi_scale));
    }
}

void reach_top_bar_prefetch_icons(reach_top_bar *top_bar, int32_t icon_size_px, float dpi_scale)
{
    if (top_bar == nullptr || top_bar->icons == nullptr)
    {
        return;
    }
    if (top_bar->state.current_app_icon_ref[0] != 0)
    {
        reach_icon_service_prefetch(top_bar->icons, top_bar->state.current_app_icon_ref,
                                    icon_size_px);
    }
    const uint16_t *media_icon_ref =
        reach_top_bar_now_playing_icon_ref(top_bar->now_playing_subfeature);
    if (media_icon_ref != nullptr && media_icon_ref[0] != 0)
    {
        reach_icon_service_prefetch_monochrome(top_bar->icons, media_icon_ref,
                                               reach_top_bar_now_playing_icon_size_px(dpi_scale));
    }
}

int32_t reach_top_bar_build_power_menu_request(reach_top_bar *top_bar,
                                               reach_menu_request *out_request)
{
    if (top_bar == nullptr || out_request == nullptr)
    {
        return 0;
    }
    const reach_top_bar_layout *layout = &reach_top_bar_state_ptr(top_bar)->layout;
    *out_request = {};
    out_request->kind = REACH_MENU_KIND_POWER;
    out_request->anchored = 1;
    out_request->anchor_button = reach_top_bar_rect_to_screen(layout, layout->power_button);
    out_request->bar_edge_y = layout->bounds.y + layout->bounds.height;
    out_request->drop_direction = REACH_POPUP_DROP_DOWN;
    return 1;
}

void reach_top_bar_set_routes(reach_top_bar *top_bar, const reach_top_bar_routes *routes)
{
    if (top_bar != nullptr)
    {
        top_bar->routes = routes != nullptr ? *routes : reach_top_bar_routes{};
    }
}

static int32_t reach_top_bar_update_clock(reach_top_bar *top_bar);
static void reach_top_bar_update_language(reach_top_bar *top_bar);

static void reach_top_bar_format_percent(uint16_t *dst, size_t dst_count, float percent)
{
    char text[16] = {};
    int32_t value = (int32_t)(percent + 0.5f);
    if (value < 0)
    {
        value = 0;
    }
    if (value > 100)
    {
        value = 100;
    }
    snprintf(text, sizeof(text), "%d%%", value);
    reach_copy_ascii_to_utf16(dst, dst_count, text);
}

static void reach_top_bar_format_rate(uint16_t *dst, size_t dst_count, uint64_t bytes_per_second)
{
    static const char *units[] = {"B", "KB", "MB", "GB"};
    const size_t unit_count = sizeof(units) / sizeof(units[0]);

    uint64_t value = bytes_per_second;
    size_t unit = 0;
    while (value >= 1000ull && unit + 1 < unit_count)
    {
        value = (value + 512ull) / 1024ull;
        ++unit;
    }
    if (value > 999ull)
    {
        value = 999ull;
    }

    char text[16] = {};
    snprintf(text, sizeof(text), "%llu%s", (unsigned long long)value, units[unit]);
    reach_copy_ascii_to_utf16(dst, dst_count, text);
}

static int32_t reach_top_bar_stats_text_equal(const uint16_t *left, const uint16_t *right)
{
    return memcmp(left, right, 16 * sizeof(uint16_t)) == 0;
}

static int32_t reach_top_bar_update_stats(reach_top_bar *top_bar,
                                          const reach_system_stats_snapshot *snapshot)
{
    reach_top_bar_state *state = &top_bar->state;
    uint16_t cpu[16] = {};
    uint16_t memory[16] = {};
    uint16_t download[16] = {};
    uint16_t upload[16] = {};
    if (snapshot->valid)
    {
        reach_top_bar_format_percent(cpu, 16, snapshot->cpu_percent);
        reach_top_bar_format_percent(memory, 16, snapshot->memory_percent);
        reach_top_bar_format_rate(download, 16, snapshot->network_received_bytes_per_second);
        reach_top_bar_format_rate(upload, 16, snapshot->network_sent_bytes_per_second);
    }

    int32_t changed = (state->stats_valid != 0) != (snapshot->valid != 0) ||
                      !reach_top_bar_stats_text_equal(state->stats_cpu_text, cpu) ||
                      !reach_top_bar_stats_text_equal(state->stats_memory_text, memory) ||
                      !reach_top_bar_stats_text_equal(state->stats_download_text, download) ||
                      !reach_top_bar_stats_text_equal(state->stats_upload_text, upload);
    state->stats_valid = snapshot->valid;
    memcpy(state->stats_cpu_text, cpu, sizeof(cpu));
    memcpy(state->stats_memory_text, memory, sizeof(memory));
    memcpy(state->stats_download_text, download, sizeof(download));
    memcpy(state->stats_upload_text, upload, sizeof(upload));
    return changed;
}

static uint32_t reach_top_bar_network_icon_id(const reach_network_state *network, int32_t valid)
{
    if (!valid || !network->connected)
    {
        return REACH_VECTOR_ICON_NO_INTERNET;
    }
    if (network->kind == REACH_NETWORK_KIND_ETHERNET)
    {
        return REACH_VECTOR_ICON_ETHERNET;
    }
    if (network->signal_strength < 34)
    {
        return REACH_VECTOR_ICON_WIFI_LOW;
    }
    if (network->signal_strength < 67)
    {
        return REACH_VECTOR_ICON_WIFI_MEDIUM;
    }
    return REACH_VECTOR_ICON_WIFI_HIGH;
}

// WORKAROUND: enabling the radio makes it briefly unenumerable, so the last glyph holds until
// absence outlasts the grace.
static void reach_top_bar_resolve_bluetooth(reach_top_bar_state *state,
                                            const reach_system_status_system_snapshot *snapshot,
                                            double now_seconds, uint32_t *out_icon_id,
                                            int32_t *out_enabled)
{
    if (snapshot->bluetooth_valid && snapshot->bluetooth.available)
    {
        state->bluetooth_absence_deadline = 0.0;
        *out_enabled = snapshot->bluetooth.enabled ? 1 : 0;
        *out_icon_id =
            *out_enabled ? REACH_VECTOR_ICON_BLUETOOTH_ON : REACH_VECTOR_ICON_BLUETOOTH_OFF;
        return;
    }

    if (state->bluetooth_icon_id != REACH_VECTOR_ICON_NONE)
    {
        if (state->bluetooth_absence_deadline <= 0)
            state->bluetooth_absence_deadline =
                now_seconds + reach_top_bar_metrics_values.bluetooth_absence_grace_seconds;
        if (now_seconds < state->bluetooth_absence_deadline)
        {
            *out_icon_id = state->bluetooth_icon_id;
            *out_enabled = state->bluetooth_enabled;
            return;
        }
    }
    state->bluetooth_absence_deadline = 0;

    *out_icon_id = REACH_VECTOR_ICON_NONE;
    *out_enabled = 0;
}

static void reach_top_bar_format_volume(uint16_t *dst, size_t dst_count, float level)
{
    int32_t percent = (int32_t)(level * 100.0f + 0.5f);
    if (percent < 0)
    {
        percent = 0;
    }
    if (percent > 100)
    {
        percent = 100;
    }

    char text[8] = {};
    snprintf(text, sizeof(text), "%d%%", percent);
    reach_copy_ascii_to_utf16(dst, dst_count, text);
}

static int32_t reach_top_bar_update_system_status(reach_top_bar *top_bar, double now_seconds)
{
    reach_top_bar_state *state = &top_bar->state;
    reach_system_status_system_snapshot snapshot = {};
    reach_system_status_read_system(top_bar->status, &snapshot);
    int32_t battery_valid =
        snapshot.power_valid && snapshot.power.has_battery && snapshot.power.battery_percent >= 0;
    int32_t battery_percent = battery_valid ? snapshot.power.battery_percent : 0;
    int32_t battery_saver_on = snapshot.power_valid && snapshot.power.battery_saver_on;
    int32_t battery_charging = snapshot.power_valid && snapshot.power.battery_charging;

    reach_system_status_audio_snapshot audio = {};
    reach_system_status_read_audio(top_bar->status, &audio);

    uint32_t network_icon =
        reach_top_bar_network_icon_id(&snapshot.network, snapshot.network_valid);
    uint32_t bluetooth_icon = REACH_VECTOR_ICON_NONE;
    int32_t bluetooth_enabled = 0;
    reach_top_bar_resolve_bluetooth(state, &snapshot, now_seconds, &bluetooth_icon,
                                    &bluetooth_enabled);
    int32_t network_connected = snapshot.network_valid && snapshot.network.connected;

    uint16_t volume_text[8] = {};
    if (audio.state_valid)
    {
        reach_top_bar_format_volume(volume_text, 8, audio.state.level);
    }
    int32_t volume_muted = audio.state_valid && audio.state.muted;

    uint16_t name[REACH_SYSTEM_NETWORK_LABEL_CAPACITY] = {};
    if (snapshot.network_valid && snapshot.network.connected &&
        snapshot.network.kind == REACH_NETWORK_KIND_WIFI)
    {
        reach_copy_utf16(name, REACH_SYSTEM_NETWORK_LABEL_CAPACITY, snapshot.network.label);
    }

    if (state->battery_valid == battery_valid && state->battery_percent == battery_percent &&
        state->battery_saver_on == battery_saver_on &&
        state->battery_charging == battery_charging && state->network_icon_id == network_icon &&
        state->bluetooth_icon_id == bluetooth_icon &&
        state->network_connected == network_connected &&
        state->bluetooth_enabled == bluetooth_enabled && state->volume_valid == audio.state_valid &&
        state->volume_muted == volume_muted && reach_utf16_equal(state->volume_text, volume_text) &&
        reach_utf16_equal(state->network_name, name))
    {
        return 0;
    }

    state->battery_valid = battery_valid;
    state->battery_percent = battery_percent;
    state->battery_saver_on = battery_saver_on;
    state->battery_charging = battery_charging;
    state->network_icon_id = network_icon;
    state->bluetooth_icon_id = bluetooth_icon;
    state->network_connected = network_connected;
    state->bluetooth_enabled = bluetooth_enabled;
    state->volume_valid = audio.state_valid;
    state->volume_muted = volume_muted;
    reach_copy_utf16(state->volume_text, 8, volume_text);
    reach_copy_utf16(state->network_name, REACH_SYSTEM_NETWORK_LABEL_CAPACITY, name);
    return 1;
}

reach_icon_service *reach_top_bar_icons(reach_top_bar *top_bar)
{
    return top_bar != nullptr ? top_bar->icons : nullptr;
}

static void reach_top_bar_update_current_app(reach_top_bar *top_bar)
{
    reach_top_bar_state *state = &top_bar->state;

    if (top_bar->windows == nullptr)
    {
        state->current_app_icon_ref[0] = 0;
        return;
    }
    const reach_workspace_id active_workspace =
        reach_window_tracking_active_workspace(top_bar->windows);
    uintptr_t foreground = reach_window_tracking_foreground(top_bar->windows);
    const reach_window_snapshot *window =
        foreground != 0 ? reach_window_tracking_window_by_id(top_bar->windows, foreground)
                        : nullptr;
    if (window != nullptr &&
        reach_window_tracking_window_in_active_workspace(top_bar->windows, window))
    {
        state->pending_workspace_hint = REACH_WORKSPACE_INVALID;
    }
    else if (state->pending_workspace_hint == active_workspace)
    {
        uintptr_t destination[1] = {};
        if (reach_window_tracking_collect_restorable_in(top_bar->windows, active_workspace,
                                                        destination, 1) > 0)
            window = reach_window_tracking_window_by_id(top_bar->windows, destination[0]);
        else
            window = nullptr;
    }
    else
    {
        window = nullptr;
    }

    state->current_app_icon_ref[0] = 0;
    if (window == nullptr)
        return;
    const uint16_t *runtime_path =
        reach_application_identity_primary_runtime_path(&window->identity);
    const uint16_t *icon_ref = window->icon_ref[0] != 0 ? window->icon_ref : runtime_path;
    if (icon_ref != nullptr)
    {
        reach_copy_utf16(state->current_app_icon_ref, 260, icon_ref);
    }
}

reach_top_bar_now_playing *reach_top_bar_now_playing_subfeature(reach_top_bar *top_bar)
{
    return top_bar != nullptr ? top_bar->now_playing_subfeature : nullptr;
}

static int32_t reach_top_bar_has_current_app_icon(const reach_top_bar *top_bar)
{
    return top_bar->state.current_app_icon_ref[0] != 0;
}

typedef struct reach_top_bar_workspace_layout
{
    size_t slot_count;
    size_t active_slot;
    reach_workspace_id ids[REACH_MAX_WORKSPACES];
} reach_top_bar_workspace_layout;

static reach_top_bar_workspace_layout
reach_top_bar_workspace_layout_for(const reach_top_bar *top_bar, int32_t has_icon)
{
    reach_top_bar_workspace_layout result = {};
    size_t workspace_count =
        top_bar->windows != nullptr ? reach_window_tracking_workspace_count(top_bar->windows) : 1;
    if (workspace_count < 1)
    {
        workspace_count = 1;
    }
    if (workspace_count > REACH_MAX_WORKSPACES)
    {
        workspace_count = REACH_MAX_WORKSPACES;
    }
    reach_workspace_id active_workspace =
        top_bar->windows != nullptr ? reach_window_tracking_active_workspace(top_bar->windows)
                                    : REACH_WORKSPACE_DEFAULT;
    if (workspace_count <= 1)
    {
        if (has_icon)
        {
            result.slot_count = 1;
            result.active_slot = 0;
            result.ids[0] = active_workspace;
        }
        return result;
    }
    result.slot_count = workspace_count;
    for (size_t index = 0; index < result.slot_count; ++index)
    {
        result.ids[index] = reach_window_tracking_workspace_at(top_bar->windows, index);
    }
    size_t active_index = reach_window_tracking_workspace_index(top_bar->windows, active_workspace);
    result.active_slot = active_index < result.slot_count ? active_index : 0;
    return result;
}

int32_t reach_top_bar_sync_windows(reach_top_bar *top_bar, int32_t window_restack_pending,
                                   int32_t *out_relayout)
{
    if (out_relayout != nullptr)
    {
        *out_relayout = 0;
    }
    if (top_bar == nullptr)
    {
        return 0;
    }
    reach_top_bar_state *state = &top_bar->state;
    uint16_t previous_icon_ref[260] = {};
    reach_copy_utf16(previous_icon_ref, 260, state->current_app_icon_ref);
    const int32_t had_icon = previous_icon_ref[0] != 0;
    const reach_workspace_id active_workspace =
        top_bar->windows != nullptr ? reach_window_tracking_active_workspace(top_bar->windows)
                                    : REACH_WORKSPACE_DEFAULT;
    int32_t workspace_changed =
        state->observed_workspace_valid && state->observed_workspace != active_workspace;
    if (window_restack_pending && workspace_changed)
        state->pending_workspace_hint = active_workspace;
    else if (!window_restack_pending || workspace_changed)
        state->pending_workspace_hint = REACH_WORKSPACE_INVALID;
    state->observed_workspace = active_workspace;
    state->observed_workspace_valid = 1;
    reach_top_bar_update_current_app(top_bar);
    const int32_t has_icon = reach_top_bar_has_current_app_icon(top_bar);
    int32_t icon_changed = !reach_utf16_equal(previous_icon_ref, state->current_app_icon_ref);
    reach_top_bar_workspace_layout workspace_layout =
        reach_top_bar_workspace_layout_for(top_bar, has_icon);
    const reach_top_bar_layout *layout = &state->layout;
    int32_t relayout = layout->workspace_slot_count != workspace_layout.slot_count ||
                       layout->active_workspace_slot != workspace_layout.active_slot ||
                       had_icon != has_icon;
    for (size_t index = 0;
         !relayout && index < workspace_layout.slot_count && index < REACH_MAX_WORKSPACES; ++index)
    {
        if (layout->workspace_ids[index] != workspace_layout.ids[index])
        {
            relayout = 1;
        }
    }
    if (out_relayout != nullptr)
    {
        *out_relayout = relayout;
    }
    return icon_changed || relayout;
}

static float reach_top_bar_height(reach_config_top_bar_style style, float dpi_scale)
{
    return roundf(reach_top_bar_style_profile_for(style).height *
                  (dpi_scale > 0.0f ? dpi_scale : 1.0f));
}

static void reach_top_bar_stats_advances(reach_top_bar *top_bar,
                                         const reach_text_measure_port *measure, float scale,
                                         float out_advances[REACH_TOP_BAR_STATS_SLOT_COUNT],
                                         float out_label_advances[REACH_TOP_BAR_STATS_SLOT_COUNT])
{
    const bool layout = out_label_advances != nullptr;
    const bool reuse = !layout && top_bar->stats_measure_scale == scale && measure &&
                       measure->context == top_bar->stats_measure.context &&
                       measure->measure == top_bar->stats_measure.measure;
    if (layout)
    {
        top_bar->stats_measure_scale = top_bar->state.stats_valid ? scale : 0.0f;
        top_bar->stats_measure = measure ? *measure : reach_text_measure_port{};
    }
    for (size_t slot = 0; slot < REACH_TOP_BAR_STATS_SLOT_COUNT; ++slot)
    {
        out_advances[slot] = 0.0f;
        if (out_label_advances != nullptr)
        {
            out_label_advances[slot] = 0.0f;
        }
    }
    if (!top_bar->state.stats_valid)
    {
        return;
    }
    const reach_top_bar_metrics &metrics = reach_top_bar_metrics_values;
    const float size = metrics.text_size * scale;
    const float label_gap = metrics.stats_label_gap * scale;
    const uint16_t *labels[REACH_TOP_BAR_STATS_SLOT_COUNT] = {
        (const uint16_t *)u"CPU", (const uint16_t *)u"RAM", (const uint16_t *)u"\u2193",
        (const uint16_t *)u"\u2191"};
    const uint16_t *texts[REACH_TOP_BAR_STATS_SLOT_COUNT] = {
        top_bar->state.stats_cpu_text, top_bar->state.stats_memory_text,
        top_bar->state.stats_download_text, top_bar->state.stats_upload_text};
    const uint16_t *widest[REACH_TOP_BAR_STATS_SLOT_COUNT] = {
        (const uint16_t *)u"100%", (const uint16_t *)u"100%", (const uint16_t *)u"999KB",
        (const uint16_t *)u"999KB"};
    for (size_t slot = 0; slot < REACH_TOP_BAR_STATS_SLOT_COUNT; ++slot)
    {
        if (reuse && reach_top_bar_stats_text_equal(texts[slot], top_bar->stats_layout_text[slot]))
        {
            out_advances[slot] = top_bar->stats_advances[slot];
            continue;
        }
        float label_advance = reuse ? top_bar->stats_label_advances[slot]
                                    : reach_top_bar_text_advance(measure, labels[slot], size,
                                                                 metrics.stats_label_text_weight);
        float minimum = reuse ? top_bar->stats_minimum[slot]
                              : reach_top_bar_text_advance(measure, widest[slot], size,
                                                           metrics.stats_text_weight);
        float value_advance = fmaxf(minimum, reach_top_bar_text_advance(measure, texts[slot], size,
                                                                        metrics.stats_text_weight));
        if (layout)
        {
            top_bar->stats_minimum[slot] = minimum;
            memcpy(top_bar->stats_layout_text[slot], texts[slot],
                   sizeof(top_bar->stats_layout_text[slot]));
        }
        if (slot < 2 && value_advance < metrics.stats_value_width * scale)
        {
            value_advance = metrics.stats_value_width * scale;
        }
        if (out_label_advances != nullptr)
        {
            out_label_advances[slot] = label_advance;
        }
        out_advances[slot] = label_advance + label_gap + value_advance;
    }
}

int32_t reach_top_bar_apply_stats(reach_top_bar *top_bar,
                                  const reach_system_stats_snapshot *snapshot,
                                  const reach_text_measure_port *measure, float dpi_scale,
                                  int32_t *out_layout_changed)
{
    *out_layout_changed = 0;
    if (top_bar == nullptr || snapshot == nullptr || !reach_top_bar_update_stats(top_bar, snapshot))
    {
        return 0;
    }
    float advances[REACH_TOP_BAR_STATS_SLOT_COUNT];
    reach_top_bar_stats_advances(top_bar, measure, dpi_scale > 0.0f ? dpi_scale : 1.0f, advances,
                                 nullptr);
    *out_layout_changed = memcmp(advances, top_bar->stats_advances, sizeof(advances)) != 0 ? 1 : 0;
    return 1;
}

static void reach_top_bar_update_width_motion(reach_top_bar *top_bar, size_t track,
                                              float *target_store, float target,
                                              reach_motion_spec spec, double now_seconds)
{
    if (*target_store != target)
    {
        *target_store = target;
        reach_motion_animate_spec_to_at(&top_bar->motions[track], target, spec, now_seconds);
    }

    if (reach_motion_value_at(&top_bar->motions[track], top_bar->sampled_seconds) <= 0.0f)
    {
        reach_motion_set(&top_bar->motions[track], target);
    }
}

static float reach_top_bar_sampled_width(reach_top_bar *top_bar, size_t track, float fallback)
{
    float width = reach_motion_value_at(&top_bar->motions[track], top_bar->sampled_seconds);
    return width > 0.0f ? width : fallback;
}

static size_t reach_top_bar_find_position(const reach_reorder_position *positions, size_t count,
                                          uint64_t key)
{
    size_t index = 0;
    while (index < count && positions[index].key != key)
    {
        ++index;
    }
    return index;
}

static void reach_top_bar_reset_workspace_motion(reach_top_bar *top_bar)
{
    reach_reorder_slides_reset(top_bar->workspace_slides, REACH_MAX_WORKSPACES);
    for (reach_motion &opening : top_bar->workspace_openings)
    {
        reach_motion_set(&opening, 1.0f);
    }
    top_bar->workspace_position_count = 0;
}

static void reach_top_bar_arrange_workspaces(reach_top_bar *top_bar)
{
    const reach_top_bar_layout *layout = &top_bar->state.layout;
    const size_t count = layout->workspace_slot_count;
    const size_t previous_count = top_bar->workspace_position_count;
    reach_reorder_position *positions = top_bar->workspace_positions;
    reach_reorder_position rest[REACH_MAX_WORKSPACES] = {};
    int32_t changed = count != previous_count;
    for (size_t index = 0; index < count; ++index)
    {
        rest[index] = {layout->workspace_ids[index], layout->workspace_slots[index].x};
        changed |= index < previous_count && positions[index].key != rest[index].key;
    }
    if (changed && (previous_count == 0 || count == 0))
    {
        reach_top_bar_reset_workspace_motion(top_bar);
    }
    else if (changed)
    {
        double now = reach_motion_now_seconds();
        reach_motion openings[REACH_MAX_WORKSPACES] = {};
        for (size_t index = 0; index < count; ++index)
        {
            size_t previous =
                reach_top_bar_find_position(positions, previous_count, rest[index].key);
            if (previous < previous_count)
            {
                openings[index] = top_bar->workspace_openings[previous];
            }
            else
            {
                reach_reorder_open_start(&openings[index], now);
            }
        }
        for (size_t index = 0; index < previous_count; ++index)
        {
            reach_motion offset =
                reach_reorder_offset(&top_bar->workspace_slides[index], nullptr,
                                     positions[index].key, positions[index].value);
            positions[index].value += reach_motion_value_at(&offset, now);
        }
        reach_reorder_slides_rebind(top_bar->workspace_slides, REACH_MAX_WORKSPACES, positions,
                                    previous_count, rest, count, nullptr, now);
        memcpy(top_bar->workspace_openings, openings, sizeof(openings));
    }
    memcpy(top_bar->workspace_positions, rest, sizeof(rest));
    top_bar->workspace_position_count = count;
}

struct reach_top_bar_layout_pass_info
{
    uint32_t shed_mask;
    int32_t compact_tray;
    int32_t current_app_clamped;
    float left;
    float right_edge;
    float group_margin;
    float end_np_w;
    float end_qs_w;
    float end_tray_w;
    float end_ca_w;
    size_t slot_count;
};

typedef enum reach_top_bar_right_item_kind
{
    REACH_TOP_BAR_RIGHT_TRAY = 0,
    REACH_TOP_BAR_RIGHT_SEPARATOR_TRAY,
    REACH_TOP_BAR_RIGHT_STAT_CPU,
    REACH_TOP_BAR_RIGHT_STAT_MEMORY,
    REACH_TOP_BAR_RIGHT_STAT_DOWNLOAD,
    REACH_TOP_BAR_RIGHT_STAT_UPLOAD,
    REACH_TOP_BAR_RIGHT_SEPARATOR_STATS,
    REACH_TOP_BAR_RIGHT_LANGUAGE,
    REACH_TOP_BAR_RIGHT_BATTERY,
    REACH_TOP_BAR_RIGHT_NOTIFICATIONS,
    REACH_TOP_BAR_RIGHT_QUICK_SETTINGS,
    REACH_TOP_BAR_RIGHT_ITEM_COUNT
} reach_top_bar_right_item_kind;

typedef struct reach_top_bar_right_item
{
    reach_top_bar_right_item_kind kind;
    float width;
    float margin_left;
    float margin_right;
} reach_top_bar_right_item;

static void reach_top_bar_populate_layout_pass(reach_top_bar *top_bar,
                                               const reach_top_bar_build_context *ctx,
                                               int32_t update_motions, int32_t use_sampled,
                                               double now_seconds, reach_top_bar_layout *layout,
                                               reach_top_bar_layout_pass_info *info)
{
    const reach_top_bar_metrics &metrics = reach_top_bar_metrics_values;
    const reach_top_bar_style_profile profile =
        reach_top_bar_style_profile_for(top_bar->state.style);
    const float scale = ctx->dpi_scale > 0.0f ? ctx->dpi_scale : 1.0f;
    const float height = roundf(profile.height * scale);

    *layout = {};
    *info = {};
    layout->bounds.x = ctx->monitor_bounds.x;
    layout->bounds.width = ctx->monitor_bounds.width;
    layout->bounds.y = ctx->monitor_bounds.y + profile.screen_gap * scale;
    layout->bounds.height = height;
    layout->app_clearance = profile.app_clearance * scale;

    if (height <= 0.0f || layout->bounds.width <= 0.0f)
    {
        return;
    }

    const float padding = metrics.pill_padding * scale;
    const float group_gap = metrics.group_gap * scale;
    const float edge_inset = profile.edge_inset * scale;
    const float border = profile.border ? reach_border_thickness(scale) : 0.0f;
    const float group_margin = metrics.group_margin * scale;
    const float text_size = metrics.text_size * scale;
    const float reach_icon_size = metrics.reach_icon_size * scale;
    const float power_button_pad = metrics.power_button_padding * scale;
    const float clock_gap = metrics.clock_gap * scale;
    const float divider_extent = metrics.divider_extent * scale;
    const float separator_width =
        reach_ui_vertical_separator_bounds(0.0f, 0.0f, divider_extent).width;

    float time_advance =
        reach_top_bar_text_advance(&ctx->text_measure, top_bar->state.clock_time_text, text_size,
                                   metrics.clock_time_text_weight);
    float date_advance =
        reach_top_bar_text_advance(&ctx->text_measure, top_bar->state.clock_date_text, text_size,
                                   metrics.clock_date_text_weight);

    float battery_width = top_bar->state.battery_valid ? metrics.battery_width * scale : 0.0f;
    float battery_height = metrics.battery_height * scale;

    const float notifications_icon_size = metrics.notifications_icon_size * scale;
    const float notifications_padding = metrics.notifications_padding * scale;

    const float quick_settings_padding = metrics.quick_settings_padding * scale;
    const float quick_settings_gap = metrics.quick_settings_gap * scale;
    const float quick_settings_height = metrics.quick_settings_height * scale;
    const float network_icon_size = metrics.network_icon_size * scale;
    const float bluetooth_icon_size = metrics.bluetooth_icon_size * scale;
    const float qs_margin_left = -metrics.quick_settings_margin_left * scale;
    const float qs_margin_right = -metrics.quick_settings_margin_right * scale;

    float network_name_advance =
        reach_top_bar_text_advance(&ctx->text_measure, top_bar->state.network_name, text_size,
                                   metrics.network_name_text_weight);
    if (network_name_advance > metrics.network_name_max_width * scale)
    {
        network_name_advance = metrics.network_name_max_width * scale;
    }
    float volume_advance =
        top_bar->state.volume_valid
            ? reach_top_bar_text_advance(&ctx->text_measure, top_bar->state.volume_text, text_size,
                                         metrics.volume_text_weight)
            : 0.0f;
    const int32_t bluetooth_present =
        top_bar->state.bluetooth_icon_id != REACH_VECTOR_ICON_NONE ? 1 : 0;

    auto quick_settings_content_width = [&](float name_advance, float volume_advance_value)
    {
        float content = network_icon_size;
        if (name_advance > 0.0f)
        {
            content += quick_settings_gap + name_advance;
        }
        if (bluetooth_present)
        {
            content += quick_settings_gap + bluetooth_icon_size;
        }
        if (volume_advance_value > 0.0f)
        {
            content += quick_settings_gap + volume_advance_value;
        }
        return content;
    };
    float qs_target = quick_settings_padding * 2.0f +
                      quick_settings_content_width(network_name_advance, volume_advance);
    if (update_motions)
    {
        reach_top_bar_update_width_motion(
            top_bar, REACH_TOP_BAR_ANIM_QUICK_SETTINGS_WIDTH, &top_bar->quick_settings_target_width,
            qs_target, reach_motion_preset_spec(REACH_MOTION_PRESET_SNAPPY), now_seconds);
    }
    float qs_button_width =
        use_sampled ? reach_top_bar_sampled_width(top_bar, REACH_TOP_BAR_ANIM_QUICK_SETTINGS_WIDTH,
                                                  qs_target)
                    : top_bar->motions[REACH_TOP_BAR_ANIM_QUICK_SETTINGS_WIDTH].to;

    if (update_motions)
    {
        reach_top_bar_update_language(top_bar);
    }
    const float language_size = text_size;
    float language_advance =
        top_bar->state.language_code[0] != 0
            ? reach_top_bar_text_advance(&ctx->text_measure, top_bar->state.language_code,
                                         language_size, metrics.language_text_weight)
            : 0.0f;
    const float language_padding = metrics.language_padding * scale;

    reach_top_bar_stats_advances(top_bar, &ctx->text_measure, scale, top_bar->stats_advances,
                                 top_bar->stats_label_advances);
    const float stat_widths[REACH_TOP_BAR_STATS_SLOT_COUNT] = {
        top_bar->stats_advances[0], top_bar->stats_advances[1], top_bar->stats_advances[2],
        top_bar->stats_advances[3]};

    const int32_t np_visible = reach_top_bar_now_playing_visible(top_bar->now_playing_subfeature);
    const float np_pad = metrics.now_playing_pill_padding * scale;
    float np_height =
        reach_top_bar_now_playing_bounds_height(top_bar->now_playing_subfeature, scale);
    float np_top = (height - np_height) * 0.5f;
    float desired_now_playing_width = reach_top_bar_now_playing_desired_width(
        top_bar->now_playing_subfeature, ctx->theme, scale, &ctx->text_measure);
    if (update_motions)
    {
        if (top_bar->now_playing_snap_width)
        {
            top_bar->now_playing_snap_width = 0;
            top_bar->now_playing_target_width = desired_now_playing_width;
            reach_motion_set(&top_bar->motions[REACH_TOP_BAR_ANIM_NOW_PLAYING_WIDTH],
                             desired_now_playing_width);
        }
        else
        {
            reach_top_bar_update_width_motion(
                top_bar, REACH_TOP_BAR_ANIM_NOW_PLAYING_WIDTH, &top_bar->now_playing_target_width,
                desired_now_playing_width, reach_motion_preset_spec(REACH_MOTION_PRESET_SNAPPY),
                now_seconds);
        }
    }
    float np_width =
        use_sampled ? reach_top_bar_sampled_width(top_bar, REACH_TOP_BAR_ANIM_NOW_PLAYING_WIDTH,
                                                  desired_now_playing_width)
                    : top_bar->motions[REACH_TOP_BAR_ANIM_NOW_PLAYING_WIDTH].to;
    const float np_fit_width = reach_top_bar_now_playing_resting_width(
        top_bar->now_playing_subfeature, ctx->theme, scale, &ctx->text_measure);

    if (update_motions)
    {
        reach_top_bar_update_current_app(top_bar);
    }
    const int32_t has_app_icon = reach_top_bar_has_current_app_icon(top_bar);
    reach_top_bar_workspace_layout workspace_layout =
        reach_top_bar_workspace_layout_for(top_bar, has_app_icon);
    size_t slot_count = workspace_layout.slot_count;
    size_t active_slot = workspace_layout.active_slot;
    const float workspace_active_width =
        (has_app_icon ? metrics.tray_icon_size : metrics.workspace_pill_width) * scale;
    const float workspace_active_height =
        (has_app_icon ? metrics.tray_icon_size : metrics.workspace_pill_height) * scale;
    const float workspace_dot = metrics.workspace_dot_size * scale;
    const float workspace_gap = group_gap;
    float workspace_span = 0.0f;
    for (size_t index = 0; index < slot_count; ++index)
    {
        if (index > 0)
        {
            workspace_span += workspace_gap;
        }
        workspace_span += index == active_slot ? workspace_active_width : workspace_dot;
    }
    float ca_target = 0.0f;
    if (slot_count > 0)
    {
        ca_target = border * 2.0f + padding * 2.0f + workspace_span;
    }

    reach_top_bar_sync_tray_items(top_bar);
    size_t tray_count = top_bar->state.tray_item_count;
    size_t tray_cells = tray_count + (top_bar->state.tray_overflow ? 1u : 0u);
    const float tray_slot = metrics.tray_icon_size * scale;
    const float tray_gap = metrics.tray_icon_gap * scale;
    auto tray_span_width = [&](size_t cells)
    { return cells > 0 ? (float)cells * tray_slot + (float)(cells - 1) * tray_gap : 0.0f; };
    auto tray_pill_width_for = [&](size_t cells)
    { return cells > 0 ? border + padding + tray_span_width(cells) + group_gap : 0.0f; };
    int32_t compact_tray = 0;

    auto np_content_span = [&](float width)
    {
        if (width <= 0.0f)
        {
            return 0.0f;
        }
        return np_visible ? fmaxf(0.0f, width - np_pad * 2.0f) : width;
    };
    auto left_group_width = [&](int32_t show_date, int32_t show_np, float fit_np_width)
    {
        float content = reach_icon_size + group_gap + time_advance;
        if (show_date && date_advance > 0.0f)
        {
            content += clock_gap + date_advance;
        }
        if (show_np && fit_np_width > 0.0f)
        {
            content += group_gap + separator_width + group_gap + np_content_span(fit_np_width);
        }
        return (border + padding) + content + (padding + border);
    };

    int32_t show_stats = top_bar->state.stats_valid;
    int32_t show_language = language_advance > 0.0f ? 1 : 0;
    int32_t show_battery = battery_width > 0.0f ? 1 : 0;
    int32_t show_np = np_width > 0.0f ? 1 : 0;
    int32_t show_date = date_advance > 0.0f ? 1 : 0;
    float current_qs_width = qs_button_width;
    float name_advance = network_name_advance;
    float volume_advance_value = volume_advance;
    size_t current_tray_cells = tray_cells;
    float tray_target_width = tray_pill_width_for(current_tray_cells);
    float current_tray_pill_width = tray_target_width;

    auto snap_qs_width = [&](float name_advance_value, float volume_advance_arg)
    {
        float target = quick_settings_padding * 2.0f +
                       quick_settings_content_width(name_advance_value, volume_advance_arg);
        current_qs_width = target;
        top_bar->quick_settings_target_width = target;
        reach_motion_set(&top_bar->motions[REACH_TOP_BAR_ANIM_QUICK_SETTINGS_WIDTH], target);
    };

    auto build_right_items = [&](reach_top_bar_right_item *items, float tray_visual_width)
    {
        size_t count = 0;
        if (current_tray_cells > 0)
        {
            items[count++] = {REACH_TOP_BAR_RIGHT_TRAY, tray_visual_width, 0.0f, 0.0f};
            items[count++] = {REACH_TOP_BAR_RIGHT_SEPARATOR_TRAY, separator_width, 0.0f, 0.0f};
        }
        if (show_stats)
        {
            items[count++] = {REACH_TOP_BAR_RIGHT_STAT_CPU, stat_widths[0], 0.0f, 0.0f};
            items[count++] = {REACH_TOP_BAR_RIGHT_STAT_MEMORY, stat_widths[1], 0.0f, 0.0f};
            items[count++] = {REACH_TOP_BAR_RIGHT_STAT_DOWNLOAD, stat_widths[2], 0.0f, 0.0f};
            items[count++] = {REACH_TOP_BAR_RIGHT_STAT_UPLOAD, stat_widths[3], 0.0f, 0.0f};
            items[count++] = {REACH_TOP_BAR_RIGHT_SEPARATOR_STATS, separator_width, 0.0f, 0.0f};
        }
        if (show_language && language_advance > 0.0f)
        {
            items[count++] = {REACH_TOP_BAR_RIGHT_LANGUAGE, language_advance, 0.0f, 0.0f};
        }
        if (show_battery && battery_width > 0.0f)
        {
            items[count++] = {REACH_TOP_BAR_RIGHT_BATTERY, battery_width, 0.0f, 0.0f};
        }
        items[count++] = {REACH_TOP_BAR_RIGHT_NOTIFICATIONS, notifications_icon_size, 0.0f, 0.0f};
        items[count++] = {REACH_TOP_BAR_RIGHT_QUICK_SETTINGS, current_qs_width, qs_margin_left,
                          qs_margin_right};
        return count;
    };
    auto right_group_width = [&]()
    {
        reach_top_bar_right_item items[REACH_TOP_BAR_RIGHT_ITEM_COUNT] = {};
        size_t count = build_right_items(items, tray_span_width(current_tray_cells));
        float outer = 0.0f;
        for (size_t index = 0; index < count; ++index)
        {
            outer += items[index].width + items[index].margin_left + items[index].margin_right;
        }
        if (count > 1)
        {
            outer += group_gap * (float)(count - 1);
        }
        return (border + padding) + outer + (padding + border);
    };
    const float usable_width = fmaxf(0.0f, layout->bounds.width - edge_inset * 2.0f);
    auto fits = [&]()
    {
        return left_group_width(show_date, show_np, np_fit_width) + ca_target +
                   right_group_width() + group_margin * 2.0f <=
               usable_width;
    };

    uint32_t shed_mask = 0;
    if (!fits() && !top_bar->tray_order.empty() && current_tray_cells > 0)
    {
        compact_tray = 1;
        tray_count = 0;
        top_bar->state.tray_item_count = 0;
        top_bar->state.tray_overflow = 1;
        current_tray_cells = 1;
        tray_target_width = tray_pill_width_for(current_tray_cells);
    }
    if (!fits() && show_stats)
    {
        shed_mask |= 1u << 0;
        show_stats = 0;
    }
    if (!fits() && name_advance > 0.0f)
    {
        shed_mask |= 1u << 1;
        name_advance = 0.0f;
        snap_qs_width(name_advance, volume_advance_value);
    }
    if (!fits() && show_language)
    {
        shed_mask |= 1u << 2;
        show_language = 0;
    }
    if (!fits() && volume_advance_value > 0.0f)
    {
        shed_mask |= 1u << 3;
        volume_advance_value = 0.0f;
        snap_qs_width(name_advance, volume_advance_value);
    }
    if (!fits() && show_np)
    {
        shed_mask |= 1u << 4;
        show_np = 0;
        np_width = 0.0f;
        top_bar->now_playing_target_width = 0.0f;
        reach_motion_set(&top_bar->motions[REACH_TOP_BAR_ANIM_NOW_PLAYING_WIDTH], 0.0f);
    }
    if (!fits() && show_battery)
    {
        shed_mask |= 1u << 5;
        show_battery = 0;
    }
    if (!fits() && show_date && date_advance > 0.0f)
    {
        shed_mask |= 1u << 6;
        show_date = 0;
    }

    if (current_tray_cells == 0)
    {
        if (update_motions)
        {
            top_bar->tray_target_width = 0.0f;
            reach_motion_set(&top_bar->motions[REACH_TOP_BAR_ANIM_TRAY_WIDTH], 0.0f);
        }
        current_tray_pill_width = 0.0f;
    }
    else if (compact_tray)
    {
        current_tray_pill_width = tray_target_width;
        top_bar->tray_target_width = tray_target_width;
        reach_motion_set(&top_bar->motions[REACH_TOP_BAR_ANIM_TRAY_WIDTH], tray_target_width);
    }
    else
    {
        if (update_motions)
        {
            reach_top_bar_update_width_motion(top_bar, REACH_TOP_BAR_ANIM_TRAY_WIDTH,
                                              &top_bar->tray_target_width, tray_target_width,
                                              reach_motion_preset_spec(REACH_MOTION_PRESET_SNAPPY),
                                              now_seconds);
        }
        current_tray_pill_width =
            use_sampled ? reach_top_bar_sampled_width(top_bar, REACH_TOP_BAR_ANIM_TRAY_WIDTH,
                                                      tray_target_width)
                        : top_bar->motions[REACH_TOP_BAR_ANIM_TRAY_WIDTH].to;
    }

    float left = edge_inset;
    float right_edge = layout->bounds.width - edge_inset;

    float content_x = left + border + padding;
    layout->power_button =
        reach_top_bar_rect(content_x - power_button_pad, (height - quick_settings_height) * 0.5f,
                           reach_icon_size + power_button_pad * 2.0f, quick_settings_height);
    content_x += reach_icon_size + group_gap;
    layout->clock_time = reach_top_bar_text_run(content_x, height, time_advance);
    content_x += time_advance;
    if (show_date && date_advance > 0.0f)
    {
        content_x += clock_gap;
        layout->clock_date = reach_top_bar_text_run(content_x, height, date_advance);
        content_x += date_advance;
    }
    else
    {
        layout->clock_date = {};
    }
    float content_end = content_x;
    if (show_np && np_width > 0.0f)
    {
        content_x += group_gap;
        layout->clock_separator = reach_ui_vertical_separator_bounds(
            content_x, (height - divider_extent) * 0.5f, divider_extent);
        content_x += separator_width + group_gap;
        if (np_visible)
        {
            layout->now_playing =
                reach_top_bar_rect(content_x - np_pad, np_top, np_width, np_height);
            content_end = content_x - np_pad + np_width - np_pad;
        }
        else
        {
            layout->now_playing = reach_top_bar_rect(content_x, np_top, np_width, np_height);
            content_end = content_x + np_width;
        }
    }
    else
    {
        layout->clock_separator = {};
        layout->now_playing = {};
    }
    float left_group_width_value = (content_end + padding + border) - left;
    layout->pills[REACH_TOP_BAR_PILL_POWER_CLOCK] =
        reach_top_bar_rect(left, 0.0f, left_group_width_value, height);

    reach_top_bar_right_item items[REACH_TOP_BAR_RIGHT_ITEM_COUNT] = {};
    float tray_visual_width =
        current_tray_cells > 0 ? fmaxf(0.0f, current_tray_pill_width - border - padding - group_gap)
                               : 0.0f;
    size_t item_count = build_right_items(items, tray_visual_width);
    float cursor = right_edge - border - padding;
    reach_rect_f32 right_group_bounds = {};
    float stats_x[REACH_TOP_BAR_STATS_SLOT_COUNT] = {};
    for (size_t reverse = item_count; reverse > 0; --reverse)
    {
        const reach_top_bar_right_item &item = items[reverse - 1];
        float outer = item.width + item.margin_left + item.margin_right;
        float margin_box_left = cursor - outer;
        float visual_left = cursor - item.margin_right - item.width;
        cursor = margin_box_left - group_gap;
        switch (item.kind)
        {
        case REACH_TOP_BAR_RIGHT_TRAY:
        {
            float x = visual_left;
            for (size_t index = 0; index < tray_count && index < REACH_TOP_BAR_MAX_TRAY_ICONS;
                 ++index)
            {
                layout->tray_icons[index] =
                    reach_top_bar_rect(x, (height - tray_slot) * 0.5f, tray_slot, tray_slot);
                x += tray_slot + tray_gap;
            }
            layout->tray_icon_count = tray_count;
            if (top_bar->state.tray_overflow)
            {
                layout->tray_overflow_button =
                    reach_top_bar_rect(x, (height - tray_slot) * 0.5f, tray_slot, tray_slot);
            }
            else
            {
                layout->tray_overflow_button = {};
            }
            break;
        }
        case REACH_TOP_BAR_RIGHT_SEPARATOR_TRAY:
            layout->tray_separator = reach_ui_vertical_separator_bounds(
                visual_left, (height - divider_extent) * 0.5f, divider_extent);
            break;
        case REACH_TOP_BAR_RIGHT_STAT_CPU:
            stats_x[0] = visual_left;
            break;
        case REACH_TOP_BAR_RIGHT_STAT_MEMORY:
            stats_x[1] = visual_left;
            break;
        case REACH_TOP_BAR_RIGHT_STAT_DOWNLOAD:
            stats_x[2] = visual_left;
            break;
        case REACH_TOP_BAR_RIGHT_STAT_UPLOAD:
            stats_x[3] = visual_left;
            break;
        case REACH_TOP_BAR_RIGHT_SEPARATOR_STATS:
            layout->stats_separator = reach_ui_vertical_separator_bounds(
                visual_left, (height - divider_extent) * 0.5f, divider_extent);
            break;
        case REACH_TOP_BAR_RIGHT_LANGUAGE:
            layout->language_button = reach_top_bar_rect(
                visual_left - language_padding, (height - quick_settings_height) * 0.5f,
                item.width + language_padding * 2.0f, quick_settings_height);
            break;
        case REACH_TOP_BAR_RIGHT_BATTERY:
            layout->battery_button = reach_top_bar_rect(
                visual_left, (height - battery_height) * 0.5f, item.width, battery_height);
            layout->battery_shell = layout->battery_button;
            break;
        case REACH_TOP_BAR_RIGHT_NOTIFICATIONS:
            layout->notifications_button = reach_top_bar_rect(
                visual_left - notifications_padding, (height - quick_settings_height) * 0.5f,
                item.width + notifications_padding * 2.0f, quick_settings_height);
            break;
        case REACH_TOP_BAR_RIGHT_QUICK_SETTINGS:
            layout->quick_settings_button =
                reach_top_bar_rect(visual_left, (height - quick_settings_height) * 0.5f, item.width,
                                   quick_settings_height);
            break;
        default:
            break;
        }
    }
    float flex_left = cursor + group_gap;
    float right_group_left = flex_left - border - padding;
    if (item_count > 0)
    {
        right_group_bounds =
            reach_top_bar_rect(right_group_left, 0.0f, right_edge - right_group_left, height);
    }
    if (show_stats)
    {
        layout->stats_cpu = reach_top_bar_text_run(stats_x[0], height, stat_widths[0]);
        layout->stats_memory = reach_top_bar_text_run(stats_x[1], height, stat_widths[1]);
        layout->stats_download = reach_top_bar_text_run(stats_x[2], height, stat_widths[2]);
        layout->stats_upload = reach_top_bar_text_run(stats_x[3], height, stat_widths[3]);
    }
    if (!show_language)
    {
        layout->language_button = {};
    }
    if (!show_battery)
    {
        layout->battery_button = {};
        layout->battery_shell = {};
    }
    if (!top_bar->state.tray_overflow)
    {
        layout->tray_overflow_button = {};
    }
    if (current_tray_cells == 0)
    {
        layout->tray_icon_count = 0;
        layout->tray_overflow_button = {};
    }
    reach_top_bar_tray_set_overflow_start(top_bar, top_bar->state.tray_item_count);

    bool tray_visible = current_tray_cells > 0;
    float divider_tray_x =
        layout->tray_separator.width > 0.0f ? layout->tray_separator.x : right_group_bounds.x;
    if (tray_visible)
    {
        layout->pills[REACH_TOP_BAR_PILL_TRAY] = reach_top_bar_rect(
            right_group_bounds.x, 0.0f, divider_tray_x - right_group_bounds.x, height);
        layout->pills[REACH_TOP_BAR_PILL_QUICK_SETTINGS] =
            reach_top_bar_rect(divider_tray_x, 0.0f, right_edge - divider_tray_x, height);
    }
    else
    {
        layout->pills[REACH_TOP_BAR_PILL_TRAY] = {};
        layout->pills[REACH_TOP_BAR_PILL_QUICK_SETTINGS] = right_group_bounds;
    }

    if (layout->quick_settings_button.width > 0.0f)
    {
        reach_rect_f32 button = layout->quick_settings_button;
        float qs_content_x = button.x + quick_settings_padding;
        float qs_content_end = button.x + button.width - quick_settings_padding;
        layout->network_icon = reach_top_bar_rect(qs_content_x, (height - network_icon_size) * 0.5f,
                                                  network_icon_size, network_icon_size);
        qs_content_x += network_icon_size;
        if (name_advance > 0.0f)
        {
            qs_content_x += quick_settings_gap;
            float avail = fmaxf(0.0f, qs_content_end - qs_content_x);
            float clamped_name = avail + 0.5f >= name_advance ? name_advance : avail;
            layout->network_label = reach_top_bar_text_run(qs_content_x, height, clamped_name);
            qs_content_x += clamped_name;
        }
        else
        {
            layout->network_label = {};
        }
        if (bluetooth_present &&
            qs_content_x + quick_settings_gap + bluetooth_icon_size <= qs_content_end + 0.5f)
        {
            qs_content_x += quick_settings_gap;
            layout->bluetooth_icon =
                reach_top_bar_rect(qs_content_x, (height - bluetooth_icon_size) * 0.5f,
                                   bluetooth_icon_size, bluetooth_icon_size);
            qs_content_x += bluetooth_icon_size;
        }
        else
        {
            layout->bluetooth_icon = {};
        }
        if (volume_advance_value > 0.0f && qs_content_x + quick_settings_gap < qs_content_end)
        {
            qs_content_x += quick_settings_gap;
            float avail = fmaxf(0.0f, qs_content_end - qs_content_x);
            float volume_w = avail + 0.5f >= volume_advance_value ? volume_advance_value : avail;
            layout->volume_label = reach_top_bar_text_run(qs_content_x, height, volume_w);
        }
        else
        {
            layout->volume_label = {};
        }
    }

    float current_app_available =
        right_group_bounds.x - group_margin -
        (layout->pills[REACH_TOP_BAR_PILL_POWER_CLOCK].x +
         layout->pills[REACH_TOP_BAR_PILL_POWER_CLOCK].width + group_margin);
    if (current_app_available < 0.0f)
    {
        current_app_available = 0.0f;
    }
    int32_t ca_clamped = 0;
    if (ca_target > current_app_available)
    {
        ca_target = current_app_available;
        ca_clamped = 1;
    }
    float ca_width = 0.0f;
    if (slot_count == 0)
    {
        if (update_motions)
        {
            top_bar->current_app_target_width = 0.0f;
            reach_motion_set(&top_bar->motions[REACH_TOP_BAR_ANIM_CURRENT_APP_WIDTH], 0.0f);
        }
    }
    else if (update_motions && top_bar->current_app_target_width <= 0.0f)
    {
        top_bar->current_app_target_width = ca_target;
        reach_motion_set(&top_bar->motions[REACH_TOP_BAR_ANIM_CURRENT_APP_WIDTH], ca_target);
        ca_width = ca_target;
    }
    else
    {
        if (update_motions)
        {
            reach_top_bar_update_width_motion(
                top_bar, REACH_TOP_BAR_ANIM_CURRENT_APP_WIDTH, &top_bar->current_app_target_width,
                ca_target, reach_motion_preset_spec(REACH_MOTION_PRESET_SMOOTH), now_seconds);
        }
        ca_width = use_sampled ? reach_top_bar_sampled_width(
                                     top_bar, REACH_TOP_BAR_ANIM_CURRENT_APP_WIDTH, ca_target)
                               : top_bar->motions[REACH_TOP_BAR_ANIM_CURRENT_APP_WIDTH].to;
    }
    if (ca_width > current_app_available)
    {
        ca_width = current_app_available;
        ca_clamped = 1;
    }
    float current_app_left_bound = layout->pills[REACH_TOP_BAR_PILL_POWER_CLOCK].x +
                                   layout->pills[REACH_TOP_BAR_PILL_POWER_CLOCK].width +
                                   group_margin;
    float current_app_right_bound = right_group_bounds.x - group_margin;
    float ca_x = (layout->bounds.width - ca_width) * 0.5f;
    if (ca_x < current_app_left_bound)
    {
        ca_x = current_app_left_bound;
        ca_clamped = 1;
    }
    if (ca_x + ca_width > current_app_right_bound)
    {
        ca_x = current_app_right_bound - ca_width;
        ca_clamped = 1;
    }
    layout->pills[REACH_TOP_BAR_PILL_CURRENT_APP] =
        reach_top_bar_rect(ca_x, 0.0f, ca_width, height);
    layout->workspace_slot_count = slot_count;
    layout->active_workspace_slot = active_slot;
    if (slot_count > 0)
    {
        float row_x = ca_x + (ca_width - workspace_span) * 0.5f;
        for (size_t index = 0; index < slot_count && index < REACH_MAX_WORKSPACES; ++index)
        {
            int32_t active = index == active_slot;
            float slot_width = active ? workspace_active_width : workspace_dot;
            float slot_height = active ? workspace_active_height : workspace_dot;
            layout->workspace_ids[index] = workspace_layout.ids[index];
            layout->workspace_slots[index] =
                reach_top_bar_rect(row_x, (height - slot_height) * 0.5f, slot_width, slot_height);
            row_x += slot_width + workspace_gap;
        }
    }

    for (size_t index = 0; index < REACH_TOP_BAR_PILL_COUNT; ++index)
    {
        layout->pill_visible[index] = layout->pills[index].width > 0.0f ? 1 : 0;
    }

    info->shed_mask = shed_mask;
    info->compact_tray = compact_tray;
    info->current_app_clamped = ca_clamped;
    info->left = left;
    info->right_edge = right_edge;
    info->group_margin = group_margin;
    info->end_np_w = np_width;
    info->end_qs_w = current_qs_width;
    info->end_tray_w = layout->pills[REACH_TOP_BAR_PILL_TRAY].width;
    info->end_ca_w = ca_width;
    info->slot_count = slot_count;
}

static int32_t reach_top_bar_try_build_gpu_widths(reach_top_bar *top_bar,
                                                  const reach_top_bar_layout *end_layout,
                                                  const reach_top_bar_layout_pass_info *info)
{
    const double t = top_bar->sampled_seconds;
    const reach_motion &np_m = top_bar->motions[REACH_TOP_BAR_ANIM_NOW_PLAYING_WIDTH];
    const reach_motion &ca_m = top_bar->motions[REACH_TOP_BAR_ANIM_CURRENT_APP_WIDTH];
    const reach_motion &tray_m = top_bar->motions[REACH_TOP_BAR_ANIM_TRAY_WIDTH];
    const reach_motion &qs_m = top_bar->motions[REACH_TOP_BAR_ANIM_QUICK_SETTINGS_WIDTH];

    const int32_t np_active = reach_motion_active_at(&np_m, t);
    const int32_t ca_active = reach_motion_active_at(&ca_m, t);
    const int32_t tray_active = reach_motion_active_at(&tray_m, t);
    const int32_t qs_active = reach_motion_active_at(&qs_m, t);

    if (!np_active && !ca_active && !tray_active && !qs_active)
    {
        top_bar->gpu = {};
        return 1;
    }

    if ((qs_active && tray_active) || info->shed_mask != 0 || info->compact_tray ||
        info->current_app_clamped)
    {
        return 0;
    }

    float np_min = info->end_np_w, np_max = info->end_np_w;
    float ca_min = info->end_ca_w, ca_max = info->end_ca_w;
    float tray_min = info->end_tray_w, tray_max = info->end_tray_w;
    float qs_min = info->end_qs_w, qs_max = info->end_qs_w;

    if (np_active && (reach_motion_range(&np_m, &np_min, &np_max) != REACH_OK || np_min <= 0.0f ||
                      info->end_np_w <= 0.0f))
    {
        return 0;
    }
    if (ca_active && (reach_motion_range(&ca_m, &ca_min, &ca_max) != REACH_OK || ca_min <= 0.0f ||
                      info->slot_count == 0))
    {
        return 0;
    }
    if (tray_active &&
        (reach_motion_range(&tray_m, &tray_min, &tray_max) != REACH_OK || tray_min <= 0.0f))
    {
        return 0;
    }
    if (qs_active && (reach_motion_range(&qs_m, &qs_min, &qs_max) != REACH_OK || qs_min <= 0.0f))
    {
        return 0;
    }

    const float height = end_layout->bounds.height;
    const reach_rect_f32 end_left_pill = end_layout->pills[REACH_TOP_BAR_PILL_POWER_CLOCK];
    const reach_rect_f32 end_tray_pill = end_layout->pills[REACH_TOP_BAR_PILL_TRAY];
    const reach_rect_f32 end_qs_pill = end_layout->pills[REACH_TOP_BAR_PILL_QUICK_SETTINGS];
    const reach_rect_f32 end_right_pill =
        end_layout->pill_visible[REACH_TOP_BAR_PILL_TRAY]
            ? reach_top_bar_rect(end_tray_pill.x, 0.0f,
                                 end_qs_pill.x + end_qs_pill.width - end_tray_pill.x, height)
            : end_qs_pill;
    const float end_np_w = end_layout->now_playing.width;
    const float end_qs_w = end_layout->quick_settings_button.width;
    const float end_tray_w = end_tray_pill.width;
    const float max_left = end_left_pill.width + fmaxf(0.0f, np_max - end_np_w);
    const float max_right =
        end_right_pill.width + fmaxf(0.0f, qs_max - end_qs_w) + fmaxf(0.0f, tray_max - end_tray_w);
    const float max_ca = fmaxf(info->end_ca_w, ca_max);
    if (info->left + max_left + info->group_margin + max_ca + info->group_margin + max_right >
        info->right_edge)
    {
        return 0;
    }
    if (info->slot_count > 0)
    {
        const float max_ca_left = info->left + max_left + info->group_margin;
        const float max_ca_right = info->right_edge - max_right - info->group_margin;
        const float centered_x = (end_layout->bounds.width - max_ca) * 0.5f;
        if (centered_x < max_ca_left || centered_x + max_ca > max_ca_right)
        {
            return 0;
        }
    }

    reach_top_bar_gpu_motion gpu = {};
    gpu.any_active = 1;
    auto push_deadline = [&](const reach_motion &m)
    {
        double d = reach_motion_deadline(&m);
        if (d > 0.0 && (gpu.deadline_seconds <= 0.0 || d < gpu.deadline_seconds))
        {
            gpu.deadline_seconds = d;
        }
    };

    if (np_active)
    {
        gpu.power_clock_active = 1;
        push_deadline(np_m);
        reach_motion_set(&gpu.power_clock_pill.x, end_left_pill.x);
        reach_motion_set(&gpu.power_clock_pill.y, end_left_pill.y);
        gpu.power_clock_pill.width =
            reach_motion_affine(&np_m, 1.0f, end_left_pill.width - info->end_np_w);
        reach_motion_set(&gpu.power_clock_pill.height, height);

        reach_motion_set(&gpu.now_playing_bounds.x, end_layout->now_playing.x);
        reach_motion_set(&gpu.now_playing_bounds.y, end_layout->now_playing.y);
        gpu.now_playing_bounds.width = np_m;
        reach_motion_set(&gpu.now_playing_bounds.height, end_layout->now_playing.height);
        gpu.now_playing_content_width = ceilf(fmaxf(np_max, info->end_np_w));
    }

    if (ca_active)
    {
        gpu.current_app_active = 1;
        push_deadline(ca_m);
        gpu.current_app_pill.x = reach_motion_affine(&ca_m, -0.5f, end_layout->bounds.width * 0.5f);
        reach_motion_set(&gpu.current_app_pill.y, 0.0f);
        gpu.current_app_pill.width = ca_m;
        reach_motion_set(&gpu.current_app_pill.height, height);
    }

    if (qs_active || tray_active)
    {
        gpu.right_active = 1;
        gpu.qs_active = qs_active;
        gpu.tray_active = tray_active;
        const reach_rect_f32 end_qs_btn = end_layout->quick_settings_button;

        if (qs_active)
        {
            push_deadline(qs_m);
            gpu.qs_left_dx = reach_motion_affine(&qs_m, -1.0f, info->end_qs_w);
            gpu.tray_dx = gpu.qs_left_dx;

            gpu.right_pill.x = reach_motion_affine(&qs_m, -1.0f, end_right_pill.x + info->end_qs_w);
            reach_motion_set(&gpu.right_pill.y, 0.0f);
            gpu.right_pill.width =
                reach_motion_affine(&qs_m, 1.0f, end_right_pill.width - info->end_qs_w);
            reach_motion_set(&gpu.right_pill.height, height);

            gpu.tray_pill.x = reach_motion_affine(&qs_m, -1.0f, end_tray_pill.x + info->end_qs_w);
            reach_motion_set(&gpu.tray_pill.y, 0.0f);
            reach_motion_set(&gpu.tray_pill.width, end_tray_pill.width);
            reach_motion_set(&gpu.tray_pill.height, height);

            gpu.qs_button_bounds.x =
                reach_motion_affine(&qs_m, -1.0f, end_qs_btn.x + info->end_qs_w);
            reach_motion_set(&gpu.qs_button_bounds.y, end_qs_btn.y);
            gpu.qs_button_bounds.width = qs_m;
            reach_motion_set(&gpu.qs_button_bounds.height, end_qs_btn.height);
            gpu.qs_content_width = ceilf(fmaxf(qs_max, info->end_qs_w));
        }
        else
        {
            push_deadline(tray_m);
            reach_motion_set(&gpu.qs_left_dx, 0.0f);
            gpu.tray_dx = reach_motion_affine(&tray_m, -1.0f, info->end_tray_w);

            gpu.right_pill.x =
                reach_motion_affine(&tray_m, -1.0f, end_right_pill.x + info->end_tray_w);
            reach_motion_set(&gpu.right_pill.y, 0.0f);
            gpu.right_pill.width =
                reach_motion_affine(&tray_m, 1.0f, end_right_pill.width - info->end_tray_w);
            reach_motion_set(&gpu.right_pill.height, height);

            gpu.tray_pill.x =
                reach_motion_affine(&tray_m, -1.0f, end_tray_pill.x + info->end_tray_w);
            reach_motion_set(&gpu.tray_pill.y, 0.0f);
            gpu.tray_pill.width = tray_m;
            reach_motion_set(&gpu.tray_pill.height, height);

            reach_motion_set(&gpu.qs_button_bounds.x, end_qs_btn.x);
            reach_motion_set(&gpu.qs_button_bounds.y, end_qs_btn.y);
            reach_motion_set(&gpu.qs_button_bounds.width, end_qs_btn.width);
            reach_motion_set(&gpu.qs_button_bounds.height, end_qs_btn.height);
            gpu.qs_content_width = end_qs_btn.width;
        }
    }

    top_bar->gpu = gpu;
    return 1;
}

void reach_top_bar_build_layout(reach_top_bar *top_bar, const reach_top_bar_build_context *ctx)
{
    if (top_bar == nullptr || ctx == nullptr || ctx->theme == nullptr)
    {
        return;
    }

    const float scale = ctx->dpi_scale > 0.0f ? ctx->dpi_scale : 1.0f;
    if (top_bar->wallpaper_tone != nullptr && top_bar->wallpaper_tone_target != 0 &&
        ctx->monitor_bounds.width > 0.0f && ctx->monitor_bounds.height > 0.0f)
    {
        const reach_top_bar_style_profile transparent_profile =
            reach_top_bar_style_profile_for(REACH_CONFIG_TOP_BAR_STYLE_TRANSPARENT);
        int32_t strip_top = static_cast<int32_t>(
            lroundf(ctx->monitor_bounds.y + transparent_profile.screen_gap * scale));
        int32_t strip_h = static_cast<int32_t>(
            lroundf(reach_top_bar_height(REACH_CONFIG_TOP_BAR_STYLE_TRANSPARENT, scale)));
        if (strip_h < 1)
        {
            strip_h = 1;
        }
        reach_wallpaper_strip strip = {
            static_cast<int32_t>(lroundf(ctx->monitor_bounds.x)),
            strip_top,
            static_cast<int32_t>(lroundf(ctx->monitor_bounds.x + ctx->monitor_bounds.width)),
            strip_top + strip_h,
        };
        reach_wallpaper_tone_service_set_target_strip(top_bar->wallpaper_tone,
                                                      top_bar->wallpaper_tone_target, strip);
    }

    const double now_seconds = reach_motion_now_seconds();
    reach_top_bar_layout end_layout = {};
    reach_top_bar_layout_pass_info info = {};
    reach_top_bar_populate_layout_pass(top_bar, ctx, 1, 0, now_seconds, &end_layout, &info);

    if (end_layout.bounds.height <= 0.0f || end_layout.bounds.width <= 0.0f)
    {
        top_bar->state.layout = end_layout;
        top_bar->gpu = {};
        return;
    }

    if (reach_top_bar_try_build_gpu_widths(top_bar, &end_layout, &info))
    {
        top_bar->state.layout = end_layout;
    }
    else
    {
        reach_top_bar_layout sampled_layout = {};
        reach_top_bar_layout_pass_info sampled_info = {};
        reach_top_bar_populate_layout_pass(top_bar, ctx, 0, 1, now_seconds, &sampled_layout,
                                           &sampled_info);
        top_bar->state.layout = sampled_layout;
        top_bar->gpu = {};
        top_bar->gpu.cpu_fallback = 1;
        top_bar->gpu.any_active = 1;
    }

    reach_top_bar_arrange_workspaces(top_bar);

    reach_rect_f32 np_layout_bounds = top_bar->state.layout.now_playing;
    if (top_bar->gpu.power_clock_active && !top_bar->gpu.cpu_fallback)
    {
        np_layout_bounds.width = top_bar->gpu.now_playing_content_width;
    }
    reach_top_bar_now_playing_relayout(top_bar->now_playing_subfeature, ctx->theme,
                                       np_layout_bounds, scale, &ctx->text_measure);
}

reach_point_i32 reach_top_bar_local_point(const reach_top_bar_layout *layout, int32_t x, int32_t y)
{
    reach_point_i32 point = {};
    if (layout == nullptr)
    {
        point.x = x;
        point.y = y;
        return point;
    }
    point.x = static_cast<int32_t>((float)x - layout->bounds.x);
    point.y = static_cast<int32_t>((float)y - layout->bounds.y);
    return point;
}

reach_rect_f32 reach_top_bar_background_bounds(const reach_top_bar *top_bar)
{
    reach_rect_f32 bounds = {};
    if (top_bar == nullptr)
    {
        return bounds;
    }

    const reach_top_bar_layout *layout = &top_bar->state.layout;
    if (reach_top_bar_style_profile_for(top_bar->state.style).background ==
        REACH_TOP_BAR_BACKGROUND_TRANSPARENT)
    {
        return {0.0f, 0.0f, layout->bounds.width, layout->bounds.height};
    }
    float left = layout->bounds.width;
    float right = 0.0f;
    for (size_t index = 0; index < REACH_TOP_BAR_PILL_COUNT; ++index)
    {
        if (!layout->pill_visible[index])
        {
            continue;
        }
        if (layout->pills[index].x < left)
        {
            left = layout->pills[index].x;
        }
        float pill_right = layout->pills[index].x + layout->pills[index].width;
        if (pill_right > right)
        {
            right = pill_right;
        }
    }
    if (right > left)
    {
        bounds = reach_top_bar_rect(left, 0.0f, right - left, layout->bounds.height);
    }
    return bounds;
}

reach_rect_f32 reach_top_bar_rect_to_screen(const reach_top_bar_layout *layout, reach_rect_f32 rect)
{
    if (layout == nullptr)
    {
        return rect;
    }
    rect.x += layout->bounds.x;
    rect.y += layout->bounds.y;
    return rect;
}

reach_top_bar_pointer_region reach_top_bar_pointer_region_at(const reach_top_bar *top_bar,
                                                             int32_t local_x, int32_t local_y)
{
    if (top_bar == nullptr)
    {
        return REACH_TOP_BAR_POINTER_REGION_NONE;
    }
    return reach_top_bar_hit_test(&top_bar->state.layout, local_x, local_y);
}

static int32_t reach_top_bar_update_clock(reach_top_bar *top_bar)
{
    reach_top_bar_state *state = &top_bar->state;
    reach_clock_snapshot now = {};
    reach_clock_snapshot_take(top_bar->clock, &now);
    if (!now.valid || now.month < 1 || now.month > 12 || now.weekday < 0 || now.weekday > 6)
    {
        return 0;
    }

    static const char *months[] = {"January",   "February", "March",    "April",
                                   "May",       "June",     "July",     "August",
                                   "September", "October",  "November", "December"};
    static const char *days[] = {"Sunday",   "Monday", "Tuesday", "Wednesday",
                                 "Thursday", "Friday", "Saturday"};

    int32_t hour = now.hour % 12;
    if (hour == 0)
    {
        hour = 12;
    }
    const char *suffix = now.hour >= 12 ? "PM" : "AM";

    char time_text[32] = {};
    char date_text[64] = {};
    snprintf(time_text, sizeof(time_text), "%d:%02d %s", hour, now.minute, suffix);
    snprintf(date_text, sizeof(date_text), "%.3s, %.3s %d", days[now.weekday],
             months[now.month - 1], now.day);

    uint16_t next_time[32] = {};
    uint16_t next_date[64] = {};
    reach_copy_ascii_to_utf16(next_time, 32, time_text);
    reach_copy_ascii_to_utf16(next_date, 64, date_text);
    if (state->clock_initialized && reach_utf16_equal(state->clock_time_text, next_time) &&
        reach_utf16_equal(state->clock_date_text, next_date))
    {
        return 0;
    }

    reach_copy_utf16(state->clock_time_text, 32, next_time);
    reach_copy_utf16(state->clock_date_text, 64, next_date);
    state->clock_initialized = 1;
    return 1;
}

static void reach_top_bar_update_language(reach_top_bar *top_bar)
{
    reach_input_language_snapshot language = {};
    reach_input_language_service_snapshot_take(top_bar->input_language, &language);
    reach_copy_utf16(top_bar->state.language_code, 8, language.code);
}

static void reach_top_bar_bar_begin_session(void *capsule)
{
    reach_top_bar *top_bar = static_cast<reach_top_bar *>(capsule);
    if (top_bar != nullptr)
    {
        reach_bar_begin_reveal_session(&top_bar->state.visibility);
        reach_top_bar_sync_wallpaper_tone_visibility(top_bar);
    }
}

static void reach_top_bar_apply_window_push(reach_top_bar *top_bar, float animated_y,
                                            int32_t fully_hidden)
{
    reach_top_bar_window_push_request push_request = {};
    push_request.monitor_bounds = top_bar->push_monitor_bounds;
    push_request.push_depth = top_bar->push_depth;
    push_request.current_edge_y = top_bar->push_monitor_bounds.y + top_bar->push_depth +
                                  animated_y - top_bar->push_shown_bounds.y;
    push_request.bar_can_hide = top_bar->push_can_hide;
    push_request.hover_revealed = top_bar->push_hover_revealed;
    push_request.fully_hidden = fully_hidden;
    push_request.excluded_window = top_bar->push_excluded_window;
    push_request.recover_maximized = top_bar->state.mode == REACH_CONFIG_TOP_BAR_MODE_DYNAMIC;
    push_request.overlay = top_bar->state.overlay;
    reach_top_bar_window_push_apply(top_bar->window_push, &push_request);
}

static float reach_top_bar_push_depth(reach_rect_f32 shown_bounds, reach_rect_f32 monitor_bounds,
                                      float app_clearance)
{
    float depth =
        reach_bar_reserved_edge(REACH_TOP_BAR_EDGE, shown_bounds, app_clearance) - monitor_bounds.y;
    return depth > 0.0f ? depth : 0.0f;
}

static void reach_top_bar_invalidate_trespass(reach_top_bar *top_bar)
{
    if (top_bar != nullptr)
    {
        reach_bar_trespass_cache_reset(&top_bar->trespass);
    }
}

static int32_t reach_top_bar_query_trespass(void *context, reach_rect_f32 shown_bounds,
                                            reach_rect_f32 monitor_bounds,
                                            float protected_clearance, uintptr_t excluded_window)
{
    const reach_top_bar *top_bar = static_cast<const reach_top_bar *>(context);
    reach_rect_f32 protected_band = reach_bar_protected_band(REACH_TOP_BAR_EDGE, shown_bounds,
                                                             monitor_bounds, protected_clearance);
    return reach_top_bar_window_push_any_trespassing(top_bar->window_push, monitor_bounds,
                                                     protected_band, excluded_window);
}

static reach_bar_visibility_result
reach_top_bar_bar_update_visibility(void *capsule, const reach_bar_visibility_request *request)
{
    reach_top_bar *top_bar = static_cast<reach_top_bar *>(capsule);
    if (top_bar == nullptr || request == nullptr)
    {
        return reach_bar_visibility_result{};
    }

    float push_depth = reach_top_bar_push_depth(request->shown_bounds, request->monitor_bounds,
                                                top_bar->state.layout.app_clearance);

    reach_bar_visibility_request bar_request = *request;
    bar_request.edge = REACH_TOP_BAR_EDGE;
    bar_request.pointer_sequence_active = reach_pressable_tracking(&top_bar->state.pressable);
    const float protected_clearance =
        top_bar->state.layout.app_clearance > 0.0f
            ? fminf(request->protected_clearance, top_bar->state.layout.app_clearance)
            : request->protected_clearance;
    bar_request.can_hide =
        request->auto_hide_active &&
        reach_bar_trespass_cache_query(
            &top_bar->trespass, request->shown_bounds, request->monitor_bounds, protected_clearance,
            request->excluded_window, reach_top_bar_query_trespass, top_bar);

    int32_t was_target_hidden = top_bar->state.visibility.target_hidden;
    reach_bar_visibility_result result = reach_bar_update_visibility(
        &top_bar->state.visibility, &top_bar->motions[REACH_TOP_BAR_ANIM_Y], &bar_request);
    result.redraw = was_target_hidden != top_bar->state.visibility.target_hidden;
    if (result.redraw)
    {
        reach_motion_animate_spec_to_at(&top_bar->shade_opacity,
                                        top_bar->state.visibility.target_hidden ? 0.0f : 1.0f,
                                        bar_request.reveal, reach_motion_now_seconds());
        reach_top_bar_sync_wallpaper_tone_visibility(top_bar);
    }

    top_bar->push_monitor_bounds = bar_request.monitor_bounds;
    top_bar->push_shown_bounds = bar_request.shown_bounds;
    top_bar->push_hidden_clearance = bar_request.hidden_clearance;
    top_bar->push_depth = push_depth;
    top_bar->push_can_hide = bar_request.can_hide;
    top_bar->push_hover_revealed = result.hover_revealed;
    top_bar->push_excluded_window = request->excluded_window;
    if (request->auto_hide_active)
    {
        reach_top_bar_apply_window_push(top_bar, result.animated_bounds.y,
                                        result.reveal_progress <= 0.0f);
    }
    else
    {
        reach_top_bar_window_push_release(top_bar->window_push);
    }

    return result;
}

static void reach_top_bar_bar_position_frame(void *capsule)
{
    reach_top_bar *top_bar = static_cast<reach_top_bar *>(capsule);
    if (top_bar == nullptr || top_bar->push_depth <= 0.0f)
    {
        return;
    }

    float hidden_y =
        reach_bar_hidden_position(REACH_TOP_BAR_EDGE, top_bar->push_shown_bounds,
                                  top_bar->push_monitor_bounds, top_bar->push_hidden_clearance);
    float animated_y =
        reach_motion_value_at(&top_bar->motions[REACH_TOP_BAR_ANIM_Y], top_bar->sampled_seconds);
    reach_top_bar_apply_window_push(
        top_bar, animated_y,
        reach_bar_reveal_progress(animated_y, top_bar->push_shown_bounds.y, hidden_y) <= 0.0f);
}

static uint32_t reach_top_bar_width_active_mask(const reach_top_bar *top_bar)
{
    uint32_t mask = 0;
    if (reach_motion_active_at(&top_bar->motions[REACH_TOP_BAR_ANIM_NOW_PLAYING_WIDTH],
                               top_bar->sampled_seconds))
        mask |= 1u << 0;
    if (reach_motion_active_at(&top_bar->motions[REACH_TOP_BAR_ANIM_CURRENT_APP_WIDTH],
                               top_bar->sampled_seconds))
        mask |= 1u << 1;
    if (reach_motion_active_at(&top_bar->motions[REACH_TOP_BAR_ANIM_TRAY_WIDTH],
                               top_bar->sampled_seconds))
        mask |= 1u << 2;
    if (reach_motion_active_at(&top_bar->motions[REACH_TOP_BAR_ANIM_QUICK_SETTINGS_WIDTH],
                               top_bar->sampled_seconds))
        mask |= 1u << 3;
    return mask;
}

static int32_t reach_top_bar_width_animation_active(const reach_top_bar *top_bar)
{
    return reach_top_bar_width_active_mask(top_bar) != 0 ? 1 : 0;
}

static reach_bar_reveal_animation reach_top_bar_bar_animation(const void *capsule)
{
    const reach_top_bar *top_bar = static_cast<const reach_top_bar *>(capsule);
    reach_bar_reveal_animation animation = {};
    if (top_bar == nullptr)
    {
        return animation;
    }

    animation.position_animating =
        reach_motion_active_at(&top_bar->motions[REACH_TOP_BAR_ANIM_Y], top_bar->sampled_seconds);
    animation.animated_y =
        reach_motion_value_at(&top_bar->motions[REACH_TOP_BAR_ANIM_Y], top_bar->sampled_seconds);
    animation.animated_x = top_bar->state.layout.bounds.x;
    animation.edge = REACH_BAR_EDGE_TOP;
    animation.content_animating =
        top_bar->gpu.cpu_fallback && reach_top_bar_width_animation_active(top_bar);
    return animation;
}

static void reach_top_bar_invalidate_bar_coverage(void *capsule)
{
    reach_top_bar_invalidate_trespass(static_cast<reach_top_bar *>(capsule));
}

const reach_bar_reveal_ops *reach_top_bar_reveal_ops(void)
{
    static const reach_bar_reveal_ops ops = []
    {
        reach_bar_reveal_ops value = {};
        value.begin_session = reach_top_bar_bar_begin_session;
        value.update_visibility = reach_top_bar_bar_update_visibility;
        value.animation = reach_top_bar_bar_animation;
        value.position_frame = reach_top_bar_bar_position_frame;
        value.invalidate_coverage = reach_top_bar_invalidate_bar_coverage;
        return value;
    }();
    return &ops;
}

static void reach_top_bar_capsule_reset(void *capsule)
{
    reach_top_bar *top_bar = static_cast<reach_top_bar *>(capsule);
    if (top_bar == nullptr)
    {
        return;
    }
    reach_bar_visibility_reset(&top_bar->state.visibility);
    reach_motion_set(&top_bar->shade_opacity, 1.0f);
    reach_top_bar_sync_wallpaper_tone_visibility(top_bar);
    reach_top_bar_window_push_release(top_bar->window_push);
    reach_top_bar_invalidate_trespass(top_bar);
    reach_top_bar_now_playing_reset(top_bar->now_playing_subfeature);
    reach_pressable_feedback_style feedback = reach_top_bar_pressable_feedback(top_bar);
    reach_pressable_reset(&top_bar->state.pressable, &feedback);
    reach_top_bar_reset_menu_backgrounds(top_bar);
    reach_reorder_drag_reset(&top_bar->tray_drag);
    reach_reorder_slides_reset(top_bar->tray_slides, REACH_TOP_BAR_MAX_TRAY_ICONS);
    for (reach_motion &motion : top_bar->workspace_scale)
    {
        reach_motion_set(&motion, 1.0f);
    }
    reach_top_bar_reset_workspace_motion(top_bar);
    top_bar->pressed_workspace_slot = SIZE_MAX;
    top_bar->state.bluetooth_absence_deadline = 0.0;
    top_bar->gpu = {};
}

static void reach_top_bar_capsule_on_game_mode(void *capsule, int32_t enabled)
{
    reach_top_bar *top_bar = static_cast<reach_top_bar *>(capsule);
    if (!enabled || top_bar == nullptr)
    {
        return;
    }
    reach_bar_visibility_reset(&top_bar->state.visibility);
    reach_motion_set(&top_bar->shade_opacity, 1.0f);
    reach_top_bar_sync_wallpaper_tone_visibility(top_bar);
    reach_top_bar_window_push_release(top_bar->window_push);
    reach_top_bar_invalidate_trespass(top_bar);
    reach_pressable_feedback_style feedback = reach_top_bar_pressable_feedback(top_bar);
    reach_pressable_reset(&top_bar->state.pressable, &feedback);
    reach_top_bar_reset_menu_backgrounds(top_bar);
    reach_reorder_drag_reset(&top_bar->tray_drag);
    for (reach_motion &motion : top_bar->workspace_scale)
    {
        reach_motion_set(&motion, 1.0f);
    }
    reach_top_bar_reset_workspace_motion(top_bar);
    top_bar->pressed_workspace_slot = SIZE_MAX;
}

static void reach_top_bar_capsule_tick(void *capsule, double delta_seconds,
                                       reach_feature_tick_result *out)
{
    (void)delta_seconds;
    if (out != nullptr)
    {
        *out = {};
    }
    reach_top_bar *top_bar = static_cast<reach_top_bar *>(capsule);
    if (top_bar == nullptr)
    {
        return;
    }

    if (reach_tray_service_needs_refresh(top_bar->tray) &&
        reach_top_bar_refresh_tray(top_bar) == REACH_OK && out != nullptr)
    {
        out->redraw = 1;
        out->relayout = 1;
        out->request_update = 1;
    }

    if (reach_top_bar_update_clock(top_bar) && out != nullptr)
    {
        out->redraw = 1;
        out->relayout = 1;
    }

    int32_t notifications_missed = reach_notification_service_has_missed(top_bar->notifications);
    if (top_bar->state.notifications_missed != notifications_missed)
    {
        top_bar->state.notifications_missed = notifications_missed;
        if (out != nullptr)
        {
            out->redraw = 1;
        }
    }

    double now_seconds = reach_motion_now_seconds();
    if (reach_top_bar_update_system_status(top_bar, now_seconds) && out != nullptr)
    {
        out->redraw = 1;
        out->relayout = 1;
    }

    reach_top_bar_now_playing_update_result now_playing = {};
    reach_top_bar_now_playing_sync(top_bar->now_playing_subfeature, top_bar->now_playing,
                                   &now_playing);
    if (now_playing.changed)
    {
        const uint16_t *source_aumid =
            reach_top_bar_now_playing_source_app_user_model_id(top_bar->now_playing_subfeature);
        if (source_aumid != nullptr && source_aumid[0] != 0)
        {
            reach_copy_utf16(top_bar->state.last_media_app, REACH_APPLICATION_TEXT_CAPACITY,
                             source_aumid);
        }
        if (now_playing.track_changed)
        {
            top_bar->now_playing_snap_width = 1;
        }
        if (out != nullptr)
        {
            out->redraw = 1;
            if (now_playing.visibility_changed || now_playing.track_changed)
            {
                out->relayout = 1;
            }
        }
    }
    if (reach_top_bar_now_playing_collapse_due(top_bar->now_playing_subfeature, now_seconds) &&
        out != nullptr)
    {
        out->redraw = 1;
        out->relayout = 1;
    }
    uint32_t prev_width_mask = reach_top_bar_width_active_mask(top_bar);
    top_bar->sampled_seconds = now_seconds;
    uint32_t curr_width_mask = reach_top_bar_width_active_mask(top_bar);

    int32_t redraw = 0;

    if ((top_bar->gpu.cpu_fallback && (prev_width_mask != 0 || curr_width_mask != 0)) ||
        (!top_bar->gpu.cpu_fallback && (prev_width_mask != curr_width_mask ||
                                        (curr_width_mask != 0 && !top_bar->gpu.any_active))))
    {
        redraw = 1;
        if (out != nullptr)
        {
            out->relayout = 1;
        }
    }

    reach_pressable_feedback_style feedback = reach_top_bar_pressable_feedback(top_bar);
    reach_pressable_settle_feedback(&top_bar->state.pressable, &feedback);
    if (reach_top_bar_settle_menu_backgrounds(top_bar, now_seconds))
    {
        redraw = 1;
    }

    if (redraw && out != nullptr)
    {
        out->redraw = 1;
    }
}

static int32_t reach_top_bar_capsule_is_open(const void *capsule)
{
    (void)capsule;
    return 1;
}

static int32_t reach_top_bar_capsule_needs_frame(const void *capsule)
{
    const reach_top_bar *top_bar = static_cast<const reach_top_bar *>(capsule);
    if (top_bar == nullptr)
    {
        return 0;
    }
    return reach_motion_active_at(&top_bar->motions[REACH_TOP_BAR_ANIM_Y],
                                  top_bar->sampled_seconds) ||
           (top_bar->gpu.cpu_fallback && reach_top_bar_width_animation_active(top_bar));
}

static int32_t reach_top_bar_capsule_pointer_sequence_active(const void *capsule)
{
    const reach_top_bar *top_bar = static_cast<const reach_top_bar *>(capsule);
    return top_bar != nullptr && reach_pressable_tracking(&top_bar->state.pressable);
}

static int32_t reach_top_bar_capsule_wants_pointer_move(const void *capsule)
{
    const reach_top_bar *top_bar = static_cast<const reach_top_bar *>(capsule);
    return top_bar != nullptr && (top_bar->state.mode == REACH_CONFIG_TOP_BAR_MODE_STATIC ||
                                  !top_bar->state.visibility.target_hidden ||
                                  reach_top_bar_capsule_pointer_sequence_active(capsule));
}

static int32_t reach_top_bar_capsule_pointer_capture_active(const void *capsule)
{
    return reach_top_bar_capsule_pointer_sequence_active(capsule);
}

static void reach_top_bar_capsule_surface_geometry(const void *capsule,
                                                   reach_feature_surface_geometry *out)
{
    if (out == nullptr)
    {
        return;
    }
    *out = {};
    const reach_top_bar *top_bar = static_cast<const reach_top_bar *>(capsule);
    if (top_bar != nullptr)
    {
        int32_t static_mode = top_bar->state.mode == REACH_CONFIG_TOP_BAR_MODE_STATIC;
        out->visible_bounds = top_bar->state.layout.bounds;
        out->deadline_seconds = top_bar->state.bluetooth_absence_deadline;
        const double collapse =
            reach_top_bar_now_playing_collapse_deadline(top_bar->now_playing_subfeature);
        if (collapse > 0.0 && (out->deadline_seconds <= 0.0 || collapse < out->deadline_seconds))
            out->deadline_seconds = collapse;
        if (top_bar->gpu.any_active && !top_bar->gpu.cpu_fallback &&
            top_bar->gpu.deadline_seconds > 0.0 &&
            (out->deadline_seconds <= 0.0 || top_bar->gpu.deadline_seconds < out->deadline_seconds))
            out->deadline_seconds = top_bar->gpu.deadline_seconds;
        const double menu_deadline = reach_top_bar_menu_background_deadline(top_bar);
        if (menu_deadline > 0.0 &&
            (out->deadline_seconds <= 0.0 || menu_deadline < out->deadline_seconds))
            out->deadline_seconds = menu_deadline;
        out->manage_monitor_work_area = 1;
        out->reserve_monitor_work_area = static_mode;
        out->work_area_clearance = top_bar->state.layout.app_clearance;
        out->bar_reveal_policy =
            static_mode ? REACH_FEATURE_BAR_REVEAL_FULLSCREEN : REACH_FEATURE_BAR_REVEAL_ALWAYS;
    }
}

static size_t reach_top_bar_capsule_input_regions_at(const void *capsule, double now_seconds,
                                                     reach_rect_f32 *out_regions,
                                                     size_t max_regions)
{
    const reach_top_bar *top_bar = static_cast<const reach_top_bar *>(capsule);
    if (top_bar == nullptr || out_regions == nullptr)
    {
        return 0;
    }

    reach_top_bar_background_style background =
        reach_top_bar_style_profile_for(top_bar->state.style).background;
    if (background != REACH_TOP_BAR_BACKGROUND_SPLIT)
    {
        if (max_regions == 0)
        {
            return 0;
        }
        out_regions[0] = reach_top_bar_background_bounds(top_bar);
        return out_regions[0].width > 0.0f ? 1 : 0;
    }

    size_t count = 0;
    const reach_top_bar_gpu_motion *gpu = &top_bar->gpu;
    const int32_t gpu_ok = gpu->any_active && !gpu->cpu_fallback;
    auto push = [&](reach_rect_f32 rect)
    {
        if (rect.width > 0.0f && rect.height > 0.0f && count < max_regions)
        {
            out_regions[count++] = rect;
        }
    };
    if (top_bar->state.layout.pill_visible[REACH_TOP_BAR_PILL_POWER_CLOCK])
    {
        push(gpu_ok && gpu->power_clock_active
                 ? reach_rect_motion_value_at(&gpu->power_clock_pill, now_seconds)
                 : top_bar->state.layout.pills[REACH_TOP_BAR_PILL_POWER_CLOCK]);
    }
    if (top_bar->state.layout.pill_visible[REACH_TOP_BAR_PILL_CURRENT_APP])
    {
        push(gpu_ok && gpu->current_app_active
                 ? reach_rect_motion_value_at(&gpu->current_app_pill, now_seconds)
                 : top_bar->state.layout.pills[REACH_TOP_BAR_PILL_CURRENT_APP]);
    }
    if (gpu_ok && gpu->right_active)
    {
        push(reach_rect_motion_value_at(&gpu->right_pill, now_seconds));
    }
    else
    {
        if (top_bar->state.layout.pill_visible[REACH_TOP_BAR_PILL_TRAY])
        {
            push(top_bar->state.layout.pills[REACH_TOP_BAR_PILL_TRAY]);
        }
        if (top_bar->state.layout.pill_visible[REACH_TOP_BAR_PILL_QUICK_SETTINGS])
        {
            push(top_bar->state.layout.pills[REACH_TOP_BAR_PILL_QUICK_SETTINGS]);
        }
    }
    return count;
}

static size_t reach_top_bar_capsule_input_regions(const void *capsule, reach_rect_f32 *out_regions,
                                                  size_t max_regions)
{
    return reach_top_bar_capsule_input_regions_at(capsule, reach_motion_now_seconds(), out_regions,
                                                  max_regions);
}

static void reach_top_bar_capsule_apply_event_result(const reach_top_bar_event_result *event_result,
                                                     reach_capsule_pointer_result *out)
{
    out->handled = event_result->handled;
    out->redraw = event_result->redraw;
    out->relayout = event_result->relayout;
    out->capture = event_result->capture;
    out->sync_pointer_subscriptions = event_result->sync_pointer_subscriptions;
    out->action = event_result->action;
    out->control = event_result->control;
}

static void reach_top_bar_capsule_handle_pointer(void *capsule, const reach_pointer_event *event,
                                                 reach_capsule_pointer_result *out)
{
    if (out != nullptr)
    {
        *out = {};
    }
    reach_top_bar *top_bar = static_cast<reach_top_bar *>(capsule);
    if (top_bar == nullptr || event == nullptr || out == nullptr)
    {
        return;
    }

    reach_point_i32 local = reach_top_bar_local_point(&top_bar->state.layout, event->x, event->y);
    reach_top_bar_event_result event_result = {};
    switch (event->kind)
    {
    case REACH_POINTER_EVENT_DOWN:
        reach_top_bar_pointer_down(top_bar, local.x, local.y, event->button, &event_result);
        break;
    case REACH_POINTER_EVENT_UP:
        reach_top_bar_pointer_up(top_bar, local.x, local.y, event->button, &event_result);
        break;
    case REACH_POINTER_EVENT_MOVE:
        reach_top_bar_pointer_move(top_bar, local.x, local.y, &event_result);
        break;
    case REACH_POINTER_EVENT_CANCEL:
        reach_top_bar_pointer_cancel(top_bar, &event_result);
        break;
    case REACH_POINTER_EVENT_LEAVE:
        reach_top_bar_pointer_leave(top_bar, &event_result);
        break;
    case REACH_POINTER_EVENT_WHEEL:
    default:
        return;
    }
    reach_top_bar_capsule_apply_event_result(&event_result, out);
}

static int32_t reach_top_bar_capsule_control_at_point(const void *capsule, int32_t screen_x,
                                                      int32_t screen_y, reach_feature_control *out)
{
    const reach_top_bar *top_bar = static_cast<const reach_top_bar *>(capsule);
    if (top_bar == nullptr || out == nullptr)
    {
        return 0;
    }

    const reach_top_bar_layout *layout = &reach_top_bar_state_ptr(top_bar)->layout;
    reach_point_i32 local = reach_top_bar_local_point(layout, screen_x, screen_y);
    reach_top_bar_pointer_region region =
        reach_top_bar_pointer_region_at(top_bar, local.x, local.y);
    *out = {};
    switch (region)
    {
    case REACH_TOP_BAR_POINTER_REGION_TRAY_OVERFLOW:
        out->slot = REACH_TOP_BAR_CONTROL_TRAY;
        break;
    case REACH_TOP_BAR_POINTER_REGION_QUICK_SETTINGS_BUTTON:
        out->slot = REACH_TOP_BAR_CONTROL_QUICK_SETTINGS;
        break;
    case REACH_TOP_BAR_POINTER_REGION_BATTERY_BUTTON:
        out->slot = REACH_TOP_BAR_CONTROL_BATTERY;
        break;
    case REACH_TOP_BAR_POINTER_REGION_NOTIFICATIONS_BUTTON:
        out->slot = REACH_TOP_BAR_CONTROL_NOTIFICATIONS;
        break;
    case REACH_TOP_BAR_POINTER_REGION_POWER_BUTTON:
        out->slot = REACH_TOP_BAR_CONTROL_POWER;
        break;
    default:
        return 0;
    }
    out->valid = 1;
    return 1;
}

const reach_feature_capsule_ops *reach_top_bar_capsule_ops(void)
{
    static const reach_feature_capsule_ops ops = []
    {
        reach_feature_capsule_ops value = {};
        value.reset = reach_top_bar_capsule_reset;
        value.tick = reach_top_bar_capsule_tick;
        value.is_open = reach_top_bar_capsule_is_open;
        value.on_game_mode = reach_top_bar_capsule_on_game_mode;
        value.needs_frame = reach_top_bar_capsule_needs_frame;
        value.wants_pointer_move = reach_top_bar_capsule_wants_pointer_move;
        value.handle_pointer = reach_top_bar_capsule_handle_pointer;
        value.pointer_sequence_active = reach_top_bar_capsule_pointer_sequence_active;
        value.input_regions = reach_top_bar_capsule_input_regions;
        value.input_regions_at = reach_top_bar_capsule_input_regions_at;
        value.surface_geometry = reach_top_bar_capsule_surface_geometry;
        value.pointer_capture_active = reach_top_bar_capsule_pointer_capture_active;
        value.control_at_point = reach_top_bar_capsule_control_at_point;
        return value;
    }();
    return &ops;
}
