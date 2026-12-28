#include "window_layout_internal.h"
#include "../app_control_internal.h"

#include <algorithm>
#include <memory>
#include <new>
#include <utility>

static const int32_t REACH_WINDOW_LAYOUT_TOLERANCE = 2;
static const int32_t REACH_WINDOW_LAYOUT_SAME_SIDE_TOLERANCE = 8;
static const uint32_t REACH_WINDOW_LAYOUT_MAX_ATTEMPTS = 3;

struct reach_window_layout_plan
{
    reach_window_layout_entry *join;
    reach_snap_layout layout;
    reach_rect_i32 bounds;
    reach_window_id occupant;
    reach_window_layout_entry *occupant_group;
    uint32_t occupant_spot;
    int32_t occupant_free;
    reach_rect_i32 occupant_bounds;
};

void reach_window_layout_changed(reach_window_layout *service)
{
    ++service->generation;
}

static reach_rect_i32 reach_window_layout_rect(reach_rect_f32 rect)
{
    return {(int32_t)rect.x, (int32_t)rect.y, (int32_t)(rect.x + rect.width),
            (int32_t)(rect.y + rect.height)};
}

static reach_window_layout_entry *reach_window_layout_find(reach_window_layout *service,
                                                           uint32_t id)
{
    for (reach_window_layout_entry &entry : service->groups)
    {
        if (entry.group.id == id)
        {
            return &entry;
        }
    }
    return nullptr;
}

reach_window_layout_entry *reach_window_layout_find_member(reach_window_layout *service,
                                                           reach_window_id window,
                                                           uint32_t *out_spot)
{
    for (reach_window_layout_entry &entry : service->groups)
    {
        for (uint32_t spot = 0; window != 0 && spot < REACH_SNAP_LAYOUT_MAX_SPOTS; ++spot)
        {
            if (entry.group.members[spot] == window)
            {
                if (out_spot != nullptr)
                {
                    *out_spot = spot;
                }
                return &entry;
            }
        }
    }
    return nullptr;
}

static size_t reach_window_layout_member_count(const reach_window_layout_group *group)
{
    size_t count = 0;
    for (reach_window_id member : group->members)
    {
        count += member != 0;
    }
    return count;
}

static const reach_window_layout_limits *
reach_window_layout_find_limits(const reach_window_layout *service, reach_window_id window)
{
    for (const reach_window_layout_limits &limits : service->limits)
    {
        if (limits.window == window)
        {
            return &limits;
        }
    }
    return nullptr;
}

static int32_t reach_window_layout_window_dpi(const reach_window_layout *service,
                                              reach_window_id window)
{
    reach_rect_f32 frame = {};
    if (reach_app_control_window_frame_bounds(service->apps, window, &frame) != REACH_OK)
    {
        return 0;
    }
    const reach_monitor_info *monitor = reach_window_layout_monitor_at(
        service, (int32_t)(frame.x + frame.width * 0.5f), (int32_t)(frame.y + frame.height * 0.5f));
    return monitor != nullptr ? monitor->dpi_x : 0;
}

static void reach_window_layout_note_limits(reach_window_layout *service, reach_window_id window,
                                            reach_snap_size minimum, int32_t resizable)
{
    int32_t dpi = reach_window_layout_window_dpi(service, window);
    for (reach_window_layout_limits &limits : service->limits)
    {
        if (limits.window == window)
        {
            limits.dpi = dpi;
            limits.minimum = minimum;
            limits.resizable = resizable;
            return;
        }
    }
    service->limits.push_back({window, dpi, minimum, resizable});
}

static reach_snap_size reach_window_layout_minimum(const reach_window_layout *service,
                                                   reach_window_id window, int32_t dpi)
{
    const reach_window_layout_limits *limits = reach_window_layout_find_limits(service, window);
    if (limits == nullptr)
    {
        return {};
    }
    reach_snap_size minimum = limits->minimum;
    if (limits->dpi > 0 && dpi > 0 && dpi != limits->dpi)
    {
        minimum.width = (int32_t)((int64_t)minimum.width * dpi / limits->dpi);
        minimum.height = (int32_t)((int64_t)minimum.height * dpi / limits->dpi);
    }
    return minimum;
}

static void reach_window_layout_spot_minimums(const reach_window_layout *service,
                                              const reach_window_layout_group *group,
                                              reach_snap_size *out_minimums)
{
    const reach_monitor_info *monitor = reach_window_layout_monitor(service, group->monitor);
    for (uint32_t spot = 0; spot < REACH_SNAP_LAYOUT_MAX_SPOTS; ++spot)
    {
        out_minimums[spot] = {};
        if (monitor != nullptr && group->members[spot] != 0)
        {
            out_minimums[spot] =
                reach_window_layout_minimum(service, group->members[spot], monitor->dpi_x);
        }
    }
}

static void reach_window_layout_forget_own(reach_window_layout *service, reach_window_id window)
{
    for (size_t index = 0; index < service->own.size(); ++index)
    {
        if (service->own[index].window == window)
        {
            service->own.erase(service->own.begin() + index);
            return;
        }
    }
}

void reach_window_layout_drop_empty(reach_window_layout *service)
{
    for (size_t index = 0; index < service->groups.size();)
    {
        const reach_window_layout_group *group = &service->groups[index].group;
        if (reach_window_layout_member_count(group) > 0)
        {
            ++index;
            continue;
        }
        if (service->fill_open && service->fill.group == group->id)
        {
            service->fill_open = 0;
        }
        if (service->edge.active && service->edge.group == group->id)
        {
            service->edge.active = 0;
        }
        service->groups.erase(service->groups.begin() + index);
        reach_window_layout_changed(service);
    }
}

void reach_window_layout_leave(reach_window_layout *service, reach_window_id window)
{
    uint32_t spot = 0;
    reach_window_layout_entry *entry = reach_window_layout_find_member(service, window, &spot);
    if (entry == nullptr)
    {
        return;
    }
    entry->group.members[spot] = 0;
    entry->home_monitor = 0;
    reach_window_layout_changed(service);
}

static void reach_window_layout_raise(reach_window_layout *service, uint32_t id)
{
    for (size_t index = 0; index + 1 < service->groups.size(); ++index)
    {
        if (service->groups[index].group.id == id)
        {
            reach_window_layout_entry entry = service->groups[index];
            service->groups.erase(service->groups.begin() + index);
            service->groups.push_back(entry);
            reach_window_layout_changed(service);
            return;
        }
    }
}

static int32_t reach_window_layout_covers(const reach_window_layout *service,
                                          reach_window_id window, reach_rect_i32 bounds)
{
    const reach_window_snapshot *snapshot =
        reach_window_tracking_window_by_id(service->windows, window);
    reach_rect_f32 frame = {};
    if (snapshot == nullptr || !snapshot->visible || snapshot->minimized ||
        snapshot->behind_desktop ||
        !reach_window_tracking_window_in_active_workspace(service->windows, snapshot) ||
        reach_app_control_window_frame_bounds(service->apps, window, &frame) != REACH_OK)
    {
        return 0;
    }
    reach_rect_i32 cover = reach_window_layout_rect(frame);
    cover.left = cover.left > bounds.left ? cover.left : bounds.left;
    cover.top = cover.top > bounds.top ? cover.top : bounds.top;
    cover.right = cover.right < bounds.right ? cover.right : bounds.right;
    cover.bottom = cover.bottom < bounds.bottom ? cover.bottom : bounds.bottom;
    if (reach_rect_i32_empty(cover))
    {
        return 0;
    }
    int64_t covered = (int64_t)reach_rect_i32_width(cover) * reach_rect_i32_height(cover);
    int64_t whole = (int64_t)reach_rect_i32_width(bounds) * reach_rect_i32_height(bounds);
    return covered * 2 > whole;
}

static int32_t reach_window_layout_in_view(const reach_window_layout *service,
                                           const reach_window_layout_group *group,
                                           reach_window_id except)
{
    const uintptr_t *history = reach_window_tracking_focus_history(service->windows);
    size_t history_count = reach_window_tracking_focus_history_count(service->windows);
    uintptr_t foreground = reach_window_tracking_foreground(service->windows);
    for (uint32_t spot = 0; spot < REACH_SNAP_LAYOUT_MAX_SPOTS; ++spot)
    {
        reach_window_id member = group->members[spot];
        const reach_window_snapshot *snapshot =
            member != 0 ? reach_window_tracking_window_by_id(service->windows, member) : nullptr;
        reach_rect_i32 bounds = {};
        if (member == except || snapshot == nullptr || snapshot->minimized ||
            reach_window_layout_member_bounds(service, group->id, spot, &bounds) != REACH_OK)
        {
            continue;
        }
        int32_t covered = 0;
        for (size_t rank = 0; rank <= history_count && !covered; ++rank)
        {
            reach_window_id window = rank == 0 ? foreground : history[rank - 1];
            int32_t is_member = 0;
            for (reach_window_id other : group->members)
            {
                is_member |= other != 0 && other == window;
            }
            if (window == member)
            {
                break;
            }
            if (window != 0 && window != except && !is_member)
            {
                covered = reach_window_layout_covers(service, window, bounds);
            }
        }
        if (!covered)
        {
            return 1;
        }
    }
    return 0;
}

