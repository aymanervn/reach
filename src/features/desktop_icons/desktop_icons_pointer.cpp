#include "desktop_icons_internal.h"

#include <algorithm>
#include <cmath>

static bool reach_desktop_icons_hits(const reach_desktop_icons *icons, reach_desktop_cell cell,
                                     float x, float y)
{
    return cell.placed &&
           reach_rect_contains(reach_desktop_icons_highlight_rect(
                                   icons, reach_desktop_icons_cell_rect(icons, cell)),
                               x, y);
}

size_t reach_desktop_icons_index_at(const reach_desktop_icons *icons, float x, float y)
{
    for (size_t index = 0; index < icons->list.size(); ++index)
    {
        if (reach_desktop_icons_hits(icons, icons->list[index].cell, x, y))
        {
            return index;
        }
    }
    return reach_desktop_icons_none;
}

void reach_desktop_icons_select_only(reach_desktop_icons *icons, size_t index)
{
    for (size_t at = 0; at < icons->list.size(); ++at)
    {
        icons->list[at].selected = at == index;
    }
}

int32_t reach_desktop_icons_tracking(const void *capsule)
{
    const auto *icons = static_cast<const reach_desktop_icons *>(capsule);
    return icons != nullptr && icons->gesture != REACH_DESKTOP_ICONS_IDLE;
}

void reach_desktop_icons_stop_gesture(reach_desktop_icons *icons)
{
    reach_draggable_end(&icons->drag, nullptr);
    reach_desktop_icons_leave_external(icons);
    icons->drop_target = reach_desktop_icons_none;
    icons->aim_has_delta = false;
    icons->aim_dx = 0;
    icons->aim_dy = 0;
    icons->aim_due = 0.0;
    icons->aim_shown = false;
    reach_motion_set(&icons->aim_opacity, 0.0f);
    icons->gesture = REACH_DESKTOP_ICONS_IDLE;
    icons->drag_offset = {};
    icons->box = {};
    icons->more.selected = false;
    icons->more_pressed = false;
    icons->more_armed = false;
    icons->open_armed = false;
    icons->menu_armed = false;
}

void reach_desktop_icons_open(const reach_desktop_item &item, reach_capsule_action *out)
{
    out->kind = REACH_FEATURE_ACTION_OPEN_TARGET;
    out->target.display_name = item.name;
    if (item.kind == REACH_DESKTOP_ITEM_RECYCLE_BIN)
    {
        out->target.kind = REACH_FEATURE_TARGET_RECYCLE_BIN;
        return;
    }
    out->target.kind = REACH_FEATURE_TARGET_PATH;
    out->target.path = item.path;
}

static void reach_desktop_icons_press(reach_desktop_icons *icons, const reach_pointer_event *event,
                                      float x, float y)
{
    const size_t index = reach_desktop_icons_index_at(icons, x, y);
    reach_desktop_icons_stop_gesture(icons);
    icons->press_ctrl = (event->modifiers & REACH_UI_EVENT_MODIFIER_CTRL) != 0;
    icons->press_shift = (event->modifiers & REACH_UI_EVENT_MODIFIER_SHIFT) != 0 &&
                         index != reach_desktop_icons_none && icons->anchor < icons->list.size();
    icons->arrival_until = 0.0;
    icons->open_armed = index != reach_desktop_icons_none && index == icons->last_clicked &&
                        event->double_click && !icons->press_ctrl && !icons->press_shift;
    icons->pressed = index;
    for (reach_desktop_icon &icon : icons->list)
    {
        icon.selected_before_press = icon.selected;
    }
    icons->press_was_selected = index != reach_desktop_icons_none && icons->list[index].selected;
    if (!icons->press_ctrl && !icons->press_was_selected)
    {
        reach_desktop_icons_select_only(icons, index);
    }
    if (index != reach_desktop_icons_none)
    {
        icons->list[index].selected = true;
    }
    icons->current = index;
    if (icons->press_shift)
    {
        reach_desktop_icons_select_range(icons, icons->anchor, index);
    }
    else
    {
        icons->anchor = index;
    }
    for (reach_desktop_icon &icon : icons->list)
    {
        icon.selected_before_box = icon.selected;
    }
    icons->more.selected = reach_desktop_icons_hits(icons, icons->more.cell, x, y);
    icons->more_pressed = icons->more.selected;
    icons->more_armed = icons->more_pressed && !event->double_click;
    icons->gesture = icons->more_pressed                 ? REACH_DESKTOP_ICONS_MORE
                     : index != reach_desktop_icons_none ? REACH_DESKTOP_ICONS_PRESS
                                                         : REACH_DESKTOP_ICONS_BOX;
    reach_draggable_begin(&icons->drag, 0, (int32_t)std::lround(x), (int32_t)std::lround(y));
}

