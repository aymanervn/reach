#include "config_commands.h"
#include "reach/adapters/windows/config_adapters.h"
#include "reach/services/config.h"
#include "reach/support/util.h"

#include <windows.h>
#include <shlwapi.h>
#include <cwchar>
#include <memory>
#include <new>

static int32_t reach_config_command_is_supported_pin_path(const uint16_t *path)
{
    if (path == nullptr || path[0] == 0)
    {
        return 0;
    }

    const wchar_t *path_w = reinterpret_cast<const wchar_t *>(path);
    const wchar_t *extension = PathFindExtensionW(path_w);

    return lstrcmpiW(extension, L".exe") == 0 || lstrcmpiW(extension, L".lnk") == 0;
}

static reach_result reach_config_command_absolute_path(const uint16_t *path, uint16_t *out_path,
                                                       DWORD out_path_count)
{
    if (path == nullptr || path[0] == 0 || out_path == nullptr || out_path_count == 0)
    {
        return REACH_INVALID_ARGUMENT;
    }

    wchar_t full_path[260] = {};
    DWORD length =
        GetFullPathNameW(reinterpret_cast<const wchar_t *>(path), 260, full_path, nullptr);
    if (length == 0 || length >= out_path_count)
    {
        return REACH_ERROR;
    }

    return reach_copy_utf16(out_path, out_path_count,
                            reinterpret_cast<const uint16_t *>(full_path));
}

static reach_result reach_config_command_open_store(reach_config_store_port *out_store)
{
    uint16_t config_path[260] = {};
    reach_result result = reach_windows_default_config_path(config_path, 260);
    if (result != REACH_OK)
    {
        return result;
    }

    return reach_windows_create_config_store(config_path, out_store);
}

static void reach_config_command_destroy_store(reach_config_store_port *store)
{
    if (store->ops.destroy != nullptr)
    {
        store->ops.destroy(store->store);
    }
}

static reach_result reach_config_command_path_is_already_pinned(reach_config_service *service,
                                                                const uint16_t *path,
                                                                int32_t *out_pinned)
{
    if (service == nullptr || path == nullptr || path[0] == 0 || out_pinned == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }

    *out_pinned = 0;

    std::unique_ptr<reach_config_snapshot> snapshot(new (std::nothrow) reach_config_snapshot{});
    reach_result result =
        snapshot != nullptr ? reach_config_service_snapshot(service, snapshot.get()) : REACH_ERROR;
    if (result != REACH_OK)
    {
        return result;
    }

    for (size_t index = 0; index < snapshot->pinned_app_count; ++index)
    {
        const reach_application *application = &snapshot->pinned_apps[index].application;
        int32_t matches = reach_path_equals(application->launch.path, path);
        for (size_t runtime_index = 0;
             !matches && runtime_index < application->identity.runtime_path_count; ++runtime_index)
        {
            matches = reach_path_equals(application->identity.runtime_paths[runtime_index], path);
        }
        if (matches)
        {
            *out_pinned = 1;
            return REACH_OK;
        }
    }

    return REACH_OK;
}

