#include "notification_list_common.h"

#include "reach/core/motion_presets.h"

#include <algorithm>
#include <math.h>

static const float REACH_NOTIFICATION_LIST_EXIT_END = 0.98f;
static const float REACH_NOTIFICATION_LIST_FADE_IN_SHARE = 0.25f;
static const float REACH_NOTIFICATION_LIST_SETTLED_PIXELS = 0.5f;
static const float REACH_NOTIFICATION_LIST_SETTLED_REMAINING = 0.02f;
static const uint32_t REACH_NOTIFICATION_LIST_NO_ROW = UINT32_MAX;

int32_t reach_notification_list_moving(const reach_notification_list_panel *panel)
{
    return panel->data != nullptr && panel->data->move != REACH_NOTIFICATION_LIST_MOVE_NONE;
}

reach_motion reach_notification_list_remaining(const reach_notification_list_panel *panel)
{
    reach_motion remaining = {};
    if (!reach_notification_list_moving(panel))
    {
        reach_motion_set(&remaining, 0.0f);
        return remaining;
    }
    const reach_notification_list_data *data = panel->data;
    if (data->move == REACH_NOTIFICATION_LIST_MOVE_HELD)
    {
        reach_motion_set(&remaining, 1.0f);
        return remaining;
    }
    if (data->shrink > 0.0f)
    {
        reach_motion_set(&remaining, reach_motion_value_at(&data->remaining, data->sample_seconds));
        return remaining;
    }
    return data->remaining;
}

reach_motion reach_notification_list_fade_in(const reach_motion *remaining, float fade)
{
    reach_motion hidden =
        reach_motion_affine(remaining, 1.0f / REACH_NOTIFICATION_LIST_FADE_IN_SHARE, 0.0f);
    hidden = reach_motion_clamp(&hidden, 0.0f, 1.0f);
    return reach_motion_affine(&hidden, -fade, 1.0f);
}

void reach_notification_list_sync_height(reach_notification_list_panel *panel)
{
    float height = panel->resting_height;
    if (reach_notification_list_moving(panel) && panel->data->shrink > 0.0f)
    {
        panel->data->sample_seconds = reach_motion_now_seconds();
        const reach_motion remaining = reach_notification_list_remaining(panel);
        height = roundf(height + panel->data->shrink * reach_motion_value(&remaining));
        height = fminf(height, fmaxf(panel->resting_height, panel->viewport_limit));
    }
    panel->state.viewport.height = height;
}

void reach_notification_list_capture_shown(reach_notification_list_panel *panel)
{
    reach_notification_list_snapshot *before = &panel->data->before;
    const reach_rect_f32 viewport = panel->state.viewport;
    const reach_motion remaining = reach_notification_list_remaining(panel);
    const float left = reach_motion_value(&remaining);
    before->scroll = reach_scroll_view_value_at(&panel->state.scroll, reach_motion_now_seconds());
    before->shown_count = 0;
    for (uint32_t index = 0; index < panel->state.row_count &&
                             before->shown_count < REACH_NOTIFICATION_LIST_EXIT_CAPACITY;
         ++index)
    {
        const reach_notification_list_row *row = &panel->data->rows[index];
        reach_rect_f32 bounds = reach_notification_list_row_rect(panel, row, before->scroll);
        bounds.y += panel->data->offsets[index] * left;
        if (bounds.y + bounds.height <= viewport.y || bounds.y >= viewport.y + viewport.height)
        {
            continue;
        }
        before->row_width = bounds.width;
        const uint32_t slot = before->shown_count++;
        reach_notification_list_shown_row *shown = &before->shown[slot];
        if (slot >= before->current_count || shown->index != index)
        {
            shown->index = index;
            shown->record = panel->data->list.records[row->record_index];
        }
    }
    before->current_count = before->shown_count;
}

void reach_notification_list_capture_rows(reach_notification_list_panel *panel)
{
    reach_notification_list_data *data = panel->data;
    reach_notification_list_snapshot *before = &data->before;
    const reach_motion remaining = reach_notification_list_remaining(panel);
    const float left = reach_motion_value(&remaining);
    before->current_count = 0;
    before->row_count = panel->state.row_count;
    before->viewport_height = panel->state.viewport.height;
    for (uint32_t index = 0; index < before->row_count; ++index)
    {
        const reach_motion opacity =
            reach_notification_list_fade_in(&remaining, data->fades[index]);
        before->rows[index] = data->rows[index];
        before->tops[index] = data->rows[index].y + data->offsets[index] * left - before->scroll;
        before->opacities[index] = reach_motion_value(&opacity);
    }
}

