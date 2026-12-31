#include "desktop_icons_internal.h"

#include "reach/core/metrics.h"
#include "reach/core/motion_presets.h"
#include "reach/support/motion.h"

#include <algorithm>
#include <cmath>
#include <iterator>
#include <new>
#include <string>
#include <utility>

static constexpr double reach_desktop_icons_hover_seconds = 0.8;
static constexpr double reach_desktop_icons_retain_seconds = 10.0;

const uint16_t *reach_desktop_icons_icon_ref(const reach_desktop_icons *icons, size_t index)
{
    const reach_desktop_item &item = icons->list[index].item;
    return item.kind == REACH_DESKTOP_ITEM_RECYCLE_BIN ? icons->recycle_bin_snapshot.sample.icon_ref
                                                       : item.path;
}

static std::u16string reach_desktop_icons_key(const reach_desktop_item &item)
{
    std::u16string key(1,
                       static_cast<char16_t>(item.kind == REACH_DESKTOP_ITEM_RECYCLE_BIN ? 1 : 0));
    for (const uint16_t *at = item.path; *at != 0; ++at)
    {
        key.push_back(static_cast<char16_t>(*at == u'/' ? u'\\' : reach_ascii_lower(*at)));
    }
    return key;
}

size_t reach_desktop_icons_find(const std::vector<reach_desktop_icon> &list,
                                const reach_desktop_item &item)
{
    const auto found = std::find_if(list.begin(), list.end(),
                                    [&](const reach_desktop_icon &icon)
                                    {
                                        return icon.item.kind == item.kind &&
                                               (item.kind == REACH_DESKTOP_ITEM_RECYCLE_BIN ||
                                                reach_path_equals(icon.item.path, item.path));
                                    });
    return found == list.end() ? reach_desktop_icons_none
                               : static_cast<size_t>(found - list.begin());
}

void reach_desktop_icons_remember_path(reach_desktop_icon *icon)
{
    icon->previous_path.assign(std::begin(icon->item.path), std::end(icon->item.path));
}

uint64_t reach_desktop_icons_icon_id(const reach_desktop_icons *icons, size_t index)
{
    const int32_t size = reach_desktop_icons_icon_px(icons);
    const uint64_t id = reach_icon_service_lookup(icons->icon_service,
                                                  reach_desktop_icons_icon_ref(icons, index), size);
    const std::vector<uint16_t> &previous = icons->list[index].previous_path;
    return id != 0 || previous.empty()
               ? id
               : reach_icon_service_lookup(icons->icon_service, previous.data(), size);
}

static bool reach_desktop_icons_has_bin(const std::vector<reach_desktop_icon> &list)
{
    return std::any_of(list.begin(), list.end(), [](const reach_desktop_icon &icon)
                       { return icon.item.kind == REACH_DESKTOP_ITEM_RECYCLE_BIN; });
}

static void reach_desktop_icons_note_departed(reach_desktop_icons *icons,
                                              const reach_desktop_icon &icon)
{
    if (icon.item.kind == REACH_DESKTOP_ITEM_RECYCLE_BIN)
    {
        return;
    }
    const size_t earlier = reach_desktop_icons_find(icons->departed, icon.item);
    if (earlier != reach_desktop_icons_none)
    {
        icons->departed.erase(icons->departed.begin() + (ptrdiff_t)earlier);
    }
    else if (icons->departed.size() >= std::max(icons->total, (size_t)1))
    {
        icons->departed.erase(icons->departed.begin());
    }
    icons->departed.push_back(icon);
}

static void reach_desktop_icons_bring_back(reach_desktop_icons *icons, reach_desktop_icon *icon,
                                           const reach_desktop_item &item)
{
    const size_t index = reach_desktop_icons_find(icons->departed, item);
    if (index == reach_desktop_icons_none)
    {
        return;
    }
    const auto departed = icons->departed.begin() + (ptrdiff_t)index;
    icon->home = departed->home;
    icon->saved = departed->saved;
    icon->arriving = departed->saved;
    icons->save_due |= departed->saved;
    icons->departed.erase(departed);
}

