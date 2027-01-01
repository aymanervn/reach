#ifndef REACH_WIC_ORIENTATION_WIN32_H
#define REACH_WIC_ORIENTATION_WIN32_H

#include <windows.h>

#include <stdint.h>
#include <wincodec.h>

WICBitmapTransformOptions reach_wic_exif_transform(IWICBitmapFrameDecode *frame);
int32_t reach_wic_transform_swaps_size(WICBitmapTransformOptions transform);

#endif
