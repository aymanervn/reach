#ifndef REACH_WINDOW_RESTORED_BOUNDS_INTERNAL_H
#define REACH_WINDOW_RESTORED_BOUNDS_INTERNAL_H

#include <stdint.h>

#include "reach/core/geometry.h"

#ifdef __cplusplus
extern "C"
{
#endif

    int32_t reach_windows_restored_bounds(uintptr_t window, reach_rect_f32 *out_window,
                                          reach_rect_f32 *out_frame);

#ifdef __cplusplus
}
#endif

#endif
