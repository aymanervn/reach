#include "top_bar_internal.h"
#include "top_bar_window_push.h"

#include <new>

enum
{
    REACH_TOP_BAR_PUSH_MAX_WINDOWS = 32,
    REACH_TOP_BAR_PUSH_MAX_TOP_INSET = 64
};

typedef struct reach_top_bar_pushed_window
{
    uintptr_t window;
    reach_point_f32 origin;
    float top_inset;
    float applied_y;
} reach_top_bar_pushed_window;

struct reach_top_bar_window_push
{
    reach_app_control *apps;
    reach_window_tracking *windows;
    reach_top_bar_pushed_window pushed[REACH_TOP_BAR_PUSH_MAX_WINDOWS];
    size_t pushed_count;
    int32_t captured;
    int32_t recovered;
    float target_top;
};

reach_result reach_top_bar_window_push_create(reach_top_bar_window_push **out_push)
{
    if (out_push == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }
    reach_top_bar_window_push *push = new (std::nothrow) reach_top_bar_window_push();
    if (push == nullptr)
    {
        return REACH_ERROR;
    }
    *out_push = push;
    return REACH_OK;
}

void reach_top_bar_window_push_destroy(reach_top_bar_window_push *push)
{
    delete push;
}

void reach_top_bar_window_push_attach(reach_top_bar_window_push *push, reach_app_control *apps,
                                      reach_window_tracking *windows)
{
    if (push == nullptr)
    {
        return;
    }
    reach_top_bar_window_push_release(push);
    push->apps = apps;
    push->windows = windows;
    push->recovered = 0;
}

static int32_t reach_top_bar_push_window_on_monitor(reach_rect_f32 bounds, reach_rect_f32 monitor)
{
    if (bounds.width <= 0.0f || bounds.height <= 0.0f)
    {
        return 0;
    }
    float center_x = bounds.x + bounds.width * 0.5f;
    float center_y = bounds.y + bounds.height * 0.5f;
    return center_x >= monitor.x && center_x < monitor.x + monitor.width && center_y >= monitor.y &&
           center_y < monitor.y + monitor.height;
}

static int32_t reach_top_bar_push_window_pushable(const reach_top_bar_window_push *push,
                                                  const reach_window_snapshot *window)
{
    return push != nullptr && push->windows != nullptr && window != nullptr && window->visible &&
           !window->minimized && !window->behind_desktop && window->id != 0 &&
           reach_window_tracking_window_workspace(push->windows, window->id) ==
               reach_window_tracking_active_workspace(push->windows);
}

static reach_window_placement reach_top_bar_push_move(uintptr_t window, reach_point_f32 position,
                                                      int32_t last)
{
    reach_window_placement move = {};
    move.window = window;
    move.bounds.x = position.x;
    move.bounds.y = position.y;
    move.flags = REACH_WINDOW_PLACE_POSITION | (last ? REACH_WINDOW_PLACE_END : 0u);
    return move;
}

static void reach_top_bar_push_prune(reach_top_bar_window_push *push)
{
    if (push == nullptr || !push->captured || push->pushed_count == 0)
    {
        return;
    }
    reach_window_placement moves[REACH_TOP_BAR_PUSH_MAX_WINDOWS] = {};
    size_t move_count = 0;
    size_t write = 0;
    for (size_t read = 0; read < push->pushed_count; ++read)
    {
        const reach_top_bar_pushed_window *pushed = &push->pushed[read];
        const reach_window_snapshot *window =
            reach_window_tracking_window_by_id(push->windows, pushed->window);
        if (window == nullptr || !reach_top_bar_push_window_pushable(push, window))
        {
            if (window != nullptr && window->visible && !window->minimized &&
                window->behind_desktop && (int)pushed->applied_y != (int)pushed->origin.y)
            {
                moves[move_count] = reach_top_bar_push_move(pushed->window, pushed->origin, 1);
                ++move_count;
            }
            continue;
        }
        if (write != read)
        {
            push->pushed[write] = push->pushed[read];
        }
        ++write;
    }
    if (move_count > 0 && push->apps != nullptr)
    {
        (void)reach_app_control_stream_windows(push->apps, moves, move_count);
    }
    push->pushed_count = write;
}

