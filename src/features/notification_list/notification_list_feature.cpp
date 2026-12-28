#include "notification_list_common.h"

#include "reach/core/metrics.h"
#include "reach/features/common/notification_text.h"
#include "reach/features/common/popup.h"

#include <algorithm>
#include <initializer_list>
#include <math.h>
#include <new>

static void reach_notification_list_release_data(reach_notification_list_panel *panel)
{
    delete panel->data;
    panel->data = nullptr;
    panel->state.rows = nullptr;
    panel->state.row_count = 0;
    panel->state.record_count = 0;
    panel->state.content_height = 0.0f;
    panel->expanded_count = 0;
}

static void reach_notification_list_reset_input(reach_notification_list_panel *panel)
{
    reach_pressable_reset(&panel->pressable, nullptr);
    panel->clear_count = 0;
    panel->clear_released_seconds = 0.0;
    panel->clear_press_ignored = 0;
    panel->clear_hovered = 0;
    panel->app_clear_count = 0;
    panel->app_clear_shown_key = REACH_NOTIFICATION_LIST_NO_KEY;
    panel->app_clear_shown_count = 0;
    panel->app_clear_shown_seconds = 0.0;
    panel->app_clear_ignored_seconds = 0.0;
    panel->app_clear_press_ignored = 0;
}

static void reach_notification_list_check_confirm(reach_notification_list_panel *panel)
{
    if (panel->clear_count == 0)
    {
        return;
    }
    const reach_notification_list &list = panel->data->list;
    int32_t same = list.count == panel->clear_count;
    for (uint32_t index = 0; same && index < list.count; ++index)
    {
        const uint32_t *end = panel->clear_ids + panel->clear_count;
        same = std::find(static_cast<const uint32_t *>(panel->clear_ids), end,
                         list.records[index].id) != end;
    }
    if (!same)
    {
        panel->clear_count = 0;
    }
}

static int32_t reach_notification_list_copy(reach_notification_list_panel *panel)
{
    if (!reach_notification_service_copy_list(panel->notifications, &panel->data->list,
                                              &panel->generation))
    {
        return 0;
    }
    for (uint32_t index = 0; index < panel->data->list.count; ++index)
    {
        reach_notification_clean_record(&panel->data->list.records[index]);
    }
    return 1;
}

static uint64_t reach_notification_list_row_order(const reach_notification_list_panel *panel)
{
    uint64_t hash = UINT64_C(1469598103934665603) ^ panel->state.row_count;
    for (uint32_t index = 0; index < panel->state.row_count; ++index)
    {
        hash = (hash ^ panel->data->rows[index].key) * UINT64_C(1099511628211);
    }
    return hash;
}

int32_t reach_notification_list_refresh(reach_notification_list_panel *panel)
{
    const reach_notification_list_anchor anchor = reach_notification_list_capture_anchor(panel);
    reach_notification_list_capture_shown(panel);
    if (!reach_notification_list_copy(panel))
    {
        return 0;
    }
    reach_notification_list_check_confirm(panel);
    const int32_t guarded =
        panel->state.status != REACH_NOTIFICATION_LIST_UNREAD || panel->state.row_count > 0;
    const uint64_t order = reach_notification_list_row_order(panel);
    reach_notification_list_capture_rows(panel);
    reach_notification_list_rebuild(panel);
    const int32_t moved = guarded && order != reach_notification_list_row_order(panel);
    if (moved)
    {
        panel->rows_moved_seconds = reach_motion_now_seconds();
        reach_notification_list_drop_item_press(panel);
    }
    reach_notification_list_layout_rows(panel);
    reach_notification_list_apply_extents(panel);
    reach_notification_list_restore_anchor(panel, &anchor);
    if (moved)
    {
        reach_notification_list_start_move(panel, 1);
    }
    reach_notification_list_refresh_deadlines(panel);
    (void)reach_notification_list_refresh_hover(panel);
    return 1;
}

