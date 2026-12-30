#include "window_snap_internal.h"

#include "reach/core/typography.h"
#include "reach/features/common/ui_controls.h"
#include "reach/features/common/window_thumbnail.h"

#include <math.h>
#include "reach/core/metrics.h"
#include "reach/core/motion_presets.h"

static const float REACH_WINDOW_SNAP_FILL_INSET = 6.0f;
static const float REACH_WINDOW_SNAP_FILL_RADIUS = 12.0f;
static const float REACH_WINDOW_SNAP_FILL_PADDING = 20.0f;
static const float REACH_WINDOW_SNAP_FILL_GAP = 12.0f;
static const float REACH_WINDOW_SNAP_FILL_CARD_MAX = 256.0f;
static const float REACH_WINDOW_SNAP_FILL_CARD_MIN = 72.0f;
static const float REACH_WINDOW_SNAP_FILL_CARD_PADDING = 8.0f;
static const float REACH_WINDOW_SNAP_FILL_CARD_TITLE = 18.0f;
static const float REACH_WINDOW_SNAP_FILL_CARD_ICON = 16.0f;
static const float REACH_WINDOW_SNAP_FILL_CARD_ASPECT = 0.6f;
static const float REACH_WINDOW_SNAP_FILL_THUMB_RADIUS = 6.0f;
static const float REACH_WINDOW_SNAP_FILL_SCROLLBAR = 4.0f;
static const float REACH_WINDOW_SNAP_FILL_SCROLLBAR_THUMB = 24.0f;
static const float REACH_WINDOW_SNAP_FILL_RISE_SCALE = 0.97f;

enum
{
    REACH_WINDOW_SNAP_FILL_LIVE_CARDS = 6,
    REACH_WINDOW_SNAP_FILL_ROW_CAPACITY = 14,
    REACH_WINDOW_SNAP_FILL_GROUP_BACKGROUND = 1,
    REACH_WINDOW_SNAP_FILL_GROUP_VIEWPORT = 16,
    REACH_WINDOW_SNAP_FILL_GROUP_CONTENT = 17,
    REACH_WINDOW_SNAP_FILL_GROUP_PILL = 18,
    REACH_WINDOW_SNAP_FILL_GROUP_SCROLLBAR = 24,
    REACH_WINDOW_SNAP_FILL_GROUP_CARDS = 64,
    REACH_WINDOW_SNAP_FILL_GROUP_STRIDE = 4
};

static float reach_window_snap_fill_header(float scale)
{
    return roundf((REACH_WINDOW_SNAP_FILL_CARD_PADDING * 2.0f + REACH_WINDOW_SNAP_FILL_CARD_TITLE) *
                  scale);
}

void reach_window_snap_fill_init(reach_window_snap_fill_state *fill)
{
    *fill = {};
    reach_feature_transition_init(&fill->transition, REACH_FEATURE_TRANSITION_FROM_BELOW);
    reach_feature_transition_set_rise_profile(&fill->transition, 0.0f,
                                              REACH_WINDOW_SNAP_FILL_RISE_SCALE);
    reach_scroll_view_config scroll = {};
    scroll.unit = 1.0f;
    scroll.wheel_delta = REACH_WINDOW_SNAP_FILL_CARD_MAX;
    reach_scroll_view_init(&fill->scroll, &scroll);
    reach_pressable_init(&fill->pressable);
    reach_motion_set(&fill->pill_opacity, 0.0f);
    fill->selected = SIZE_MAX;
}

