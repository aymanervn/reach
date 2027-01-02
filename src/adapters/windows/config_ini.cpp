#include "reach/adapters/windows/config_adapters.h"
#include "windows_messages_internal.h"
#include "application_resolver_internal.h"
#include "shortcut_win32.h"
#include "utf16_file_internal.h"

#include "reach/core/theme.h"
#include "reach/ports/config_store.h"
#include "reach/protocol/version.h"

#include <windows.h>
#include <shlwapi.h>

#include <math.h>
#include <stdio.h>
#include <wchar.h>
#include <new>
#include <string>

#define REACH_CONFIG_VERSION_WIDE_INNER(text) L##text
#define REACH_CONFIG_VERSION_WIDE(text) REACH_CONFIG_VERSION_WIDE_INNER(text)

struct reach_config_store
{
    uint16_t path[260];
    HANDLE transaction_mutex;
};

static uint64_t reach_config_path_hash(const uint16_t *path)
{
    uint64_t hash = 1469598103934665603ull;
    for (size_t index = 0; path != nullptr && path[index] != 0; ++index)
    {
        uint16_t value = path[index];
        if (value >= 'A' && value <= 'Z')
        {
            value = (uint16_t)(value + ('a' - 'A'));
        }
        hash ^= value;
        hash *= 1099511628211ull;
    }
    return hash;
}

static reach_result reach_config_store_begin_transaction(reach_config_store *store)
{
    if (store == nullptr || store->transaction_mutex == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }
    DWORD wait = WaitForSingleObject(store->transaction_mutex, INFINITE);
    return wait == WAIT_OBJECT_0 || wait == WAIT_ABANDONED ? REACH_OK : REACH_ERROR;
}

static void reach_config_store_end_transaction(reach_config_store *store)
{
    if (store != nullptr && store->transaction_mutex != nullptr)
    {
        ReleaseMutex(store->transaction_mutex);
    }
}

static void reach_config_resolve_path(reach_config_store *store, uint16_t *path, size_t path_count)
{
    if (store == nullptr || path == nullptr || path_count == 0 || path[0] == 0)
    {
        return;
    }

    wchar_t *path_w = reinterpret_cast<wchar_t *>(path);
    if (!PathIsRelativeW(path_w))
    {
        return;
    }

    wchar_t base[260] = {};
    reach_copy_utf16(reinterpret_cast<uint16_t *>(base), 260, store->path);
    if (!PathRemoveFileSpecW(base))
    {
        return;
    }
    if (!PathAppendW(base, path_w))
    {
        return;
    }
    reach_copy_utf16(path, path_count, reinterpret_cast<const uint16_t *>(base));
}

static void reach_config_resolve_wallpaper_paths(reach_config_store *store,
                                                 reach_config_snapshot *snapshot)
{
    if (store == nullptr || snapshot == nullptr)
    {
        return;
    }

    reach_config_resolve_path(store, snapshot->wallpaper_path, 260);
    for (size_t index = 0; index < REACH_MAX_WALLPAPER_MONITORS; ++index)
    {
        reach_config_resolve_path(store, snapshot->monitor_wallpaper_paths[index], 260);
    }
}

static reach_wallpaper_look reach_config_load_wallpaper_look(const wchar_t *section,
                                                             const wchar_t *path)
{
    reach_wallpaper_look look = {REACH_WALLPAPER_FIT_FILL, REACH_WALLPAPER_COLOR_DEFAULT};
    wchar_t text[16] = {};
    (void)GetPrivateProfileStringW(section, L"size", L"fill", text, 16, path);
    if (lstrcmpiW(text, L"fit") == 0)
    {
        look.fit = REACH_WALLPAPER_FIT_WHOLE;
    }
    else if (lstrcmpiW(text, L"center") == 0)
    {
        look.fit = REACH_WALLPAPER_FIT_CENTER;
    }
    (void)GetPrivateProfileStringW(section, L"color", L"", text, 16, path);
    bool valid_hex = text[6] == 0;
    for (size_t index = 0; valid_hex && index < 6; ++index)
    {
        valid_hex = iswxdigit(text[index]) != 0;
    }
    if (valid_hex)
    {
        wchar_t *end = nullptr;
        const unsigned long color = wcstoul(text, &end, 16);
        if (end == text + 6 && *end == 0)
        {
            look.color = (uint32_t)color;
        }
    }
    return look;
}

static void reach_config_append_wallpaper_look(std::wstring *text, const reach_wallpaper_look *look)
{
    wchar_t color[8] = {};
    swprintf_s(color, L"%06X", (unsigned)(look->color & 0xFFFFFFu));
    text->append(L"\r\nsize=");
    text->append(look->fit == REACH_WALLPAPER_FIT_WHOLE    ? L"fit"
                 : look->fit == REACH_WALLPAPER_FIT_CENTER ? L"center"
                                                           : L"fill");
    text->append(L"\r\ncolor=");
    text->append(color);
}

static int32_t reach_config_path_has_extension(const uint16_t *path, const wchar_t *extension)
{
    return path != nullptr && path[0] != 0 &&
           lstrcmpiW(PathFindExtensionW(reinterpret_cast<const wchar_t *>(path)), extension) == 0;
}

static int32_t reach_config_path_is_shell(const uint16_t *path)
{
    return path != nullptr && StrCmpNIW(reinterpret_cast<const wchar_t *>(path), L"shell:", 6) == 0;
}