static reach_window_layout_entry *
reach_window_layout_find_current(const reach_window_layout *service, uint32_t monitor,
                                 reach_window_id except)
{
    reach_workspace_id workspace = reach_window_tracking_active_workspace(service->windows);
    std::vector<reach_window_layout_entry> &groups =
        const_cast<reach_window_layout *>(service)->groups;
    for (size_t index = groups.size(); index > 0; --index)
    {
        reach_window_layout_entry *entry = &groups[index - 1];
        if (entry->group.monitor == monitor && entry->group.workspace == workspace &&
            reach_window_layout_in_view(service, &entry->group, except))
        {
            return entry;
        }
    }
    return nullptr;
}

void reach_window_layout_track_request(reach_window_layout *service, uint64_t id,
                                       reach_window_layout_request_kind kind, uint32_t group,
                                       uint32_t attempt, int32_t offer_fill,
                                       const reach_window_id *windows, size_t count)
{
    reach_window_layout_request request = {};
    request.id = id;
    request.kind = kind;
    request.group = group;
    request.attempt = attempt;
    request.offer_fill = offer_fill;
    request.windows.assign(windows, windows + count);
    if (kind == REACH_WINDOW_LAYOUT_REQUEST_PLACE)
    {
        for (reach_window_layout_request &pending : service->requests)
        {
            if (pending.kind != REACH_WINDOW_LAYOUT_REQUEST_PLACE)
            {
                continue;
            }
            for (reach_window_id window : request.windows)
            {
                auto &older = pending.windows;
                older.erase(std::remove(older.begin(), older.end(), window), older.end());
            }
        }
    }
    service->requests.push_back(std::move(request));
    reach_window_layout_changed(service);
}

static reach_result reach_window_layout_place(reach_window_layout *service, uint32_t group,
                                              uint32_t attempt, int32_t offer_fill,
                                              const reach_window_placement *placements,
                                              size_t count, int32_t end_fill = 0)
{
    if (count == 0)
    {
        return REACH_OK;
    }
    uint64_t id = 0;
    reach_result result = reach_app_control_schedule_place(service->apps, placements, count, &id);
    if (result != REACH_OK)
    {
        return result;
    }
    if (end_fill)
    {
        reach_window_layout_fill_end(service);
    }
    reach_window_id windows[REACH_WINDOW_MAX_PLACEMENTS] = {};
    for (size_t index = 0; index < count; ++index)
    {
        windows[index] = placements[index].window;
    }
    reach_window_layout_track_request(service, id, REACH_WINDOW_LAYOUT_REQUEST_PLACE, group,
                                      attempt, offer_fill, windows, count);
    return REACH_OK;
}

static int32_t reach_window_layout_spot_placement(const reach_window_layout *service,
                                                  const reach_window_layout_group *group,
                                                  uint32_t spot, int32_t restore,
                                                  reach_window_placement *out)
{
    if (group->members[spot] == 0)
    {
        return 0;
    }
    const reach_monitor_info *monitor = reach_window_layout_monitor(service, group->monitor);
    reach_rect_i32 bounds = {};
    if (monitor == nullptr ||
        reach_snap_layout_spot_rect(&group->layout, monitor->work_area, spot, &bounds) != REACH_OK)
    {
        return 0;
    }
    const reach_window_snapshot *snapshot =
        reach_window_tracking_window_by_id(service->windows, group->members[spot]);
    if (snapshot == nullptr || (snapshot->minimized && !restore))
    {
        return 0;
    }
    *out = {};
    out->window = group->members[spot];
    out->bounds = reach_rect_i32_to_f32(bounds);
    out->flags = REACH_WINDOW_PLACE_SPOT;
    out->edge_color = service->edge_color;
    return 1;
}

static size_t reach_window_layout_group_placements(const reach_window_layout *service,
                                                   const reach_window_layout_group *group,
                                                   uint32_t spots, reach_window_placement *out)
{
    size_t count = 0;
    for (uint32_t spot = 0; spot < REACH_SNAP_LAYOUT_MAX_SPOTS; ++spot)
    {
        if ((spots & (1u << spot)) != 0)
        {
            count +=
                (size_t)reach_window_layout_spot_placement(service, group, spot, 0, &out[count]);
        }
    }
    return count;
}

static void reach_window_layout_place_group(reach_window_layout *service,
                                            const reach_window_layout_group *group, uint32_t spots,
                                            uint32_t attempt, int32_t offer_fill)
{
    reach_window_placement placements[REACH_SNAP_LAYOUT_MAX_SPOTS] = {};
    size_t count = reach_window_layout_group_placements(service, group, spots, placements);
    (void)reach_window_layout_place(service, group->id, attempt, offer_fill, placements, count);
}

static const reach_window_snapshot *
reach_window_layout_shown_partner(const reach_window_layout *service, reach_window_id member)
{
    return reach_window_tracking_window_shown(service->windows, member)
               ? reach_window_tracking_window_by_id(service->windows, member)
               : nullptr;
}

static void reach_window_layout_bring_partners(reach_window_layout *service,
                                               const reach_window_layout_group *group,
                                               reach_window_id window)
{
    reach_window_id front = window;
    for (reach_window_id member : group->members)
    {
        front = member != 0 && member == service->foreground ? member : front;
    }
    reach_window_id partners[REACH_SNAP_LAYOUT_MAX_SPOTS] = {};
    size_t count = 0;
    for (reach_window_id member : group->members)
    {
        if (member != front && reach_window_layout_shown_partner(service, member) != nullptr)
        {
            partners[count++] = member;
        }
    }
    if (count == 0)
    {
        return;
    }
    reach_window_restack_request request = {};
    request.lower_reference = front;
    request.lower_windows = partners;
    request.lower_count = count;
    request.flags = REACH_WINDOW_RESTACK_KEEP_FOCUS;
    uint64_t id = 0;
    if (reach_app_control_schedule_restack(service->apps, &request, &id) == REACH_OK)
    {
        reach_window_layout_track_request(service, id, REACH_WINDOW_LAYOUT_REQUEST_RESTACK,
                                          group->id, 0, 0, partners, count);
    }
}

reach_result reach_window_layout_create(reach_app_control *apps, reach_window_tracking *windows,
                                        reach_config_service *config,
                                        reach_application_resolver_port resolver,
                                        reach_window_layout **out_service)
{
    REACH_ASSERT_UI_THREAD();
    if (apps == nullptr || windows == nullptr || out_service == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }
    reach_window_layout *service = new (std::nothrow) reach_window_layout();
    if (service == nullptr)
    {
        return REACH_ERROR;
    }
    service->apps = apps;
    service->windows = windows;
    service->config = config;
    service->resolver = resolver;
    std::unique_ptr<reach_config_snapshot> snapshot(new (std::nothrow) reach_config_snapshot{});
    if (snapshot == nullptr)
    {
        delete service;
        return REACH_ERROR;
    }
    if (config != nullptr && reach_config_service_snapshot(config, snapshot.get()) == REACH_OK)
    {
        reach_window_layout_apply_config(service, snapshot.get());
    }
    *out_service = service;
    return REACH_OK;
}

void reach_window_layout_destroy(reach_window_layout *service)
{
    REACH_ASSERT_UI_THREAD();
    delete service;
}

uint32_t reach_window_layout_generation(const reach_window_layout *service)
{
    REACH_ASSERT_UI_THREAD();
    return service != nullptr ? service->generation : 0;
}

const reach_monitor_info *reach_window_layout_monitor(const reach_window_layout *service,
                                                      uint32_t id)
{
    REACH_ASSERT_UI_THREAD();
    for (size_t index = 0; service != nullptr && index < service->monitors.size(); ++index)
    {
        if (service->monitors[index].id == id)
        {
            return &service->monitors[index];
        }
    }
    return nullptr;
}

