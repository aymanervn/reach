#include "window_snap_internal.h"

#include "reach/core/typography.h"
#include "reach/features/common/ui_controls.h"

#include <math.h>
#include "reach/core/metrics.h"
#include "reach/core/motion_presets.h"

static const float REACH_WINDOW_SNAP_EDGE_BEFORE = 4.0f;
static const float REACH_WINDOW_SNAP_EDGE_BEFORE_BORDER = 8.0f;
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
static const float REACH_WINDOW_SNAP_EDGE_CARD_ICON = 32.0f;
static const float REACH_WINDOW_SNAP_EDGE_LAG_DP = 24.0f;
static const double REACH_WINDOW_SNAP_EDGE_SLOW_SECONDS = 0.08;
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
    REACH_WINDOW_SNAP_EDGE_GROUP_TEXT = 90,
    REACH_WINDOW_SNAP_EDGE_GROUP_CARDS = 128,
    REACH_WINDOW_SNAP_EDGE_GROUP_CARD_STRIDE = 16
};

static uint32_t reach_window_snap_edge_spots_shown(const reach_window_snap *snap,
                                                   const reach_window_layout_group *group,
                                                   uint32_t spots)
{
    uint32_t taken = 0;
    for (uint32_t spot = 0; spot < REACH_SNAP_LAYOUT_MAX_SPOTS; ++spot)
    {
        taken |= (spots & (1u << spot)) != 0 &&
                         reach_window_tracking_window_shown(snap->windows, group->members[spot])
                     ? 1u << spot
                     : 0;
    }
    return taken;
}

static int32_t reach_window_snap_edge_equal(reach_snap_edge a, reach_snap_edge b)
{
    return a.track == b.track && a.cell == b.cell;
}

static reach_rect_f32 reach_window_snap_edge_strip(const reach_snap_edge_geometry *geometry,
                                                   int32_t trailing_in_front, float scale)
{
    const float before =
        roundf((geometry->vertical && trailing_in_front ? REACH_WINDOW_SNAP_EDGE_BEFORE_BORDER
                                                        : REACH_WINDOW_SNAP_EDGE_BEFORE) *
               scale);
    const float across = before + roundf((geometry->vertical ? REACH_WINDOW_SNAP_EDGE_RIGHT
                                                             : REACH_WINDOW_SNAP_EDGE_BELOW) *
                                         scale);
    const float position = (float)geometry->position - before;
    const float start = (float)geometry->start;
    const float length = (float)(geometry->end - geometry->start);
    return geometry->vertical ? reach_rect_f32{position, start, across, length}
                              : reach_rect_f32{start, position, length, across};
}

void reach_window_snap_edge_cards_show_windows(reach_window_snap *snap)
{
    reach_window_snap_edge_view *view = &snap->glass.edge;
    for (size_t index = 0; index < view->card_count; ++index)
    {
        reach_window_snap_edge_card *card = &view->cards[index];
        if (card->hidden)
        {
            if (snap->apps != nullptr)
            {
                (void)reach_app_control_set_window_hidden(snap->apps, card->window, 0);
            }
            card->hidden = 0;
        }
        card->holding = 0;
    }
}

static int32_t reach_window_snap_edge_card_visible(const reach_window_snap_edge_card *card)
{
    return card->slow > 0 && (card->holding || card->hidden || reach_motion_active(&card->opacity));
}

static float reach_window_snap_edge_card_lag(const reach_window_snap *snap,
                                             const reach_window_snap_edge_card *card,
                                             int32_t vertical)
{
    reach_rect_f32 actual = {};
    if (!reach_window_snap_window_frame(snap, card->window, &actual))
    {
        return 0.0f;
    }
    if (vertical)
    {
        return fmaxf(fabsf(actual.x - card->rect.x),
                     fabsf((actual.x + actual.width) - (card->rect.x + card->rect.width)));
    }
    return fmaxf(fabsf(actual.y - card->rect.y),
                 fabsf((actual.y + actual.height) - (card->rect.y + card->rect.height)));
}