static void reach_desktop_icons_stretch_box(reach_desktop_icons *icons, float x, float y)
{
    const float start_x = (float)icons->drag.start_x;
    const float start_y = (float)icons->drag.start_y;
    x = std::clamp(x, 0.0f, icons->bounds.width);
    y = std::clamp(y, 0.0f, icons->bounds.height);
    icons->box = {std::min(start_x, x), std::min(start_y, y), std::fabs(x - start_x),
                  std::fabs(y - start_y)};
    for (reach_desktop_icon &icon : icons->list)
    {
        const reach_rect_f32 rect = reach_desktop_icons_highlight_rect(
            icons, reach_desktop_icons_cell_rect(icons, icon.cell));
        const bool touched = icon.cell.placed && reach_desktop_icons_overlap(rect, icons->box);
        icon.selected = touched || icon.selected_before_box;
    }
}

static bool reach_desktop_icons_track(reach_desktop_icons *icons, float x, float y)
{
    if (icons->gesture == REACH_DESKTOP_ICONS_INTERRUPTED)
    {
        return false;
    }
    if (icons->gesture == REACH_DESKTOP_ICONS_MORE)
    {
        const bool was_over = icons->more_armed;
        icons->more_armed = reach_desktop_icons_hits(icons, icons->more.cell, x, y);
        return icons->more_armed != was_over;
    }
    reach_draggable_update(&icons->drag, (int32_t)std::lround(x), (int32_t)std::lround(y), nullptr);
    if (!reach_draggable_moved(&icons->drag))
    {
        return false;
    }
    if (icons->gesture == REACH_DESKTOP_ICONS_BOX)
    {
        reach_desktop_icons_stretch_box(icons, x, y);
        return true;
    }
    icons->gesture = REACH_DESKTOP_ICONS_DRAG;
    icons->drag_offset = {x - (float)icons->drag.start_x, y - (float)icons->drag.start_y};
    reach_desktop_icons_aim_external(icons, x, y);
    if (icons->external_drop_spot != REACH_DESKTOP_DROP_NONE)
    {
        icons->drop_target = reach_desktop_icons_none;
        icons->aim_has_delta = false;
        icons->aim_due = 0.0;
        icons->aim_shown = false;
        reach_motion_set(&icons->aim_opacity, 0.0f);
        for (reach_desktop_icon &icon : icons->list)
        {
            icon.target = {};
        }
        return true;
    }
    icons->drop_target = reach_desktop_icons_drop_target_at(icons, x, y, true);
    reach_desktop_icons_aim(icons);
    return true;
}

static void reach_desktop_icons_drop(reach_desktop_icons *icons)
{
    bool moved = false;
    for (const reach_desktop_icon &icon : icons->list)
    {
        moved |= icon.target.placed &&
                 (icon.target.column != icon.cell.column || icon.target.row != icon.cell.row);
    }
    if (!moved)
    {
        return;
    }
    reach_desktop_icons_remember_places(icons);
    for (reach_desktop_icon &icon : icons->list)
    {
        if (icon.selected && icon.target.placed)
        {
            icon.home = icon.cell = icon.target;
        }
    }
    reach_desktop_icons_save_places(icons);
}

static void reach_desktop_icons_release(reach_desktop_icons *icons, bool ctrl, float x, float y,
                                        reach_capsule_action *out)
{
    (void)reach_desktop_icons_track(icons, x, y);
    icons->last_clicked = reach_desktop_icons_none;
    out->kind = REACH_FEATURE_ACTION_FOCUS_DESKTOP;
    if (icons->gesture == REACH_DESKTOP_ICONS_MORE)
    {
        if (!icons->more_armed)
        {
            out->kind = REACH_FEATURE_ACTION_NONE;
            return;
        }
        out->kind = REACH_FEATURE_ACTION_OPEN_TARGET;
        out->target.kind = REACH_FEATURE_TARGET_SHELL_LOCATION;
        out->target.path = reinterpret_cast<const uint16_t *>(u"shell:Desktop");
        return;
    }
    if (icons->gesture == REACH_DESKTOP_ICONS_DRAG)
    {
        if (icons->external_drop_spot == REACH_DESKTOP_DROP_RECYCLE_BIN)
        {
            reach_desktop_icons_delete(icons, reach_desktop_icons_selected(icons, false), false);
        }
        else if (icons->drop_target != reach_desktop_icons_none)
        {
            reach_desktop_icons_drop_selection(icons, icons->drop_target, ctrl);
        }
        else if (ctrl && icons->external_drop_spot == REACH_DESKTOP_DROP_NONE)
        {
            reach_desktop_icons_copy_to(icons, reach_desktop_icons_selected(icons, false), x, y);
        }
        else
        {
            reach_desktop_icons_drop(icons);
        }
        icons->pressed = reach_desktop_icons_none;
        return;
    }
    if (icons->gesture != REACH_DESKTOP_ICONS_PRESS ||
        reach_desktop_icons_index_at(icons, x, y) != icons->pressed)
    {
        return;
    }
    if (icons->open_armed)
    {
        reach_desktop_icons_open(icons->list[icons->pressed].item, out);
        reach_desktop_icons_select_only(icons, icons->pressed);
        icons->pressed = reach_desktop_icons_none;
    }
    else if (icons->press_ctrl)
    {
        icons->list[icons->pressed].selected = !icons->press_was_selected;
    }
    else if (!icons->press_shift)
    {
        reach_desktop_icons_select_only(icons, icons->pressed);
        icons->last_clicked = icons->pressed;
    }
}

