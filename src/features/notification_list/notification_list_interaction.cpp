#include "notification_list_common.h"

#include "reach/core/motion_presets.h"
#include "reach/core/typography.h"
#include "reach/features/common/notification_text.h"

#include <math.h>

static const float REACH_NOTIFICATION_SWIPE_SLOP = 8.0f;
static const float REACH_NOTIFICATION_SWIPE_DISMISS_DISTANCE = 64.0f;

reach_rect_f32 reach_notification_list_row_rect(const reach_notification_list_panel *panel,
                                                const reach_notification_list_row *row,
                                                float scroll)
{
    const reach_rect_f32 viewport = panel->state.viewport;
    float width = viewport.width;
    if (reach_scroll_view_has_scrollbar(&panel->state.scroll))
    {
        width -= (REACH_NOTIFICATION_LIST_TRACK_WIDTH + REACH_NOTIFICATION_LIST_TRACK_GAP) *
                 panel->state.scale;
    }
    return {viewport.x, viewport.y + row->y - scroll, width, row->height};
}

reach_rect_f32 reach_notification_list_close_rect(const reach_notification_list_panel *panel,
                                                  reach_rect_f32 row)
{
    const float scale = panel->state.scale;
    const float size = REACH_NOTIFICATION_LIST_CLOSE_SIZE * scale;
    const float glyph = REACH_NOTIFICATION_LIST_CLOSE_GLYPH_SIZE * scale;
    const float right = row.x + row.width - REACH_NOTIFICATION_LIST_ITEM_PADDING_X * scale;
    const float line_middle = row.y + (REACH_NOTIFICATION_LIST_ITEM_PADDING_Y +
                                       REACH_NOTIFICATION_LIST_TEXT_HEIGHT * 0.5f) *
                                          scale;
    return {right - (size + glyph) * 0.5f, line_middle - size * 0.5f, size, size};
}

int32_t reach_notification_list_close_shown(const reach_notification_list_panel *panel,
                                            const reach_notification_list_row *row)
{
    return !panel->swiping && row->kind == REACH_NOTIFICATION_LIST_ROW_ITEM &&
           (row->key == panel->state.hovered_key ||
            (reach_pressable_tracking(&panel->pressable) &&
             panel->pressable.target == (row->key | REACH_NOTIFICATION_LIST_CLOSE_TARGET_BIT)));
}

uint32_t reach_notification_list_app_clear_label(const reach_notification_list_panel *panel,
                                                 const reach_notification_list_row *row)
{
    if (row->kind != REACH_NOTIFICATION_LIST_ROW_APP ||
        row->app_count < REACH_NOTIFICATION_LIST_APP_CLEAR_MINIMUM)
    {
        return 0;
    }
    if (reach_pressable_tracking(&panel->pressable) && !panel->pressable.activation_blocked &&
        panel->pressable.target == row->key)
    {
        return panel->app_clear_count;
    }
    return row->key == panel->state.hovered_key ? row->app_count : 0;
}

reach_rect_f32 reach_notification_list_app_clear_rect(const reach_notification_list_panel *panel,
                                                      reach_rect_f32 row, uint32_t label_count)
{
    const float scale = panel->state.scale;
    reach_rect_f32 rect = reach_notification_list_close_rect(panel, row);
    rect.y = row.y + (row.height - rect.height) * 0.5f;
    if (label_count > 0)
    {
        const float right = rect.x + rect.width;
        const float digits = label_count >= 100 ? 3.0f : label_count >= 10 ? 2.0f : 1.0f;
        const float glyphs = (float)(sizeof("Clear ") - 1) + digits;
        rect.width =
            (glyphs * REACH_TEXT_SIZE_SMALL * REACH_NOTIFICATION_LIST_APP_CLEAR_GLYPH_ADVANCE +
             REACH_NOTIFICATION_LIST_APP_CLEAR_PADDING_X * 2.0f) *
            scale;
        rect.x = right - rect.width;
    }
    return rect;
}

