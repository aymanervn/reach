#include "display_color_win32.h"

#include <windows.h>

#include <utility>
#include <wchar.h>

void reach_windows_collect_display_colors(std::vector<reach_windows_display_color> *out_colors)
{
    out_colors->clear();

    UINT32 path_count = 0;
    UINT32 mode_count = 0;
    std::vector<DISPLAYCONFIG_PATH_INFO> paths;
    std::vector<DISPLAYCONFIG_MODE_INFO> modes;

    LONG status = ERROR_SUCCESS;
    for (int attempt = 0; attempt < 4; ++attempt)
    {
        status = GetDisplayConfigBufferSizes(QDC_ONLY_ACTIVE_PATHS, &path_count, &mode_count);
        if (status != ERROR_SUCCESS || path_count == 0)
        {
            return;
        }
        paths.resize(path_count);
        modes.resize(mode_count);
        status = QueryDisplayConfig(QDC_ONLY_ACTIVE_PATHS, &path_count, paths.data(), &mode_count,
                                    modes.data(), nullptr);
        if (status != ERROR_INSUFFICIENT_BUFFER)
        {
            break;
        }
    }

    if (status != ERROR_SUCCESS)
    {
        return;
    }

    paths.resize(path_count);
    for (const DISPLAYCONFIG_PATH_INFO &path : paths)
    {
        DISPLAYCONFIG_SOURCE_DEVICE_NAME source_name = {};
        source_name.header.type = DISPLAYCONFIG_DEVICE_INFO_GET_SOURCE_NAME;
        source_name.header.size = sizeof(source_name);
        source_name.header.adapterId = path.sourceInfo.adapterId;
        source_name.header.id = path.sourceInfo.id;
        if (DisplayConfigGetDeviceInfo(&source_name.header) != ERROR_SUCCESS ||
            source_name.viewGdiDeviceName[0] == 0)
        {
            continue;
        }

        reach_windows_display_color entry = {};
        entry.device_name = source_name.viewGdiDeviceName;
        entry.hdr_enabled = 0;
        entry.sdr_scale = 1.0f;

        DISPLAYCONFIG_GET_ADVANCED_COLOR_INFO color_info = {};
        color_info.header.type = DISPLAYCONFIG_DEVICE_INFO_GET_ADVANCED_COLOR_INFO;
        color_info.header.size = sizeof(color_info);
        color_info.header.adapterId = path.targetInfo.adapterId;
        color_info.header.id = path.targetInfo.id;
        if (DisplayConfigGetDeviceInfo(&color_info.header) == ERROR_SUCCESS &&
            color_info.advancedColorEnabled && !color_info.wideColorEnforced)
        {
            entry.hdr_enabled = 1;

            DISPLAYCONFIG_SDR_WHITE_LEVEL white_level = {};
            white_level.header.type = DISPLAYCONFIG_DEVICE_INFO_GET_SDR_WHITE_LEVEL;
            white_level.header.size = sizeof(white_level);
            white_level.header.adapterId = path.targetInfo.adapterId;
            white_level.header.id = path.targetInfo.id;
            if (DisplayConfigGetDeviceInfo(&white_level.header) == ERROR_SUCCESS &&
                white_level.SDRWhiteLevel > 0)
            {
                float scale = (float)white_level.SDRWhiteLevel / 1000.0f;
                if (scale < 0.5f)
                {
                    scale = 0.5f;
                }
                else if (scale > 12.5f)
                {
                    scale = 12.5f;
                }
                entry.sdr_scale = scale;
            }
        }

        out_colors->push_back(std::move(entry));
    }
}

int32_t reach_windows_display_hdr_enabled(const wchar_t *device_name)
{
    std::vector<reach_windows_display_color> colors;
    reach_windows_collect_display_colors(&colors);
    for (const reach_windows_display_color &color : colors)
    {
        if (_wcsicmp(color.device_name.c_str(), device_name) == 0)
        {
            return color.hdr_enabled;
        }
    }
    return 0;
}