void reach_windows_resolve_pinned_shortcut(reach_application *application)
{
    if (!application || application->launch.kind != REACH_APPLICATION_LAUNCH_SHORTCUT ||
        application->launch.path[0] == 0)
    {
        return;
    }

    reach_windows_shortcut_info shortcut = {};
    const wchar_t *shortcut_path = reinterpret_cast<const wchar_t *>(application->launch.path);
    if (reach_windows_read_shortcut(shortcut_path, &shortcut))
    {
        if (!application->identity.app_user_model_id[0] && shortcut.app_user_model_id[0])
            reach_copy_utf16(application->identity.app_user_model_id, 260,
                             reinterpret_cast<const uint16_t *>(shortcut.app_user_model_id));
        (void)reach_application_identity_add_runtime_path(
            &application->identity, reinterpret_cast<const uint16_t *>(shortcut.target_path));
        if (application->launch.arguments[0] == 0)
        {
            (void)reach_copy_utf16(application->launch.arguments, 260,
                                   reinterpret_cast<const uint16_t *>(shortcut.arguments));
        }
    }
    if (application->icon_ref[0] == 0)
    {
        (void)reach_copy_utf16(application->icon_ref, 260, application->launch.path);
    }
}

static const float REACH_CONFIG_FRACTION_UNIT = 1000000.0f;

static void reach_config_read_text(const wchar_t *section, const wchar_t *key, uint16_t *out,
                                   DWORD capacity, const wchar_t *path)
{
    (void)GetPrivateProfileStringW(section, key, L"", reinterpret_cast<wchar_t *>(out), capacity,
                                   path);
}

static uint32_t reach_config_read_u32(const wchar_t *section, const wchar_t *key,
                                      const wchar_t *path)
{
    wchar_t text[16] = {};
    (void)GetPrivateProfileStringW(section, key, L"0", text, 16, path);
    return (uint32_t)wcstoul(text, nullptr, 10);
}

static int32_t reach_config_read_snap_layout(const wchar_t *section, const wchar_t *path,
                                             reach_snap_layout *out_layout)
{
    reach_snap_layout layout = {};
    layout.rows_first = reach_config_read_u32(section, L"rows_first", path) != 0;
    for (uint32_t track = 0; track < REACH_SNAP_LAYOUT_MAX_TRACKS; ++track)
    {
        wchar_t key[16] = {};
        swprintf_s(key, L"track.%u", track);
        wchar_t text[96] = {};
        (void)GetPrivateProfileStringW(section, key, L"", text, 96, path);
        if (text[0] == 0)
        {
            break;
        }
        wchar_t *cursor = text;
        reach_snap_track *item = &layout.tracks[layout.track_count++];
        item->end = (float)wcstoul(cursor, &cursor, 10) / REACH_CONFIG_FRACTION_UNIT;
        while (*cursor != 0 && item->cell_count < REACH_SNAP_LAYOUT_MAX_CELLS)
        {
            item->cell_ends[item->cell_count++] =
                (float)wcstoul(cursor, &cursor, 10) / REACH_CONFIG_FRACTION_UNIT;
        }
    }
    *out_layout = layout;
    return reach_snap_layout_valid(&layout);
}

static void reach_config_append_field(std::wstring *text, const wchar_t *key, const uint16_t *value)
{
    text->append(L"\r\n");
    text->append(key);
    text->append(L"=");
    text->append(reinterpret_cast<const wchar_t *>(value));
}

static void reach_config_append_number(std::wstring *text, const wchar_t *key, uint32_t value)
{
    text->append(L"\r\n");
    text->append(key);
    text->append(L"=");
    text->append(std::to_wstring(value));
}

static void reach_config_append_snap_layout(std::wstring *text, const reach_snap_layout *layout)
{
    reach_config_append_number(text, L"rows_first", layout->rows_first ? 1 : 0);
    for (uint32_t track = 0; track < layout->track_count; ++track)
    {
        const reach_snap_track *item = &layout->tracks[track];
        text->append(L"\r\ntrack.");
        text->append(std::to_wstring(track));
        text->append(L"=");
        text->append(std::to_wstring(lroundf(item->end * REACH_CONFIG_FRACTION_UNIT)));
        for (uint32_t cell = 0; cell < item->cell_count; ++cell)
        {
            text->append(L" ");
            text->append(
                std::to_wstring(lroundf(item->cell_ends[cell] * REACH_CONFIG_FRACTION_UNIT)));
        }
    }
}

static void reach_config_load_saved_layouts(reach_config_snapshot *snapshot, const wchar_t *path)
{
    for (size_t index = 0; index < REACH_MAX_SAVED_LAYOUTS; ++index)
    {
        wchar_t section[32] = {};
        swprintf_s(section, L"layout.%u", (unsigned)index);
        reach_saved_layout *layout = &snapshot->saved_layouts[snapshot->saved_layout_count];
        *layout = {};
        layout->id = reach_config_read_u32(section, L"id", path);
        if (layout->id == 0)
        {
            return;
        }
        layout->monitor = reach_config_read_u32(section, L"monitor", path);
        if (!reach_config_read_snap_layout(section, path, &layout->layout))
        {
            *layout = {};
            continue;
        }
        for (size_t spot = 0; spot < reach_snap_layout_spot_count(&layout->layout); ++spot)
        {
            wchar_t spot_section[40] = {};
            swprintf_s(spot_section, L"%ls.spot.%u", section, (unsigned)spot);
            reach_saved_layout_spot *item = &layout->spots[spot];
            reach_config_read_text(spot_section, L"app_user_model_id", item->app.app_user_model_id,
                                   260, path);
            reach_config_read_text(spot_section, L"runtime_path", item->app.runtime_path, 260,
                                   path);
            item->launch.kind = (reach_application_launch_kind)reach_config_read_u32(
                spot_section, L"launch_kind", path);
            reach_config_read_text(spot_section, L"launch_path", item->launch.path, 260, path);
            reach_config_read_text(spot_section, L"arguments", item->launch.arguments, 260, path);
            reach_config_read_text(spot_section, L"icon", item->icon_ref, 260, path);
            reach_config_read_text(spot_section, L"name", item->name,
                                   REACH_SAVED_LAYOUT_NAME_CAPACITY, path);
        }
        ++snapshot->saved_layout_count;
    }
}

