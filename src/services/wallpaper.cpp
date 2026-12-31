#include "reach/services/wallpaper.h"

#include "reach/ports/port_contract.h"

#include <new>

int32_t reach_wallpaper_seed_or_apply(reach_wallpaper_service_port *wallpaper_service,
                                      reach_wallpaper_surface_port *wallpaper_surface,
                                      uint16_t *wallpaper_path, size_t wallpaper_path_count,
                                      uint16_t monitor_wallpaper_paths[][260],
                                      size_t monitor_wallpaper_count,
                                      uint16_t *cached_wallpaper_path,
                                      size_t cached_wallpaper_path_count)
{
    REACH_ASSERT_UI_THREAD();
    if (wallpaper_path == nullptr || wallpaper_path_count == 0 || wallpaper_service == nullptr ||
        wallpaper_service->service == nullptr || cached_wallpaper_path == nullptr ||
        cached_wallpaper_path_count == 0)
    {
        return 0;
    }
    const int32_t has_service = REACH_PORT_PTR_PRESENT(wallpaper_service);
    const int32_t has_surface = REACH_PORT_PTR_PRESENT(wallpaper_surface);
    cached_wallpaper_path[0] = 0;
    if (wallpaper_path[0] != 0)
    {
        reach_copy_utf16(cached_wallpaper_path, cached_wallpaper_path_count, wallpaper_path);
        if (has_service)
        {
            (void)wallpaper_service->ops.set_wallpaper(wallpaper_service->service, wallpaper_path);
        }
        if (has_surface)
        {
            (void)wallpaper_surface->ops.set_wallpaper(wallpaper_surface->surface, wallpaper_path);
            if (monitor_wallpaper_paths != nullptr)
            {
                for (size_t index = 0; index < monitor_wallpaper_count; ++index)
                {
                    if (monitor_wallpaper_paths[index][0] != 0)
                    {
                        (void)wallpaper_surface->ops.set_monitor_wallpaper(
                            wallpaper_surface->surface, index, monitor_wallpaper_paths[index]);
                    }
                }
            }
        }
        return 0;
    }
    uint16_t current[260] = {};
    int32_t changed = 0;
    // WORKAROUND: the global wallpaper query can return the stitched multi-monitor
    // TranscodedWallpaper, so each monitor is read on its own.
    if (has_service && monitor_wallpaper_paths != nullptr)
    {
        for (size_t index = 0; index < monitor_wallpaper_count; ++index)
        {
            uint16_t monitor_current[260] = {};
            if (wallpaper_service->ops.current_monitor_wallpaper(
                    wallpaper_service->service, index, monitor_current, 260) != REACH_OK ||
                monitor_current[0] == 0)
            {
                continue;
            }
            if (current[0] == 0)
            {
                reach_copy_utf16(current, 260, monitor_current);
            }
            else if (monitor_wallpaper_paths[index][0] == 0 &&
                     !reach_path_equals(monitor_current, current) &&
                     reach_copy_utf16(monitor_wallpaper_paths[index], 260, monitor_current) ==
                         REACH_OK)
            {
                changed = 1;
            }
        }
    }
    if (current[0] == 0 && has_service &&
        wallpaper_service->ops.current_wallpaper(wallpaper_service->service, current, 260) !=
            REACH_OK)
    {
        current[0] = 0;
    }
    if (current[0] != 0)
    {
        reach_copy_utf16(cached_wallpaper_path, cached_wallpaper_path_count, current);
        if (reach_copy_utf16(wallpaper_path, wallpaper_path_count, current) == REACH_OK)
        {
            changed = 1;
        }
        if (has_surface)
        {
            (void)wallpaper_surface->ops.set_wallpaper(wallpaper_surface->surface, current);
        }
    }
    if (has_surface && monitor_wallpaper_paths != nullptr)
    {
        for (size_t index = 0; index < monitor_wallpaper_count; ++index)
        {
            if (monitor_wallpaper_paths[index][0] != 0)
            {
                (void)wallpaper_surface->ops.set_monitor_wallpaper(
                    wallpaper_surface->surface, index, monitor_wallpaper_paths[index]);
            }
        }
    }
    return changed;
}

struct reach_wallpaper
{
    reach_wallpaper_service_port service;
    reach_wallpaper_surface_port surface;
    int32_t has_surface;
    uint16_t path[260];
    uint16_t monitor_paths[REACH_MAX_WALLPAPER_MONITORS][260];
    reach_wallpaper_look look;
    reach_wallpaper_look monitor_looks[REACH_MAX_WALLPAPER_MONITORS];
};

static void reach_wallpaper_apply_looks(reach_wallpaper *wallpaper,
                                        const reach_config_snapshot *snapshot)
{
    wallpaper->look = snapshot->wallpaper_look;
    for (size_t index = 0; index < REACH_MAX_WALLPAPER_MONITORS; ++index)
    {
        wallpaper->monitor_looks[index] = snapshot->monitor_wallpaper_looks[index];
    }
    if (wallpaper->has_surface)
    {
        (void)wallpaper->surface.ops.set_looks(wallpaper->surface.surface, &wallpaper->look,
                                               wallpaper->monitor_looks,
                                               REACH_MAX_WALLPAPER_MONITORS);
    }
}

