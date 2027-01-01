#include "reach/features/common/presentation.h"

#include <math.h>
#include "reach/core/motion_presets.h"

static const float REACH_POPUP_RISE_DISTANCE = 10.0f;
static const float REACH_POPUP_RISE_SCALE = 0.97f;

static void reach_feature_transition_apply_theme(reach_feature_transition *transition)
{
    transition->fade_in = reach_motion_preset_spec(
        transition->rises ? REACH_MOTION_PRESET_POPUP_FADE_IN : REACH_MOTION_PRESET_CARD_FADE_IN);
    transition->fade_out = reach_motion_preset_spec(REACH_MOTION_PRESET_CARD_FADE_OUT);
    transition->rise_in = reach_motion_preset_spec(REACH_MOTION_PRESET_POPUP_RISE);
    if (!transition->has_rise_override)
    {
        transition->rise_distance = REACH_POPUP_RISE_DISTANCE;
        transition->rise_scale = REACH_POPUP_RISE_SCALE;
    }
}

void reach_feature_transition_enable_rise(reach_feature_transition *transition)
{
    if (transition == nullptr)
        return;
    transition->rises = 1;
    reach_feature_transition_apply_theme(transition);
}

void reach_feature_transition_set_rise_profile(reach_feature_transition *transition, float distance,
                                               float scale)
{
    if (transition == nullptr)
        return;
    transition->rises = 1;
    transition->has_rise_override = 1;
    transition->rise_distance = distance > 0.0f ? distance : 0.0f;
    transition->rise_scale = scale;
    reach_feature_transition_apply_theme(transition);
}

void reach_feature_transition_init(reach_feature_transition *transition, int32_t direction)
{
    if (transition == nullptr)
        return;
    *transition = {};
    transition->direction = direction;
    transition->dpi_scale = 1.0f;
    reach_feature_transition_apply_theme(transition);
    reach_feature_transition_reset(transition);
}

void reach_feature_transition_reset(reach_feature_transition *transition)
{
    if (transition == nullptr)
        return;
    transition->visible = 0;
    transition->target_open = 0;
    transition->completion_seconds = 0.0;
    reach_motion_set(&transition->opacity, 0.0f);
    reach_motion_set(&transition->rise, 0.0f);
}

void reach_feature_transition_show(reach_feature_transition *transition)
{
    if (transition == nullptr)
        return;
    transition->visible = 1;
    transition->target_open = 1;
    transition->completion_seconds = 0.0;
    reach_motion_set(&transition->opacity, 1.0f);
    reach_motion_set(&transition->rise, 1.0f);
}

void reach_feature_transition_configure(reach_feature_transition *transition, float dpi_scale,
                                        int32_t direction)
{
    if (transition == nullptr)
        return;
    reach_feature_transition_apply_theme(transition);
    transition->dpi_scale = dpi_scale > 0.0f ? dpi_scale : 1.0f;
    transition->direction = direction;
    if (!transition->visible)
        reach_motion_set(&transition->opacity, 0.0f);
}

void reach_feature_transition_set_anchor(reach_feature_transition *transition, float x, float y)
{
    if (transition == nullptr || !isfinite(x) || !isfinite(y))
        return;
    transition->anchor_x = x;
    transition->anchor_y = y;
    transition->has_anchor = 1;
}

void reach_feature_transition_set_trigger(reach_feature_transition *transition,
                                          reach_rect_f32 surface_bounds, float trigger_axis)
{
    if (transition == nullptr)
        return;
    float width = fmaxf(0.0f, surface_bounds.width);
    float height = fmaxf(0.0f, surface_bounds.height);
    float anchor_x = fminf(fmaxf(trigger_axis - surface_bounds.x, 0.0f), width);
    float anchor_y = transition->direction == REACH_FEATURE_TRANSITION_FROM_ABOVE ? 0.0f
                     : transition->direction == REACH_FEATURE_TRANSITION_FROM_BELOW
                         ? height
                         : fminf(fmaxf(trigger_axis - surface_bounds.y, 0.0f), height);
    if (transition->direction == REACH_FEATURE_TRANSITION_FROM_LEFT)
        anchor_x = 0.0f;
    else if (transition->direction == REACH_FEATURE_TRANSITION_FROM_RIGHT)
        anchor_x = width;
    reach_feature_transition_set_anchor(transition, anchor_x, anchor_y);
}

