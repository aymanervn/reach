#include "open_with_common.h"

#include <math.h>
#include <new>

static const float REACH_OPEN_WITH_WIDTH_DP = 420.0f;
static const float REACH_OPEN_WITH_PADDING_DP = 8.0f;
static const float REACH_OPEN_WITH_TEXT_INSET_DP = 8.0f;
static const float REACH_OPEN_WITH_TITLE_HEIGHT_DP = 26.0f;
static const float REACH_OPEN_WITH_SUBTITLE_HEIGHT_DP = 18.0f;
static const float REACH_OPEN_WITH_SECTION_GAP_DP = 8.0f;
static const float REACH_OPEN_WITH_ROW_HEIGHT_DP = 44.0f;
static const float REACH_OPEN_WITH_VISIBLE_ROWS = 7.0f;
static const float REACH_OPEN_WITH_SCREEN_MARGIN_DP = 12.0f;
static const float REACH_OPEN_WITH_SCROLLBAR_GUTTER_DP = 12.0f;
static const float REACH_OPEN_WITH_SCROLLBAR_WIDTH_DP = 4.0f;
static const float REACH_OPEN_WITH_SCROLLBAR_THUMB_DP = 24.0f;
static const float REACH_OPEN_WITH_WHEEL_DP = 72.0f;

static reach_open_with *reach_open_with_from(void *capsule)
{
    return static_cast<reach_open_with *>(capsule);
}

static const reach_open_with *reach_open_with_from(const void *capsule)
{
    return static_cast<const reach_open_with *>(capsule);
}

static int32_t reach_open_with_contains(reach_rect_f32 rect, int32_t x, int32_t y)
{
    return rect.width > 0.0f && rect.height > 0.0f && (float)x >= rect.x &&
           (float)x < rect.x + rect.width && (float)y >= rect.y && (float)y < rect.y + rect.height;
}

static size_t reach_open_with_target_count(const reach_open_with *open_with)
{
    return open_with->request.id != 0 ? open_with->request.handler_count + 1 : 0;
}

reach_rect_f32 reach_open_with_target_bounds(const reach_open_with *open_with, size_t target)
{
    const reach_open_with_layout &layout = open_with->layout;
    if (target >= open_with->request.handler_count)
    {
        return layout.browse;
    }
    return {layout.viewport.x, layout.viewport.y + layout.row_height * (float)target,
            layout.row_width, layout.row_height};
}

static size_t reach_open_with_target_at(const reach_open_with *open_with, int32_t x, int32_t y)
{
    const reach_open_with_layout &layout = open_with->layout;
    if (!open_with->open || open_with->request.id == 0)
    {
        return REACH_OPEN_WITH_NO_TARGET;
    }
    if (reach_open_with_contains(layout.browse, x, y))
    {
        return open_with->request.handler_count;
    }
    if (!reach_open_with_contains(layout.viewport, x, y) || layout.row_height <= 0.0f ||
        (float)x >= layout.viewport.x + layout.row_width)
    {
        return REACH_OPEN_WITH_NO_TARGET;
    }
    float scroll = reach_scroll_view_value_at(&open_with->scroll, reach_motion_now_seconds());
    float offset = (float)y - layout.viewport.y + scroll;
    size_t row = offset >= 0.0f ? (size_t)(offset / layout.row_height) : REACH_OPEN_WITH_NO_TARGET;
    return row < open_with->request.handler_count ? row : REACH_OPEN_WITH_NO_TARGET;
}

static void reach_open_with_set_hovered(reach_open_with *open_with, size_t target)
{
    if (open_with->hovered == target)
    {
        return;
    }
    double now = reach_motion_now_seconds();
    if (open_with->hovered < REACH_OPEN_WITH_TARGET_CAPACITY)
    {
        reach_motion_animate_spec_to_at(&open_with->hover[open_with->hovered], 0.0f,
                                        open_with->fade_out, now);
    }
    if (target < REACH_OPEN_WITH_TARGET_CAPACITY)
    {
        reach_motion_animate_spec_to_at(&open_with->hover[target], 1.0f, open_with->fade_in, now);
    }
    open_with->hovered = target;
}

static void reach_open_with_clear_interaction(reach_open_with *open_with)
{
    open_with->hovered = REACH_OPEN_WITH_NO_TARGET;
    for (reach_motion &hover : open_with->hover)
    {
        reach_motion_set(&hover, 0.0f);
    }
    reach_pressable_reset(&open_with->pressable, nullptr);
    (void)reach_scroll_view_pointer_up(&open_with->scroll);
}

