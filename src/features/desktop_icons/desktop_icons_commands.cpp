#include "desktop_icons_internal.h"

#include <algorithm>
#include <chrono>
#include <iterator>
#include <utility>

static constexpr size_t reach_desktop_icons_undo_limit = 20;
static constexpr double reach_desktop_icons_created_seconds = 1.5;
static constexpr double reach_desktop_icons_new_item_seconds = 5.0;
static constexpr double reach_desktop_icons_arrival_seconds = 60.0;
static constexpr double reach_desktop_icons_leaving_seconds = 2.0;

void reach_desktop_icons_run(reach_desktop_icons *icons, reach_item_menu_action action,
                             const std::vector<reach_desktop_item> &items, bool can_undo,
                             int64_t deleted_after)
{
    reach_item_menu_request request = {};
    request.action = action;
    request.items = items.data();
    request.count = items.size();
    request.can_undo = can_undo ? 1 : 0;
    request.deleted_after = deleted_after;
    reach_item_menu_service_run(icons->item_menu, &request);
}

static void reach_desktop_icons_remember(reach_desktop_icons *icons, reach_desktop_undo undo)
{
    if (icons->undo.size() >= reach_desktop_icons_undo_limit)
    {
        icons->undo.erase(icons->undo.begin());
    }
    icons->undo.push_back(std::move(undo));
}

static std::vector<reach_desktop_placement>
reach_desktop_icons_placements(const reach_desktop_icons *icons)
{
    std::vector<reach_desktop_placement> placements;
    placements.reserve(icons->list.size());
    for (const reach_desktop_icon &icon : icons->list)
    {
        if (icon.home.placed)
        {
            reach_desktop_placement placement = {};
            placement.kind = icon.item.kind;
            (void)reach_copy_utf16(placement.path, REACH_DESKTOP_ITEM_TEXT_CAPACITY,
                                   icon.item.path);
            placement.cell = icon.home;
            placements.push_back(placement);
        }
    }
    return placements;
}

void reach_desktop_icons_save_places(reach_desktop_icons *icons)
{
    for (reach_desktop_icon &icon : icons->list)
    {
        if (!icon.saved && icon.cell.placed)
        {
            icon.home = icon.cell;
        }
        icon.saved = icon.home.placed != 0;
    }
    const std::vector<reach_desktop_placement> placements = reach_desktop_icons_placements(icons);
    reach_desktop_items_place(icons->service, placements.data(), placements.size());
}

void reach_desktop_icons_remember_places(reach_desktop_icons *icons)
{
    reach_desktop_undo undo = {};
    undo.kind = REACH_DESKTOP_UNDO_PLACES;
    undo.places = reach_desktop_icons_placements(icons);
    undo.icon_size = icons->icon_size;
    reach_desktop_icons_remember(icons, std::move(undo));
}

void reach_desktop_icons_hide(reach_desktop_icons *icons,
                              const std::vector<reach_desktop_item> &items)
{
    const bool waiting = std::any_of(icons->list.begin(), icons->list.end(),
                                     [](const reach_desktop_icon &icon) { return icon.leaving; });
    for (const reach_desktop_item &item : items)
    {
        const size_t index = reach_desktop_icons_find(icons->list, item);
        if (index != reach_desktop_icons_none)
        {
            icons->list[index].leaving = true;
            icons->list[index].selected = false;
            icons->list[index].cell = {};
        }
    }
    if (!waiting)
    {
        icons->leaving_until = 0.0;
    }
    icons->layout_dirty = true;
}

void reach_desktop_icons_delete(reach_desktop_icons *icons,
                                const std::vector<reach_desktop_item> &items, bool permanently)
{
    if (items.empty())
    {
        return;
    }
    const int64_t now = std::chrono::duration_cast<std::chrono::seconds>(
                            std::chrono::system_clock::now().time_since_epoch())
                            .count();
    reach_desktop_icons_run(icons,
                            permanently ? REACH_ITEM_MENU_ACTION_DELETE_PERMANENTLY
                                        : REACH_ITEM_MENU_ACTION_DELETE,
                            items, false, now);
    if (!permanently)
    {
        reach_desktop_icons_hide(icons, items);
    }
    (void)reach_desktop_icons_clear_selection(icons);
}

