#include "reach/services/window_tracking.h"
#include "reach/ports/port_contract.h"
#include "window_tracking_internal.h"

#include "reach/support/buffer_capacity.h"
#include "reach/support/util.h"

#include <algorithm>
#include <condition_variable>
#include <memory>
#include <mutex>
#include <new>
#include <thread>
#include <vector>

template <typename T> class reach_tracking_buffer
{
  public:
    bool prepare(size_t required, size_t preserve = 0)
    {
        required = std::max(required, preserve);
        if (required > SIZE_MAX / sizeof(T))
            return false;
        const size_t next = reach_buffer_capacity(capacity, required, SIZE_MAX / sizeof(T));
        if (next == capacity)
            return true;
        std::unique_ptr<T[]> replacement(next != 0 ? new (std::nothrow) T[next] : nullptr);
        if (next != 0 && !replacement)
            return required <= capacity;
        if (preserve != 0)
            std::copy_n(storage.get(), preserve, replacement.get());
        storage.swap(replacement);
        capacity = next;
        return true;
    }

    T *get()
    {
        return storage.get();
    }
    const T *get() const
    {
        return storage.get();
    }
    T &operator[](size_t index)
    {
        return storage[index];
    }
    const T &operator[](size_t index) const
    {
        return storage[index];
    }

  private:
    std::unique_ptr<T[]> storage;
    size_t capacity = 0;
};

struct reach_window_attention
{
    uintptr_t window;
    uint32_t request;
};

struct reach_window_index_entry
{
    uintptr_t id;
    size_t window;
    size_t workspace;
};

struct reach_window_tracking
{
    reach_tracking_buffer<reach_window_index_entry> index_entries;
    size_t index_size;

    reach_window_manager_port window_manager;

    reach_tracking_buffer<reach_window_snapshot> snapshots;
    bool retry_refresh;
    reach_tracking_buffer<reach_rect_f32> frame_sets[2];
    reach_tracking_buffer<uint32_t> group_id_sets[2];
    reach_tracking_buffer<size_t> parents;
    reach_tracking_buffer<uint32_t> component_group_ids;
    size_t active_set;

    reach_window_snapshot *open_windows;
    uint32_t *group_ids;
    size_t open_window_count;

    uint32_t next_group_id;
    uintptr_t foreground_window;
    uintptr_t current_foreground_window;
    reach_tracking_buffer<uintptr_t> focus_history;
    size_t focus_history_count;
    reach_tracking_buffer<reach_window_attention> attention;
    size_t attention_count;
    uint32_t attention_generation;

    reach_workspace_id workspaces[REACH_MAX_WORKSPACES];
    size_t workspace_list_count;
    reach_workspace_id next_workspace_id;
    reach_workspace_id active_workspace;
    reach_tracking_buffer<uintptr_t> workspace_windows;
    reach_tracking_buffer<reach_workspace_id> workspace_ids;
    size_t workspace_window_count;
};

static const uint16_t *reach_window_tracking_icon_ref(const reach_window_snapshot *window)
{
    const uint16_t *runtime_path =
        reach_application_identity_primary_runtime_path(&window->identity);
    return window->icon_ref[0] != 0 || runtime_path == nullptr ? window->icon_ref : runtime_path;
}

reach_result reach_window_tracking_create(reach_window_manager_port window_manager,
                                          reach_window_tracking **out_service)
{
    REACH_ASSERT_UI_THREAD();
    if (out_service == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }
    reach_window_tracking *service = new (std::nothrow) reach_window_tracking();
    if (service == nullptr)
    {
        return REACH_ERROR;
    }
    service->window_manager = window_manager;
    service->next_group_id = 1;
    service->active_set = 0;
    service->workspaces[0] = REACH_WORKSPACE_DEFAULT;
    service->workspace_list_count = 1;
    service->next_workspace_id = 1u;
    service->active_workspace = REACH_WORKSPACE_DEFAULT;
    service->workspace_window_count = 0;
    *out_service = service;
    return REACH_OK;
}

void reach_window_tracking_destroy(reach_window_tracking *service)
{
    REACH_ASSERT_UI_THREAD();
    delete service;
}

const reach_window_snapshot *reach_window_tracking_windows(const reach_window_tracking *service)
{
    REACH_ASSERT_UI_THREAD();
    static const reach_window_snapshot empty = {};
    if (service == nullptr)
        return nullptr;
    return service->open_windows != nullptr ? service->open_windows : &empty;
}

size_t reach_window_tracking_window_count(const reach_window_tracking *service)
{
    REACH_ASSERT_UI_THREAD();
    return service != nullptr ? service->open_window_count : 0;
}

int32_t reach_window_tracking_window_is_offscreen(const reach_window_tracking *service,
                                                  uintptr_t window_id)
{
    REACH_ASSERT_UI_THREAD();
    const reach_window_snapshot *window = reach_window_tracking_window_by_id(service, window_id);
    return window != nullptr && (window->minimized || window->behind_desktop) ? 1 : 0;
}

size_t reach_window_tracking_collect_parkable(const reach_window_tracking *service,
                                              uintptr_t *out_windows, size_t out_window_count)
{
    REACH_ASSERT_UI_THREAD();
    if (service == nullptr || out_windows == nullptr || out_window_count == 0)
    {
        return 0;
    }

    size_t window_count = 0;
    for (size_t index = 0; index < service->open_window_count && window_count < out_window_count;
         ++index)
    {
        const reach_window_snapshot *window = &service->open_windows[index];
        if (window->id == 0 || !window->visible || window->minimized || window->behind_desktop ||
            reach_window_tracking_window_on_every_workspace(window))
        {
            continue;
        }
        if (reach_window_tracking_window_workspace(service, window->id) !=
            service->active_workspace)
        {
            continue;
        }
        out_windows[window_count++] = window->id;
    }
    return window_count;
}

size_t reach_window_tracking_collect_presented_every_workspace(const reach_window_tracking *service,
                                                               uintptr_t *out_windows,
                                                               size_t out_window_count)
{
    REACH_ASSERT_UI_THREAD();
    if (service == nullptr || out_windows == nullptr || out_window_count == 0)
    {
        return 0;
    }

    size_t window_count = 0;
    for (size_t index = 0; index < service->open_window_count && window_count < out_window_count;
         ++index)
    {
        const reach_window_snapshot *window = &service->open_windows[index];
        if (window->id != 0 && window->visible && !window->minimized && !window->behind_desktop &&
            reach_window_tracking_window_on_every_workspace(window))
        {
            out_windows[window_count++] = window->id;
        }
    }
    return window_count;
}

size_t reach_window_tracking_collect_parked(const reach_window_tracking *service,
                                            uintptr_t *out_windows, size_t out_window_count)
{
    if (service == nullptr || out_windows == nullptr || out_window_count == 0)
    {
        return 0;
    }

    size_t window_count = 0;
    for (size_t index = 0; index < service->open_window_count && window_count < out_window_count;
         ++index)
    {
        const reach_window_snapshot *window = &service->open_windows[index];
        if (window->id == 0 || !window->visible || window->minimized || !window->behind_desktop ||
            reach_window_tracking_window_on_every_workspace(window))
        {
            continue;
        }
        if (reach_window_tracking_window_workspace(service, window->id) !=
            service->active_workspace)
        {
            continue;
        }
        out_windows[window_count++] = window->id;
    }
    return window_count;
}