static void reach_config_load_window_places(reach_config_snapshot *snapshot, const wchar_t *path)
{
    for (size_t index = 0; index < REACH_MAX_WINDOW_PLACES; ++index)
    {
        wchar_t section[32] = {};
        swprintf_s(section, L"window_place.%u", (unsigned)index);
        reach_window_place *place = &snapshot->window_places[snapshot->window_place_count];
        *place = {};
        place->monitor = reach_config_read_u32(section, L"monitor", path);
        if (place->monitor == 0)
        {
            return;
        }
        reach_config_read_text(section, L"app_user_model_id", place->app.app_user_model_id, 260,
                               path);
        reach_config_read_text(section, L"runtime_path", place->app.runtime_path, 260, path);
        place->spot = reach_config_read_u32(section, L"spot", path);
        if (!reach_config_read_snap_layout(section, path, &place->layout) ||
            place->spot >= reach_snap_layout_spot_count(&place->layout))
        {
            *place = {};
            continue;
        }
        ++snapshot->window_place_count;
    }
}

static void reach_config_append_saved_layouts(std::wstring *text,
                                              const reach_config_snapshot *snapshot)
{
    for (size_t index = 0; index < snapshot->saved_layout_count; ++index)
    {
        const reach_saved_layout *layout = &snapshot->saved_layouts[index];
        const std::wstring section = L"layout." + std::to_wstring(index);
        text->append(L"\r\n[" + section + L"]");
        reach_config_append_number(text, L"id", layout->id);
        reach_config_append_number(text, L"monitor", layout->monitor);
        reach_config_append_snap_layout(text, &layout->layout);
        text->append(L"\r\n");
        for (size_t spot = 0; spot < reach_snap_layout_spot_count(&layout->layout); ++spot)
        {
            const reach_saved_layout_spot *item = &layout->spots[spot];
            text->append(L"\r\n[" + section + L".spot." + std::to_wstring(spot) + L"]");
            reach_config_append_field(text, L"name", item->name);
            reach_config_append_field(text, L"app_user_model_id", item->app.app_user_model_id);
            reach_config_append_field(text, L"runtime_path", item->app.runtime_path);
            reach_config_append_number(text, L"launch_kind", (uint32_t)item->launch.kind);
            reach_config_append_field(text, L"launch_path", item->launch.path);
            reach_config_append_field(text, L"arguments", item->launch.arguments);
            reach_config_append_field(text, L"icon", item->icon_ref);
            text->append(L"\r\n");
        }
    }
}

static void reach_config_append_window_places(std::wstring *text,
                                              const reach_config_snapshot *snapshot)
{
    for (size_t index = 0; index < snapshot->window_place_count; ++index)
    {
        const reach_window_place *place = &snapshot->window_places[index];
        text->append(L"\r\n[window_place." + std::to_wstring(index) + L"]");
        reach_config_append_number(text, L"monitor", place->monitor);
        reach_config_append_field(text, L"app_user_model_id", place->app.app_user_model_id);
        reach_config_append_field(text, L"runtime_path", place->app.runtime_path);
        reach_config_append_number(text, L"spot", place->spot);
        reach_config_append_snap_layout(text, &place->layout);
        text->append(L"\r\n");
    }
}

