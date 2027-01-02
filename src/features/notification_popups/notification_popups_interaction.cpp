#include "notification_popups_common.h"

#include "reach/core/motion_presets.h"
#include "reach/features/common/notification_text.h"

#include <math.h>

static const float REACH_NOTIFICATION_SWIPE_SLOP = 8.0f;
static const float REACH_NOTIFICATION_SWIPE_DISMISS_DISTANCE = 64.0f;

typedef struct reach_notification_hit
{
    uint32_t index;
    uint64_t target;
} reach_notification_hit;

static reach_rect_f32
reach_notification_popups_presented_rect(const reach_notification_popups *popups,
                                         const reach_notification_card *card, reach_rect_f32 rect,
                                         double now)
{
    const reach_motion x = reach_notification_card_x(card, popups->state.scale);
    rect.x += reach_motion_value_at(&x, now);
    rect.y += reach_motion_value_at(&card->y, now);
    return rect;
}

int32_t reach_notification_popups_close_active(const reach_notification_popups *popups,
                                               const reach_notification_card *card)
{
    return (!popups->swiping && card->hovered) ||
           (reach_pressable_tracking(&popups->pressable) &&
            popups->pressable.target ==
                reach_notification_card_target(card, REACH_NOTIFICATION_TARGET_CLOSE));
}

static reach_notification_hit
reach_notification_popups_hit_test(const reach_notification_popups *popups, int32_t screen_x,
                                   int32_t screen_y, double now)
{
    const float x = (float)screen_x - popups->state.bounds.x;
    const float y = (float)screen_y - popups->state.bounds.y;
    reach_notification_hit hit = {0, REACH_PRESSABLE_TARGET_NONE};
    for (uint32_t index = 0; index < popups->state.card_count; ++index)
    {
        const reach_notification_card *card = &popups->state.cards[index];
        if (reach_notification_card_exiting(card))
        {
            continue;
        }
        if (reach_notification_popups_close_active(popups, card) &&
            reach_rect_contains_inclusive(
                reach_notification_popups_presented_rect(popups, card, card->layout.close, now), x,
                y))
        {
            return {index, reach_notification_card_target(card, REACH_NOTIFICATION_TARGET_CLOSE)};
        }
        if (hit.target == REACH_PRESSABLE_TARGET_NONE &&
            reach_rect_contains_inclusive(
                reach_notification_popups_presented_rect(popups, card, card->layout.bounds, now), x,
                y))
        {
            hit = {index, reach_notification_card_target(card, 0)};
        }
    }
    return hit;
}

int32_t reach_notification_popups_refresh_hover(reach_notification_popups *popups, double now)
{
    reach_notification_hit hit = {0, REACH_PRESSABLE_TARGET_NONE};
    if (popups->pointer_inside)
    {
        hit = reach_notification_popups_hit_test(popups, popups->pointer.x, popups->pointer.y, now);
    }
    if (reach_pressable_tracking(&popups->pressable) &&
        hit.target / 2 != popups->pressable.target / 2)
    {
        hit.target = REACH_PRESSABLE_TARGET_NONE;
    }
    int32_t changed = 0;
    for (uint32_t index = 0; index < popups->state.card_count; ++index)
    {
        changed |= reach_notification_popups_set_hovered(
            popups, index,
            !popups->swiping && hit.target != REACH_PRESSABLE_TARGET_NONE && index == hit.index);
    }
    return changed;
}

size_t reach_notification_popups_capsule_input_regions_at(const void *capsule, double now_seconds,
                                                          reach_rect_f32 *out_regions,
                                                          size_t max_regions)
{
    const reach_notification_popups *popups =
        static_cast<const reach_notification_popups *>(capsule);
    if (popups == nullptr || out_regions == nullptr)
    {
        return 0;
    }
    size_t count = 0;
    for (uint32_t index = 0; index < popups->state.card_count; ++index)
    {
        const reach_notification_card *card = &popups->state.cards[index];
        if (reach_notification_card_exiting(card))
        {
            continue;
        }
        if (count < max_regions)
        {
            out_regions[count++] = reach_notification_popups_presented_rect(
                popups, card, card->layout.bounds, now_seconds);
        }
    }
    return count;
}

