#ifndef REACH_CORE_SAVED_LAYOUT_H
#define REACH_CORE_SAVED_LAYOUT_H

#include <stdint.h>

#include "reach/core/application.h"
#include "reach/core/snap_layout.h"

#ifdef __cplusplus
extern "C"
{
#endif

#define REACH_MAX_SAVED_LAYOUTS 32
#define REACH_MAX_WINDOW_PLACES 64
#define REACH_SAVED_LAYOUT_NAME_CAPACITY 64

    typedef struct reach_saved_app
    {
        uint16_t app_user_model_id[REACH_APPLICATION_TEXT_CAPACITY];
        uint16_t runtime_path[REACH_APPLICATION_TEXT_CAPACITY];
    } reach_saved_app;

    typedef struct reach_saved_layout_spot
    {
        reach_saved_app app;
        reach_application_launch_target launch;
        uint16_t icon_ref[REACH_APPLICATION_TEXT_CAPACITY];
        uint16_t name[REACH_SAVED_LAYOUT_NAME_CAPACITY];
    } reach_saved_layout_spot;

    typedef struct reach_saved_layout
    {
        uint32_t id;
        uint32_t monitor;
        reach_snap_layout layout;
        reach_saved_layout_spot spots[REACH_SNAP_LAYOUT_MAX_SPOTS];
    } reach_saved_layout;

    typedef struct reach_window_place
    {
        reach_saved_app app;
        uint32_t monitor;
        uint32_t spot;
        reach_snap_layout layout;
    } reach_window_place;

#ifdef __cplusplus
}
#endif

#endif
