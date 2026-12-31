#include "desktop_icons_internal.h"

#include <algorithm>
#include <cstdlib>

static constexpr double reach_desktop_icons_search_seconds = 1.0;
static constexpr int64_t reach_desktop_icons_sideways_cost = 3;

static bool reach_desktop_icons_shown(const reach_desktop_icons *icons, size_t index)
{
    return index < icons->list.size() && icons->list[index].cell.placed;
}

void reach_desktop_icons_select_range(reach_desktop_icons *icons, size_t from, size_t to)
{
    if (!reach_desktop_icons_shown(icons, from) || !reach_desktop_icons_shown(icons, to))
    {
        return;
    }
    const reach_desktop_cell a = icons->list[from].cell;
    const reach_desktop_cell b = icons->list[to].cell;
    for (reach_desktop_icon &icon : icons->list)
    {
        icon.selected = icon.cell.placed && icon.cell.column >= std::min(a.column, b.column) &&
                        icon.cell.column <= std::max(a.column, b.column) &&
                        icon.cell.row >= std::min(a.row, b.row) &&
                        icon.cell.row <= std::max(a.row, b.row);
    }
}

static size_t reach_desktop_icons_edge(const reach_desktop_icons *icons, bool last)
{
    size_t best = reach_desktop_icons_none;
    for (size_t index = 0; index < icons->list.size(); ++index)
    {
        const reach_desktop_cell cell = icons->list[index].cell;
        if (!cell.placed)
        {
            continue;
        }
        const reach_desktop_cell top =
            best == reach_desktop_icons_none ? cell : icons->list[best].cell;
        const bool before =
            cell.column < top.column || (cell.column == top.column && cell.row < top.row);
        if (best == reach_desktop_icons_none || before != last)
        {
            best = index;
        }
    }
    return best;
}

static size_t reach_desktop_icons_beside(const reach_desktop_icons *icons, reach_desktop_key key)
{
    const reach_desktop_cell from = icons->list[icons->current].cell;
    size_t best = icons->current;
    int64_t best_cost = INT64_MAX;
    for (size_t index = 0; index < icons->list.size(); ++index)
    {
        const reach_desktop_cell cell = icons->list[index].cell;
        const int64_t right = from.column - cell.column;
        const int64_t down = cell.row - from.row;
        const int64_t column_ahead = icons->align_left ? right : -right;
        const int64_t ahead = key == REACH_DESKTOP_KEY_LEFT    ? column_ahead
                              : key == REACH_DESKTOP_KEY_RIGHT ? -column_ahead
                              : key == REACH_DESKTOP_KEY_UP    ? -down
                                                               : down;
        const bool sideways = key == REACH_DESKTOP_KEY_LEFT || key == REACH_DESKTOP_KEY_RIGHT;
        const int64_t cost =
            ahead + reach_desktop_icons_sideways_cost * std::abs(sideways ? down : right);
        if (cell.placed && ahead > 0 && cost < best_cost)
        {
            best = index;
            best_cost = cost;
        }
    }
    return best;
}

static bool reach_desktop_icons_go_to(reach_desktop_icons *icons, size_t index, bool extend)
{
    if (index == reach_desktop_icons_none)
    {
        return false;
    }
    icons->current = index;
    if (extend && reach_desktop_icons_shown(icons, icons->anchor))
    {
        reach_desktop_icons_select_range(icons, icons->anchor, index);
        return true;
    }
    icons->anchor = index;
    reach_desktop_icons_select_only(icons, index);
    return true;
}

static bool reach_desktop_icons_move(reach_desktop_icons *icons, const reach_ui_event *event)
{
    const auto key = (reach_desktop_key)event->id;
    const bool extend = (event->modifiers & REACH_UI_EVENT_MODIFIER_SHIFT) != 0;
    const bool to_edge = key == REACH_DESKTOP_KEY_HOME || key == REACH_DESKTOP_KEY_END;
    const size_t next = to_edge || !reach_desktop_icons_shown(icons, icons->current)
                            ? reach_desktop_icons_edge(icons, key == REACH_DESKTOP_KEY_END)
                            : reach_desktop_icons_beside(icons, key);
    return reach_desktop_icons_go_to(icons, next, extend);
}

static uint16_t reach_desktop_icons_fold(uint16_t character)
{
    return character >= 'A' && character <= 'Z' ? (uint16_t)(character + ('a' - 'A')) : character;
}

static bool reach_desktop_icons_starts_with(const uint16_t *name,
                                            const std::vector<uint16_t> &prefix, size_t length)
{
    for (size_t index = 0; index < length; ++index)
    {
        if (name[index] == 0 || reach_desktop_icons_fold(name[index]) != prefix[index])
        {
            return false;
        }
    }
    return true;
}

static bool reach_desktop_icons_search(reach_desktop_icons *icons, uint16_t character)
{
    const double now = reach_motion_now_seconds();
    if (now - icons->searched_at > reach_desktop_icons_search_seconds)
    {
        icons->search.clear();
    }
    if (character == ' ' && icons->search.empty())
    {
        return false;
    }
    icons->searched_at = now;
    icons->search.push_back(reach_desktop_icons_fold(character));
    const bool repeated = std::all_of(icons->search.begin(), icons->search.end(),
                                      [&](uint16_t typed) { return typed == icons->search[0]; });
    const size_t count = icons->list.size();
    const size_t full = icons->search.size();
    const size_t start = icons->current < count ? icons->current + (repeated ? 1 : 0) : 0;
    if (repeated && full > 1)
    {
        for (size_t step = 0; step < count; ++step)
        {
            const size_t index = (start + step) % count;
            if (icons->list[index].cell.placed &&
                reach_desktop_icons_starts_with(icons->list[index].item.name, icons->search, full))
            {
                return reach_desktop_icons_go_to(icons, index, false);
            }
        }
    }
    const size_t length = repeated ? 1 : full;
    for (size_t step = 0; step < count; ++step)
    {
        const size_t index = (start + step) % count;
        if (icons->list[index].cell.placed &&
            reach_desktop_icons_starts_with(icons->list[index].item.name, icons->search, length))
        {
            return reach_desktop_icons_go_to(icons, index, false);
        }
    }
    return false;
}