static void reach_open_with_on_request_ready(void *user)
{
    REACH_ASSERT_UI_THREAD();
    reach_open_with *open_with = static_cast<reach_open_with *>(user);
    if (!open_with->port.ops.take_request(open_with->port.provider, &open_with->request))
    {
        return;
    }
    open_with->selected = 0;
    open_with->content_changed = 1;
    reach_open_with_clear_interaction(open_with);
    (void)reach_scroll_view_set_position(&open_with->scroll, 0.0f);
    (void)reach_scroll_view_sync(&open_with->scroll, nullptr, REACH_SCROLL_VIEW_SET,
                                 reach_motion_now_seconds());

    if (open_with->game_mode || open_with->routes.present == nullptr ||
        !open_with->routes.present(open_with->routes.user))
    {
        (void)open_with->port.ops.show_system_chooser(open_with->port.provider,
                                                      open_with->request.id);
        return;
    }
    if (open_with->request_update != nullptr)
    {
        open_with->request_update(open_with->request_update_user);
    }
}

static void reach_open_with_activate(reach_open_with *open_with, size_t target,
                                     reach_capsule_action *action)
{
    if (target >= reach_open_with_target_count(open_with))
    {
        return;
    }
    const reach_file_handlers_port &port = open_with->port;
    reach_result result = target < open_with->request.handler_count
                              ? port.ops.open(port.provider, open_with->request.id, target)
                              : port.ops.choose_program(port.provider, open_with->request.id);
    if (result == REACH_OK)
    {
        action->kind = REACH_FEATURE_ACTION_CLOSE_SELF;
    }
}

static void reach_open_with_scroll_to_selected(reach_open_with *open_with)
{
    const reach_open_with_layout &layout = open_with->layout;
    if (open_with->selected >= open_with->request.handler_count)
    {
        return;
    }
    float top = layout.row_height * (float)open_with->selected;
    float bottom = top + layout.row_height;
    float position = reach_scroll_view_position(&open_with->scroll);
    float delta = 0.0f;
    if (top < position)
    {
        delta = top - position;
    }
    else if (bottom > position + layout.viewport.height)
    {
        delta = bottom - position - layout.viewport.height;
    }
    if (delta != 0.0f)
    {
        (void)reach_scroll_view_scroll_by(&open_with->scroll, delta, reach_motion_now_seconds());
    }
}

static void reach_open_with_capsule_handle_event(void *capsule, const reach_ui_event *event,
                                                 reach_capsule_event_result *out)
{
    reach_open_with *open_with = reach_open_with_from(capsule);
    if (out == nullptr)
    {
        return;
    }
    *out = {};
    if (open_with == nullptr || event == nullptr || !open_with->open)
    {
        return;
    }
    if (event->type == REACH_UI_EVENT_ENTER)
    {
        out->handled = 1;
        reach_open_with_activate(open_with, open_with->selected, &out->action);
        return;
    }
    size_t count = reach_open_with_target_count(open_with);
    if ((event->type != REACH_UI_EVENT_ARROW_UP && event->type != REACH_UI_EVENT_ARROW_DOWN) ||
        count == 0)
    {
        return;
    }
    size_t step = event->type == REACH_UI_EVENT_ARROW_UP ? count - 1 : 1;
    open_with->selected = (open_with->selected + step) % count;
    reach_open_with_scroll_to_selected(open_with);
    out->handled = 1;
    out->redraw = 1;
    out->relayout = 1;
    out->request_update = 1;
}

static void reach_open_with_apply_press(const reach_pressable_result *press,
                                        reach_capsule_pointer_result *out)
{
    out->redraw |= press->redraw;
    if (press->capture != 0)
    {
        out->capture = press->capture;
    }
    out->sync_pointer_subscriptions |= press->sync_pointer_subscriptions;
}

static uint64_t reach_open_with_press_target(size_t target)
{
    return target < REACH_OPEN_WITH_TARGET_CAPACITY ? (uint64_t)target
                                                    : REACH_PRESSABLE_TARGET_NONE;
}