static reach_result reach_config_store_load(reach_config_store *store,
                                            reach_config_snapshot *out_snapshot)
{
    REACH_ASSERT(store != nullptr);
    REACH_ASSERT(out_snapshot != nullptr);
    if (store == nullptr || out_snapshot == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }

    memset(out_snapshot, 0, sizeof(*out_snapshot));
    const wchar_t *path = reinterpret_cast<const wchar_t *>(store->path);
    GetPrivateProfileStringW(L"reach", L"version", L"",
                             reinterpret_cast<wchar_t *>(out_snapshot->version), 32, path);
    out_snapshot->dock_height = (float)GetPrivateProfileIntW(L"dock", L"height", 64, path);
    const uint32_t saved_widgets = (uint32_t)GetPrivateProfileIntW(
        L"widgets", L"enabled", REACH_DESKTOP_WIDGET_DEFAULT_INI_MASK, path);
    const uint32_t saved_glass = (uint32_t)GetPrivateProfileIntW(L"widgets", L"glass", -1, path);
    out_snapshot->widgets_free_size =
        (int32_t)GetPrivateProfileIntW(L"widgets", L"free_size", 0, path) != 0;
    for (size_t index = 0; index < REACH_MAX_DESKTOP_WIDGETS; ++index)
    {
        const size_t slot = reach_widget_definition_at(index)->ini_slot;
        if ((saved_widgets & (1u << slot)) != 0)
        {
            out_snapshot->desktop_widgets |= 1u << index;
        }
        if ((saved_glass & (1u << slot)) != 0)
        {
            out_snapshot->glass_widgets |= 1u << index;
        }
        wchar_t section[24] = {};
        swprintf_s(section, L"widget_%zu", slot);
        auto &placement = out_snapshot->widget_placements[index];
        placement.x = (int32_t)GetPrivateProfileIntW(section, L"x", -1, path);
        placement.y = (int32_t)GetPrivateProfileIntW(section, L"y", -1, path);
        placement.width = (int32_t)GetPrivateProfileIntW(section, L"width", 0, path);
        placement.height = (int32_t)GetPrivateProfileIntW(section, L"height", 0, path);
    }

    int32_t dock_size =
        (int32_t)GetPrivateProfileIntW(L"dock", L"size", REACH_CONFIG_DOCK_SIZE_DEFAULT, path);
    out_snapshot->dock_size =
        dock_size < REACH_CONFIG_DOCK_SIZE_MIN
            ? REACH_CONFIG_DOCK_SIZE_MIN
            : (dock_size > REACH_CONFIG_DOCK_SIZE_MAX ? REACH_CONFIG_DOCK_SIZE_MAX : dock_size);
    out_snapshot->dock_auto_hide =
        (int32_t)GetPrivateProfileIntW(L"dock", L"auto_hide", 1, path) != 0;
    out_snapshot->dock_recycle_bin =
        (int32_t)GetPrivateProfileIntW(L"dock", L"recycle_bin", 1, path) != 0;
    wchar_t dock_position[16] = {};
    (void)GetPrivateProfileStringW(L"dock", L"position", L"bottom", dock_position, 16, path);
    out_snapshot->dock_position =
        lstrcmpiW(dock_position, L"left") == 0
            ? REACH_CONFIG_DOCK_POSITION_LEFT
            : (lstrcmpiW(dock_position, L"right") == 0 ? REACH_CONFIG_DOCK_POSITION_RIGHT
                                                       : REACH_CONFIG_DOCK_POSITION_BOTTOM);
    out_snapshot->desktop_icons =
        (int32_t)GetPrivateProfileIntW(L"desktop", L"icons", 1, path) != 0;
    const int32_t icon_size = (int32_t)GetPrivateProfileIntW(
        L"desktop", L"icon_size", REACH_CONFIG_DESKTOP_ICON_SIZE_MEDIUM, path);
    out_snapshot->desktop_icon_size = icon_size == REACH_CONFIG_DESKTOP_ICON_SIZE_SMALL ||
                                              icon_size == REACH_CONFIG_DESKTOP_ICON_SIZE_LARGE
                                          ? icon_size
                                          : REACH_CONFIG_DESKTOP_ICON_SIZE_MEDIUM;
    wchar_t icons_side[16] = {};
    (void)GetPrivateProfileStringW(L"desktop", L"icons_side", L"right", icons_side, 16, path);
    out_snapshot->desktop_icons_side = lstrcmpiW(icons_side, L"left") == 0
                                           ? REACH_CONFIG_DESKTOP_ICONS_SIDE_LEFT
                                           : REACH_CONFIG_DESKTOP_ICONS_SIDE_RIGHT;
    int32_t top_bar_style = (int32_t)GetPrivateProfileIntW(
        L"top_bar", L"style", REACH_CONFIG_TOP_BAR_STYLE_TRANSPARENT, path);
    out_snapshot->top_bar_style = top_bar_style >= REACH_CONFIG_TOP_BAR_STYLE_SPLIT &&
                                          top_bar_style <= REACH_CONFIG_TOP_BAR_STYLE_TRANSPARENT
                                      ? (reach_config_top_bar_style)top_bar_style
                                      : REACH_CONFIG_TOP_BAR_STYLE_TRANSPARENT;
    int32_t top_bar_mode =
        (int32_t)GetPrivateProfileIntW(L"top_bar", L"mode", REACH_CONFIG_TOP_BAR_MODE_STATIC, path);
    out_snapshot->top_bar_mode = top_bar_mode >= REACH_CONFIG_TOP_BAR_MODE_DYNAMIC &&
                                         top_bar_mode <= REACH_CONFIG_TOP_BAR_MODE_STATIC
                                     ? (reach_config_top_bar_mode)top_bar_mode
                                     : REACH_CONFIG_TOP_BAR_MODE_STATIC;
    out_snapshot->top_bar_overlay =
        GetPrivateProfileIntW(L"top_bar", L"overlay", 0, path) != 0 ? 1 : 0;
    out_snapshot->do_not_disturb =
        GetPrivateProfileIntW(L"notifications", L"do_not_disturb", 0, path) != 0 ? 1 : 0;
    wchar_t notification_sound[32] = {};
    (void)GetPrivateProfileStringW(L"notifications", L"sound", L"windows", notification_sound, 32,
                                   path);
    wchar_t notification_sound_path[260] = {};
    (void)GetPrivateProfileStringW(L"notifications", L"sound_path", L"", notification_sound_path,
                                   260, path);
    reach_copy_utf16(out_snapshot->notification_sound_path, 260,
                     reinterpret_cast<const uint16_t *>(notification_sound_path));
    out_snapshot->notification_sound = REACH_CONFIG_NOTIFICATION_SOUND_WINDOWS;
    if (lstrcmpiW(notification_sound, L"none") == 0)
    {
        out_snapshot->notification_sound = REACH_CONFIG_NOTIFICATION_SOUND_NONE;
    }
    else if (lstrcmpiW(notification_sound, L"custom") == 0 && notification_sound_path[0] != 0)
    {
        out_snapshot->notification_sound = REACH_CONFIG_NOTIFICATION_SOUND_CUSTOM;
    }
    wchar_t transparent_text[32] = {};
    (void)GetPrivateProfileStringW(L"top_bar", L"transparent_text", L"auto", transparent_text, 32,
                                   path);
    if (lstrcmpiW(transparent_text, L"light") == 0)
    {
        out_snapshot->top_bar_transparent_text = REACH_CONFIG_TOP_BAR_TRANSPARENT_TEXT_LIGHT;
    }
    else if (lstrcmpiW(transparent_text, L"dark") == 0)
    {
        out_snapshot->top_bar_transparent_text = REACH_CONFIG_TOP_BAR_TRANSPARENT_TEXT_DARK;
    }
    else
    {
        out_snapshot->top_bar_transparent_text = REACH_CONFIG_TOP_BAR_TRANSPARENT_TEXT_AUTO;
    }
    wchar_t now_playing_target[260] = {};
    (void)GetPrivateProfileStringW(L"top_bar", L"now_playing_target", L"last", now_playing_target,
                                   260, path);
    if (now_playing_target[0] == 0)
    {
        reach_copy_utf16(out_snapshot->top_bar_now_playing_target, 260, (const uint16_t *)L"last");
    }
    else
    {
        reach_copy_utf16(out_snapshot->top_bar_now_playing_target, 260,
                         reinterpret_cast<const uint16_t *>(now_playing_target));
    }
    out_snapshot->power_screen_off_minutes =
        (int32_t)GetPrivateProfileIntW(L"power", L"screen_off_minutes", 10, path);
    out_snapshot->power_sleep_minutes =
        (int32_t)GetPrivateProfileIntW(L"power", L"sleep_minutes", 30, path);
    out_snapshot->power_lock_minutes =
        (int32_t)GetPrivateProfileIntW(L"power", L"lock_minutes", 15, path);
    out_snapshot->power_shutdown_minutes =
        (int32_t)GetPrivateProfileIntW(L"power", L"shutdown_minutes", 0, path);
    out_snapshot->power_restart_minutes =
        (int32_t)GetPrivateProfileIntW(L"power", L"restart_minutes", 0, path);
    out_snapshot->power_sleep_wait_apps =
        (int32_t)GetPrivateProfileIntW(L"power", L"sleep_wait_apps", 1, path) != 0;
    out_snapshot->power_shutdown_wait_apps =
        (int32_t)GetPrivateProfileIntW(L"power", L"shutdown_wait_apps", 0, path) != 0;
    out_snapshot->power_restart_wait_apps =
        (int32_t)GetPrivateProfileIntW(L"power", L"restart_wait_apps", 1, path) != 0;
    out_snapshot->high_refresh_rate =
        (int32_t)GetPrivateProfileIntW(L"display", L"high_refresh_rate", 1, path) != 0;
    out_snapshot->bundled_font =
        (int32_t)GetPrivateProfileIntW(L"display", L"bundled_font", 0, path) != 0;
    out_snapshot->light_theme =
        (int32_t)GetPrivateProfileIntW(L"display", L"light_theme", 0, path) != 0;
    out_snapshot->accent_preset = reach_accent_preset_clamp(
        (int32_t)GetPrivateProfileIntW(L"display", L"accent", REACH_ACCENT_PRESET_DEFAULT, path));
    out_snapshot->glass.enabled = GetPrivateProfileIntW(L"display", L"glass_enabled", 1, path) != 0;
    int32_t glass_intensity = (int32_t)GetPrivateProfileIntW(L"display", L"glass_intensity",
                                                             REACH_GLASS_INTENSITY_DEFAULT, path);
    out_snapshot->glass.intensity =
        glass_intensity < 0
            ? 0
            : (glass_intensity > REACH_GLASS_INTENSITY_MAX ? REACH_GLASS_INTENSITY_MAX
                                                           : glass_intensity);
    out_snapshot->night_light =
        (int32_t)GetPrivateProfileIntW(L"display", L"night_light", 0, path) != 0;
    int32_t night_light_kelvin = (int32_t)GetPrivateProfileIntW(
        L"display", L"night_light_kelvin", REACH_CONFIG_NIGHT_LIGHT_KELVIN_DEFAULT, path);
    out_snapshot->night_light_kelvin =
        night_light_kelvin < REACH_CONFIG_NIGHT_LIGHT_KELVIN_MIN
            ? REACH_CONFIG_NIGHT_LIGHT_KELVIN_MIN
            : (night_light_kelvin > REACH_CONFIG_NIGHT_LIGHT_KELVIN_MAX
                   ? REACH_CONFIG_NIGHT_LIGHT_KELVIN_MAX
                   : night_light_kelvin);
    out_snapshot->night_light_schedule.enabled =
        (int32_t)GetPrivateProfileIntW(L"display", L"night_light_schedule", 0, path) != 0;
    int32_t night_light_from = (int32_t)GetPrivateProfileIntW(
        L"display", L"night_light_from", REACH_CONFIG_NIGHT_LIGHT_FROM_DEFAULT, path);
    out_snapshot->night_light_schedule.from_minute =
        night_light_from >= 0 && night_light_from < REACH_CONFIG_MINUTES_PER_DAY
            ? night_light_from
            : REACH_CONFIG_NIGHT_LIGHT_FROM_DEFAULT;
    int32_t night_light_to = (int32_t)GetPrivateProfileIntW(
        L"display", L"night_light_to", REACH_CONFIG_NIGHT_LIGHT_TO_DEFAULT, path);
    out_snapshot->night_light_schedule.to_minute =
        night_light_to >= 0 && night_light_to < REACH_CONFIG_MINUTES_PER_DAY
            ? night_light_to
            : REACH_CONFIG_NIGHT_LIGHT_TO_DEFAULT;
    out_snapshot->night_light_next_change =
        (int32_t)GetPrivateProfileIntW(L"display", L"night_light_next_change", 0, path);
    int32_t windows_system_theme =
        (int32_t)GetPrivateProfileIntW(L"display", L"windows_system_theme", 0, path);
    out_snapshot->windows_system_theme = windows_system_theme >= REACH_CONFIG_THEME_FOLLOW_REACH &&
                                                 windows_system_theme <= REACH_CONFIG_THEME_DARK
                                             ? (reach_config_theme_preference)windows_system_theme
                                             : REACH_CONFIG_THEME_FOLLOW_REACH;
    int32_t windows_app_theme =
        (int32_t)GetPrivateProfileIntW(L"display", L"windows_app_theme", 0, path);
    out_snapshot->windows_app_theme = windows_app_theme >= REACH_CONFIG_THEME_FOLLOW_REACH &&
                                              windows_app_theme <= REACH_CONFIG_THEME_DARK
                                          ? (reach_config_theme_preference)windows_app_theme
                                          : REACH_CONFIG_THEME_FOLLOW_REACH;
    out_snapshot->stage_animation_ms =
        (int32_t)GetPrivateProfileIntW(L"stage", L"animation_ms", 300, path);
    GetPrivateProfileStringW(L"wallpaper", L"path", L"",
                             reinterpret_cast<wchar_t *>(out_snapshot->wallpaper_path), 260, path);
    out_snapshot->wallpaper_look = reach_config_load_wallpaper_look(L"wallpaper", path);
    for (size_t index = 0; index < REACH_MAX_WALLPAPER_MONITORS; ++index)
    {
        wchar_t section[48] = {};
        swprintf_s(section, L"wallpaper.monitor.%u", (unsigned)(index + 1));
        GetPrivateProfileStringW(
            section, L"path", L"",
            reinterpret_cast<wchar_t *>(out_snapshot->monitor_wallpaper_paths[index]), 260, path);
        out_snapshot->monitor_wallpaper_looks[index] =
            reach_config_load_wallpaper_look(section, path);
    }
    reach_config_resolve_wallpaper_paths(store, out_snapshot);

    for (size_t index = 0; index < REACH_MAX_PINNED_APPS; ++index)
    {
        wchar_t section[32] = {};
        swprintf_s(section, L"pinned.%u", (unsigned)index);
        wchar_t launch_path[260] = {};
        GetPrivateProfileStringW(section, L"launch_path", L"", launch_path, 260, path);
        wchar_t legacy_path[260] = {};
        GetPrivateProfileStringW(section, L"path", L"", legacy_path, 260, path);
        wchar_t legacy_shortcut[260] = {};
        GetPrivateProfileStringW(section, L"lnk", L"", legacy_shortcut, 260, path);
        if (launch_path[0] == 0)
        {
            reach_copy_utf16(reinterpret_cast<uint16_t *>(launch_path), 260,
                             reinterpret_cast<const uint16_t *>(
                                 legacy_shortcut[0] != 0 ? legacy_shortcut : legacy_path));
        }
        if (launch_path[0] == 0)
        {
            continue;
        }

        reach_pinned_app_model *app = &out_snapshot->pinned_apps[out_snapshot->pinned_app_count];
        reach_application *application = &app->application;
        app->id = (uint32_t)GetPrivateProfileIntW(section, L"id",
                                                  (int)(out_snapshot->pinned_app_count + 1), path);
        application->launch.kind = (reach_application_launch_kind)GetPrivateProfileIntW(
            section, L"launch_kind", REACH_APPLICATION_LAUNCH_NONE, path);
        reach_copy_utf16(application->launch.path, 260,
                         reinterpret_cast<const uint16_t *>(launch_path));
        if (reach_config_path_has_extension(application->launch.path, L".lnk"))
            application->launch.kind = REACH_APPLICATION_LAUNCH_SHORTCUT;
        else if (application->launch.kind == REACH_APPLICATION_LAUNCH_NONE)
        {
            application->launch.kind = reach_config_path_is_shell(application->launch.path)
                                           ? REACH_APPLICATION_LAUNCH_SHELL
                                           : REACH_APPLICATION_LAUNCH_EXECUTABLE;
        }
        GetPrivateProfileStringW(section, L"arguments", L"",
                                 reinterpret_cast<wchar_t *>(application->launch.arguments), 260,
                                 path);
        GetPrivateProfileStringW(section, L"icon", L"",
                                 reinterpret_cast<wchar_t *>(application->icon_ref), 260, path);
        GetPrivateProfileStringW(
            section, L"app_user_model_id", L"",
            reinterpret_cast<wchar_t *>(application->identity.app_user_model_id), 260, path);
        for (size_t runtime_index = 0; runtime_index < REACH_APPLICATION_RUNTIME_PATH_CAPACITY;
             ++runtime_index)
        {
            wchar_t key[32] = {};
            swprintf_s(key, L"runtime_path.%u", (unsigned)runtime_index);
            wchar_t runtime_path[260] = {};
            GetPrivateProfileStringW(section, key, L"", runtime_path, 260, path);
            if (runtime_path[0] != 0 &&
                !reach_config_path_has_extension(reinterpret_cast<const uint16_t *>(runtime_path),
                                                 L".lnk"))
            {
                (void)reach_application_identity_add_runtime_path(
                    &application->identity, reinterpret_cast<const uint16_t *>(runtime_path));
            }
        }
        if (application->identity.runtime_path_count == 0 && legacy_path[0] != 0 &&
            !reach_config_path_has_extension(reinterpret_cast<const uint16_t *>(legacy_path),
                                             L".lnk") &&
            !reach_config_path_is_shell(reinterpret_cast<const uint16_t *>(legacy_path)))
        {
            (void)reach_application_identity_add_runtime_path(
                &application->identity, reinterpret_cast<const uint16_t *>(legacy_path));
        }
        reach_windows_resolve_pinned_shortcut(application);
        (void)reach_windows_enrich_application(application);
        if (application->icon_ref[0] == 0)
        {
            (void)reach_copy_utf16(application->icon_ref, 260, application->launch.path);
        }
        out_snapshot->pinned_app_count += 1;
    }
    reach_config_load_saved_layouts(out_snapshot, path);
    reach_config_load_window_places(out_snapshot, path);

    return REACH_OK;
}

