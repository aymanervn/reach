#include "window_layout_internal.h"
#include "../config_internal.h"
#include "../app_control_internal.h"

#include "../saved_layout_config.h"
#include "reach/ports/port_contract.h"
#include "reach/support/motion.h"

#include <cstring>
#include <math.h>

static const double REACH_WINDOW_LAYOUT_LAUNCH_SECONDS = 60.0;
static const float REACH_WINDOW_LAYOUT_STORED_UNIT = 1000000.0f;

static float reach_window_layout_stored_fraction(float value)
{
    return (float)lroundf(value * REACH_WINDOW_LAYOUT_STORED_UNIT) /
           REACH_WINDOW_LAYOUT_STORED_UNIT;
}

static reach_snap_layout reach_window_layout_stored(const reach_window_layout_entry *entry)
{
    reach_snap_layout layout = entry->group.layout;
    layout.rows_first = (layout.rows_first != 0) != (entry->portrait != 0);
    for (uint32_t track = 0; track < layout.track_count; ++track)
    {
        layout.tracks[track].end = reach_window_layout_stored_fraction(layout.tracks[track].end);
        for (uint32_t cell = 0; cell < layout.tracks[track].cell_count; ++cell)
        {
            layout.tracks[track].cell_ends[cell] =
                reach_window_layout_stored_fraction(layout.tracks[track].cell_ends[cell]);
        }
    }
    return layout;
}

static reach_snap_layout reach_window_layout_shown(const reach_snap_layout *stored,
                                                   const reach_monitor_info *monitor)
{
    reach_snap_layout layout = *stored;
    layout.rows_first = (layout.rows_first != 0) != (reach_monitor_portrait(monitor) != 0);
    return layout;
}

static reach_saved_app reach_window_layout_app(const reach_application_identity *identity)
{
    reach_saved_app app = {};
    (void)reach_copy_utf16(app.app_user_model_id, REACH_APPLICATION_TEXT_CAPACITY,
                           identity->app_user_model_id);
    const uint16_t *path = reach_application_identity_primary_runtime_path(identity);
    if (path != nullptr)
    {
        (void)reach_copy_utf16(app.runtime_path, REACH_APPLICATION_TEXT_CAPACITY, path);
    }
    return app;
}

static int32_t reach_window_layout_app_open(const reach_window_layout *service,
                                            const reach_saved_app *app, reach_window_id except)
{
    const reach_window_snapshot *windows = reach_window_tracking_windows(service->windows);
    size_t count = reach_window_tracking_window_count(service->windows);
    for (size_t index = 0; index < count; ++index)
    {
        if (windows[index].id != except && reach_saved_app_matches(app, &windows[index].identity) &&
            windows[index].visible && reach_window_layout_can_hold(service, &windows[index]))
        {
            return 1;
        }
    }
    return 0;
}

static const reach_window_place *reach_window_layout_place_of(const reach_window_layout *service,
                                                              const reach_window_snapshot *window)
{
    for (const reach_window_place &place : service->places)
    {
        if (reach_saved_app_matches(&place.app, &window->identity))
        {
            return &place;
        }
    }
    return nullptr;
}

static void reach_window_layout_note_closed(reach_window_layout *service,
                                            const reach_window_layout_known *known)
{
    if (service->config == nullptr || reach_saved_app_empty(&known->app))
    {
        return;
    }
    uint32_t spot = 0;
    const reach_window_layout_entry *entry =
        reach_window_layout_find_member(service, known->window, &spot);
    if (entry != nullptr)
    {
        reach_window_place place = {};
        place.app = known->app;
        place.monitor = entry->home_monitor != 0 ? entry->home_monitor : entry->group.monitor;
        place.spot = spot;
        place.layout = reach_window_layout_stored(entry);
        (void)reach_config_service_set_window_place(service->config, &place);
    }
    else if (known->can_snap && !reach_window_layout_app_open(service, &known->app, known->window))
    {
        (void)reach_config_service_clear_window_place(service->config, &known->app);
    }
}