static void reach_desktop_icons_forget_unsaved(reach_desktop_icons *icons)
{
    icons->departed.erase(std::remove_if(icons->departed.begin(), icons->departed.end(),
                                         [](const reach_desktop_icon &icon)
                                         { return !icon.saved; }),
                          icons->departed.end());
}

static void reach_desktop_icons_take_items(reach_desktop_icons *icons)
{
    const std::vector<reach_desktop_icon> old = std::move(icons->list);
    size_t *const followed[] = {&icons->pressed,    &icons->last_clicked, &icons->current,
                                &icons->anchor,     &icons->editing,      &icons->hovered,
                                &icons->drop_target};
    size_t old_followed[std::size(followed)] = {};
    std::transform(std::begin(followed), std::end(followed), std::begin(old_followed),
                   [](const size_t *index) { return *index; });
    const size_t old_total = icons->total;
    std::vector<reach_desktop_item> items;
    std::vector<reach_desktop_cell> cells;
    size_t count = 0;
    size_t capacity = std::max(old_total, (size_t)64);
    for (;;)
    {
        items.resize(capacity);
        cells.resize(capacity);
        size_t total = 0;
        count = reach_desktop_items_copy(icons->service, items.data(), cells.data(), items.size(),
                                         &total, &icons->items_generation);
        icons->total = total;
        if (count < items.size() || total <= count)
        {
            break;
        }
        capacity = std::max(total, items.size() * 2);
    }
    items.resize(count);
    cells.resize(count);
    for (size_t index = 0; icons->hide_recycle_bin && index < count;)
    {
        if (items[index].kind == REACH_DESKTOP_ITEM_RECYCLE_BIN)
        {
            items.erase(items.begin() + (ptrdiff_t)index);
            cells.erase(cells.begin() + (ptrdiff_t)index);
            --count;
            --icons->total;
        }
        else
        {
            ++index;
        }
    }
    std::vector<std::pair<std::u16string, size_t>> origin_index;
    origin_index.reserve(old.size());
    for (size_t index = 0; index < old.size(); ++index)
    {
        origin_index.emplace_back(reach_desktop_icons_key(old[index].item), index);
    }
    std::sort(origin_index.begin(), origin_index.end());
    std::vector<size_t> origin(count);
    std::vector<bool> kept(old.size());
    for (size_t index = 0; index < count; ++index)
    {
        const std::u16string key = reach_desktop_icons_key(items[index]);
        const auto found =
            std::lower_bound(origin_index.begin(), origin_index.end(), key,
                             [](const std::pair<std::u16string, size_t> &entry,
                                const std::u16string &needle) { return entry.first < needle; });
        origin[index] = found != origin_index.end() && found->first == key
                            ? found->second
                            : reach_desktop_icons_none;
        if (origin[index] != reach_desktop_icons_none)
        {
            kept[origin[index]] = true;
        }
    }
    if (old_total == old.size() && icons->total == count &&
        std::count(kept.begin(), kept.end(), false) == 1 &&
        std::count(origin.begin(), origin.end(), reach_desktop_icons_none) == 1)
    {
        const auto appeared = std::find(origin.begin(), origin.end(), reach_desktop_icons_none);
        const auto gone =
            static_cast<size_t>(std::find(kept.begin(), kept.end(), false) - kept.begin());
        if (items[(size_t)(appeared - origin.begin())].kind == old[gone].item.kind)
        {
            *appeared = gone;
            kept[gone] = true;
        }
    }
    for (size_t index = 0; index < old.size(); ++index)
    {
        if (!kept[index])
        {
            reach_desktop_icons_note_departed(icons, old[index]);
        }
    }
    icons->list.assign(count, {});
    for (size_t *index : followed)
    {
        *index = reach_desktop_icons_none;
    }
    const bool arrives = reach_motion_now_seconds() < icons->arrival_until;
    for (size_t index = 0; index < count; ++index)
    {
        reach_desktop_icon &icon = icons->list[index];
        if (origin[index] == reach_desktop_icons_none)
        {
            icon.home = cells[index];
            icon.saved = cells[index].placed != 0;
            if (!icon.saved)
            {
                reach_desktop_icons_bring_back(icons, &icon, items[index]);
            }
            if (arrives && !icon.saved && !icon.arriving)
            {
                icon.home = icons->arrival;
                icon.arriving = true;
                icons->save_due = true;
            }
        }
        else
        {
            icon = old[origin[index]];
            const bool same = items[index].kind == REACH_DESKTOP_ITEM_RECYCLE_BIN ||
                              reach_path_equals(icon.item.path, items[index].path);
            if (!same)
            {
                reach_desktop_icons_remember_path(&icon);
            }
            icon.rename_pending = false;
            icon.selected = icon.selected && same;
            icon.leaving = icon.leaving && same;
            icon.label.measured =
                icon.label.measured && reach_utf16_equal(icon.item.name, items[index].name);
            for (size_t at = 0; at < std::size(followed); ++at)
            {
                if (same && origin[index] == old_followed[at])
                {
                    *followed[at] = index;
                }
            }
        }
        icon.item = items[index];
    }
    if (reach_desktop_icons_has_bin(icons->list) != reach_desktop_icons_has_bin(old))
    {
        reach_desktop_icons_forget_unsaved(icons);
        for (reach_desktop_icon &icon : icons->list)
        {
            icon.cell = {};
            if (!icon.saved && !icon.arriving)
            {
                icon.home = {};
            }
        }
    }
    icons->tip_shown = icons->tip_shown && icons->hovered != reach_desktop_icons_none;
    reach_desktop_icons_adopt_created(icons);
}

