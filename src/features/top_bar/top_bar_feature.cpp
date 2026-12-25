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
    reach_pressable_init(&top_bar->state.pressable);
    reach_motion_set(&top_bar->press_feedback, 0.0f);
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
    state->current_app_icon_ref[0] = 0;

    uintptr_t foreground =
        top_bar->windows != nullptr ? reach_window_tracking_foreground(top_bar->windows) : 0;
    const reach_window_snapshot *window =
        foreground != 0 ? reach_window_tracking_window_by_id(top_bar->windows, foreground)
                        : nullptr;
    if (window == nullptr)
    {
        return;
    }
    if (!reach_window_tracking_window_in_active_workspace(top_bar->windows, window))
    {
        return;
    }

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

int32_t reach_top_bar_sync_windows(reach_top_bar *top_bar, int32_t *out_relayout)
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
    reach_top_bar_update_current_app(top_bar);
    int32_t icon_changed = !reach_utf16_equal(previous_icon_ref, state->current_app_icon_ref);
    reach_top_bar_workspace_layout workspace_layout =
        reach_top_bar_workspace_layout_for(top_bar, reach_top_bar_has_current_app_icon(top_bar));
    const reach_top_bar_layout *layout = &state->layout;
    int32_t relayout = layout->workspace_slot_count != workspace_layout.slot_count ||
                       layout->active_workspace_slot != workspace_layout.active_slot;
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

static float reach_top_bar_content_height(float dpi_scale)
{
    return roundf(reach_top_bar_content_height_dp * (dpi_scale > 0.0f ? dpi_scale : 1.0f));
}

static float reach_top_bar_stats_slot_advance(const reach_text_measure_port *measure,
                                              const uint16_t *text, const uint16_t *widest,
                                              float text_size, int32_t text_weight)
{
    float advance = reach_top_bar_text_advance(measure, text, text_size, text_weight);
    float minimum = reach_top_bar_text_advance(measure, widest, text_size, text_weight);
    return advance > minimum ? advance : minimum;
}

