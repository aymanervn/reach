#include "desktop_icons_internal.h"

#include <algorithm>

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

static void reach_desktop_icons_transfer(reach_desktop_icons *icons,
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
            return;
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
    }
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
    reach_desktop_icons_transfer(icons, items, item.path, copy, !copy);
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

static void reach_desktop_icons_receive(reach_desktop_icons *icons, const reach_item_drop &drop,
                                        const reach_desktop_item *aimed)
{
    const std::vector<reach_desktop_item> items(drop.items, drop.items + drop.count);
    const float x = (float)drop.x - icons->bounds.x;
    const float y = (float)drop.y - icons->bounds.y;
    size_t target = reach_desktop_icons_drop_target_at(icons, x, y, false);
    if (drop.saved)
    {
        target = aimed->kind == REACH_DESKTOP_ITEM_RECYCLE_BIN || aimed->path[0] != 0
                     ? reach_desktop_icons_find(icons->list, *aimed)
                     : reach_desktop_icons_none;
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
        reach_desktop_icons_transfer(icons, items, folder.path, drop.copy != 0, false);
    }
    else if (drop.copy)
    {
        reach_desktop_icons_report_failure(icons, REACH_ITEM_MENU_ACTION_DELETE);
    }
    else
    {
        reach_desktop_icons_delete(icons, items, false);
    }
}

bool reach_desktop_icons_take_drops(reach_desktop_icons *icons)
{
    reach_item_drop drop = {};
    bool changed = false;
    while (reach_item_drag_service_take_drop(icons->item_drag, &drop))
    {
        const size_t before = icons->drop_target;
        reach_desktop_item aimed = {};
        if (drop.saved && !icons->saving_targets.empty())
        {
            aimed = icons->saving_targets.front();
            icons->saving_targets.erase(icons->saving_targets.begin());
        }
        icons->drop_target = reach_desktop_icons_none;
        if (icons->enabled && !icons->hidden && drop.kind == REACH_ITEM_DROP_OVER)
        {
            icons->drop_target = reach_desktop_icons_drop_target_at(
                icons, (float)drop.x - icons->bounds.x, (float)drop.y - icons->bounds.y, false);
        }
        else if (drop.kind == REACH_ITEM_DROP_SAVING)
        {
            const size_t target = reach_desktop_icons_drop_target_at(
                icons, (float)drop.x - icons->bounds.x, (float)drop.y - icons->bounds.y, false);
            icons->saving_targets.push_back(target != reach_desktop_icons_none
                                                ? icons->list[target].item
                                                : reach_desktop_item{});
        }
        else if (drop.kind == REACH_ITEM_DROP_FAILED)
        {
            reach_desktop_icons_report_failure(icons, REACH_ITEM_MENU_ACTION_COPY_ITEMS);
        }
        else if (icons->enabled && drop.kind == REACH_ITEM_DROP_DROPPED && drop.count > 0)
        {
            reach_desktop_icons_receive(icons, drop, &aimed);
            icons->layout_dirty = true;
            changed = true;
        }
        changed |= icons->drop_target != before;
    }
    return changed;
}