static void reach_open_with_pointer_down(reach_open_with *open_with,
                                         const reach_pointer_event *event,
                                         reach_capsule_pointer_result *out)
{
    if (!reach_open_with_contains(open_with->layout.bounds, event->x, event->y))
    {
        return;
    }
    out->handled = 1;
    if (event->button != REACH_POINTER_BUTTON_PRIMARY)
    {
        return;
    }
    if (reach_scroll_view_pointer_down(&open_with->scroll, (float)event->x, (float)event->y,
                                       reach_motion_now_seconds()) != 0)
    {
        out->capture = 1;
        out->redraw = 1;
        out->relayout = 1;
        return;
    }
    size_t target = reach_open_with_target_at(open_with, event->x, event->y);
    if (target == REACH_OPEN_WITH_NO_TARGET)
    {
        return;
    }
    reach_pressable_result press = {};
    reach_pressable_press(&open_with->pressable, REACH_POINTER_BUTTON_PRIMARY,
                          reach_open_with_press_target(target), REACH_PRESSABLE_FEEDBACK_NONE,
                          nullptr, &press);
    reach_open_with_apply_press(&press, out);
}

static void reach_open_with_pointer_up(reach_open_with *open_with, const reach_pointer_event *event,
                                       reach_capsule_pointer_result *out)
{
    if (event->button != REACH_POINTER_BUTTON_PRIMARY)
    {
        return;
    }
    if ((reach_scroll_view_pointer_up(&open_with->scroll) & REACH_SCROLL_VIEW_RELEASE) != 0)
    {
        out->handled = 1;
        out->capture = -1;
        return;
    }
    out->handled = reach_pressable_tracking(&open_with->pressable);
    reach_pressable_result press = {};
    reach_pressable_release(
        &open_with->pressable, REACH_POINTER_BUTTON_PRIMARY,
        reach_open_with_press_target(reach_open_with_target_at(open_with, event->x, event->y)),
        nullptr, &press);
    reach_open_with_apply_press(&press, out);
    if (press.activated)
    {
        reach_open_with_activate(open_with, (size_t)press.activated_target, &out->action);
    }
}

static void reach_open_with_pointer_move(reach_open_with *open_with,
                                         const reach_pointer_event *event,
                                         reach_capsule_pointer_result *out)
{
    out->handled = 1;
    if (reach_scroll_view_dragging(&open_with->scroll))
    {
        if (reach_scroll_view_pointer_move(&open_with->scroll, (float)event->y,
                                           reach_motion_now_seconds()) != 0)
        {
            reach_open_with_set_hovered(open_with, REACH_OPEN_WITH_NO_TARGET);
            out->redraw = 1;
            out->relayout = 1;
        }
        return;
    }
    size_t target = reach_open_with_target_at(open_with, event->x, event->y);
    if (reach_pressable_tracking(&open_with->pressable))
    {
        reach_pressable_result press = {};
        reach_pressable_update(&open_with->pressable, reach_open_with_press_target(target), &press);
        reach_open_with_apply_press(&press, out);
    }
    if (target != open_with->hovered)
    {
        reach_open_with_set_hovered(open_with, target);
        out->redraw = 1;
    }
}

static void reach_open_with_pointer_wheel(reach_open_with *open_with,
                                          const reach_pointer_event *event,
                                          reach_capsule_pointer_result *out)
{
    if (!reach_open_with_contains(open_with->layout.viewport, event->x, event->y))
    {
        return;
    }
    (void)reach_scroll_view_wheel(&open_with->scroll, (float)event->x, (float)event->y,
                                  event->wheel_delta, reach_motion_now_seconds());
    reach_open_with_set_hovered(open_with, REACH_OPEN_WITH_NO_TARGET);
    out->handled = 1;
    out->redraw = 1;
    out->relayout = 1;
}

static void reach_open_with_pointer_cancel(reach_open_with *open_with,
                                           reach_capsule_pointer_result *out)
{
    if ((reach_scroll_view_pointer_up(&open_with->scroll) & REACH_SCROLL_VIEW_RELEASE) != 0)
    {
        out->handled = 1;
        out->capture = -1;
    }
    reach_pressable_result press = {};
    reach_pressable_cancel(&open_with->pressable, nullptr, &press);
    reach_open_with_apply_press(&press, out);
}