const reach_monitor_info *reach_window_layout_monitor_at(const reach_window_layout *service,
                                                         int32_t x, int32_t y)
{
    REACH_ASSERT_UI_THREAD();
    const reach_monitor_info *nearest = nullptr;
    int64_t nearest_distance = 0;
    for (size_t index = 0; service != nullptr && index < service->monitors.size(); ++index)
    {
        const reach_rect_i32 &bounds = service->monitors[index].bounds;
        int64_t dx = x < bounds.left     ? (int64_t)bounds.left - x
                     : x >= bounds.right ? (int64_t)x - bounds.right + 1
                                         : 0;
        int64_t dy = y < bounds.top       ? (int64_t)bounds.top - y
                     : y >= bounds.bottom ? (int64_t)y - bounds.bottom + 1
                                          : 0;
        int64_t distance = dx * dx + dy * dy;
        if (nearest == nullptr || distance < nearest_distance)
        {
            nearest = &service->monitors[index];
            nearest_distance = distance;
        }
    }
    return nearest;
}

size_t reach_window_layout_monitor_count(const reach_window_layout *service)
{
    REACH_ASSERT_UI_THREAD();
    return service != nullptr ? service->monitors.size() : 0;
}

const reach_monitor_info *reach_window_layout_monitor_by_index(const reach_window_layout *service,
                                                               size_t index)
{
    REACH_ASSERT_UI_THREAD();
    return service != nullptr && index < service->monitors.size() ? &service->monitors[index]
                                                                  : nullptr;
}

static int32_t reach_window_layout_same_monitors(const std::vector<reach_monitor_info> &current,
                                                 const reach_monitor_info *monitors, size_t count)
{
    if (current.size() != count)
    {
        return 0;
    }
    for (size_t index = 0; index < count; ++index)
    {
        const reach_monitor_info &a = current[index];
        const reach_monitor_info &b = monitors[index];
        if (a.id != b.id || a.dpi_x != b.dpi_x || a.primary != b.primary ||
            !reach_rect_i32_near(a.bounds, b.bounds, 0) ||
            !reach_rect_i32_near(a.work_area, b.work_area, 0))
        {
            return 0;
        }
    }
    return 1;
}

void reach_window_layout_set_edge_color(reach_window_layout *service, reach_color color)
{
    REACH_ASSERT_UI_THREAD();
    if (service == nullptr)
    {
        return;
    }
    service->edge_color = color;
    for (const reach_window_layout_entry &entry : service->groups)
    {
        reach_window_placement placements[REACH_SNAP_LAYOUT_MAX_SPOTS] = {};
        size_t count = 0;
        for (reach_window_id member : entry.group.members)
        {
            if (member != 0)
            {
                placements[count].window = member;
                placements[count].flags = REACH_WINDOW_PLACE_EDGE_COLOR;
                placements[count++].edge_color = color;
            }
        }
        (void)reach_app_control_stream_windows(service->apps, placements, count);
    }
}

void reach_window_layout_set_monitors(reach_window_layout *service,
                                      const reach_monitor_info *monitors, size_t count)
{
    REACH_ASSERT_UI_THREAD();
    if (service == nullptr || monitors == nullptr || count == 0 ||
        reach_window_layout_same_monitors(service->monitors, monitors, count))
    {
        return;
    }
    std::vector<reach_monitor_info> previous = std::move(service->monitors);
    service->monitors.assign(monitors, monitors + count);
    const reach_monitor_info *primary = &service->monitors[0];
    for (const reach_monitor_info &monitor : service->monitors)
    {
        primary = monitor.primary ? &monitor : primary;
    }
    service->fill_open = 0;
    service->edge.active = 0;

    for (reach_window_layout_entry &entry : service->groups)
    {
        reach_monitor_info before = {};
        for (const reach_monitor_info &monitor : previous)
        {
            before = monitor.id == entry.group.monitor ? monitor : before;
        }
        if (entry.home_monitor != 0 &&
            reach_window_layout_monitor(service, entry.home_monitor) != nullptr)
        {
            entry.group.monitor = entry.home_monitor;
            entry.home_monitor = 0;
        }
        const reach_monitor_info *monitor =
            reach_window_layout_monitor(service, entry.group.monitor);
        if (monitor == nullptr)
        {
            entry.home_monitor = entry.home_monitor != 0 ? entry.home_monitor : entry.group.monitor;
            entry.group.monitor = primary->id;
            monitor = primary;
        }
        int32_t portrait = reach_monitor_portrait(monitor);
        if (portrait != entry.portrait)
        {
            entry.group.layout.rows_first = !entry.group.layout.rows_first;
            entry.portrait = portrait;
        }
        if (before.dpi_x != monitor->dpi_x ||
            !reach_rect_i32_near(before.work_area, monitor->work_area, 0))
        {
            reach_window_layout_place_group(service, &entry.group, ~0u, 0, 0);
        }
    }
    reach_window_layout_changed(service);
}

int32_t reach_window_layout_placing(const reach_window_layout *service, reach_window_id window)
{
    REACH_ASSERT_UI_THREAD();
    if (service == nullptr || window == 0)
    {
        return 0;
    }
    for (const reach_window_layout_request &request : service->requests)
    {
        if (request.kind != REACH_WINDOW_LAYOUT_REQUEST_PLACE)
        {
            continue;
        }
        for (reach_window_id placing : request.windows)
        {
            if (placing == window)
            {
                return 1;
            }
        }
    }
    return 0;
}

static void reach_window_layout_prune_fill(reach_window_layout *service)
{
    if (!service->fill_open)
    {
        return;
    }
    size_t kept = 0;
    for (size_t index = 0; index < service->fill.candidate_count; ++index)
    {
        reach_window_id window = service->fill.candidates[index];
        const reach_window_snapshot *snapshot =
            reach_window_tracking_window_by_id(service->windows, window);
        if (snapshot != nullptr && snapshot->visible &&
            reach_window_tracking_window_in_active_workspace(service->windows, snapshot))
        {
            service->fill.candidates[kept++] = window;
        }
    }
    if (kept == service->fill.candidate_count)
    {
        return;
    }
    service->fill.candidate_count = kept;
    service->fill_open = kept > 0;
    reach_window_layout_changed(service);
}

static int32_t reach_window_layout_partner_behind_desktop(const reach_window_layout *service,
                                                          const reach_window_layout_group *group,
                                                          reach_window_id window)
{
    for (reach_window_id member : group->members)
    {
        const reach_window_snapshot *snapshot =
            member != window ? reach_window_layout_shown_partner(service, member) : nullptr;
        if (snapshot != nullptr && snapshot->behind_desktop)
        {
            return 1;
        }
    }
    return 0;
}

static void reach_window_layout_follow_workspace(reach_window_layout *service,
                                                 reach_window_layout_group *group)
{
    reach_workspace_id workspace = group->workspace;
    int32_t found = 0;
    for (reach_window_id member : group->members)
    {
        if (member == 0 || reach_window_tracking_window_by_id(service->windows, member) == nullptr)
        {
            continue;
        }
        const reach_workspace_id current =
            reach_window_tracking_window_workspace(service->windows, member);
        if (current == group->workspace || (found && current != workspace))
        {
            return;
        }
        workspace = current;
        found = 1;
    }
    if (found)
    {
        group->workspace = workspace;
        reach_window_layout_changed(service);
    }
}

void reach_window_layout_refresh(reach_window_layout *service)
{
    REACH_ASSERT_UI_THREAD();
    if (service == nullptr)
    {
        return;
    }
    reach_window_layout_note_windows(service);
    for (reach_window_layout_entry &entry : service->groups)
    {
        reach_window_layout_follow_workspace(service, &entry.group);
        for (reach_window_id member : entry.group.members)
        {
            if (member == 0 || member == service->lifted.window ||
                reach_window_layout_placing(service, member))
            {
                continue;
            }
            const reach_window_snapshot *snapshot =
                reach_window_tracking_window_by_id(service->windows, member);
            if (snapshot == nullptr || snapshot->maximized ||
                reach_window_tracking_window_workspace(service->windows, member) !=
                    entry.group.workspace)
            {
                reach_window_layout_leave(service, member);
            }
        }
    }
    reach_window_layout_drop_empty(service);
    const reach_window_layout_entry *brought =
        reach_window_layout_find_member(service, service->brought, nullptr);
    if (brought == nullptr ||
        !reach_window_layout_partner_behind_desktop(service, &brought->group, service->brought))
    {
        service->brought = 0;
    }
    reach_window_layout_prune_fill(service);
    for (size_t index = 0; index < service->limits.size();)
    {
        if (reach_window_tracking_window_by_id(service->windows, service->limits[index].window) ==
            nullptr)
        {
            reach_window_layout_forget_own(service, service->limits[index].window);
            service->limits.erase(service->limits.begin() + index);
        }
        else
        {
            ++index;
        }
    }
}