void reach_notification_list_refresh_deadlines(reach_notification_list_panel *panel)
{
    panel->age_deadline = 0.0;
    panel->scroll_deadline = 0.0;
    if (!panel->state.open || panel->data == nullptr)
    {
        return;
    }
    if (reach_scroll_view_active(&panel->state.scroll))
    {
        panel->scroll_deadline = reach_scroll_view_deadline(&panel->state.scroll);
    }
    const double now = reach_motion_now_seconds();
    const float top = reach_scroll_view_position(&panel->state.scroll);
    const float bottom = top + panel->state.viewport.height;
    for (uint32_t index = 0; index < panel->state.row_count; ++index)
    {
        const reach_notification_list_row *row = &panel->data->rows[index];
        if (row->kind != REACH_NOTIFICATION_LIST_ROW_ITEM || row->y + row->height <= top ||
            row->y >= bottom)
        {
            continue;
        }
        const double change = reach_notification_next_age_change(
            panel->data->list.records[row->record_index].created_unix_ms, now);
        if (change > 0.0 && (panel->age_deadline <= 0.0 || change < panel->age_deadline))
        {
            panel->age_deadline = change;
        }
    }
}

const reach_notification_list_state *
reach_notification_list_panel_state_ptr(const reach_notification_list_panel *panel)
{
    return panel != nullptr ? &panel->state : nullptr;
}

int32_t reach_notification_list_panel_is_open(const reach_notification_list_panel *panel)
{
    return panel != nullptr && panel->state.open;
}

int32_t reach_notification_list_panel_set_open(reach_notification_list_panel *panel, int32_t open)
{
    if (panel == nullptr || panel->state.open == (open != 0))
    {
        return 0;
    }
    if (open)
    {
        if (panel->data == nullptr)
        {
            panel->data = new (std::nothrow) reach_notification_list_data();
            if (panel->data == nullptr)
            {
                return 0;
            }
        }
        reach_notification_list_settle_move(panel);
        panel->state.open = 1;
        panel->state.rows = panel->data->rows;
        panel->state.row_count = 0;
        panel->state.record_count = 0;
        panel->state.content_height = 0.0f;
        panel->state.status = panel->notifications != nullptr ? REACH_NOTIFICATION_LIST_UNREAD
                                                              : REACH_NOTIFICATION_LIST_UNAVAILABLE;
        panel->state.hovered_key = REACH_NOTIFICATION_LIST_NO_KEY;
        panel->expanded_count = 0;
        panel->pointer_inside = 0;
        panel->generation = 0;
        panel->rows_moved_seconds = 0.0;
        reach_notification_list_reset_input(panel);
        reach_scroll_view_config scroll = {};
        scroll.unit = 1.0f;
        reach_scroll_view_init(&panel->state.scroll, &scroll);
        reach_notification_service_set_list_open(panel->notifications, 1);
        (void)reach_notification_list_refresh(panel);
    }
    else
    {
        panel->state.open = 0;
        panel->state.hovered_key = REACH_NOTIFICATION_LIST_NO_KEY;
        panel->pointer_inside = 0;
        panel->age_deadline = 0.0;
        panel->scroll_deadline = 0.0;
        reach_notification_list_reset_input(panel);
        (void)reach_scroll_view_pointer_up(&panel->state.scroll);
        reach_notification_service_set_list_open(panel->notifications, 0);
    }
    (void)reach_feature_transition_set_open(&panel->transition, open != 0);
    return 1;
}

void reach_notification_list_panel_force_close(reach_notification_list_panel *panel)
{
    if (panel == nullptr)
    {
        return;
    }
    (void)reach_notification_list_panel_set_open(panel, 0);
    reach_feature_transition_reset(&panel->transition);
    reach_notification_list_release_data(panel);
}

void reach_notification_list_panel_attach_services(reach_notification_list_panel *panel,
                                                   reach_notification_service *notifications,
                                                   reach_icon_service *icons,
                                                   reach_window_tracking *windows)
{
    if (panel == nullptr)
    {
        return;
    }
    if (panel->notifications != notifications)
    {
        reach_notification_list_panel_force_close(panel);
    }
    panel->notifications = notifications;
    panel->icons = icons;
    panel->windows = windows;
}

void reach_notification_list_panel_touch_icons(reach_notification_list_panel *panel,
                                               int32_t icon_size_px)
{
    if (panel == nullptr || panel->icons == nullptr || panel->data == nullptr)
    {
        return;
    }
    const float top = reach_scroll_view_position(&panel->state.scroll);
    const float bottom = top + panel->state.viewport.height;
    for (uint32_t index = 0; index < panel->state.row_count; ++index)
    {
        const reach_notification_list_row *row = &panel->data->rows[index];
        if (row->kind != REACH_NOTIFICATION_LIST_ROW_APP || row->y + row->height <= top ||
            row->y >= bottom)
        {
            continue;
        }
        reach_notification_touch_icon(
            panel->icons, panel->data->list.records[row->record_index].aumid, icon_size_px);
    }
}

