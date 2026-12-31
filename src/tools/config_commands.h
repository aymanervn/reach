#ifndef REACH_TOOLS_CONFIG_COMMANDS_H
#define REACH_TOOLS_CONFIG_COMMANDS_H

#include <wchar.h>

typedef enum reach_config_command_result
{
    REACH_CONFIG_COMMAND_OK = 0,
    REACH_CONFIG_COMMAND_UNCHANGED,
    REACH_CONFIG_COMMAND_INVALID_ARGUMENT,
    REACH_CONFIG_COMMAND_INVALID_MONITOR_INDEX,
    REACH_CONFIG_COMMAND_RESOLVE_FAILED,
    REACH_CONFIG_COMMAND_UNSUPPORTED_PATH,
    REACH_CONFIG_COMMAND_NEEDS_CODEC,
    REACH_CONFIG_COMMAND_UNREADABLE_PICTURE,
    REACH_CONFIG_COMMAND_COPY_FAILED,
    REACH_CONFIG_COMMAND_OPEN_FAILED,
    REACH_CONFIG_COMMAND_READ_FAILED,
    REACH_CONFIG_COMMAND_PATH_CHECK_FAILED,
    REACH_CONFIG_COMMAND_SAVE_FAILED
} reach_config_command_result;

reach_config_command_result reach_config_command_pin(const wchar_t *path);
reach_config_command_result reach_config_command_wallpaper(const wchar_t *path);
reach_config_command_result reach_config_command_wallpaper_monitor(const wchar_t *index_text,
                                                                   const wchar_t *path);

#endif