size_t reach_window_tracking_collect_restorable_in(const reach_window_tracking *service,
                                                   reach_workspace_id workspace,
                                                   uintptr_t *out_windows, size_t cap)
{
    REACH_ASSERT_UI_THREAD();
    if (service == nullptr || out_windows == nullptr || cap == 0)
    {
        return 0;
    }

    size_t window_count = 0;
    for (size_t index = 0; index < service->open_window_count && window_count < cap; ++index)
    {
        const reach_window_snapshot *window = &service->open_windows[index];
        if (window->id == 0 || !window->visible || window->minimized ||
            reach_window_tracking_window_on_every_workspace(window))
        {
            continue;
        }
        if (reach_window_tracking_window_workspace(service, window->id) != workspace)
        {
            continue;
        }
        out_windows[window_count++] = window->id;
    }
    return window_count;
}

size_t reach_window_tracking_collect_parkable_outside(const reach_window_tracking *service,
                                                      reach_workspace_id workspace,
                                                      uintptr_t *out_windows, size_t cap)
{
    if (service == nullptr || out_windows == nullptr || cap == 0)
    {
        return 0;
    }

    size_t window_count = 0;
    for (size_t index = 0; index < service->open_window_count && window_count < cap; ++index)
    {
        const reach_window_snapshot *window = &service->open_windows[index];
        if (window->id == 0 || !window->visible || window->minimized || window->behind_desktop ||
            reach_window_tracking_window_on_every_workspace(window))
        {
            continue;
        }
        if (reach_window_tracking_window_workspace(service, window->id) == workspace)
        {
            continue;
        }
        out_windows[window_count++] = window->id;
    }
    return window_count;
}

static int32_t reach_window_tracking_rects_overlap(reach_rect_f32 a, reach_rect_f32 b)
{
    return a.x < b.x + b.width && a.x + a.width > b.x && a.y < b.y + b.height &&
           a.y + a.height > b.y;
}

static int32_t reach_window_tracking_rect_centered_on_monitor(reach_rect_f32 bounds,
                                                              reach_rect_f32 monitor)
{
    float center_x = bounds.x + bounds.width * 0.5f;
    float center_y = bounds.y + bounds.height * 0.5f;
    return center_x >= monitor.x && center_x < monitor.x + monitor.width && center_y >= monitor.y &&
           center_y < monitor.y + monitor.height;
}

int32_t reach_window_tracking_any_trespassing(const reach_window_tracking *service,
                                              reach_rect_f32 monitor_bounds,
                                              reach_rect_f32 protected_band,
                                              uintptr_t excluded_window)
{
    REACH_ASSERT_UI_THREAD();
    if (service == nullptr || !REACH_PORT_PRESENT(service->window_manager))
    {
        return 0;
    }

    for (size_t index = 0; index < service->open_window_count; ++index)
    {
        const reach_window_snapshot *window = &service->open_windows[index];
        if (window->id == 0 || window->id == excluded_window || !window->visible ||
            window->minimized || window->behind_desktop ||
            reach_window_tracking_window_workspace(service, window->id) !=
                service->active_workspace)
        {
            continue;
        }

        reach_rect_f32 bounds = {};
        if (service->window_manager.ops.outer_bounds(service->window_manager.manager, window->id,
                                                     &bounds) != REACH_OK ||
            !reach_window_tracking_rect_centered_on_monitor(bounds, monitor_bounds) ||
            !reach_window_tracking_rects_overlap(bounds, protected_band))
        {
            continue;
        }
        return 1;
    }
    return 0;
}

static int32_t reach_window_tracking_presented_on_monitor(const reach_window_tracking *service,
                                                          const reach_window_snapshot *window,
                                                          reach_rect_f32 monitor_bounds)
{
    if (window == nullptr || window->id == 0 || !window->visible || window->minimized ||
        window->behind_desktop ||
        reach_window_tracking_window_workspace(service, window->id) != service->active_workspace)
    {
        return 0;
    }
    reach_rect_f32 bounds = {};
    return service->window_manager.ops.outer_bounds(service->window_manager.manager, window->id,
                                                    &bounds) == REACH_OK &&
           reach_window_tracking_rect_centered_on_monitor(bounds, monitor_bounds);
}

static int32_t reach_window_tracking_non_game_fullscreen(const reach_window_snapshot *window)
{
    return window->fullscreen && !window->fullscreen_game;
}

int32_t reach_window_tracking_front_non_game_fullscreen(const reach_window_tracking *service,
                                                        reach_rect_f32 monitor_bounds)
{
    REACH_ASSERT_UI_THREAD();
    if (service == nullptr || !REACH_PORT_PRESENT(service->window_manager))
    {
        return 0;
    }

    for (size_t rank = 0; rank <= service->focus_history_count; ++rank)
    {
        uintptr_t window_id =
            rank == 0 ? service->foreground_window : service->focus_history[rank - 1];
        const reach_window_snapshot *window =
            reach_window_tracking_window_by_id(service, window_id);
        if (reach_window_tracking_presented_on_monitor(service, window, monitor_bounds))
        {
            return reach_window_tracking_non_game_fullscreen(window);
        }
    }

    for (size_t index = 0; index < service->open_window_count; ++index)
    {
        const reach_window_snapshot *window = &service->open_windows[index];
        if (reach_window_tracking_non_game_fullscreen(window) &&
            reach_window_tracking_presented_on_monitor(service, window, monitor_bounds))
        {
            return 1;
        }
    }
    return 0;
}

static size_t reach_tracking_index_slot(const reach_window_tracking *service, uintptr_t id)
{
    size_t slot = (id ^ (id >> 16)) % service->index_size;
    while (service->index_entries[slot].id && service->index_entries[slot].id != id)
        if (++slot == service->index_size)
            slot = 0;
    return slot;
}

static void reach_tracking_index_workspace(reach_window_tracking *service, size_t index)
{
    if (!service->index_size)
        return;
    auto &entry =
        service
            ->index_entries[reach_tracking_index_slot(service, service->workspace_windows[index])];
    if (entry.id)
        entry.workspace = index;
}

static int32_t reach_window_tracking_open_window_index(const reach_window_tracking *service,
                                                       uintptr_t window_id, size_t *out_index)
{
    if (service == nullptr || window_id == 0)
    {
        return 0;
    }

    if (service->index_size)
    {
        auto &entry = service->index_entries[reach_tracking_index_slot(service, window_id)];
        if (!entry.id)
            return 0;
        if (out_index)
            *out_index = entry.window;
        return 1;
    }
    for (size_t index = 0; index < service->open_window_count; ++index)
    {
        if (service->open_windows[index].id == window_id)
        {
            if (out_index != nullptr)
            {
                *out_index = index;
            }
            return 1;
        }
    }
    return 0;
}