static void reach_open_with_capsule_handle_pointer(void *capsule, const reach_pointer_event *event,
                                                   reach_capsule_pointer_result *out)
{
    reach_open_with *open_with = reach_open_with_from(capsule);
    if (out == nullptr)
    {
        return;
    }
    *out = {};
    if (open_with == nullptr || event == nullptr || !open_with->open)
    {
        return;
    }
    switch (event->kind)
    {
    case REACH_POINTER_EVENT_DOWN:
        reach_open_with_pointer_down(open_with, event, out);
        return;
    case REACH_POINTER_EVENT_UP:
        reach_open_with_pointer_up(open_with, event, out);
        return;
    case REACH_POINTER_EVENT_MOVE:
        reach_open_with_pointer_move(open_with, event, out);
        return;
    case REACH_POINTER_EVENT_WHEEL:
        reach_open_with_pointer_wheel(open_with, event, out);
        return;
    case REACH_POINTER_EVENT_LEAVE:
        out->redraw = open_with->hovered != REACH_OPEN_WITH_NO_TARGET;
        reach_open_with_set_hovered(open_with, REACH_OPEN_WITH_NO_TARGET);
        return;
    case REACH_POINTER_EVENT_CANCEL:
        reach_open_with_pointer_cancel(open_with, out);
        return;
    default:
        return;
    }
}

int32_t reach_open_with_set_open(reach_open_with *open_with, int32_t open)
{
    int32_t next = open ? 1 : 0;
    if (open_with == nullptr || open_with->open == next || (next && open_with->request.id == 0))
    {
        return 0;
    }
    open_with->open = next;
    reach_open_with_clear_interaction(open_with);
    (void)reach_feature_transition_set_open(&open_with->transition, next);
    return 1;
}

static int32_t reach_open_with_rect_equal(reach_rect_f32 a, reach_rect_f32 b)
{
    return fabsf(a.x - b.x) < 0.5f && fabsf(a.y - b.y) < 0.5f && fabsf(a.width - b.width) < 0.5f &&
           fabsf(a.height - b.height) < 0.5f;
}

static reach_open_with_layout reach_open_with_compute_layout(size_t count, float border,
                                                             reach_rect_f32 monitor, float scale)
{
    const float inset = border + REACH_OPEN_WITH_PADDING_DP * scale;
    const float text_inset = REACH_OPEN_WITH_TEXT_INSET_DP * scale;
    const float gap = REACH_OPEN_WITH_SECTION_GAP_DP * scale;
    const float title_height = REACH_OPEN_WITH_TITLE_HEIGHT_DP * scale;
    const float subtitle_height = REACH_OPEN_WITH_SUBTITLE_HEIGHT_DP * scale;
    const float row_height = REACH_OPEN_WITH_ROW_HEIGHT_DP * scale;
    const float margin = REACH_OPEN_WITH_SCREEN_MARGIN_DP * scale;
    const float chrome = inset * 2.0f + title_height + subtitle_height + gap * 3.0f + row_height;
    const float available = fmaxf(0.0f, monitor.height - margin * 2.0f - chrome);
    const float content = row_height * (float)(count > 0 ? count : 1);
    const float list_height =
        fminf(fminf(content, row_height * REACH_OPEN_WITH_VISIBLE_ROWS), available);

    reach_open_with_layout layout = {};
    layout.row_height = row_height;
    layout.bounds.width =
        floorf(fminf(REACH_OPEN_WITH_WIDTH_DP * scale, fmaxf(0.0f, monitor.width - margin * 2.0f)));
    layout.bounds.height = ceilf(chrome + list_height);
    layout.bounds.x = floorf(monitor.x + (monitor.width - layout.bounds.width) * 0.5f);
    layout.bounds.y = floorf(monitor.y + (monitor.height - layout.bounds.height) * 0.5f);

    const float left = layout.bounds.x + inset;
    const float width = fmaxf(0.0f, layout.bounds.width - inset * 2.0f);
    layout.title = {left + text_inset, layout.bounds.y + inset,
                    fmaxf(0.0f, width - text_inset * 2.0f), title_height};
    layout.subtitle = {layout.title.x, layout.title.y + title_height, layout.title.width,
                       subtitle_height};
    layout.viewport = {left, layout.subtitle.y + subtitle_height + gap, width, list_height};
    layout.separator = reach_rect_f32{left, layout.viewport.y + list_height + gap, width, 1.0f};
    layout.browse = {left, layout.separator.y + gap, width, row_height};
    layout.row_width = row_height * (float)count > list_height + 0.5f
                           ? fmaxf(0.0f, width - REACH_OPEN_WITH_SCROLLBAR_GUTTER_DP * scale)
                           : width;
    return layout;
}

