#include "window_snap_internal.h"

#include "reach/core/typography.h"
#include "reach/features/common/ui_controls.h"

#include <math.h>

static const float REACH_WINDOW_SNAP_EDGE_BEFORE = 4.0f;
static const float REACH_WINDOW_SNAP_EDGE_RIGHT = 12.0f;
static const float REACH_WINDOW_SNAP_EDGE_BELOW = 8.0f;
static const float REACH_WINDOW_SNAP_EDGE_LINE = 2.0f;
static const float REACH_WINDOW_SNAP_EDGE_MARK = 2.0f;
static const float REACH_WINDOW_SNAP_EDGE_KNOB_LONG = 56.0f;
static const float REACH_WINDOW_SNAP_EDGE_KNOB_SHORT = 6.0f;
static const float REACH_WINDOW_SNAP_EDGE_KNOB_DRAGGED = 1.3f;
static const float REACH_WINDOW_SNAP_EDGE_LINE_START = 0.1f;
static const float REACH_WINDOW_SNAP_EDGE_DOT = 8.0f;
static const float REACH_WINDOW_SNAP_EDGE_MAGNET = 10.0f;
static const float REACH_WINDOW_SNAP_EDGE_LABEL_WIDTH = 128.0f;
static const float REACH_WINDOW_SNAP_EDGE_LABEL_HEIGHT = 34.0f;
static const float REACH_WINDOW_SNAP_EDGE_LABEL_OFFSET = 88.0f;
static const float REACH_WINDOW_SNAP_EDGE_LABEL_MARGIN = 8.0f;
static const float REACH_WINDOW_SNAP_EDGE_LABEL_DIVIDER = 14.0f;
static const float REACH_WINDOW_SNAP_EDGE_STOPS[] = {1.0f / 3.0f, 0.5f, 2.0f / 3.0f};

enum
{
    REACH_WINDOW_SNAP_EDGE_GROUP_ROOT = 64,
    REACH_WINDOW_SNAP_EDGE_GROUP_WASH = 65,
    REACH_WINDOW_SNAP_EDGE_GROUP_MARKS = 66,
    REACH_WINDOW_SNAP_EDGE_GROUP_LINE = 68,
    REACH_WINDOW_SNAP_EDGE_GROUP_STOPS = 71,
    REACH_WINDOW_SNAP_EDGE_GROUP_KNOB = 72,
    REACH_WINDOW_SNAP_EDGE_GROUP_DETAIL = 80,
    REACH_WINDOW_SNAP_EDGE_GROUP_LABEL = 81,
    REACH_WINDOW_SNAP_EDGE_GROUP_TEXT = 90
};

static uint32_t reach_window_snap_edge_spots_with_members(const reach_window_layout_group *group,
                                                          uint32_t spots)
{
    uint32_t taken = 0;
    for (uint32_t spot = 0; spot < REACH_SNAP_LAYOUT_MAX_SPOTS; ++spot)
    {
        taken |= (spots & (1u << spot)) != 0 && group->members[spot] != 0 ? 1u << spot : 0;
    }
    return taken;
}

static int32_t reach_window_snap_edge_equal(reach_snap_edge a, reach_snap_edge b)
{
    return a.track == b.track && a.cell == b.cell;
}

static reach_rect_f32 reach_window_snap_edge_strip(const reach_snap_edge_geometry *geometry,
                                                   float scale)
{
    const float before = roundf(REACH_WINDOW_SNAP_EDGE_BEFORE * scale);
    const float across = before + roundf((geometry->vertical ? REACH_WINDOW_SNAP_EDGE_RIGHT
                                                             : REACH_WINDOW_SNAP_EDGE_BELOW) *
                                         scale);
    const float position = (float)geometry->position - before;
    const float start = (float)geometry->start;
    const float length = (float)(geometry->end - geometry->start);
    return geometry->vertical ? reach_rect_f32{position, start, across, length}
                              : reach_rect_f32{start, position, length, across};
}

static void reach_window_snap_edge_view_refresh(reach_window_snap *snap)
{
    reach_window_snap_edge_view *view = &snap->glass.edge;
    const reach_window_layout_group *group =
        reach_window_layout_group_by_id(snap->layout, view->group);
    uint32_t before = 0;
    uint32_t after = 0;
    if (group == nullptr ||
        reach_window_layout_edge_state_get(snap->layout, view->group, view->edge, &view->state) !=
            REACH_OK ||
        reach_snap_layout_edge_spots(&group->layout, view->edge, &before, &after) != REACH_OK)
    {
        return;
    }
    snap->edge_view_changed = 1;
    view->at_low = view->state.geometry.position <= view->state.low;
    view->at_high = view->state.geometry.position >= view->state.high;
    view->mark_count = 0;
    for (uint32_t spot = 0; spot < REACH_SNAP_LAYOUT_MAX_SPOTS; ++spot)
    {
        const uint32_t bit = 1u << spot;
        reach_rect_i32 bounds = {};
        if (((before | after) & bit) == 0 || group->members[spot] == 0 ||
            reach_window_layout_member_bounds(snap->layout, group->id, spot, &bounds) != REACH_OK)
        {
            continue;
        }
        reach_window_snap_edge_mark *mark = &view->marks[view->mark_count++];
        mark->rect = reach_window_snap_rect(bounds);
        mark->limited =
            snap->edges.dragging && ((before & bit) != 0 ? view->at_low : view->at_high);
    }
}