reach_config_command_result reach_config_command_pin(const wchar_t *path)
{
    if (path == nullptr || path[0] == 0)
    {
        return REACH_CONFIG_COMMAND_INVALID_ARGUMENT;
    }

    uint16_t absolute_path[260] = {};
    reach_result path_result = reach_config_command_absolute_path(
        reinterpret_cast<const uint16_t *>(path), absolute_path, 260);

    if (path_result != REACH_OK || absolute_path[0] == 0)
    {
        return REACH_CONFIG_COMMAND_RESOLVE_FAILED;
    }

    if (!reach_config_command_is_supported_pin_path(absolute_path))
    {
        return REACH_CONFIG_COMMAND_UNSUPPORTED_PATH;
    }

    reach_config_store_port store = {};
    reach_result store_result = reach_config_command_open_store(&store);
    if (store_result != REACH_OK)
    {
        return REACH_CONFIG_COMMAND_OPEN_FAILED;
    }
    reach_config_service *service = nullptr;
    if (reach_config_service_create(store, nullptr, nullptr, &service) != REACH_OK)
    {
        reach_config_command_destroy_store(&store);
        return REACH_CONFIG_COMMAND_READ_FAILED;
    }
    int32_t already_pinned = 0;
    reach_result already_result =
        reach_config_command_path_is_already_pinned(service, absolute_path, &already_pinned);

    if (already_result != REACH_OK)
    {
        reach_config_service_destroy(service);
        reach_config_command_destroy_store(&store);
        return REACH_CONFIG_COMMAND_PATH_CHECK_FAILED;
    }

    if (already_pinned)
    {
        reach_config_service_destroy(service);
        reach_config_command_destroy_store(&store);
        return REACH_CONFIG_COMMAND_UNCHANGED;
    }
    reach_result pin_result;
    if (lstrcmpiW(PathFindExtensionW(reinterpret_cast<const wchar_t *>(absolute_path)), L".lnk") ==
        0)
    {
        reach_pinned_app_model pin = {};
        pin.application.launch.kind = REACH_APPLICATION_LAUNCH_SHORTCUT;
        reach_copy_utf16(pin.application.launch.path, REACH_APPLICATION_TEXT_CAPACITY,
                         absolute_path);
        reach_windows_resolve_pinned_shortcut(&pin.application);
        pin_result = reach_config_service_pin_app_at(service, &pin, SIZE_MAX);
    }
    else
        pin_result = reach_config_service_pin_path(service, absolute_path);
    if (pin_result == REACH_OK)
    {
        pin_result = reach_config_service_flush(service);
    }
    reach_config_service_destroy(service);
    reach_config_command_destroy_store(&store);

    if (pin_result != REACH_OK)
    {
        return REACH_CONFIG_COMMAND_SAVE_FAILED;
    }

    (void)reach_windows_notify_config_changed();
    return REACH_CONFIG_COMMAND_OK;
}

static reach_config_command_result reach_config_command_keep_wallpaper(uint16_t path[260])
{
    const reach_wallpaper_keep_result kept = reach_windows_keep_wallpaper(path);
    switch (kept.status)
    {
    case REACH_WALLPAPER_KEEP_OK:
        (void)reach_copy_utf16(path, 260, kept.path);
        return REACH_CONFIG_COMMAND_OK;
    case REACH_WALLPAPER_KEEP_NEEDS_CODEC:
        return REACH_CONFIG_COMMAND_NEEDS_CODEC;
    case REACH_WALLPAPER_KEEP_UNREADABLE:
        return REACH_CONFIG_COMMAND_UNREADABLE_PICTURE;
    default:
        return REACH_CONFIG_COMMAND_COPY_FAILED;
    }
}

static reach_result reach_config_command_share_wallpaper(reach_config_service *service,
                                                         reach_config_snapshot *snapshot,
                                                         const uint16_t *path)
{
    if (snapshot->monitor_wallpaper_paths[0][0] != 0)
    {
        snapshot->wallpaper_look = snapshot->monitor_wallpaper_looks[0];
    }
    if (snapshot->wallpaper_path[0] != 0)
    {
        (void)reach_windows_keep_wallpaper(snapshot->wallpaper_path);
    }
    for (auto &monitor_path : snapshot->monitor_wallpaper_paths)
    {
        if (monitor_path[0] != 0)
        {
            (void)reach_windows_keep_wallpaper(monitor_path);
            monitor_path[0] = 0;
        }
    }
    return reach_config_service_set_wallpapers(
        service, path, snapshot->monitor_wallpaper_paths, &snapshot->wallpaper_look,
        snapshot->monitor_wallpaper_looks, REACH_MAX_WALLPAPER_MONITORS);
}