int32_t reach_open_with_arrange(reach_open_with *open_with, const reach_theme *theme,
                                reach_rect_f32 monitor_bounds, float dpi_scale)
{
    if (open_with == nullptr)
    {
        return 0;
    }
    const reach_theme *resolved = theme != nullptr ? theme : reach_theme_default();
    const float scale = dpi_scale > 0.0f ? dpi_scale : 1.0f;
    reach_feature_transition_configure(&open_with->transition, resolved, scale,
                                       REACH_FEATURE_TRANSITION_FROM_BELOW);
    open_with->fade_in = reach_theme_motion_preset(resolved, REACH_MOTION_PRESET_FADE_IN);
    open_with->fade_out = reach_theme_motion_preset(resolved, REACH_MOTION_PRESET_FADE_OUT);

    const size_t count = open_with->request.handler_count;
    const reach_open_with_layout layout = reach_open_with_compute_layout(
        count, reach_theme_border_thickness(resolved, scale), monitor_bounds, scale);
    const reach_rect_f32 &viewport = layout.viewport;
    reach_rect_f32 track = {};
    if (layout.row_width < viewport.width)
    {
        const float track_width = REACH_OPEN_WITH_SCROLLBAR_WIDTH_DP * scale;
        track = {viewport.x + viewport.width - track_width, viewport.y, track_width,
                 viewport.height};
    }

    reach_scroll_view_config config = open_with->scroll.config;
    config.wheel_delta = REACH_OPEN_WITH_WHEEL_DP * scale;
    config.minimum_thumb = REACH_OPEN_WITH_SCROLLBAR_THUMB_DP * scale;
    reach_scroll_view_configure(&open_with->scroll, &config);
    reach_scroll_view_set_extents(&open_with->scroll, layout.row_height * (float)count,
                                  viewport.height);
    (void)reach_scroll_view_sync(&open_with->scroll, nullptr, REACH_SCROLL_VIEW_WHEEL,
                                 reach_motion_now_seconds());
    reach_scroll_view_set_frame(&open_with->scroll, viewport, track);

    const int32_t changed = open_with->layout_scale != scale ||
                            !reach_open_with_rect_equal(layout.bounds, open_with->layout.bounds) ||
                            !reach_open_with_rect_equal(viewport, open_with->layout.viewport);
    open_with->layout = layout;
    open_with->layout_scale = scale;
    return changed;
}

static void reach_open_with_capsule_reset(void *capsule)
{
    reach_open_with *open_with = reach_open_with_from(capsule);
    if (open_with == nullptr)
    {
        return;
    }
    open_with->open = 0;
    open_with->request = {};
    open_with->selected = 0;
    open_with->content_changed = 0;
    open_with->layout = {};
    reach_open_with_clear_interaction(open_with);
    reach_feature_transition_reset(&open_with->transition);
}

static void reach_open_with_capsule_tick(void *capsule, double delta_seconds,
                                         reach_feature_tick_result *out)
{
    reach_open_with *open_with = reach_open_with_from(capsule);
    if (open_with == nullptr || out == nullptr)
    {
        return;
    }
    *out = {};
    if (reach_feature_transition_tick(&open_with->transition, delta_seconds))
    {
        out->redraw = 1;
        out->relayout = !reach_feature_transition_visible(&open_with->transition);
        out->request_update = reach_feature_transition_needs_update(&open_with->transition);
    }
    if (reach_scroll_view_active(&open_with->scroll) &&
        reach_motion_wait_ms(reach_scroll_view_deadline(&open_with->scroll)) == 0)
    {
        reach_scroll_view_settle(&open_with->scroll);
        out->redraw = 1;
        out->relayout = 1;
    }
    if (open_with->content_changed)
    {
        open_with->content_changed = 0;
        out->redraw = 1;
        out->relayout = 1;
        out->request_update = 1;
    }
}

static int32_t reach_open_with_capsule_is_open(const void *capsule)
{
    const reach_open_with *open_with = reach_open_with_from(capsule);
    return open_with != nullptr && open_with->open;
}

static void reach_open_with_capsule_on_game_mode(void *capsule, int32_t enabled)
{
    reach_open_with *open_with = reach_open_with_from(capsule);
    if (open_with == nullptr)
    {
        return;
    }
    open_with->game_mode = enabled;
    if (enabled)
    {
        (void)reach_open_with_set_open(open_with, 0);
        reach_feature_transition_reset(&open_with->transition);
        reach_scroll_view_settle(&open_with->scroll);
    }
}