static void reach_window_snap_fill_arrange_cards(reach_window_snap_fill_state *fill)
{
    if (fill->windows.empty())
    {
        fill->columns = 1;
        fill->rows = 0;
        fill->visible_rows = 0;
        fill->card_width = 0.0f;
        fill->card_height = 0.0f;
        fill->viewport = {};
        return;
    }
    const float scale = fill->scale;
    const float padding = roundf(REACH_WINDOW_SNAP_FILL_PADDING * scale);
    const float gap = roundf(REACH_WINDOW_SNAP_FILL_GAP * scale);
    const float header = reach_window_snap_fill_header(scale);
    const float frame = roundf(REACH_WINDOW_SNAP_FILL_CARD_PADDING * scale) * 2.0f;
    const float room_width = fill->bounds.width - padding * 2.0f;
    const float room_height = fill->bounds.height - padding * 2.0f;
    fill->card_width = 0.0f;
    fill->columns = 1;
    for (size_t columns = 1; columns <= 3; ++columns)
    {
        const size_t rows = (fill->windows.size() + columns - 1) / columns;
        const size_t shown = (size_t)REACH_WINDOW_SNAP_FILL_LIVE_CARDS / columns;
        const size_t visible = rows < shown ? rows : shown;
        const float across = (room_width - (float)(columns - 1) * gap) / (float)columns;
        const float down = (room_height - (float)(visible - 1) * gap) / (float)visible;
        const float width = floorf(
            fminf(fminf(REACH_WINDOW_SNAP_FILL_CARD_MAX * scale, across),
                  (down - header - frame * 0.5f) / REACH_WINDOW_SNAP_FILL_CARD_ASPECT + frame));
        if (width >= fill->card_width)
        {
            fill->card_width = width;
            fill->columns = columns;
            fill->rows = rows;
            fill->visible_rows = visible;
        }
    }
    fill->card_width = fmaxf(fill->card_width, REACH_WINDOW_SNAP_FILL_CARD_MIN * scale);
    fill->card_height = roundf((fill->card_width - frame) * REACH_WINDOW_SNAP_FILL_CARD_ASPECT +
                               header + frame * 0.5f);
    fill->gap = gap;
    const float pitch = fill->card_height + gap;
    const float shown_height = fminf((float)fill->visible_rows * pitch - gap, room_height);
    fill->viewport = {0.0f, roundf((fill->bounds.height - shown_height) * 0.5f), fill->bounds.width,
                      shown_height};
    const float content = (float)fill->rows * pitch - gap;
    reach_scroll_view_config config = fill->scroll.config;
    config.wheel_delta = pitch;
    config.minimum_thumb = REACH_WINDOW_SNAP_FILL_SCROLLBAR_THUMB * scale;
    reach_scroll_view_configure(&fill->scroll, &config);
    reach_scroll_view_set_extents(&fill->scroll, content, shown_height);
    (void)reach_scroll_view_sync(&fill->scroll, REACH_SCROLL_VIEW_WHEEL,
                                 reach_motion_now_seconds());
    const float bar = roundf(REACH_WINDOW_SNAP_FILL_SCROLLBAR * scale);
    reach_rect_f32 viewport = fill->viewport;
    viewport.x += fill->bounds.x;
    viewport.y += fill->bounds.y;
    reach_rect_f32 track = {};
    if (content > shown_height)
    {
        track = {viewport.x + viewport.width - bar * 2.0f, viewport.y, bar, viewport.height};
    }
    reach_scroll_view_set_frame(&fill->scroll, viewport, track);
}

static reach_rect_f32 reach_window_snap_fill_card(const reach_window_snap_fill_state *fill,
                                                  size_t index)
{
    const size_t row = index / fill->columns;
    const size_t first = row * fill->columns;
    const size_t left = fill->windows.size() - first;
    const size_t in_row = left < fill->columns ? left : fill->columns;
    const float pitch = fill->card_width + fill->gap;
    const float x = (fill->bounds.width - (float)in_row * pitch + fill->gap) * 0.5f;
    return {roundf(x + (float)(index - first) * pitch),
            fill->viewport.y + roundf((float)row * (fill->card_height + fill->gap)),
            fill->card_width, fill->card_height};
}

static reach_rect_f32 reach_window_snap_fill_thumb(const reach_window_snap *snap, size_t index)
{
    const reach_window_snap_fill_state *fill = &snap->fill;
    const reach_rect_f32 card = reach_window_snap_fill_card(fill, index);
    const float padding = roundf(REACH_WINDOW_SNAP_FILL_CARD_PADDING * fill->scale);
    const float header = reach_window_snap_fill_header(fill->scale);
    const reach_rect_f32 area = {card.x + padding, card.y + header, card.width - padding * 2.0f,
                                 card.height - header - padding};
    reach_rect_f32 frame = {};
    if (!reach_window_snap_window_frame(snap, fill->windows[index], &frame))
    {
        return area;
    }
    const float fit = fminf(area.width / frame.width, area.height / frame.height);
    const float width = fmaxf(1.0f, roundf(frame.width * fit));
    const float height = fmaxf(1.0f, roundf(frame.height * fit));
    return {roundf(area.x + (area.width - width) * 0.5f),
            roundf(area.y + (area.height - height) * 0.5f), width, height};
}