static void reach_notification_popups_activate(reach_notification_popups *popups,
                                               const reach_notification_hit *hit, double now,
                                               reach_capsule_pointer_result *out)
{
    reach_notification_card *card = &popups->state.cards[hit->index];
    int32_t handled = 1;
    if (hit->target != reach_notification_card_target(card, REACH_NOTIFICATION_TARGET_CLOSE))
    {
        const uintptr_t window = reach_notification_find_window(
            popups->notifications, popups->windows, card->record.aumid);
        handled = window != 0;
        if (handled)
        {
            out->action.kind = REACH_FEATURE_ACTION_FOCUS_WINDOW;
            out->action.window = window;
        }
    }
    const int32_t settled = popups->pressed_seconds - card->moved_seconds >=
                            REACH_NOTIFICATION_POPUPS_MOVED_GUARD_SECONDS;
    reach_notification_popups_dismiss(card, now);
    if (handled && settled)
    {
        const uint32_t id = card->record.id;
        reach_notification_service_remove(popups->notifications, &id, 1);
    }
    else
    {
        reach_notification_service_mark_missed(popups->notifications, &card->record);
    }
    out->redraw = 1;
}

static reach_notification_card *
reach_notification_popups_swipe_card(reach_notification_popups *popups)
{
    if (!reach_pressable_tracking(&popups->pressable))
    {
        return nullptr;
    }
    for (uint32_t index = 0; index < popups->state.card_count; ++index)
    {
        reach_notification_card *card = &popups->state.cards[index];
        if (!reach_notification_card_exiting(card) &&
            popups->pressable.target == reach_notification_card_target(card, 0))
        {
            return card;
        }
    }
    return nullptr;
}

static void reach_notification_popups_update_swipe(reach_notification_popups *popups,
                                                   const reach_pointer_event *event, double now,
                                                   reach_capsule_pointer_result *out)
{
    reach_notification_card *card = reach_notification_popups_swipe_card(popups);
    if (card == nullptr)
    {
        return;
    }
    const float dx = (float)event->x - (float)popups->press_origin.x;
    const float dy = (float)event->y - (float)popups->press_origin.y;
    if (!popups->swiping)
    {
        if (reach_motion_active_at(&card->enter_progress, now) ||
            dx < REACH_NOTIFICATION_SWIPE_SLOP * popups->state.scale || dx <= fabsf(dy))
        {
            return;
        }
        reach_motion_set(&card->enter_progress, 1.0f);
        popups->swiping = 1;
        reach_pressable_disarm(&popups->pressable, nullptr, nullptr);
    }
    reach_motion_set(&card->swipe_offset, fminf(fmaxf(dx, 0.0f), card->layout.bounds.width));
    out->redraw = 1;
}

static void reach_notification_popups_finish_swipe(reach_notification_popups *popups,
                                                   int32_t released, double now,
                                                   reach_capsule_pointer_result *out)
{
    if (!popups->swiping)
    {
        return;
    }
    reach_notification_card *card = reach_notification_popups_swipe_card(popups);
    popups->swiping = 0;
    if (card != nullptr)
    {
        const int32_t dismiss =
            released && card->swipe_offset.to >=
                            REACH_NOTIFICATION_SWIPE_DISMISS_DISTANCE * popups->state.scale;
        reach_motion_animate_spec_to_at(
            &card->swipe_offset, dismiss ? popups->state.bounds.width : 0.0f,
            reach_motion_preset_spec(dismiss ? REACH_MOTION_PRESET_CARD_FADE_OUT
                                             : REACH_MOTION_PRESET_SMOOTH),
            now);
        if (dismiss)
        {
            reach_notification_popups_dismiss(card, now);
            const uint32_t id = card->record.id;
            reach_notification_service_remove(popups->notifications, &id, 1);
        }
    }
    out->redraw = 1;
}

int32_t reach_notification_popups_capsule_wants_pointer_move(const void *capsule)
{
    const reach_notification_popups *popups =
        static_cast<const reach_notification_popups *>(capsule);
    return popups != nullptr &&
           (popups->state.card_count > 0 || reach_pressable_tracking(&popups->pressable));
}

int32_t reach_notification_popups_capsule_pointer_sequence_active(const void *capsule)
{
    const reach_notification_popups *popups =
        static_cast<const reach_notification_popups *>(capsule);
    return popups != nullptr && reach_pressable_tracking(&popups->pressable);
}