static int32_t reach_open_with_capsule_pointer_sequence_active(const void *capsule)
{
    const reach_open_with *open_with = reach_open_with_from(capsule);
    return open_with != nullptr && (reach_scroll_view_dragging(&open_with->scroll) ||
                                    reach_pressable_tracking(&open_with->pressable));
}

static void reach_open_with_capsule_surface_geometry(const void *capsule,
                                                     reach_feature_surface_geometry *out)
{
    if (out == nullptr)
    {
        return;
    }
    *out = {};
    const reach_open_with *open_with = reach_open_with_from(capsule);
    if (open_with == nullptr)
    {
        return;
    }
    out->visible_bounds = open_with->layout.bounds;
    out->envelope_bounds = open_with->layout.bounds;
    reach_feature_transition_presentation(&open_with->transition, out);
    if (reach_scroll_view_active(&open_with->scroll))
    {
        double deadline = reach_scroll_view_deadline(&open_with->scroll);
        if (out->deadline_seconds <= 0.0 || deadline < out->deadline_seconds)
        {
            out->deadline_seconds = deadline;
        }
    }
}

static int32_t reach_open_with_capsule_presentation_visible(const void *capsule)
{
    const reach_open_with *open_with = reach_open_with_from(capsule);
    return open_with != nullptr && reach_feature_transition_visible(&open_with->transition);
}

const reach_feature_capsule_ops *reach_open_with_capsule_ops(void)
{
    static const reach_feature_capsule_ops ops = {
        reach_open_with_capsule_reset,
        reach_open_with_capsule_tick,
        reach_open_with_capsule_is_open,
        reach_open_with_capsule_on_game_mode,
        nullptr,
        reach_open_with_capsule_is_open,
        reach_open_with_capsule_handle_pointer,
        reach_open_with_capsule_pointer_sequence_active,
        nullptr,
        reach_open_with_capsule_surface_geometry,
        nullptr,
        reach_open_with_capsule_handle_event,
        nullptr,
        reach_open_with_capsule_presentation_visible,
    };
    return &ops;
}

const reach_ui_event_type *reach_open_with_window_events(size_t *out_count)
{
    static const reach_ui_event_type events[] = {REACH_UI_EVENT_ENTER, REACH_UI_EVENT_ARROW_UP,
                                                 REACH_UI_EVENT_ARROW_DOWN};
    if (out_count != nullptr)
    {
        *out_count = sizeof(events) / sizeof(events[0]);
    }
    return events;
}

void reach_open_with_attach(reach_open_with *open_with, const reach_file_handlers_port *port,
                            reach_icon_service *icons, void (*request_update)(void *user),
                            void *user)
{
    if (open_with == nullptr)
    {
        return;
    }
    open_with->port = port != nullptr ? *port : reach_file_handlers_port{};
    open_with->icons = icons;
    open_with->request_update = request_update;
    open_with->request_update_user = user;
}

void reach_open_with_set_routes(reach_open_with *open_with, const reach_open_with_routes *routes)
{
    if (open_with != nullptr)
    {
        open_with->routes = routes != nullptr ? *routes : reach_open_with_routes{};
    }
}

void reach_open_with_start(reach_open_with *open_with)
{
    if (open_with == nullptr || open_with->started || open_with->port.provider == nullptr)
    {
        return;
    }
    open_with->started =
        open_with->port.ops.start(open_with->port.provider, reach_open_with_on_request_ready,
                                  open_with) == REACH_OK;
}

void reach_open_with_stop(reach_open_with *open_with)
{
    if (open_with != nullptr && open_with->started)
    {
        open_with->port.ops.stop(open_with->port.provider);
        open_with->started = 0;
    }
}

reach_result reach_open_with_create(reach_open_with **out_open_with)
{
    if (out_open_with == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }
    reach_open_with *open_with = new (std::nothrow) reach_open_with();
    if (open_with == nullptr)
    {
        return REACH_ERROR;
    }
    reach_scroll_view_config scroll = {};
    scroll.unit = 1.0f;
    scroll.wheel_delta = REACH_OPEN_WITH_WHEEL_DP;
    reach_scroll_view_init(&open_with->scroll, &scroll);
    reach_pressable_init(&open_with->pressable);
    reach_feature_transition_init(&open_with->transition, REACH_FEATURE_TRANSITION_FROM_BELOW);
    reach_feature_transition_enable_rise(&open_with->transition);
    reach_open_with_clear_interaction(open_with);
    *out_open_with = open_with;
    return REACH_OK;
}

void reach_open_with_destroy(reach_open_with *open_with)
{
    delete open_with;
}