static int32_t reach_top_bar_push_recover(reach_top_bar_window_push *push, reach_rect_f32 monitor)
{
    reach_window_placement moves[REACH_TOP_BAR_PUSH_MAX_WINDOWS] = {};
    size_t move_count = 0;

    const reach_window_snapshot *windows = reach_window_tracking_windows(push->windows);
    size_t window_count = reach_window_tracking_window_count(push->windows);
    if (windows == nullptr || window_count == 0)
    {
        return 0;
    }

    for (size_t index = 0; index < window_count && move_count < REACH_TOP_BAR_PUSH_MAX_WINDOWS;
         ++index)
    {
        const reach_window_snapshot *window = &windows[index];
        if (!reach_top_bar_push_window_pushable(push, window) || !window->maximized)
        {
            continue;
        }

        reach_rect_f32 bounds = {};
        reach_rect_f32 frame = {};
        if (reach_app_control_window_bounds(push->apps, window->id, &bounds) != REACH_OK ||
            reach_app_control_window_frame_bounds(push->apps, window->id, &frame) != REACH_OK ||
            !reach_top_bar_push_window_on_monitor(bounds, monitor))
        {
            continue;
        }
        if (frame.x == monitor.x && frame.y == monitor.y)
        {
            continue;
        }

        reach_point_f32 position = {bounds.x + (monitor.x - frame.x),
                                    bounds.y + (monitor.y - frame.y)};
        moves[move_count] = reach_top_bar_push_move(window->id, position, 1);
        ++move_count;
    }

    if (move_count > 0)
    {
        (void)reach_app_control_stream_windows(push->apps, moves, move_count);
    }
    return 1;
}

static void reach_top_bar_push_collect(reach_top_bar_window_push *push, reach_rect_f32 monitor)
{
    push->pushed_count = 0;

    const reach_window_snapshot *windows = reach_window_tracking_windows(push->windows);
    size_t window_count = reach_window_tracking_window_count(push->windows);
    if (windows == nullptr)
    {
        return;
    }

    for (size_t index = 0;
         index < window_count && push->pushed_count < REACH_TOP_BAR_PUSH_MAX_WINDOWS; ++index)
    {
        const reach_window_snapshot *window = &windows[index];
        if (!reach_top_bar_push_window_pushable(push, window))
        {
            continue;
        }

        reach_rect_f32 bounds = {};
        if (reach_app_control_window_bounds(push->apps, window->id, &bounds) != REACH_OK ||
            !reach_top_bar_push_window_on_monitor(bounds, monitor))
        {
            continue;
        }
        float top_inset = 0.0f;
        reach_rect_f32 frame = {};
        if (reach_app_control_window_frame_bounds(push->apps, window->id, &frame) == REACH_OK)
        {
            float inset = frame.y - bounds.y;
            if (inset > 0.0f && inset <= (float)REACH_TOP_BAR_PUSH_MAX_TOP_INSET)
            {
                top_inset = inset;
            }
        }
        if (bounds.y + top_inset >= push->target_top)
        {
            continue;
        }

        push->pushed[push->pushed_count].window = window->id;
        push->pushed[push->pushed_count].origin.x = bounds.x;
        push->pushed[push->pushed_count].origin.y = bounds.y;
        push->pushed[push->pushed_count].top_inset = top_inset;
        push->pushed[push->pushed_count].applied_y = bounds.y;
        ++push->pushed_count;
    }
}

int32_t reach_top_bar_window_push_any_trespassing(const reach_top_bar_window_push *push,
                                                  reach_rect_f32 monitor_bounds,
                                                  reach_rect_f32 protected_band,
                                                  uintptr_t excluded_window)
{
    if (push == nullptr || push->apps == nullptr || push->windows == nullptr)
    {
        return 0;
    }
    if (push->captured && push->pushed_count > 0)
    {
        for (size_t index = 0; index < push->pushed_count; ++index)
        {
            const reach_window_snapshot *window =
                reach_window_tracking_window_by_id(push->windows, push->pushed[index].window);
            if (window != nullptr && reach_top_bar_push_window_pushable(push, window))
            {
                return 1;
            }
        }
    }

    return reach_window_tracking_any_trespassing(push->windows, monitor_bounds, protected_band,
                                                 excluded_window);
}