void reach_desktop_icons_restore_places(reach_desktop_icons *icons,
                                        const std::vector<reach_desktop_placement> &places)
{
    reach_desktop_items_place(icons->service, places.data(), places.size());
    for (reach_desktop_icon &icon : icons->list)
    {
        const auto find = [&](const uint16_t *path)
        {
            return std::find_if(places.begin(), places.end(),
                                [&](const reach_desktop_placement &placement)
                                {
                                    return placement.kind == icon.item.kind &&
                                           reach_path_equals(placement.path, path);
                                });
        };
        auto place = find(icon.item.path);
        if (place == places.end() && !icon.previous_path.empty())
        {
            place = find(icon.previous_path.data());
        }
        icon.home = place != places.end() ? place->cell : reach_desktop_cell{};
        icon.cell = {};
        icon.saved = icon.home.placed != 0;
    }
    icons->save_due = true;
    icons->layout_dirty = true;
}

static bool reach_desktop_icons_write_size(const reach_desktop_icons *icons, int32_t size)
{
    if (icons->size_writer.submit == nullptr ||
        icons->size_writer.submit(icons->size_writer.context, size) != REACH_OK)
    {
        reach_log_error("desktop icons: the icon size could not be saved");
        return false;
    }
    return true;
}

void reach_desktop_icons_request_undo(reach_desktop_icons *icons)
{
    if (reach_item_menu_service_is_changing_files(icons->item_menu))
    {
        icons->undo_due = true;
        return;
    }
    reach_desktop_icons_undo_last(icons);
}

void reach_desktop_icons_undo_last(reach_desktop_icons *icons)
{
    icons->undo_due = false;
    if (icons->undo.empty())
    {
        return;
    }
    if (icons->undo.back().kind == REACH_DESKTOP_UNDO_PLACES)
    {
        const int32_t target_size = icons->undo.back().icon_size;
        if (target_size != icons->icon_size)
        {
            if (!reach_desktop_icons_write_size(icons, target_size))
            {
                return;
            }
            const reach_desktop_undo undo = std::move(icons->undo.back());
            icons->undo.pop_back();
            icons->pending_size_restore = true;
            icons->pending_size_target = target_size;
            icons->pending_size_places = undo.places;
            icons->refill_due = false;
            return;
        }
        const reach_desktop_undo undo = std::move(icons->undo.back());
        icons->undo.pop_back();
        reach_desktop_icons_restore_places(icons, undo.places);
        return;
    }
    const reach_desktop_undo undo = std::move(icons->undo.back());
    icons->undo.pop_back();
    icons->leaving_until = 0.0;
    icons->arrival_until = 0.0;
    reach_desktop_icons_run(icons,
                            undo.kind == REACH_DESKTOP_UNDO_DELETE ? REACH_ITEM_MENU_ACTION_RESTORE
                                                                   : REACH_ITEM_MENU_ACTION_RENAME,
                            undo.items, false, undo.time);
}

void reach_desktop_icons_sort(reach_desktop_icons *icons, reach_item_menu_reply order)
{
    std::vector<size_t> sorted(icons->list.size());
    for (size_t index = 0; index < sorted.size(); ++index)
    {
        sorted[index] = index;
    }
    sorted.erase(std::remove_if(sorted.begin(), sorted.end(),
                                [&](size_t index) { return icons->list[index].leaving; }),
                 sorted.end());
    std::stable_sort(sorted.begin(), sorted.end(),
                     [&](size_t left, size_t right)
                     {
                         const reach_desktop_item &a = icons->list[left].item;
                         const reach_desktop_item &b = icons->list[right].item;
                         if (a.kind != b.kind)
                         {
                             return a.kind == REACH_DESKTOP_ITEM_RECYCLE_BIN;
                         }
                         if (a.folder != b.folder)
                         {
                             return a.folder != 0;
                         }
                         return order == REACH_ITEM_MENU_REPLY_SORT_SIZE   ? a.size > b.size
                                : order == REACH_ITEM_MENU_REPLY_SORT_DATE ? a.modified > b.modified
                                : order == REACH_ITEM_MENU_REPLY_SORT_TYPE
                                    ? reach_utf16_compare(a.type, b.type) < 0
                                    : false;
                     });
    reach_desktop_icons_remember_places(icons);
    reach_desktop_icons_line_up(icons, sorted);
    icons->save_due = true;
    icons->layout_dirty = true;
}

