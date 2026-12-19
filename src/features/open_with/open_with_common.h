#ifndef REACH_FEATURES_OPEN_WITH_COMMON_H
#define REACH_FEATURES_OPEN_WITH_COMMON_H

#include "reach/features/common/presentation.h"
#include "reach/features/common/pressable.h"
#include "reach/features/common/scroll_view.h"
#include "reach/features/open_with.h"

static constexpr size_t REACH_OPEN_WITH_TARGET_CAPACITY = REACH_FILE_HANDLER_CAPACITY + 1;
static constexpr size_t REACH_OPEN_WITH_NO_TARGET = REACH_OPEN_WITH_TARGET_CAPACITY;

struct reach_open_with_layout
{
    reach_rect_f32 bounds;
    reach_rect_f32 title;
    reach_rect_f32 subtitle;
    reach_rect_f32 viewport;
    reach_rect_f32 separator;
    reach_rect_f32 browse;
    float row_height;
    float row_width;
};

struct reach_open_with
{
    int32_t open;
    int32_t game_mode;
    int32_t started;
    int32_t content_changed;
    size_t selected;
    size_t hovered;
    reach_file_open_request request;
    reach_open_with_layout layout;
    float layout_scale;
    reach_scroll_view scroll;
    reach_pressable pressable;
    reach_motion hover[REACH_OPEN_WITH_TARGET_CAPACITY];
    reach_motion_spec fade_in;
    reach_motion_spec fade_out;
    reach_feature_transition transition;
    reach_file_handlers_port port;
    reach_icon_service *icons;
    reach_open_with_routes routes;
    void (*request_update)(void *user);
    void *request_update_user;
};

reach_rect_f32 reach_open_with_target_bounds(const reach_open_with *open_with, size_t target);

#endif