static int32_t reach_window_layout_take_expected(reach_window_layout *service,
                                                 const reach_window_snapshot *window,
                                                 reach_window_layout_arrival *out_arrival)
{
    const double now = reach_motion_now_seconds();
    for (size_t index = 0; index < service->expected.size();)
    {
        reach_window_layout_arrival expected = service->expected[index];
        const int32_t expired = expected.deadline < now;
        if (!expired && !reach_saved_app_matches(&expected.place.app, &window->identity))
        {
            ++index;
            continue;
        }
        service->expected.erase(service->expected.begin() + index);
        if (!expired)
        {
            *out_arrival = expected;
            return 1;
        }
    }
    return 0;
}

static void reach_window_layout_note_opened(reach_window_layout *service,
                                            const reach_window_snapshot *window)
{
    reach_window_layout_arrival arrival = {};
    if (!window->visible || !reach_window_layout_can_hold(service, window))
    {
        return;
    }
    if (!reach_window_layout_take_expected(service, window, &arrival))
    {
        const reach_window_place *place = reach_window_layout_place_of(service, window);
        if (place == nullptr || reach_window_layout_monitor(service, place->monitor) == nullptr ||
            reach_window_layout_app_open(service, &place->app, window->id))
        {
            return;
        }
        arrival.place = *place;
    }
    arrival.window = window->id;
    uint64_t id = 0;
    if (reach_app_control_schedule_measure(service->apps, &arrival.window, 1, &id) == REACH_OK)
    {
        service->arrivals.push_back(arrival);
        reach_window_layout_track_request(service, id, REACH_WINDOW_LAYOUT_REQUEST_MEASURE_ARRIVAL,
                                          0, 0, 0, &arrival.window, 1);
    }
}

void reach_window_layout_note_windows(reach_window_layout *service)
{
    const reach_window_snapshot *windows = reach_window_tracking_windows(service->windows);
    const size_t count = reach_window_tracking_window_count(service->windows);
    for (reach_window_layout_known &known : service->known)
    {
        known.seen = 0;
    }

    size_t table_cap = 16;
    while (table_cap < (service->known.size() + count) * 2 + 2)
    {
        table_cap *= 2;
    }
    const size_t table_mask = table_cap - 1;
    std::vector<size_t> index_table(table_cap, SIZE_MAX);
    auto table_insert = [&](reach_window_id id, size_t idx)
    {
        if (id == 0)
        {
            return;
        }
        size_t slot =
            static_cast<size_t>((static_cast<uint64_t>(id) * 11400714819323198485ull) >> 32) &
            table_mask;
        while (index_table[slot] != SIZE_MAX)
        {
            if (service->known[index_table[slot]].window == id)
            {
                index_table[slot] = idx;
                return;
            }
            slot = (slot + 1) & table_mask;
        }
        index_table[slot] = idx;
    };
    auto table_find = [&](reach_window_id id) -> size_t
    {
        if (id == 0)
        {
            return SIZE_MAX;
        }
        size_t slot =
            static_cast<size_t>((static_cast<uint64_t>(id) * 11400714819323198485ull) >> 32) &
            table_mask;
        while (index_table[slot] != SIZE_MAX)
        {
            if (service->known[index_table[slot]].window == id)
            {
                return index_table[slot];
            }
            slot = (slot + 1) & table_mask;
        }
        return SIZE_MAX;
    };
    for (size_t index = 0; index < service->known.size(); ++index)
    {
        table_insert(service->known[index].window, index);
    }

    std::vector<reach_window_id> opened;
    for (size_t index = 0; index < count; ++index)
    {
        const reach_window_snapshot *window = &windows[index];
        size_t known_index = table_find(window->id);
        if (known_index == SIZE_MAX)
        {
            known_index = service->known.size();
            service->known.push_back({window->id, {}, 0, 0, 0});
            table_insert(window->id, known_index);
            opened.push_back(window->id);
        }
        reach_window_layout_known *known = &service->known[known_index];
        known->seen = 1;
        known->can_snap = window->visible && reach_window_layout_can_hold(service, window);
        if (!reach_saved_app_matches(&known->app, &window->identity))
        {
            known->app = reach_window_layout_app(&window->identity);
        }
    }

    std::vector<reach_window_layout_known> closed;
    size_t kept = 0;
    for (size_t index = 0; index < service->known.size(); ++index)
    {
        if (service->known[index].seen)
        {
            if (kept != index)
            {
                service->known[kept] = service->known[index];
            }
            ++kept;
        }
        else
        {
            closed.push_back(service->known[index]);
        }
    }
    service->known.resize(kept);
    if (service->known.size() <= service->known.capacity() / 4)
    {
        service->known.shrink_to_fit();
    }
    for (const reach_window_layout_known &entry : closed)
    {
        reach_window_layout_note_closed(service, &entry);
    }
    for (size_t index = 0; service->known_ready && index < opened.size(); ++index)
    {
        const reach_window_snapshot *window =
            reach_window_tracking_window_by_id(service->windows, opened[index]);
        if (window != nullptr)
        {
            reach_window_layout_note_opened(service, window);
        }
    }
    service->known_ready = service->known_ready || count > 0;
}

