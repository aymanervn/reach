#include "reach/services/window_parking.h"
#include "window_tracking_internal.h"
#include "app_control_internal.h"

#include "reach/core/limits.h"
#include "reach/ports/port_contract.h"

#include <algorithm>
#include <new>
#include <vector>

struct reach_window_parking
{
    reach_window_tracking *windows = nullptr;
    reach_app_control *apps = nullptr;
    reach_desktop_host_port desktop = {};
    int32_t has_desktop = 0;
    uint32_t pending = 0;
};

struct reach_window_parking_list
{
    std::vector<uintptr_t> windows;
    explicit reach_window_parking_list(size_t capacity) : windows(capacity)
    {
    }
    size_t count = 0;
};

static reach_result reach_window_parking_schedule(reach_window_parking *service,
                                                  const reach_window_parking_list *lower,
                                                  const reach_window_parking_list *raise,
                                                  uint32_t flags, uint64_t *out_request_id)
{
    reach_window_restack_request request = {};
    if (lower != nullptr && lower->count > 0)
    {
        request.lower_reference =
            service->has_desktop ? service->desktop.ops.parking_reference(service->desktop.host)
                                 : 0;
        if (request.lower_reference == 0)
        {
            return REACH_ERROR;
        }
        request.lower_windows = lower->windows.data();
        request.lower_count = lower->count;
    }
    if (raise != nullptr && raise->count > 0)
    {
        request.raise_windows = raise->windows.data();
        request.raise_count = raise->count;
    }
    request.flags = flags;

    uint64_t request_id = 0;
    reach_result result = reach_app_control_schedule_restack(service->apps, &request, &request_id);
    if (result == REACH_OK)
    {
        ++service->pending;
        if (out_request_id != nullptr)
        {
            *out_request_id = request_id;
        }
    }
    return result;
}

static void reach_window_parking_collect_workspace(const reach_window_parking *service,
                                                   reach_workspace_id workspace,
                                                   reach_window_parking_list *lower,
                                                   reach_window_parking_list *raise)
{
    lower->count = reach_window_tracking_collect_parkable_outside(
        service->windows, workspace, lower->windows.data(), lower->windows.size());
    std::reverse(lower->windows.data(), lower->windows.data() + lower->count);
    raise->count = reach_window_tracking_collect_restorable_in(
        service->windows, workspace, raise->windows.data(), raise->windows.size());
    std::reverse(raise->windows.data(), raise->windows.data() + raise->count);
}

reach_result reach_window_parking_create(reach_window_tracking *windows, reach_app_control *apps,
                                         reach_desktop_host_port desktop,
                                         reach_window_parking **out_service)
{
    REACH_ASSERT_UI_THREAD();
    if (out_service == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }
    *out_service = nullptr;
    reach_window_parking *service = new (std::nothrow) reach_window_parking();
    if (service == nullptr)
    {
        return REACH_ERROR;
    }
    service->windows = windows;
    service->apps = apps;
    service->desktop = desktop;
    service->has_desktop = REACH_PORT_PRESENT(service->desktop);
    *out_service = service;
    return REACH_OK;
}

void reach_window_parking_destroy(reach_window_parking *service)
{
    REACH_ASSERT_UI_THREAD();
    delete service;
}

reach_result reach_window_parking_show_desktop(reach_window_parking *service,
                                               uint64_t *out_request_id)
{
    REACH_ASSERT_UI_THREAD();
    if (service == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }
    reach_window_parking_list lower(reach_window_tracking_window_count(service->windows) + 1);
    lower.count = reach_window_tracking_collect_parkable(service->windows, lower.windows.data(),
                                                         lower.windows.size());
    if (lower.count == 0)
    {
        return REACH_OK;
    }
    std::reverse(lower.windows.data(), lower.windows.data() + lower.count);
    return reach_window_parking_schedule(service, &lower, nullptr, 0, out_request_id);
}

reach_result reach_window_parking_toggle_desktop(reach_window_parking *service,
                                                 uint64_t *out_request_id)
{
    REACH_ASSERT_UI_THREAD();
    if (service == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }
    reach_window_parking_list lower(reach_window_tracking_window_count(service->windows) + 1);
    lower.count = reach_window_tracking_collect_parkable(service->windows, lower.windows.data(),
                                                         lower.windows.size());
    if (lower.count > 0)
    {
        std::reverse(lower.windows.data(), lower.windows.data() + lower.count);
        return reach_window_parking_schedule(service, &lower, nullptr, 0, out_request_id);
    }

    reach_window_parking_list raise(reach_window_tracking_window_count(service->windows) + 1);
    raise.count = reach_window_tracking_collect_parked(service->windows, raise.windows.data(),
                                                       raise.windows.size());
    if (raise.count == 0)
    {
        return REACH_OK;
    }
    std::reverse(raise.windows.data(), raise.windows.data() + raise.count);
    return reach_window_parking_schedule(service, nullptr, &raise, 0, out_request_id);
}