const reach_window_snapshot *
reach_window_tracking_window_by_id(const reach_window_tracking *service, uintptr_t window_id)
{
    REACH_ASSERT_UI_THREAD();
    size_t index;
    return reach_window_tracking_open_window_index(service, window_id, &index)
               ? &service->open_windows[index]
               : nullptr;
}

reach_result reach_window_tracking_window_frame_bounds(const reach_window_tracking *service,
                                                       uintptr_t window_id,
                                                       reach_rect_f32 *out_bounds)
{
    REACH_ASSERT_UI_THREAD();
    if (service == nullptr || out_bounds == nullptr || window_id == 0)
    {
        return REACH_INVALID_ARGUMENT;
    }
    *out_bounds = {};
    size_t index;
    if (!reach_window_tracking_open_window_index(service, window_id, &index))
        return REACH_ERROR;
    *out_bounds = service->frame_sets[service->active_set][index];
    return out_bounds->width > 0.0f && out_bounds->height > 0.0f ? REACH_OK : REACH_ERROR;
}

static int32_t reach_window_tracking_match_rank(const reach_application &pin,
                                                const reach_window_snapshot &window)
{
    const auto &id = pin.identity;
    if (id.app_user_model_id[0] && window.identity.app_user_model_id[0])
        return reach_application_identity_matches(&id, &window.identity) ? 4 : 0;

    const auto &launch = pin.launch;
    const auto &relaunch = window.relaunch;
    if (launch.arguments[0] && !reach_utf16_equal(launch.arguments, relaunch.arguments))
        return 0;
    if (reach_application_identity_shares_path(&id, &window.identity))
        return !id.app_user_model_id[0] && !window.identity.app_user_model_id[0] ? 3 : 2;

    return !id.app_user_model_id[0] && launch.kind == REACH_APPLICATION_LAUNCH_EXECUTABLE &&
           launch.path[0] && !launch.arguments[0] &&
           relaunch.kind == REACH_APPLICATION_LAUNCH_EXECUTABLE && relaunch.path[0] &&
           !relaunch.arguments[0] && reach_path_equals(launch.path, relaunch.path);
}

int32_t reach_window_tracking_window_matches_app(const reach_pinned_app_model *app,
                                                 const reach_window_snapshot *window)
{
    REACH_ASSERT_UI_THREAD();
    return app && window ? reach_window_tracking_match_rank(app->application, *window) : 0;
}

uintptr_t reach_window_tracking_find_app_window(const reach_window_tracking *service,
                                                const reach_application *app)
{
    REACH_ASSERT_UI_THREAD();
    if (service == nullptr || app == nullptr)
    {
        return 0;
    }

    const reach_window_snapshot *windows = reach_window_tracking_windows(service);
    const size_t count = reach_window_tracking_window_count(service);
    const reach_workspace_id active = reach_window_tracking_active_workspace(service);
    uintptr_t best = 0;
    uint32_t group = 0;
    int rank = 0;
    bool ambiguous = false;
    for (size_t index = 0; index < count; ++index)
    {
        const auto &window = windows[index];
        int quality = reach_window_tracking_match_rank(*app, window);
        if (!window.id || !quality || quality < rank)
            continue;
        if (quality > rank)
        {
            rank = quality;
            group = service->group_ids[index];
            best = window.id;
            ambiguous = false;
        }
        else if (group != service->group_ids[index])
            ambiguous = true;
        else if (reach_window_tracking_window_workspace(service, best) != active &&
                 reach_window_tracking_window_workspace(service, window.id) == active)
            best = window.id;
    }
    return ambiguous ? 0 : best;
}

void reach_window_tracking_app_display_name(const reach_window_snapshot *window, uint16_t *out_name,
                                            size_t out_name_count)
{
    REACH_ASSERT_UI_THREAD();
    if (out_name == nullptr || out_name_count == 0)
    {
        return;
    }

    out_name[0] = 0;
    if (window == nullptr)
    {
        return;
    }

    const uint16_t *runtime_path =
        reach_application_identity_primary_runtime_path(&window->identity);
    reach_copy_path_stem_utf16(out_name, out_name_count, runtime_path);
    if (out_name[0] == 0)
    {
        (void)reach_copy_utf16(out_name, out_name_count, window->title);
    }
}

int32_t reach_window_tracking_windows_same_app(const reach_window_snapshot *a,
                                               const reach_window_snapshot *b)
{
    if (a == nullptr || b == nullptr)
    {
        return 0;
    }
    return reach_application_identity_matches(&a->identity, &b->identity);
}

static size_t reach_window_tracking_group_root(size_t *parents, size_t index)
{
    while (parents[index] != index)
    {
        parents[index] = parents[parents[index]];
        index = parents[index];
    }
    return index;
}

static void reach_window_tracking_group_union(size_t *parents, size_t a, size_t b)
{
    size_t root_a = reach_window_tracking_group_root(parents, a);
    size_t root_b = reach_window_tracking_group_root(parents, b);
    if (root_a == root_b)
    {
        return;
    }
    if (root_a < root_b)
    {
        parents[root_b] = root_a;
    }
    else
    {
        parents[root_a] = root_b;
    }
}

const uint32_t *reach_window_tracking_window_group_ids(const reach_window_tracking *service)
{
    REACH_ASSERT_UI_THREAD();
    return service != nullptr ? service->group_ids : nullptr;
}

uint32_t reach_window_tracking_window_group_id(const reach_window_tracking *service,
                                               uintptr_t window_id)
{
    if (service == nullptr || window_id == 0)
    {
        return 0;
    }
    for (size_t index = 0; index < service->open_window_count; ++index)
    {
        if (service->open_windows[index].id == window_id)
        {
            return service->group_ids[index];
        }
    }
    return 0;
}

static size_t reach_window_tracking_window_entry_index(const reach_window_tracking *service,
                                                       uintptr_t window_id)
{
    if (service->index_size)
    {
        const auto &entry = service->index_entries[reach_tracking_index_slot(service, window_id)];
        if (entry.id)
            return entry.workspace;
    }
    for (size_t index = 0; index < service->workspace_window_count; ++index)
    {
        if (service->workspace_windows[index] == window_id)
        {
            return index;
        }
    }
    return SIZE_MAX;
}

static void reach_window_tracking_push_focus_history_front(reach_window_tracking *service,
                                                           uintptr_t window_id);

reach_workspace_id reach_window_tracking_active_workspace(const reach_window_tracking *service)
{
    REACH_ASSERT_UI_THREAD();
    return service != nullptr ? service->active_workspace : REACH_WORKSPACE_DEFAULT;
}

reach_workspace_id reach_window_tracking_window_workspace(const reach_window_tracking *service,
                                                          uintptr_t window_id)
{
    REACH_ASSERT_UI_THREAD();
    if (service == nullptr || window_id == 0)
    {
        return REACH_WORKSPACE_DEFAULT;
    }
    size_t index = reach_window_tracking_window_entry_index(service, window_id);
    if (index < service->workspace_window_count)
    {
        return service->workspace_ids[index];
    }
    return service->active_workspace;
}