static size_t reach_window_snap_fill_hit(const reach_window_snap_fill_state *fill, float x, float y)
{
    if (!reach_rect_contains(fill->scroll.viewport, x, y))
    {
        return SIZE_MAX;
    }
    const float local_x = x - fill->bounds.x;
    const float local_y =
        y - fill->bounds.y + reach_scroll_view_value_at(&fill->scroll, reach_motion_now_seconds());
    for (size_t index = 0; index < fill->windows.size(); ++index)
    {
        if (reach_rect_contains(reach_window_snap_fill_card(fill, index), local_x, local_y))
        {
            return index;
        }
    }
    return SIZE_MAX;
}

static void reach_window_snap_fill_select(reach_window_snap *snap, size_t index)
{
    reach_window_snap_fill_state *fill = &snap->fill;
    if (index == fill->selected || index >= fill->windows.size())
    {
        return;
    }
    const double now = reach_motion_now_seconds();
    const int32_t first = fill->selected >= fill->windows.size();
    reach_selection_pill_retarget(
        &fill->pill, reach_window_snap_fill_card(fill, index), index,
        first ? REACH_SELECTION_PILL_SET
              : reach_selection_pill_mode_for_distance(fill->selected, index),
        now);
    fill->selected = index;
    if (first)
    {
        reach_motion_animate_spec_to_at(&fill->pill_opacity, 1.0f,
                                        reach_motion_preset_spec(REACH_MOTION_PRESET_FADE_IN), now);
    }
}

static void reach_window_snap_fill_load(reach_window_snap *snap,
                                        const reach_window_layout_fill *offer)
{
    reach_window_snap_fill_state *fill = &snap->fill;
    const reach_monitor_info *monitor = reach_window_layout_monitor(snap->layout, offer->monitor);
    const float scale = reach_window_snap_scale(monitor);
    const float inset = roundf(REACH_WINDOW_SNAP_FILL_INSET * scale);
    const reach_rect_f32 spot = reach_rect_i32_to_f32(offer->bounds);
    fill->group = offer->group;
    fill->spot = offer->spot;
    fill->monitor = offer->monitor;
    fill->scale = scale;
    fill->goal = offer->bounds;
    fill->bounds = {spot.x + inset, spot.y + inset, spot.width - inset * 2.0f,
                    spot.height - inset * 2.0f};
    if (offer->candidates != nullptr && offer->candidate_count > 0)
    {
        fill->windows.assign(offer->candidates, offer->candidates + offer->candidate_count);
    }
    else
    {
        std::vector<reach_window_id>().swap(fill->windows);
    }
    fill->selected = SIZE_MAX;
    reach_motion_set(&fill->pill_opacity, 0.0f);
    reach_window_snap_fill_arrange_cards(fill);
    reach_feature_transition_set_anchor(&fill->transition, fill->bounds.width * 0.5f,
                                        fill->bounds.height * 0.5f);
}

static int32_t reach_window_snap_fill_shows(const reach_window_snap_fill_state *fill,
                                            const reach_window_layout_fill *offer)
{
    if (!fill->open || fill->group != offer->group || fill->spot != offer->spot ||
        fill->windows.size() != offer->candidate_count ||
        !reach_rect_i32_near(fill->goal, offer->bounds, 0))
    {
        return 0;
    }
    for (size_t index = 0; index < fill->windows.size(); ++index)
    {
        if (fill->windows[index] != offer->candidates[index])
        {
            return 0;
        }
    }
    return 1;
}