void reach_notification_list_note_app_clear_shown(reach_notification_list_panel *panel)
{
    uint64_t key = REACH_NOTIFICATION_LIST_NO_KEY;
    uint32_t count = 0;
    for (uint32_t index = 0; index < panel->state.row_count && count == 0; ++index)
    {
        const reach_notification_list_row *row = &panel->data->rows[index];
        if (row->key == panel->state.hovered_key)
        {
            count = reach_notification_list_app_clear_label(panel, row);
            key = count > 0 ? row->key : key;
        }
    }
    if (key != panel->app_clear_shown_key || count != panel->app_clear_shown_count)
    {
        panel->app_clear_shown_key = key;
        panel->app_clear_shown_count = count;
        panel->app_clear_shown_seconds = reach_motion_now_seconds();
    }
}

struct reach_notification_list_hit
{
    uint64_t target;
    const reach_notification_list_row *row;
};

static reach_notification_list_hit
reach_notification_list_hit_test(const reach_notification_list_panel *panel, float x, float y)
{
    reach_notification_list_hit hit = {REACH_PRESSABLE_TARGET_NONE, nullptr};
    if (panel->state.record_count > 0 && reach_rect_contains(panel->state.clear_all, x, y))
    {
        hit.target = REACH_NOTIFICATION_LIST_CLEAR_TARGET;
        return hit;
    }
    if (panel->data == nullptr || !reach_rect_contains(panel->state.viewport, x, y))
    {
        return hit;
    }
    const float scroll =
        reach_scroll_view_value_at(&panel->state.scroll, reach_motion_now_seconds());
    const reach_motion remaining = reach_notification_list_remaining(panel);
    const float left = reach_motion_value(&remaining);
    for (uint32_t index = panel->state.row_count; index-- > 0;)
    {
        const reach_notification_list_row *row = &panel->data->rows[index];
        reach_rect_f32 bounds = reach_notification_list_row_rect(panel, row, scroll);
        bounds.y += panel->data->offsets[index] * left;
        if (row->key == panel->swipe_key)
        {
            bounds.x += reach_motion_value(&panel->swipe_offset);
        }
        const reach_motion opacity =
            reach_notification_list_fade_in(&remaining, panel->data->fades[index]);
        if (!reach_rect_contains(bounds, x, y) || reach_motion_value(&opacity) < 0.5f)
        {
            continue;
        }
        if (row->kind == REACH_NOTIFICATION_LIST_ROW_APP &&
            (row->app_count < REACH_NOTIFICATION_LIST_APP_CLEAR_MINIMUM ||
             !reach_rect_contains(
                 reach_notification_list_app_clear_rect(
                     panel, bounds, reach_notification_list_app_clear_label(panel, row)),
                 x, y)))
        {
            continue;
        }
        hit.row = row;
        hit.target = row->key;
        if (reach_notification_list_close_shown(panel, row) &&
            reach_rect_contains(reach_notification_list_close_rect(panel, bounds), x, y))
        {
            hit.target |= REACH_NOTIFICATION_LIST_CLOSE_TARGET_BIT;
        }
        break;
    }
    return hit;
}

static int32_t reach_notification_list_owns_target(const reach_notification_list_row *row,
                                                   uint64_t target)
{
    return row->key == target || (row->kind == REACH_NOTIFICATION_LIST_ROW_ITEM &&
                                  (row->key | REACH_NOTIFICATION_LIST_CLOSE_TARGET_BIT) == target);
}

