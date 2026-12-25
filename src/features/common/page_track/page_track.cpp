#include "reach/features/common/page_track.h"

#include "reach/core/theme.h"

#include <math.h>
#include "reach/core/motion_presets.h"

static const float REACH_PAGE_MOTION_REFERENCE_SECONDS = 0.38f;

static const float REACH_PAGE_TRACK_SETTLED_PIXELS = 1.999f;

static void reach_page_track_start(reach_motion *track, float distance, float impulse,
                                   reach_motion_spec spec, double now_seconds)
{
    const float angular = spec.response_seconds > 0.0f ? 6.2831853f / spec.response_seconds : 0.0f;
    const float velocity = reach_motion_active_at(track, now_seconds)
                               ? reach_motion_velocity_at(track, now_seconds)
                               : 0.0f;
    reach_motion_start_spec_at(track, reach_motion_value_at(track, now_seconds) + distance, 0.0f,
                               velocity + impulse * angular * 2.7182818f, spec, now_seconds);
}

float reach_page_motion_scale(float animation_seconds)
{
    float scale = animation_seconds / REACH_PAGE_MOTION_REFERENCE_SECONDS;
    return animation_seconds > 0.0f && scale < 1e30f ? scale : 1.0f;
}

reach_motion_spec reach_page_track_spec(float animation_seconds)
{
    const float seconds =
        animation_seconds > 0.0f ? animation_seconds : REACH_PAGE_ANIMATION_SECONDS;
    return reach_motion_spec_scaled(reach_motion_preset_spec(REACH_MOTION_PRESET_SMOOTH),
                                    reach_page_motion_scale(seconds));
}

void reach_page_track_turn(reach_motion *track, float distance, reach_motion_spec spec,
                           double now_seconds)
{
    if (track != nullptr)
        reach_page_track_start(track, distance, 0.0f, spec, now_seconds);
}

void reach_page_track_bounce(reach_motion *track, float distance, reach_motion_spec spec,
                             double now_seconds)
{
    if (track != nullptr)
        reach_page_track_start(track, 0.0f, distance, spec, now_seconds);
}

int32_t reach_page_track_settled_at(const reach_motion *track, double at_seconds)
{
    if (track == nullptr)
        return 1;
    return fabsf(reach_motion_value_at(track, at_seconds) - track->to) <
               REACH_PAGE_TRACK_SETTLED_PIXELS &&
           fabsf(reach_motion_velocity_at(track, at_seconds)) <
               REACH_PAGE_TRACK_SETTLED_PIXELS * 60.0f;
}
