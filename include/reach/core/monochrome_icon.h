#ifndef REACH_CORE_MONOCHROME_ICON_H
#define REACH_CORE_MONOCHROME_ICON_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

    void reach_monochrome_icon_mask_bgra(const uint8_t *src_bgra, uint8_t *dst_pbgra,
                                         size_t pixel_count, int32_t src_premultiplied);

#ifdef __cplusplus
}
#endif

#endif