static bool reach_desktop_icons_refresh(reach_desktop_icons *icons)
{
    bool changed = false;
    if (!reach_desktop_icons_tracking(icons) &&
        reach_desktop_items_generation(icons->service) != icons->items_generation)
    {
        reach_desktop_icons_take_items(icons);
        changed = true;
    }
    const uint32_t bin_generation = icons->recycle_bin_snapshot.generation;
    reach_recycle_bin_snapshot_take(icons->recycle_bin, &icons->recycle_bin_snapshot);
    changed |= icons->recycle_bin_snapshot.generation != bin_generation;
    icons->layout_dirty |= changed;
    return changed;
}

static void reach_desktop_icons_reset(void *capsule)
{
    auto *icons = static_cast<reach_desktop_icons *>(capsule);
    if (icons != nullptr)
    {
        (void)reach_desktop_icons_set_enabled(icons, 0);
    }
}

void reach_desktop_icons_report_failure(reach_desktop_icons *icons, reach_item_menu_action action)
{
    if (icons->routes.menu_failed != nullptr)
    {
        icons->routes.menu_failed(icons->routes.user, action);
    }
}

static bool reach_desktop_icons_external_waits(const reach_desktop_icons *icons)
{
    return icons->external_drop_told && icons->gesture == REACH_DESKTOP_ICONS_INTERRUPTED;
}

static bool reach_desktop_icons_waits_to_show(const reach_desktop_icons *icons)
{
    return !reach_desktop_icons_tracking(icons) &&
           !reach_item_menu_service_is_changing_files(icons->item_menu) &&
           std::any_of(icons->list.begin(), icons->list.end(),
                       [](const reach_desktop_icon &icon) { return icon.leaving; });
}

static bool reach_desktop_icons_show_kept(reach_desktop_icons *icons)
{
    if (!reach_desktop_icons_waits_to_show(icons) ||
        reach_motion_now_seconds() < icons->leaving_until)
    {
        return false;
    }
    for (reach_desktop_icon &icon : icons->list)
    {
        icon.leaving = false;
    }
    icons->layout_dirty = true;
    return true;
}

