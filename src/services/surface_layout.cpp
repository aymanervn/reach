#include "reach/services/surface_layout.h"
#include "reach/core/surface_plane.h"

static uint32_t reach_layout_condition_bit(reach_layout_condition condition)
{
    return (uint32_t)1u << (uint32_t)condition;
}

static int32_t reach_layout_condition_valid(reach_layout_condition condition)
{
    return (uint32_t)condition < (uint32_t)REACH_LAYOUT_CONDITION_COUNT;
}

static int32_t reach_layout_plane_valid(reach_surface_plane plane)
{
    return plane == REACH_SURFACE_PLANE_DESKTOP || plane == REACH_SURFACE_PLANE_APPS ||
           plane == REACH_SURFACE_PLANE_SHELL;
}

static reach_layout_participant_state *
reach_layout_participant_at(reach_layout *layout, reach_layout_participant participant)
{
    if (layout == nullptr || (size_t)participant >= layout->participant_count)
    {
        return nullptr;
    }
    return &layout->participants[participant];
}

reach_result reach_layout_register(reach_layout *layout, reach_surface_plane plane, int32_t layer,
                                   reach_layout_participant *out_participant)
{
    REACH_ASSERT_UI_THREAD();
    if (layout == nullptr || out_participant == nullptr || !reach_layout_plane_valid(plane))
    {
        return REACH_INVALID_ARGUMENT;
    }
    if (layout->participant_count >= REACH_LAYOUT_MAX_PARTICIPANTS)
    {
        return REACH_ERROR;
    }
    for (size_t index = 0; index < layout->participant_count; ++index)
    {
        if (layout->participants[index].plane == plane &&
            layout->participants[index].layer == layer)
        {
            return REACH_INVALID_ARGUMENT;
        }
    }

    reach_layout_participant_state *state = &layout->participants[layout->participant_count];
    *state = {};
    state->plane = plane;
    state->layer = layer;
    state->wants_visible = 1;

    *out_participant = (reach_layout_participant)layout->participant_count;
    ++layout->participant_count;
    return REACH_OK;
}

reach_result reach_layout_register_visibility(reach_layout *layout,
                                              reach_layout_participant participant,
                                              reach_layout_condition condition, int32_t visible)
{
    REACH_ASSERT_UI_THREAD();
    reach_layout_participant_state *state = reach_layout_participant_at(layout, participant);
    if (state == nullptr || !reach_layout_condition_valid(condition))
    {
        return REACH_INVALID_ARGUMENT;
    }

    state->visibility_conditions |= reach_layout_condition_bit(condition);
    state->visibility_overrides[condition] = visible ? 1 : 0;
    return REACH_OK;
}

void reach_layout_set_condition(reach_layout *layout, reach_layout_condition condition,
                                int32_t active)
{
    REACH_ASSERT_UI_THREAD();
    if (layout == nullptr || !reach_layout_condition_valid(condition))
    {
        return;
    }

    uint32_t bit = reach_layout_condition_bit(condition);
    if (active)
    {
        layout->active_conditions |= bit;
    }
    else
    {
        layout->active_conditions &= ~bit;
    }
}

void reach_layout_set_visible(reach_layout *layout, reach_layout_participant participant,
                              int32_t wants_visible)
{
    REACH_ASSERT_UI_THREAD();
    reach_layout_participant_state *state = reach_layout_participant_at(layout, participant);
    if (state != nullptr)
    {
        state->wants_visible = wants_visible ? 1 : 0;
    }
}

static reach_layout_entry reach_layout_resolve_participant(const reach_layout *layout, size_t index)
{
    const reach_layout_participant_state *state = &layout->participants[index];

    reach_layout_entry entry = {};
    entry.participant = (reach_layout_participant)index;
    entry.plane = state->plane;
    entry.layer = state->layer;
    entry.visible = state->wants_visible ? 1 : 0;

    int32_t visibility_overridden = 0;

    for (uint32_t condition = 0; condition < (uint32_t)REACH_LAYOUT_CONDITION_COUNT; ++condition)
    {
        uint32_t bit = (uint32_t)1u << condition;
        if ((layout->active_conditions & bit) == 0 || (state->visibility_conditions & bit) == 0)
        {
            continue;
        }
        int32_t candidate = state->visibility_overrides[condition];
        if (!visibility_overridden || candidate < entry.visible)
        {
            entry.visible = candidate;
            visibility_overridden = 1;
        }
    }

    return entry;
}

void reach_layout_resolve(const reach_layout *layout, reach_layout_plan *out_plan)
{
    REACH_ASSERT_UI_THREAD();
    if (out_plan == nullptr)
    {
        return;
    }

    *out_plan = {};
    if (layout == nullptr)
    {
        return;
    }

    for (size_t index = 0; index < layout->participant_count; ++index)
    {
        reach_layout_entry entry = reach_layout_resolve_participant(layout, index);

        size_t at = out_plan->count;
        while (at > 0 &&
               reach_surface_outranks(entry.plane, entry.layer, out_plan->entries[at - 1].plane,
                                      out_plan->entries[at - 1].layer))
        {
            out_plan->entries[at] = out_plan->entries[at - 1];
            --at;
        }
        out_plan->entries[at] = entry;
        ++out_plan->count;
    }
}

int32_t reach_layout_plan_equal(const reach_layout_plan *left, const reach_layout_plan *right)
{
    REACH_ASSERT_UI_THREAD();
    if (left == nullptr || right == nullptr)
    {
        return left == right ? 1 : 0;
    }
    if (left->count != right->count)
    {
        return 0;
    }

    for (size_t index = 0; index < left->count; ++index)
    {
        if (left->entries[index].participant != right->entries[index].participant ||
            left->entries[index].plane != right->entries[index].plane ||
            left->entries[index].layer != right->entries[index].layer ||
            left->entries[index].visible != right->entries[index].visible)
        {
            return 0;
        }
    }
    return 1;
}
