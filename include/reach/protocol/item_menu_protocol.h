#ifndef REACH_PROTOCOL_ITEM_MENU_PROTOCOL_H
#define REACH_PROTOCOL_ITEM_MENU_PROTOCOL_H

#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

#define REACH_ITEM_MENU_MAX_ITEMS 512
#define REACH_ITEM_MENU_PATH_CAPACITY 260
#define REACH_ITEM_MENU_REPLY_EXIT_CODE 0x200
#define REACH_ITEM_MENU_NEW_FOLDER_NAME u"New folder"
#define REACH_ITEM_MENU_NEW_FILE_NAME u"New text file"

    typedef enum reach_item_menu_action
    {
        REACH_ITEM_MENU_ACTION_OPEN = 0,
        REACH_ITEM_MENU_ACTION_COPY = 1,
        REACH_ITEM_MENU_ACTION_CUT = 2,
        REACH_ITEM_MENU_ACTION_PASTE = 3,
        REACH_ITEM_MENU_ACTION_DELETE = 4,
        REACH_ITEM_MENU_ACTION_DELETE_PERMANENTLY = 5,
        REACH_ITEM_MENU_ACTION_RESTORE = 6,
        REACH_ITEM_MENU_ACTION_RENAME = 7,
        REACH_ITEM_MENU_ACTION_LAUNCH = 8,
        REACH_ITEM_MENU_ACTION_MOVE_ITEMS = 9,
        REACH_ITEM_MENU_ACTION_COPY_ITEMS = 10,
        REACH_ITEM_MENU_ACTION_NEW_FOLDER = 11,
        REACH_ITEM_MENU_ACTION_PROPERTIES = 12,
        REACH_ITEM_MENU_ACTION_NEW_FILE = 13,
        REACH_ITEM_MENU_ACTION_RUN_AS_ADMIN = 14,
        REACH_ITEM_MENU_ACTION_OPEN_LOCATION = 15,
        REACH_ITEM_MENU_ACTION_PRINT = 16,
        REACH_ITEM_MENU_ACTION_COMPRESS = 17,
        REACH_ITEM_MENU_ACTION_CREATE_SHORTCUT = 18,
        REACH_ITEM_MENU_ACTION_COPY_PATH = 19,
        REACH_ITEM_MENU_ACTION_SET_WALLPAPER = 20,
        REACH_ITEM_MENU_ACTION_COUNT = 21
    } reach_item_menu_action;

    typedef enum reach_item_menu_reply
    {
        REACH_ITEM_MENU_REPLY_NONE = 0,
        REACH_ITEM_MENU_REPLY_RENAME,
        REACH_ITEM_MENU_REPLY_RENAMED,
        REACH_ITEM_MENU_REPLY_DELETE,
        REACH_ITEM_MENU_REPLY_DELETE_PERMANENTLY,
        REACH_ITEM_MENU_REPLY_DELETED,
        REACH_ITEM_MENU_REPLY_PASTE,
        REACH_ITEM_MENU_REPLY_CREATED,
        REACH_ITEM_MENU_REPLY_CHANGED,
        REACH_ITEM_MENU_REPLY_MOVE_WITH_WINDOWS,
        REACH_ITEM_MENU_REPLY_REFRESH,
        REACH_ITEM_MENU_REPLY_UNDO,
        REACH_ITEM_MENU_REPLY_ICONS_SMALL,
        REACH_ITEM_MENU_REPLY_ICONS_MEDIUM,
        REACH_ITEM_MENU_REPLY_ICONS_LARGE,
        REACH_ITEM_MENU_REPLY_SORT_NAME,
        REACH_ITEM_MENU_REPLY_SORT_TYPE,
        REACH_ITEM_MENU_REPLY_SORT_SIZE,
        REACH_ITEM_MENU_REPLY_SORT_DATE,
        REACH_ITEM_MENU_REPLY_COUNT
    } reach_item_menu_reply;

    typedef struct reach_item_menu_header
    {
        uint32_t action;
        int32_t x;
        int32_t y;
        uint32_t item_count;
        uint32_t checked;
        uint32_t can_undo;
        int64_t deleted_after;
    } reach_item_menu_header;

    typedef struct reach_item_menu_entry
    {
        int32_t recycle_bin;
        uint16_t path[REACH_ITEM_MENU_PATH_CAPACITY];
    } reach_item_menu_entry;

#ifdef __cplusplus
}
#endif

#endif