static void reach_desktop_icons_tick(void *capsule, double, reach_feature_tick_result *out)
{
    auto *icons = static_cast<reach_desktop_icons *>(capsule);
    if (icons == nullptr || out == nullptr)
    {
        return;
    }
    if (reach_desktop_icons_external_waits(icons))
    {
        reach_desktop_icons_leave_external(icons);
    }
    reach_item_menu_action failed = REACH_ITEM_MENU_ACTION_OPEN;
    if (reach_item_menu_service_take_failure(icons->item_menu, &failed))
    {
        reach_desktop_icons_report_failure(icons, failed);
        icons->items_generation = 0;
        icons->created_until = 0.0;
        icons->undo_due = false;
    }
    bool changed = reach_desktop_icons_take_replies(icons);
    changed |= reach_desktop_icons_take_drops(icons);
    if (icons->undo_due && !reach_item_menu_service_is_changing_files(icons->item_menu))
    {
        reach_desktop_icons_undo_last(icons);
        changed = true;
    }
    if (icons->paste_due > 0.0 && reach_motion_now_seconds() >= icons->paste_due)
    {
        reach_desktop_icons_paste_text(icons);
        changed = true;
    }
    if (icons->hover_due > 0.0 && reach_motion_now_seconds() >= icons->hover_due)
    {
        icons->hover_due = 0.0;
        icons->tip_shown = icons->hovered < icons->list.size();
        icons->layout_dirty = true;
        changed = true;
    }
    if (icons->gesture == REACH_DESKTOP_ICONS_DRAG && icons->aim_due > 0.0 &&
        reach_motion_now_seconds() >= icons->aim_due)
    {
        icons->aim_due = 0.0;
        icons->aim_shown = true;
        reach_motion_animate_spec_to_at(&icons->aim_opacity, 1.0f,
                                        reach_motion_preset_spec(REACH_MOTION_PRESET_FADE_IN),
                                        reach_motion_now_seconds());
        out->redraw = 1;
    }
    if (icons->enabled)
    {
        changed |= reach_desktop_icons_refresh(icons);
        changed |= reach_desktop_icons_show_kept(icons);
    }
    if (icons->enabled && changed)
    {
        out->relayout = 1;
        out->redraw = 1;
    }
}

int32_t reach_desktop_icons_clear_selection(reach_desktop_icons *icons)
{
    int32_t changed = 0;
    if (!reach_desktop_icons_tracking(icons))
    {
        for (reach_desktop_icon &icon : icons->list)
        {
            changed |= icon.selected ? 1 : 0;
            icon.selected = false;
        }
    }
    return changed;
}

int32_t reach_desktop_icons_leave(reach_desktop_icons *icons)
{
    if (icons == nullptr)
    {
        return 0;
    }
    const bool editing = icons->editing != reach_desktop_icons_none;
    reach_desktop_icons_end_rename(icons, true);
    return reach_desktop_icons_clear_selection(icons) || editing;
}

int32_t reach_desktop_icons_forget_hover(reach_desktop_icons *icons)
{
    const int32_t shown = icons->tip_shown;
    icons->hovered = reach_desktop_icons_none;
    icons->hover_due = 0.0;
    icons->tip_shown = false;
    return shown;
}

void reach_desktop_icons_hover(reach_desktop_icons *icons, size_t index)
{
    if (index == icons->hovered)
    {
        return;
    }
    (void)reach_desktop_icons_forget_hover(icons);
    if (index != reach_desktop_icons_none && icons->editing == reach_desktop_icons_none &&
        icons->list[index].item.kind != REACH_DESKTOP_ITEM_RECYCLE_BIN)
    {
        icons->hovered = index;
        icons->hover_due = reach_motion_now_seconds() + reach_desktop_icons_hover_seconds;
    }
}

static int32_t reach_desktop_icons_wants_pointer_move(const void *capsule)
{
    const auto *icons = static_cast<const reach_desktop_icons *>(capsule);
    return icons != nullptr && icons->enabled && !icons->hidden;
}

static int32_t reach_desktop_icons_is_open(const void *capsule)
{
    const auto *icons = static_cast<const reach_desktop_icons *>(capsule);
    return icons != nullptr && icons->enabled;
}

static void reach_desktop_icons_geometry(const void *capsule, reach_feature_surface_geometry *out)
{
    const auto *icons = static_cast<const reach_desktop_icons *>(capsule);
    if (icons == nullptr || out == nullptr)
    {
        return;
    }
    *out = {};
    out->visible_bounds = icons->bounds;
    out->envelope_bounds = icons->bounds;
    double deadline = reach_desktop_icons_external_waits(icons) ? reach_motion_now_seconds() : 0.0;
    for (const double due : {icons->aim_due, icons->paste_due, icons->hover_due})
    {
        if (due > 0.0 && (deadline <= 0.0 || due < deadline))
        {
            deadline = due;
        }
    }
    if (reach_desktop_icons_waits_to_show(icons))
    {
        const double due = std::max(icons->leaving_until, reach_motion_now_seconds());
        deadline = deadline > 0.0 ? std::min(deadline, due) : due;
    }
    out->deadline_seconds = deadline;
}