void reach_notification_list_panel_prefetch_icons(reach_notification_list_panel *panel,
                                                  int32_t icon_size_px)
{
    if (panel == nullptr || panel->icons == nullptr || panel->data == nullptr)
    {
        return;
    }
    uint32_t drawn[REACH_NOTIFICATION_LIST_WINDOW_CAPACITY] = {};
    const size_t count = reach_notification_list_drawn_rows(panel, drawn);
    for (size_t index = 0; index < count; ++index)
    {
        const reach_notification_list_row *row = &panel->data->rows[drawn[index]];
        if (row->kind == REACH_NOTIFICATION_LIST_ROW_APP)
        {
            reach_notification_prefetch_icon(
                panel->icons, panel->data->list.records[row->record_index].aumid, icon_size_px);
        }
    }
}

int32_t reach_notification_list_panel_arrange(reach_notification_list_panel *panel,
                                              const reach_notification_list_arrange_context *ctx)
{
    if (panel == nullptr || ctx == nullptr || !panel->state.open)
    {
        return 0;
    }
    reach_notification_list_state *state = &panel->state;
    const float scale = ctx->dpi_scale > 0.0f ? ctx->dpi_scale : 1.0f;
    const float border = reach_border_thickness(scale);
    const float margin = REACH_NOTIFICATION_LIST_SCREEN_MARGIN * scale;
    const float padding = roundf(REACH_NOTIFICATION_LIST_PADDING * scale);
    const float header_height = roundf(REACH_NOTIFICATION_LIST_HEADER_HEIGHT * scale);
    const float header_gap = roundf(REACH_NOTIFICATION_LIST_HEADER_GAP * scale);
    const float notch = reach_popup_notch_height_scaled(scale);
    const float chrome = border * 2.0f + notch + padding * 2.0f + header_height + header_gap;

    const reach_notification_list_anchor anchor = reach_notification_list_capture_anchor(panel);
    const int32_t scale_changed = state->scale != scale;
    if (scale_changed)
    {
        reach_notification_list_settle_move(panel);
    }
    state->scale = scale;
    state->drop_direction = ctx->drop_direction;
    reach_notification_list_layout_rows(panel);

    reach_popup_anchor popup = {};
    popup.button = ctx->anchor_button;
    popup.monitor = ctx->monitor;
    popup.bar_edge_y = ctx->bar_edge_y;
    popup.direction = ctx->drop_direction;
    popup.bar_offset = reach_popup_bar_gap_scaled(scale);
    popup.has_bar_offset = 1;
    popup.overflow_scrolls = 1;

    const float limit = fminf(REACH_NOTIFICATION_LIST_MAX_HEIGHT * scale,
                              reach_popup_anchored_height_limit(&popup, margin));
    const float viewport_limit = fmaxf(0.0f, floorf(limit - chrome));
    if (scale_changed || viewport_limit != panel->viewport_limit)
    {
        reach_notification_list_drop_item_press(panel);
    }
    panel->viewport_limit = viewport_limit;

    reach_scroll_view_config scroll = state->scroll.config;
    scroll.wheel_delta = REACH_NOTIFICATION_LIST_WHEEL_STEP * scale;
    scroll.minimum_thumb = REACH_NOTIFICATION_LIST_MINIMUM_THUMB * scale;
    scroll.max_travel = panel->viewport_limit;
    reach_scroll_view_configure(&state->scroll, &scroll);
    reach_notification_list_apply_extents(panel);

    const float width = fminf(roundf(REACH_NOTIFICATION_LIST_WIDTH * scale),
                              fmaxf(0.0f, ctx->monitor.width - margin * 2.0f));
    const reach_popup_placement placement =
        reach_popup_place(&popup, width, chrome + state->viewport.height, margin);
    panel->envelope = placement.bounds;
    if (panel->data->shrink > 0.0f)
    {
        const float tallest =
            fminf(panel->resting_height + panel->data->shrink, panel->viewport_limit);
        panel->envelope = reach_popup_place(&popup, width, chrome + tallest, margin).bounds;
    }
    const reach_rect_f32 previous = state->bounds;
    state->bounds = placement.bounds;
    state->notch_anchor_x = placement.notch_anchor_x;
    if (previous.x != state->bounds.x || previous.y != state->bounds.y)
    {
        panel->pointer_inside = 0;
        (void)reach_notification_list_refresh_hover(panel);
    }

    const float left = border + padding;
    const float content_width = fmaxf(0.0f, state->bounds.width - left * 2.0f);
    const float top =
        border + (ctx->drop_direction == REACH_POPUP_DROP_DOWN ? notch : 0.0f) + padding;
    const float clear_width =
        state->record_count > 0
            ? fminf(roundf(REACH_NOTIFICATION_LIST_CLEAR_WIDTH * scale), content_width)
            : 0.0f;
    state->title = {left, top, fmaxf(0.0f, content_width - clear_width), header_height};
    state->clear_all = {left + content_width - clear_width, top, clear_width, header_height};
    state->viewport.x = left;
    state->viewport.y = top + header_height + header_gap;
    state->viewport.width = content_width;

    const float track_width = REACH_NOTIFICATION_LIST_TRACK_WIDTH * scale;
    reach_rect_f32 track = {};
    if (state->content_height > state->viewport.height && state->viewport.height > 0.0f)
    {
        track = {state->viewport.x + state->viewport.width - track_width, state->viewport.y,
                 track_width, state->viewport.height};
    }
    reach_scroll_view_set_frame(&state->scroll, state->viewport, track);
    (void)reach_scroll_view_sync(&state->scroll, REACH_SCROLL_VIEW_WHEEL,
                                 reach_motion_now_seconds());
    reach_notification_list_restore_anchor(panel, &anchor);

    reach_feature_transition_configure(&panel->transition, ctx->dpi_scale, ctx->drop_direction);
    reach_feature_transition_set_trigger(&panel->transition, state->bounds, state->notch_anchor_x);
    reach_notification_list_refresh_deadlines(panel);
    reach_notification_list_note_app_clear_shown(panel);
    return !reach_rect_equal(previous, state->bounds);
}