static void reach_top_bar_window_push_exclude(reach_top_bar_window_push *push,
                                              uintptr_t excluded_window)
{
    if (push == nullptr || excluded_window == 0 || !push->captured)
    {
        return;
    }

    size_t write = 0;
    for (size_t read = 0; read < push->pushed_count; ++read)
    {
        if (push->pushed[read].window != excluded_window)
        {
            push->pushed[write++] = push->pushed[read];
        }
    }
    push->pushed_count = write;
}

static void reach_top_bar_push_write(reach_top_bar_window_push *push, float current_edge_y)
{
    reach_window_placement moves[REACH_TOP_BAR_PUSH_MAX_WINDOWS] = {};
    size_t move_count = 0;

    for (size_t index = 0; index < push->pushed_count; ++index)
    {
        reach_top_bar_pushed_window *pushed = &push->pushed[index];
        float target_y = push->target_top - pushed->top_inset;
        float desired_y = current_edge_y - pushed->top_inset;
        if (desired_y < pushed->origin.y)
        {
            desired_y = pushed->origin.y;
        }
        if (desired_y > target_y)
        {
            desired_y = target_y;
        }
        if ((int)pushed->applied_y == (int)desired_y)
        {
            continue;
        }

        reach_point_f32 position = {pushed->origin.x, desired_y};
        moves[move_count] = reach_top_bar_push_move(
            pushed->window, position, desired_y == pushed->origin.y || desired_y == target_y);
        pushed->applied_y = desired_y;
        ++move_count;
    }

    if (move_count > 0)
    {
        (void)reach_app_control_stream_windows(push->apps, moves, move_count);
    }
}

static void reach_top_bar_push_restore(reach_top_bar_window_push *push)
{
    reach_window_placement moves[REACH_TOP_BAR_PUSH_MAX_WINDOWS] = {};
    size_t move_count = 0;

    for (size_t index = 0; index < push->pushed_count; ++index)
    {
        reach_top_bar_pushed_window *pushed = &push->pushed[index];
        if ((int)pushed->applied_y == (int)pushed->origin.y)
        {
            continue;
        }

        moves[move_count] = reach_top_bar_push_move(pushed->window, pushed->origin, 1);
        pushed->applied_y = pushed->origin.y;
        ++move_count;
    }

    if (move_count > 0)
    {
        (void)reach_app_control_stream_windows(push->apps, moves, move_count);
    }
}

void reach_top_bar_window_push_apply(reach_top_bar_window_push *push,
                                     const reach_top_bar_window_push_request *request)
{
    if (push == nullptr || request == nullptr || push->apps == nullptr || push->windows == nullptr)
    {
        return;
    }

    reach_top_bar_push_prune(push);
    reach_top_bar_window_push_exclude(push, request->excluded_window);

    if (request->recover_maximized && !push->recovered && !push->captured &&
        request->push_depth > 0.0f)
    {
        push->recovered = reach_top_bar_push_recover(push, request->monitor_bounds);
    }

    if (request->overlay)
    {
        reach_top_bar_window_push_release(push);
        return;
    }

    if (!request->bar_can_hide || request->push_depth <= 0.0f || request->fully_hidden)
    {
        reach_top_bar_window_push_release(push);
        return;
    }

    if (!push->captured)
    {
        if (!request->hover_revealed)
        {
            return;
        }
        push->target_top = request->monitor_bounds.y + request->push_depth;
        reach_top_bar_push_collect(push, request->monitor_bounds);
        push->captured = 1;
    }

    if (push->pushed_count == 0)
    {
        return;
    }
    reach_top_bar_push_write(push, request->current_edge_y);
}

void reach_top_bar_window_push_release(reach_top_bar_window_push *push)
{
    if (push == nullptr || !push->captured)
    {
        return;
    }
    if (push->pushed_count > 0)
    {
        reach_top_bar_push_restore(push);
    }
    push->captured = 0;
    push->pushed_count = 0;
    push->target_top = 0.0f;
}