int32_t reach_window_tracking_window_on_every_workspace(const reach_window_snapshot *window)
{
    REACH_ASSERT_UI_THREAD();
    return window != nullptr && window->topmost && !window->fullscreen_game;
}

int32_t reach_window_tracking_window_in_active_workspace(const reach_window_tracking *service,
                                                         const reach_window_snapshot *window)
{
    REACH_ASSERT_UI_THREAD();
    return window != nullptr && service != nullptr &&
           (reach_window_tracking_window_on_every_workspace(window) ||
            reach_window_tracking_window_workspace(service, window->id) ==
                service->active_workspace);
}

int32_t reach_window_tracking_window_shown(const reach_window_tracking *service,
                                           uintptr_t window_id)
{
    REACH_ASSERT_UI_THREAD();
    const reach_window_snapshot *window = reach_window_tracking_window_by_id(service, window_id);
    return window != nullptr && window->visible && !window->minimized &&
           reach_window_tracking_window_in_active_workspace(service, window);
}

size_t reach_window_tracking_collect_workspace_windows(const reach_window_tracking *service,
                                                       reach_workspace_id workspace,
                                                       uintptr_t *out_windows, size_t cap)
{
    REACH_ASSERT_UI_THREAD();
    if (service == nullptr || out_windows == nullptr || cap == 0)
    {
        return 0;
    }

    size_t window_count = 0;
    for (size_t entry = 0; entry < service->workspace_window_count && window_count < cap; ++entry)
    {
        if (service->workspace_ids[entry] != workspace)
            continue;
        const reach_window_snapshot *window =
            reach_window_tracking_window_by_id(service, service->workspace_windows[entry]);
        if (window != nullptr && window->visible)
        {
            out_windows[window_count++] = window->id;
        }
    }
    if (workspace != service->active_workspace)
    {
        return window_count;
    }
    for (size_t index = 0; index < service->open_window_count && window_count < cap; ++index)
    {
        const reach_window_snapshot *window = &service->open_windows[index];
        if (window->id != 0 && window->visible &&
            reach_window_tracking_window_entry_index(service, window->id) >=
                service->workspace_window_count)
        {
            out_windows[window_count++] = window->id;
        }
    }
    return window_count;
}

size_t reach_window_tracking_workspace_count(const reach_window_tracking *service)
{
    REACH_ASSERT_UI_THREAD();
    return service != nullptr ? service->workspace_list_count : 0;
}

reach_workspace_id reach_window_tracking_workspace_at(const reach_window_tracking *service,
                                                      size_t index)
{
    REACH_ASSERT_UI_THREAD();
    if (service == nullptr || index >= service->workspace_list_count)
    {
        return REACH_WORKSPACE_INVALID;
    }
    return service->workspaces[index];
}

size_t reach_window_tracking_workspace_index(const reach_window_tracking *service,
                                             reach_workspace_id workspace)
{
    REACH_ASSERT_UI_THREAD();
    if (service == nullptr)
    {
        return SIZE_MAX;
    }
    for (size_t index = 0; index < service->workspace_list_count; ++index)
    {
        if (service->workspaces[index] == workspace)
        {
            return index;
        }
    }
    return SIZE_MAX;
}

reach_result reach_window_tracking_create_workspace(reach_window_tracking *service,
                                                    reach_workspace_id *out_workspace)
{
    REACH_ASSERT_UI_THREAD();
    if (out_workspace != nullptr)
    {
        *out_workspace = REACH_WORKSPACE_INVALID;
    }
    if (service == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }
    if (service->workspace_list_count >= REACH_MAX_WORKSPACES)
    {
        return REACH_ERROR;
    }
    reach_workspace_id workspace = service->next_workspace_id++;
    service->workspaces[service->workspace_list_count++] = workspace;
    if (out_workspace != nullptr)
    {
        *out_workspace = workspace;
    }
    return REACH_OK;
}

reach_result reach_window_tracking_close_workspace(reach_window_tracking *service,
                                                   reach_workspace_id workspace,
                                                   reach_workspace_id *out_target_workspace)
{
    REACH_ASSERT_UI_THREAD();
    if (out_target_workspace != nullptr)
    {
        *out_target_workspace = REACH_WORKSPACE_INVALID;
    }
    if (service == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }
    if (service->workspace_list_count <= 1)
    {
        return REACH_ERROR;
    }
    size_t index = reach_window_tracking_workspace_index(service, workspace);
    if (index == SIZE_MAX)
    {
        return REACH_INVALID_ARGUMENT;
    }
    reach_workspace_id neighbor =
        index > 0 ? service->workspaces[index - 1] : service->workspaces[1];
    for (size_t entry = 0; entry < service->workspace_window_count; ++entry)
    {
        if (service->workspace_ids[entry] == workspace)
        {
            service->workspace_ids[entry] = neighbor;
        }
    }
    for (size_t shift = index; shift + 1 < service->workspace_list_count; ++shift)
    {
        service->workspaces[shift] = service->workspaces[shift + 1];
    }
    service->workspace_list_count--;
    if (service->active_workspace == workspace)
    {
        service->active_workspace = neighbor;
    }
    if (out_target_workspace != nullptr)
    {
        *out_target_workspace = neighbor;
    }
    return REACH_OK;
}

reach_result reach_window_tracking_move_workspace(reach_window_tracking *service,
                                                  reach_workspace_id workspace, size_t target_index)
{
    REACH_ASSERT_UI_THREAD();
    size_t index = reach_window_tracking_workspace_index(service, workspace);
    if (index == SIZE_MAX || target_index >= service->workspace_list_count)
    {
        return REACH_INVALID_ARGUMENT;
    }
    for (; index < target_index; ++index)
    {
        service->workspaces[index] = service->workspaces[index + 1];
    }
    for (; index > target_index; --index)
    {
        service->workspaces[index] = service->workspaces[index - 1];
    }
    service->workspaces[target_index] = workspace;
    return REACH_OK;
}

reach_result reach_window_tracking_set_active_workspace(reach_window_tracking *service,
                                                        reach_workspace_id workspace)
{
    if (service == nullptr || reach_window_tracking_workspace_index(service, workspace) == SIZE_MAX)
    {
        return REACH_INVALID_ARGUMENT;
    }
    if (service->active_workspace == workspace)
    {
        return REACH_OK;
    }
    reach_window_tracking_push_focus_history_front(service, service->foreground_window);
    service->foreground_window = 0;
    service->active_workspace = workspace;
    return REACH_OK;
}