static void reach_notification_list_capsule_reset(void *capsule)
{
    reach_notification_list_panel_force_close(
        static_cast<reach_notification_list_panel *>(capsule));
}

static void reach_notification_list_capsule_tick(void *capsule, double delta_seconds,
                                                 reach_feature_tick_result *out)
{
    reach_notification_list_panel *panel = static_cast<reach_notification_list_panel *>(capsule);
    if (panel == nullptr || out == nullptr)
    {
        return;
    }
    if (reach_feature_transition_tick(&panel->transition, delta_seconds))
    {
        out->redraw = 1;
    }
    if (reach_feature_transition_needs_update(&panel->transition))
    {
        out->request_update = 1;
    }
    if (!panel->state.open)
    {
        if (panel->data != nullptr && !reach_feature_transition_visible(&panel->transition))
        {
            reach_notification_list_release_data(panel);
        }
        return;
    }
    const int32_t refreshed = reach_notification_list_refresh(panel);
    if (reach_notification_list_advance_move(panel, reach_motion_now_seconds()) || refreshed)
    {
        out->redraw = 1;
        out->relayout = 1;
    }
    const int32_t scroll_due =
        panel->scroll_deadline > 0.0 && reach_motion_wait_ms(panel->scroll_deadline) == 0;
    const int32_t age_due =
        panel->age_deadline > 0.0 && reach_motion_now_seconds() >= panel->age_deadline;
    if (scroll_due)
    {
        reach_scroll_view_settle(&panel->state.scroll);
        (void)reach_notification_list_refresh_hover(panel);
    }
    if (scroll_due || age_due)
    {
        reach_notification_list_refresh_deadlines(panel);
        out->redraw = 1;
    }
}

static int32_t reach_notification_list_capsule_is_open(const void *capsule)
{
    return reach_notification_list_panel_is_open(
        static_cast<const reach_notification_list_panel *>(capsule));
}

static void reach_notification_list_capsule_on_game_mode(void *capsule, int32_t enabled)
{
    (void)enabled;
    reach_notification_list_panel *panel = static_cast<reach_notification_list_panel *>(capsule);
    if (panel != nullptr && !panel->state.open)
    {
        reach_notification_list_panel_force_close(panel);
    }
}

