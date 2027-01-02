#ifndef REACH_ADAPTERS_WINDOWS_RENDER_ADAPTERS_H
#define REACH_ADAPTERS_WINDOWS_RENDER_ADAPTERS_H

#include <stdint.h>

#include "reach/ports/desktop_host.h"
#include "reach/ports/display_tint.h"
#include "reach/ports/icon_provider.h"
#include "reach/ports/image_loader.h"
#include "reach/ports/platform_window.h"
#include "reach/ports/render_backend.h"
#include "reach/ports/render_device.h"
#include "reach/ports/screen_capture.h"
#include "reach/ports/screen_hotspot.h"
#include "reach/ports/surface_stack.h"
#include "reach/ports/wallpaper_luminance.h"
#include "reach/ports/wallpaper_surface.h"
#include "reach/support/util.h"

#ifdef __cplusplus
extern "C"
{
#endif

    typedef struct reach_render_device reach_render_device;

    typedef struct reach_render_device_stats
    {
        uint64_t gpu_local_bytes;
        uint64_t gpu_shared_bytes;
        uint64_t active_surfaces;
        uint64_t icon_cache_count;
        uint64_t shadow_cache_count;
        uint64_t cover_cache_count;
    } reach_render_device_stats;

    void reach_windows_render_device_query_stats(const reach_render_device *device,
                                                 reach_render_device_stats *out_stats);

    reach_result reach_windows_create_platform_window(uint32_t window_flags, reach_window_id owner,
                                                      reach_platform_window_port *out_port);
    reach_result reach_windows_create_settings_window(uint32_t window_flags,
                                                      reach_platform_window_port *out_port);
    reach_result reach_windows_create_render_device(reach_render_device **out_device);
    void reach_windows_destroy_render_device(reach_render_device *device);
    void reach_windows_render_device_port(reach_render_device *device,
                                          reach_render_device_port *out_port);
    reach_result reach_windows_create_dcomp_render_backend(reach_render_device *device,
                                                           reach_window_id native_window,
                                                           uint32_t window_flags,
                                                           reach_render_backend_port *out_port);
    reach_result reach_windows_create_desktop_host(reach_desktop_host_port *out_port);
    reach_result reach_windows_create_wallpaper_surface(reach_render_device *device,
                                                        const reach_desktop_host_port *desktop_host,
                                                        reach_wallpaper_surface_port *out_port);
    reach_result
    reach_windows_create_wallpaper_luminance(const reach_desktop_host_port *desktop_host,
                                             reach_wallpaper_luminance_port *out_port);
    reach_result reach_windows_create_display_tint(reach_display_tint_port *out_port);
    reach_result reach_windows_create_image_loader(reach_image_loader_port *out_port);
    reach_result reach_windows_create_screen_capture(reach_screen_capture_port *out_port);
    void reach_windows_window_icon_ref(uint64_t window, uint32_t pid, uint16_t *out, size_t count);
    reach_result reach_windows_create_icon_provider(reach_icon_provider_port *out_port);
    reach_result reach_windows_create_picture_provider(reach_icon_provider_port *out_port);
    reach_result
    reach_windows_create_screen_hotspot_factory(reach_screen_hotspot_factory_port *out_port);
    reach_result reach_windows_create_surface_stack(reach_surface_stack_port *out_port);

#ifdef __cplusplus
}
#endif

#endif