static void reach_window_snap_edge_card_promote(reach_window_snap *snap,
                                                reach_window_snap_edge_card *card, double now)
{
    if (card->slow != 0)
    {
        return;
    }
    if (reach_app_control_set_window_hidden(snap->apps, card->window, 1) != REACH_OK)
    {
        card->slow = -1;
        card->lag_since = 0.0;
        return;
    }
    card->slow = 1;
    card->hidden = 1;
    card->lag_since = 0.0;
    reach_window_layout_edge_defer(snap->layout, card->window);
    reach_motion_set(&card->opacity, 0.0f);
    reach_motion_animate_spec_to_at(&card->opacity, 1.0f,
                                    reach_motion_preset_spec(REACH_MOTION_PRESET_FADE_IN), now);
    snap->edge_view_changed = 1;
}

static void reach_window_snap_edge_cards_check(reach_window_snap *snap, int32_t allow_promote)
{
    reach_window_snap_edge_view *view = &snap->glass.edge;
    if (!view->shown || snap->edges.dragged == 0)
    {
        return;
    }
    const double now = reach_motion_now_seconds();
    const float threshold = REACH_WINDOW_SNAP_EDGE_LAG_DP * view->scale;
    const int32_t vertical = view->state.geometry.vertical;
    for (size_t index = 0; index < view->card_count; ++index)
    {
        reach_window_snap_edge_card *card = &view->cards[index];
        if (card->slow != 0)
        {
            continue;
        }
        const float lag = reach_window_snap_edge_card_lag(snap, card, vertical);
        if (lag < threshold)
        {
            card->lag_since = 0.0;
            continue;
        }
        if (card->lag_since <= 0.0)
        {
            card->lag_since = now;
        }
        else if (allow_promote && now - card->lag_since >= REACH_WINDOW_SNAP_EDGE_SLOW_SECONDS)
        {
            reach_window_snap_edge_card_promote(snap, card, now);
        }
    }
}

static void reach_window_snap_edge_cards_release_placed(reach_window_snap *snap)
{
    reach_window_snap_edge_view *view = &snap->glass.edge;
    if (view->shown)
    {
        return;
    }
    const double now = reach_motion_now_seconds();
    const reach_motion_spec fade = reach_motion_preset_spec(REACH_MOTION_PRESET_CARD_FADE_OUT);
    for (size_t index = 0; index < view->card_count; ++index)
    {
        reach_window_snap_edge_card *card = &view->cards[index];
        if (!card->holding)
        {
            continue;
        }
        if (reach_window_layout_placing(snap->layout, card->window))
        {
            continue;
        }
        card->holding = 0;
        if (card->hidden)
        {
            (void)reach_app_control_set_window_hidden(snap->apps, card->window, 0);
            card->hidden = 0;
        }
        reach_motion_animate_spec_to_at(&card->opacity, 0.0f, fade, now);
        snap->edge_view_changed = 1;
    }
}

static void reach_window_snap_edge_cards_refresh_rects(reach_window_snap *snap)
{
    reach_window_snap_edge_view *view = &snap->glass.edge;
    for (size_t index = 0; index < view->card_count; ++index)
    {
        reach_window_snap_edge_card *card = &view->cards[index];
        reach_rect_i32 bounds = {};
        if (reach_window_layout_member_bounds(snap->layout, view->group, card->spot, &bounds) ==
            REACH_OK)
        {
            card->rect = reach_rect_i32_to_f32(bounds);
        }
    }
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
        mark->rect = reach_rect_i32_to_f32(bounds);
        mark->limited =
            snap->edges.dragged != 0 && ((before & bit) != 0 ? view->at_low : view->at_high);
    }
    reach_window_snap_edge_cards_refresh_rects(snap);
}

static void reach_window_snap_edge_cards_init(reach_window_snap *snap)
{
    reach_window_snap_edge_view *view = &snap->glass.edge;
    view->card_count = 0;
    const reach_window_layout_group *group =
        reach_window_layout_group_by_id(snap->layout, view->group);
    uint32_t before = 0;
    uint32_t after = 0;
    if (group == nullptr ||
        reach_snap_layout_edge_spots(&group->layout, view->edge, &before, &after) != REACH_OK)
    {
        return;
    }
    for (uint32_t spot = 0; spot < REACH_SNAP_LAYOUT_MAX_SPOTS; ++spot)
    {
        const reach_window_id window = group->members[spot];
        reach_rect_i32 bounds = {};
        if (((before | after) & (1u << spot)) == 0 || window == 0 ||
            !reach_window_tracking_window_shown(snap->windows, window) ||
            reach_window_layout_member_bounds(snap->layout, group->id, spot, &bounds) != REACH_OK)
        {
            continue;
        }
        reach_window_snap_edge_card *card = &view->cards[view->card_count++];
        *card = {};
        card->window = window;
        card->spot = spot;
        card->rect = reach_rect_i32_to_f32(bounds);
    }
}