static reach_config_command_result reach_config_command_set_wallpaper(const wchar_t *path,
                                                                      const size_t *monitor_index)
{
    uint16_t absolute_path[260] = {};
    reach_result path_result = reach_config_command_absolute_path(
        reinterpret_cast<const uint16_t *>(path), absolute_path, 260);

    if (path_result != REACH_OK || absolute_path[0] == 0)
    {
        return REACH_CONFIG_COMMAND_RESOLVE_FAILED;
    }

    if (!reach_windows_is_wallpaper_file(absolute_path))
    {
        return REACH_CONFIG_COMMAND_UNSUPPORTED_PATH;
    }

    reach_config_store_port store = {};
    reach_result store_result = reach_config_command_open_store(&store);
    if (store_result != REACH_OK)
    {
        return REACH_CONFIG_COMMAND_OPEN_FAILED;
    }

    reach_config_service *service = nullptr;
    if (reach_config_service_create(store, nullptr, nullptr, &service) != REACH_OK)
    {
        reach_config_command_destroy_store(&store);
        return REACH_CONFIG_COMMAND_READ_FAILED;
    }

    std::unique_ptr<reach_config_snapshot> snapshot(new (std::nothrow) reach_config_snapshot{});
    reach_result load_result =
        snapshot != nullptr ? reach_config_service_snapshot(service, snapshot.get()) : REACH_ERROR;
    if (load_result != REACH_OK)
    {
        reach_config_service_destroy(service);
        reach_config_command_destroy_store(&store);
        return REACH_CONFIG_COMMAND_READ_FAILED;
    }

    const reach_config_command_result kept = reach_config_command_keep_wallpaper(absolute_path);
    if (kept != REACH_CONFIG_COMMAND_OK)
    {
        reach_config_service_destroy(service);
        reach_config_command_destroy_store(&store);
        return kept;
    }

    if (monitor_index != nullptr &&
        reach_path_equals(snapshot->monitor_wallpaper_paths[*monitor_index], absolute_path))
    {
        reach_config_service_destroy(service);
        reach_config_command_destroy_store(&store);

        (void)reach_windows_notify_config_changed();
        return REACH_CONFIG_COMMAND_UNCHANGED;
    }

    reach_result save_result =
        monitor_index != nullptr
            ? reach_config_service_set_monitor_wallpaper(service, *monitor_index, absolute_path)
            : reach_config_command_share_wallpaper(service, snapshot.get(), absolute_path);
    if (save_result == REACH_OK)
    {
        save_result = reach_config_service_flush(service);
    }
    reach_config_service_destroy(service);
    reach_config_command_destroy_store(&store);

    if (save_result != REACH_OK)
    {
        return REACH_CONFIG_COMMAND_SAVE_FAILED;
    }

    (void)reach_windows_notify_config_changed();
    return REACH_CONFIG_COMMAND_OK;
}

reach_config_command_result reach_config_command_wallpaper(const wchar_t *path)
{
    if (path == nullptr || path[0] == 0)
    {
        return REACH_CONFIG_COMMAND_INVALID_ARGUMENT;
    }
    return reach_config_command_set_wallpaper(path, nullptr);
}

reach_config_command_result reach_config_command_wallpaper_monitor(const wchar_t *index_text,
                                                                   const wchar_t *path)
{
    if (index_text == nullptr || index_text[0] == 0 || path == nullptr || path[0] == 0)
    {
        return REACH_CONFIG_COMMAND_INVALID_ARGUMENT;
    }

    wchar_t *end = nullptr;
    const size_t monitor_index = wcstoul(index_text, &end, 10);
    if (end == index_text || *end != 0 || monitor_index >= REACH_MAX_WALLPAPER_MONITORS)
    {
        return REACH_CONFIG_COMMAND_INVALID_MONITOR_INDEX;
    }
    return reach_config_command_set_wallpaper(path, &monitor_index);
}