reach_result reach_window_tracking_move_window_to_workspace(reach_window_tracking *service,
                                                            uintptr_t window_id,
                                                            reach_workspace_id target_workspace)
{
    REACH_ASSERT_UI_THREAD();
    if (service == nullptr || window_id == 0)
    {
        return REACH_INVALID_ARGUMENT;
    }
    if (reach_window_tracking_workspace_index(service, target_workspace) == SIZE_MAX)
    {
        return REACH_INVALID_ARGUMENT;
    }
    int32_t found = 0;
    for (size_t entry = 0; entry < service->workspace_window_count; ++entry)
    {
        uintptr_t tracked = service->workspace_windows[entry];
        if (tracked == window_id)
        {
            service->workspace_ids[entry] = target_workspace;
            found = 1;
            continue;
        }
        const reach_window_snapshot *snapshot =
            reach_window_tracking_window_by_id(service, tracked);
        if (snapshot != nullptr && snapshot->owner_window == window_id)
        {
            service->workspace_ids[entry] = target_workspace;
        }
    }
    if (!found && reach_window_tracking_open_window_index(service, window_id, nullptr) &&
        service->workspace_window_count < service->open_window_count)
    {
        service->workspace_windows[service->workspace_window_count] = window_id;
        service->workspace_ids[service->workspace_window_count] = target_workspace;
        reach_tracking_index_workspace(service, service->workspace_window_count);
        service->workspace_window_count++;
    }
    return REACH_OK;
}

static void reach_window_tracking_remove_focus_history_window(reach_window_tracking *service,
                                                              uintptr_t window_id)
{
    if (service == nullptr || window_id == 0)
    {
        return;
    }

    size_t write = 0;
    for (size_t read = 0; read < service->focus_history_count; ++read)
    {
        if (service->focus_history[read] != window_id)
        {
            service->focus_history[write++] = service->focus_history[read];
        }
    }
    for (size_t index = write; index < service->focus_history_count; ++index)
    {
        service->focus_history[index] = 0;
    }
    service->focus_history_count = write;
}

static void reach_window_tracking_push_focus_history_front(reach_window_tracking *service,
                                                           uintptr_t window_id)
{
    if (service == nullptr || window_id == 0 ||
        !reach_window_tracking_open_window_index(service, window_id, nullptr))
    {
        return;
    }

    reach_window_tracking_remove_focus_history_window(service, window_id);
    size_t count = service->focus_history_count;
    if (count >= service->open_window_count)
    {
        count = service->open_window_count - 1;
    }
    for (size_t index = count; index > 0; --index)
    {
        service->focus_history[index] = service->focus_history[index - 1];
    }
    service->focus_history[0] = window_id;
    service->focus_history_count = count + 1;
}

static void reach_window_tracking_prune_focus_history(reach_window_tracking *service)
{
    if (service == nullptr)
    {
        return;
    }

    size_t write = 0;
    for (size_t read = 0; read < service->focus_history_count; ++read)
    {
        uintptr_t window = service->focus_history[read];
        if (window != 0 && window != service->foreground_window &&
            reach_window_tracking_open_window_index(service, window, nullptr))
        {
            int32_t duplicate = 0;
            for (size_t prior = 0; prior < write; ++prior)
            {
                if (service->focus_history[prior] == window)
                {
                    duplicate = 1;
                    break;
                }
            }
            if (!duplicate)
            {
                service->focus_history[write++] = window;
            }
        }
    }
    for (size_t index = write; index < service->focus_history_count; ++index)
    {
        service->focus_history[index] = 0;
    }
    service->focus_history_count = write;
}

void reach_window_tracking_note_foreground(reach_window_tracking *service,
                                           uintptr_t foreground_window)
{
    REACH_ASSERT_UI_THREAD();
    if (service == nullptr)
    {
        return;
    }

    uintptr_t previous = service->foreground_window;
    if (previous != foreground_window)
    {
        reach_window_tracking_push_focus_history_front(service, previous);
    }

    service->foreground_window = foreground_window;
    reach_window_tracking_remove_focus_history_window(service, foreground_window);
    reach_window_tracking_prune_focus_history(service);
}

static int32_t reach_window_tracking_window_visited(const reach_window_tracking *service,
                                                    uintptr_t window)
{
    return window == service->current_foreground_window ||
           (reach_window_tracking_window_workspace(service, window) == service->active_workspace &&
            reach_window_tracking_window_is_foreground(service, window));
}

static void reach_window_tracking_prune_attention(reach_window_tracking *service)
{
    size_t write = 0;
    for (size_t read = 0; read < service->attention_count; ++read)
    {
        const reach_window_attention attention = service->attention[read];
        if (reach_window_tracking_open_window_index(service, attention.window, nullptr) &&
            !reach_window_tracking_window_visited(service, attention.window))
        {
            service->attention[write++] = attention;
        }
    }
    if (write != service->attention_count)
    {
        service->attention_count = write;
        ++service->attention_generation;
    }
}

int32_t reach_window_tracking_note_attention(reach_window_tracking *service, uintptr_t window,
                                             uintptr_t root_owner)
{
    REACH_ASSERT_UI_THREAD();
    if (service == nullptr)
    {
        return 0;
    }
    const uintptr_t target =
        reach_window_tracking_open_window_index(service, window, nullptr) ? window : root_owner;
    if (!reach_window_tracking_open_window_index(service, target, nullptr) ||
        reach_window_tracking_window_visited(service, target) ||
        reach_window_tracking_attention_request(service, target) != 0 ||
        service->attention_count >= service->open_window_count)
    {
        return 0;
    }
    service->attention[service->attention_count++] = {target, ++service->attention_generation};
    return 1;
}

uint32_t reach_window_tracking_attention_request(const reach_window_tracking *service,
                                                 uintptr_t window)
{
    REACH_ASSERT_UI_THREAD();
    if (service == nullptr || window == 0)
    {
        return 0;
    }
    for (size_t index = 0; index < service->attention_count; ++index)
    {
        if (service->attention[index].window == window)
        {
            return service->attention[index].request;
        }
    }
    return 0;
}

uint32_t reach_window_tracking_attention_generation(const reach_window_tracking *service)
{
    REACH_ASSERT_UI_THREAD();
    return service != nullptr ? service->attention_generation : 0;
}

void reach_window_tracking_note_current_foreground(reach_window_tracking *service, uintptr_t window)
{
    REACH_ASSERT_UI_THREAD();
    if (service != nullptr)
    {
        service->current_foreground_window = window;
        reach_window_tracking_prune_attention(service);
    }
}

uintptr_t reach_window_tracking_current_foreground(const reach_window_tracking *service)
{
    REACH_ASSERT_UI_THREAD();
    return service != nullptr ? service->current_foreground_window : 0;
}

int32_t reach_window_tracking_window_is_foreground(const reach_window_tracking *service,
                                                   uintptr_t window)
{
    REACH_ASSERT_UI_THREAD();
    if (service == nullptr || window == 0)
    {
        return 0;
    }
    return REACH_PORT_PRESENT(service->window_manager)
               ? service->window_manager.ops.is_foreground(service->window_manager.manager, window)
               : service->current_foreground_window == window;
}

uintptr_t reach_window_tracking_foreground(const reach_window_tracking *service)
{
    REACH_ASSERT_UI_THREAD();
    return service != nullptr ? service->foreground_window : 0;
}

