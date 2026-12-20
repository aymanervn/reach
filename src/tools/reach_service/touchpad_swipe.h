#ifndef REACH_TOOLS_REACH_SERVICE_TOUCHPAD_SWIPE_H
#define REACH_TOOLS_REACH_SERVICE_TOUCHPAD_SWIPE_H

#include "../../adapters/windows/touchpad_frame.h"

#include "reach/core/ui_events.h"

#include <stddef.h>
#include <stdint.h>

static const float REACH_TOUCHPAD_SWIPE_LOCK_FRACTION = 0.08f;
static const float REACH_TOUCHPAD_SWIPE_SLOW_STEP_FRACTION = 0.20f;
static const float REACH_TOUCHPAD_SWIPE_FAST_STEP_FRACTION = 0.10f;
static const float REACH_TOUCHPAD_SWIPE_SLOW_SPEED = 0.15f;
static const float REACH_TOUCHPAD_SWIPE_FAST_SPEED = 0.6f;

typedef enum reach_touchpad_swipe_phase
{
    REACH_TOUCHPAD_SWIPE_IDLE = 0,
    REACH_TOUCHPAD_SWIPE_TRACKING = 1,
    REACH_TOUCHPAD_SWIPE_SWITCHING = 2,
    REACH_TOUCHPAD_SWIPE_SETTLED = 3
} reach_touchpad_swipe_phase;

typedef struct reach_touchpad_swipe
{
    reach_touchpad_swipe_phase phase;
    uint32_t finger_count;
    float origin_x;
    float origin_y;
    float step_anchor_x;
    float speed;
    float last_x;
    double last_time_seconds;
} reach_touchpad_swipe;

float reach_touchpad_swipe_step_fraction(const reach_touchpad_swipe *swipe);

size_t reach_touchpad_swipe_update(reach_touchpad_swipe *swipe, const reach_touchpad_frame *frame,
                                   reach_ui_event_type *out_events, size_t capacity);

int32_t reach_touchpad_swipe_switching(const reach_touchpad_swipe *swipe);

void reach_touchpad_swipe_abandon(reach_touchpad_swipe *swipe);

#endif
