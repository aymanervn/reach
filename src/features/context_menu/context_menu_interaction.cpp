#include "reach/features/context_menu.h"

#include "context_menu_common.h"

static int32_t reach_context_menu_rect_contains(reach_rect_f32 rect, int32_t x, int32_t y)
{
    return rect.width > 0.0f && rect.height > 0.0f && (float)x >= rect.x &&
           (float)x <= rect.x + rect.width && (float)y >= rect.y &&
           (float)y <= rect.y + rect.height;
}

reach_context_menu_hit_result
reach_context_menu_hit_test_close_buttons(const reach_context_menu *menu, int32_t x, int32_t y)
{
    reach_context_menu_hit_result hit = {};
    hit.index = REACH_CONTEXT_MENU_NO_ITEM;
    if (menu == nullptr || !menu->state.window_list_open)
    {
        return hit;
    }
    double now = reach_motion_now_seconds();
    for (size_t visible = 0; visible < menu->previews.count; ++visible)
    {
        reach_context_menu_preview_placement sampled =
            reach_context_menu_preview_card_at(menu, visible, now);
        const auto *card = &sampled;
        if (reach_context_menu_rect_contains(card->close, x, y))
        {
            hit.hit = 1;
            hit.index = card->index;
            break;
        }
    }
    return hit;
}

reach_context_menu_hit_result reach_context_menu_hit_test_items(const reach_rect_f32 *item_slots,
                                                                size_t item_count, int32_t x,
                                                                int32_t y)
{
    reach_context_menu_hit_result hit = {};
    hit.hit = 0;
    hit.index = REACH_CONTEXT_MENU_NO_ITEM;
    if (item_slots == nullptr)
    {
        return hit;
    }
    for (size_t index = 0; index < item_count; ++index)
    {
        if (reach_context_menu_rect_contains(item_slots[index], x, y))
        {
            hit.hit = 1;
            hit.index = index;
            return hit;
        }
    }
    return hit;
}

int32_t reach_context_menu_hit_test_nav(const reach_context_menu *menu, int32_t x, int32_t y)
{
    if (menu == nullptr || !menu->state.window_list_open || !menu->previews.paginated)
    {
        return 0;
    }
    reach_rect_f32 prev = {};
    reach_rect_f32 next = {};
    reach_context_menu_preview_nav_at(menu, reach_motion_now_seconds(), &prev, &next);
    if (menu->previews.page_start > 0 && reach_context_menu_rect_contains(prev, x, y))
    {
        return -1;
    }
    if (menu->previews.page_start + menu->previews.count < menu->state.item_count &&
        reach_context_menu_rect_contains(next, x, y))
    {
        return 1;
    }
    return 0;
}

reach_context_menu_hit_result reach_context_menu_hit_test_menu_items(const reach_context_menu *menu,
                                                                     int32_t x, int32_t y)
{
    if (!menu->state.window_list_open)
        return reach_context_menu_hit_test_items(menu->state.item_slots, menu->state.item_count, x,
                                                 y);
    reach_context_menu_hit_result hit = {};
    hit.index = REACH_CONTEXT_MENU_NO_ITEM;
    double now = reach_motion_now_seconds();
    for (size_t index = 0; index < menu->previews.count; ++index)
    {
        auto sampled = reach_context_menu_preview_card_at(menu, index, now);
        if (reach_context_menu_rect_contains(sampled.preview, x, y))
        {
            hit.hit = 1;
            hit.index = sampled.index;
            break;
        }
    }
    return hit;
}

static float reach_context_menu_rect_distance(reach_rect_f32 rect, float x, float y)
{
    const float outside_x = fmaxf(fmaxf(rect.x - x, x - rect.x - rect.width), 0.0f);
    const float outside_y = fmaxf(fmaxf(rect.y - y, y - rect.y - rect.height), 0.0f);
    return hypotf(outside_x, outside_y);
}

