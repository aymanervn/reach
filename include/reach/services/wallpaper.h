#ifndef REACH_SERVICES_WALLPAPER_H
#define REACH_SERVICES_WALLPAPER_H

#include <stddef.h>
#include <stdint.h>

#include "reach/core/config.h"
#include "reach/ports/image_loader.h"
#include "reach/ports/wallpaper_service.h"
#include "reach/ports/wallpaper_surface.h"
#include "reach/support/util.h"

#ifdef __cplusplus
extern "C"
{
#endif

    int32_t reach_wallpaper_seed_or_apply(reach_wallpaper_service_port *wallpaper_service,
                                          reach_wallpaper_surface_port *wallpaper_surface,
                                          uint16_t *wallpaper_path, size_t wallpaper_path_count,
                                          uint16_t monitor_wallpaper_paths[][260],
                                          size_t monitor_wallpaper_count,
                                          uint16_t *cached_wallpaper_path,
                                          size_t cached_wallpaper_path_count);

    typedef struct reach_wallpaper reach_wallpaper;

    reach_result reach_wallpaper_create(reach_wallpaper_service_port service,
                                        reach_wallpaper_surface_port surface,
                                        reach_image_loader_port image_loader,
                                        reach_wallpaper **out_wallpaper);
    void reach_wallpaper_destroy(reach_wallpaper *wallpaper);

    int32_t reach_wallpaper_apply_snapshot(reach_wallpaper *wallpaper,
                                           reach_config_snapshot *snapshot);

    void reach_wallpaper_reload(reach_wallpaper *wallpaper, const reach_config_snapshot *snapshot,
                                int32_t force);

    reach_result reach_wallpaper_set_bounds(reach_wallpaper *wallpaper, reach_rect_f32 bounds);

    void reach_wallpaper_recover_device(reach_wallpaper *wallpaper);

    uint64_t reach_wallpaper_thumbnail(reach_wallpaper *wallpaper, int32_t target_width,
                                       int32_t target_height);

    int32_t reach_wallpaper_take_retired_thumbnail(reach_wallpaper *wallpaper,
                                                   uint64_t *out_image_id);

    void reach_wallpaper_release_thumbnail_source(reach_wallpaper *wallpaper, uint64_t image_id);

    void reach_wallpaper_retire_thumbnails(reach_wallpaper *wallpaper);

#ifdef __cplusplus
}
#endif

#endif
