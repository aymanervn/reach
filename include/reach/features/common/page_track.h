#ifndef REACH_FEATURES_COMMON_PAGE_TRACK_H
#define REACH_FEATURES_COMMON_PAGE_TRACK_H

#include "reach/support/motion.h"

#define REACH_PAGE_TRACK_BOUNCE_DISTANCE 48.0f

#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

#define REACH_PAGE_ANIMATION_SECONDS 0.30f

    float reach_page_motion_scale(float animation_seconds);
    reach_motion_spec reach_page_track_spec(float animation_seconds);
    void reach_page_track_turn(reach_motion *track, float distance, reach_motion_spec spec,
                               double now_seconds);
    void reach_page_track_bounce(reach_motion *track, float distance, reach_motion_spec spec,
                                 double now_seconds);
    int32_t reach_page_track_settled_at(const reach_motion *track, double at_seconds);

#ifdef __cplusplus
}
#endif

#endif