static void reach_window_snap_fill_close(reach_window_snap *snap)
{
    reach_window_snap_fill_state *fill = &snap->fill;
    reach_pressable_result press = {};
    reach_pressable_cancel(&fill->pressable, nullptr, &press);
    (void)reach_scroll_view_pointer_up(&fill->scroll);
    fill->open = 0;
    (void)reach_feature_transition_set_open(&fill->transition, 0);
}

void reach_window_snap_fill_sync(reach_window_snap *snap, reach_feature_tick_result *out)
{
    if (snap == nullptr || out == nullptr || snap->layout == nullptr)
    {
        return;
    }
    reach_window_snap_fill_state *fill = &snap->fill;
    const reach_window_layout_fill *offer = snap->drag.active || snap->game_mode
                                                ? nullptr
                                                : reach_window_layout_fill_spot(snap->layout);
    if (fill->held)
    {
        return;
    }
    if (offer == nullptr)
    {
        if (fill->open)
        {
            reach_window_snap_fill_close(snap);
            reach_window_snap_request_redraw(out);
        }
        return;
    }
    if (reach_window_snap_fill_shows(fill, offer))
    {
        return;
    }
    if (!fill->open)
    {
        reach_feature_transition_reset(&fill->transition);
        (void)reach_scroll_view_set_position(&fill->scroll, 0.0f);
        (void)reach_scroll_view_sync(&fill->scroll, REACH_SCROLL_VIEW_SET,
                                     reach_motion_now_seconds());
    }
    reach_window_snap_fill_load(snap, offer);
    fill->open = 1;
    (void)reach_feature_transition_set_open(&fill->transition, 1);
    reach_window_snap_request_redraw(out);
}

int32_t reach_window_snap_fill_set_open(reach_window_snap *snap, int32_t open,
                                        reach_feature_tick_result *out)
{
    if (snap == nullptr || open || !snap->fill.open)
    {
        return 0;
    }
    if (snap->fill.held)
    {
        snap->fill.open = 0;
    }
    else
    {
        reach_window_snap_fill_close(snap);
        reach_window_layout_fill_end(snap->layout);
    }
    reach_window_snap_request_redraw(out);
    return 1;
}

void reach_window_snap_fill_release(reach_window_snap *snap)
{
    reach_window_snap_fill_state *fill = &snap->fill;
    if (!fill->held)
    {
        return;
    }
    fill->held = 0;
    fill->open = 0;
    reach_feature_transition_reset(&fill->transition);
    reach_window_layout_fill_next(snap->layout, fill->group);
}

void reach_window_snap_fill_reset(reach_window_snap *snap)
{
    snap->fill.held = 0;
    snap->fill.open = 0;
    std::vector<reach_window_id>().swap(snap->fill.windows);
    snap->fill.selected = SIZE_MAX;
    reach_feature_transition_reset(&snap->fill.transition);
}

static void reach_window_snap_fill_pick(reach_window_snap *snap, size_t index,
                                        reach_capsule_action *action)
{
    reach_window_snap_fill_state *fill = &snap->fill;
    if (index >= fill->windows.size() || fill->held)
    {
        return;
    }
    const reach_window_id window = fill->windows[index];
    reach_rect_f32 from = reach_window_snap_fill_thumb(snap, index);
    from.x += fill->bounds.x;
    from.y +=
        fill->bounds.y - reach_scroll_view_value_at(&fill->scroll, reach_motion_now_seconds());
    fill->held = 1;
    if (!reach_window_snap_landing_begin_fill(
            snap, window, from, REACH_WINDOW_SNAP_FILL_THUMB_RADIUS * fill->scale, fill->goal))
    {
        (void)reach_window_layout_fill_pick(snap->layout, window);
        reach_window_snap_fill_release(snap);
    }
    action->kind = REACH_FEATURE_ACTION_FOCUS_WINDOW;
    action->window = window;
}

static void reach_window_snap_fill_reveal(reach_window_snap *snap, size_t index)
{
    reach_window_snap_fill_state *fill = &snap->fill;
    const reach_rect_f32 card = reach_window_snap_fill_card(fill, index);
    const float position = reach_scroll_view_position(&fill->scroll);
    const float top = card.y - fill->viewport.y - position;
    const float below = top + card.height - fill->viewport.height;
    const float delta = top < 0.0f ? top : fmaxf(0.0f, below);
    if (delta != 0.0f)
    {
        (void)reach_scroll_view_scroll_by(&fill->scroll, delta, reach_motion_now_seconds());
    }
}

