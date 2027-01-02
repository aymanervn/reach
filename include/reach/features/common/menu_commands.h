#ifndef REACH_FEATURES_COMMON_MENU_COMMANDS_H
#define REACH_FEATURES_COMMON_MENU_COMMANDS_H

#include <stddef.h>
#include <stdint.h>

#include "reach/core/application.h"
#include "reach/core/geometry.h"
#include "reach/core/limits.h"

#ifdef __cplusplus
extern "C"
{
#endif

#define REACH_CONTEXT_MENU_MAX_ITEMS 16
#define REACH_MENU_MAX_WINDOWS REACH_MAX_OPEN_WINDOWS
#define REACH_MENU_TEXT_CAPACITY 260

    typedef enum reach_context_menu_command
    {
        REACH_CONTEXT_MENU_COMMAND_UNPIN = 100,
        REACH_CONTEXT_MENU_COMMAND_CLOSE = 101,
        REACH_CONTEXT_MENU_COMMAND_OPEN_NEW = 102,
        REACH_CONTEXT_MENU_COMMAND_PIN = 103,
        REACH_CONTEXT_MENU_COMMAND_CLOSE_ALL = 104,
        REACH_CONTEXT_MENU_COMMAND_OPEN_AS_ADMIN = 105,
        REACH_CONTEXT_MENU_COMMAND_POWER_LOCK = 200,
        REACH_CONTEXT_MENU_COMMAND_POWER_SLEEP = 201,
        REACH_CONTEXT_MENU_COMMAND_POWER_RESTART = 202,
        REACH_CONTEXT_MENU_COMMAND_POWER_SHUTDOWN = 203,
        REACH_CONTEXT_MENU_COMMAND_POWER_SIGN_OUT = 204,
        REACH_CONTEXT_MENU_COMMAND_SYSTEM_INFORMATION = 300,
        REACH_CONTEXT_MENU_COMMAND_TASK_MANAGER = 301,
        REACH_CONTEXT_MENU_COMMAND_DEVICE_MANAGER = 302,
        REACH_CONTEXT_MENU_COMMAND_REACH_SETTINGS = 303,
        REACH_CONTEXT_MENU_COMMAND_CONTROL_PANEL = 304,
        REACH_CONTEXT_MENU_COMMAND_ENVIRONMENT_VARIABLES = 305,
        REACH_CONTEXT_MENU_COMMAND_SERVICES = 306,
        REACH_CONTEXT_MENU_COMMAND_EMPTY_RECYCLE_BIN = 400,
        REACH_CONTEXT_MENU_COMMAND_SAVE_WINDOW_LAYOUT = 500,
        REACH_CONTEXT_MENU_COMMAND_SWAP_WINDOW_SIDES = 501,
        REACH_CONTEXT_MENU_COMMAND_SEPARATE_WINDOWS = 502,
        REACH_CONTEXT_MENU_COMMAND_DESKTOP_OPEN = 600,
        REACH_CONTEXT_MENU_COMMAND_DESKTOP_OPEN_WITH = 601,
        REACH_CONTEXT_MENU_COMMAND_DESKTOP_RECYCLE = 602,
        REACH_CONTEXT_MENU_COMMAND_DESKTOP_PROPERTIES = 603,
        REACH_CONTEXT_MENU_COMMAND_DESKTOP_RENAME = 604,
        REACH_CONTEXT_MENU_COMMAND_DESKTOP_DUPLICATE = 605,
        REACH_CONTEXT_MENU_COMMAND_DESKTOP_CUT = 606,
        REACH_CONTEXT_MENU_COMMAND_DESKTOP_COPY = 607,
        REACH_CONTEXT_MENU_COMMAND_DESKTOP_NEW_FOLDER = 608,
        REACH_CONTEXT_MENU_COMMAND_DESKTOP_NEW_FILE = 609,
        REACH_CONTEXT_MENU_COMMAND_DESKTOP_PASTE = 610,
        REACH_CONTEXT_MENU_COMMAND_DESKTOP_UNDO = 611,
        REACH_CONTEXT_MENU_COMMAND_DESKTOP_RUN_AS_ADMIN = 612,
        REACH_CONTEXT_MENU_COMMAND_DESKTOP_OPEN_LOCATION = 613,
        REACH_CONTEXT_MENU_COMMAND_DESKTOP_PRINT = 614,
        REACH_CONTEXT_MENU_COMMAND_DESKTOP_COMPRESS = 615,
        REACH_CONTEXT_MENU_COMMAND_DESKTOP_CREATE_SHORTCUT = 616,
        REACH_CONTEXT_MENU_COMMAND_DESKTOP_COPY_PATH = 617,
        REACH_CONTEXT_MENU_COMMAND_DESKTOP_SORT_NAME = 618,
        REACH_CONTEXT_MENU_COMMAND_DESKTOP_SORT_TYPE = 619,
        REACH_CONTEXT_MENU_COMMAND_DESKTOP_SORT_SIZE = 620,
        REACH_CONTEXT_MENU_COMMAND_DESKTOP_SORT_DATE = 621,
        REACH_CONTEXT_MENU_COMMAND_DESKTOP_ICONS_SMALL = 622,
        REACH_CONTEXT_MENU_COMMAND_DESKTOP_ICONS_MEDIUM = 623,
        REACH_CONTEXT_MENU_COMMAND_DESKTOP_ICONS_LARGE = 624,
        REACH_CONTEXT_MENU_COMMAND_DESKTOP_MORE = 625,
        REACH_CONTEXT_MENU_COMMAND_DESKTOP_SORT_BY = 626,
        REACH_CONTEXT_MENU_COMMAND_DESKTOP_ICON_SIZE = 627,
        REACH_CONTEXT_MENU_COMMAND_DESKTOP_ALIGN_RIGHT = 628,
        REACH_CONTEXT_MENU_COMMAND_DESKTOP_ALIGN_LEFT = 629,
        REACH_CONTEXT_MENU_COMMAND_DESKTOP_SET_WALLPAPER = 630
    } reach_context_menu_command;

    typedef struct reach_menu_window
    {
        uintptr_t window;
        uint16_t title[REACH_MENU_TEXT_CAPACITY];
    } reach_menu_window;

    typedef enum reach_menu_kind
    {
        REACH_MENU_KIND_COMMANDS = 0,
        REACH_MENU_KIND_POWER = 1,
        REACH_MENU_KIND_POINTER = 2,
        REACH_MENU_KIND_SUBMENU = 3
    } reach_menu_kind;

    typedef struct reach_menu_request
    {
        reach_menu_kind kind;
        size_t target_index;
        uint32_t pin_id;
        uintptr_t window;
        uint16_t path[REACH_MENU_TEXT_CAPACITY];
        uint16_t arguments[REACH_MENU_TEXT_CAPACITY];
        uint16_t app_user_model_id[REACH_MENU_TEXT_CAPACITY];
        uint16_t icon_ref[REACH_MENU_TEXT_CAPACITY];
        reach_application_launch_kind launch_kind;

        uint32_t commands[REACH_CONTEXT_MENU_MAX_ITEMS];
        size_t command_count;
        uint32_t checked_mask;

        reach_menu_window *windows;
        size_t window_count;
        uint16_t label[REACH_MENU_TEXT_CAPACITY];

        reach_rect_f32 anchor_button;
        float bar_edge_y;
        float bar_edge_x;
        int32_t drop_direction;
        int32_t anchored;
        float pointer_x;
        float pointer_y;
        uint32_t monitor;
        uint64_t owner_identity;
    } reach_menu_request;

    static inline int32_t reach_menu_request_allows(const reach_menu_request *request,
                                                    uint32_t command)
    {
        if (request == NULL)
        {
            return 0;
        }
        for (size_t index = 0; index < request->command_count; ++index)
        {
            if (request->commands[index] == command)
            {
                return 1;
            }
        }
        return 0;
    }

#ifdef __cplusplus
}
#endif

#endif
