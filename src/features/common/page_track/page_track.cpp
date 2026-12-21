#include "reach/features/common/page_track.h"

#include "reach/core/theme.h"

#include <math.h>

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

reach_motion_spec reach_page_track_spec(float animation_seconds)
{
    const reach_theme *theme = reach_theme_default();
    const float seconds =
        animation_seconds > 0.0f ? animation_seconds : theme->stage_animation_seconds;
    return reach_motion_spec_scaled(reach_theme_motion_preset(theme, REACH_MOTION_PRESET_SMOOTH),
                                    reach_theme_stage_motion_scale(theme, seconds));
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