int32_t reach_notification_list_refresh_hover(reach_notification_list_panel *panel)
{
    uint64_t key = REACH_NOTIFICATION_LIST_NO_KEY;
    int32_t clear_hovered = 0;
    if (panel->pointer_inside)
    {
        const reach_notification_list_hit hit =
            reach_notification_list_hit_test(panel, panel->pointer_x, panel->pointer_y);
        if (hit.row != nullptr &&
            (!reach_pressable_tracking(&panel->pressable) ||
             reach_notification_list_owns_target(hit.row, panel->pressable.target)))
        {
            key = hit.row->key;
        }
        clear_hovered = hit.target == REACH_NOTIFICATION_LIST_CLEAR_TARGET &&
                        (!reach_pressable_tracking(&panel->pressable) ||
                         panel->pressable.target == REACH_NOTIFICATION_LIST_CLEAR_TARGET);
    }
    if (key == panel->state.hovered_key && clear_hovered == panel->clear_hovered)
    {
        return 0;
    }
    panel->state.hovered_key = key;
    panel->clear_hovered = clear_hovered;
    return 1;
}

void reach_notification_list_drop_item_press(reach_notification_list_panel *panel)
{
    const uint64_t target = panel->pressable.target;
    if (reach_pressable_tracking(&panel->pressable) &&
        ((target & REACH_NOTIFICATION_LIST_APP_ROW_BIT) != 0 ||
         (target & ~REACH_NOTIFICATION_LIST_CLOSE_TARGET_BIT) <= UINT32_MAX))
    {
        reach_pressable_disarm(&panel->pressable, nullptr, nullptr);
    }
}

static void reach_notification_list_apply_press(const reach_pressable_result *result,
                                                reach_capsule_pointer_result *out)
{
    out->redraw |= result->redraw;
    if (result->capture != 0)
    {
        out->capture = result->capture;
    }
    out->sync_pointer_subscriptions |= result->sync_pointer_subscriptions;
}

static int32_t reach_notification_list_within(double since, double seconds)
{
    return since > 0.0 && reach_motion_now_seconds() - since < seconds;
}

static int32_t reach_notification_list_activate_clear(reach_notification_list_panel *panel)
{
    if (panel->data == nullptr || panel->data->list.count == 0)
    {
        return 0;
    }
    reach_notification_service_clear(panel->notifications);
    return 1;
}

static int32_t reach_notification_list_capture_app(reach_notification_list_panel *panel,
                                                   const reach_notification_list_row *row)
{
    if (row->key != panel->state.hovered_key || row->key != panel->app_clear_shown_key ||
        reach_notification_list_within(panel->app_clear_shown_seconds,
                                       REACH_NOTIFICATION_LIST_APP_CLEAR_SEEN_SECONDS))
    {
        return 0;
    }
    panel->app_clear_count =
        reach_notification_list_collect_app(panel, row->record_index, panel->app_clear_ids);
    return panel->app_clear_count == panel->app_clear_shown_count;
}

static void reach_notification_list_ignore_app_press(reach_notification_list_panel *panel)
{
    panel->app_clear_press_ignored = 1;
    panel->app_clear_ignored_seconds = reach_motion_now_seconds();
}

static void reach_notification_list_release_ignored(reach_notification_list_panel *panel)
{
    const int32_t dropped = reach_pressable_tracking(&panel->pressable) &&
                            panel->pressable.activation_blocked &&
                            (panel->pressable.target & REACH_NOTIFICATION_LIST_APP_ROW_BIT) != 0;
    if (panel->app_clear_press_ignored || dropped)
    {
        panel->app_clear_press_ignored = 0;
        panel->app_clear_ignored_seconds = reach_motion_now_seconds();
    }
}