static void reach_window_snap_fill_capsule_event(void *capsule, const reach_ui_event *event,
                                                 reach_capsule_event_result *out)
{
    if (capsule == nullptr)
    {
        return;
    }
    reach_window_snap *snap = static_cast<reach_window_snap *>(capsule);
    reach_window_snap_fill_state *fill = &snap->fill;
    *out = {};
    if (!fill->open || fill->held || fill->windows.empty())
    {
        return;
    }
    const int32_t chosen = fill->selected < fill->windows.size();
    if (event->type == REACH_UI_EVENT_ENTER)
    {
        reach_window_snap_fill_pick(snap, chosen ? fill->selected : 0, &out->action);
    }
    else if (event->type == REACH_UI_EVENT_ARROW_DOWN || event->type == REACH_UI_EVENT_ARROW_UP)
    {
        const size_t step = event->type == REACH_UI_EVENT_ARROW_DOWN ? 1 : fill->windows.size() - 1;
        const size_t next = chosen ? (fill->selected + step) % fill->windows.size() : 0;
        reach_window_snap_fill_select(snap, next);
        reach_window_snap_fill_reveal(snap, next);
    }
    else
    {
        return;
    }
    out->handled = 1;
    out->redraw = 1;
    out->request_update = 1;
}

static void reach_window_snap_fill_capsule_pointer(void *capsule, const reach_pointer_event *event,
                                                   reach_capsule_pointer_result *out)
{
    if (capsule == nullptr)
    {
        return;
    }
    reach_window_snap *snap = static_cast<reach_window_snap *>(capsule);
    reach_window_snap_fill_state *fill = &snap->fill;
    *out = {};
    if (!fill->open || fill->held)
    {
        return;
    }
    const float x = (float)event->x;
    const float y = (float)event->y;
    const double now = reach_motion_now_seconds();
    const int32_t inside = reach_rect_contains(fill->bounds, x, y);
    const size_t index = inside ? reach_window_snap_fill_hit(fill, x, y) : SIZE_MAX;
    const uint64_t target = index != SIZE_MAX ? (uint64_t)index : REACH_PRESSABLE_TARGET_NONE;
    reach_pressable_result press = {};
    switch (event->kind)
    {
    case REACH_POINTER_EVENT_DOWN:
        out->handled = inside;
        if (event->button != REACH_POINTER_BUTTON_PRIMARY || !inside)
        {
            return;
        }
        if ((reach_scroll_view_pointer_down(&fill->scroll, x, y, now) &
             REACH_SCROLL_VIEW_HANDLED) != 0)
        {
            out->redraw = 1;
            out->capture = 1;
            return;
        }
        if (index != SIZE_MAX)
        {
            reach_window_snap_fill_select(snap, index);
            reach_pressable_press(&fill->pressable, event->button, target,
                                  REACH_PRESSABLE_FEEDBACK_NONE, nullptr, &press);
            out->redraw = 1;
        }
        return;
    case REACH_POINTER_EVENT_MOVE:
        if (reach_scroll_view_dragging(&fill->scroll))
        {
            (void)reach_scroll_view_pointer_move(&fill->scroll, y, now);
            out->handled = 1;
            out->redraw = 1;
            return;
        }
        if (reach_pressable_tracking(&fill->pressable))
        {
            reach_pressable_update(&fill->pressable, target, &press);
        }
        else if (index != SIZE_MAX && index != fill->selected)
        {
            reach_window_snap_fill_select(snap, index);
            out->redraw = 1;
        }
        out->handled = inside;
        return;
    case REACH_POINTER_EVENT_UP:
        if ((reach_scroll_view_pointer_up(&fill->scroll) & REACH_SCROLL_VIEW_RELEASE) != 0)
        {
            out->capture = -1;
            out->handled = 1;
            return;
        }
        if (reach_pressable_tracking(&fill->pressable))
        {
            reach_pressable_release(&fill->pressable, event->button, target, nullptr, &press);
            out->handled = 1;
            if (press.activated)
            {
                reach_window_snap_fill_pick(snap, index, &out->action);
                out->redraw = 1;
            }
        }
        return;
    case REACH_POINTER_EVENT_WHEEL:
        if (inside)
        {
            (void)reach_scroll_view_wheel(&fill->scroll, x, y, event->wheel_delta, now);
            out->handled = 1;
            out->redraw = 1;
        }
        return;
    case REACH_POINTER_EVENT_CANCEL:
        if ((reach_scroll_view_pointer_up(&fill->scroll) & REACH_SCROLL_VIEW_RELEASE) != 0)
        {
            out->capture = -1;
        }
        reach_pressable_cancel(&fill->pressable, nullptr, &press);
        return;
    default:
        return;
    }
}

