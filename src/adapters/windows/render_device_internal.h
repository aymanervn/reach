#ifndef REACH_RENDER_DEVICE_INTERNAL_H
#define REACH_RENDER_DEVICE_INTERNAL_H

#include <stdint.h>

#include "reach/adapters/windows/render_adapters.h"
#include "reach/core/geometry.h"
#include "reach/support/util.h"

#ifdef __cplusplus
extern "C"
{
#endif

    typedef enum reach_render_device_hint
    {
        REACH_RENDER_DEVICE_HINT_NONE = 0,
        REACH_RENDER_DEVICE_HINT_DISPLAY = 1,
        REACH_RENDER_DEVICE_HINT_RESUME = 2,
        REACH_RENDER_DEVICE_HINT_UNLOCK = 3
    } reach_render_device_hint;

    void reach_windows_render_device_hint(reach_render_device_hint hint);
    void *reach_windows_platform_window_native_handle(reach_platform_window *window);
    void *reach_windows_render_device_d3d_device(reach_render_device *device);
    void *reach_windows_render_device_dxgi_device(reach_render_device *device);
    reach_result reach_windows_render_device_check_hresult(reach_render_device *device, int32_t hr,
                                                           const wchar_t *operation);
    int32_t reach_windows_restored_bounds(uintptr_t window, reach_rect_f32 *out_window,
                                          reach_rect_f32 *out_frame);

#ifdef __cplusplus
}
#endif

#endif