void reach_window_layout_set_arriving(reach_window_layout *service, reach_window_id window,
                                      int32_t arriving)
{
    for (reach_window_layout_known &known : service->known)
    {
        known.arriving = known.window == window ? arriving : known.arriving;
    }
}

int32_t reach_window_layout_arriving(const reach_window_layout *service, reach_window_id window)
{
    for (const reach_window_layout_known &known : service->known)
    {
        if (known.window == window)
        {
            return known.arriving;
        }
    }
    return 0;
}

void reach_window_layout_finish_arrival(reach_window_layout *service, reach_window_id window,
                                        int32_t resizable)
{
    reach_window_layout_arrival arrival = {};
    for (size_t index = 0; index < service->arrivals.size(); ++index)
    {
        if (service->arrivals[index].window == window)
        {
            arrival = service->arrivals[index];
            service->arrivals.erase(service->arrivals.begin() + index);
            break;
        }
    }
    if (arrival.window == 0)
    {
        return;
    }
    if (!resizable)
    {
        if (arrival.batch != 0)
        {
            arrival.window = 0;
            service->expected.push_back(arrival);
        }
        return;
    }
    const reach_monitor_info *monitor = reach_window_layout_monitor(service, arrival.place.monitor);
    if (monitor == nullptr || window == service->lifted.window ||
        reach_window_layout_find_member(service, window, nullptr) != nullptr ||
        reach_window_tracking_window_by_id(service->windows, window) == nullptr)
    {
        return;
    }
    reach_window_layout_set_arriving(service, window, 1);
    const reach_snap_layout layout = reach_window_layout_shown(&arrival.place.layout, monitor);
    if (arrival.batch == 0)
    {
        reach_snap_target target = {};
        target.monitor = monitor->id;
        target.layout = layout;
        target.spot = arrival.place.spot;
        (void)reach_window_layout_snap_free(service, window, &target);
        return;
    }
    const reach_workspace_id workspace =
        reach_window_tracking_window_workspace(service->windows, window);
    uint32_t group = 0;
    for (const reach_window_layout_entry &entry : service->groups)
    {
        if (entry.batch == arrival.batch)
        {
            if (entry.group.workspace != workspace ||
                !reach_snap_layout_same_shape(&entry.group.layout, &layout))
            {
                return;
            }
            group = entry.group.id;
        }
    }
    if (group == 0)
    {
        reach_window_layout_entry *entry =
            reach_window_layout_add_group(service, monitor, &layout, workspace);
        entry->batch = arrival.batch;
        group = entry->group.id;
    }
    if (reach_window_layout_join(service, group, arrival.place.spot, window) != REACH_OK)
    {
        reach_window_layout_set_arriving(service, window, 0);
        reach_window_layout_drop_empty(service);
    }
}

void reach_window_layout_apply_config(reach_window_layout *service,
                                      const reach_config_snapshot *snapshot)
{
    REACH_ASSERT_UI_THREAD();
    if (service == nullptr || snapshot == nullptr)
    {
        return;
    }
    service->saved.assign(snapshot->saved_layouts,
                          snapshot->saved_layouts + snapshot->saved_layout_count);
    service->places.assign(snapshot->window_places,
                           snapshot->window_places + snapshot->window_place_count);
}