static void reach_desktop_icons_abandon(reach_desktop_icons *icons)
{
    if (!reach_draggable_moved(&icons->drag) && icons->gesture != REACH_DESKTOP_ICONS_INTERRUPTED)
    {
        for (reach_desktop_icon &icon : icons->list)
        {
            icon.selected = icon.selected_before_press;
        }
    }
    icons->pressed = reach_desktop_icons_none;
    icons->last_clicked = reach_desktop_icons_none;
}

static void reach_desktop_icons_press_other(reach_desktop_icons *icons,
                                            const reach_pointer_event *event, float x, float y,
                                            reach_capsule_pointer_result *out)
{
    out->handled = 1;
    out->redraw = 1;
    if (event->button != REACH_POINTER_BUTTON_SECONDARY || reach_desktop_icons_tracking(icons))
    {
        return;
    }
    const size_t index = reach_desktop_icons_index_at(icons, x, y);
    if (index == reach_desktop_icons_none || !icons->list[index].selected)
    {
        reach_desktop_icons_select_only(icons, index);
    }
    icons->pressed = icons->current = icons->anchor = index;
    icons->last_clicked = reach_desktop_icons_none;
    icons->menu_armed = true;
    out->redraw = 1;
    out->action.kind = REACH_FEATURE_ACTION_FOCUS_DESKTOP;
}

void reach_desktop_icons_handle_pointer(void *capsule, const reach_pointer_event *event,
                                        reach_capsule_pointer_result *out)
{
    if (out == nullptr)
    {
        return;
    }
    *out = {};
    auto *icons = static_cast<reach_desktop_icons *>(capsule);
    if (icons == nullptr || event == nullptr || !icons->enabled)
    {
        return;
    }
    const float x = (float)event->x - icons->bounds.x;
    const float y = (float)event->y - icons->bounds.y;
    const bool primary = event->button == REACH_POINTER_BUTTON_PRIMARY;
    const bool tracking = reach_desktop_icons_tracking(icons) != 0;
    if (icons->hidden && !(tracking && (event->kind == REACH_POINTER_EVENT_UP ||
                                        event->kind == REACH_POINTER_EVENT_CANCEL)))
    {
        return;
    }
    if (event->kind == REACH_POINTER_EVENT_DOWN)
    {
        out->redraw = reach_desktop_icons_forget_hover(icons);
        if (icons->editing != reach_desktop_icons_none)
        {
            if (reach_rect_contains(icons->edit_rect, x, y))
            {
                out->handled = 1;
                out->action.kind = REACH_FEATURE_ACTION_FOCUS_DESKTOP;
                return;
            }
            reach_desktop_icons_end_rename(icons, true);
            out->relayout = 1;
        }
        if (!primary)
        {
            reach_desktop_icons_press_other(icons, event, x, y, out);
            return;
        }
        reach_desktop_icons_press(icons, event, x, y);
        out->capture = 1;
    }
    else if (event->kind == REACH_POINTER_EVENT_UP && icons->menu_armed &&
             event->button == REACH_POINTER_BUTTON_SECONDARY)
    {
        reach_desktop_icons_open_menu(icons, event, x, y);
        out->handled = 1;
        return;
    }
    else if (event->kind == REACH_POINTER_EVENT_CANCEL && !tracking)
    {
        icons->menu_armed = false;
        return;
    }
    else if (event->kind == REACH_POINTER_EVENT_MOVE && tracking)
    {
        out->handled = 1;
        out->redraw = reach_desktop_icons_track(icons, x, y);
        if (reach_desktop_icons_drag_out(icons, event))
        {
            out->capture = -1;
            out->redraw = 1;
            out->sync_pointer_subscriptions = 1;
        }
        return;
    }
    else if (tracking && ((event->kind == REACH_POINTER_EVENT_UP && primary) ||
                          event->kind == REACH_POINTER_EVENT_CANCEL))
    {
        if (event->kind == REACH_POINTER_EVENT_UP)
        {
            reach_desktop_icons_release(
                icons, (event->modifiers & REACH_UI_EVENT_MODIFIER_CTRL) != 0, x, y, &out->action);
        }
        else
        {
            reach_desktop_icons_abandon(icons);
        }
        icons->pressed = reach_desktop_icons_none;
        reach_desktop_icons_stop_gesture(icons);
        out->capture = -1;
    }
    else
    {
        const bool shown = icons->tip_shown;
        reach_desktop_icons_hover(icons, event->kind == REACH_POINTER_EVENT_MOVE
                                             ? reach_desktop_icons_index_at(icons, x, y)
                                             : reach_desktop_icons_none);
        out->redraw = shown && !icons->tip_shown;
        out->handled = out->redraw;
        return;
    }
    out->handled = 1;
    out->redraw = 1;
    out->sync_pointer_subscriptions = 1;
}