static void reach_window_snap_edge_view_show(reach_window_snap *snap, size_t index)
{
    const double now = reach_motion_now_seconds();
    reach_window_snap_glass_state *glass = &snap->glass;
    const reach_window_snap_edge_strip_view *strip = &snap->edges.strips[index];
    if (!glass->open)
    {
        *glass = {};
        glass->open = 1;
        glass->bounds = reach_window_snap_all_monitors(snap);
    }
    glass->window = snap->edges.window;
    glass->in_front = 1;
    reach_window_snap_edge_view *view = &glass->edge;
    const int32_t same = view->shown && view->group == snap->edges.group &&
                         reach_window_snap_edge_equal(view->edge, strip->edge);
    if (!same)
    {
        *view = {};
        view->group = snap->edges.group;
        view->edge = strip->edge;
        view->scale = snap->edges.scale;
        view->shown = 1;
        reach_motion_set(&view->grow, REACH_WINDOW_SNAP_EDGE_LINE_START);
        reach_motion_set(&view->knob, 1.0f);
        reach_motion_set(&view->wash, 1.0f);
        reach_motion_set(&view->detail, 0.0f);
        reach_motion_animate_spec_to_at(&view->opacity, 1.0f,
                                        reach_window_snap_spring(REACH_MOTION_PRESET_FADE_IN), now);
        reach_motion_animate_spec_to_at(&view->grow, 1.0f,
                                        reach_window_snap_spring(REACH_MOTION_PRESET_BOUNCY), now);
    }
    const float detail = snap->edges.dragging ? 1.0f : 0.0f;
    if (view->detail.to != detail)
    {
        const reach_motion_spec fade = reach_window_snap_spring(
            detail > 0.0f ? REACH_MOTION_PRESET_FADE_IN : REACH_MOTION_PRESET_FADE_OUT);
        reach_motion_animate_spec_to_at(&view->detail, detail, fade, now);
        reach_motion_animate_spec_to_at(&view->wash, 1.0f - detail, fade, now);
        reach_motion_animate_spec_to_at(&view->knob,
                                        detail > 0.0f ? REACH_WINDOW_SNAP_EDGE_KNOB_DRAGGED : 1.0f,
                                        reach_window_snap_spring(REACH_MOTION_PRESET_BOUNCY), now);
    }
    reach_window_snap_edge_view_refresh(snap);
}

static void reach_window_snap_edge_view_hide(reach_window_snap *snap)
{
    reach_window_snap_edge_view *view = &snap->glass.edge;
    if (!view->shown)
    {
        return;
    }
    const double now = reach_motion_now_seconds();
    const reach_motion_spec fade = reach_window_snap_spring(REACH_MOTION_PRESET_FADE_OUT);
    view->shown = 0;
    snap->edge_view_changed = 1;
    reach_motion_animate_spec_to_at(&view->opacity, 0.0f, fade, now);
    reach_motion_animate_spec_to_at(&view->detail, 0.0f, fade, now);
}

int32_t reach_window_snap_edge_view_visible(const reach_window_snap_edge_view *view)
{
    return view->shown || reach_motion_active(&view->opacity);
}

double reach_window_snap_edge_view_deadline(const reach_window_snap_edge_view *view)
{
    return view->shown ? 0.0 : reach_motion_deadline(&view->opacity);
}

static void reach_window_snap_edges_hover(reach_window_snap *snap, int32_t index)
{
    snap->edges.hovered = index;
    if (index >= 0)
    {
        reach_window_snap_edge_view_show(snap, (size_t)index);
    }
    else
    {
        reach_window_snap_edge_view_hide(snap);
    }
}

static void reach_window_snap_edges_end_drag(reach_window_snap *snap, int32_t cancelled)
{
    if (snap->edges.dragging)
    {
        snap->edges.dragging = 0;
        reach_window_layout_edge_end(snap->layout, cancelled);
    }
}

void reach_window_snap_edges_close(reach_window_snap *snap)
{
    reach_window_snap_edges_state *edges = &snap->edges;
    reach_window_snap_edges_end_drag(snap, 1);
    reach_window_snap_edge_view_hide(snap);
    const int32_t captured = edges->captured;
    *edges = {};
    edges->captured = captured;
    edges->hovered = -1;
    reach_pressable_init(&edges->pressable);
}