std::vector<reach_desktop_item> reach_desktop_icons_selected(const reach_desktop_icons *icons,
                                                             bool with_recycle_bin)
{
    std::vector<reach_desktop_item> items;
    for (const reach_desktop_icon &icon : icons->list)
    {
        if (icon.selected && icon.cell.placed &&
            (with_recycle_bin || icon.item.kind != REACH_DESKTOP_ITEM_RECYCLE_BIN))
        {
            items.push_back(icon.item);
        }
    }
    return items;
}

static void reach_desktop_icons_open_selected(reach_desktop_icons *icons, reach_capsule_action *out)
{
    const std::vector<reach_desktop_item> items = reach_desktop_icons_selected(icons, true);
    if (items.size() > 1)
    {
        reach_desktop_icons_run(icons, REACH_ITEM_MENU_ACTION_LAUNCH, items);
    }
    else if (items.size() == 1)
    {
        reach_desktop_icons_open(icons->list[reach_desktop_icons_find(icons->list, items[0])].item,
                                 out);
    }
}

static void reach_desktop_icons_rename_selected(reach_desktop_icons *icons)
{
    const std::vector<reach_desktop_item> items = reach_desktop_icons_selected(icons, false);
    if (items.size() == 1)
    {
        reach_desktop_icons_begin_rename(icons, reach_desktop_icons_find(icons->list, items[0]));
    }
}

static bool reach_desktop_icons_press_key(reach_desktop_icons *icons, const reach_ui_event *event,
                                          reach_capsule_action *out)
{
    const auto key = (reach_desktop_key)event->id;
    if (key >= REACH_DESKTOP_KEY_LEFT && key <= REACH_DESKTOP_KEY_END)
    {
        return reach_desktop_icons_move(icons, event);
    }
    if ((event->modifiers & REACH_UI_EVENT_MODIFIER_REPEAT) != 0)
    {
        return false;
    }
    const std::vector<reach_desktop_item> items = reach_desktop_icons_selected(icons, false);
    switch (key)
    {
    case REACH_DESKTOP_KEY_COPY:
    case REACH_DESKTOP_KEY_CUT:
        if (!items.empty())
        {
            reach_desktop_icons_run(icons,
                                    key == REACH_DESKTOP_KEY_CUT ? REACH_ITEM_MENU_ACTION_CUT
                                                                 : REACH_ITEM_MENU_ACTION_COPY,
                                    items);
        }
        return false;
    case REACH_DESKTOP_KEY_PASTE:
        icons->arrival_until = 0.0;
        reach_desktop_icons_run(icons, REACH_ITEM_MENU_ACTION_PASTE, {});
        return false;
    case REACH_DESKTOP_KEY_DELETE:
        reach_desktop_icons_delete(icons, items,
                                   (event->modifiers & REACH_UI_EVENT_MODIFIER_SHIFT) != 0);
        return !items.empty();
    case REACH_DESKTOP_KEY_SELECT_ALL:
        for (reach_desktop_icon &icon : icons->list)
        {
            icon.selected = icon.cell.placed != 0;
        }
        return true;
    case REACH_DESKTOP_KEY_UNDO:
        reach_desktop_icons_request_undo(icons);
        return true;
    case REACH_DESKTOP_KEY_RENAME:
        reach_desktop_icons_rename_selected(icons);
        return true;
    case REACH_DESKTOP_KEY_REFRESH:
        reach_desktop_items_refresh(icons->service);
        return false;
    case REACH_DESKTOP_KEY_ENTER:
        reach_desktop_icons_open_selected(icons, out);
        return false;
    case REACH_DESKTOP_KEY_ESCAPE:
        return reach_desktop_icons_clear_selection(icons) != 0;
    case REACH_DESKTOP_KEY_TEXT:
        return reach_desktop_icons_search(icons, (uint16_t)event->x);
    default:
        return false;
    }
}

void reach_desktop_icons_handle_event(void *capsule, const reach_ui_event *event,
                                      reach_capsule_event_result *out)
{
    *out = {};
    auto *icons = static_cast<reach_desktop_icons *>(capsule);
    if (icons == nullptr || !icons->enabled || icons->hidden || reach_desktop_icons_tracking(icons))
    {
        return;
    }
    out->handled = 1;
    out->redraw = reach_desktop_icons_forget_hover(icons);
    if (icons->editing != reach_desktop_icons_none)
    {
        reach_desktop_icons_edit_key(icons, event);
        out->redraw = 1;
    }
    else
    {
        out->redraw |= reach_desktop_icons_press_key(icons, event, &out->action) ? 1 : 0;
    }
    out->relayout = icons->layout_dirty ? 1 : 0;
}

const reach_ui_event_type *reach_desktop_icons_events(size_t *out_count)
{
    static const reach_ui_event_type events[] = {REACH_UI_EVENT_DESKTOP_KEY};
    *out_count = 1;
    return events;
}