static uint32_t reach_notification_list_find_row(const reach_notification_list_row *rows,
                                                 uint32_t count, uint64_t key)
{
    for (uint32_t index = 0; index < count; ++index)
    {
        if (rows[index].key == key)
        {
            return index;
        }
    }
    return REACH_NOTIFICATION_LIST_NO_ROW;
}

static int32_t reach_notification_list_app_listed(const reach_notification_list_panel *panel,
                                                  uint64_t app_key)
{
    return std::any_of(panel->data->rows, panel->data->rows + panel->state.row_count,
                       [app_key](const reach_notification_list_row &row)
                       { return row.app_key == app_key; });
}

static int32_t reach_notification_list_row_gone(const reach_notification_list_panel *panel,
                                                const reach_notification_list_row *row)
{
    if (row->kind != REACH_NOTIFICATION_LIST_ROW_ITEM)
    {
        return !reach_notification_list_app_listed(panel, row->app_key);
    }
    const reach_notification_list &list = panel->data->list;
    return std::none_of(list.records, list.records + list.count,
                        [row](const reach_notification_record &record)
                        { return record.id == row->key; });
}

static int32_t reach_notification_list_any_removed(const reach_notification_list_panel *panel)
{
    const reach_notification_list_snapshot *before = &panel->data->before;
    for (uint32_t index = 0; index < before->row_count; ++index)
    {
        const reach_notification_list_row *row = &before->rows[index];
        if (reach_notification_list_find_row(panel->data->rows, panel->state.row_count, row->key) ==
                REACH_NOTIFICATION_LIST_NO_ROW &&
            (row->kind == REACH_NOTIFICATION_LIST_ROW_MORE ||
             reach_notification_list_row_gone(panel, row)))
        {
            return 1;
        }
    }
    return 0;
}

static reach_notification_list_exit *
reach_notification_list_take_exit(reach_notification_list_data *data)
{
    if (data->exit_count == REACH_NOTIFICATION_LIST_EXIT_CAPACITY)
    {
        std::copy(data->exits + 1, data->exits + data->exit_count, data->exits);
        --data->exit_count;
    }
    return &data->exits[data->exit_count++];
}

static void reach_notification_list_clear_exits(reach_notification_list_data *data)
{
    for (uint32_t index = 0; index < data->exit_count; ++index)
    {
        data->exits[index] = {};
    }
    data->exit_count = 0;
}

static void reach_notification_list_start_exits(reach_notification_list_panel *panel, float scroll,
                                                double now)
{
    reach_notification_list_data *data = panel->data;
    const reach_notification_list_snapshot *before = &data->before;
    for (uint32_t index = 0; index < data->exit_count; ++index)
    {
        data->exits[index].row.y += scroll - before->scroll;
    }
    for (uint32_t shown = 0; shown < before->shown_count; ++shown)
    {
        const uint32_t index = before->shown[shown].index;
        const reach_notification_list_row *row = &before->rows[index];
        if (reach_notification_list_find_row(data->rows, panel->state.row_count, row->key) !=
            REACH_NOTIFICATION_LIST_NO_ROW)
        {
            continue;
        }
        reach_notification_list_exit *exit = reach_notification_list_take_exit(data);
        exit->row = *row;
        exit->row.y = before->tops[index] + scroll;
        exit->record = before->shown[shown].record;
        exit->width = before->row_width;
        exit->opacity = before->opacities[index];
        exit->start_x =
            row->key == panel->swipe_key ? reach_motion_value_at(&panel->swipe_offset, now) : 0.0f;
        exit->slides = reach_notification_list_row_gone(panel, row);
        reach_motion_start_spec_at(&exit->progress, 0.0f, 1.0f, 0.0f,
                                   reach_motion_preset_spec(REACH_MOTION_PRESET_SNAPPY), now);
        data->exits_end_seconds = now + reach_motion_time_to_value_at(
                                            &exit->progress, REACH_NOTIFICATION_LIST_EXIT_END, now);
    }
}

static int32_t reach_notification_list_place_rows(reach_notification_list_panel *panel,
                                                  float scroll)
{
    reach_notification_list_data *data = panel->data;
    const reach_notification_list_snapshot *before = &data->before;
    int32_t changed = 0;
    for (uint32_t index = 0; index < panel->state.row_count; ++index)
    {
        const reach_notification_list_row *row = &data->rows[index];
        const uint32_t previous =
            reach_notification_list_find_row(before->rows, before->row_count, row->key);
        data->offsets[index] = 0.0f;
        data->fades[index] = 1.0f;
        if (previous != REACH_NOTIFICATION_LIST_NO_ROW)
        {
            const float offset = before->tops[previous] + scroll - row->y;
            data->offsets[index] =
                fmaxf(-panel->viewport_limit, fminf(offset, panel->viewport_limit));
            data->fades[index] = 1.0f - before->opacities[previous];
        }
        changed |= data->offsets[index] != 0.0f || data->fades[index] > 0.0f;
    }
    return changed;
}