static reach_result reach_config_store_save(reach_config_store *store,
                                            const reach_config_snapshot *snapshot)
{
    REACH_ASSERT(store != nullptr);
    REACH_ASSERT(snapshot != nullptr);
    if (store == nullptr || snapshot == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }

    std::wstring text;
    text.append(L"; reach v");
    text.append(REACH_CONFIG_VERSION_WIDE(REACH_VERSION_STRING));
    text.append(L"\r\n[reach]\r\nversion=");
    text.append(REACH_CONFIG_VERSION_WIDE(REACH_VERSION_STRING));
    text.append(L"\r\n\r\n[dock]\r\nheight=");
    text.append(std::to_wstring((int32_t)snapshot->dock_height));
    text.append(L"\r\nsize=");
    text.append(std::to_wstring(snapshot->dock_size));
    text.append(L"\r\nauto_hide=");
    text.append(std::to_wstring(snapshot->dock_auto_hide ? 1 : 0));
    text.append(L"\r\nrecycle_bin=");
    text.append(std::to_wstring(snapshot->dock_recycle_bin ? 1 : 0));
    text.append(L"\r\nposition=");
    text.append(
        snapshot->dock_position == REACH_CONFIG_DOCK_POSITION_LEFT
            ? L"left"
            : (snapshot->dock_position == REACH_CONFIG_DOCK_POSITION_RIGHT ? L"right" : L"bottom"));
    text.append(L"\r\n\r\n[desktop]\r\nicons=");
    text.append(std::to_wstring(snapshot->desktop_icons ? 1 : 0));
    text.append(L"\r\nicon_size=");
    text.append(std::to_wstring(snapshot->desktop_icon_size));
    text.append(L"\r\nicons_side=");
    text.append(snapshot->desktop_icons_side == REACH_CONFIG_DESKTOP_ICONS_SIDE_LEFT ? L"left"
                                                                                     : L"right");
    uint32_t saved_widgets = 0;
    uint32_t saved_glass = 0;
    for (size_t index = 0; index < REACH_MAX_DESKTOP_WIDGETS; ++index)
    {
        if ((snapshot->desktop_widgets & (1u << index)) != 0)
        {
            saved_widgets |= 1u << reach_widget_definition_at(index)->ini_slot;
        }
        if ((snapshot->glass_widgets & (1u << index)) != 0)
        {
            saved_glass |= 1u << reach_widget_definition_at(index)->ini_slot;
        }
    }
    text.append(L"\r\n\r\n[widgets]\r\nenabled=");
    text.append(std::to_wstring(saved_widgets));
    text.append(L"\r\nglass=");
    text.append(std::to_wstring(saved_glass));
    text.append(L"\r\nfree_size=");
    text.append(std::to_wstring(snapshot->widgets_free_size ? 1 : 0));
    for (size_t index = 0; index < REACH_MAX_DESKTOP_WIDGETS; ++index)
    {
        const auto &placement = snapshot->widget_placements[index];
        text.append(L"\r\n\r\n[widget_");
        text.append(std::to_wstring(reach_widget_definition_at(index)->ini_slot));
        text.append(L"]\r\nx=");
        text.append(std::to_wstring(placement.x));
        text.append(L"\r\ny=");
        text.append(std::to_wstring(placement.y));
        text.append(L"\r\nwidth=");
        text.append(std::to_wstring(placement.width));
        text.append(L"\r\nheight=");
        text.append(std::to_wstring(placement.height));
    }
    text.append(L"\r\n\r\n[top_bar]\r\nstyle=");
    text.append(std::to_wstring((int32_t)snapshot->top_bar_style));
    text.append(L"\r\nmode=");
    text.append(std::to_wstring((int32_t)snapshot->top_bar_mode));
    text.append(L"\r\noverlay=");
    text.append(std::to_wstring(snapshot->top_bar_overlay));
    text.append(L"\r\ntransparent_text=");
    text.append(snapshot->top_bar_transparent_text == REACH_CONFIG_TOP_BAR_TRANSPARENT_TEXT_LIGHT
                    ? L"light"
                : snapshot->top_bar_transparent_text == REACH_CONFIG_TOP_BAR_TRANSPARENT_TEXT_DARK
                    ? L"dark"
                    : L"auto");
    text.append(L"\r\nnow_playing_target=");
    text.append(snapshot->top_bar_now_playing_target[0] != 0
                    ? reinterpret_cast<const wchar_t *>(snapshot->top_bar_now_playing_target)
                    : L"last");
    text.append(L"\r\n\r\n[notifications]\r\ndo_not_disturb=");
    text.append(std::to_wstring(snapshot->do_not_disturb ? 1 : 0));
    text.append(L"\r\nsound=");
    text.append(snapshot->notification_sound == REACH_CONFIG_NOTIFICATION_SOUND_CUSTOM ? L"custom"
                : snapshot->notification_sound == REACH_CONFIG_NOTIFICATION_SOUND_NONE
                    ? L"none"
                    : L"windows");
    text.append(L"\r\nsound_path=");
    text.append(reinterpret_cast<const wchar_t *>(snapshot->notification_sound_path));
    text.append(L"\r\n\r\n[power]\r\nscreen_off_minutes=");
    text.append(std::to_wstring(snapshot->power_screen_off_minutes));
    text.append(L"\r\nsleep_minutes=");
    text.append(std::to_wstring(snapshot->power_sleep_minutes));
    text.append(L"\r\nlock_minutes=");
    text.append(std::to_wstring(snapshot->power_lock_minutes));
    text.append(L"\r\nshutdown_minutes=");
    text.append(std::to_wstring(snapshot->power_shutdown_minutes));
    text.append(L"\r\nrestart_minutes=");
    text.append(std::to_wstring(snapshot->power_restart_minutes));
    text.append(L"\r\nsleep_wait_apps=");
    text.append(std::to_wstring(snapshot->power_sleep_wait_apps ? 1 : 0));
    text.append(L"\r\nshutdown_wait_apps=");
    text.append(std::to_wstring(snapshot->power_shutdown_wait_apps ? 1 : 0));
    text.append(L"\r\nrestart_wait_apps=");
    text.append(std::to_wstring(snapshot->power_restart_wait_apps ? 1 : 0));
    text.append(L"\r\n\r\n[display]\r\nhigh_refresh_rate=");
    text.append(std::to_wstring(snapshot->high_refresh_rate ? 1 : 0));
    text.append(L"\r\nbundled_font=");
    text.append(std::to_wstring(snapshot->bundled_font ? 1 : 0));
    text.append(L"\r\nlight_theme=");
    text.append(std::to_wstring(snapshot->light_theme ? 1 : 0));
    text.append(L"\r\naccent=");
    text.append(std::to_wstring(reach_accent_preset_clamp(snapshot->accent_preset)));
    text.append(L"\r\nglass_enabled=");
    text.append(std::to_wstring(snapshot->glass.enabled ? 1 : 0));
    text.append(L"\r\nglass_intensity=");
    text.append(std::to_wstring(snapshot->glass.intensity));
    text.append(L"\r\nnight_light=");
    text.append(std::to_wstring(snapshot->night_light ? 1 : 0));
    text.append(L"\r\nnight_light_kelvin=");
    text.append(std::to_wstring(snapshot->night_light_kelvin));
    text.append(L"\r\nnight_light_schedule=");
    text.append(std::to_wstring(snapshot->night_light_schedule.enabled ? 1 : 0));
    text.append(L"\r\nnight_light_from=");
    text.append(std::to_wstring(snapshot->night_light_schedule.from_minute));
    text.append(L"\r\nnight_light_to=");
    text.append(std::to_wstring(snapshot->night_light_schedule.to_minute));
    text.append(L"\r\nnight_light_next_change=");
    text.append(std::to_wstring(snapshot->night_light_next_change));
    text.append(L"\r\nwindows_system_theme=");
    text.append(std::to_wstring((int32_t)snapshot->windows_system_theme));
    text.append(L"\r\nwindows_app_theme=");
    text.append(std::to_wstring((int32_t)snapshot->windows_app_theme));
    text.append(L"\r\n\r\n[stage]\r\nanimation_ms=");
    text.append(std::to_wstring(snapshot->stage_animation_ms));
    text.append(L"\r\n\r\n[wallpaper]\r\npath=");
    text.append(reinterpret_cast<const wchar_t *>(snapshot->wallpaper_path));
    reach_config_append_wallpaper_look(&text, &snapshot->wallpaper_look);
    text.append(L"\r\n");
    for (size_t index = 0; index < REACH_MAX_WALLPAPER_MONITORS; ++index)
    {
        if (snapshot->monitor_wallpaper_paths[index][0] != 0)
        {
            text.append(L"\r\n[wallpaper.monitor.");
            text.append(std::to_wstring(index + 1));
            text.append(L"]\r\npath=");
            text.append(
                reinterpret_cast<const wchar_t *>(snapshot->monitor_wallpaper_paths[index]));
            reach_config_append_wallpaper_look(&text, &snapshot->monitor_wallpaper_looks[index]);
            text.append(L"\r\n");
        }
    }

    for (size_t index = 0; index < snapshot->pinned_app_count && index < REACH_MAX_PINNED_APPS;
         ++index)
    {
        const reach_pinned_app_model *app = &snapshot->pinned_apps[index];
        text.append(L"\r\n[pinned.");
        text.append(std::to_wstring(index));
        text.append(L"]\r\nid=");
        text.append(std::to_wstring(app->id));
        text.append(L"\r\nlaunch_kind=");
        text.append(std::to_wstring((int32_t)app->application.launch.kind));
        text.append(L"\r\nlaunch_path=");
        text.append(reinterpret_cast<const wchar_t *>(app->application.launch.path));
        text.append(L"\r\narguments=");
        text.append(reinterpret_cast<const wchar_t *>(app->application.launch.arguments));
        text.append(L"\r\nicon=");
        text.append(reinterpret_cast<const wchar_t *>(app->application.icon_ref));
        text.append(L"\r\napp_user_model_id=");
        text.append(reinterpret_cast<const wchar_t *>(app->application.identity.app_user_model_id));
        for (size_t runtime_index = 0; runtime_index < app->application.identity.runtime_path_count;
             ++runtime_index)
        {
            text.append(L"\r\nruntime_path.");
            text.append(std::to_wstring(runtime_index));
            text.append(L"=");
            text.append(reinterpret_cast<const wchar_t *>(
                app->application.identity.runtime_paths[runtime_index]));
        }
        text.append(L"\r\n");
    }
    reach_config_append_saved_layouts(&text, snapshot);
    reach_config_append_window_places(&text, snapshot);

    return reach_utf16_file_write_atomic(reinterpret_cast<const wchar_t *>(store->path), text);
}