int32_t reach_feature_transition_set_open(reach_feature_transition *transition, int32_t open)
{
    if (transition == nullptr)
        return 0;
    int32_t target = open ? 1 : 0;
    if (transition->target_open == target &&
        (target || !transition->visible || reach_feature_transition_active(transition)))
        return 0;
    transition->target_open = target;
    if (target && !transition->visible)
    {
        transition->visible = 1;
        reach_motion_set(&transition->opacity, 0.0f);
        reach_motion_set(&transition->rise, 0.0f);
    }
    if (transition->visible)
    {
        double now_seconds = reach_motion_now_seconds();
        reach_motion_animate_spec_to_at(&transition->opacity, target ? 1.0f : 0.0f,
                                        target ? transition->fade_in : transition->fade_out,
                                        now_seconds);
        transition->completion_seconds = reach_motion_deadline(&transition->opacity);
        if (!transition->rises)
            reach_motion_set(&transition->rise, 1.0f);
        else if (target)
        {
            reach_motion_animate_spec_to_at(&transition->rise, 1.0f, transition->rise_in,
                                            now_seconds);
            transition->completion_seconds =
                fmax(transition->completion_seconds, reach_motion_deadline(&transition->rise));
        }
        else
            reach_motion_set(&transition->rise,
                             reach_motion_value_at(&transition->rise, now_seconds));
        if (transition->completion_seconds == 0.0)
            transition->completion_seconds = now_seconds;
    }
    return 1;
}

int32_t reach_feature_transition_tick(reach_feature_transition *transition, double delta_seconds)
{
    (void)delta_seconds;
    if (!reach_feature_transition_needs_update(transition))
        return 0;
    transition->completion_seconds = 0.0;
    if (!transition->target_open)
        transition->visible = 0;
    else
    {
        reach_motion_set(&transition->opacity, 1.0f);
        reach_motion_set(&transition->rise, 1.0f);
    }
    return 1;
}

int32_t reach_feature_transition_visible(const reach_feature_transition *transition)
{
    return transition != nullptr && transition->visible;
}

int32_t reach_feature_transition_active(const reach_feature_transition *transition)
{
    return transition != nullptr && reach_motion_active(&transition->opacity);
}

int32_t reach_feature_transition_needs_update(const reach_feature_transition *transition)
{
    return transition != nullptr && transition->completion_seconds > 0.0 &&
           reach_motion_wait_ms(transition->completion_seconds) == 0;
}

double reach_feature_transition_exit_seconds(const reach_feature_transition *transition)
{
    return transition != nullptr && transition->fade_out.easing != REACH_EASING_SPRING
               ? transition->fade_out.duration_seconds
               : 0.0;
}

void reach_feature_transition_presentation(const reach_feature_transition *transition,
                                           reach_feature_surface_geometry *geometry)
{
    if (transition == nullptr || geometry == nullptr)
        return;
    geometry->deadline_seconds = transition->completion_seconds;
    geometry->wait_for_presentation = !transition->target_open;
    geometry->presentation.retained = 1;
    geometry->presentation.max_scale = 1.0f;
    geometry->presentation.translation_bounds = {};
    geometry->presentation.group.opacity = transition->opacity;
    reach_motion_set(&geometry->presentation.group.scale, 1.0f);
    reach_motion_set(&geometry->presentation.group.x, 0.0f);
    reach_motion_set(&geometry->presentation.group.y, 0.0f);
    if (transition->rises)
    {
        float distance = transition->rise_distance * transition->dpi_scale;
        geometry->presentation.group.scale = reach_motion_affine(
            &transition->rise, 1.0f - transition->rise_scale, transition->rise_scale);
        if (distance > 0.0f)
        {
            const int32_t horizontal =
                transition->direction == REACH_FEATURE_TRANSITION_FROM_LEFT ||
                transition->direction == REACH_FEATURE_TRANSITION_FROM_RIGHT;
            float start = transition->direction == REACH_FEATURE_TRANSITION_FROM_ABOVE ||
                                  transition->direction == REACH_FEATURE_TRANSITION_FROM_LEFT
                              ? -distance
                              : distance;
            if (horizontal)
            {
                geometry->presentation.group.x =
                    reach_motion_affine(&transition->rise, -start, start);
                geometry->presentation.translation_bounds = {fminf(start, 0.0f), 0.0f, distance,
                                                             0.0f};
            }
            else
            {
                geometry->presentation.group.y =
                    reach_motion_affine(&transition->rise, -start, start);
                geometry->presentation.translation_bounds = {0.0f, fminf(start, 0.0f), 0.0f,
                                                             distance};
            }
        }
    }
    reach_rect_f32 bounds = geometry->visible_bounds;
    const int32_t side_rise = transition->direction == REACH_FEATURE_TRANSITION_FROM_LEFT ||
                              transition->direction == REACH_FEATURE_TRANSITION_FROM_RIGHT;
    float anchor_x = transition->has_anchor ? transition->anchor_x
                     : transition->direction == REACH_FEATURE_TRANSITION_FROM_LEFT ? 0.0f
                     : transition->direction == REACH_FEATURE_TRANSITION_FROM_RIGHT
                         ? bounds.width
                         : bounds.width * 0.5f;
    float anchor_y = transition->has_anchor ? transition->anchor_y
                     : side_rise            ? bounds.height * 0.5f
                     : transition->direction == REACH_FEATURE_TRANSITION_FROM_ABOVE ? 0.0f
                                                                                    : bounds.height;
    reach_motion_set(&geometry->presentation.center_x, anchor_x);
    reach_motion_set(&geometry->presentation.center_y, anchor_y);
}
