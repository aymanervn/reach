#include "desktop_icons_internal.h"

#include <algorithm>
#include <cmath>
#include <utility>

static reach_rect_f32 reach_desktop_icons_dragged_bounds(const reach_desktop_icons *icons)
{
    reach_rect_f32 dragged = {};
    for (const reach_desktop_icon &icon : icons->list)
    {
        if (icons->gesture != REACH_DESKTOP_ICONS_DRAG || !icon.selected || !icon.cell.placed)
        {
            continue;
        }
        reach_rect_f32 cell = reach_desktop_icons_cell_rect(icons, icon.cell);
        cell.x += icons->bounds.x + icons->drag_offset.x;
        cell.y += icons->bounds.y + icons->drag_offset.y;
        if (dragged.width <= 0.0f)
        {
            dragged = cell;
            continue;
        }
        const float right = std::max(dragged.x + dragged.width, cell.x + cell.width);
        const float bottom = std::max(dragged.y + dragged.height, cell.y + cell.height);
        dragged.x = std::min(dragged.x, cell.x);
        dragged.y = std::min(dragged.y, cell.y);
        dragged.width = right - dragged.x;
        dragged.height = bottom - dragged.y;
    }
    return dragged;
}

void reach_desktop_icons_aim_external(reach_desktop_icons *icons, float x, float y)
{
    if (icons->routes.drag_over_external == nullptr)
    {
        return;
    }
    const reach_point_i32 point = {(int32_t)std::lround(x + icons->bounds.x),
                                   (int32_t)std::lround(y + icons->bounds.y)};
    icons->external_drop_told = true;
    icons->external_drop_spot = icons->routes.drag_over_external(
        icons->routes.user, &point, reach_desktop_icons_dragged_bounds(icons));
}

void reach_desktop_icons_leave_external(reach_desktop_icons *icons)
{
    icons->external_drop_spot = REACH_DESKTOP_DROP_NONE;
    if (std::exchange(icons->external_drop_told, false) &&
        icons->routes.drag_over_external != nullptr)
    {
        (void)icons->routes.drag_over_external(icons->routes.user, nullptr, {});
    }
}

size_t reach_desktop_icons_drop_target_at(const reach_desktop_icons *icons, float x, float y,
                                          bool dragging_selection)
{
    const size_t index = reach_desktop_icons_index_at(icons, x, y);
    if (index == reach_desktop_icons_none || (dragging_selection && icons->list[index].selected))
    {
        return reach_desktop_icons_none;
    }
    const reach_desktop_item &item = icons->list[index].item;
    return item.folder || item.kind == REACH_DESKTOP_ITEM_RECYCLE_BIN ? index
                                                                      : reach_desktop_icons_none;
}

static bool reach_desktop_icons_transfer(reach_desktop_icons *icons,
                                         const std::vector<reach_desktop_item> &items,
                                         const uint16_t *folder, bool copy, bool can_undo)
{
    std::vector<reach_desktop_item> pairs;
    const reach_item_menu_action action =
        copy ? REACH_ITEM_MENU_ACTION_COPY_ITEMS : REACH_ITEM_MENU_ACTION_MOVE_ITEMS;
    const size_t folder_length = folder != nullptr ? reach_strlen_utf16(folder) + 1 : 0;
    for (const reach_desktop_item &item : items)
    {
        const uint16_t *name = item.path + reach_desktop_icons_file_name(item.path);
        const size_t length = reach_strlen_utf16(name);
        if (length == 0 || folder_length + length >= REACH_DESKTOP_ITEM_TEXT_CAPACITY)
        {
            reach_desktop_icons_report_failure(icons, action);
            return false;
        }
        reach_desktop_item target = item;
        uint16_t *end = target.path;
        if (folder != nullptr)
        {
            end = std::copy_n(folder, folder_length - 1, end);
            *end++ = '\\';
        }
        *std::copy_n(name, length, end) = 0;
        if (copy || !reach_path_equals(item.path, target.path))
        {
            pairs.push_back(item);
            pairs.push_back(target);
        }
    }
    if (!pairs.empty())
    {
        reach_desktop_icons_run(icons, action, pairs, can_undo);
        return true;
    }
    return false;
}