reach_result reach_wallpaper_create(reach_wallpaper_service_port service,
                                    reach_wallpaper_surface_port surface,
                                    reach_wallpaper **out_wallpaper)
{
    REACH_ASSERT_UI_THREAD();
    if (out_wallpaper == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }
    reach_wallpaper *wallpaper = new (std::nothrow) reach_wallpaper();
    if (wallpaper == nullptr)
    {
        return REACH_ERROR;
    }
    wallpaper->service = service;
    (void)REACH_PORT_PRESENT(wallpaper->service);
    wallpaper->surface = surface;
    wallpaper->has_surface = REACH_PORT_PRESENT(wallpaper->surface);
    wallpaper->path[0] = 0;
    *out_wallpaper = wallpaper;
    return REACH_OK;
}

void reach_wallpaper_destroy(reach_wallpaper *wallpaper)
{
    REACH_ASSERT_UI_THREAD();

    delete wallpaper;
}

int32_t reach_wallpaper_apply_snapshot(reach_wallpaper *wallpaper, reach_config_snapshot *snapshot)
{
    REACH_ASSERT_UI_THREAD();
    if (wallpaper == nullptr || snapshot == nullptr)
    {
        return 0;
    }
    reach_wallpaper_apply_looks(wallpaper, snapshot);
    int32_t changed = reach_wallpaper_seed_or_apply(
        &wallpaper->service, &wallpaper->surface, snapshot->wallpaper_path, 260,
        snapshot->monitor_wallpaper_paths, REACH_MAX_WALLPAPER_MONITORS, wallpaper->path, 260);
    for (size_t index = 0; wallpaper->has_surface && index < REACH_MAX_WALLPAPER_MONITORS; ++index)
    {
        if (wallpaper->monitor_paths[index][0] != 0 &&
            snapshot->monitor_wallpaper_paths[index][0] == 0)
        {
            (void)wallpaper->surface.ops.clear_monitor_wallpaper(wallpaper->surface.surface, index);
        }
    }
    for (size_t index = 0; index < REACH_MAX_WALLPAPER_MONITORS; ++index)
    {
        reach_copy_utf16(wallpaper->monitor_paths[index], 260,
                         snapshot->monitor_wallpaper_paths[index]);
    }
    return changed;
}

void reach_wallpaper_reload(reach_wallpaper *wallpaper, const reach_config_snapshot *snapshot,
                            int32_t force)
{
    REACH_ASSERT_UI_THREAD();
    if (wallpaper == nullptr || snapshot == nullptr)
    {
        return;
    }

    uint16_t new_path[260] = {};
    if (snapshot->wallpaper_path[0] != 0)
    {
        reach_copy_utf16(new_path, 260, snapshot->wallpaper_path);
    }

    int32_t unchanged = reach_path_equals(wallpaper->path, new_path) &&
                        reach_wallpaper_look_equal(&wallpaper->look, &snapshot->wallpaper_look);
    for (size_t index = 0; unchanged && index < REACH_MAX_WALLPAPER_MONITORS; ++index)
    {
        unchanged = reach_path_equals(wallpaper->monitor_paths[index],
                                      snapshot->monitor_wallpaper_paths[index]) &&
                    (wallpaper->monitor_paths[index][0] == 0 ||
                     reach_wallpaper_look_equal(&wallpaper->monitor_looks[index],
                                                &snapshot->monitor_wallpaper_looks[index]));
    }
    if (!force && unchanged)
    {
        return;
    }
    reach_wallpaper_apply_looks(wallpaper, snapshot);

    reach_copy_utf16(wallpaper->path, 260, new_path);
    for (size_t index = 0; index < REACH_MAX_WALLPAPER_MONITORS; ++index)
    {
        reach_copy_utf16(wallpaper->monitor_paths[index], 260,
                         snapshot->monitor_wallpaper_paths[index]);
    }
    if (wallpaper->has_surface)
    {
        if (new_path[0] != 0)
        {
            (void)wallpaper->surface.ops.set_wallpaper(wallpaper->surface.surface, new_path);
        }
        else
        {
            (void)wallpaper->surface.ops.clear(wallpaper->surface.surface);
        }
        for (size_t index = 0; index < REACH_MAX_WALLPAPER_MONITORS; ++index)
        {
            if (snapshot->monitor_wallpaper_paths[index][0] != 0)
            {
                (void)wallpaper->surface.ops.set_monitor_wallpaper(
                    wallpaper->surface.surface, index, snapshot->monitor_wallpaper_paths[index]);
            }
            else
            {
                (void)wallpaper->surface.ops.clear_monitor_wallpaper(wallpaper->surface.surface,
                                                                     index);
            }
        }
    }
}

reach_result reach_wallpaper_set_bounds(reach_wallpaper *wallpaper, reach_rect_f32 bounds)
{
    REACH_ASSERT_UI_THREAD();
    if (wallpaper == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }
    if (wallpaper->has_surface)
    {
        return wallpaper->surface.ops.set_bounds(wallpaper->surface.surface, bounds);
    }
    return REACH_OK;
}

void reach_wallpaper_recover_device(reach_wallpaper *wallpaper)
{
    REACH_ASSERT_UI_THREAD();
    if (wallpaper != nullptr && wallpaper->has_surface)
    {
        wallpaper->surface.ops.recover_device(wallpaper->surface.surface);
    }
}