void reach_window_snap_edges_sync(reach_window_snap *snap)
{
    reach_window_snap_edges_state *edges = &snap->edges;
    uint32_t spot = 0;
    const reach_window_id window = reach_window_tracking_foreground(snap->windows);
    const reach_window_layout_group *group =
        !snap->drag.active && !snap->game_mode &&
                snap->landing.phase == REACH_WINDOW_SNAP_LANDING_CLOSED && window != 0
            ? reach_window_layout_group_of(snap->layout, window, &spot)
            : nullptr;
    const reach_monitor_info *monitor =
        group != nullptr ? reach_window_layout_monitor(snap->layout, group->monitor) : nullptr;
    if (monitor == nullptr || (edges->count > 0 && edges->group != group->id))
    {
        reach_window_snap_edges_close(snap);
    }
    if (monitor == nullptr)
    {
        return;
    }
    const size_t previous = edges->count;
    edges->group = group->id;
    edges->window = window;
    edges->scale = reach_window_snap_scale(monitor);
    edges->count = 0;
    const size_t count = reach_snap_layout_edge_count(&group->layout);
    for (size_t index = 0; index < count && edges->count < REACH_SNAP_LAYOUT_MAX_EDGES; ++index)
    {
        reach_window_snap_edge_strip_view strip = {};
        reach_window_layout_edge_state state = {};
        uint32_t before = 0;
        uint32_t after = 0;
        if (reach_snap_layout_edge_at(&group->layout, index, &strip.edge) != REACH_OK ||
            reach_snap_layout_edge_spots(&group->layout, strip.edge, &before, &after) != REACH_OK ||
            reach_window_snap_edge_spots_with_members(group, before) == 0 ||
            reach_window_snap_edge_spots_with_members(group, after) == 0 ||
            reach_window_layout_edge_state_get(snap->layout, group->id, strip.edge, &state) !=
                REACH_OK)
        {
            continue;
        }
        strip.vertical = state.geometry.vertical;
        strip.rect = reach_window_snap_edge_strip(&state.geometry, edges->scale);
        const reach_rect_f32 bounds = edges->bounds;
        if (edges->count == 0)
        {
            edges->bounds = strip.rect;
        }
        else
        {
            const float right = fmaxf(bounds.x + bounds.width, strip.rect.x + strip.rect.width);
            const float bottom = fmaxf(bounds.y + bounds.height, strip.rect.y + strip.rect.height);
            edges->bounds.x = fminf(bounds.x, strip.rect.x);
            edges->bounds.y = fminf(bounds.y, strip.rect.y);
            edges->bounds.width = right - edges->bounds.x;
            edges->bounds.height = bottom - edges->bounds.y;
        }
        edges->strips[edges->count++] = strip;
    }
    if (previous != edges->count && edges->hovered >= 0)
    {
        reach_window_snap_edges_end_drag(snap, 1);
        reach_window_snap_edges_hover(snap, -1);
    }
    if (snap->glass.edge.shown)
    {
        snap->glass.window = window;
        reach_window_snap_edge_view_refresh(snap);
    }
}

static int32_t reach_window_snap_edges_hit(const reach_window_snap_edges_state *edges, float x,
                                           float y)
{
    for (size_t index = 0; index < edges->count; ++index)
    {
        if (reach_rect_contains(edges->strips[index].rect, x, y))
        {
            return (int32_t)index;
        }
    }
    return -1;
}

static int32_t reach_window_snap_edge_along(const reach_window_snap_edge_strip_view *strip,
                                            const reach_pointer_event *event)
{
    return strip->vertical ? event->x : event->y;
}

static void reach_window_snap_edges_drag_to(reach_window_snap *snap,
                                            const reach_pointer_event *event)
{
    reach_window_snap_edges_state *edges = &snap->edges;
    const reach_window_snap_edge_strip_view *strip = &edges->strips[edges->hovered];
    const reach_window_layout_edge_state *state = &snap->glass.edge.state;
    int32_t position = reach_window_snap_edge_along(strip, event) - edges->grab;
    const float track = (float)(state->track_end - state->track_start);
    for (float stop : REACH_WINDOW_SNAP_EDGE_STOPS)
    {
        const int32_t at = state->track_start + (int32_t)lroundf(track * stop);
        if (fabsf((float)(position - at)) < REACH_WINDOW_SNAP_EDGE_MAGNET * edges->scale)
        {
            position = at;
            break;
        }
    }
    reach_window_layout_edge_move(snap->layout, position);
    reach_window_snap_edges_sync(snap);
}

static void reach_window_snap_edges_request_menu(reach_window_snap *snap, int32_t index,
                                                 const reach_pointer_event *event)
{
    if (snap->routes.edge_menu == nullptr)
    {
        return;
    }
    static const uint32_t commands[] = {REACH_CONTEXT_MENU_COMMAND_SAVE_WINDOW_LAYOUT,
                                        REACH_CONTEXT_MENU_COMMAND_SWAP_WINDOW_SIDES,
                                        REACH_CONTEXT_MENU_COMMAND_SEPARATE_WINDOWS};
    const reach_window_layout_group *group =
        reach_window_layout_group_by_id(snap->layout, snap->edges.group);
    reach_menu_request request = {};
    for (uint32_t command : commands)
    {
        request.commands[request.command_count++] = command;
    }
    request.monitor = group != nullptr ? group->monitor : 0;
    request.pointer_x = (float)event->x;
    request.pointer_y = (float)event->y;
    snap->menu_group = snap->edges.group;
    snap->menu_edge = snap->edges.strips[index].edge;
    snap->routes.edge_menu(snap->routes.user, &request);
}