const uintptr_t *reach_window_tracking_focus_history(const reach_window_tracking *service)
{
    REACH_ASSERT_UI_THREAD();
    return service != nullptr ? service->focus_history.get() : nullptr;
}

size_t reach_window_tracking_focus_history_count(const reach_window_tracking *service)
{
    REACH_ASSERT_UI_THREAD();
    return service != nullptr ? service->focus_history_count : 0;
}

static int32_t reach_window_tracking_foreground_candidate(const reach_window_tracking *service,
                                                          const reach_window_snapshot *window)
{
    if (window == nullptr || !window->visible || window->minimized || window->behind_desktop)
    {
        return 0;
    }
    return reach_window_tracking_window_in_active_workspace(service, window);
}

static uint64_t reach_window_tracking_hash_text(const uint16_t *text, int32_t path)
{
    uint64_t hash = 14695981039346656037ull ^ (path ? 1ull : 0ull);
    for (size_t index = 0; text[index] != 0; ++index)
    {
        uint16_t ch = reach_ascii_lower(text[index]);
        if (path && ch == '/')
        {
            ch = '\\';
        }
        hash ^= static_cast<uint64_t>(ch);
        hash *= 1099511628211ull;
    }
    return hash;
}

static int32_t reach_window_tracking_text_equal(const uint16_t *a, const uint16_t *b, int32_t path)
{
    size_t index = 0;
    while (a[index] != 0 && b[index] != 0)
    {
        uint16_t left = reach_ascii_lower(a[index]);
        uint16_t right = reach_ascii_lower(b[index]);
        if (path)
        {
            left = left == '/' ? '\\' : left;
            right = right == '/' ? '\\' : right;
        }
        if (left != right)
        {
            return 0;
        }
        ++index;
    }
    return a[index] == b[index];
}

struct reach_tracking_key_entry
{
    const uint16_t *text;
    uint64_t hash;
    int32_t path;
    uint32_t value;
};

struct reach_tracking_u64_entry
{
    uint64_t key;
    uint32_t value;
};

static size_t reach_tracking_table_size(size_t items)
{
    size_t capacity = 16;
    while (capacity < items * 2 + 2)
    {
        capacity *= 2;
    }
    return capacity;
}

static void reach_window_tracking_rebuild_groups(reach_window_tracking *service,
                                                 const reach_window_snapshot *old_windows,
                                                 const uint32_t *old_group_ids, size_t old_count)
{
    const size_t open_count = service->open_window_count;
    size_t *parents = service->parents.get();
    uint32_t *component_group_ids = service->component_group_ids.get();
    for (size_t index = 0; index < open_count; ++index)
    {
        parents[index] = index;
        component_group_ids[index] = 0;
    }
    if (open_count == 0)
    {
        return;
    }

    size_t keys = open_count;
    for (size_t i = 0; i < open_count; ++i)
        keys += 2 * service->open_windows[i].identity.runtime_path_count;
    const size_t key_cap = reach_tracking_table_size(keys);
    const size_t key_mask = key_cap - 1;
    std::vector<reach_tracking_key_entry> open_keys(key_cap);
    auto open_key = [&](const uint16_t *text, int32_t path) -> reach_tracking_key_entry &
    {
        const uint64_t hash = reach_window_tracking_hash_text(text, path);
        size_t slot = static_cast<size_t>(hash) & key_mask;
        for (;;)
        {
            auto &entry = open_keys[slot];
            if (!entry.text)
            {
                entry = {text, hash, path, UINT32_MAX};
                return entry;
            }
            if (entry.hash == hash && entry.path == path &&
                reach_window_tracking_text_equal(entry.text, text, path))
                return entry;
            slot = (slot + 1) & key_mask;
        }
    };
    const auto *windows = service->open_windows;
    constexpr uint32_t ambiguous = UINT32_MAX - 1;
    for (size_t i = 0; i < open_count; ++i)
    {
        const auto &id = windows[i].identity;
        if (!id.app_user_model_id[0])
            continue;
        auto &app = open_key(id.app_user_model_id, 0).value;
        if (app == UINT32_MAX)
            app = static_cast<uint32_t>(i);
        else
            reach_window_tracking_group_union(parents, i, app);
        for (size_t j = 0; j < id.runtime_path_count; ++j)
        {
            auto &owner = open_key(id.runtime_paths[j], 1).value;
            if (owner == UINT32_MAX)
                owner = app;
            else if (owner != app)
                owner = ambiguous;
        }
    }
    for (size_t i = 0; i < open_count; ++i)
    {
        const auto &id = windows[i].identity;
        if (id.app_user_model_id[0])
            continue;
        for (size_t j = 0; j < id.runtime_path_count; ++j)
        {
            auto &peer = open_key(id.runtime_paths[j], 2).value;
            if (peer == UINT32_MAX)
                peer = static_cast<uint32_t>(i);
            else
                reach_window_tracking_group_union(parents, i, peer);
        }
    }
    std::vector<uint32_t> owners(open_count, UINT32_MAX);
    for (size_t i = 0; i < open_count; ++i)
    {
        const auto &id = windows[i].identity;
        if (id.app_user_model_id[0])
            continue;
        auto &owner = owners[reach_window_tracking_group_root(parents, i)];
        for (size_t j = 0; j < id.runtime_path_count; ++j)
        {
            auto app = open_key(id.runtime_paths[j], 1).value;
            if (app == UINT32_MAX)
                continue;
            if (owner == UINT32_MAX)
                owner = app;
            else if (owner != app)
                owner = ambiguous;
        }
    }
    for (size_t i = 0; i < open_count; ++i)
        if (owners[i] < ambiguous)
            reach_window_tracking_group_union(parents, i, owners[i]);

    if (old_count > 0 && old_windows != nullptr && old_group_ids != nullptr)
    {
        const size_t id_cap = reach_tracking_table_size(old_count);
        const size_t id_mask = id_cap - 1;
        std::vector<reach_tracking_u64_entry> old_by_id(id_cap);
        for (size_t old_index = 0; old_index < old_count; ++old_index)
        {
            const uint64_t id = static_cast<uint64_t>(old_windows[old_index].id);
            if (id == 0)
            {
                continue;
            }
            size_t slot = static_cast<size_t>((id * 11400714819323198485ull) >> 32) & id_mask;
            while (old_by_id[slot].key != 0 && old_by_id[slot].key != id)
            {
                slot = (slot + 1) & id_mask;
            }
            if (old_by_id[slot].key == 0)
            {
                old_by_id[slot] = {id, static_cast<uint32_t>(old_index)};
            }
        }
        for (size_t index = 0; index < open_count; ++index)
        {
            const uint64_t id = static_cast<uint64_t>(service->open_windows[index].id);
            if (id == 0)
            {
                continue;
            }
            size_t slot = static_cast<size_t>((id * 11400714819323198485ull) >> 32) & id_mask;
            while (old_by_id[slot].key != 0)
            {
                if (old_by_id[slot].key == id)
                {
                    size_t root = reach_window_tracking_group_root(parents, index);
                    const size_t previous = old_by_id[slot].value;
                    if (old_windows[previous].process_id != windows[index].process_id)
                        break;
                    uint32_t old_group_id = old_group_ids[previous];
                    if (component_group_ids[root] == 0 || old_group_id < component_group_ids[root])
                    {
                        component_group_ids[root] = old_group_id;
                    }
                    break;
                }
                slot = (slot + 1) & id_mask;
            }
        }

        const size_t old_key_cap =
            reach_tracking_table_size(old_count * (REACH_APPLICATION_RUNTIME_PATH_CAPACITY + 1));
        const size_t old_key_mask = old_key_cap - 1;
        std::vector<reach_tracking_key_entry> old_keys(old_key_cap);
        auto insert_old_key = [&](const uint16_t *text, int32_t path, uint32_t group_id)
        {
            if (text[0] == 0 || group_id == 0)
            {
                return;
            }
            const uint64_t hash = reach_window_tracking_hash_text(text, path);
            size_t slot = static_cast<size_t>(hash) & old_key_mask;
            for (;;)
            {
                reach_tracking_key_entry &entry = old_keys[slot];
                if (entry.text == nullptr)
                {
                    entry = {text, hash, path, group_id};
                    return;
                }
                if (entry.hash == hash && entry.path == path &&
                    reach_window_tracking_text_equal(entry.text, text, path))
                {
                    if (group_id < entry.value)
                    {
                        entry.value = group_id;
                    }
                    return;
                }
                slot = (slot + 1) & old_key_mask;
            }
        };
        auto lookup_old_key = [&](const uint16_t *text, int32_t path, size_t root)
        {
            if (text[0] == 0)
            {
                return;
            }
            const uint64_t hash = reach_window_tracking_hash_text(text, path);
            size_t slot = static_cast<size_t>(hash) & old_key_mask;
            while (old_keys[slot].text != nullptr)
            {
                const reach_tracking_key_entry &entry = old_keys[slot];
                if (entry.hash == hash && entry.path == path &&
                    reach_window_tracking_text_equal(entry.text, text, path))
                {
                    if (component_group_ids[root] == 0)
                    {
                        component_group_ids[root] = entry.value;
                    }
                    return;
                }
                slot = (slot + 1) & old_key_mask;
            }
        };

        for (size_t old_index = 0; old_index < old_count; ++old_index)
        {
            const reach_application_identity &identity = old_windows[old_index].identity;
            const uint32_t group_id = old_group_ids[old_index];
            if (identity.app_user_model_id[0])
            {
                insert_old_key(identity.app_user_model_id, 0, group_id);
                continue;
            }
            for (size_t path = 0; path < identity.runtime_path_count; ++path)
            {
                insert_old_key(identity.runtime_paths[path], 1, group_id);
            }
        }
        for (size_t index = 0; index < open_count; ++index)
        {
            const size_t root = reach_window_tracking_group_root(parents, index);
            const reach_application_identity &identity = service->open_windows[index].identity;
            if (identity.app_user_model_id[0])
            {
                lookup_old_key(identity.app_user_model_id, 0, root);
                continue;
            }
            for (size_t path = 0; path < identity.runtime_path_count; ++path)
            {
                lookup_old_key(identity.runtime_paths[path], 1, root);
            }
        }
    }

    const size_t used_cap = reach_tracking_table_size(open_count);
    const size_t used_mask = used_cap - 1;
    std::vector<uint32_t> used_group_ids(used_cap, 0);
    for (size_t root = 0; root < open_count; ++root)
    {
        if (reach_window_tracking_group_root(parents, root) != root ||
            component_group_ids[root] == 0)
        {
            continue;
        }
        const uint32_t group_id = component_group_ids[root];
        size_t slot = static_cast<size_t>((static_cast<uint64_t>(group_id) * 2654435761ull) >> 16) &
                      used_mask;
        for (;;)
        {
            if (used_group_ids[slot] == 0)
            {
                used_group_ids[slot] = group_id;
                break;
            }
            if (used_group_ids[slot] == group_id)
            {
                component_group_ids[root] = 0;
                break;
            }
            slot = (slot + 1) & used_mask;
        }
    }

    for (size_t index = 0; index < open_count; ++index)
    {
        size_t root = reach_window_tracking_group_root(parents, index);
        if (component_group_ids[root] == 0)
        {
            component_group_ids[root] = service->next_group_id++;
        }
        service->group_ids[index] = component_group_ids[root];
    }
}