void reach_desktop_icons_copy_to(reach_desktop_icons *icons,
                                 const std::vector<reach_desktop_item> &items, float x, float y)
{
    reach_desktop_icons_expect_arrivals(icons, x, y);
    reach_desktop_icons_transfer(icons, items, nullptr, true, false);
}

void reach_desktop_icons_drop_selection(reach_desktop_icons *icons, size_t target, bool copy)
{
    const std::vector<reach_desktop_item> items = reach_desktop_icons_selected(icons, false);
    const reach_desktop_item &item = icons->list[target].item;
    if (item.kind == REACH_DESKTOP_ITEM_RECYCLE_BIN)
    {
        reach_desktop_icons_delete(icons, items, false);
        return;
    }
    const bool transferred = reach_desktop_icons_transfer(icons, items, item.path, copy, !copy);
    if (!copy && transferred)
    {
        reach_desktop_icons_hide(icons, items);
        (void)reach_desktop_icons_clear_selection(icons);
    }
}

bool reach_desktop_icons_drag_out(reach_desktop_icons *icons, const reach_pointer_event *event)
{
    if (icons->gesture != REACH_DESKTOP_ICONS_DRAG ||
        !reach_item_drag_service_is_over_other_app(icons->item_drag, event->x, event->y))
    {
        return false;
    }
    const std::vector<reach_desktop_item> items = reach_desktop_icons_selected(icons, false);
    if (items.empty())
    {
        return false;
    }
    reach_desktop_icons_stop_gesture(icons);
    icons->pressed = reach_desktop_icons_none;
    icons->last_clicked = reach_desktop_icons_none;
    reach_item_drag_service_begin(icons->item_drag, items.data(), items.size());
    return true;
}

static void reach_desktop_icons_receive_on_desktop(reach_desktop_icons *icons,
                                                   const std::vector<reach_desktop_item> &items,
                                                   float x, float y, bool copy)
{
    const reach_desktop_cell cell = reach_desktop_icons_cell_at(icons, x, y);
    if (!copy &&
        std::any_of(
            items.begin(), items.end(), [&](const reach_desktop_item &item)
            { return reach_desktop_icons_find(icons->list, item) != reach_desktop_icons_none; }))
    {
        reach_desktop_icons_remember_places(icons);
    }
    std::vector<reach_desktop_item> outside;
    for (const reach_desktop_item &item : items)
    {
        const size_t index = reach_desktop_icons_find(icons->list, item);
        if (index == reach_desktop_icons_none || copy)
        {
            outside.push_back(item);
            continue;
        }
        icons->list[index].home = cell;
        icons->list[index].cell = {};
        icons->list[index].arriving = true;
        icons->save_due = true;
    }
    if (!outside.empty())
    {
        reach_desktop_icons_expect_arrivals(icons, x, y);
        reach_desktop_icons_transfer(icons, outside, nullptr, copy, false);
    }
}

static void reach_desktop_icons_recycle(reach_desktop_icons *icons,
                                        const std::vector<reach_desktop_item> &items, bool copy)
{
    if (copy)
    {
        reach_desktop_icons_report_failure(icons, REACH_ITEM_MENU_ACTION_DELETE);
        return;
    }
    reach_desktop_icons_delete(icons, items, false);
}

static void reach_desktop_icons_receive(reach_desktop_icons *icons, const reach_item_drop &drop,
                                        const reach_desktop_item *aimed)
{
    const std::vector<reach_desktop_item> items(drop.items, drop.items + drop.count);
    const float x = (float)drop.x - icons->bounds.x;
    const float y = (float)drop.y - icons->bounds.y;
    if (drop.saved ? aimed->kind == REACH_DESKTOP_ITEM_RECYCLE_BIN
                   : icons->external_drop_spot == REACH_DESKTOP_DROP_RECYCLE_BIN)
    {
        reach_desktop_icons_recycle(icons, items, drop.copy != 0);
        return;
    }
    if (!drop.saved && icons->external_drop_spot == REACH_DESKTOP_DROP_REFUSED)
    {
        return;
    }
    size_t target = reach_desktop_icons_drop_target_at(icons, x, y, false);
    if (drop.saved)
    {
        if (aimed->path[0] != 0)
        {
            target = reach_desktop_icons_find(icons->list, *aimed);
            if (target == reach_desktop_icons_none)
            {
                reach_desktop_icons_report_failure(icons, REACH_ITEM_MENU_ACTION_COPY_ITEMS);
                return;
            }
        }
        else
        {
            target = reach_desktop_icons_none;
        }
    }
    if (target == reach_desktop_icons_none)
    {
        reach_desktop_icons_receive_on_desktop(icons, items, x, y, drop.copy != 0);
        return;
    }
    if (std::any_of(items.begin(), items.end(), [&](const reach_desktop_item &item)
                    { return reach_desktop_icons_find(icons->list, item) == target; }))
    {
        return;
    }
    const reach_desktop_item folder = icons->list[target].item;
    if (folder.kind != REACH_DESKTOP_ITEM_RECYCLE_BIN)
    {
        if (drop.copy == 0 &&
            reach_desktop_icons_transfer(icons, items, folder.path, drop.copy != 0, false))
        {
            reach_desktop_icons_hide(icons, items);
        }
    }
    else
    {
        reach_desktop_icons_recycle(icons, items, drop.copy != 0);
    }
}