static void reach_window_snap_edges_apply_press(const reach_pressable_result *press,
                                                reach_capsule_pointer_result *out)
{
    out->handled = 1;
    out->redraw |= press->redraw;
    out->sync_pointer_subscriptions |= press->sync_pointer_subscriptions;
}

static void reach_window_snap_edges_press(reach_window_snap *snap, const reach_pointer_event *event,
                                          reach_capsule_pointer_result *out)
{
    reach_window_snap_edges_state *edges = &snap->edges;
    const int32_t index = reach_window_snap_edges_hit(edges, (float)event->x, (float)event->y);
    if (index < 0 || edges->dragging)
    {
        return;
    }
    reach_window_snap_edges_hover(snap, index);
    out->handled = 1;
    out->redraw = 1;
    if (event->button == REACH_POINTER_BUTTON_SECONDARY)
    {
        reach_pressable_result press = {};
        reach_pressable_press(&edges->pressable, event->button, (uint64_t)index,
                              REACH_PRESSABLE_FEEDBACK_NONE, nullptr, &press);
        reach_window_snap_edges_apply_press(&press, out);
        out->control.valid = 1;
        out->control.index = (size_t)index;
        out->control.popup_trigger = 1;
        return;
    }
    if (event->button != REACH_POINTER_BUTTON_PRIMARY ||
        reach_window_layout_edge_begin(snap->layout, edges->group, edges->strips[index].edge) !=
            REACH_OK)
    {
        return;
    }
    edges->dragging = 1;
    edges->captured = 1;
    edges->grab = reach_window_snap_edge_along(&edges->strips[index], event) -
                  snap->glass.edge.state.geometry.position;
    reach_window_snap_edge_view_show(snap, (size_t)index);
    out->capture = 1;
}

static void reach_window_snap_edges_capsule_pointer(void *capsule, const reach_pointer_event *event,
                                                    reach_capsule_pointer_result *out)
{
    if (capsule == nullptr)
    {
        return;
    }
    reach_window_snap *snap = static_cast<reach_window_snap *>(capsule);
    reach_window_snap_edges_state *edges = &snap->edges;
    *out = {};
    const int32_t index = reach_window_snap_edges_hit(edges, (float)event->x, (float)event->y);
    reach_pressable_result press = {};
    switch (event->kind)
    {
    case REACH_POINTER_EVENT_DOWN:
        reach_window_snap_edges_press(snap, event, out);
        return;
    case REACH_POINTER_EVENT_MOVE:
        if (edges->dragging)
        {
            reach_window_snap_edges_drag_to(snap, event);
            out->handled = 1;
            out->redraw = 1;
            return;
        }
        if (reach_pressable_tracking(&edges->pressable))
        {
            reach_pressable_update(&edges->pressable,
                                   index >= 0 ? (uint64_t)index : REACH_PRESSABLE_TARGET_NONE,
                                   &press);
        }
        if (index != edges->hovered)
        {
            reach_window_snap_edges_hover(snap, index);
            out->redraw = 1;
        }
        out->handled = index >= 0;
        return;
    case REACH_POINTER_EVENT_UP:
        if (event->button == REACH_POINTER_BUTTON_SECONDARY)
        {
            if (!reach_pressable_tracking(&edges->pressable))
            {
                return;
            }
            reach_pressable_release(&edges->pressable, event->button,
                                    index >= 0 ? (uint64_t)index : REACH_PRESSABLE_TARGET_NONE,
                                    nullptr, &press);
            reach_window_snap_edges_apply_press(&press, out);
            if (press.activated && index >= 0)
            {
                reach_window_snap_edges_request_menu(snap, index, event);
            }
            return;
        }
        if (edges->captured)
        {
            edges->captured = 0;
            reach_window_snap_edges_end_drag(snap, 0);
            reach_window_snap_edges_hover(snap, index);
            out->capture = -1;
            out->handled = 1;
            out->redraw = 1;
        }
        return;
    case REACH_POINTER_EVENT_LEAVE:
        if (!edges->dragging && edges->hovered >= 0)
        {
            reach_window_snap_edges_hover(snap, -1);
            out->redraw = 1;
        }
        return;
    case REACH_POINTER_EVENT_CANCEL:
        if (edges->captured || reach_pressable_tracking(&edges->pressable))
        {
            reach_pressable_cancel(&edges->pressable, nullptr, &press);
            out->capture = edges->captured ? -1 : 0;
            edges->captured = 0;
            reach_window_snap_edges_end_drag(snap, 1);
            reach_window_snap_edges_hover(snap, -1);
            out->redraw = 1;
        }
        return;
    default:
        return;
    }
}