static void reach_window_layout_describe(const reach_window_layout *service,
                                         const reach_window_snapshot *window,
                                         reach_saved_layout_spot *out)
{
    out->app = reach_window_layout_app(&window->identity);
    reach_application_observation observation = {};
    observation.process_id = window->process_id;
    observation.relaunch = window->relaunch;
    (void)reach_copy_utf16(observation.runtime_path, REACH_APPLICATION_TEXT_CAPACITY,
                           out->app.runtime_path);
    (void)reach_copy_utf16(observation.app_user_model_id, REACH_APPLICATION_TEXT_CAPACITY,
                           out->app.app_user_model_id);
    (void)reach_copy_utf16(observation.icon_ref, REACH_APPLICATION_TEXT_CAPACITY, window->icon_ref);
    reach_application application = {};
    if (REACH_PORT_PRESENT(service->resolver) &&
        service->resolver.ops.resolve(service->resolver.resolver, &observation, &application) ==
            REACH_OK)
    {
        out->launch = application.launch;
        (void)reach_copy_utf16(out->icon_ref, REACH_APPLICATION_TEXT_CAPACITY,
                               application.icon_ref);
        (void)reach_copy_utf16(out->name, REACH_SAVED_LAYOUT_NAME_CAPACITY,
                               application.display_name);
    }
    if (out->launch.path[0] == 0)
    {
        out->launch.kind = REACH_APPLICATION_LAUNCH_EXECUTABLE;
        (void)reach_copy_utf16(out->launch.path, REACH_APPLICATION_TEXT_CAPACITY,
                               out->app.runtime_path);
    }
    if (out->launch.kind == REACH_APPLICATION_LAUNCH_PACKAGED)
    {
        (void)reach_copy_utf16(out->icon_ref, REACH_APPLICATION_TEXT_CAPACITY, out->launch.path);
    }
    if (out->icon_ref[0] == 0)
    {
        (void)reach_copy_utf16(out->icon_ref, REACH_APPLICATION_TEXT_CAPACITY, window->icon_ref);
    }
    if (out->name[0] == 0)
    {
        reach_window_tracking_app_display_name(window, out->name, REACH_SAVED_LAYOUT_NAME_CAPACITY);
    }
}

reach_result reach_window_layout_save(reach_window_layout *service, uint32_t group)
{
    REACH_ASSERT_UI_THREAD();
    if (service == nullptr || service->config == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }
    for (const reach_window_layout_entry &entry : service->groups)
    {
        if (entry.group.id != group)
        {
            continue;
        }
        reach_saved_layout layout = {};
        layout.monitor = entry.home_monitor != 0 ? entry.home_monitor : entry.group.monitor;
        layout.layout = reach_window_layout_stored(&entry);
        for (uint32_t spot = 0; spot < REACH_SNAP_LAYOUT_MAX_SPOTS; ++spot)
        {
            const reach_window_snapshot *window =
                reach_window_tracking_window_by_id(service->windows, entry.group.members[spot]);
            if (window != nullptr)
            {
                reach_window_layout_describe(service, window, &layout.spots[spot]);
            }
        }
        return reach_config_service_save_layout(service->config, &layout);
    }
    return REACH_INVALID_ARGUMENT;
}

size_t reach_window_layout_saved_count(const reach_window_layout *service)
{
    REACH_ASSERT_UI_THREAD();
    return service != nullptr ? service->saved.size() : 0;
}

const reach_saved_layout *reach_window_layout_saved_at(const reach_window_layout *service,
                                                       size_t index)
{
    REACH_ASSERT_UI_THREAD();
    return service != nullptr && index < service->saved.size() ? &service->saved[index] : nullptr;
}

reach_result reach_window_layout_remove_saved(reach_window_layout *service, uint32_t id)
{
    REACH_ASSERT_UI_THREAD();
    if (service == nullptr || service->config == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }
    for (size_t index = 0; index < service->saved.size(); ++index)
    {
        if (service->saved[index].id == id)
        {
            service->saved.erase(service->saved.begin() + index);
            break;
        }
    }
    return reach_config_service_remove_layout(service->config, id);
}

static int32_t reach_window_layout_taken(const reach_window_id *taken, reach_window_id window)
{
    for (uint32_t spot = 0; spot < REACH_SNAP_LAYOUT_MAX_SPOTS; ++spot)
    {
        if (taken[spot] == window)
        {
            return 1;
        }
    }
    return 0;
}