bool reach_desktop_icons_take_drops(reach_desktop_icons *icons)
{
    if (icons == nullptr || icons->hidden)
    {
        return false;
    }
    reach_item_drop drop = {};
    bool changed = false;
    while (reach_item_drag_service_take_drop(icons->item_drag, &drop))
    {
        const size_t before = icons->drop_target;
        reach_desktop_saving_target aimed = {};
        if (drop.saved && !icons->saving_targets.empty())
        {
            aimed = icons->saving_targets.front();
            icons->saving_targets.erase(icons->saving_targets.begin());
        }
        const float x = (float)drop.x - icons->bounds.x;
        const float y = (float)drop.y - icons->bounds.y;
        if (!drop.saved)
        {
            icons->drop_target = reach_desktop_icons_none;
        }
        if (icons->enabled && !drop.saved && drop.kind != REACH_ITEM_DROP_LEFT &&
            drop.kind != REACH_ITEM_DROP_FAILED)
        {
            reach_desktop_icons_aim_external(icons, x, y);
        }
        if (icons->enabled && drop.kind == REACH_ITEM_DROP_OVER)
        {
            icons->drop_target = icons->external_drop_spot == REACH_DESKTOP_DROP_NONE
                                     ? reach_desktop_icons_drop_target_at(icons, x, y, false)
                                     : reach_desktop_icons_none;
        }
        else if (drop.kind == REACH_ITEM_DROP_SAVING)
        {
            reach_desktop_saving_target target_entry = {};
            if (icons->external_drop_spot == REACH_DESKTOP_DROP_REFUSED)
            {
                target_entry.refused = true;
                reach_desktop_icons_report_failure(icons, REACH_ITEM_MENU_ACTION_COPY_ITEMS);
            }
            else
            {
                const size_t target = reach_desktop_icons_drop_target_at(icons, x, y, false);
                if (icons->external_drop_spot == REACH_DESKTOP_DROP_RECYCLE_BIN)
                {
                    target_entry.item.kind = REACH_DESKTOP_ITEM_RECYCLE_BIN;
                }
                else if (icons->external_drop_spot == REACH_DESKTOP_DROP_NONE &&
                         target != reach_desktop_icons_none)
                {
                    target_entry.item = icons->list[target].item;
                }
            }
            icons->saving_targets.push_back(target_entry);
        }
        else if (drop.kind == REACH_ITEM_DROP_FAILED)
        {
            if (!aimed.refused)
            {
                reach_desktop_icons_report_failure(icons, REACH_ITEM_MENU_ACTION_COPY_ITEMS);
            }
        }
        else if (icons->enabled && drop.kind == REACH_ITEM_DROP_DROPPED && drop.count > 0 &&
                 !aimed.refused)
        {
            reach_desktop_icons_receive(icons, drop, &aimed.item);
            icons->layout_dirty = true;
            changed = true;
        }
        if (drop.kind != REACH_ITEM_DROP_OVER && !drop.saved)
        {
            reach_desktop_icons_leave_external(icons);
        }
        reach_item_drag_service_set_refusing(icons->item_drag, icons->external_drop_spot ==
                                                                   REACH_DESKTOP_DROP_REFUSED);
        changed |= icons->drop_target != before;
    }
    return changed;
}