void reach_notification_list_start_move(reach_notification_list_panel *panel, int32_t list_changed)
{
    reach_notification_list_data *data = panel->data;
    const int32_t was_moving = reach_notification_list_moving(panel);
    if (panel->state.status != REACH_NOTIFICATION_LIST_READY)
    {
        reach_notification_list_settle_move(panel);
        return;
    }
    if (!was_moving && !(list_changed && reach_notification_list_any_removed(panel)))
    {
        return;
    }
    const double now = reach_motion_now_seconds();
    const float scroll = reach_scroll_view_value_at(&panel->state.scroll, now);
    const int32_t rows_move = reach_notification_list_place_rows(panel, scroll);
    reach_notification_list_start_exits(panel, scroll, now);
    data->shrink = fmaxf(0.0f, data->before.viewport_height - panel->resting_height);
    if (data->exit_count == 0 && !rows_move && data->shrink <= 0.0f)
    {
        reach_notification_list_settle_move(panel);
        return;
    }
    if (data->exit_count == 0 || data->move == REACH_NOTIFICATION_LIST_MOVE_CLOSING)
    {
        data->close_seconds = now;
    }
    else if (data->move == REACH_NOTIFICATION_LIST_MOVE_NONE)
    {
        data->close_seconds = now + REACH_NOTIFICATION_LIST_CLOSE_UP_DELAY_SECONDS;
    }
    data->move = REACH_NOTIFICATION_LIST_MOVE_HELD;
    reach_notification_list_sync_height(panel);
}

void reach_notification_list_settle_move(reach_notification_list_panel *panel)
{
    if (!reach_notification_list_moving(panel))
    {
        return;
    }
    reach_notification_list_data *data = panel->data;
    data->move = REACH_NOTIFICATION_LIST_MOVE_NONE;
    data->shrink = 0.0f;
    std::fill(data->offsets, data->offsets + REACH_NOTIFICATION_LIST_ROW_CAPACITY, 0.0f);
    std::fill(data->fades, data->fades + REACH_NOTIFICATION_LIST_ROW_CAPACITY, 0.0f);
    reach_notification_list_clear_exits(data);
    reach_notification_list_sync_height(panel);
}

static void reach_notification_list_close_up(reach_notification_list_panel *panel, double now)
{
    reach_notification_list_data *data = panel->data;
    float travel = fmaxf(data->shrink, 1.0f);
    for (uint32_t index = 0; index < panel->state.row_count; ++index)
    {
        travel = fmaxf(travel, fabsf(data->offsets[index]));
    }
    reach_motion_start_spec_at(&data->remaining, 1.0f, 0.0f, 0.0f,
                               reach_motion_preset_spec(REACH_MOTION_PRESET_SNAPPY), now);
    const float settled = fminf(REACH_NOTIFICATION_LIST_SETTLED_PIXELS / travel,
                                REACH_NOTIFICATION_LIST_SETTLED_REMAINING);
    data->settle_seconds = now + reach_motion_time_to_value_at(&data->remaining, settled, now);
    if (data->exit_count > 0)
    {
        data->settle_seconds = fmax(data->settle_seconds, data->exits_end_seconds);
    }
    data->move = REACH_NOTIFICATION_LIST_MOVE_CLOSING;
}

int32_t reach_notification_list_advance_move(reach_notification_list_panel *panel, double now)
{
    if (!reach_notification_list_moving(panel))
    {
        return 0;
    }
    reach_notification_list_data *data = panel->data;
    int32_t changed = 0;
    if (data->exit_count > 0 && now >= data->exits_end_seconds)
    {
        reach_notification_list_clear_exits(data);
        changed = 1;
    }
    if (data->move == REACH_NOTIFICATION_LIST_MOVE_HELD && now >= data->close_seconds)
    {
        reach_notification_list_close_up(panel, now);
        changed = 1;
    }
    else if (data->move == REACH_NOTIFICATION_LIST_MOVE_CLOSING && now >= data->settle_seconds)
    {
        reach_notification_list_settle_move(panel);
        (void)reach_notification_list_refresh_hover(panel);
        changed = 1;
    }
    return changed;
}

double reach_notification_list_move_deadline(const reach_notification_list_panel *panel)
{
    if (!panel->state.open || !reach_notification_list_moving(panel))
    {
        return 0.0;
    }
    const reach_notification_list_data *data = panel->data;
    const double next = data->move == REACH_NOTIFICATION_LIST_MOVE_HELD ? data->close_seconds
                                                                        : data->settle_seconds;
    return data->exit_count > 0 ? fmin(next, data->exits_end_seconds) : next;
}