static void reach_window_snap_fill_capsule_tick(void *capsule, double delta_seconds,
                                                reach_feature_tick_result *out)
{
    if (capsule == nullptr)
    {
        return;
    }
    reach_window_snap_fill_state *fill = &static_cast<reach_window_snap *>(capsule)->fill;
    if (reach_feature_transition_tick(&fill->transition, delta_seconds))
    {
        out->redraw = 1;
    }
    if (reach_scroll_view_active(&fill->scroll) &&
        reach_motion_wait_ms(reach_scroll_view_deadline(&fill->scroll)) == 0)
    {
        reach_scroll_view_settle(&fill->scroll);
        out->redraw = 1;
    }
    if (!fill->open && !fill->held && !reach_feature_transition_visible(&fill->transition) &&
        !fill->windows.empty())
    {
        std::vector<reach_window_id>().swap(fill->windows);
        fill->selected = SIZE_MAX;
    }
}

static int32_t reach_window_snap_fill_capsule_is_open(const void *capsule)
{
    return capsule != nullptr && static_cast<const reach_window_snap *>(capsule)->fill.open;
}

static int32_t reach_window_snap_fill_capsule_visible(const void *capsule)
{
    return capsule != nullptr &&
           reach_feature_transition_visible(
               &static_cast<const reach_window_snap *>(capsule)->fill.transition);
}

static int32_t reach_window_snap_fill_capsule_sequence(const void *capsule)
{
    if (capsule == nullptr)
    {
        return 0;
    }
    const reach_window_snap_fill_state *fill =
        &static_cast<const reach_window_snap *>(capsule)->fill;
    return reach_scroll_view_dragging(&fill->scroll) || reach_pressable_tracking(&fill->pressable);
}

static void reach_window_snap_fill_capsule_geometry(const void *capsule,
                                                    reach_feature_surface_geometry *out)
{
    if (capsule == nullptr)
    {
        return;
    }
    const reach_window_snap_fill_state *fill =
        &static_cast<const reach_window_snap *>(capsule)->fill;
    *out = {};
    out->visible_bounds = fill->bounds;
    out->envelope_bounds = fill->bounds;
    reach_feature_transition_presentation(&fill->transition, out);
    out->wait_for_presentation |= fill->held;
    if (reach_scroll_view_active(&fill->scroll))
    {
        const double deadline = reach_scroll_view_deadline(&fill->scroll);
        if (out->deadline_seconds <= 0.0 || deadline < out->deadline_seconds)
        {
            out->deadline_seconds = deadline;
        }
    }
}

const reach_feature_capsule_ops *reach_window_snap_fill_capsule_ops(void)
{
    static const reach_feature_capsule_ops ops = []
    {
        reach_feature_capsule_ops value = {};
        value.tick = reach_window_snap_fill_capsule_tick;
        value.is_open = reach_window_snap_fill_capsule_is_open;
        value.wants_pointer_move = reach_window_snap_fill_capsule_is_open;
        value.handle_pointer = reach_window_snap_fill_capsule_pointer;
        value.pointer_sequence_active = reach_window_snap_fill_capsule_sequence;
        value.surface_geometry = reach_window_snap_fill_capsule_geometry;
        value.handle_event = reach_window_snap_fill_capsule_event;
        value.presentation_visible = reach_window_snap_fill_capsule_visible;
        return value;
    }();
    return &ops;
}

