#include "dock_internal.h"
#include "dock_attention.h"

#include "dock_metrics.h"
#include "reach/support/util.h"

#include <math.h>

static void reach_dock_attention_slot_advance(reach_dock_attention_slot *slot, double start)
{
    const reach_dock_metrics &metrics = reach_dock_metrics_values;
    ++slot->hop_phase;
    const int32_t cycle_steps = metrics.attention_bounce_count + 1;
    const int32_t cycle = (slot->hop_phase - 2) / cycle_steps;
    const int32_t step = (slot->hop_phase - 2) % cycle_steps;
    const int32_t resting = step == metrics.attention_bounce_count;
    if (cycle >= metrics.attention_bounce_cycles ||
        (resting && cycle == metrics.attention_bounce_cycles - 1))
    {
        reach_motion_set(&slot->hop, 0.0f);
        slot->hop_phase = 0;
        slot->hop_phase_end = 0.0;
        return;
    }
    if (resting)
    {
        reach_motion_set(&slot->hop, 0.0f);
        slot->hop_phase_end = start + metrics.attention_bounce_rest_seconds;
        return;
    }
    const float height = metrics.attention_bounce_heights[step];
    const double duration = metrics.attention_bounce_seconds * sqrt((double)height);
    reach_motion climb = slot->hop;
    reach_motion_start_at(&climb, 0.0f, 1.0f, duration, REACH_EASING_LINEAR, start);
    const reach_motion remaining = reach_motion_affine(&climb, -1.0f, 1.0f);
    reach_motion arc = {};
    const reach_result result = reach_motion_multiply(&climb, &remaining, &arc);
    REACH_ASSERT(result == REACH_OK);
    (void)result;
    slot->hop = reach_motion_affine(&arc, 4.0f * height, 0.0f);
    slot->hop_phase_end = start + duration;
}

int32_t reach_dock_attention_take_changed(reach_dock_attention *attention,
                                          const reach_window_tracking *windows)
{
    const uint32_t generation = reach_window_tracking_attention_generation(windows);
    if (attention->generation == generation)
    {
        return 0;
    }
    attention->generation = generation;
    return 1;
}

uint32_t reach_dock_attention_newest_request(const reach_window_tracking *windows,
                                             const reach_dock_item_model *item)
{
    uint32_t newest = 0;
    for (size_t index = 0; index < item->instance_count; ++index)
    {
        const uint32_t request =
            reach_window_tracking_attention_request(windows, item->instances[index]);
        newest = request > newest ? request : newest;
    }
    return newest;
}

uintptr_t reach_dock_attention_window(const reach_window_tracking *windows,
                                      const reach_dock_item_model *item)
{
    for (size_t index = 0; index < item->instance_count; ++index)
    {
        if (reach_window_tracking_attention_request(windows, item->instances[index]) != 0)
        {
            return item->instances[index];
        }
    }
    return 0;
}

int32_t reach_dock_attention_slot_observe(reach_dock_attention_slot *slot, uint32_t newest_request,
                                          int32_t bar_hidden, double now)
{
    const reach_dock_metrics &metrics = reach_dock_metrics_values;
    slot->asking = newest_request != 0;
    if (!slot->asking)
    {
        if (slot->hop_phase > 0)
        {
            slot->hop_phase = 0;
            slot->hop_phase_end = 0.0;
            reach_motion_start_spec_at(&slot->hop, reach_motion_value_at(&slot->hop, now), 0.0f,
                                       reach_motion_velocity_at(&slot->hop, now),
                                       metrics.attention_hop_settle, now);
        }
        return 0;
    }
    if (newest_request <= slot->seen_request)
    {
        return 0;
    }
    slot->seen_request = newest_request;
    if (slot->hop_phase == 0)
    {
        reach_motion_set(&slot->hop, 0.0f);
        slot->hop_phase = 1;
        slot->hop_phase_end = now + metrics.attention_hidden_hop_delay_seconds;
        if (!bar_hidden)
        {
            reach_dock_attention_slot_advance(slot, now);
        }
    }
    return 1;
}

int32_t reach_dock_attention_slot_tick(reach_dock_attention_slot *slot, const reach_motion *slide,
                                       double now)
{
    if (slot->hop_phase == 1 && reach_motion_active_at(slide, now))
    {
        const double slide_seen = slide->spring_response > 0.0f
                                      ? slide->started_seconds + slide->spring_response
                                      : reach_motion_deadline(slide);
        slot->hop_phase_end = fmax(slot->hop_phase_end, slide_seen);
    }
    int32_t advanced = 0;
    while (slot->hop_phase > 0 && now >= slot->hop_phase_end)
    {
        reach_dock_attention_slot_advance(slot, slot->hop_phase_end);
        advanced = 1;
    }
    return advanced;
}

double reach_dock_attention_slot_deadline(const reach_dock_attention_slot *slot)
{
    return slot->hop_phase > 0 ? slot->hop_phase_end : 0.0;
}

reach_motion reach_dock_attention_slot_hop(const reach_dock_attention_slot *slot, double now)
{
    return slot->hop_phase > 0 || reach_motion_active_at(&slot->hop, now) ? slot->hop
                                                                          : reach_motion{};
}

void reach_dock_attention_update_hold(reach_dock_attention *attention, int32_t asking,
                                      int32_t started, double now)
{
    if (!asking)
    {
        attention->hold_deadline = 0.0;
    }
    else if (started)
    {
        attention->hold_deadline = now + reach_dock_metrics_values.attention_hold_linger_seconds;
    }
}

int32_t reach_dock_attention_tick_hold(reach_dock_attention *attention, int32_t hopping, double now)
{
    if (attention->hold_deadline <= 0.0)
    {
        return 0;
    }
    if (hopping)
    {
        attention->hold_deadline =
            fmax(attention->hold_deadline,
                 now + reach_dock_metrics_values.attention_hold_linger_seconds);
    }
    if (now < attention->hold_deadline)
    {
        return 0;
    }
    attention->hold_deadline = 0.0;
    return 1;
}

float reach_dock_attention_hop_height(const reach_theme *theme, const reach_dock_layout *layout,
                                      float dpi_scale, reach_rect_f32 icon)
{
    const reach_dock_metrics &metrics = reach_dock_metrics_values;
    const reach_shadow_pad pad = reach_theme_shadow_pad(&theme->shadow, dpi_scale);
    const float overhang = metrics.attention_badge_overhang * layout->content_scale;
    float headroom;
    if (reach_dock_position_is_vertical(layout->position))
    {
        headroom = layout->position == REACH_CONFIG_DOCK_POSITION_LEFT
                       ? layout->bounds.width - (icon.x + icon.width) + pad.right - overhang
                       : icon.x + pad.left - overhang;
        return fmaxf(0.0f, fminf(metrics.attention_hop_height_ratio * icon.width, headroom));
    }
    headroom = icon.y + pad.top - overhang;
    return fmaxf(0.0f, fminf(metrics.attention_hop_height_ratio * icon.height, headroom));
}