static void reach_top_bar_stats_advances(const reach_top_bar *top_bar,
                                         const reach_text_measure_port *measure, float scale,
                                         float out_advances[REACH_TOP_BAR_STATS_SLOT_COUNT],
                                         float out_label_advances[REACH_TOP_BAR_STATS_SLOT_COUNT])
{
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
    const float size = metrics.stats_text_size * scale;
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
        float label_advance =
            reach_top_bar_text_advance(measure, labels[slot], size, metrics.stats_text_weight);
        float value_advance = reach_top_bar_stats_slot_advance(measure, texts[slot], widest[slot],
                                                               size, metrics.stats_text_weight);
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
    float responsive_budget;
    float left;
    float right_edge;
    float pill_gap;
    float padding;
    float border_thickness;
    float section_gap;
    float now_playing_x;
    float now_playing_right_padding;
    float stats_width;
    float language_width;
    float language_gap;
    float battery_width;
    float battery_gap;
    float tray_target_width;
    float end_np_w;
    float end_qs_w;
    float end_tray_w;
    float end_ca_w;
    size_t slot_count;
};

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
    const float height = reach_top_bar_height(top_bar->state.style, scale);
    const float content_height = reach_top_bar_content_height(scale);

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

    const float edge_inset = profile.edge_inset * scale;
    const float pill_gap = metrics.pill_gap * scale;
    const float padding = metrics.pill_padding * scale;
    const float power_button_size = content_height * metrics.tray_background_scale;
    const float power_button_width =
        (metrics.reach_icon_size + metrics.reach_icon_padding * 2.0f) * scale;
    const float clock_gap = metrics.clock_gap * scale;
    const float time_size = metrics.clock_time_text_size * scale;
    const float date_size = metrics.clock_date_text_size * scale;

    float time_advance =
        reach_top_bar_text_advance(&ctx->text_measure, top_bar->state.clock_time_text, time_size,
                                   metrics.clock_time_text_weight);
    float date_advance =
        reach_top_bar_text_advance(&ctx->text_measure, top_bar->state.clock_date_text, date_size,
                                   metrics.clock_date_text_weight);
    float clock_width = time_advance + clock_gap + date_advance;

    const float section_gap = metrics.section_gap * scale;
    const float border_thickness = profile.border ? reach_border_thickness(scale) : 0.0f;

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
    float now_playing_width =
        use_sampled ? reach_top_bar_sampled_width(top_bar, REACH_TOP_BAR_ANIM_NOW_PLAYING_WIDTH,
                                                  desired_now_playing_width)
                    : top_bar->motions[REACH_TOP_BAR_ANIM_NOW_PLAYING_WIDTH].to;

    float now_playing_height = content_height * metrics.tray_background_scale;
    float now_playing_top_inset = fmaxf(0.0f, (height - now_playing_height) * 0.5f);
    float now_playing_right_padding = profile.background == REACH_TOP_BAR_BACKGROUND_SPLIT
                                          ? fmaxf(0.0f, now_playing_top_inset - border_thickness)
                                          : padding;

    float left = roundf(edge_inset);
    layout->power_button =
        reach_top_bar_rect(left + border_thickness + padding, (height - power_button_size) * 0.5f,
                           power_button_width, power_button_size);

    float clock_x = layout->power_button.x + power_button_width + clock_gap;
    layout->clock_time = reach_top_bar_text_run(clock_x, height, time_advance);
    layout->clock_date =
        reach_top_bar_text_run(clock_x + time_advance + clock_gap, height, date_advance);

    float now_playing_x = roundf(clock_x + clock_width + section_gap);
    float power_clock_width =
        roundf(now_playing_x + now_playing_width + now_playing_right_padding + border_thickness) -
        left;
    layout->pills[REACH_TOP_BAR_PILL_POWER_CLOCK] =
        reach_top_bar_rect(left, 0.0f, power_clock_width, height);
    layout->now_playing = reach_top_bar_rect(now_playing_x, now_playing_top_inset,
                                             now_playing_width, now_playing_height);

    if (update_motions)
    {
        reach_top_bar_update_language(top_bar);
    }

    float right_edge = layout->bounds.width - edge_inset;
    float right = right_edge;
    float button_size = content_height * metrics.bar_button_scale;
    const float language_size = metrics.language_text_size * scale;
    const float language_padding = metrics.language_padding * scale;
    float language_width =
        top_bar->state.language_code[0] != 0
            ? reach_top_bar_text_advance(&ctx->text_measure, top_bar->state.language_code,
                                         language_size, metrics.language_text_weight) +
                  language_padding * 2.0f
            : 0.0f;
    float language_gap = language_width > 0.0f ? pill_gap : 0.0f;

    const int32_t transparent_battery =
        profile.background == REACH_TOP_BAR_BACKGROUND_TRANSPARENT ? 1 : 0;
    float battery_width =
        top_bar->state.battery_valid
            ? (transparent_battery ? metrics.battery_transparent_width : metrics.battery_width) *
                  scale
            : 0.0f;
    float battery_height =
        transparent_battery ? metrics.battery_transparent_height * scale : button_size;
    float battery_gap = battery_width > 0.0f ? pill_gap : 0.0f;

    const float stats_gap = metrics.stats_gap * scale;
    const float stats_group_gap = metrics.stats_group_gap * scale;
    reach_top_bar_stats_advances(top_bar, &ctx->text_measure, scale, top_bar->stats_advances,
                                 top_bar->stats_label_advances);
    float cpu_advance = top_bar->stats_advances[0];
    float memory_advance = top_bar->stats_advances[1];
    float download_advance = top_bar->stats_advances[2];
    float upload_advance = top_bar->stats_advances[3];
    float stats_width = 0.0f;
    int32_t show_stats = top_bar->state.stats_valid;
    if (show_stats)
    {
        stats_width = cpu_advance + stats_gap + memory_advance + stats_group_gap +
                      download_advance + stats_gap + upload_advance + pill_gap;
    }

    const float glyph_size = button_size * metrics.bar_button_glyph_scale;
    const float quick_settings_padding = metrics.quick_settings_padding * scale;
    const float quick_settings_content_gap = metrics.quick_settings_content_gap * scale;
    const float network_name_size = metrics.network_name_text_size * scale;
    float network_name_advance =
        reach_top_bar_text_advance(&ctx->text_measure, top_bar->state.network_name,
                                   network_name_size, metrics.network_name_text_weight);
    if (network_name_advance > metrics.network_name_max_width * scale)
    {
        network_name_advance = metrics.network_name_max_width * scale;
    }

    float quick_settings_content = glyph_size;
    if (network_name_advance > 0.0f)
    {
        quick_settings_content += quick_settings_content_gap + network_name_advance;
    }
    if (top_bar->state.bluetooth_icon_id != REACH_VECTOR_ICON_NONE)
    {
        quick_settings_content += quick_settings_content_gap + glyph_size;
    }
    const float volume_text_size = metrics.volume_text_size * scale;
    float volume_advance =
        top_bar->state.volume_valid
            ? reach_top_bar_text_advance(&ctx->text_measure, top_bar->state.volume_text,
                                         volume_text_size, metrics.volume_text_weight)
            : 0.0f;
    if (volume_advance > 0.0f)
    {
        quick_settings_content += quick_settings_content_gap + volume_advance;
    }
    float qs_target = quick_settings_padding * 2.0f + quick_settings_content;
    if (update_motions)
    {
        reach_top_bar_update_width_motion(
            top_bar, REACH_TOP_BAR_ANIM_QUICK_SETTINGS_WIDTH, &top_bar->quick_settings_target_width,
            qs_target, reach_motion_preset_spec(REACH_MOTION_PRESET_SNAPPY), now_seconds);
    }
    float quick_settings_button_width =
        use_sampled ? reach_top_bar_sampled_width(top_bar, REACH_TOP_BAR_ANIM_QUICK_SETTINGS_WIDTH,
                                                  qs_target)
                    : top_bar->motions[REACH_TOP_BAR_ANIM_QUICK_SETTINGS_WIDTH].to;

    float responsive_budget =
        layout->bounds.width - edge_inset * 2.0f - button_size - pill_gap * 3.0f;
    uint32_t shed_mask = 0;
    if (power_clock_width + quick_settings_button_width + stats_width + language_width +
            language_gap + battery_width + battery_gap + padding >
        responsive_budget)
    {
        shed_mask |= 1u << 0;
        show_stats = 0;
        stats_width = 0.0f;
        cpu_advance = 0.0f;
        memory_advance = 0.0f;
        download_advance = 0.0f;
        upload_advance = 0.0f;
    }
    if (power_clock_width + quick_settings_button_width + language_width + language_gap +
            battery_width + battery_gap + padding >
        responsive_budget)
    {
        shed_mask |= 1u << 1;
        network_name_advance = 0.0f;
        quick_settings_content = glyph_size;
        if (top_bar->state.bluetooth_icon_id != REACH_VECTOR_ICON_NONE)
        {
            quick_settings_content += quick_settings_content_gap + glyph_size;
        }
        if (volume_advance > 0.0f)
        {
            quick_settings_content += quick_settings_content_gap + volume_advance;
        }
        quick_settings_button_width = quick_settings_padding * 2.0f + quick_settings_content;
        top_bar->quick_settings_target_width = quick_settings_button_width;
        reach_motion_set(&top_bar->motions[REACH_TOP_BAR_ANIM_QUICK_SETTINGS_WIDTH],
                         quick_settings_button_width);
    }
    if (power_clock_width + quick_settings_button_width + language_width + language_gap +
            battery_width + battery_gap + padding >
        responsive_budget)
    {
        shed_mask |= 1u << 2;
        language_width = 0.0f;
        language_gap = 0.0f;
    }
    if (power_clock_width + quick_settings_button_width + battery_width + battery_gap + padding >
        responsive_budget)
    {
        shed_mask |= 1u << 3;
        volume_advance = 0.0f;
        quick_settings_content = glyph_size;
        if (top_bar->state.bluetooth_icon_id != REACH_VECTOR_ICON_NONE)
        {
            quick_settings_content += quick_settings_content_gap + glyph_size;
        }
        quick_settings_button_width = quick_settings_padding * 2.0f + quick_settings_content;
        top_bar->quick_settings_target_width = quick_settings_button_width;
        reach_motion_set(&top_bar->motions[REACH_TOP_BAR_ANIM_QUICK_SETTINGS_WIDTH],
                         quick_settings_button_width);
    }
    if (power_clock_width + quick_settings_button_width + battery_width + battery_gap + padding >
            responsive_budget &&
        now_playing_width > 0.0f)
    {
        shed_mask |= 1u << 4;
        power_clock_width = roundf(clock_x + clock_width + padding + border_thickness) - left;
        now_playing_width = 0.0f;
        top_bar->now_playing_target_width = 0.0f;
        reach_motion_set(&top_bar->motions[REACH_TOP_BAR_ANIM_NOW_PLAYING_WIDTH], 0.0f);
        layout->pills[REACH_TOP_BAR_PILL_POWER_CLOCK].width = power_clock_width;
        layout->now_playing = {};
    }
    if (power_clock_width + quick_settings_button_width + battery_width + battery_gap + padding >
        responsive_budget)
    {
        shed_mask |= 1u << 5;
        battery_width = 0.0f;
        battery_gap = 0.0f;
    }
    if (power_clock_width + quick_settings_button_width + padding > responsive_budget &&
        date_advance > 0.0f)
    {
        shed_mask |= 1u << 6;
        power_clock_width -= date_advance + clock_gap;
        date_advance = 0.0f;
        layout->pills[REACH_TOP_BAR_PILL_POWER_CLOCK].width = power_clock_width;
        layout->clock_date = {};
    }

    float quick_settings_width = border_thickness + section_gap * 0.5f + stats_width +
                                 language_width + language_gap + battery_width + battery_gap +
                                 quick_settings_button_width + padding;
    layout->pills[REACH_TOP_BAR_PILL_QUICK_SETTINGS] =
        reach_top_bar_rect(right - quick_settings_width, 0.0f, quick_settings_width, height);

    float cluster_x = layout->pills[REACH_TOP_BAR_PILL_QUICK_SETTINGS].x + section_gap * 0.5f;
    if (show_stats)
    {
        layout->stats_cpu = reach_top_bar_text_run(cluster_x, height, cpu_advance);
        cluster_x += cpu_advance + stats_gap;
        layout->stats_memory = reach_top_bar_text_run(cluster_x, height, memory_advance);
        cluster_x += memory_advance + stats_group_gap;
        layout->stats_download = reach_top_bar_text_run(cluster_x, height, download_advance);
        cluster_x += download_advance + stats_gap;
        layout->stats_upload = reach_top_bar_text_run(cluster_x, height, upload_advance);
        cluster_x += upload_advance + pill_gap;
    }
    if (language_width > 0.0f)
    {
        layout->language_button = reach_top_bar_rect(cluster_x, (height - button_size) * 0.5f,
                                                     language_width, button_size);
        cluster_x += language_width + language_gap;
    }
    if (battery_width > 0.0f)
    {
        layout->battery_button = reach_top_bar_rect(cluster_x, (height - battery_height) * 0.5f,
                                                    battery_width, battery_height);
        layout->battery_shell = layout->battery_button;
        cluster_x += battery_width + battery_gap;
    }
    layout->quick_settings_button = reach_top_bar_rect(cluster_x, (height - button_size) * 0.5f,
                                                       quick_settings_button_width, button_size);

    float glyph_y = (height - glyph_size) * 0.5f;
    float content_x = cluster_x + quick_settings_padding;
    layout->network_icon = reach_top_bar_rect(content_x, glyph_y, glyph_size, glyph_size);
    content_x += glyph_size;
    if (network_name_advance > 0.0f)
    {
        content_x += quick_settings_content_gap;
        layout->network_label = reach_top_bar_text_run(content_x, height, network_name_advance);
        content_x += network_name_advance;
    }
    if (top_bar->state.bluetooth_icon_id != REACH_VECTOR_ICON_NONE)
    {
        content_x += quick_settings_content_gap;
        layout->bluetooth_icon = reach_top_bar_rect(content_x, glyph_y, glyph_size, glyph_size);
        content_x += glyph_size;
    }
    if (volume_advance > 0.0f)
    {
        content_x += quick_settings_content_gap;
        layout->volume_label = reach_top_bar_text_run(content_x, height, volume_advance);
    }

    right = layout->pills[REACH_TOP_BAR_PILL_QUICK_SETTINGS].x;

    reach_top_bar_sync_tray_items(top_bar);
    const float tray_slot = content_height * metrics.tray_icon_scale;
    const float tray_gap = metrics.tray_icon_gap * scale;
    size_t tray_count = top_bar->state.tray_item_count;
    size_t tray_cells = tray_count + (top_bar->state.tray_overflow ? 1u : 0u);
    float tray_background_padding = tray_cells > 0 ? metrics.tray_background_padding * scale : 0.0f;
    const float tray_background_height = content_height * metrics.tray_background_scale;
    const float tray_background_top_inset = fmaxf(0.0f, (height - tray_background_height) * 0.5f);
    float tray_cells_span =
        tray_cells > 0 ? (float)tray_cells * tray_slot + (float)(tray_cells - 1) * tray_gap : 0.0f;

    const float tray_edge_inset = fmaxf(0.0f, tray_background_top_inset - border_thickness);

    float tray_target_width = border_thickness + tray_edge_inset + tray_background_padding * 2.0f +
                              tray_cells_span + section_gap * 0.5f;
    int32_t compact_tray = 0;
    float tray_available_width =
        right - (layout->pills[REACH_TOP_BAR_PILL_POWER_CLOCK].x +
                 layout->pills[REACH_TOP_BAR_PILL_POWER_CLOCK].width + pill_gap);
    if (tray_target_width > tray_available_width && top_bar->tray_order_count > 0)
    {
        tray_count = 0;
        tray_cells = 1;
        top_bar->state.tray_item_count = 0;
        top_bar->state.tray_overflow = 1;
        compact_tray = 1;
        tray_background_padding = metrics.tray_background_padding * scale;
        tray_cells_span = tray_slot;
        tray_target_width = border_thickness + tray_edge_inset + tray_background_padding * 2.0f +
                            tray_cells_span + section_gap * 0.5f;
    }
    if (update_motions)
    {
        reach_top_bar_update_width_motion(
            top_bar, REACH_TOP_BAR_ANIM_TRAY_WIDTH, &top_bar->tray_target_width, tray_target_width,
            reach_motion_preset_spec(REACH_MOTION_PRESET_SNAPPY), now_seconds);
    }
    float tray_width =
        use_sampled
            ? reach_top_bar_sampled_width(top_bar, REACH_TOP_BAR_ANIM_TRAY_WIDTH, tray_target_width)
            : top_bar->motions[REACH_TOP_BAR_ANIM_TRAY_WIDTH].to;
    if (compact_tray)
    {
        tray_width = tray_target_width;
        top_bar->tray_target_width = tray_target_width;
        reach_motion_set(&top_bar->motions[REACH_TOP_BAR_ANIM_TRAY_WIDTH], tray_target_width);
    }
    layout->pills[REACH_TOP_BAR_PILL_TRAY] =
        reach_top_bar_rect(right - tray_width, 0.0f, tray_width, height);

    float cells_left = layout->pills[REACH_TOP_BAR_PILL_TRAY].x + border_thickness +
                       tray_edge_inset + tray_background_padding;
    float tray_x = cells_left;
    float tray_y = (height - tray_slot) * 0.5f;
    layout->tray_icon_count = tray_count;
    for (size_t index = 0; index < tray_count; ++index)
    {
        layout->tray_icons[index] = reach_top_bar_rect(tray_x, tray_y, tray_slot, tray_slot);
        tray_x += tray_slot + tray_gap;
    }
    layout->tray_overflow_button = top_bar->state.tray_overflow
                                       ? reach_top_bar_rect(tray_x, tray_y, tray_slot, tray_slot)
                                       : reach_rect_f32{};
    reach_top_bar_tray_set_overflow_start(top_bar, top_bar->state.tray_item_count);

    if (tray_cells > 0)
    {
        layout->tray_background = reach_top_bar_rect(
            cells_left - tray_background_padding, tray_background_top_inset,
            tray_cells_span + tray_background_padding * 2.0f, tray_background_height);
    }

    if (update_motions)
    {
        reach_top_bar_update_current_app(top_bar);
    }

    const float slot_size = content_height * metrics.current_app_icon_scale;
    const float workspace_gap = metrics.workspace_gap * scale;
    reach_top_bar_workspace_layout workspace_layout =
        reach_top_bar_workspace_layout_for(top_bar, reach_top_bar_has_current_app_icon(top_bar));
    size_t slot_count = workspace_layout.slot_count;
    size_t active_slot = workspace_layout.active_slot;

    float current_app_target = 0.0f;
    if (slot_count > 0)
    {
        float slots_span = (float)slot_count * slot_size + (float)(slot_count - 1) * workspace_gap;
        current_app_target = border_thickness * 2.0f + padding * 2.0f + slots_span;
    }
    float current_app_left = layout->pills[REACH_TOP_BAR_PILL_POWER_CLOCK].x +
                             layout->pills[REACH_TOP_BAR_PILL_POWER_CLOCK].width + pill_gap;
    float current_app_right = layout->pills[REACH_TOP_BAR_PILL_TRAY].x - pill_gap;
    float current_app_available = current_app_right - current_app_left;
    if (current_app_available < 0.0f)
    {
        current_app_available = 0.0f;
    }
    int32_t ca_clamped = 0;
    if (current_app_target > current_app_available)
    {
        current_app_target = current_app_available;
        ca_clamped = 1;
    }
    float current_app_width = 0.0f;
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
        top_bar->current_app_target_width = current_app_target;
        reach_motion_set(&top_bar->motions[REACH_TOP_BAR_ANIM_CURRENT_APP_WIDTH],
                         current_app_target);
        current_app_width = current_app_target;
    }
    else
    {
        if (update_motions)
        {
            reach_top_bar_update_width_motion(
                top_bar, REACH_TOP_BAR_ANIM_CURRENT_APP_WIDTH, &top_bar->current_app_target_width,
                current_app_target, reach_motion_preset_spec(REACH_MOTION_PRESET_SMOOTH),
                now_seconds);
        }
        current_app_width =
            use_sampled ? reach_top_bar_sampled_width(top_bar, REACH_TOP_BAR_ANIM_CURRENT_APP_WIDTH,
                                                      current_app_target)
                        : top_bar->motions[REACH_TOP_BAR_ANIM_CURRENT_APP_WIDTH].to;
    }
    if (current_app_width > current_app_available)
    {
        current_app_width = current_app_available;
        ca_clamped = 1;
    }
    float current_app_x = (layout->bounds.width - current_app_width) * 0.5f;
    if (current_app_x < current_app_left)
    {
        current_app_x = current_app_left;
        ca_clamped = 1;
    }
    if (current_app_x + current_app_width > current_app_right)
    {
        current_app_x = current_app_right - current_app_width;
        ca_clamped = 1;
    }
    layout->pills[REACH_TOP_BAR_PILL_CURRENT_APP] =
        reach_top_bar_rect(current_app_x, 0.0f, current_app_width, height);
    layout->workspace_slot_count = slot_count;
    layout->active_workspace_slot = active_slot;
    if (slot_count > 0)
    {
        float row_span = (float)slot_count * slot_size + (float)(slot_count - 1) * workspace_gap;
        reach_rect_f32 pill = layout->pills[REACH_TOP_BAR_PILL_CURRENT_APP];
        float row_x = pill.x + (pill.width - row_span) * 0.5f;
        float slot_y = (height - slot_size) * 0.5f;
        for (size_t index = 0; index < slot_count; ++index)
        {
            layout->workspace_ids[index] = workspace_layout.ids[index];
            layout->workspace_slots[index] = reach_top_bar_rect(
                row_x + (float)index * (slot_size + workspace_gap), slot_y, slot_size, slot_size);
        }
    }

    for (size_t index = 0; index < REACH_TOP_BAR_PILL_COUNT; ++index)
    {
        layout->pill_visible[index] = layout->pills[index].width > 0.0f ? 1 : 0;
    }

    info->shed_mask = shed_mask;
    info->compact_tray = compact_tray;
    info->current_app_clamped = ca_clamped;
    info->responsive_budget = responsive_budget;
    info->left = left;
    info->right_edge = right_edge;
    info->pill_gap = pill_gap;
    info->padding = padding;
    info->border_thickness = border_thickness;
    info->section_gap = section_gap;
    info->now_playing_x = now_playing_x;
    info->now_playing_right_padding = now_playing_right_padding;
    info->stats_width = stats_width;
    info->language_width = language_width;
    info->language_gap = language_gap;
    info->battery_width = battery_width;
    info->battery_gap = battery_gap;
    info->tray_target_width = tray_target_width;
    info->end_np_w = now_playing_width;
    info->end_qs_w = quick_settings_button_width;
    info->end_tray_w = tray_width;
    info->end_ca_w = current_app_width;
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

    const float end_pc_w = end_layout->pills[REACH_TOP_BAR_PILL_POWER_CLOCK].width;
    const float end_qs_pill_w = end_layout->pills[REACH_TOP_BAR_PILL_QUICK_SETTINGS].width;
    const float max_pc_w = end_pc_w + fmaxf(0.0f, np_max - info->end_np_w);
    const float max_qs_pill_w = end_qs_pill_w + fmaxf(0.0f, qs_max - info->end_qs_w);
    const float max_tray_w = fmaxf(info->end_tray_w, tray_max);
    const float max_right_w = max_qs_pill_w + max_tray_w;

    if (max_pc_w + fmaxf(info->end_qs_w, qs_max) + info->stats_width + info->language_width +
            info->language_gap + info->battery_width + info->battery_gap + info->padding >
        info->responsive_budget)
    {
        return 0;
    }
    if (info->tray_target_width >
        (info->right_edge - max_qs_pill_w) - (info->left + max_pc_w + info->pill_gap))
    {
        return 0;
    }
    if (info->slot_count > 0)
    {
        const float max_ca = fmaxf(info->end_ca_w, ca_max);
        const float max_ca_left = info->left + max_pc_w + info->pill_gap;
        const float min_ca_right = info->right_edge - max_right_w - info->pill_gap;
        if ((end_layout->bounds.width - max_ca) * 0.5f < max_ca_left ||
            (end_layout->bounds.width + max_ca) * 0.5f > min_ca_right)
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

    const float height = end_layout->bounds.height;
    if (np_active)
    {
        gpu.power_clock_active = 1;
        push_deadline(np_m);
        reach_motion_set(&gpu.power_clock_pill.x, info->left);
        reach_motion_set(&gpu.power_clock_pill.y, 0.0f);
        gpu.power_clock_pill.width = reach_motion_affine(&np_m, 1.0f, end_pc_w - info->end_np_w);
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
        const reach_rect_f32 end_tray_pill = end_layout->pills[REACH_TOP_BAR_PILL_TRAY];
        const reach_rect_f32 end_qs_pill = end_layout->pills[REACH_TOP_BAR_PILL_QUICK_SETTINGS];
        const reach_rect_f32 end_right_pill =
            end_layout->pill_visible[REACH_TOP_BAR_PILL_TRAY]
                ? reach_top_bar_rect(end_tray_pill.x, 0.0f,
                                     end_qs_pill.x + end_qs_pill.width - end_tray_pill.x, height)
                : end_qs_pill;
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
    bar_request.can_hide = request->auto_hide_active &&
                           reach_bar_trespass_cache_query(
                               &top_bar->trespass, request->shown_bounds, request->monitor_bounds,
                               request->protected_clearance, request->excluded_window,
                               reach_top_bar_query_trespass, top_bar);

    int32_t was_target_hidden = top_bar->state.visibility.target_hidden;
    reach_bar_visibility_result result = reach_bar_update_visibility(
        &top_bar->state.visibility, &top_bar->motions[REACH_TOP_BAR_ANIM_Y], &bar_request);
    result.redraw = was_target_hidden != top_bar->state.visibility.target_hidden;
    if (result.redraw)
    {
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
    reach_top_bar_sync_wallpaper_tone_visibility(top_bar);
    reach_top_bar_window_push_release(top_bar->window_push);
    reach_top_bar_invalidate_trespass(top_bar);
    reach_top_bar_now_playing_reset(top_bar->now_playing_subfeature);
    reach_pressable_feedback_style feedback = reach_top_bar_pressable_feedback(top_bar);
    reach_pressable_reset(&top_bar->state.pressable, &feedback);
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
    reach_top_bar_sync_wallpaper_tone_visibility(top_bar);
    reach_top_bar_window_push_release(top_bar->window_push);
    reach_top_bar_invalidate_trespass(top_bar);
    reach_pressable_feedback_style feedback = reach_top_bar_pressable_feedback(top_bar);
    reach_pressable_reset(&top_bar->state.pressable, &feedback);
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