const reach_ui_event_type *reach_window_snap_fill_events(size_t *out_count)
{
    static const reach_ui_event_type events[] = {REACH_UI_EVENT_ENTER, REACH_UI_EVENT_ARROW_UP,
                                                 REACH_UI_EVENT_ARROW_DOWN};
    *out_count = sizeof(events) / sizeof(events[0]);
    return events;
}

uint32_t reach_window_snap_fill_monitor(const void *capsule)
{
    if (capsule == nullptr)
    {
        return 0;
    }
    return static_cast<const reach_window_snap *>(capsule)->fill.monitor;
}

int32_t reach_window_snap_fill_arrange(reach_window_snap *snap, float dpi_scale)
{
    reach_feature_transition_configure(&snap->fill.transition, dpi_scale,
                                       REACH_FEATURE_TRANSITION_FROM_BELOW);
    return 0;
}

static reach_result reach_window_snap_fill_card_render(reach_window_snap *snap,
                                                       const reach_window_snap_render_context *ctx,
                                                       size_t index, uint64_t id,
                                                       reach_render_command_buffer *out)
{
    const reach_window_snap_fill_state *fill = &snap->fill;
    const reach_theme *theme = ctx->theme;
    const float scale = fill->scale;
    const reach_window_id window = fill->windows[index];
    const reach_rect_f32 card = reach_window_snap_fill_card(fill, index);
    const reach_rect_f32 thumb = reach_window_snap_fill_thumb(snap, index);
    const float padding = roundf(REACH_WINDOW_SNAP_FILL_CARD_PADDING * scale);
    const float title = roundf(REACH_WINDOW_SNAP_FILL_CARD_TITLE * scale);
    const float size = roundf(REACH_WINDOW_SNAP_FILL_CARD_ICON * scale);
    const uint64_t icon_id = reach_window_snap_window_icon(snap, window, ctx->icon_size_px);

    reach_render_group image = {};
    image.id = id;
    image.parent_id = REACH_WINDOW_SNAP_FILL_GROUP_CONTENT;
    image.bounds = {0.0f, 0.0f, thumb.width, thumb.height};
    reach_motion_set(&image.x, thumb.x);
    reach_motion_set(&image.y, thumb.y);
    reach_motion_set(&image.scale, 1.0f);
    reach_result result = reach_render_group_round_clip(
        &image,
        {0.0f, 0.0f, fill->bounds.width,
         fill->viewport.y + (float)fill->rows * (fill->card_height + fill->gap)},
        thumb.width, thumb.height, REACH_WINDOW_SNAP_FILL_THUMB_RADIUS * scale);
    reach_window_thumbnail thumbnail = {};
    thumbnail.window = window;
    thumbnail.icon_id = icon_id;
    thumbnail.placeholder = theme->surface.item;
    thumbnail.content = image.bounds;
    if (result == REACH_OK)
    {
        result = reach_window_thumbnail_push(out, &image, &thumbnail);
    }

    reach_render_group header = {};
    header.id = id + 1;
    header.parent_id = REACH_WINDOW_SNAP_FILL_GROUP_CONTENT;
    header.bounds = {0.0f, 0.0f, size, size};
    reach_motion_set(&header.x, card.x + padding);
    reach_motion_set(&header.y, roundf(card.y + padding + (title - size) * 0.5f));
    if (result == REACH_OK && icon_id != 0)
    {
        result = reach_render_command_buffer_begin_group(out, &header);
        reach_render_command icon = {};
        icon.type = REACH_RENDER_COMMAND_ICON;
        icon.rect = header.bounds;
        icon.icon_id = icon_id;
        icon.color = {1.0f, 1.0f, 1.0f, 1.0f};
        if (result == REACH_OK)
        {
            result = reach_render_command_buffer_push(out, &icon);
        }
        reach_render_command_buffer_end_group(out);
    }

    const float text_x = padding * 2.0f + size;
    reach_render_group name = {};
    name.id = id + 2;
    name.parent_id = REACH_WINDOW_SNAP_FILL_GROUP_CONTENT;
    name.bounds = {0.0f, 0.0f, fmaxf(1.0f, card.width - text_x - padding), title};
    reach_motion_set(&name.x, card.x + text_x);
    reach_motion_set(&name.y, card.y + padding);
    if (result == REACH_OK)
    {
        result = reach_render_command_buffer_begin_group(out, &name);
        reach_render_command text = {};
        text.type = REACH_RENDER_COMMAND_TEXT;
        text.rect = name.bounds;
        text.color = theme->text.primary;
        text.text_size = REACH_TEXT_SIZE_MEDIUM * scale;
        text.text_ellipsis = 1;
        reach_window_tracking_app_display_name(
            reach_window_tracking_window_by_id(snap->windows, window), text.text, 260);
        if (result == REACH_OK && text.text[0] != 0)
        {
            result = reach_render_command_buffer_push(out, &text);
        }
        reach_render_command_buffer_end_group(out);
    }
    return result;
}