reach_result reach_window_tracking_refresh(reach_window_tracking *service,
                                           reach_window_tracking_refresh_report *out_report)
{
    REACH_ASSERT_UI_THREAD();
    if (out_report != nullptr)
    {
        *out_report = {};
    }
    if (service == nullptr || !REACH_PORT_PRESENT(service->window_manager))
    {
        return REACH_OK;
    }

    const size_t count = service->window_manager.ops.window_count(service->window_manager.manager);
    const size_t next = service->active_set ^ 1;
    const size_t live = std::max(count, service->open_window_count);
    if (count > SIZE_MAX / sizeof(reach_window_snapshot))
        return REACH_ERROR;
    const size_t index_size = count >= 16 ? count * 2 + 1 : 0;
    reach_tracking_buffer<reach_window_snapshot> replacement;
    bool replace = count != service->open_window_count;
    if ((replace && !replacement.prepare(count)) || !service->frame_sets[next].prepare(count) ||
        !service->group_id_sets[next].prepare(count) || !service->parents.prepare(count) ||
        !service->component_group_ids.prepare(count) ||
        !service->focus_history.prepare(live, service->focus_history_count) ||
        !service->attention.prepare(live, service->attention_count) ||
        !service->workspace_windows.prepare(live, service->workspace_window_count) ||
        !service->workspace_ids.prepare(live, service->workspace_window_count) ||
        !service->index_entries.prepare(index_size, service->index_size))
        return REACH_ERROR;

    const reach_window_snapshot *old_windows = service->open_windows;
    const uint32_t *old_group_ids = service->group_ids;
    const size_t old_count = service->open_window_count;
    int32_t changed = service->retry_refresh;
    int32_t items_changed = changed;
    int32_t icon_identity_changed = changed;
    size_t accepted = 0;
    for (size_t index = 0; index < count; ++index)
    {
        reach_window_snapshot snapshot = {};
        if (service->window_manager.ops.window_at(service->window_manager.manager, index,
                                                  &snapshot) != REACH_OK ||
            snapshot.id == 0 ||
            (snapshot.identity.runtime_path_count == 0 &&
             snapshot.identity.app_user_model_id[0] == 0 && snapshot.title[0] == 0))
        {
            continue;
        }

        const size_t out_index = accepted++;
        reach_rect_f32 frame = {};
        size_t previous = 0;
        if (snapshot.minimized &&
            reach_window_tracking_open_window_index(service, snapshot.id, &previous) &&
            old_windows[previous].process_id == snapshot.process_id)
        {
            frame = service->frame_sets[service->active_set][previous];
        }
        if ((frame.width <= 0.0f || frame.height <= 0.0f) &&
            service->window_manager.ops.frame_bounds(service->window_manager.manager, snapshot.id,
                                                     &frame) != REACH_OK)
        {
            frame = {};
        }
        service->frame_sets[next][out_index] = frame;
        if (out_index < old_count)
        {
            int32_t item_changed =
                old_windows[out_index].id != snapshot.id ||
                old_windows[out_index].process_id != snapshot.process_id ||
                old_windows[out_index].pinning_prevented != snapshot.pinning_prevented ||
                old_windows[out_index].relaunch.kind != snapshot.relaunch.kind ||
                !reach_utf16_equal(old_windows[out_index].relaunch.path, snapshot.relaunch.path) ||
                !reach_utf16_equal(old_windows[out_index].relaunch.arguments,
                                   snapshot.relaunch.arguments) ||
                !reach_application_identity_same(&old_windows[out_index].identity,
                                                 &snapshot.identity);
            int32_t icon_ref_changed =
                !reach_utf16_equal(old_windows[out_index].window_icon_ref,
                                   snapshot.window_icon_ref) ||
                !reach_utf16_equal(reach_window_tracking_icon_ref(&old_windows[out_index]),
                                   reach_window_tracking_icon_ref(&snapshot));

            if (item_changed)
            {
                items_changed = 1;
                icon_identity_changed = 1;
            }
            if (icon_ref_changed)
            {
                icon_identity_changed = 1;
            }

            if (item_changed || icon_ref_changed ||
                !reach_rect_equal(service->frame_sets[service->active_set][out_index], frame) ||
                old_windows[out_index].minimized != snapshot.minimized ||
                old_windows[out_index].maximized != snapshot.maximized ||
                old_windows[out_index].fullscreen != snapshot.fullscreen ||
                old_windows[out_index].fullscreen_game != snapshot.fullscreen_game ||
                old_windows[out_index].visible != snapshot.visible ||
                old_windows[out_index].behind_desktop != snapshot.behind_desktop ||
                old_windows[out_index].topmost != snapshot.topmost ||
                old_windows[out_index].dialog != snapshot.dialog ||
                old_windows[out_index].owner_window != snapshot.owner_window ||
                !reach_utf16_equal(old_windows[out_index].title, snapshot.title))
            {
                changed = 1;
            }
            if (item_changed && !replace)
            {
                if (!replacement.prepare(count))
                {
                    service->retry_refresh = true;
                    return REACH_ERROR;
                }
                std::copy_n(old_windows, out_index, replacement.get());
                replace = true;
            }
        }
        if (replace)
            replacement[out_index] = snapshot;
        else
            service->snapshots[out_index] = snapshot;
    }

    if (accepted != old_count)
        changed = items_changed = icon_identity_changed = 1;
    if (replace)
        std::swap(service->snapshots, replacement);
    service->open_windows = service->snapshots.get();
    service->open_window_count = accepted;
    service->active_set = next;
    service->group_ids = service->group_id_sets[next].get();
    service->retry_refresh = false;
    service->index_size = index_size;
    if (index_size)
    {
        std::fill_n(service->index_entries.get(), index_size, reach_window_index_entry{});
        for (size_t i = 0; i < service->open_window_count; ++i)
        {
            uintptr_t id = service->open_windows[i].id;
            auto &entry = service->index_entries[reach_tracking_index_slot(service, id)];
            if (!entry.id)
                entry = {id, i, SIZE_MAX};
        }
    }
    int32_t connected =
        service->window_manager.ops.window_control_ready(service->window_manager.manager);
    if (!connected && service->index_size)
        for (size_t i = 0; i < service->workspace_window_count; ++i)
            reach_tracking_index_workspace(service, i);
    if (connected)
    {
        size_t write = 0;
        for (size_t index = 0; index < service->workspace_window_count; ++index)
        {
            if (reach_window_tracking_open_window_index(service, service->workspace_windows[index],
                                                        nullptr))
            {
                service->workspace_windows[write] = service->workspace_windows[index];
                service->workspace_ids[write] = service->workspace_ids[index];
                reach_tracking_index_workspace(service, write);
                ++write;
            }
        }
        service->workspace_window_count = write;
        for (size_t index = 0; index < service->open_window_count; ++index)
        {
            const reach_window_snapshot *window = &service->open_windows[index];
            if (window->owner_window != 0)
            {
                continue;
            }
            if (reach_window_tracking_window_entry_index(service, window->id) <
                service->workspace_window_count)
            {
                continue;
            }
            if (service->workspace_window_count >= service->open_window_count)
            {
                continue;
            }
            service->workspace_windows[service->workspace_window_count] = window->id;
            service->workspace_ids[service->workspace_window_count] = service->active_workspace;
            reach_tracking_index_workspace(service, service->workspace_window_count);
            service->workspace_window_count++;
        }
        for (size_t index = 0; index < service->open_window_count; ++index)
        {
            const reach_window_snapshot *window = &service->open_windows[index];
            if (window->owner_window == 0)
            {
                continue;
            }
            if (reach_window_tracking_window_entry_index(service, window->id) <
                service->workspace_window_count)
            {
                continue;
            }
            if (service->workspace_window_count >= service->open_window_count)
            {
                continue;
            }
            reach_workspace_id workspace = service->active_workspace;
            size_t owner_index =
                reach_window_tracking_window_entry_index(service, window->owner_window);
            if (owner_index < service->workspace_window_count)
            {
                workspace = service->workspace_ids[owner_index];
            }
            service->workspace_windows[service->workspace_window_count] = window->id;
            service->workspace_ids[service->workspace_window_count] = workspace;
            reach_tracking_index_workspace(service, service->workspace_window_count);
            service->workspace_window_count++;
        }
    }

    if (items_changed)
    {
        reach_window_tracking_rebuild_groups(service, old_windows, old_group_ids, old_count);
    }
    else if (old_count != 0)
    {
        std::copy_n(old_group_ids, old_count, service->group_ids);
    }

    const reach_window_snapshot *current_window =
        service->current_foreground_window != 0
            ? reach_window_tracking_window_by_id(service, service->current_foreground_window)
            : nullptr;
    uintptr_t reconciled_foreground = 0;
    if (current_window != nullptr)
    {
        reconciled_foreground = reach_window_tracking_foreground_candidate(service, current_window)
                                    ? current_window->id
                                    : 0;
    }
    else if (service->foreground_window != 0)
    {
        const reach_window_snapshot *existing =
            reach_window_tracking_window_by_id(service, service->foreground_window);
        reconciled_foreground =
            reach_window_tracking_foreground_candidate(service, existing) ? existing->id : 0;
    }
    if (reconciled_foreground != service->foreground_window)
    {
        reach_window_tracking_note_foreground(service, reconciled_foreground);
        changed = 1;
    }
    reach_window_tracking_prune_focus_history(service);
    reach_window_tracking_prune_attention(service);

    if (out_report != nullptr)
    {
        out_report->changed = changed;
        out_report->items_changed = items_changed;
        out_report->icon_identity_changed = icon_identity_changed;
    }
    return REACH_OK;
}