void reach_window_layout_note_foreground(reach_window_layout *service, reach_window_id window)
{
    REACH_ASSERT_UI_THREAD();
    if (service == nullptr)
    {
        return;
    }
    reach_window_layout_entry *entry = reach_window_layout_find_member(service, window, nullptr);
    const int32_t partner_hidden =
        entry != nullptr && service->brought != window &&
        reach_window_layout_partner_behind_desktop(service, &entry->group, window);
    if (window == service->foreground && !partner_hidden)
    {
        return;
    }
    reach_window_layout_entry *previous =
        reach_window_layout_find_member(service, service->foreground, nullptr);
    uint32_t previous_group = previous != nullptr ? previous->group.id : 0;
    service->foreground = window;
    service->brought = service->brought == window ? window : 0;
    reach_window_layout_changed(service);
    if (entry == nullptr || (entry->group.id == previous_group && !partner_hidden))
    {
        return;
    }
    reach_window_layout_group group = entry->group;
    reach_window_layout_raise(service, group.id);
    if (service->lifted.window != window)
    {
        service->brought = window;
        reach_window_layout_bring_partners(service, &group, window);
    }
}

const reach_window_layout_group *reach_window_layout_group_by_id(const reach_window_layout *service,
                                                                 uint32_t id)
{
    REACH_ASSERT_UI_THREAD();
    if (service == nullptr)
    {
        return nullptr;
    }
    const reach_window_layout_entry *entry =
        reach_window_layout_find(const_cast<reach_window_layout *>(service), id);
    return entry != nullptr ? &entry->group : nullptr;
}

const reach_window_layout_group *reach_window_layout_group_of(const reach_window_layout *service,
                                                              reach_window_id window,
                                                              uint32_t *out_spot)
{
    REACH_ASSERT_UI_THREAD();
    if (service == nullptr)
    {
        return nullptr;
    }
    const reach_window_layout_entry *entry = reach_window_layout_find_member(
        const_cast<reach_window_layout *>(service), window, out_spot);
    return entry != nullptr ? &entry->group : nullptr;
}

const reach_window_layout_group *
reach_window_layout_current_group(const reach_window_layout *service, uint32_t monitor)
{
    REACH_ASSERT_UI_THREAD();
    if (service == nullptr)
    {
        return nullptr;
    }
    const reach_window_layout_entry *entry =
        reach_window_layout_find_current(service, monitor, service->lifted.window);
    return entry != nullptr ? &entry->group : nullptr;
}

reach_result reach_window_layout_member_bounds(const reach_window_layout *service, uint32_t group,
                                               uint32_t spot, reach_rect_i32 *out_bounds)
{
    REACH_ASSERT_UI_THREAD();
    const reach_window_layout_group *found = reach_window_layout_group_by_id(service, group);
    const reach_monitor_info *monitor =
        found != nullptr ? reach_window_layout_monitor(service, found->monitor) : nullptr;
    return monitor != nullptr
               ? reach_snap_layout_spot_rect(&found->layout, monitor->work_area, spot, out_bounds)
               : REACH_INVALID_ARGUMENT;
}

int32_t reach_window_layout_can_hold(const reach_window_layout *service,
                                     const reach_window_snapshot *window)
{
    if (window == nullptr || window->system_prompt || window->fullscreen_game ||
        window->owner_window != 0)
    {
        return 0;
    }
    const reach_window_layout_limits *limits = reach_window_layout_find_limits(service, window->id);
    return limits == nullptr || limits->resizable;
}

int32_t reach_window_layout_can_snap(const reach_window_layout *service, reach_window_id window)
{
    REACH_ASSERT_UI_THREAD();
    const reach_window_snapshot *snapshot =
        service != nullptr ? reach_window_tracking_window_by_id(service->windows, window) : nullptr;
    return snapshot != nullptr && !snapshot->behind_desktop &&
           reach_window_layout_can_hold(service, snapshot);
}

int32_t reach_window_layout_fits(const reach_window_layout *service, reach_window_id window,
                                 uint32_t monitor, const reach_snap_layout *layout, uint32_t spot)
{
    REACH_ASSERT_UI_THREAD();
    const reach_monitor_info *info = reach_window_layout_monitor(service, monitor);
    return info != nullptr && layout != nullptr &&
           reach_snap_layout_spot_fits(layout, info->work_area, spot,
                                       reach_window_layout_minimum(service, window, info->dpi_x));
}

static int32_t reach_window_layout_plan_drop(const reach_window_layout *service,
                                             reach_window_id window,
                                             const reach_snap_target *target,
                                             reach_window_layout_plan *out_plan)
{
    const reach_monitor_info *monitor =
        target != nullptr ? reach_window_layout_monitor(service, target->monitor) : nullptr;
    if (monitor == nullptr || window == 0)
    {
        return 0;
    }
    reach_window_layout_plan plan = {};
    if (target->fill_screen)
    {
        plan.bounds = monitor->work_area;
        *out_plan = plan;
        return 1;
    }
    plan.layout = target->layout;
    reach_window_layout_entry *current =
        reach_window_layout_find_current(service, target->monitor, window);
    if (current != nullptr && reach_snap_layout_same_shape(&current->group.layout, &target->layout))
    {
        reach_snap_layout nearest = {};
        reach_snap_preset preset = reach_snap_layout_nearest_preset(
            &current->group.layout, reach_monitor_portrait(monitor));
        int32_t shown = reach_snap_layout_preset(preset, reach_monitor_portrait(monitor),
                                                 &nearest) == REACH_OK &&
                        reach_snap_layout_equal(&nearest, &target->layout);
        plan.join = current;
        if (!target->picked || shown)
        {
            plan.layout = current->group.layout;
        }
    }
    if (reach_snap_layout_spot_rect(&plan.layout, monitor->work_area, target->spot, &plan.bounds) !=
        REACH_OK)
    {
        return 0;
    }
    if (plan.join != nullptr && plan.join->group.members[target->spot] != window)
    {
        plan.occupant = plan.join->group.members[target->spot];
    }
    if (plan.occupant != 0 && service->lifted.window == window)
    {
        const reach_window_layout_lifted *lifted = &service->lifted;
        reach_window_layout_entry *from =
            reach_window_layout_find(const_cast<reach_window_layout *>(service), lifted->group);
        if (from != nullptr)
        {
            plan.occupant_group = from;
            plan.occupant_spot = lifted->spot;
            const reach_monitor_info *from_monitor =
                reach_window_layout_monitor(service, from->group.monitor);
            const reach_snap_layout *from_layout =
                from == plan.join ? &plan.layout : &from->group.layout;
            if (from_monitor == nullptr ||
                reach_snap_layout_spot_rect(from_layout, from_monitor->work_area, lifted->spot,
                                            &plan.occupant_bounds) != REACH_OK)
            {
                return 0;
            }
        }
        else
        {
            plan.occupant_free = 1;
            plan.occupant_bounds = lifted->from_maximized ? reach_rect_i32{} : lifted->start;
            for (const reach_window_layout_own &own : service->own)
            {
                if (lifted->from_maximized && own.window == plan.occupant)
                {
                    plan.occupant_bounds = own.bounds;
                }
            }
        }
    }
    *out_plan = plan;
    return 1;
}

static uint32_t reach_window_layout_dropped_flag(const reach_window_layout *service,
                                                 reach_window_id window)
{
    return service->lifted.window == window ? (uint32_t)REACH_WINDOW_PLACE_DROPPED : 0u;
}

static reach_result reach_window_layout_maximize(reach_window_layout *service,
                                                 reach_window_id window, reach_rect_i32 work_area)
{
    reach_window_placement placement = {};
    placement.window = window;
    placement.bounds = reach_rect_i32_to_f32(work_area);
    placement.flags =
        REACH_WINDOW_PLACE_MAXIMIZE | reach_window_layout_dropped_flag(service, window);
    reach_result result = reach_window_layout_place(service, 0, 0, 0, &placement, 1);
    if (result == REACH_OK)
    {
        reach_window_layout_leave(service, window);
        reach_window_layout_forget_own(service, window);
        reach_window_layout_drop_empty(service);
    }
    return result;
}

reach_window_layout_entry *reach_window_layout_add_group(reach_window_layout *service,
                                                         const reach_monitor_info *monitor,
                                                         const reach_snap_layout *layout,
                                                         reach_workspace_id workspace)
{
    reach_window_layout_entry entry = {};
    entry.group.id = service->next_group++;
    entry.group.monitor = monitor->id;
    entry.group.workspace = workspace;
    entry.group.layout = *layout;
    entry.portrait = reach_monitor_portrait(monitor);
    service->groups.push_back(entry);
    reach_window_layout_changed(service);
    return &service->groups.back();
}

