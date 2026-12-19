#ifndef REACH_DISPLAY_COLOR_WIN32_H
#define REACH_DISPLAY_COLOR_WIN32_H

#include <stdint.h>

#include <string>
#include <vector>

struct reach_windows_display_color
{
    std::wstring device_name;
    int32_t hdr_enabled;
    float sdr_scale;
};

void reach_windows_collect_display_colors(std::vector<reach_windows_display_color> *out_colors);
int32_t reach_windows_display_hdr_enabled(const wchar_t *device_name);

#endif