static size_t reach_desktop_icons_input_regions(const void *capsule, reach_rect_f32 *out_regions,
                                                size_t max_regions)
{
    const auto *icons = static_cast<const reach_desktop_icons *>(capsule);
    if (icons == nullptr || out_regions == nullptr || max_regions == 0 || !icons->enabled)
    {
        return 0;
    }
    out_regions[0] = {0.0f, 0.0f, icons->bounds.width, icons->bounds.height};
    return 1;
}

static size_t reach_desktop_icons_input_regions_at(const void *capsule, double,
                                                   reach_rect_f32 *out_regions, size_t max_regions)
{
    return reach_desktop_icons_input_regions(capsule, out_regions, max_regions);
}

const reach_feature_capsule_ops *reach_desktop_icons_capsule_ops(void)
{
    static const reach_feature_capsule_ops ops = []
    {
        reach_feature_capsule_ops value = {};
        value.reset = reach_desktop_icons_reset;
        value.tick = reach_desktop_icons_tick;
        value.is_open = reach_desktop_icons_is_open;
        value.wants_pointer_move = reach_desktop_icons_wants_pointer_move;
        value.handle_pointer = reach_desktop_icons_handle_pointer;
        value.handle_event = reach_desktop_icons_handle_event;
        value.pointer_sequence_active = reach_desktop_icons_tracking;
        value.pointer_capture_active = reach_desktop_icons_tracking;
        value.input_regions = reach_desktop_icons_input_regions;
        value.input_regions_at = reach_desktop_icons_input_regions_at;
        value.surface_geometry = reach_desktop_icons_geometry;
        return value;
    }();
    return &ops;
}

reach_result reach_desktop_icons_create(reach_desktop_icons **out_icons)
{
    if (out_icons == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }
    *out_icons = new (std::nothrow) reach_desktop_icons();
    if (*out_icons == nullptr)
    {
        return REACH_ERROR;
    }
    reach_draggable_init(&(*out_icons)->drag);
    reach_motion_set(&(*out_icons)->presence, 1.0f);
    reach_motion_set(&(*out_icons)->aim_opacity, 0.0f);
    (*out_icons)->icon_size = REACH_CONFIG_DESKTOP_ICON_SIZE_MEDIUM;
    (*out_icons)->pressed = reach_desktop_icons_none;
    (*out_icons)->last_clicked = reach_desktop_icons_none;
    (*out_icons)->current = reach_desktop_icons_none;
    (*out_icons)->anchor = reach_desktop_icons_none;
    (*out_icons)->editing = reach_desktop_icons_none;
    (*out_icons)->hovered = reach_desktop_icons_none;
    (*out_icons)->drop_target = reach_desktop_icons_none;
    return REACH_OK;
}

void reach_desktop_icons_destroy(reach_desktop_icons *icons)
{
    delete icons;
}

void reach_desktop_icons_attach_services(reach_desktop_icons *icons, reach_desktop_items *items,
                                         reach_item_menu_service *item_menu,
                                         reach_recycle_bin *recycle_bin,
                                         reach_icon_service *icon_service)
{
    if (icons == nullptr)
    {
        return;
    }
    if (items == nullptr)
    {
        (void)reach_desktop_icons_set_enabled(icons, 0);
        icons->undo.clear();
        icons->pending_size_restore = false;
        icons->pending_size_places.clear();
        icons->menu_items.clear();
        icons->saving_targets.clear();
        icons->known.clear();
    }
    icons->service = items;
    icons->item_menu = item_menu;
    icons->recycle_bin = recycle_bin;
    icons->icon_service = icon_service;
    reach_desktop_items_set_active(items, icons->enabled);
    reach_recycle_bin_set_viewed(recycle_bin, REACH_RECYCLE_BIN_VIEWER_DESKTOP, icons->enabled);
}

void reach_desktop_icons_set_routes(reach_desktop_icons *icons,
                                    const reach_desktop_icons_routes *routes)
{
    if (icons != nullptr)
    {
        icons->routes = routes != nullptr ? *routes : reach_desktop_icons_routes{};
    }
}