static void reach_context_menu_aim_record(reach_context_menu_aim *aim, float x, float y,
                                          double now_seconds)
{
    aim->pointer = {x, y, now_seconds};
    if (aim->sample_count > 0 && now_seconds - aim->samples[aim->sample_count - 1].seconds <
                                     reach_context_menu_aim_sample_seconds)
    {
        return;
    }
    if (aim->sample_count == reach_context_menu_aim_sample_count)
    {
        for (size_t index = 1; index < aim->sample_count; ++index)
        {
            aim->samples[index - 1] = aim->samples[index];
        }
        --aim->sample_count;
    }
    aim->samples[aim->sample_count++] = aim->pointer;
}

static int32_t reach_context_menu_heads_for_window_list(const reach_context_menu *menu,
                                                        double now_seconds)
{
    const reach_context_menu_aim *aim = &menu->aim;
    size_t first = 0;
    while (first < aim->sample_count &&
           now_seconds - aim->samples[first].seconds > reach_context_menu_aim_heading_seconds)
    {
        ++first;
    }
    if (menu->state.item_count == 0 || first == aim->sample_count)
    {
        return 0;
    }
    const reach_rect_f32 popup = menu->previews.envelope;
    const int32_t drops_down = menu->state.drop_direction == REACH_POPUP_DROP_DOWN;
    const float approach = drops_down ? aim->pointer.y - aim->samples[first].y
                                      : aim->samples[first].y - aim->pointer.y;
    if (approach < reach_context_menu_aim_progress * menu->state.dpi_scale)
    {
        return 0;
    }
    const float remaining =
        drops_down ? popup.y - aim->pointer.y : aim->pointer.y - popup.y - popup.height;
    const float arrival_x = aim->pointer.x + (aim->pointer.x - aim->samples[first].x) *
                                                 fmaxf(remaining, 0.0f) / approach;
    return arrival_x >= popup.x - menu->hover_margin &&
           arrival_x <= popup.x + popup.width + menu->hover_margin;
}

int32_t reach_context_menu_window_list_track_pointer(reach_context_menu *menu, float screen_x,
                                                     float screen_y)
{
    if (menu == nullptr || !menu->state.open || !menu->state.window_list_open)
    {
        return 0;
    }
    reach_context_menu_aim *aim = &menu->aim;
    const double now = reach_motion_now_seconds();
    reach_context_menu_aim_record(aim, screen_x, screen_y, now);
    if (reach_context_menu_window_list_holds_pointer(menu, screen_x, screen_y))
    {
        aim->deadline = 0.0;
        return 1;
    }
    if (menu->state.item_count == 0)
    {
        aim->deadline = 0.0;
        return 0;
    }
    const float popup_distance =
        reach_context_menu_rect_distance(menu->previews.envelope, screen_x, screen_y);
    const float anchor_distance =
        reach_context_menu_rect_distance(menu->request.anchor_button, screen_x, screen_y);
    const float progress = reach_context_menu_aim_progress * menu->state.dpi_scale;
    if (aim->deadline <= 0.0)
    {
        aim->popup_distance = popup_distance;
        aim->anchor_distance = anchor_distance;
        aim->deadline = now + reach_context_menu_aim_hold_seconds;
    }
    else if (popup_distance <= aim->popup_distance - progress ||
             anchor_distance <= aim->anchor_distance - progress)
    {
        aim->popup_distance = fminf(aim->popup_distance, popup_distance);
        aim->anchor_distance = fminf(aim->anchor_distance, anchor_distance);
        aim->deadline = now + reach_context_menu_aim_hold_seconds;
    }
    return 1;
}

double reach_context_menu_window_list_takeover_seconds(const reach_context_menu *menu)
{
    if (menu == nullptr || !menu->state.open || !menu->state.window_list_open)
    {
        return 0.0;
    }
    const double now = reach_motion_now_seconds();
    return reach_context_menu_heads_for_window_list(menu, now)
               ? now + reach_context_menu_aim_heading_seconds
               : now;
}