static void reach_notification_list_activate(reach_notification_list_panel *panel,
                                             const reach_notification_list_hit *hit,
                                             reach_capsule_pointer_result *out)
{
    out->redraw = 1;
    if (hit->target == REACH_NOTIFICATION_LIST_CLEAR_TARGET)
    {
        if (reach_notification_list_activate_clear(panel))
        {
            out->relayout |= reach_notification_list_refresh(panel);
        }
        return;
    }
    if (hit->row->kind == REACH_NOTIFICATION_LIST_ROW_MORE)
    {
        out->relayout |= reach_notification_list_panel_expand(panel, hit->row->app_key);
        return;
    }
    if (hit->row->kind == REACH_NOTIFICATION_LIST_ROW_APP)
    {
        reach_notification_service_remove(panel->notifications, panel->app_clear_ids,
                                          panel->app_clear_count);
        panel->app_clear_count = 0;
        out->relayout |= reach_notification_list_refresh(panel);
        return;
    }
    const reach_notification_record *record = &panel->data->list.records[hit->row->record_index];
    const uint32_t id = record->id;
    if ((hit->target & REACH_NOTIFICATION_LIST_CLOSE_TARGET_BIT) == 0)
    {
        const uintptr_t window =
            reach_notification_find_window(panel->notifications, panel->windows, record->aumid);
        if (window == 0)
        {
            return;
        }
        out->action.kind = REACH_FEATURE_ACTION_FOCUS_WINDOW;
        out->action.window = window;
    }
    reach_notification_service_remove(panel->notifications, &id, 1);
    out->relayout |= reach_notification_list_refresh(panel);
}

static void reach_notification_list_update_swipe(reach_notification_list_panel *panel, float x,
                                                 float y, reach_capsule_pointer_result *out)
{
    if (!reach_pressable_tracking(&panel->pressable) || panel->pressable.target > UINT32_MAX ||
        (!panel->swiping && panel->pressable.activation_blocked))
    {
        return;
    }
    const float dx = x - panel->press_x;
    if (!panel->swiping)
    {
        if (dx < REACH_NOTIFICATION_SWIPE_SLOP * panel->state.scale ||
            dx <= fabsf(y - panel->press_y))
        {
            return;
        }
        panel->swipe_key = panel->pressable.target;
        panel->swiping = 1;
        reach_pressable_disarm(&panel->pressable, nullptr, nullptr);
    }
    reach_motion_set(&panel->swipe_offset, fminf(fmaxf(dx, 0.0f), panel->state.viewport.width));
    out->redraw = 1;
}

static void reach_notification_list_finish_swipe(reach_notification_list_panel *panel,
                                                 int32_t released, double now,
                                                 reach_capsule_pointer_result *out)
{
    if (!panel->swiping)
    {
        return;
    }
    panel->swiping = 0;
    if (released &&
        panel->swipe_offset.to >= REACH_NOTIFICATION_SWIPE_DISMISS_DISTANCE * panel->state.scale)
    {
        for (uint32_t index = 0; index < panel->state.row_count; ++index)
        {
            const reach_notification_list_row *row = &panel->data->rows[index];
            if (row->key == panel->swipe_key)
            {
                const uint32_t id = panel->data->list.records[row->record_index].id;
                reach_notification_service_remove(panel->notifications, &id, 1);
                out->relayout |= reach_notification_list_refresh(panel);
                break;
            }
        }
    }
    reach_motion_animate_spec_to_at(&panel->swipe_offset, 0.0f,
                                    reach_motion_preset_spec(REACH_MOTION_PRESET_SMOOTH), now);
    out->redraw = 1;
}

static void reach_notification_list_scrolled(reach_notification_list_panel *panel,
                                             reach_capsule_pointer_result *out)
{
    reach_notification_list_refresh_deadlines(panel);
    (void)reach_notification_list_refresh_hover(panel);
    out->redraw = 1;
    out->relayout = 1;
}

