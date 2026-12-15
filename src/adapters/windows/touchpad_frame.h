#ifndef REACH_ADAPTERS_WINDOWS_TOUCHPAD_FRAME_H
#define REACH_ADAPTERS_WINDOWS_TOUCHPAD_FRAME_H

#include <stdint.h>

typedef struct reach_touchpad_frame
{
    uint32_t contact_count;
    uint32_t uncertain_count;
    float centroid_x;
    float centroid_y;
    float range_x;
    float range_y;
    double time_seconds;
} reach_touchpad_frame;

#endif