void reach_window_layout_join(reach_window_layout *service, uint32_t group, uint32_t spot,
                              reach_window_id window)
{
    reach_window_layout_entry *entry = reach_window_layout_find(service, group);
    if (entry == nullptr || entry->group.members[spot] != 0)
    {
        return;
    }
    reach_window_layout_leave(service, window);
    entry->group.members[spot] = window;
    reach_window_layout_drop_empty(service);
    const reach_window_layout_group *found = reach_window_layout_group_by_id(service, group);
    reach_window_placement placement = {};
    if (found != nullptr && reach_window_layout_spot_placement(service, found, spot, 1, &placement))
    {
        (void)reach_window_layout_place(service, group, 0, 0, &placement, 1);
    }
}

void reach_window_layout_restore_group(reach_window_layout *service, uint32_t group)
{
    const reach_window_layout_group *found = reach_window_layout_group_by_id(service, group);
    reach_window_placement placements[REACH_SNAP_LAYOUT_MAX_SPOTS] = {};
    reach_window_id windows[REACH_SNAP_LAYOUT_MAX_SPOTS] = {};
    size_t count = 0;
    for (uint32_t spot = REACH_SNAP_LAYOUT_MAX_SPOTS; found != nullptr && spot > 0; --spot)
    {
        if (reach_window_layout_spot_placement(service, found, spot - 1, 1, &placements[count]))
        {
            windows[count] = placements[count].window;
            ++count;
        }
    }
    if (count == 0 ||
        reach_window_layout_place(service, group, 0, 0, placements, count) != REACH_OK)
    {
        return;
    }
    reach_window_restack_request request = {};
    request.raise_windows = windows;
    request.raise_count = count;
    uint64_t id = 0;
    if (reach_app_control_schedule_restack(service->apps, &request, &id) == REACH_OK)
    {
        reach_window_layout_track_request(service, id, REACH_WINDOW_LAYOUT_REQUEST_RESTACK, group,
                                          0, 0, windows, count);
    }
}

static reach_result reach_window_layout_apply(reach_window_layout *service, reach_window_id window,
                                              const reach_snap_target *target, int32_t offer_fill)
{
    reach_window_layout_plan plan = {};
    if (!reach_window_layout_plan_drop(service, window, target, &plan))
    {
        return REACH_INVALID_ARGUMENT;
    }
    if (target->fill_screen)
    {
        reach_result result = reach_window_layout_maximize(service, window, plan.bounds);
        if (result == REACH_OK)
        {
            reach_window_layout_fill_end(service);
        }
        return result;
    }

    reach_window_layout_group proposed = {};
    uint32_t spots = 1u << target->spot;
    if (plan.join != nullptr)
    {
        proposed = plan.join->group;
        if (!reach_snap_layout_equal(&proposed.layout, &plan.layout))
        {
            spots = ~0u;
        }
        for (reach_window_id &member : proposed.members)
        {
            if (member == window)
            {
                member = 0;
            }
        }
    }
    else
    {
        proposed.id = service->next_group;
        proposed.monitor = target->monitor;
        proposed.workspace = reach_window_tracking_window_workspace(service->windows, window);
    }
    proposed.layout = plan.layout;
    proposed.members[target->spot] = window;
    if (plan.occupant_group != nullptr && plan.occupant_group == plan.join)
    {
        proposed.members[plan.occupant_spot] = plan.occupant;
        spots |= 1u << plan.occupant_spot;
    }

    reach_window_placement placements[REACH_SNAP_LAYOUT_MAX_SPOTS + 1] = {};
    size_t count = reach_window_layout_group_placements(service, &proposed, spots, placements);
    size_t dropped = 0;
    while (dropped < count && placements[dropped].window != window)
    {
        ++dropped;
    }
    if (dropped == count)
    {
        return REACH_ERROR;
    }
    placements[dropped].flags |= reach_window_layout_dropped_flag(service, window);
    if (plan.occupant_group != nullptr && plan.occupant_group != plan.join)
    {
        reach_window_layout_group from = plan.occupant_group->group;
        from.members[plan.occupant_spot] = plan.occupant;
        count += (size_t)reach_window_layout_spot_placement(service, &from, plan.occupant_spot, 0,
                                                            &placements[count]);
    }
    else if (plan.occupant_free)
    {
        placements[count].window = plan.occupant;
        placements[count].bounds = reach_rect_i32_to_f32(plan.occupant_bounds);
        placements[count].flags = REACH_WINDOW_PLACE_FREE;
        ++count;
    }
    reach_result result =
        reach_window_layout_place(service, proposed.id, 0, offer_fill, placements, count, 1);
    if (result != REACH_OK)
    {
        return result;
    }
    reach_window_layout_leave(service, window);
    if (plan.occupant != 0)
    {
        reach_window_layout_leave(service, plan.occupant);
    }
    if (plan.occupant_group != nullptr && plan.occupant_group != plan.join)
    {
        plan.occupant_group->group.members[plan.occupant_spot] = plan.occupant;
    }
    if (plan.occupant_free)
    {
        reach_window_layout_forget_own(service, plan.occupant);
    }
    if (plan.join == nullptr)
    {
        const reach_monitor_info *monitor = reach_window_layout_monitor(service, proposed.monitor);
        plan.join =
            reach_window_layout_add_group(service, monitor, &plan.layout, proposed.workspace);
    }
    plan.join->group = proposed;
    reach_window_layout_raise(service, proposed.id);
    reach_window_layout_drop_empty(service);
    reach_window_layout_bring_partners(service, &proposed, window);
    return REACH_OK;
}

int32_t reach_window_layout_snap_free(reach_window_layout *service, reach_window_id window,
                                      const reach_snap_target *target)
{
    reach_window_layout_plan plan = {};
    return reach_window_layout_plan_drop(service, window, target, &plan) && plan.occupant == 0 &&
           reach_window_layout_apply(service, window, target, 0) == REACH_OK;
}

reach_result reach_window_layout_snap_side(reach_window_layout *service, reach_window_id window,
                                           reach_snap_side side)
{
    REACH_ASSERT_UI_THREAD();
    reach_rect_f32 frame = {};
    if (service == nullptr || window == 0 ||
        reach_app_control_window_frame_bounds(service->apps, window, &frame) != REACH_OK)
    {
        return REACH_INVALID_ARGUMENT;
    }
    const reach_monitor_info *monitor = reach_window_layout_monitor_at(
        service, (int32_t)(frame.x + frame.width * 0.5f), (int32_t)(frame.y + frame.height * 0.5f));
    if (monitor == nullptr)
    {
        return REACH_ERROR;
    }
    reach_snap_target target = reach_window_layout_side_target(monitor, side);
    reach_window_layout_plan plan = {};
    if (!reach_window_layout_plan_drop(service, window, &target, &plan))
    {
        return REACH_ERROR;
    }
    const reach_window_snapshot *snapshot =
        reach_window_tracking_window_by_id(service->windows, window);
    if (snapshot != nullptr && !snapshot->maximized &&
        reach_rect_i32_near(reach_window_layout_rect(frame), plan.bounds,
                            REACH_WINDOW_LAYOUT_SAME_SIDE_TOLERANCE))
    {
        return reach_window_layout_maximize(service, window, monitor->work_area);
    }
    uint32_t spot = 0;
    reach_window_layout_entry *from = reach_window_layout_find_member(service, window, &spot);
    int32_t swaps = from != nullptr && from == plan.join;
    if (swaps)
    {
        service->lifted = {};
        service->lifted.window = window;
        service->lifted.group = from->group.id;
        service->lifted.spot = spot;
    }
    reach_result result = reach_window_layout_apply(service, window, &target, 1);
    if (swaps)
    {
        service->lifted = {};
    }
    return result;
}

reach_snap_target reach_window_layout_side_target(const reach_monitor_info *monitor,
                                                  reach_snap_side side)
{
    REACH_ASSERT_UI_THREAD();
    reach_snap_target target = {};
    target.monitor = monitor->id;
    int32_t rows = side == REACH_SNAP_SIDE_TOP || side == REACH_SNAP_SIDE_BOTTOM;
    int32_t portrait = reach_monitor_portrait(monitor);
    (void)reach_snap_layout_preset(rows != portrait ? REACH_SNAP_PRESET_STACKED
                                                    : REACH_SNAP_PRESET_HALVES,
                                   portrait, &target.layout);
    target.spot = side == REACH_SNAP_SIDE_RIGHT || side == REACH_SNAP_SIDE_BOTTOM;
    return target;
}