void reach_notification_list_capsule_handle_pointer(void *capsule, const reach_pointer_event *event,
                                                    reach_capsule_pointer_result *out)
{
    if (out == nullptr)
    {
        return;
    }
    *out = {};
    reach_notification_list_panel *panel = static_cast<reach_notification_list_panel *>(capsule);
    if (panel == nullptr || event == nullptr || !panel->state.open ||
        event->coordinate_space != REACH_POINTER_COORDINATE_SURFACE_LOCAL)
    {
        return;
    }
    if (event->kind == REACH_POINTER_EVENT_DOWN && event->button == REACH_POINTER_BUTTON_PRIMARY &&
        event->owner_trigger)
    {
        out->handled = 1;
        out->continue_source_sequence = 1;
        return;
    }
    if (event->kind == REACH_POINTER_EVENT_DOWN &&
        event->surface_relation == REACH_POINTER_SURFACE_OUTSIDE)
    {
        out->handled = 1;
        out->action.kind = REACH_FEATURE_ACTION_CLOSE_SELF;
        out->cancel_source_sequence = 1;
        return;
    }

    reach_scroll_view *scroll = &panel->state.scroll;
    const float x = (float)event->x;
    const float y = (float)event->y;
    const double now = reach_motion_now_seconds();
    switch (event->kind)
    {
    case REACH_POINTER_EVENT_WHEEL:
        if (event->surface_relation == REACH_POINTER_SURFACE_INSIDE &&
            reach_scroll_view_wheel(scroll, x, y, event->wheel_delta, now) != 0)
        {
            reach_pressable_result press = {};
            if (reach_pressable_tracking(&panel->pressable))
            {
                reach_notification_list_finish_swipe(panel, 0, now, out);
                reach_pressable_disarm(&panel->pressable, nullptr, &press);
            }
            panel->pointer_inside = 1;
            panel->pointer_x = x;
            panel->pointer_y = y;
            out->handled = 1;
            reach_notification_list_scrolled(panel, out);
        }
        break;
    case REACH_POINTER_EVENT_DOWN:
    {
        out->handled = 1;
        if (event->button != REACH_POINTER_BUTTON_PRIMARY)
        {
            break;
        }
        out->action.kind = REACH_FEATURE_ACTION_TAKE_KEYBOARD_FOCUS;
        reach_notification_list_finish_swipe(panel, 0, now, out);
        panel->press_x = x;
        panel->press_y = y;
        const int32_t had_press = reach_pressable_tracking(&panel->pressable);
        reach_pressable_reset(&panel->pressable, nullptr);
        if (had_press)
        {
            out->redraw = 1;
        }
        panel->app_clear_press_ignored = 0;
        if (reach_scroll_view_pointer_down(scroll, x, y, now) != 0)
        {
            out->capture = 1;
            out->sync_pointer_subscriptions = 1;
            reach_notification_list_scrolled(panel, out);
            break;
        }
        const reach_notification_list_hit hit = reach_notification_list_hit_test(panel, x, y);
        const int32_t rows_moved =
            reach_notification_list_moving(panel) ||
            reach_notification_list_within(panel->rows_moved_seconds,
                                           REACH_NOTIFICATION_LIST_MOVED_GUARD_SECONDS);
        const int32_t app_blocked =
            rows_moved ||
            reach_notification_list_within(panel->app_clear_ignored_seconds,
                                           REACH_NOTIFICATION_LIST_CONFIRM_GUARD_SECONDS);
        if (app_blocked && hit.target == REACH_PRESSABLE_TARGET_NONE)
        {
            reach_notification_list_ignore_app_press(panel);
            break;
        }
        if (rows_moved && hit.row != nullptr && hit.row->kind == REACH_NOTIFICATION_LIST_ROW_ITEM)
        {
            reach_notification_list_ignore_app_press(panel);
            break;
        }
        if (hit.row != nullptr && hit.row->kind == REACH_NOTIFICATION_LIST_ROW_APP &&
            (app_blocked || !reach_notification_list_capture_app(panel, hit.row)))
        {
            reach_notification_list_ignore_app_press(panel);
            reach_pressable_result press = {};
            reach_pressable_press(&panel->pressable, event->button, hit.target,
                                  REACH_PRESSABLE_FEEDBACK_NONE, nullptr, &press);
            reach_pressable_disarm(&panel->pressable, nullptr, nullptr);
            reach_notification_list_apply_press(&press, out);
            panel->pointer_inside = 1;
            panel->pointer_x = x;
            panel->pointer_y = y;
            out->redraw |= reach_notification_list_refresh_hover(panel);
            break;
        }
        reach_pressable_result press = {};
        reach_pressable_press(&panel->pressable, event->button, hit.target,
                              REACH_PRESSABLE_FEEDBACK_NONE, nullptr, &press);
        reach_notification_list_apply_press(&press, out);
        if (hit.target != REACH_PRESSABLE_TARGET_NONE)
        {
            out->redraw = 1;
        }
        break;
    }
    case REACH_POINTER_EVENT_UP:
    {
        if (event->button == REACH_POINTER_BUTTON_PRIMARY)
        {
            reach_notification_list_release_ignored(panel);
            reach_notification_list_update_swipe(panel, x, y, out);
            reach_notification_list_finish_swipe(panel, 1, now, out);
        }
        if (reach_scroll_view_pointer_up(scroll) != 0)
        {
            out->handled = 1;
            out->capture = -1;
            out->sync_pointer_subscriptions = 1;
            break;
        }
        if (!reach_pressable_tracking(&panel->pressable))
        {
            break;
        }
        out->handled = 1;
        const reach_notification_list_hit hit = reach_notification_list_hit_test(panel, x, y);
        reach_pressable_result press = {};
        reach_pressable_release(&panel->pressable, event->button, hit.target, nullptr, &press);
        reach_notification_list_apply_press(&press, out);
        if (press.activated)
        {
            reach_notification_list_activate(panel, &hit, out);
        }
        (void)reach_notification_list_refresh_hover(panel);
        out->redraw = 1;
        break;
    }
    case REACH_POINTER_EVENT_CANCEL:
    {
        reach_notification_list_finish_swipe(panel, 0, now, out);
        if (reach_scroll_view_pointer_up(scroll) != 0)
        {
            out->handled = 1;
            out->capture = -1;
            out->sync_pointer_subscriptions = 1;
        }
        const int32_t had_press = reach_pressable_tracking(&panel->pressable);
        out->handled |= had_press;
        reach_pressable_result press = {};
        reach_pressable_cancel(&panel->pressable, nullptr, &press);
        reach_notification_list_apply_press(&press, out);
        if (had_press)
        {
            out->redraw = 1;
        }
        if (panel->clear_hovered)
        {
            panel->clear_hovered = 0;
            out->redraw = 1;
        }
        break;
    }
    case REACH_POINTER_EVENT_MOVE:
    {
        if (reach_scroll_view_dragging(scroll))
        {
            out->handled = 1;
            if ((reach_scroll_view_pointer_move(scroll, y, now) & REACH_SCROLL_VIEW_CHANGED) != 0)
            {
                reach_notification_list_scrolled(panel, out);
            }
            break;
        }
        reach_notification_list_update_swipe(panel, x, y, out);
        panel->pointer_inside = event->surface_relation != REACH_POINTER_SURFACE_OUTSIDE;
        panel->pointer_x = x;
        panel->pointer_y = y;
        const reach_notification_list_hit hit = reach_notification_list_hit_test(panel, x, y);
        if (reach_pressable_tracking(&panel->pressable))
        {
            out->handled = 1;
            reach_pressable_result press = {};
            reach_pressable_update(&panel->pressable, hit.target, &press);
            out->redraw |= press.redraw;
        }
        out->redraw |= reach_notification_list_refresh_hover(panel);
        break;
    }
    case REACH_POINTER_EVENT_LEAVE:
    {
        reach_pressable_result press = {};
        reach_pressable_update(&panel->pressable, REACH_PRESSABLE_TARGET_NONE, &press);
        out->redraw |= press.redraw;
        panel->pointer_inside = 0;
        out->redraw |= reach_notification_list_refresh_hover(panel);
        break;
    }
    default:
        break;
    }
}

void reach_notification_list_capsule_handle_event(void *capsule, const reach_ui_event *event,
                                                  reach_capsule_event_result *out)
{
    const reach_notification_list_panel *panel =
        static_cast<const reach_notification_list_panel *>(capsule);
    if (panel == nullptr || event == nullptr || out == nullptr || !panel->state.open ||
        event->type != REACH_UI_EVENT_ESCAPE)
    {
        return;
    }
    out->handled = 1;
    out->action.kind = REACH_FEATURE_ACTION_CLOSE_SELF;
}