reach_result reach_window_parking_park_window(reach_window_parking *service, uintptr_t window,
                                              uint64_t *out_request_id)
{
    REACH_ASSERT_UI_THREAD();
    if (service == nullptr || window == 0)
    {
        return REACH_OK;
    }
    reach_window_parking_list lower(1);
    lower.windows[lower.count++] = window;
    return reach_window_parking_schedule(service, &lower, nullptr, 0, out_request_id);
}

reach_result reach_window_parking_replace_window(reach_window_parking *service,
                                                 uintptr_t parked_window, uintptr_t raised_window,
                                                 uint64_t *out_request_id)
{
    REACH_ASSERT_UI_THREAD();
    if (service == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }
    reach_window_parking_list lower(1);
    lower.windows[lower.count++] = parked_window;
    reach_window_parking_list raise(1);
    raise.windows[raise.count++] = raised_window;
    return reach_window_parking_schedule(service, &lower, &raise, REACH_WINDOW_RESTACK_RESTORE_TOP,
                                         out_request_id);
}

reach_result reach_window_parking_restack_active_workspace(reach_window_parking *service,
                                                           uint64_t *out_request_id)
{
    REACH_ASSERT_UI_THREAD();
    if (service == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }
    reach_window_parking_list lower(reach_window_tracking_window_count(service->windows) + 1);
    reach_window_parking_list raise(reach_window_tracking_window_count(service->windows) + 1);
    reach_window_parking_collect_workspace(
        service, reach_window_tracking_active_workspace(service->windows), &lower, &raise);
    return lower.count + raise.count > 0
               ? reach_window_parking_schedule(service, &lower, &raise, 0, out_request_id)
               : REACH_OK;
}

reach_result reach_window_parking_switch_workspace(reach_window_parking *service,
                                                   reach_workspace_id target,
                                                   uintptr_t focus_window,
                                                   int32_t restore_focus_window,
                                                   uint64_t *out_request_id)
{
    REACH_ASSERT_UI_THREAD();
    if (service == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }
    const reach_window_snapshot *focus =
        focus_window != 0 ? reach_window_tracking_window_by_id(service->windows, focus_window)
                          : nullptr;
    const int32_t focus_in_target =
        focus != nullptr &&
        reach_window_tracking_window_workspace(service->windows, focus_window) == target;

    (void)reach_window_tracking_set_active_workspace(service->windows, target);

    reach_window_parking_list lower(reach_window_tracking_window_count(service->windows) + 1);
    reach_window_parking_list raise(reach_window_tracking_window_count(service->windows) + 1);
    reach_window_parking_collect_workspace(service, target, &lower, &raise);

    if (focus_in_target)
    {
        uintptr_t *const end = raise.windows.data() + raise.count;
        uintptr_t *const existing = std::find(raise.windows.data(), end, focus_window);
        if (existing != end)
        {
            std::rotate(existing, existing + 1, end);
        }
        else if (focus->minimized && restore_focus_window && raise.count < raise.windows.size())
        {
            raise.windows[raise.count++] = focus_window;
        }
    }

    if (lower.count + raise.count == 0)
    {
        return REACH_OK;
    }
    return reach_window_parking_schedule(
        service, &lower, &raise,
        focus_window != 0 && restore_focus_window ? REACH_WINDOW_RESTACK_RESTORE_TOP : 0,
        out_request_id);
}

int32_t reach_window_parking_pending(const reach_window_parking *service)
{
    REACH_ASSERT_UI_THREAD();
    return service != nullptr && service->pending > 0;
}

void reach_window_parking_complete_one(reach_window_parking *service)
{
    REACH_ASSERT_UI_THREAD();
    if (service != nullptr && service->pending > 0)
    {
        --service->pending;
    }
}

void reach_window_parking_forget_pending(reach_window_parking *service)
{
    REACH_ASSERT_UI_THREAD();
    if (service != nullptr)
    {
        service->pending = 0;
    }
}