static bool reach_desktop_icons_may_be_created(const reach_desktop_icons *icons,
                                               const reach_desktop_item &item)
{
    const char16_t *name = icons->created_name;
    const uint16_t *file_name = item.path + reach_desktop_icons_file_name(item.path);
    while (name != nullptr && *name != 0)
    {
        if (*name++ != *file_name++)
        {
            return false;
        }
    }
    return true;
}

void reach_desktop_icons_adopt_created(reach_desktop_icons *icons)
{
    if (reach_motion_now_seconds() >= icons->created_until)
    {
        icons->known = icons->list;
        icons->created_name = nullptr;
        return;
    }
    size_t created = reach_desktop_icons_none;
    for (size_t index = 0; index < icons->list.size(); ++index)
    {
        if (reach_desktop_icons_may_be_created(icons, icons->list[index].item) &&
            reach_desktop_icons_find(icons->known, icons->list[index].item) ==
                reach_desktop_icons_none)
        {
            if (created != reach_desktop_icons_none)
            {
                icons->created_until = 0.0;
                return;
            }
            created = index;
        }
    }
    if (created != reach_desktop_icons_none)
    {
        icons->created_until = 0.0;
        reach_desktop_icons_select_only(icons, created);
        reach_desktop_icons_begin_rename(icons, created);
    }
}

void reach_desktop_icons_expect_arrivals(reach_desktop_icons *icons, float x, float y)
{
    icons->arrival_until = reach_motion_now_seconds() + reach_desktop_icons_arrival_seconds;
    icons->arrival = reach_desktop_icons_cell_at(icons, x, y);
}

void reach_desktop_icons_expect_created(reach_desktop_icons *icons, const char16_t *name)
{
    icons->known = icons->list;
    icons->created_name = name;
    icons->created_until =
        name != nullptr ? reach_motion_now_seconds() + reach_desktop_icons_new_item_seconds : 0.0;
}

static void reach_desktop_icons_remember_rename(reach_desktop_icons *icons,
                                                std::vector<reach_desktop_item> items)
{
    for (size_t index = 0; index + 1 < items.size(); index += 2)
    {
        std::swap(items[index], items[index + 1]);
    }
    reach_desktop_undo undo = {};
    undo.kind = REACH_DESKTOP_UNDO_RENAME;
    undo.items = std::move(items);
    reach_desktop_icons_remember(icons, std::move(undo));
}

static void reach_desktop_icons_remember_delete(reach_desktop_icons *icons,
                                                std::vector<reach_desktop_item> items, int64_t time)
{
    reach_desktop_undo undo = {};
    undo.kind = REACH_DESKTOP_UNDO_DELETE;
    undo.items = std::move(items);
    undo.time = time;
    reach_desktop_icons_remember(icons, std::move(undo));
}

void reach_desktop_icons_resize(reach_desktop_icons *icons, int32_t size)
{
    if (icons->icon_size == size)
    {
        return;
    }
    reach_desktop_icons_remember_places(icons);
    icons->refill_due = true;
    if (!reach_desktop_icons_write_size(icons, size))
    {
        icons->refill_due = false;
        icons->undo.pop_back();
    }
}

static bool reach_desktop_icons_write_side(const reach_desktop_icons *icons,
                                           reach_config_desktop_icons_side side)
{
    if (icons->side_writer.submit == nullptr ||
        icons->side_writer.submit(icons->side_writer.context, side) != REACH_OK)
    {
        reach_log_error("desktop icons: the icon alignment could not be saved");
        return false;
    }
    return true;
}

void reach_desktop_icons_choose_side(reach_desktop_icons *icons,
                                     reach_config_desktop_icons_side side)
{
    const bool align_left = side == REACH_CONFIG_DESKTOP_ICONS_SIDE_LEFT;
    if (icons->align_left == align_left || !reach_desktop_icons_write_side(icons, side))
    {
        return;
    }
}

