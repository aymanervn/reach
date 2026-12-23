#ifndef REACH_CORE_UI_STATE_H
#define REACH_CORE_UI_STATE_H

#include <stddef.h>
#include <stdint.h>

#include "reach/core/geometry.h"
#include "reach/core/pinned_app.h"
#include "reach/support/layout.h"
#include "reach/support/search_types.h"
#include "reach/support/util.h"

#ifdef __cplusplus
extern "C"
{
#endif

#define REACH_MAX_SEARCH_CHARS 255

    typedef enum reach_launcher_result_action_kind
    {
        REACH_LAUNCHER_RESULT_OPEN_SEARCH = 0,
        REACH_LAUNCHER_RESULT_RUN_TERMINAL_COMMAND = 1,
        REACH_LAUNCHER_RESULT_OPEN_LAYOUT = 2
    } reach_launcher_result_action_kind;

    typedef struct reach_launcher_layout_result
    {
        uint32_t id;
        reach_snap_layout shape;
        uint16_t icons[REACH_SNAP_LAYOUT_MAX_SPOTS][REACH_SEARCH_RESULT_PATH_CAPACITY];
    } reach_launcher_layout_result;

    typedef union reach_launcher_result_payload
    {
        reach_search_candidate search;
        uint16_t terminal_command[REACH_MAX_SEARCH_CHARS + 1];
        reach_launcher_layout_result layout;
    } reach_launcher_result_payload;

    typedef enum reach_launcher_group_kind
    {
        REACH_LAUNCHER_GROUP_BEST_MATCH = 0,
        REACH_LAUNCHER_GROUP_APPS = 1,
        REACH_LAUNCHER_GROUP_FILES = 2,
        REACH_LAUNCHER_GROUP_COUNT = 3
    } reach_launcher_group_kind;

    typedef struct reach_launcher_group_info
    {
        int32_t present;
        size_t first_row;
        size_t row_count;
        size_t match_count;
        int32_t match_count_open;
        float header_y_dp;
    } reach_launcher_group_info;

    typedef struct reach_launcher_result
    {
        uint16_t title[REACH_SEARCH_RESULT_NAME_CAPACITY];
        uint16_t subtitle[REACH_SEARCH_RESULT_PATH_CAPACITY];
        uint16_t full_path[REACH_SEARCH_RESULT_PATH_CAPACITY];
        uint16_t icon_path[REACH_SEARCH_RESULT_PATH_CAPACITY];
        reach_search_result_kind visual_kind;
        reach_launcher_result_action_kind action;
        reach_launcher_result_payload payload;
        uint8_t group;
        float y_dp;
    } reach_launcher_result;

    typedef struct reach_dock_model
    {
        float height;
        float icon_size;
        float gap;
        int32_t visible;
    } reach_dock_model;

    typedef struct reach_launcher_model
    {
        int32_t open;
        uint16_t query[REACH_MAX_SEARCH_CHARS + 1];
        size_t query_length;
        reach_launcher_result results[REACH_SEARCH_MAX_RESULTS];
        size_t result_count;
        reach_launcher_group_info groups[REACH_LAUNCHER_GROUP_COUNT];
        reach_search_category category;
        int32_t categories_visible;
        int32_t category_empty;
        float content_height_dp;
        size_t selected_result_index;
        int32_t selection_moved;
        int32_t selection_none;
        size_t visible_result_capacity;
        int32_t search_error;
    } reach_launcher_model;

    void reach_dock_model_defaults(reach_dock_model *dock);

#ifdef __cplusplus
}
#endif

#endif