static void reach_config_store_destroy(reach_config_store *store)
{
    if (store != nullptr && store->transaction_mutex != nullptr)
    {
        CloseHandle(store->transaction_mutex);
    }
    delete store;
}

struct reach_config_notify_state
{
    DWORD notified_pids[16];
    size_t notified_count;
    int32_t posted;
};

static BOOL CALLBACK reach_config_notify_window_proc(HWND hwnd, LPARAM param)
{
    reach_config_notify_state *state = reinterpret_cast<reach_config_notify_state *>(param);
    if (state == nullptr || hwnd == nullptr || !IsWindow(hwnd))
    {
        return TRUE;
    }

    wchar_t class_name[64] = {};
    GetClassNameW(hwnd, class_name, 64);
    if (lstrcmpiW(class_name, L"ReachPlatformWindow") != 0)
    {
        return TRUE;
    }

    DWORD pid = 0;
    GetWindowThreadProcessId(hwnd, &pid);
    for (size_t index = 0; index < state->notified_count; ++index)
    {
        if (state->notified_pids[index] == pid)
        {
            return TRUE;
        }
    }

    if (PostMessageW(hwnd, REACH_WM_CONFIG_CHANGED, 0, 0))
    {
        state->posted = 1;
        if (state->notified_count < 16)
        {
            state->notified_pids[state->notified_count++] = pid;
        }
    }
    return TRUE;
}

