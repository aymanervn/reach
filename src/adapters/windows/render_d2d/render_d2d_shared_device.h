#ifndef REACH_RENDER_D2D_SHARED_DEVICE_H
#define REACH_RENDER_D2D_SHARED_DEVICE_H

#include <stdint.h>

#include "reach/adapters/windows/render_adapters.h"
#include "reach/support/util.h"

#ifdef __cplusplus
extern "C"
{
#endif

    void *reach_windows_render_device_d3d_device(reach_render_device *device);
    void *reach_windows_render_device_dxgi_device(reach_render_device *device);
    void reach_windows_render_device_trim(reach_render_device *device);
    reach_result reach_windows_render_device_check_hresult(reach_render_device *device, int32_t hr,
                                                           const wchar_t *operation);

#ifdef __cplusplus
}
#endif

#endif