static void reach_window_snap_edges_capsule_event(void *capsule, const reach_ui_event *event,
                                                  reach_capsule_event_result *out)
{
    if (capsule == nullptr)
    {
        return;
    }
    reach_window_snap *snap = static_cast<reach_window_snap *>(capsule);
    *out = {};
    if (event->type != REACH_UI_EVENT_DRAG_CANCEL || !snap->edges.dragging)
    {
        return;
    }
    reach_window_snap_edges_end_drag(snap, 1);
    reach_window_snap_edges_hover(snap, -1);
    out->handled = 1;
    out->redraw = 1;
    out->request_update = 1;
}

static void reach_window_snap_edges_capsule_tick(void *capsule, double delta_seconds,
                                                 reach_feature_tick_result *out)
{
    if (capsule == nullptr)
    {
        return;
    }
    (void)delta_seconds;
    reach_window_snap *snap = static_cast<reach_window_snap *>(capsule);
    if (snap->edge_view_changed)
    {
        snap->edge_view_changed = 0;
        reach_window_snap_request_redraw(out);
    }
}

static int32_t reach_window_snap_edges_capsule_is_open(const void *capsule)
{
    return capsule != nullptr && static_cast<const reach_window_snap *>(capsule)->edges.count > 0;
}

static int32_t reach_window_snap_edges_capsule_captured(const void *capsule)
{
    return capsule != nullptr && static_cast<const reach_window_snap *>(capsule)->edges.captured;
}

static int32_t reach_window_snap_edges_capsule_sequence(const void *capsule)
{
    if (capsule == nullptr)
    {
        return 0;
    }
    const reach_window_snap_edges_state *edges =
        &static_cast<const reach_window_snap *>(capsule)->edges;
    return edges->captured || reach_pressable_tracking(&edges->pressable);
}

static reach_rect_f32 reach_window_snap_edges_local(const reach_window_snap_edges_state *edges,
                                                    size_t index)
{
    reach_rect_f32 rect = edges->strips[index].rect;
    rect.x -= edges->bounds.x;
    rect.y -= edges->bounds.y;
    return rect;
}

static size_t reach_window_snap_edges_capsule_regions(const void *capsule, reach_rect_f32 *out,
                                                      size_t max_regions)
{
    if (capsule == nullptr)
    {
        return 0;
    }
    const reach_window_snap_edges_state *edges =
        &static_cast<const reach_window_snap *>(capsule)->edges;
    size_t count = 0;
    while (count < edges->count && count < max_regions)
    {
        out[count] = reach_window_snap_edges_local(edges, count);
        ++count;
    }
    return count;
}

static void reach_window_snap_edges_capsule_geometry(const void *capsule,
                                                     reach_feature_surface_geometry *out)
{
    if (capsule == nullptr)
    {
        return;
    }
    const reach_window_snap_edges_state *edges =
        &static_cast<const reach_window_snap *>(capsule)->edges;
    *out = {};
    if (edges->count == 0)
    {
        return;
    }
    out->visible_bounds = edges->bounds;
    out->stack_window = edges->window;
    out->stack_in_front = 1;
    const size_t cursor = edges->hovered >= 0 ? (size_t)edges->hovered : 0;
    out->cursor_region = reach_window_snap_edges_local(edges, cursor);
    out->cursor_kind = edges->strips[cursor].vertical ? REACH_CURSOR_RESIZE_HORIZONTAL
                                                      : REACH_CURSOR_RESIZE_VERTICAL;
}

const reach_feature_capsule_ops *reach_window_snap_edges_capsule_ops(void)
{
    static const reach_feature_capsule_ops ops = []
    {
        reach_feature_capsule_ops value = {};
        value.tick = reach_window_snap_edges_capsule_tick;
        value.is_open = reach_window_snap_edges_capsule_is_open;
        value.wants_pointer_move = reach_window_snap_edges_capsule_is_open;
        value.handle_pointer = reach_window_snap_edges_capsule_pointer;
        value.pointer_sequence_active = reach_window_snap_edges_capsule_sequence;
        value.input_regions = reach_window_snap_edges_capsule_regions;
        value.surface_geometry = reach_window_snap_edges_capsule_geometry;
        value.pointer_capture_active = reach_window_snap_edges_capsule_captured;
        value.handle_event = reach_window_snap_edges_capsule_event;
        value.presentation_visible = reach_window_snap_edges_capsule_is_open;
        return value;
    }();
    return &ops;
}

const reach_ui_event_type *reach_window_snap_edges_events(size_t *out_count)
{
    static const reach_ui_event_type events[] = {REACH_UI_EVENT_DRAG_CANCEL};
    *out_count = sizeof(events) / sizeof(events[0]);
    return events;
}