void reach_window_layout_lift(reach_window_layout *service,
                              const reach_window_manipulation *manipulation)
{
    REACH_ASSERT_UI_THREAD();
    if (service == nullptr || manipulation == nullptr || manipulation->window == 0)
    {
        return;
    }
    reach_window_layout_fill_end(service);
    reach_snap_size minimum = {manipulation->minimum_width, manipulation->minimum_height};
    reach_window_layout_note_limits(service, manipulation->window, minimum,
                                    (manipulation->flags & REACH_WINDOW_MANIPULATION_RESIZABLE) !=
                                        0);
    service->lifted = {};
    service->lifted.window = manipulation->window;
    service->lifted.start = reach_window_layout_rect(manipulation->start_frame);
    service->lifted.from_maximized =
        (manipulation->flags & REACH_WINDOW_MANIPULATION_FROM_MAXIMIZED) != 0;
    uint32_t spot = 0;
    const reach_window_layout_entry *entry =
        reach_window_layout_find_member(service, manipulation->window, &spot);
    if (entry != nullptr)
    {
        service->lifted.group = entry->group.id;
        service->lifted.spot = spot;
    }
    reach_window_layout_changed(service);
}

reach_result reach_window_layout_preview_drop(const reach_window_layout *service,
                                              const reach_snap_target *target,
                                              reach_window_layout_preview *out_preview)
{
    REACH_ASSERT_UI_THREAD();
    reach_window_layout_plan plan = {};
    if (service == nullptr || out_preview == nullptr ||
        !reach_window_layout_plan_drop(service, service->lifted.window, target, &plan))
    {
        return REACH_INVALID_ARGUMENT;
    }
    *out_preview = {};
    out_preview->bounds = plan.bounds;
    if (plan.occupant != 0)
    {
        out_preview->displaced = plan.occupant;
        out_preview->displaced_bounds = plan.occupant_bounds;
    }
    return REACH_OK;
}

reach_result reach_window_layout_drop(reach_window_layout *service, const reach_snap_target *target)
{
    REACH_ASSERT_UI_THREAD();
    if (service == nullptr || service->lifted.window == 0)
    {
        return REACH_INVALID_ARGUMENT;
    }
    reach_result result = reach_window_layout_apply(service, service->lifted.window, target, 1);
    service->lifted = {};
    reach_window_layout_changed(service);
    return result;
}

void reach_window_layout_release(reach_window_layout *service)
{
    REACH_ASSERT_UI_THREAD();
    if (service == nullptr || service->lifted.window == 0)
    {
        return;
    }
    reach_window_layout_leave(service, service->lifted.window);
    reach_window_layout_forget_own(service, service->lifted.window);
    service->lifted = {};
    reach_window_layout_drop_empty(service);
    reach_window_layout_changed(service);
}

void reach_window_layout_cancel(reach_window_layout *service)
{
    REACH_ASSERT_UI_THREAD();
    if (service == nullptr || service->lifted.window == 0)
    {
        return;
    }
    reach_window_layout_lifted lifted = service->lifted;
    service->lifted = {};
    const reach_window_layout_entry *entry = reach_window_layout_find(service, lifted.group);
    if (entry != nullptr)
    {
        reach_window_layout_place_group(service, &entry->group, 1u << lifted.spot, 0, 0);
    }
    else if (lifted.from_maximized)
    {
        const reach_monitor_info *monitor =
            reach_window_layout_monitor_at(service, (lifted.start.left + lifted.start.right) / 2,
                                           (lifted.start.top + lifted.start.bottom) / 2);
        if (monitor != nullptr)
        {
            (void)reach_window_layout_maximize(service, lifted.window, monitor->work_area);
        }
    }
    reach_window_layout_changed(service);
}

void reach_window_layout_resized(reach_window_layout *service, reach_window_id window)
{
    REACH_ASSERT_UI_THREAD();
    uint32_t spot = 0;
    reach_rect_f32 frame = {};
    reach_window_layout_entry *entry =
        service != nullptr ? reach_window_layout_find_member(service, window, &spot) : nullptr;
    const reach_monitor_info *monitor =
        entry != nullptr ? reach_window_layout_monitor(service, entry->group.monitor) : nullptr;
    if (monitor == nullptr ||
        reach_app_control_window_frame_bounds(service->apps, window, &frame) != REACH_OK)
    {
        return;
    }
    reach_rect_i32 actual = reach_window_layout_rect(frame);
    for (size_t index = 0; index < reach_snap_layout_edge_count(&entry->group.layout); ++index)
    {
        reach_snap_edge edge = {};
        reach_snap_edge_geometry geometry = {};
        uint32_t before = 0;
        uint32_t after = 0;
        if (reach_snap_layout_edge_at(&entry->group.layout, index, &edge) != REACH_OK ||
            reach_snap_layout_edge_geometry(&entry->group.layout, monitor->work_area, edge,
                                            &geometry) != REACH_OK ||
            reach_snap_layout_edge_spots(&entry->group.layout, edge, &before, &after) != REACH_OK ||
            ((before | after) & (1u << spot)) == 0)
        {
            continue;
        }
        int32_t leading = (after & (1u << spot)) != 0;
        int32_t position = geometry.vertical ? (leading ? actual.left : actual.right)
                                             : (leading ? actual.top : actual.bottom);
        if (position != geometry.position)
        {
            (void)reach_snap_layout_set_edge(&entry->group.layout, monitor->work_area, edge,
                                             position);
        }
    }
    reach_rect_i32 expected = {};
    if (reach_window_layout_member_bounds(service, entry->group.id, spot, &expected) != REACH_OK ||
        !reach_rect_i32_near(expected, actual, REACH_WINDOW_LAYOUT_SAME_SIDE_TOLERANCE))
    {
        reach_window_layout_leave(service, window);
        reach_window_layout_drop_empty(service);
        return;
    }
    entry->home_monitor = 0;
    reach_window_layout_changed(service);
    reach_window_layout_place_group(service, &entry->group, ~0u, 0, 0);
}

static int32_t reach_window_layout_next_empty_spot(const reach_window_layout_group *group,
                                                   uint32_t first, uint32_t *out_spot)
{
    uint32_t count = (uint32_t)reach_snap_layout_spot_count(&group->layout);
    for (uint32_t spot = first; spot < count; ++spot)
    {
        if (group->members[spot] == 0)
        {
            *out_spot = spot;
            return 1;
        }
    }
    return 0;
}

static size_t reach_window_layout_collect_others(const reach_window_layout *service,
                                                 const reach_window_layout_group *group,
                                                 reach_window_id *out_windows)
{
    const uintptr_t *history = reach_window_tracking_focus_history(service->windows);
    size_t history_count = reach_window_tracking_focus_history_count(service->windows);
    const reach_window_snapshot *windows = reach_window_tracking_windows(service->windows);
    size_t window_count = reach_window_tracking_window_count(service->windows);
    size_t count = 0;
    for (size_t index = 0;
         index <= history_count + window_count && count < REACH_WINDOW_LAYOUT_MAX_CANDIDATES;
         ++index)
    {
        reach_window_id window = index == 0 ? reach_window_tracking_foreground(service->windows)
                                 : index <= history_count ? history[index - 1]
                                                          : windows[index - history_count - 1].id;
        const reach_window_snapshot *snapshot =
            reach_window_tracking_window_by_id(service->windows, window);
        int32_t skip =
            snapshot == nullptr || !snapshot->visible ||
            !reach_window_tracking_window_in_active_workspace(service->windows, snapshot) ||
            !reach_window_layout_can_hold(service, snapshot);
        for (reach_window_id member : group->members)
        {
            skip |= member == window;
        }
        for (size_t known = 0; known < count; ++known)
        {
            skip |= out_windows[known] == window;
        }
        if (!skip)
        {
            out_windows[count++] = window;
        }
    }
    return count;
}

static void reach_window_layout_open_fill(reach_window_layout *service, uint32_t id)
{
    const reach_window_layout_group *group = reach_window_layout_group_by_id(service, id);
    const reach_monitor_info *monitor =
        group != nullptr ? reach_window_layout_monitor(service, group->monitor) : nullptr;
    if (monitor == nullptr || service->lifted.window != 0)
    {
        return;
    }
    reach_window_id others[REACH_WINDOW_LAYOUT_MAX_CANDIDATES] = {};
    size_t other_count = reach_window_layout_collect_others(service, group, others);
    uint32_t spot = 0;
    for (uint32_t first = 0; reach_window_layout_next_empty_spot(group, first, &spot);
         first = spot + 1)
    {
        reach_window_layout_fill fill = {};
        fill.group = id;
        fill.spot = spot;
        fill.monitor = group->monitor;
        if (reach_window_layout_member_bounds(service, id, spot, &fill.bounds) != REACH_OK)
        {
            continue;
        }
        for (size_t index = 0; index < other_count; ++index)
        {
            reach_snap_size minimum =
                reach_window_layout_minimum(service, others[index], monitor->dpi_x);
            if (reach_snap_layout_spot_fits(&group->layout, monitor->work_area, spot, minimum))
            {
                fill.candidates[fill.candidate_count++] = others[index];
            }
        }
        if (fill.candidate_count > 0)
        {
            service->fill = fill;
            service->fill_open = 1;
            reach_window_layout_changed(service);
            return;
        }
    }
}