static void reach_desktop_icons_update_accepting(reach_desktop_icons *icons)
{
    reach_item_drag_service_set_accepting(icons->item_drag, icons->enabled && !icons->hidden);
}

int32_t reach_desktop_icons_set_enabled(reach_desktop_icons *icons, int32_t enabled)
{
    if (icons->enabled == (enabled ? 1 : 0))
    {
        return 0;
    }
    icons->enabled = enabled ? 1 : 0;
    reach_desktop_icons_update_accepting(icons);
    reach_desktop_items_set_active(icons->service, icons->enabled);
    reach_recycle_bin_set_viewed(icons->recycle_bin, REACH_RECYCLE_BIN_VIEWER_DESKTOP,
                                 icons->enabled);
    reach_desktop_icons_stop_gesture(icons);
    icons->list.clear();
    icons->departed.clear();
    icons->total = 0;
    icons->more = {};
    icons->items_generation = 0;
    icons->pressed = reach_desktop_icons_none;
    icons->last_clicked = reach_desktop_icons_none;
    icons->current = reach_desktop_icons_none;
    icons->anchor = reach_desktop_icons_none;
    icons->editing = reach_desktop_icons_none;
    icons->undo.clear();
    icons->pending_size_restore = false;
    icons->pending_size_places.clear();
    icons->created_until = 0.0;
    icons->created_name = nullptr;
    icons->known.clear();
    icons->search.clear();
    icons->searched_at = 0.0;
    icons->menu_items.clear();
    icons->saving_targets.clear();
    icons->save_due = false;
    icons->refill_due = false;
    icons->undo_due = false;
    icons->paste_due = 0.0;
    icons->paste_until = 0.0;
    icons->leaving_until = 0.0;
    icons->arrival_until = 0.0;
    (void)reach_desktop_icons_forget_hover(icons);
    icons->layout_dirty = true;
    return 1;
}

int32_t reach_desktop_icons_set_hide_recycle_bin(reach_desktop_icons *icons, int32_t has_bin)
{
    if (icons->hide_recycle_bin == (has_bin ? 1 : 0))
    {
        return 0;
    }
    icons->hide_recycle_bin = has_bin ? 1 : 0;
    auto &undo = icons->undo;
    undo.erase(std::remove_if(undo.begin(), undo.end(), [](const reach_desktop_undo &step)
                              { return step.kind == REACH_DESKTOP_UNDO_PLACES; }),
               undo.end());
    icons->items_generation = 0;
    return icons->enabled;
}

void reach_desktop_icons_attach_item_drag(reach_desktop_icons *icons,
                                          reach_item_drag_service *item_drag)
{
    if (icons != nullptr)
    {
        icons->item_drag = item_drag;
    }
}

void reach_desktop_icons_bind_size_writer(reach_desktop_icons *icons,
                                          reach_desktop_icon_size_writer writer)
{
    if (icons != nullptr)
    {
        icons->size_writer = writer;
    }
}

void reach_desktop_icons_bind_side_writer(reach_desktop_icons *icons,
                                          reach_desktop_icon_side_writer writer)
{
    if (icons != nullptr)
    {
        icons->side_writer = writer;
    }
}

int32_t reach_desktop_icons_set_hidden(reach_desktop_icons *icons, int32_t hidden)
{
    if (icons == nullptr || icons->hidden == (hidden != 0))
    {
        return 0;
    }
    reach_desktop_icons_end_rename(icons, true);
    reach_desktop_icons_stop_gesture(icons);
    icons->menu_armed = false;
    (void)reach_desktop_icons_forget_hover(icons);
    icons->hidden = hidden != 0;
    reach_desktop_icons_update_accepting(icons);
    reach_motion_animate_spec_to_at(&icons->presence, icons->hidden ? 0.0f : 1.0f,
                                    reach_motion_preset_spec(icons->hidden
                                                                 ? REACH_MOTION_PRESET_FADE_OUT
                                                                 : REACH_MOTION_PRESET_FADE_IN),
                                    reach_motion_now_seconds());
    return icons->enabled;
}