static reach_window_id reach_window_layout_pick_window(const reach_window_layout *service,
                                                       const reach_saved_app *app,
                                                       const reach_window_id *taken)
{
    const uintptr_t *history = reach_window_tracking_focus_history(service->windows);
    const size_t history_count = reach_window_tracking_focus_history_count(service->windows);
    const reach_window_snapshot *windows = reach_window_tracking_windows(service->windows);
    const size_t window_count = reach_window_tracking_window_count(service->windows);
    for (size_t index = 0; index < history_count + window_count; ++index)
    {
        const reach_window_id id =
            index < history_count ? history[index] : windows[index - history_count].id;
        const reach_window_snapshot *window =
            reach_window_tracking_window_by_id(service->windows, id);
        if (window != nullptr && !reach_window_layout_taken(taken, id) &&
            reach_saved_app_matches(app, &window->identity) &&
            reach_window_tracking_window_in_active_workspace(service->windows, window) &&
            window->visible && reach_window_layout_can_hold(service, window))
        {
            return id;
        }
    }
    return 0;
}

reach_result reach_window_layout_open_saved(reach_window_layout *service, uint32_t id)
{
    REACH_ASSERT_UI_THREAD();
    const reach_saved_layout *found = nullptr;
    for (size_t index = 0; service != nullptr && index < service->saved.size(); ++index)
    {
        found = service->saved[index].id == id ? &service->saved[index] : found;
    }
    if (found == nullptr || service->monitors.empty())
    {
        return REACH_INVALID_ARGUMENT;
    }
    const reach_monitor_info *monitor = reach_window_layout_monitor(service, found->monitor);
    for (size_t index = 0; monitor == nullptr && index < service->monitors.size(); ++index)
    {
        monitor = service->monitors[index].primary ? &service->monitors[index] : nullptr;
    }
    monitor = monitor != nullptr ? monitor : &service->monitors[0];
    const reach_snap_layout layout = reach_window_layout_shown(&found->layout, monitor);

    reach_window_layout_fill_end(service);
    reach_window_id members[REACH_SNAP_LAYOUT_MAX_SPOTS] = {};
    size_t member_count = 0;
    for (uint32_t spot = 0; spot < REACH_SNAP_LAYOUT_MAX_SPOTS; ++spot)
    {
        const reach_saved_app *app = &found->spots[spot].app;
        members[spot] =
            reach_saved_app_empty(app) ? 0 : reach_window_layout_pick_window(service, app, members);
        member_count += members[spot] != 0;
    }

    const uint32_t batch = service->next_batch++;
    if (member_count > 0)
    {
        for (reach_window_id member : members)
        {
            reach_window_layout_leave(service, member);
        }
        reach_window_layout_entry *entry = reach_window_layout_add_group(
            service, monitor, &layout, reach_window_tracking_active_workspace(service->windows));
        entry->batch = batch;
        std::memcpy(entry->group.members, members, sizeof(members));
        const uint32_t group = entry->group.id;
        reach_window_layout_drop_empty(service);
        reach_window_layout_restore_group(service, group);
    }

    const double deadline = reach_motion_now_seconds() + REACH_WINDOW_LAYOUT_LAUNCH_SECONDS;
    for (uint32_t spot = 0; spot < REACH_SNAP_LAYOUT_MAX_SPOTS; ++spot)
    {
        const reach_saved_layout_spot *item = &found->spots[spot];
        if (members[spot] != 0 || reach_saved_app_empty(&item->app))
        {
            continue;
        }
        reach_app_launch_request request = {};
        (void)reach_copy_utf16(request.path, 260, item->launch.path);
        (void)reach_copy_utf16(request.arguments, 260, item->launch.arguments);
        (void)reach_copy_utf16(request.app_user_model_id, 260, item->app.app_user_model_id);
        request.launch_kind = item->launch.kind;
        request.force_new_instance = reach_window_layout_app_open(service, &item->app, 0);
        uint64_t request_id = 0;
        if (reach_app_control_schedule_launch(service->apps, &request, &request_id) != REACH_OK)
        {
            continue;
        }
        reach_window_layout_arrival expected = {};
        expected.place.app = item->app;
        expected.place.monitor = monitor->id;
        expected.place.spot = spot;
        expected.place.layout = found->layout;
        expected.batch = batch;
        expected.deadline = deadline;
        service->expected.push_back(expected);
    }
    return REACH_OK;
}
