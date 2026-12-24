#include "battery_internal.h"
#include "battery_common.h"

reach_battery_pointer_action_kind reach_battery_hit_test(const reach_battery_state *state,
                                                         int32_t x, int32_t y)
{
    if (state == nullptr || !state->open)
    {
        return REACH_BATTERY_POINTER_ACTION_NONE;
    }
    reach_rect_f32 surface_bounds = {0.0f, 0.0f, state->bounds.width, state->bounds.height};
    if (!reach_rect_contains_inclusive(surface_bounds, (float)x, (float)y))
    {
        return REACH_BATTERY_POINTER_ACTION_DISMISS;
    }
    if (reach_rect_contains_inclusive(state->saver_row, (float)x, (float)y))
    {
        return REACH_BATTERY_POINTER_ACTION_TOGGLE_SAVER;
    }
    return REACH_BATTERY_POINTER_ACTION_NONE;
}