static void reach_window_layout_request_fill(reach_window_layout *service, uint32_t id)
{
    const reach_window_layout_group *group = reach_window_layout_group_by_id(service, id);
    uint32_t spot = 0;
    if (group == nullptr || !reach_window_layout_next_empty_spot(group, 0, &spot))
    {
        return;
    }
    reach_window_id others[REACH_WINDOW_LAYOUT_MAX_CANDIDATES] = {};
    size_t count = reach_window_layout_collect_others(service, group, others);
    if (count == 0)
    {
        return;
    }
    uint64_t request = 0;
    if (reach_app_control_schedule_measure(service->apps, others, count, &request) == REACH_OK)
    {
        reach_window_layout_track_request(
            service, request, REACH_WINDOW_LAYOUT_REQUEST_MEASURE_FILL, id, 0, 0, others, count);
    }
}

const reach_window_layout_fill *reach_window_layout_fill_spot(const reach_window_layout *service)
{
    REACH_ASSERT_UI_THREAD();
    return service != nullptr && service->fill_open ? &service->fill : nullptr;
}

void reach_window_layout_fill_next(reach_window_layout *service, uint32_t group)
{
    REACH_ASSERT_UI_THREAD();
    if (service != nullptr)
    {
        reach_window_layout_request_fill(service, group);
    }
}

void reach_window_layout_fill_end(reach_window_layout *service)
{
    REACH_ASSERT_UI_THREAD();
    if (service == nullptr)
    {
        return;
    }
    for (reach_window_layout_request &request : service->requests)
    {
        request.offer_fill = 0;
        if (request.kind == REACH_WINDOW_LAYOUT_REQUEST_MEASURE_FILL)
        {
            request.kind = REACH_WINDOW_LAYOUT_REQUEST_MEASURE;
        }
    }
    if (service->fill_open)
    {
        service->fill_open = 0;
        reach_window_layout_changed(service);
    }
}

reach_result reach_window_layout_fill_pick(reach_window_layout *service, reach_window_id window)
{
    REACH_ASSERT_UI_THREAD();
    if (service == nullptr || !service->fill_open)
    {
        return REACH_INVALID_ARGUMENT;
    }
    uint32_t id = service->fill.group;
    uint32_t spot = service->fill.spot;
    service->fill_open = 0;
    reach_window_layout_changed(service);
    reach_window_layout_entry *entry = reach_window_layout_find(service, id);
    if (entry == nullptr || entry->group.members[spot] != 0 ||
        reach_window_tracking_window_by_id(service->windows, window) == nullptr)
    {
        return REACH_ERROR;
    }
    reach_window_layout_join(service, id, spot, window);
    const reach_window_layout_group *group = reach_window_layout_group_by_id(service, id);
    if (group != nullptr)
    {
        reach_window_layout_group current = *group;
        reach_window_layout_raise(service, id);
        reach_window_layout_bring_partners(service, &current, window);
    }
    return REACH_OK;
}

static void reach_window_layout_finish_place(reach_window_layout *service,
                                             const reach_window_layout_request *request,
                                             const reach_window_control_completion *completion)
{
    uint32_t replace = 0;
    int32_t refit = 0;
    uint32_t retry_spots = 0;
    uint32_t retry_group = 0;
    for (size_t index = 0; index < completion->placement_count; ++index)
    {
        const reach_window_placement_result *result = &completion->placements[index];
        if (std::find(request->windows.begin(), request->windows.end(), result->window) ==
            request->windows.end())
        {
            continue;
        }
        uint32_t spot = 0;
        reach_window_layout_entry *entry =
            reach_window_layout_find_member(service, result->window, &spot);
        reach_rect_i32 expected = {};
        if (entry == nullptr || reach_window_layout_member_bounds(service, entry->group.id, spot,
                                                                  &expected) != REACH_OK)
        {
            continue;
        }
        if (result->own_frame.width > 0.0f)
        {
            reach_window_layout_forget_own(service, result->window);
            service->own.push_back({result->window, reach_window_layout_rect(result->own_frame)});
        }
        reach_rect_i32 actual = reach_window_layout_rect(result->frame);
        int32_t extra_width = reach_rect_i32_width(actual) - reach_rect_i32_width(expected);
        int32_t extra_height = reach_rect_i32_height(actual) - reach_rect_i32_height(expected);
        int32_t misplaced =
            result->result != REACH_OK ||
            !reach_rect_i32_near({actual.left, actual.top, actual.left, actual.top},
                                 {expected.left, expected.top, expected.left, expected.top},
                                 REACH_WINDOW_LAYOUT_SAME_SIDE_TOLERANCE);
        if (!misplaced && extra_width <= REACH_WINDOW_LAYOUT_TOLERANCE &&
            extra_height <= REACH_WINDOW_LAYOUT_TOLERANCE)
        {
            reach_window_layout_set_arriving(service, result->window, 0);
            continue;
        }
        const reach_monitor_info *monitor =
            reach_window_layout_monitor(service, entry->group.monitor);
        if (!misplaced && monitor != nullptr &&
            request->attempt + 1 < REACH_WINDOW_LAYOUT_MAX_ATTEMPTS)
        {
            reach_snap_size needed =
                reach_window_layout_minimum(service, result->window, monitor->dpi_x);
            if (extra_width > REACH_WINDOW_LAYOUT_TOLERANCE)
            {
                needed.width = reach_rect_i32_width(actual);
            }
            if (extra_height > REACH_WINDOW_LAYOUT_TOLERANCE)
            {
                needed.height = reach_rect_i32_height(actual);
            }
            reach_window_layout_note_limits(service, result->window, needed, 1);
            reach_snap_size minimums[REACH_SNAP_LAYOUT_MAX_SPOTS] = {};
            reach_window_layout_spot_minimums(service, &entry->group, minimums);
            if (reach_snap_layout_fit_spot(&entry->group.layout, monitor->work_area, spot, needed,
                                           minimums))
            {
                refit = 1;
                replace = entry->group.id;
                continue;
            }
        }
        if (misplaced && request->attempt + 1 < REACH_WINDOW_LAYOUT_MAX_ATTEMPTS &&
            reach_window_layout_arriving(service, result->window))
        {
            retry_spots |= 1u << spot;
            retry_group = entry->group.id;
            continue;
        }
        reach_window_placement clear = {};
        clear.window = result->window;
        clear.flags = REACH_WINDOW_PLACE_CLEAR;
        (void)reach_app_control_stream_windows(service->apps, &clear, 1);
        reach_window_layout_leave(service, result->window);
    }
    reach_window_layout_drop_empty(service);
    const reach_window_layout_group *waiting =
        reach_window_layout_group_by_id(service, retry_group);
    if (waiting != nullptr && !refit)
    {
        reach_window_layout_place_group(service, waiting, retry_spots, request->attempt + 1,
                                        request->offer_fill);
        return;
    }
    const reach_window_layout_group *group =
        reach_window_layout_group_by_id(service, refit ? replace : request->group);
    if (group == nullptr)
    {
        return;
    }
    if (refit)
    {
        reach_window_layout_changed(service);
        reach_window_layout_place_group(service, group, ~0u, request->attempt + 1,
                                        request->offer_fill);
        return;
    }
    reach_window_id unknown[REACH_SNAP_LAYOUT_MAX_SPOTS] = {};
    size_t unknown_count = 0;
    for (reach_window_id member : group->members)
    {
        if (member != 0 && reach_window_layout_find_limits(service, member) == nullptr)
        {
            unknown[unknown_count++] = member;
        }
    }
    uint64_t id = 0;
    uint32_t group_id = group->id;
    if (unknown_count > 0 &&
        reach_app_control_schedule_measure(service->apps, unknown, unknown_count, &id) == REACH_OK)
    {
        reach_window_layout_track_request(service, id, REACH_WINDOW_LAYOUT_REQUEST_MEASURE,
                                          group_id, 0, 0, unknown, unknown_count);
    }
    if (request->offer_fill)
    {
        reach_window_layout_request_fill(service, group_id);
    }
}