reach_result reach_windows_notify_config_changed(void)
{
    reach_config_notify_state state = {};
    EnumWindows(reach_config_notify_window_proc, reinterpret_cast<LPARAM>(&state));
    return state.posted ? REACH_OK : REACH_ERROR;
}

reach_result reach_windows_create_config_store(const uint16_t *path,
                                               reach_config_store_port *out_port)
{
    REACH_ASSERT(path != nullptr);
    REACH_ASSERT(out_port != nullptr);
    if (path == nullptr || out_port == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }

    *out_port = {};
    reach_config_store *store = new (std::nothrow) reach_config_store();
    if (store == nullptr)
    {
        return REACH_ERROR;
    }

    reach_copy_utf16(store->path, 260, path);
    wchar_t mutex_name[64] = {};
    swprintf_s(mutex_name, L"Local\\ReachConfig-%016llX",
               (unsigned long long)reach_config_path_hash(path));
    store->transaction_mutex = CreateMutexW(nullptr, FALSE, mutex_name);
    if (store->transaction_mutex == nullptr)
    {
        delete store;
        return REACH_ERROR;
    }
    out_port->store = store;
    out_port->ops.begin_transaction = reach_config_store_begin_transaction;
    out_port->ops.end_transaction = reach_config_store_end_transaction;
    out_port->ops.load = reach_config_store_load;
    out_port->ops.save = reach_config_store_save;
    out_port->ops.destroy = reach_config_store_destroy;
    return REACH_OK;
}
