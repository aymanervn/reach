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