static void reach_window_snap_edge_view_show(reach_window_snap *snap,
                                             const reach_window_snap_line *line)
{
    const double now = reach_motion_now_seconds();
    reach_window_snap_glass_state *glass = &snap->glass;
    if (!glass->open)
    {
        reach_window_snap_edge_cards_show_windows(snap);
        *glass = {};
        glass->open = 1;
        glass->bounds = reach_window_snap_all_monitors(snap);
    }
    glass->window = line->window;
    glass->in_front = 1;
    reach_window_snap_edge_view *view = &glass->edge;
    const int32_t same = view->shown && view->group == line->group &&
                         reach_window_snap_edge_equal(view->edge, line->edge);
    if (!same)
    {
        reach_window_snap_edge_cards_show_windows(snap);
        *view = {};
        view->group = line->group;
        view->edge = line->edge;
        view->scale = line->scale;
        view->shown = 1;
        reach_window_snap_edge_cards_init(snap);
        reach_motion_set(&view->grow, REACH_WINDOW_SNAP_EDGE_LINE_START);
        reach_motion_set(&view->knob, 1.0f);
        reach_motion_animate_spec_to_at(&view->opacity, 1.0f,
                                        reach_motion_preset_spec(REACH_MOTION_PRESET_FADE_IN), now);
        reach_motion_animate_spec_to_at(&view->grow, 1.0f,
                                        reach_motion_preset_spec(REACH_MOTION_PRESET_BOUNCY), now);
        reach_motion_animate_spec_to_at(&view->knob, REACH_WINDOW_SNAP_EDGE_KNOB_DRAGGED,
                                        reach_motion_preset_spec(REACH_MOTION_PRESET_BOUNCY), now);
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
    const reach_motion_spec fade = reach_motion_preset_spec(REACH_MOTION_PRESET_FADE_OUT);
    view->shown = 0;
    snap->edge_view_changed = 1;
    reach_motion_animate_spec_to_at(&view->opacity, 0.0f, fade, now);
    reach_window_snap_edge_cards_refresh_rects(snap);
    for (size_t index = 0; index < view->card_count; ++index)
    {
        reach_window_snap_edge_card *card = &view->cards[index];
        card->lag_since = 0.0;
        if (card->hidden)
        {
            card->holding = 1;
        }
    }
    reach_window_snap_edge_cards_release_placed(snap);
}

int32_t reach_window_snap_edge_view_visible(const reach_window_snap_edge_view *view)
{
    if (view->shown || reach_motion_active(&view->opacity))
    {
        return 1;
    }
    for (size_t index = 0; index < view->card_count; ++index)
    {
        if (reach_window_snap_edge_card_visible(&view->cards[index]))
        {
            return 1;
        }
    }
    return 0;
}

double reach_window_snap_edge_view_deadline(const reach_window_snap_edge_view *view)
{
    if (view->shown)
    {
        double earliest = 0.0;
        for (size_t index = 0; index < view->card_count; ++index)
        {
            const reach_window_snap_edge_card *card = &view->cards[index];
            if (card->slow == 0 && card->lag_since > 0.0)
            {
                const double due = card->lag_since + REACH_WINDOW_SNAP_EDGE_SLOW_SECONDS;
                earliest = earliest <= 0.0 || due < earliest ? due : earliest;
            }
        }
        return earliest;
    }
    double deadline =
        reach_motion_active(&view->opacity) ? reach_motion_deadline(&view->opacity) : 0.0;
    for (size_t index = 0; index < view->card_count; ++index)
    {
        const reach_window_snap_edge_card *card = &view->cards[index];
        if (card->slow > 0 && !card->holding && reach_motion_active(&card->opacity))
        {
            deadline = fmax(deadline, reach_motion_deadline(&card->opacity));
        }
    }
    return deadline;
}

static const reach_window_snap_line *
reach_window_snap_edges_find_line(const reach_window_snap *snap, uint64_t id)
{
    for (const reach_window_snap_line &line : snap->edges.lines)
    {
        if (id != 0 && line.id == id)
        {
            return &line;
        }
    }
    return nullptr;
}

static void reach_window_snap_edges_end_drag(reach_window_snap *snap, int32_t cancelled)
{
    if (snap->edges.dragged != 0)
    {
        snap->edges.dragged = 0;
        reach_window_layout_edge_end(snap->layout, cancelled);
        reach_window_snap_edge_view_hide(snap);
    }
}

void reach_window_snap_edges_close(reach_window_snap *snap)
{
    reach_window_snap_edges_end_drag(snap, 1);
    reach_window_snap_edge_cards_show_windows(snap);
    snap->edges.lines.clear();
}

static int32_t reach_window_snap_edge_spot_of(const reach_window_layout_group *group,
                                              uint32_t spots, reach_window_id window,
                                              uint32_t *out_spot)
{
    for (uint32_t spot = 0; window != 0 && spot < REACH_SNAP_LAYOUT_MAX_SPOTS; ++spot)
    {
        if ((spots & (1u << spot)) != 0 && group->members[spot] == window)
        {
            *out_spot = spot;
            return 1;
        }
    }
    return 0;
}

static int32_t reach_window_snap_edge_pick_front(const reach_window_snap *snap,
                                                 const reach_window_layout_group *group,
                                                 uint32_t spots, int32_t topmost_only,
                                                 reach_window_id *out_window, uint32_t *out_spot)
{
    auto matches = [&](reach_window_id window, uint32_t *spot)
    {
        if (!reach_window_snap_edge_spot_of(group, spots, window, spot))
        {
            return 0;
        }
        const reach_window_snapshot *snapshot =
            reach_window_tracking_window_by_id(snap->windows, window);
        return snapshot != nullptr && (!topmost_only || snapshot->topmost != 0) ? 1 : 0;
    };
    uint32_t spot = 0;
    const reach_window_id foreground = reach_window_tracking_foreground(snap->windows);
    if (matches(foreground, &spot))
    {
        *out_window = foreground;
        *out_spot = spot;
        return 1;
    }
    const uintptr_t *history = reach_window_tracking_focus_history(snap->windows);
    const size_t history_count = reach_window_tracking_focus_history_count(snap->windows);
    for (size_t index = 0; index < history_count; ++index)
    {
        if (matches(history[index], &spot))
        {
            *out_window = history[index];
            *out_spot = spot;
            return 1;
        }
    }
    for (uint32_t candidate = 0; candidate < REACH_SNAP_LAYOUT_MAX_SPOTS; ++candidate)
    {
        const reach_window_id window = group->members[candidate];
        if ((spots & (1u << candidate)) != 0 && matches(window, &spot))
        {
            *out_window = window;
            *out_spot = spot;
            return 1;
        }
    }
    return 0;
}

static void reach_window_snap_edges_add_group(const reach_window_snap *snap,
                                              const reach_window_layout_group *group,
                                              std::vector<reach_window_snap_line> *lines)
{
    const reach_monitor_info *monitor = reach_window_layout_monitor(snap->layout, group->monitor);
    if (monitor == nullptr)
    {
        return;
    }
    const float scale = reach_window_snap_scale(monitor);
    const size_t count = reach_snap_layout_edge_count(&group->layout);
    for (size_t index = 0; index < count; ++index)
    {
        reach_window_snap_line line = {};
        reach_window_layout_edge_state state = {};
        uint32_t before = 0;
        uint32_t after = 0;
        if (reach_snap_layout_edge_at(&group->layout, index, &line.edge) != REACH_OK ||
            reach_snap_layout_edge_spots(&group->layout, line.edge, &before, &after) != REACH_OK)
        {
            continue;
        }
        const uint32_t shown_before = reach_window_snap_edge_spots_shown(snap, group, before);
        const uint32_t shown_after = reach_window_snap_edge_spots_shown(snap, group, after);
        if (shown_before == 0 || shown_after == 0 ||
            reach_window_layout_edge_state_get(snap->layout, group->id, line.edge, &state) !=
                REACH_OK)
        {
            continue;
        }
        const uint32_t shown = shown_before | shown_after;
        reach_window_id front = 0;
        uint32_t front_spot = 0;
        if (!reach_window_snap_edge_pick_front(snap, group, shown, 1, &front, &front_spot) &&
            !reach_window_snap_edge_pick_front(snap, group, shown, 0, &front, &front_spot))
        {
            continue;
        }
        line.id = ((uint64_t)group->id << 32) | (index + 1);
        line.group = group->id;
        line.vertical = state.geometry.vertical;
        line.rect = reach_window_snap_edge_strip(&state.geometry,
                                                 (before & (1u << front_spot)) == 0, scale);
        line.window = front;
        line.scale = scale;
        lines->push_back(line);
    }
}

static void reach_window_snap_edges_offer(const reach_window_snap *snap, reach_window_id window,
                                          std::vector<uint32_t> *seen,
                                          std::vector<reach_window_snap_line> *lines)
{
    uint32_t spot = 0;
    const reach_window_layout_group *group =
        window != 0 ? reach_window_layout_group_of(snap->layout, window, &spot) : nullptr;
    if (group == nullptr || !reach_window_tracking_window_shown(snap->windows, window))
    {
        return;
    }
    for (uint32_t id : *seen)
    {
        if (id == group->id)
        {
            return;
        }
    }
    seen->push_back(group->id);
    reach_window_snap_edges_add_group(snap, group, lines);
}

static void reach_window_snap_edges_find(const reach_window_snap *snap,
                                         std::vector<reach_window_snap_line> *lines)
{
    lines->clear();
    if (snap->drag.active || snap->game_mode ||
        snap->landing.phase != REACH_WINDOW_SNAP_LANDING_CLOSED)
    {
        return;
    }
    std::vector<uint32_t> seen;
    reach_window_snap_edges_offer(snap, reach_window_tracking_foreground(snap->windows), &seen,
                                  lines);
    const uintptr_t *history = reach_window_tracking_focus_history(snap->windows);
    const size_t history_count = reach_window_tracking_focus_history_count(snap->windows);
    for (size_t index = 0; index < history_count; ++index)
    {
        reach_window_snap_edges_offer(snap, history[index], &seen, lines);
    }
    const reach_window_snapshot *windows = reach_window_tracking_windows(snap->windows);
    const size_t window_count = reach_window_tracking_window_count(snap->windows);
    for (size_t index = 0; index < window_count; ++index)
    {
        reach_window_snap_edges_offer(snap, windows[index].id, &seen, lines);
    }
}

static int32_t reach_window_snap_edges_changed(const reach_window_snap_edges_state *edges)
{
    if (edges->lines.size() != edges->found.size())
    {
        return 1;
    }
    for (size_t index = 0; index < edges->lines.size(); ++index)
    {
        const reach_window_snap_line &line = edges->lines[index];
        const reach_window_snap_line &found = edges->found[index];
        if (line.id != found.id || line.window != found.window ||
            !reach_rect_equal(line.rect, found.rect))
        {
            return 1;
        }
    }
    return 0;
}

static int32_t reach_window_snap_edges_refresh(reach_window_snap *snap)
{
    reach_window_snap_edges_state *edges = &snap->edges;
    reach_window_snap_edges_find(snap, &edges->found);
    if (!reach_window_snap_edges_changed(edges))
    {
        return 0;
    }
    edges->lines.swap(edges->found);
    if (edges->dragged != 0 && reach_window_snap_edges_find_line(snap, edges->dragged) == nullptr)
    {
        reach_window_snap_edges_end_drag(snap, 1);
    }
    return 1;
}

void reach_window_snap_edges_sync(reach_window_snap *snap)
{
    (void)reach_window_snap_edges_refresh(snap);
    const reach_window_snap_line *dragged =
        reach_window_snap_edges_find_line(snap, snap->edges.dragged);
    if (dragged != nullptr)
    {
        snap->glass.window = dragged->window;
        reach_window_snap_edge_view_refresh(snap);
    }
    reach_window_snap_edge_cards_release_placed(snap);
}

static int32_t reach_window_snap_edge_along(const reach_window_snap_line *line,
                                            const reach_pointer_event *event)
{
    return line->vertical ? event->x : event->y;
}

static void reach_window_snap_edges_drag_to(reach_window_snap *snap,
                                            const reach_pointer_event *event)
{
    const reach_window_snap_edges_state *edges = &snap->edges;
    const reach_window_snap_line *line = reach_window_snap_edges_find_line(snap, edges->dragged);
    if (line == nullptr)
    {
        return;
    }
    const reach_window_layout_edge_state *state = &snap->glass.edge.state;
    int32_t position = reach_window_snap_edge_along(line, event) - edges->grab;
    const float track = (float)(state->track_end - state->track_start);
    for (float stop : REACH_WINDOW_SNAP_EDGE_STOPS)
    {
        const int32_t at = state->track_start + (int32_t)lroundf(track * stop);
        if (fabsf((float)(position - at)) < REACH_WINDOW_SNAP_EDGE_MAGNET * line->scale)
        {
            position = at;
            break;
        }
    }
    reach_window_snap_edge_cards_check(snap, 1);
    reach_window_layout_edge_move(snap->layout, position);
    reach_window_snap_edges_sync(snap);
    reach_window_snap_edge_cards_check(snap, 0);
}

static void reach_window_snap_edges_request_menu(reach_window_snap *snap,
                                                 const reach_window_snap_line *line,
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
        reach_window_layout_group_by_id(snap->layout, line->group);
    reach_menu_request request = {};
    for (uint32_t command : commands)
    {
        request.commands[request.command_count++] = command;
    }
    request.monitor = group != nullptr ? group->monitor : 0;
    request.pointer_x = (float)event->x;
    request.pointer_y = (float)event->y;
    snap->menu_group = line->group;
    snap->menu_edge = line->edge;
    snap->routes.edge_menu(snap->routes.user, &request);
}

static void reach_window_snap_edges_apply_press(const reach_pressable_result *press,
                                                reach_capsule_pointer_result *out)
{
    out->handled = 1;
    out->redraw |= press->redraw;
    out->sync_pointer_subscriptions |= press->sync_pointer_subscriptions;
}

static void reach_window_snap_edges_press(reach_window_snap *snap,
                                          const reach_window_snap_line *line,
                                          const reach_pointer_event *event,
                                          reach_capsule_pointer_result *out)
{
    reach_window_snap_edges_state *edges = &snap->edges;
    if (line == nullptr || edges->dragged != 0)
    {
        return;
    }
    out->handled = 1;
    if (event->button == REACH_POINTER_BUTTON_SECONDARY)
    {
        reach_pressable_result press = {};
        reach_pressable_press(&edges->pressable, event->button, line->id,
                              REACH_PRESSABLE_FEEDBACK_NONE, nullptr, &press);
        reach_window_snap_edges_apply_press(&press, out);
        out->control.valid = 1;
        out->control.index = (size_t)(line - edges->lines.data());
        out->control.popup_trigger = 1;
        return;
    }
    const reach_window_snap_line pressed = *line;
    if (event->button != REACH_POINTER_BUTTON_PRIMARY ||
        reach_window_layout_edge_begin(snap->layout, pressed.group, pressed.edge) != REACH_OK)
    {
        return;
    }
    edges->dragged = pressed.id;
    edges->captured = 1;
    reach_window_snap_edge_view_show(snap, &pressed);
    edges->grab =
        reach_window_snap_edge_along(&pressed, event) - snap->glass.edge.state.geometry.position;
    out->redraw = 1;
    out->capture = 1;
}

void reach_window_snap_edges_pointer(void *capsule, const reach_pointer_event *event,
                                     reach_capsule_pointer_result *out)
{
    if (capsule == nullptr)
    {
        return;
    }
    reach_window_snap *snap = static_cast<reach_window_snap *>(capsule);
    reach_window_snap_edges_state *edges = &snap->edges;
    *out = {};
    const reach_window_snap_line *line = reach_window_snap_edges_find_line(snap, event->area);
    const uint64_t target =
        line != nullptr && reach_rect_contains(line->rect, (float)event->x, (float)event->y)
            ? line->id
            : REACH_PRESSABLE_TARGET_NONE;
    reach_pressable_result press = {};
    switch (event->kind)
    {
    case REACH_POINTER_EVENT_DOWN:
        reach_window_snap_edges_press(snap, line, event, out);
        return;
    case REACH_POINTER_EVENT_MOVE:
        if (edges->dragged != 0)
        {
            reach_window_snap_edges_drag_to(snap, event);
            out->redraw = 1;
        }
        else if (reach_pressable_tracking(&edges->pressable))
        {
            reach_pressable_update(&edges->pressable, target, &press);
        }
        out->handled = edges->dragged != 0 || line != nullptr;
        return;
    case REACH_POINTER_EVENT_UP:
        if (event->button == REACH_POINTER_BUTTON_SECONDARY)
        {
            if (!reach_pressable_tracking(&edges->pressable))
            {
                return;
            }
            reach_pressable_release(&edges->pressable, event->button, target, nullptr, &press);
            reach_window_snap_edges_apply_press(&press, out);
            if (press.activated && line != nullptr)
            {
                reach_window_snap_edges_request_menu(snap, line, event);
            }
            return;
        }
        if (edges->captured)
        {
            edges->captured = 0;
            reach_window_snap_edges_end_drag(snap, 0);
            out->capture = -1;
            out->handled = 1;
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
            out->redraw = 1;
        }
        return;
    default:
        return;
    }
}

void reach_window_snap_edges_event(void *capsule, const reach_ui_event *event,
                                   reach_capsule_event_result *out)
{
    if (capsule == nullptr)
    {
        return;
    }
    reach_window_snap *snap = static_cast<reach_window_snap *>(capsule);
    *out = {};
    if (event->type != REACH_UI_EVENT_DRAG_CANCEL || snap->edges.dragged == 0)
    {
        return;
    }
    reach_window_snap_edges_end_drag(snap, 1);
    out->handled = 1;
    out->redraw = 1;
    out->request_update = 1;
}

void reach_window_snap_edges_tick(reach_window_snap *snap, reach_feature_tick_result *out)
{
    reach_window_snap_edge_cards_check(snap, 1);
    reach_window_snap_edge_cards_release_placed(snap);
    if (reach_window_snap_edges_refresh(snap) || snap->edge_view_changed)
    {
        snap->edge_view_changed = 0;
        reach_window_snap_request_redraw(out);
    }
}

int32_t reach_window_snap_edges_captured(const void *capsule)
{
    return capsule != nullptr && static_cast<const reach_window_snap *>(capsule)->edges.captured;
}

int32_t reach_window_snap_edges_sequence(const void *capsule)
{
    if (capsule == nullptr)
    {
        return 0;
    }
    const reach_window_snap_edges_state *edges =
        &static_cast<const reach_window_snap *>(capsule)->edges;
    return edges->captured || reach_pressable_tracking(&edges->pressable);
}

size_t reach_window_snap_edges_areas(const void *capsule, reach_feature_input_area *out,
                                     size_t max_areas)
{
    if (capsule == nullptr)
    {
        return 0;
    }
    const std::vector<reach_window_snap_line> &lines =
        static_cast<const reach_window_snap *>(capsule)->edges.lines;
    for (size_t index = 0; index < lines.size() && index < max_areas; ++index)
    {
        out[index] = {lines[index].id, lines[index].rect, lines[index].window,
                      lines[index].vertical ? REACH_CURSOR_RESIZE_HORIZONTAL
                                            : REACH_CURSOR_RESIZE_VERTICAL};
    }
    return lines.size();
}

const reach_ui_event_type *reach_window_snap_glass_events(size_t *out_count)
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
        return reach_window_snap_landing_begin_swap(snap, group, snap->menu_edge) ||
               reach_window_layout_swap_sides(snap->layout, group, snap->menu_edge) == REACH_OK;
    case REACH_CONTEXT_MENU_COMMAND_SEPARATE_WINDOWS:
        snap->menu_group = 0;
        return reach_window_layout_separate(snap->layout, group) == REACH_OK;
    default:
        return 0;
    }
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
        reach_copy_utf16(text.text, 260, (const uint16_t *)u"Min");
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
    const reach_rect_f32 area = reach_rect_i32_to_f32(monitor->work_area);
    const float left = area.x - snap->glass.bounds.x + margin;
    const float right = left - margin * 2.0f + area.width - width;
    const float top = area.y - snap->glass.bounds.y + margin;
    const reach_rect_f32 label = {
        roundf(fmaxf(left, fminf(right, center_x - width * 0.5f))),
        roundf(fmaxf(top, center_y - REACH_WINDOW_SNAP_EDGE_LABEL_OFFSET * scale)), width, height};
    reach_rect_motion bounds = {};
    reach_window_snap_rect_set(&bounds, label);
    reach_result result = reach_window_snap_edge_begin_group(
        out, snap, REACH_WINDOW_SNAP_EDGE_GROUP_DETAIL, REACH_WINDOW_SNAP_EDGE_GROUP_ROOT, nullptr);
    reach_render_command_buffer_end_group(out);
    if (result == REACH_OK)
    {
        result = reach_ui_motion_background_render(
            out, &bounds, height * 0.5f, reach_border_thickness(scale), theme->surface.base,
            theme->border, &theme->shadow, scale, REACH_WINDOW_SNAP_EDGE_GROUP_LABEL,
            REACH_WINDOW_SNAP_EDGE_GROUP_DETAIL, theme->glass);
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
    reach_result result = reach_window_snap_edge_begin_group(
        out, snap, REACH_WINDOW_SNAP_EDGE_GROUP_WASH, REACH_WINDOW_SNAP_EDGE_GROUP_ROOT, nullptr);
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
    const float ring = reach_border_thickness(scale);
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

static reach_result reach_window_snap_edge_card_render(reach_window_snap *snap,
                                                       const reach_window_snap_render_context *ctx,
                                                       size_t index,
                                                       reach_render_command_buffer *out)
{
    const reach_window_snap_edge_view *view = &snap->glass.edge;
    const reach_window_snap_edge_card *card = &view->cards[index];
    const reach_theme *theme = ctx->theme;
    const float scale = view->scale;
    const uint64_t base =
        REACH_WINDOW_SNAP_EDGE_GROUP_CARDS + index * REACH_WINDOW_SNAP_EDGE_GROUP_CARD_STRIDE;
    const reach_rect_f32 local = {card->rect.x - snap->glass.bounds.x,
                                  card->rect.y - snap->glass.bounds.y, card->rect.width,
                                  card->rect.height};
    reach_result result = reach_window_snap_edge_begin_group(out, snap, base, 0, &card->opacity);
    reach_render_command_buffer_end_group(out);
    if (result == REACH_OK)
    {
        reach_rect_motion bounds = {};
        reach_window_snap_rect_set(&bounds, local);
        result = reach_ui_motion_background_render(
            out, &bounds, 0.0f, reach_border_thickness(scale), theme->surface.base, theme->border,
            nullptr, scale, base + 1, base, theme->glass);
    }
    const uint64_t icon_id = reach_window_snap_window_icon(snap, card->window, ctx->icon_size_px);
    if (result != REACH_OK || icon_id == 0)
    {
        return result;
    }
    const float size = roundf(REACH_WINDOW_SNAP_EDGE_CARD_ICON * scale);
    reach_render_group badge = {};
    badge.id = base + 9;
    badge.parent_id = base;
    badge.bounds = {0.0f, 0.0f, size, size};
    reach_motion_set(&badge.x, roundf(local.x + (local.width - size) * 0.5f));
    reach_motion_set(&badge.y, roundf(local.y + (local.height - size) * 0.5f));
    result = reach_render_command_buffer_begin_group(out, &badge);
    if (result == REACH_OK)
    {
        reach_render_command icon = {};
        icon.type = REACH_RENDER_COMMAND_ICON;
        icon.rect = badge.bounds;
        icon.icon_id = icon_id;
        icon.color = {1.0f, 1.0f, 1.0f, 1.0f};
        result = reach_render_command_buffer_push(out, &icon);
    }
    reach_render_command_buffer_end_group(out);
    return result;
}

reach_result reach_window_snap_edge_view_render(reach_window_snap *snap,
                                                const reach_window_snap_render_context *ctx,
                                                reach_render_command_buffer *out)
{
    const reach_window_snap_edge_view *view = &snap->glass.edge;
    const reach_theme *theme = ctx->theme;
    reach_result result = REACH_OK;
    for (size_t index = 0; index < view->card_count && result == REACH_OK; ++index)
    {
        if (reach_window_snap_edge_card_visible(&view->cards[index]))
        {
            result = reach_window_snap_edge_card_render(snap, ctx, index, out);
        }
    }
    if (result != REACH_OK || (!view->shown && !reach_motion_active(&view->opacity)))
    {
        return result;
    }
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
    result = reach_window_snap_edge_begin_group(out, snap, REACH_WINDOW_SNAP_EDGE_GROUP_ROOT, 0,
                                                &view->opacity);
    reach_render_command_buffer_end_group(out);
    if (result == REACH_OK)
    {
        result = reach_window_snap_edge_marks_render(snap, theme, out);
    }
    if (result == REACH_OK)
    {
        result = reach_window_snap_edge_begin_group(out, snap, REACH_WINDOW_SNAP_EDGE_GROUP_STOPS,
                                                    REACH_WINDOW_SNAP_EDGE_GROUP_ROOT, nullptr);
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
    if (result == REACH_OK)
    {
        result = reach_window_snap_edge_label_render(snap, theme, vertical ? across : middle,
                                                     vertical ? middle : across, out);
    }
    return result;
}