static void reach_desktop_icons_handle_reply(reach_desktop_icons *icons,
                                             reach_item_menu_reply reply,
                                             const std::vector<reach_desktop_item> &items,
                                             int64_t time)
{
    switch (reply)
    {
    case REACH_ITEM_MENU_REPLY_RENAME:
        reach_desktop_icons_end_rename(icons, true);
        reach_desktop_icons_begin_rename(
            icons, items.empty() ? reach_desktop_icons_none
                                 : reach_desktop_icons_find(icons->list, items[0]));
        break;
    case REACH_ITEM_MENU_REPLY_RENAMED:
        reach_desktop_icons_remember_rename(icons, items);
        icons->leaving_until = reach_motion_now_seconds() + reach_desktop_icons_leaving_seconds;
        break;
    case REACH_ITEM_MENU_REPLY_DELETE:
    case REACH_ITEM_MENU_REPLY_DELETE_PERMANENTLY:
        reach_desktop_icons_delete(icons, items, reply != REACH_ITEM_MENU_REPLY_DELETE);
        break;
    case REACH_ITEM_MENU_REPLY_DELETED:
        reach_desktop_icons_remember_delete(icons, items, time);
        icons->leaving_until = reach_motion_now_seconds() + reach_desktop_icons_leaving_seconds;
        break;
    case REACH_ITEM_MENU_REPLY_PASTE:
        reach_desktop_icons_run(icons, REACH_ITEM_MENU_ACTION_PASTE, {});
        break;
    case REACH_ITEM_MENU_REPLY_MOVE_WITH_WINDOWS:
        reach_desktop_icons_run(icons, REACH_ITEM_MENU_ACTION_MOVE_ITEMS, items);
        break;
    case REACH_ITEM_MENU_REPLY_CHANGED:
        icons->undo.clear();
        icons->leaving_until = reach_motion_now_seconds() + reach_desktop_icons_leaving_seconds;
        icons->items_generation = 0;
        break;
    case REACH_ITEM_MENU_REPLY_CREATED:
        icons->undo.clear();
        icons->created_name = nullptr;
        icons->created_until = reach_motion_now_seconds() + reach_desktop_icons_created_seconds;
        reach_desktop_items_refresh(icons->service);
        break;
    case REACH_ITEM_MENU_REPLY_NONE:
        if (std::any_of(icons->list.begin(), icons->list.end(),
                        [](const reach_desktop_icon &icon) { return icon.rename_pending; }))
        {
            icons->items_generation = 0;
        }
        break;
    case REACH_ITEM_MENU_REPLY_REFRESH:
        icons->items_generation = 0;
        reach_desktop_items_refresh(icons->service);
        break;
    case REACH_ITEM_MENU_REPLY_UNDO:
        reach_desktop_icons_request_undo(icons);
        break;
    case REACH_ITEM_MENU_REPLY_ICONS_SMALL:
        reach_desktop_icons_resize(icons, REACH_CONFIG_DESKTOP_ICON_SIZE_SMALL);
        break;
    case REACH_ITEM_MENU_REPLY_ICONS_MEDIUM:
        reach_desktop_icons_resize(icons, REACH_CONFIG_DESKTOP_ICON_SIZE_MEDIUM);
        break;
    case REACH_ITEM_MENU_REPLY_ICONS_LARGE:
        reach_desktop_icons_resize(icons, REACH_CONFIG_DESKTOP_ICON_SIZE_LARGE);
        break;
    case REACH_ITEM_MENU_REPLY_SORT_NAME:
    case REACH_ITEM_MENU_REPLY_SORT_TYPE:
    case REACH_ITEM_MENU_REPLY_SORT_SIZE:
    case REACH_ITEM_MENU_REPLY_SORT_DATE:
        reach_desktop_icons_sort(icons, reply);
        break;
    default:
        break;
    }
}

bool reach_desktop_icons_take_replies(reach_desktop_icons *icons)
{
    bool changed = false;
    reach_item_menu_reply reply = REACH_ITEM_MENU_REPLY_NONE;
    reach_item_menu_request request = {};
    while (reach_item_menu_service_take_reply(icons->item_menu, &reply, &request))
    {
        reach_desktop_icons_handle_reply(
            icons, reply, {request.items, request.items + request.count}, request.deleted_after);
        changed = true;
    }
    return changed;
}