int32_t reach_window_layout_complete(reach_window_layout *service,
                                     const reach_window_control_completion *completion)
{
    REACH_ASSERT_UI_THREAD();
    if (service == nullptr || completion == nullptr)
    {
        return 0;
    }
    for (size_t index = 0; index < service->requests.size(); ++index)
    {
        if (service->requests[index].id != completion->request_id)
        {
            continue;
        }
        reach_window_layout_request request = std::move(service->requests[index]);
        service->requests.erase(service->requests.begin() + index);
        reach_window_layout_changed(service);
        if (request.kind == REACH_WINDOW_LAYOUT_REQUEST_PLACE)
        {
            if (!request.windows.empty())
            {
                reach_window_layout_finish_place(service, &request, completion);
            }
        }
        else if (completion->action == REACH_WINDOW_CONTROL_MEASURE)
        {
            for (size_t result = 0; result < completion->placement_count; ++result)
            {
                const reach_window_placement_result *measured = &completion->placements[result];
                if (measured->result == REACH_OK)
                {
                    reach_window_layout_note_limits(
                        service, measured->window,
                        {measured->minimum_width, measured->minimum_height}, measured->resizable);
                }
                if (request.kind == REACH_WINDOW_LAYOUT_REQUEST_MEASURE_ARRIVAL)
                {
                    reach_window_layout_finish_arrival(service, measured->window,
                                                       measured->result == REACH_OK &&
                                                           measured->resizable);
                }
            }
            if (request.kind == REACH_WINDOW_LAYOUT_REQUEST_MEASURE_FILL)
            {
                reach_window_layout_open_fill(service, request.group);
            }
        }
        return 1;
    }
    return 0;
}

reach_result reach_window_layout_edge_state_get(const reach_window_layout *service, uint32_t group,
                                                reach_snap_edge edge,
                                                reach_window_layout_edge_state *out_state)
{
    REACH_ASSERT_UI_THREAD();
    const reach_window_layout_group *found = reach_window_layout_group_by_id(service, group);
    const reach_monitor_info *monitor =
        found != nullptr ? reach_window_layout_monitor(service, found->monitor) : nullptr;
    if (monitor == nullptr || out_state == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }
    reach_window_layout_edge_state state = {};
    reach_snap_size minimums[REACH_SNAP_LAYOUT_MAX_SPOTS] = {};
    reach_window_layout_spot_minimums(service, found, minimums);
    int32_t unused_low = 0;
    int32_t unused_high = 0;
    if (reach_snap_layout_edge_geometry(&found->layout, monitor->work_area, edge,
                                        &state.geometry) != REACH_OK ||
        reach_snap_layout_edge_range(&found->layout, monitor->work_area, edge, minimums, &state.low,
                                     &state.high) != REACH_OK ||
        reach_snap_layout_edge_range(&found->layout, monitor->work_area, edge, nullptr, &unused_low,
                                     &unused_high) != REACH_OK)
    {
        return REACH_ERROR;
    }
    state.track_start = unused_low - 1;
    state.track_end = unused_high + 1;
    *out_state = state;
    return REACH_OK;
}

reach_result reach_window_layout_edge_begin(reach_window_layout *service, uint32_t group,
                                            reach_snap_edge edge)
{
    REACH_ASSERT_UI_THREAD();
    reach_window_layout_edge_state state = {};
    reach_result result = reach_window_layout_edge_state_get(service, group, edge, &state);
    if (result != REACH_OK)
    {
        return result;
    }
    reach_window_layout_fill_end(service);
    service->edge = {};
    service->edge.active = 1;
    service->edge.group = group;
    service->edge.edge = edge;
    service->edge.original = reach_window_layout_group_by_id(service, group)->layout;
    service->edge.low = state.low;
    service->edge.high = state.high;
    service->edge.position = state.geometry.position;
    return REACH_OK;
}

static uint32_t reach_window_layout_edge_members(const reach_window_layout *service)
{
    uint32_t before = 0;
    uint32_t after = 0;
    (void)reach_snap_layout_edge_spots(&service->edge.original, service->edge.edge, &before,
                                       &after);
    return before | after;
}

void reach_window_layout_edge_move(reach_window_layout *service, int32_t position)
{
    REACH_ASSERT_UI_THREAD();
    if (service == nullptr || !service->edge.active || service->edge.low > service->edge.high)
    {
        return;
    }
    position = position < service->edge.low    ? service->edge.low
               : position > service->edge.high ? service->edge.high
                                               : position;
    reach_window_layout_entry *entry = reach_window_layout_find(service, service->edge.group);
    const reach_monitor_info *monitor =
        entry != nullptr ? reach_window_layout_monitor(service, entry->group.monitor) : nullptr;
    if (monitor == nullptr || position == service->edge.position ||
        reach_snap_layout_set_edge(&entry->group.layout, monitor->work_area, service->edge.edge,
                                   position) != REACH_OK)
    {
        return;
    }
    service->edge.position = position;
    entry->home_monitor = 0;
    reach_window_placement placements[REACH_SNAP_LAYOUT_MAX_SPOTS] = {};
    size_t count = reach_window_layout_group_placements(
        service, &entry->group,
        reach_window_layout_edge_members(service) & ~service->edge.deferred_spots, placements);
    if (count > 0)
    {
        (void)reach_app_control_stream_windows(service->apps, placements, count);
    }
    reach_window_layout_changed(service);
}

void reach_window_layout_edge_defer(reach_window_layout *service, reach_window_id window)
{
    REACH_ASSERT_UI_THREAD();
    if (service == nullptr || !service->edge.active || window == 0)
    {
        return;
    }
    const reach_window_layout_entry *entry = reach_window_layout_find(service, service->edge.group);
    if (entry == nullptr)
    {
        return;
    }
    for (uint32_t spot = 0; spot < REACH_SNAP_LAYOUT_MAX_SPOTS; ++spot)
    {
        if (entry->group.members[spot] == window)
        {
            service->edge.deferred_spots |= 1u << spot;
            return;
        }
    }
}

void reach_window_layout_edge_end(reach_window_layout *service, int32_t cancelled)
{
    REACH_ASSERT_UI_THREAD();
    if (service == nullptr || !service->edge.active)
    {
        return;
    }
    reach_window_layout_entry *entry = reach_window_layout_find(service, service->edge.group);
    uint32_t spots = reach_window_layout_edge_members(service);
    service->edge.active = 0;
    if (entry == nullptr)
    {
        return;
    }
    if (cancelled)
    {
        entry->group.layout = service->edge.original;
    }
    reach_window_layout_changed(service);
    reach_window_layout_place_group(service, &entry->group, spots, 0, 0);
}

reach_result reach_window_layout_swap_sides(reach_window_layout *service, uint32_t group,
                                            reach_snap_edge edge)
{
    REACH_ASSERT_UI_THREAD();
    reach_window_layout_entry *entry =
        service != nullptr ? reach_window_layout_find(service, group) : nullptr;
    uint32_t order[REACH_SNAP_LAYOUT_MAX_SPOTS] = {};
    if (entry == nullptr ||
        reach_snap_layout_swap_edge(&entry->group.layout, edge, order) != REACH_OK)
    {
        return REACH_INVALID_ARGUMENT;
    }
    reach_window_id members[REACH_SNAP_LAYOUT_MAX_SPOTS] = {};
    for (uint32_t spot = 0; spot < REACH_SNAP_LAYOUT_MAX_SPOTS; ++spot)
    {
        members[spot] = entry->group.members[order[spot]];
    }
    for (uint32_t spot = 0; spot < REACH_SNAP_LAYOUT_MAX_SPOTS; ++spot)
    {
        entry->group.members[spot] = members[spot];
    }
    entry->home_monitor = 0;
    reach_window_layout_changed(service);
    reach_window_layout_place_group(service, &entry->group, ~0u, 0, 0);
    return REACH_OK;
}

reach_result reach_window_layout_separate(reach_window_layout *service, uint32_t group)
{
    REACH_ASSERT_UI_THREAD();
    reach_window_layout_entry *entry =
        service != nullptr ? reach_window_layout_find(service, group) : nullptr;
    if (entry == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }
    reach_window_placement placements[REACH_SNAP_LAYOUT_MAX_SPOTS] = {};
    size_t count = 0;
    for (reach_window_id &member : entry->group.members)
    {
        if (member != 0)
        {
            placements[count].window = member;
            placements[count].flags = REACH_WINDOW_PLACE_FREE;
            ++count;
            reach_window_layout_forget_own(service, member);
            member = 0;
        }
    }
    reach_window_layout_drop_empty(service);
    return reach_window_layout_place(service, 0, 0, 0, placements, count);
}