int32_t reach_window_snap_menu_command(reach_window_snap *snap, uint32_t command)
{
    const uint32_t group = snap->menu_group;
    if (group == 0)
    {
        return 0;
    }
    switch (command)
    {
    case REACH_CONTEXT_MENU_COMMAND_SAVE_WINDOW_LAYOUT:
        snap->menu_group = 0;
        if (reach_window_layout_save(snap->layout, group) != REACH_OK)
        {
            return 0;
        }
        if (snap->routes.layout_saved != nullptr)
        {
            snap->routes.layout_saved(snap->routes.user);
        }
        return 1;
    case REACH_CONTEXT_MENU_COMMAND_SWAP_WINDOW_SIDES:
        snap->menu_group = 0;
        return reach_window_layout_swap_sides(snap->layout, group, snap->menu_edge) == REACH_OK;
    case REACH_CONTEXT_MENU_COMMAND_SEPARATE_WINDOWS:
        snap->menu_group = 0;
        return reach_window_layout_separate(snap->layout, group) == REACH_OK;
    default:
        return 0;
    }
}

reach_result
reach_window_snap_edges_append_render_commands(reach_window_snap *snap,
                                               const reach_window_snap_render_context *ctx,
                                               reach_render_command_buffer *out)
{
    (void)snap;
    (void)ctx;
    reach_render_command_buffer_clear(out);
    return REACH_OK;
}

static reach_result reach_window_snap_edge_rect(reach_render_command_buffer *out,
                                                reach_rect_f32 rect, float radius,
                                                reach_color color)
{
    reach_render_command command = {};
    command.type = REACH_RENDER_COMMAND_RECT;
    command.rect = rect;
    command.radius = radius;
    command.color = color;
    return reach_render_command_buffer_push(out, &command);
}

static reach_result reach_window_snap_edge_text(reach_render_command_buffer *out,
                                                reach_rect_f32 rect, int32_t percent,
                                                int32_t limited, float scale,
                                                const reach_theme *theme)
{
    reach_render_command text = {};
    text.type = REACH_RENDER_COMMAND_TEXT;
    text.rect = rect;
    text.color = limited ? theme->danger : theme->text.primary;
    text.text_size = REACH_TEXT_SIZE_MEDIUM * scale;
    text.text_weight = REACH_TEXT_WEIGHT_BOLD;
    text.text_alignment = REACH_TEXT_ALIGNMENT_CENTER;
    if (limited)
    {
        reach_copy_utf16(text.text, 260, (const uint16_t *)L"Min");
    }
    else
    {
        size_t length = 0;
        if (percent >= 10)
        {
            text.text[length++] = (uint16_t)('0' + percent / 10 % 10);
        }
        text.text[length++] = (uint16_t)('0' + percent % 10);
        text.text[length++] = '%';
        text.text[length] = 0;
    }
    return reach_render_command_buffer_push(out, &text);
}

static reach_result reach_window_snap_edge_begin_group(reach_render_command_buffer *out,
                                                       const reach_window_snap *snap, uint64_t id,
                                                       uint64_t parent, const reach_motion *opacity)
{
    reach_render_group group = {};
    group.id = id;
    group.parent_id = parent;
    group.bounds = {0.0f, 0.0f, ceilf(snap->glass.bounds.width), ceilf(snap->glass.bounds.height)};
    if (opacity != nullptr)
    {
        group.opacity = *opacity;
    }
    return reach_render_command_buffer_begin_group(out, &group);
}