reach_result
reach_window_snap_fill_append_render_commands(reach_window_snap *snap,
                                              const reach_window_snap_render_context *ctx,
                                              reach_render_command_buffer *out)
{
    const reach_window_snap_fill_state *fill = &snap->fill;
    const reach_theme *theme = ctx->theme;
    const float scale = fill->scale;
    reach_render_command_buffer_clear(out);
    if (fill->windows.empty())
    {
        return REACH_OK;
    }
    reach_rect_motion panel = {};
    reach_window_snap_rect_set(&panel, {0.0f, 0.0f, fill->bounds.width, fill->bounds.height});
    reach_result result = reach_ui_motion_background_render(
        out, &panel, REACH_WINDOW_SNAP_FILL_RADIUS * scale, reach_border_thickness(scale),
        theme->surface.raised, theme->border, nullptr, scale,
        REACH_WINDOW_SNAP_FILL_GROUP_BACKGROUND, 0, {});
    reach_scroll_view_group viewport = {};
    viewport.id = REACH_WINDOW_SNAP_FILL_GROUP_VIEWPORT;
    viewport.bounds = fill->viewport;
    if (result == REACH_OK)
    {
        result = reach_scroll_view_push_viewport(&fill->scroll, &viewport, out);
    }
    if (result == REACH_OK && fill->selected < fill->windows.size())
    {
        reach_render_group pill = {};
        pill.id = REACH_WINDOW_SNAP_FILL_GROUP_PILL;
        pill.parent_id = REACH_WINDOW_SNAP_FILL_GROUP_CONTENT;
        pill.bounds = {0.0f, 0.0f, fill->card_width, fill->card_height};
        pill.opacity = fill->pill_opacity;
        result = reach_render_push_rect_motion(out, &pill, &fill->pill.rect,
                                               REACH_WINDOW_SNAP_FILL_RADIUS * scale,
                                               theme->accent.fill);
    }
    const reach_scroll_view_window rows =
        reach_scroll_view_item_window(&fill->scroll, fill->card_height + fill->gap, fill->rows,
                                      fill->visible_rows, 0, REACH_WINDOW_SNAP_FILL_ROW_CAPACITY);
    const size_t last = (rows.first + rows.count) * fill->columns;
    for (size_t index = rows.first * fill->columns;
         index < last && index < fill->windows.size() && result == REACH_OK; ++index)
    {
        result = reach_window_snap_fill_card_render(
            snap, ctx, index,
            REACH_WINDOW_SNAP_FILL_GROUP_CARDS + index * REACH_WINDOW_SNAP_FILL_GROUP_STRIDE, out);
    }
    if (result == REACH_OK && reach_scroll_view_has_scrollbar(&fill->scroll))
    {
        reach_motion opaque = {};
        reach_motion_set(&opaque, 1.0f);
        reach_scroll_view_group bar = {};
        bar.id = REACH_WINDOW_SNAP_FILL_GROUP_SCROLLBAR;
        bar.opacity = &opaque;
        result = reach_scroll_view_push_scrollbar(
            &fill->scroll, {fill->bounds.x, fill->bounds.y, 0.0f, 0.0f},
            {theme->fill.primary, theme->text.secondary}, &bar, reach_motion_now_seconds(), out);
    }
    return result;
}
