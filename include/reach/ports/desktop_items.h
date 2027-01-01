#ifndef REACH_PORTS_DESKTOP_ITEMS_H
#define REACH_PORTS_DESKTOP_ITEMS_H

#include <stddef.h>
#include <stdint.h>

#include "reach/support/util.h"

#ifdef __cplusplus
extern "C"
{
#endif

#define REACH_MAX_DESKTOP_ITEMS 256
#define REACH_DESKTOP_ITEM_TEXT_CAPACITY 260
#define REACH_DESKTOP_ITEM_DETAIL_CAPACITY 80
#define REACH_DESKTOP_CELL_LIMIT 1024

    typedef enum reach_desktop_item_kind
    {
        REACH_DESKTOP_ITEM_FILE = 0,
        REACH_DESKTOP_ITEM_RECYCLE_BIN = 1
    } reach_desktop_item_kind;

    typedef enum reach_item_menu_extra
    {
        REACH_ITEM_MENU_EXTRA_RUN_AS_ADMIN = 1u << 0,
        REACH_ITEM_MENU_EXTRA_OPEN_LOCATION = 1u << 1,
        REACH_ITEM_MENU_EXTRA_PRINT = 1u << 2,
        REACH_ITEM_MENU_EXTRA_SET_WALLPAPER = 1u << 3
    } reach_item_menu_extra;

    typedef struct reach_desktop_item
    {
        reach_desktop_item_kind kind;
        uint32_t menu_extras;
        uint16_t path[REACH_DESKTOP_ITEM_TEXT_CAPACITY];
        uint16_t name[REACH_DESKTOP_ITEM_TEXT_CAPACITY];
        int32_t folder;
        uint64_t size;
        uint64_t modified;
        uint16_t type[REACH_DESKTOP_ITEM_DETAIL_CAPACITY];
        uint16_t size_text[REACH_DESKTOP_ITEM_DETAIL_CAPACITY];
        uint16_t modified_text[REACH_DESKTOP_ITEM_DETAIL_CAPACITY];
    } reach_desktop_item;

    typedef struct reach_desktop_cell
    {
        int32_t placed;
        int32_t column;
        int32_t row;
    } reach_desktop_cell;

    typedef struct reach_desktop_placement
    {
        reach_desktop_item_kind kind;
        uint16_t path[REACH_DESKTOP_ITEM_TEXT_CAPACITY];
        reach_desktop_cell cell;
    } reach_desktop_placement;

    typedef struct reach_desktop_items_source reach_desktop_items_source;

    typedef struct reach_desktop_items_ops
    {
        reach_result (*list_on_worker)(reach_desktop_items_source *source,
                                       reach_desktop_item *out_items, size_t capacity,
                                       size_t *out_count);
        reach_result (*start_watch)(reach_desktop_items_source *source,
                                    void (*changed_on_worker)(void *user), void *user);
        void (*stop_watch)(reach_desktop_items_source *source);
        reach_result (*load_placements_on_worker)(reach_desktop_items_source *source,
                                                  reach_desktop_placement *out_placements,
                                                  size_t capacity, size_t *out_count);
        reach_result (*save_placements_on_worker)(reach_desktop_items_source *source,
                                                  const reach_desktop_placement *placements,
                                                  size_t count);
        void (*destroy)(reach_desktop_items_source *source);
    } reach_desktop_items_ops;

    typedef struct reach_desktop_items_port
    {
        reach_desktop_items_source *source;
        reach_desktop_items_ops ops;
    } reach_desktop_items_port;

#ifdef __cplusplus
}
#endif

#endif