static reach_result reach_window_snap_edge_label_render(const reach_window_snap *snap,
                                                        const reach_theme *theme, float center_x,
                                                        float center_y,
                                                        reach_render_command_buffer *out)
{
    const reach_window_snap_edge_view *view = &snap->glass.edge;
    const float scale = view->scale;
    const float width = roundf(REACH_WINDOW_SNAP_EDGE_LABEL_WIDTH * scale);
    const float height = roundf(REACH_WINDOW_SNAP_EDGE_LABEL_HEIGHT * scale);
    const float margin = REACH_WINDOW_SNAP_EDGE_LABEL_MARGIN * scale;
    const reach_monitor_info *monitor =
        reach_window_layout_monitor_at(snap->layout, (int32_t)(center_x + snap->glass.bounds.x),
                                       (int32_t)(center_y + snap->glass.bounds.y));
    if (monitor == nullptr)
    {
        return REACH_OK;
    }
    const reach_rect_f32 area = reach_window_snap_rect(monitor->work_area);
    const float left = area.x - snap->glass.bounds.x + margin;
    const float right = left - margin * 2.0f + area.width - width;
    const float top = area.y - snap->glass.bounds.y + margin;
    const reach_rect_f32 label = {
        roundf(fmaxf(left, fminf(right, center_x - width * 0.5f))),
        roundf(fmaxf(top, center_y - REACH_WINDOW_SNAP_EDGE_LABEL_OFFSET * scale)), width, height};
    reach_rect_motion bounds = {};
    reach_window_snap_rect_set(&bounds, label);
    reach_result result =
        reach_window_snap_edge_begin_group(out, snap, REACH_WINDOW_SNAP_EDGE_GROUP_DETAIL,
                                           REACH_WINDOW_SNAP_EDGE_GROUP_ROOT, &view->detail);
    reach_render_command_buffer_end_group(out);
    if (result == REACH_OK)
    {
        result = reach_ui_motion_background_render(
            out, &bounds, height * 0.5f, reach_theme_border_thickness(theme, scale),
            theme->surface.base, theme->border, &theme->shadow, scale,
            REACH_WINDOW_SNAP_EDGE_GROUP_LABEL, REACH_WINDOW_SNAP_EDGE_GROUP_DETAIL, theme->glass);
    }
    if (result == REACH_OK)
    {
        result = reach_window_snap_edge_begin_group(out, snap, REACH_WINDOW_SNAP_EDGE_GROUP_TEXT,
                                                    REACH_WINDOW_SNAP_EDGE_GROUP_DETAIL, nullptr);
    }
    const reach_window_layout_edge_state *state = &view->state;
    const float track = (float)(state->track_end - state->track_start);
    const int32_t percent =
        track > 0.0f ? (int32_t)lroundf((float)(state->geometry.position - state->track_start) *
                                        100.0f / track)
                     : 0;
    const float half = floorf(width * 0.5f);
    const float divider = roundf(REACH_WINDOW_SNAP_EDGE_LABEL_DIVIDER * scale);
    if (result == REACH_OK)
    {
        result = reach_window_snap_edge_text(out, {label.x, label.y, half, height}, percent,
                                             view->at_low, scale, theme);
    }
    if (result == REACH_OK)
    {
        result = reach_window_snap_edge_text(out, {label.x + width - half, label.y, half, height},
                                             100 - percent, view->at_high, scale, theme);
    }
    if (result == REACH_OK)
    {
        result = reach_window_snap_edge_rect(
            out,
            reach_ui_vertical_separator_bounds(
                label.x + half, roundf(label.y + (height - divider) * 0.5f), divider),
            0.0f, reach_ui_separator_color(theme));
    }
    reach_render_command_buffer_end_group(out);
    return result;
}

static reach_result reach_window_snap_edge_marks_render(const reach_window_snap *snap,
                                                        const reach_theme *theme,
                                                        reach_render_command_buffer *out)
{
    const reach_window_snap_edge_view *view = &snap->glass.edge;
    const float width = roundf(REACH_WINDOW_SNAP_EDGE_MARK * view->scale);
    reach_result result =
        reach_window_snap_edge_begin_group(out, snap, REACH_WINDOW_SNAP_EDGE_GROUP_WASH,
                                           REACH_WINDOW_SNAP_EDGE_GROUP_ROOT, &view->wash);
    for (size_t index = 0; index < view->mark_count && result == REACH_OK; ++index)
    {
        reach_rect_f32 rect = view->marks[index].rect;
        rect.x -= snap->glass.bounds.x;
        rect.y -= snap->glass.bounds.y;
        result = reach_window_snap_edge_rect(out, rect, 0.0f, theme->accent.faint);
    }
    reach_render_command_buffer_end_group(out);
    if (result == REACH_OK)
    {
        result = reach_window_snap_edge_begin_group(out, snap, REACH_WINDOW_SNAP_EDGE_GROUP_MARKS,
                                                    REACH_WINDOW_SNAP_EDGE_GROUP_ROOT, nullptr);
    }
    for (size_t index = 0; index < view->mark_count && result == REACH_OK; ++index)
    {
        const reach_window_snap_edge_mark *mark = &view->marks[index];
        const reach_color color = mark->limited ? theme->danger : theme->accent.text;
        const float x = mark->rect.x - snap->glass.bounds.x;
        const float y = mark->rect.y - snap->glass.bounds.y;
        const float right = x + mark->rect.width - width;
        const float bottom = y + mark->rect.height - width;
        const float inner = mark->rect.height - width * 2.0f;
        const reach_rect_f32 sides[] = {{x, y, mark->rect.width, width},
                                        {x, bottom, mark->rect.width, width},
                                        {x, y + width, width, inner},
                                        {right, y + width, width, inner}};
        for (const reach_rect_f32 &side : sides)
        {
            if (result == REACH_OK)
            {
                result = reach_window_snap_edge_rect(out, side, 0.0f, color);
            }
        }
    }
    reach_render_command_buffer_end_group(out);
    return result;
}

