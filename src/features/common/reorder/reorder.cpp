#include "reach/features/common/reorder.h"

#include "reach/support/util.h"

#include <math.h>

static const float REACH_REORDER_MINIMUM_TRAVEL = 0.5f;
static const float REACH_REORDER_REVEAL_THRESHOLD = 0.7f;

static reach_motion_spec reach_reorder_spec(const reach_theme *theme, reach_motion_preset preset)
{
    return reach_theme_motion_preset(theme != nullptr ? theme : reach_theme_default(), preset);
}

static reach_motion reach_reorder_still(float value)
{
    reach_motion motion = {};
    reach_motion_set(&motion, value);
    return motion;
}

void reach_reorder_drag_reset(reach_reorder_drag *drag)
{
    if (drag == nullptr)
    {
        return;
    }
    *drag = {};
    reach_draggable_init(&drag->gesture);
    drag->key = REACH_REORDER_KEY_NONE;
    reach_motion_set(&drag->snap, 0.0f);
}

void reach_reorder_drag_begin(reach_reorder_drag *drag, uint64_t key, int32_t x, int32_t y,
                              float cursor, float position, double now_seconds)
{
    if (drag == nullptr || key == REACH_REORDER_KEY_NONE ||
        reach_draggable_tracking(&drag->gesture))
    {
        return;
    }
    reach_draggable_begin(&drag->gesture, key, x, y);
    drag->key = key;
    drag->position = position;
    drag->grab_offset = cursor - position;
    reach_drag_velocity_reset(&drag->velocity, position, now_seconds);
    reach_motion_set(&drag->snap, position);
}

int32_t reach_reorder_drag_move(reach_reorder_drag *drag, float cursor, float minimum,
                                float maximum, double now_seconds)
{
    if (drag == nullptr || !reach_draggable_moved(&drag->gesture))
    {
        return 0;
    }
    REACH_ASSERT(minimum <= maximum);
    float previous = drag->position;
    drag->position = fmaxf(minimum, fminf(maximum, cursor - drag->grab_offset));
    reach_drag_velocity_sample(&drag->velocity, drag->position, now_seconds);
    return drag->position != previous;
}

int32_t reach_reorder_drag_release(reach_reorder_drag *drag, const float *rest,
                                   const reach_theme *theme, double now_seconds)
{
    if (drag == nullptr || !reach_draggable_tracking(&drag->gesture))
    {
        return 0;
    }
    int32_t moved = reach_draggable_moved(&drag->gesture);
    reach_draggable_end(&drag->gesture, nullptr);
    if (moved && rest != nullptr)
    {
        reach_motion_start_spec_at(&drag->snap, drag->position, *rest,
                                   reach_drag_velocity_release(&drag->velocity, now_seconds),
                                   reach_reorder_spec(theme, REACH_MOTION_PRESET_SNAPPY),
                                   now_seconds);
    }
    else
    {
        drag->key = REACH_REORDER_KEY_NONE;
        reach_motion_set(&drag->snap, drag->position);
    }
    return moved;
}

int32_t reach_reorder_drag_active(const reach_reorder_drag *drag)
{
    return drag != nullptr && drag->key != REACH_REORDER_KEY_NONE &&
           (reach_draggable_tracking(&drag->gesture) || reach_motion_active(&drag->snap));
}

int32_t reach_reorder_drag_holds(const reach_reorder_drag *drag, uint64_t key)
{
    return reach_reorder_drag_active(drag) && drag->key == key;
}

float reach_reorder_drag_position(const reach_reorder_drag *drag)
{
    if (drag == nullptr)
    {
        return 0.0f;
    }
    return reach_motion_active(&drag->snap) ? reach_motion_value(&drag->snap) : drag->position;
}

reach_motion reach_reorder_drag_offset(const reach_reorder_drag *drag, float rest)
{
    if (drag == nullptr)
    {
        return reach_reorder_still(0.0f);
    }
    if (reach_draggable_tracking(&drag->gesture))
    {
        return reach_reorder_still(drag->position - rest);
    }
    return reach_motion_affine(&drag->snap, 1.0f, -rest);
}

void reach_reorder_slides_reset(reach_reorder_slide *slides, size_t capacity)
{
    for (size_t index = 0; slides != nullptr && index < capacity; ++index)
    {
        slides[index].key = REACH_REORDER_KEY_NONE;
        reach_motion_set(&slides[index].offset, 0.0f);
    }
}

void reach_reorder_slide_start(reach_motion *offset, float distance, const reach_theme *theme,
                               double now_seconds)
{
    if (offset == nullptr)
    {
        return;
    }
    if (fabsf(distance) < REACH_REORDER_MINIMUM_TRAVEL)
    {
        reach_motion_set(offset, 0.0f);
        return;
    }
    reach_motion_start_spec_at(offset, distance, 0.0f, 0.0f,
                               reach_reorder_spec(theme, REACH_MOTION_PRESET_SMOOTH), now_seconds);
}

void reach_reorder_slides_rebind(reach_reorder_slide *slides, size_t capacity,
                                 const reach_reorder_position *previous, size_t previous_count,
                                 const reach_reorder_position *rest, size_t count,
                                 reach_reorder_drag *drag, const reach_theme *theme,
                                 double now_seconds)
{
    REACH_ASSERT(count <= capacity);
    if (slides == nullptr || count > capacity || (rest == nullptr && count > 0) ||
        (previous == nullptr && previous_count > 0))
    {
        return;
    }
    for (size_t index = 0; index < count; ++index)
    {
        uint64_t key = rest[index].key;
        float from = rest[index].value;
        slides[index].key = key;
        if (reach_reorder_drag_holds(drag, key))
        {
            if (reach_motion_active(&drag->snap) &&
                fabsf(drag->snap.to - from) >= REACH_REORDER_MINIMUM_TRAVEL)
            {
                reach_motion_animate_spec_to_at(
                    &drag->snap, from, reach_reorder_spec(theme, REACH_MOTION_PRESET_SNAPPY),
                    now_seconds);
            }
            reach_motion_set(&slides[index].offset, 0.0f);
            continue;
        }
        for (size_t at = 0; key != REACH_REORDER_KEY_NONE && at < previous_count; ++at)
        {
            if (previous[at].key == key)
            {
                from = previous[at].value;
                break;
            }
        }
        reach_reorder_slide_start(&slides[index].offset, from - rest[index].value, theme,
                                  now_seconds);
    }
    reach_reorder_slides_reset(slides + count, capacity - count);
}

reach_motion reach_reorder_slide_offset(const reach_reorder_slide *slide, uint64_t key)
{
    return slide != nullptr && key != REACH_REORDER_KEY_NONE && slide->key == key
               ? slide->offset
               : reach_reorder_still(0.0f);
}

void reach_reorder_open_start(reach_motion *opening, const reach_theme *theme, double now_seconds)
{
    if (opening != nullptr)
    {
        reach_motion_start_spec_at(opening, 0.0f, 1.0f, 0.0f,
                                   reach_reorder_spec(theme, REACH_MOTION_PRESET_SMOOTH),
                                   now_seconds);
    }
}

reach_motion reach_reorder_open_reveal(const reach_motion *opening)
{
    if (opening == nullptr)
    {
        return reach_reorder_still(1.0f);
    }
    const float slope = 1.0f / (1.0f - REACH_REORDER_REVEAL_THRESHOLD);
    reach_motion reveal =
        reach_motion_affine(opening, slope, -REACH_REORDER_REVEAL_THRESHOLD * slope);
    return reach_motion_clamp(&reveal, 0.0f, 1.0f);
}
