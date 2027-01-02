#include "reachctl_config_commands.h"

#include "reachctl_common.h"

#include "../config_commands.h"

int reachctl_pin_command(const wchar_t *path)
{
    reach_config_command_result result = reach_config_command_pin(path);
    switch (result)
    {
    case REACH_CONFIG_COMMAND_OK:
        reachctl_print(L"App pinned to Reach dock.");
        return 0;
    case REACH_CONFIG_COMMAND_UNCHANGED:
        return 0;
    case REACH_CONFIG_COMMAND_INVALID_ARGUMENT:
        reachctl_print(L"--pin requires a path.");
        return 2;
    case REACH_CONFIG_COMMAND_RESOLVE_FAILED:
        reachctl_print(L"Could not resolve path.");
        return 1;
    case REACH_CONFIG_COMMAND_UNSUPPORTED_PATH:
        reachctl_print(L"Only .exe and .lnk files can be pinned to Reach.");
        return 1;
    case REACH_CONFIG_COMMAND_OPEN_FAILED:
        reachctl_print(L"Could not open Reach config.");
        return 1;
    case REACH_CONFIG_COMMAND_READ_FAILED:
        reachctl_print(L"Could not read Reach config.");
        return 1;
    case REACH_CONFIG_COMMAND_PATH_CHECK_FAILED:
        return 1;
    case REACH_CONFIG_COMMAND_SAVE_FAILED:
        reachctl_print(L"Could not pin app to Reach dock.");
        return 1;
    default:
        return 1;
    }
}

int reachctl_wallpaper_monitor_command(const wchar_t *index_text, const wchar_t *path)
{
    reach_config_command_result result = reach_config_command_wallpaper_monitor(index_text, path);
    switch (result)
    {
    case REACH_CONFIG_COMMAND_OK:
        reachctl_print(L"Reach monitor wallpaper updated.");
        return 0;
    case REACH_CONFIG_COMMAND_UNCHANGED:
        reachctl_print(L"Monitor wallpaper is already set in Reach.");
        return 0;
    case REACH_CONFIG_COMMAND_INVALID_ARGUMENT:
        reachctl_print(L"--wallpaper-monitor requires an index and a path.");
        return 2;
    case REACH_CONFIG_COMMAND_INVALID_MONITOR_INDEX:
        reachctl_print(L"Invalid monitor index.");
        return 1;
    case REACH_CONFIG_COMMAND_RESOLVE_FAILED:
        reachctl_print(L"Could not resolve wallpaper path.");
        return 1;
    case REACH_CONFIG_COMMAND_UNSUPPORTED_PATH:
        reachctl_print(L"Only image files can be set as Reach wallpaper.");
        return 1;
    case REACH_CONFIG_COMMAND_NEEDS_CODEC:
        reachctl_print(L"This picture needs a codec from Microsoft Store.");
        return 1;
    case REACH_CONFIG_COMMAND_UNREADABLE_PICTURE:
        reachctl_print(L"Windows can't open this picture.");
        return 1;
    case REACH_CONFIG_COMMAND_COPY_FAILED:
        reachctl_print(L"Could not save a copy of this picture.");
        return 1;
    case REACH_CONFIG_COMMAND_OPEN_FAILED:
        reachctl_print(L"Could not open Reach config.");
        return 1;
    case REACH_CONFIG_COMMAND_READ_FAILED:
        reachctl_print(L"Could not read Reach config.");
        return 1;
    case REACH_CONFIG_COMMAND_SAVE_FAILED:
        reachctl_print(L"Could not save Reach monitor wallpaper.");
        return 1;
    default:
        return 1;
    }
}