static reach_result reach_window_snap_edge_line_render(const reach_window_snap *snap,
                                                       const reach_theme *theme, float across,
                                                       float middle, float length,
                                                       reach_render_command_buffer *out)
{
    const reach_window_snap_edge_view *view = &snap->glass.edge;
    const int32_t vertical = view->state.geometry.vertical;
    const float scale = view->scale;
    const float thickness = roundf(REACH_WINDOW_SNAP_EDGE_LINE * scale);
    const reach_motion grow = reach_motion_clamp(&view->grow, 0.0f, 1.0f);
    reach_rect_motion line = {};
    reach_motion *line_across = vertical ? &line.x : &line.y;
    reach_motion *line_along = vertical ? &line.y : &line.x;
    reach_motion_set(line_across, across - floorf(thickness * 0.5f));
    *line_along = reach_motion_affine(&grow, -length * 0.5f, middle);
    reach_motion_set(vertical ? &line.width : &line.height, thickness);
    (vertical ? line.height : line.width) = reach_motion_affine(&grow, length, 0.0f);
    reach_render_group group = {};
    group.id = REACH_WINDOW_SNAP_EDGE_GROUP_LINE;
    group.parent_id = REACH_WINDOW_SNAP_EDGE_GROUP_ROOT;
    group.bounds = vertical ? reach_rect_f32{0.0f, 0.0f, thickness, ceilf(length)}
                            : reach_rect_f32{0.0f, 0.0f, ceilf(length), thickness};
    reach_result result =
        reach_render_push_rect_motion(out, &group, &line, 0.0f, theme->accent.text);
    if (result != REACH_OK)
    {
        return result;
    }
    const float ring = reach_theme_border_thickness(theme, scale);
    const float knob_short = roundf(REACH_WINDOW_SNAP_EDGE_KNOB_SHORT * scale) + ring * 2.0f;
    const float knob_long = REACH_WINDOW_SNAP_EDGE_KNOB_LONG * scale;
    reach_rect_motion knob = {};
    reach_motion_set(vertical ? &knob.x : &knob.y, across - knob_short * 0.5f);
    (vertical ? knob.y : knob.x) =
        reach_motion_affine(&view->knob, -knob_long * 0.5f, middle - ring);
    reach_motion_set(vertical ? &knob.width : &knob.height, knob_short);
    (vertical ? knob.height : knob.width) =
        reach_motion_affine(&view->knob, knob_long, ring * 2.0f);
    return reach_ui_motion_background_render(
        out, &knob, knob_short * 0.5f, ring, theme->accent.fill, theme->surface.base,
        &theme->shadow, scale, REACH_WINDOW_SNAP_EDGE_GROUP_KNOB, REACH_WINDOW_SNAP_EDGE_GROUP_ROOT,
        {});
}

reach_result reach_window_snap_edge_view_render(const reach_window_snap *snap,
                                                const reach_theme *theme,
                                                reach_render_command_buffer *out)
{
    const reach_window_snap_edge_view *view = &snap->glass.edge;
    const reach_window_layout_edge_state *state = &view->state;
    const int32_t vertical = state->geometry.vertical;
    const float origin_across = vertical ? snap->glass.bounds.x : snap->glass.bounds.y;
    const float origin_along = vertical ? snap->glass.bounds.y : snap->glass.bounds.x;
    const float across = (float)state->geometry.position - origin_across;
    const float middle = (float)(state->geometry.start + state->geometry.end) * 0.5f - origin_along;
    const float length = (float)(state->geometry.end - state->geometry.start);
    if (length <= 0.0f)
    {
        return REACH_OK;
    }
    reach_result result = reach_window_snap_edge_begin_group(
        out, snap, REACH_WINDOW_SNAP_EDGE_GROUP_ROOT, 0, &view->opacity);
    reach_render_command_buffer_end_group(out);
    if (result == REACH_OK)
    {
        result = reach_window_snap_edge_marks_render(snap, theme, out);
    }
    if (result == REACH_OK)
    {
        result =
            reach_window_snap_edge_begin_group(out, snap, REACH_WINDOW_SNAP_EDGE_GROUP_STOPS,
                                               REACH_WINDOW_SNAP_EDGE_GROUP_ROOT, &view->detail);
    }
    const float dot = roundf(REACH_WINDOW_SNAP_EDGE_DOT * view->scale);
    for (float stop : REACH_WINDOW_SNAP_EDGE_STOPS)
    {
        const int32_t at = state->track_start +
                           (int32_t)lroundf((float)(state->track_end - state->track_start) * stop);
        const float x = roundf((float)at - origin_across - dot * 0.5f);
        const float y = roundf(middle - dot * 0.5f);
        if (result == REACH_OK)
        {
            result = reach_window_snap_edge_rect(
                out, vertical ? reach_rect_f32{x, y, dot, dot} : reach_rect_f32{y, x, dot, dot},
                dot * 0.5f, at == state->geometry.position ? theme->accent.text : theme->border);
        }
    }
    reach_render_command_buffer_end_group(out);
    if (result == REACH_OK)
    {
        result = reach_window_snap_edge_line_render(snap, theme, across, middle, length, out);
    }
    if (result == REACH_OK && (snap->edges.dragging || reach_motion_active(&view->detail)))
    {
        result = reach_window_snap_edge_label_render(snap, theme, vertical ? across : middle,
                                                     vertical ? middle : across, out);
    }
    return result;
}