void reach_notification_popups_capsule_handle_pointer(void *capsule,
                                                      const reach_pointer_event *event,
                                                      reach_capsule_pointer_result *out)
{
    if (out == nullptr)
    {
        return;
    }
    *out = {};
    reach_notification_popups *popups = static_cast<reach_notification_popups *>(capsule);
    if (popups == nullptr || event == nullptr || event->kind == REACH_POINTER_EVENT_WHEEL ||
        event->coordinate_space != REACH_POINTER_COORDINATE_SCREEN)
    {
        return;
    }

    const double now = reach_motion_now_seconds();
    const reach_pressable before = popups->pressable;
    const int32_t tracking = before.tracking;
    reach_notification_hit hit = {0, REACH_PRESSABLE_TARGET_NONE};
    if (event->kind != REACH_POINTER_EVENT_LEAVE && event->kind != REACH_POINTER_EVENT_CANCEL)
    {
        hit = reach_notification_popups_hit_test(popups, event->x, event->y, now);
        popups->pointer = {event->x, event->y};
    }
    popups->pointer_inside = hit.target != REACH_PRESSABLE_TARGET_NONE;
    out->handled = tracking;

    reach_pressable_result pressable = {};
    switch (event->kind)
    {
    case REACH_POINTER_EVENT_DOWN:
        out->handled |= popups->pointer_inside;
        if (event->button == REACH_POINTER_BUTTON_PRIMARY)
        {
            if (!tracking)
            {
                popups->pressed_seconds = now;
                popups->press_origin = popups->pointer;
            }
            reach_pressable_press(&popups->pressable, event->button, hit.target,
                                  REACH_PRESSABLE_FEEDBACK_NONE, nullptr, &pressable);
        }
        break;
    case REACH_POINTER_EVENT_UP:
        out->handled |= popups->pointer_inside;
        if (event->button == REACH_POINTER_BUTTON_PRIMARY)
        {
            reach_notification_popups_update_swipe(popups, event, now, out);
            reach_notification_popups_finish_swipe(popups, 1, now, out);
        }
        reach_pressable_release(&popups->pressable, event->button, hit.target, nullptr, &pressable);
        if (pressable.activated)
        {
            reach_notification_popups_activate(popups, &hit, now, out);
        }
        break;
    case REACH_POINTER_EVENT_CANCEL:
        reach_notification_popups_finish_swipe(popups, 0, now, out);
        reach_pressable_cancel(&popups->pressable, nullptr, &pressable);
        break;
    case REACH_POINTER_EVENT_MOVE:
        reach_notification_popups_update_swipe(popups, event, now, out);
        [[fallthrough]];
    default:
        reach_pressable_update(&popups->pressable, hit.target, &pressable);
        break;
    }
    out->capture = pressable.capture;
    out->sync_pointer_subscriptions = pressable.sync_pointer_subscriptions;
    out->redraw |= pressable.redraw || before.tracking != popups->pressable.tracking ||
                   before.activation_blocked != popups->pressable.activation_blocked ||
                   before.target != popups->pressable.target;
    out->redraw |= reach_notification_popups_refresh_hover(popups, now);
}

static int32_t reach_notification_popups_update_held(reach_notification_popups *popups)
{
    const int32_t held = popups->game_mode || reach_window_tracking_front_non_game_fullscreen(
                                                  popups->windows, popups->monitor_bounds);
    if (held == popups->held)
    {
        return 0;
    }
    popups->held = held;
    reach_notification_service_set_held(popups->notifications, held);
    if (!held || popups->state.card_count == 0)
    {
        return 0;
    }
    reach_notification_popups_mark_showing_missed(popups);
    reach_notification_popups_reset(popups);
    return 1;
}

void reach_notification_popups_capsule_on_game_mode(void *capsule, int32_t enabled)
{
    reach_notification_popups *popups = static_cast<reach_notification_popups *>(capsule);
    if (popups != nullptr)
    {
        popups->game_mode = enabled != 0;
        (void)reach_notification_popups_update_held(popups);
    }
}

int32_t reach_notification_popups_sync_windows(reach_notification_popups *popups)
{
    return popups != nullptr ? reach_notification_popups_update_held(popups) : 0;
}

int32_t reach_notification_popups_set_monitor(reach_notification_popups *popups,
                                              reach_rect_f32 monitor_bounds)
{
    if (popups == nullptr)
    {
        return 0;
    }
    popups->monitor_bounds = monitor_bounds;
    return reach_notification_popups_update_held(popups);
}