int32_t reach_desktop_icons_set_obstacles(reach_desktop_icons *icons,
                                          const reach_rect_f32 *obstacles, size_t count)
{
    if (icons == nullptr || (obstacles == nullptr && count > 0))
    {
        return 0;
    }
    if (std::equal(icons->obstacles.begin(), icons->obstacles.end(), obstacles, obstacles + count,
                   [](const reach_rect_f32 &a, const reach_rect_f32 &b)
                   { return reach_rect_equal(a, b) != 0; }))
    {
        return 0;
    }
    icons->obstacles.assign(obstacles, obstacles + count);
    reach_desktop_icons_forget_unsaved(icons);
    for (reach_desktop_icon &icon : icons->list)
    {
        if (!icon.saved && !icon.arriving)
        {
            icon.home = {};
        }
    }
    icons->layout_dirty = true;
    return icons->enabled;
}

static void reach_desktop_icons_forget_labels(reach_desktop_icons *icons)
{
    icons->more.label.measured = false;
    for (reach_desktop_icon &icon : icons->list)
    {
        icon.label.measured = false;
    }
}

static void reach_desktop_icons_measure_grid(reach_desktop_icons *icons)
{
    const float scale = icons->scale;
    const reach_desktop_icon_metrics metrics = reach_desktop_icons_metrics(icons);
    const float base_width = std::round(metrics.cell_width * scale);
    const float base_height = std::round(metrics.cell_height * scale);
    const float edge = REACH_DESKTOP_EDGE_INSET * scale;
    const reach_rect_f32 available = reach_desktop_available_rect(icons->bounds, scale);
    const reach_rect_f32 area = {available.x + edge, available.y + edge,
                                 fmaxf(0.0f, available.width - 2.0f * edge),
                                 fmaxf(0.0f, available.height - 2.0f * edge)};
    const int32_t rows =
        area.height < base_height
            ? 0
            : std::clamp((int32_t)(area.height / base_height), 1, REACH_DESKTOP_CELL_LIMIT);
    const int32_t columns = area.width < base_width ? 0
                                                    : std::clamp((int32_t)(area.width / base_width),
                                                                 1, REACH_DESKTOP_CELL_LIMIT);
    icons->cell_width =
        columns > 0 ? std::min(area.width / (float)columns, base_width * 1.35f) : base_width;
    icons->cell_height =
        rows > 0 ? std::min(area.height / (float)rows, base_height * 1.35f) : base_height;
    icons->grid_origin = {
        icons->align_left ? std::round(area.x)
                          : std::round(area.x + area.width - (float)columns * icons->cell_width),
        std::round(area.y)};
    if (rows == icons->rows && columns == icons->columns)
    {
        return;
    }
    icons->rows = rows;
    icons->columns = columns;
    reach_desktop_icons_forget_unsaved(icons);
    for (reach_desktop_icon &icon : icons->list)
    {
        icon.cell = {};
        if (!icon.saved && !icon.arriving)
        {
            icon.home = {};
        }
    }
}

static void reach_desktop_icons_refill(reach_desktop_icons *icons)
{
    std::vector<size_t> order(icons->list.size());
    for (size_t index = 0; index < order.size(); ++index)
    {
        order[index] = index;
    }
    std::stable_sort(order.begin(), order.end(),
                     [&](size_t left, size_t right)
                     {
                         const reach_desktop_cell a = icons->list[left].cell;
                         const reach_desktop_cell b = icons->list[right].cell;
                         if (!a.placed || !b.placed)
                         {
                             return a.placed > b.placed;
                         }
                         return a.column != b.column ? a.column < b.column : a.row < b.row;
                     });
    reach_desktop_icons_measure_grid(icons);
    icons->more.cell = {};
    reach_desktop_icons_line_up(icons, order);
    icons->save_due = true;
}

int32_t reach_desktop_icons_set_icon_size(reach_desktop_icons *icons, int32_t size)
{
    if (icons->icon_size == size)
    {
        return 0;
    }
    icons->icon_size = size;
    icons->metrics_dirty = true;
    if (std::exchange(icons->refill_due, false) && icons->scale > 0.0f)
    {
        reach_desktop_icons_refill(icons);
    }
    if (icons->pending_size_restore)
    {
        const bool matches = size == icons->pending_size_target;
        const std::vector<reach_desktop_placement> places = std::move(icons->pending_size_places);
        icons->pending_size_restore = false;
        icons->pending_size_target = 0;
        icons->pending_size_places.clear();
        if (matches)
        {
            reach_desktop_icons_restore_places(icons, places);
        }
    }
    icons->layout_dirty = true;
    return icons->enabled;
}

