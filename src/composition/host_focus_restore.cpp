#include "host_internal.h"

#include "reach/services/window_tracking.h"

static int32_t reach_host_surface_restores_focus(const reach_feature_runtime *runtime)
{
    return runtime != nullptr && runtime->definition != nullptr &&
           runtime->definition->surface.restores_focus_on_close;
}

void reach_host_capture_focus_restore(reach_host *host, reach_surface_id id)
{
    if (host == nullptr || id >= host->surface_count ||
        !reach_host_surface_restores_focus(&host->feature_runtimes[id]))
    {
        return;
    }

    host->feature_runtimes[id].focus_restore_pending = 0;
    host->feature_runtimes[id].focus_restore_window = reach_host_foreground_window(host);
}

void reach_host_arm_focus_restore(reach_host *host, reach_surface_id id)
{
    if (host != nullptr && id < host->surface_count &&
        (reach_host_surface_restores_focus(&host->feature_runtimes[id]) ||
         host->feature_runtimes[id].keyboard_focus_taken))
    {
        host->feature_runtimes[id].focus_restore_pending = 1;
    }
}

void reach_host_take_keyboard_focus(reach_host *host, reach_feature_runtime *runtime)
{
    if (host == nullptr || runtime == nullptr || runtime->surface == nullptr ||
        runtime->surface->window.ops.take_keyboard_focus == nullptr)
    {
        return;
    }
    reach_surface_id id = runtime->definition->id;
    if (!host->feature_runtimes[id].keyboard_focus_taken)
    {
        host->feature_runtimes[id].focus_restore_window = reach_host_foreground_window(host);
        host->feature_runtimes[id].keyboard_focus_taken = 1;
    }
    (void)runtime->surface->window.ops.take_keyboard_focus(runtime->surface->window.window);
}

void reach_host_cancel_focus_restore(reach_host *host, reach_surface_id id)
{
    if (host != nullptr && id < host->surface_count)
    {
        host->feature_runtimes[id].focus_restore_pending = 0;
        host->feature_runtimes[id].focus_restore_window = 0;
        host->feature_runtimes[id].keyboard_focus_taken = 0;
    }
}

void reach_host_flush_focus_restore(reach_host *host, reach_surface_id id)
{
    if (host == nullptr || id >= host->surface_count ||
        !host->feature_runtimes[id].focus_restore_pending)
    {
        return;
    }

    uintptr_t window = host->feature_runtimes[id].focus_restore_window;
    host->feature_runtimes[id].focus_restore_pending = 0;
    host->feature_runtimes[id].focus_restore_window = 0;
    host->feature_runtimes[id].keyboard_focus_taken = 0;
    if (window == 0 || host->window_manager.ops.activate == nullptr ||
        reach_window_tracking_window_is_offscreen(host->window_tracking, window) ||
        reach_window_tracking_window_workspace(host->window_tracking, window) !=
            reach_window_tracking_active_workspace(host->window_tracking))
    {
        return;
    }

    (void)reach_host_schedule_window_control(host, REACH_WINDOW_CONTROL_ACTIVATE, window, nullptr);
}