static int32_t reach_notification_list_capsule_needs_frame(const void *capsule)
{
    const reach_notification_list_panel *panel =
        static_cast<const reach_notification_list_panel *>(capsule);
    return panel != nullptr && (reach_feature_transition_needs_update(&panel->transition) ||
                                (panel->state.open && panel->data->shrink > 0.0f &&
                                 panel->data->move == REACH_NOTIFICATION_LIST_MOVE_CLOSING));
}

static int32_t reach_notification_list_capsule_wants_pointer_move(const void *capsule)
{
    return reach_notification_list_capsule_is_open(capsule);
}

static int32_t reach_notification_list_capsule_pointer_busy(const void *capsule)
{
    const reach_notification_list_panel *panel =
        static_cast<const reach_notification_list_panel *>(capsule);
    return panel != nullptr && (reach_scroll_view_dragging(&panel->state.scroll) ||
                                reach_pressable_tracking(&panel->pressable));
}

static void reach_notification_list_capsule_surface_geometry(const void *capsule,
                                                             reach_feature_surface_geometry *out)
{
    if (capsule == nullptr || out == nullptr)
    {
        return;
    }
    const reach_notification_list_panel *panel =
        static_cast<const reach_notification_list_panel *>(capsule);
    *out = {};
    out->visible_bounds = panel->state.bounds;
    out->envelope_bounds = panel->envelope;
    out->notch_anchor_x = panel->state.notch_anchor_x;
    out->notch_side = reach_popup_notch_side(panel->state.drop_direction);
    reach_feature_transition_presentation(&panel->transition, out);
    for (const double deadline : {panel->age_deadline, panel->scroll_deadline,
                                  reach_notification_list_move_deadline(panel)})
    {
        if (deadline > 0.0 && (out->deadline_seconds <= 0.0 || deadline < out->deadline_seconds))
        {
            out->deadline_seconds = deadline;
        }
    }
}

static int32_t reach_notification_list_capsule_presentation_visible(const void *capsule)
{
    const reach_notification_list_panel *panel =
        static_cast<const reach_notification_list_panel *>(capsule);
    return panel != nullptr && reach_feature_transition_visible(&panel->transition);
}

const reach_feature_capsule_ops *reach_notification_list_panel_capsule_ops(void)
{
    static const reach_feature_capsule_ops ops = []
    {
        reach_feature_capsule_ops value = {};
        value.reset = reach_notification_list_capsule_reset;
        value.tick = reach_notification_list_capsule_tick;
        value.is_open = reach_notification_list_capsule_is_open;
        value.on_game_mode = reach_notification_list_capsule_on_game_mode;
        value.needs_frame = reach_notification_list_capsule_needs_frame;
        value.wants_pointer_move = reach_notification_list_capsule_wants_pointer_move;
        value.handle_pointer = reach_notification_list_capsule_handle_pointer;
        value.pointer_sequence_active = reach_notification_list_capsule_pointer_busy;
        value.surface_geometry = reach_notification_list_capsule_surface_geometry;
        value.pointer_capture_active = reach_notification_list_capsule_pointer_busy;
        value.handle_event = reach_notification_list_capsule_handle_event;
        value.presentation_visible = reach_notification_list_capsule_presentation_visible;
        return value;
    }();
    return &ops;
}

reach_result reach_notification_list_panel_create(reach_notification_list_panel **out_panel)
{
    if (out_panel == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }
    *out_panel = new (std::nothrow) reach_notification_list_panel();
    if (*out_panel == nullptr)
    {
        return REACH_ERROR;
    }
    reach_pressable_init(&(*out_panel)->pressable);
    reach_feature_transition_init(&(*out_panel)->transition, REACH_FEATURE_TRANSITION_FROM_ABOVE);
    (*out_panel)->state.hovered_key = REACH_NOTIFICATION_LIST_NO_KEY;
    (*out_panel)->app_clear_shown_key = REACH_NOTIFICATION_LIST_NO_KEY;
    return REACH_OK;
}

void reach_notification_list_panel_destroy(reach_notification_list_panel *panel)
{
    if (panel != nullptr)
    {
        delete panel->data;
        delete panel;
    }
}