int32_t reach_desktop_icons_set_side(reach_desktop_icons *icons,
                                     reach_config_desktop_icons_side side)
{
    const bool align_left = side == REACH_CONFIG_DESKTOP_ICONS_SIDE_LEFT;
    if (icons->align_left == align_left)
    {
        return 0;
    }
    icons->align_left = align_left;
    icons->metrics_dirty = true;
    icons->layout_dirty = true;
    return icons->enabled;
}

int32_t reach_desktop_icons_set_bundled_font(reach_desktop_icons *icons, int32_t bundled_font)
{
    if (icons->bundled_font == bundled_font)
    {
        return 0;
    }
    icons->bundled_font = bundled_font;
    reach_desktop_icons_forget_labels(icons);
    icons->layout_dirty = true;
    return icons->enabled;
}

void reach_desktop_icons_retain(reach_desktop_icons *icons)
{
    const double now = reach_motion_now_seconds();
    if (now - icons->icons_retained_at < reach_desktop_icons_retain_seconds)
    {
        return;
    }
    icons->icons_retained_at = now;
    for (size_t index = 0; index < icons->list.size(); ++index)
    {
        reach_icon_service_touch(icons->icon_service, reach_desktop_icons_icon_ref(icons, index),
                                 reach_desktop_icons_icon_px(icons));
    }
}

int32_t reach_desktop_icons_arrange(reach_desktop_icons *icons, reach_rect_f32 monitor,
                                    float dpi_scale, const reach_text_measure_port *text_measure)
{
    if (icons == nullptr)
    {
        return 0;
    }
    const float scale = dpi_scale > 0.0f ? dpi_scale : 1.0f;
    const bool resized = !reach_rect_equal(icons->bounds, monitor) || icons->scale != scale;
    const bool remeasured = icons->metrics_dirty;
    if (!icons->layout_dirty && !resized && !remeasured)
    {
        return 0;
    }
    icons->layout_dirty = false;
    if (resized)
    {
        if (reach_desktop_icons_tracking(icons))
        {
            const bool external_told = std::exchange(icons->external_drop_told, false);
            reach_desktop_icons_stop_gesture(icons);
            icons->external_drop_told = external_told;
            icons->gesture = REACH_DESKTOP_ICONS_INTERRUPTED;
        }
        icons->bounds = monitor;
        icons->scale = scale;
    }
    if (resized || remeasured)
    {
        icons->metrics_dirty = false;
        reach_desktop_icons_forget_labels(icons);
        reach_desktop_icons_measure_grid(icons);
    }
    reach_desktop_icons_place(icons);
    if (std::exchange(icons->save_due, false))
    {
        reach_desktop_icons_save_places(icons);
    }
    if (icons->gesture == REACH_DESKTOP_ICONS_DRAG &&
        icons->external_drop_spot == REACH_DESKTOP_DROP_NONE)
    {
        reach_desktop_icons_aim(icons);
    }
    if (icons->more.cell.placed && !icons->more.label.measured)
    {
        icons->more.label =
            reach_desktop_icons_wrap(icons, text_measure, icons->more.item.name, false);
    }
    for (size_t index = 0; index < icons->list.size(); ++index)
    {
        reach_desktop_icon &icon = icons->list[index];
        if (!icon.cell.placed)
        {
            icon.selected = false;
            continue;
        }
        if (!icon.label.measured)
        {
            icon.label = reach_desktop_icons_wrap(icons, text_measure, icon.item.name,
                                                  !icon.item.folder &&
                                                      icon.item.kind == REACH_DESKTOP_ITEM_FILE);
        }
        if (!icon.rename_pending)
        {
            reach_icon_service_prefetch(icons->icon_service,
                                        reach_desktop_icons_icon_ref(icons, index),
                                        reach_desktop_icons_icon_px(icons));
        }
    }
    reach_desktop_icons_arrange_overlays(icons, text_measure);
    return 1;
}
