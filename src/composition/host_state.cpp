#include "host_internal.h"

#include "reach/services/tray.h"
#include "reach/services/window_tracking.h"

#include <math.h>

static const float REACH_HOST_ICON_BASE_SIZE_PX = 154.0f;

const reach_window_snapshot *reach_host_open_windows(const reach_host *host)
{
    return reach_window_tracking_windows(host->window_tracking);
}

size_t reach_host_open_window_count(const reach_host *host)
{
    return reach_window_tracking_window_count(host->window_tracking);
}

size_t reach_host_collect_workload_metrics(const reach_host *host, reach_workload_metric *out,
                                           size_t capacity)
{
    if (host == nullptr || out == nullptr || capacity == 0)
    {
        return 0;
    }
    size_t count = 0;
    auto push = [&](const char *name, uint64_t value)
    {
        if (count < capacity)
        {
            out[count++] = {name, value};
        }
    };

    push("tracked_windows",
         host->window_tracking != nullptr
             ? static_cast<uint64_t>(reach_window_tracking_window_count(host->window_tracking))
             : 0);
    push("tray_items",
         host->tray_service != nullptr
             ? static_cast<uint64_t>(reach_tray_service_item_count(host->tray_service))
             : 0);
    push("pinned_apps", static_cast<uint64_t>(host->pinned_apps.size()));
    push("pinned_apps_capacity", static_cast<uint64_t>(host->pinned_apps.capacity()));
    push("surface_count", static_cast<uint64_t>(host->surface_count));
    push("render_cmd_capacity",
         static_cast<uint64_t>(host->render_commands.storage.get()->command_capacity));
    push("render_group_capacity",
         static_cast<uint64_t>(host->render_commands.storage.get()->group_capacity));
    push("popup_cmd_capacity",
         static_cast<uint64_t>(host->popup_render_commands.storage.get()->command_capacity));
    push("popup_group_capacity",
         static_cast<uint64_t>(host->popup_render_commands.storage.get()->group_capacity));
    return count;
}

uintptr_t reach_host_foreground_window(const reach_host *host)
{
    return reach_window_tracking_foreground(host->window_tracking);
}

int32_t reach_host_icon_size_px_for_scale(float dpi_scale)
{
    int32_t requested =
        (int32_t)ceilf(REACH_HOST_ICON_BASE_SIZE_PX * (dpi_scale > 0.0f ? dpi_scale : 1.0f));
    if (requested < 128)
    {
        requested = 128;
    }
    if (requested > 256)
    {
        requested = 256;
    }

    return requested;
}

int32_t reach_host_icon_size_px(const reach_host *host)
{
    return reach_host_icon_size_px_for_scale(reach_host_layout_dpi_scale(host));
}

void reach_host_request_update(reach_host *host)
{
    REACH_ASSERT_UI_THREAD();
    if (host != nullptr)
    {
        host->dirty.update_requested = 1;
        host->dirty.update_requested_while_updating |= host->dirty.updating;
    }
}

int32_t reach_host_game_mode_enabled(const reach_host *host)
{
    return host != nullptr && host->game_mode_enabled;
}

int32_t reach_host_get_pointer_position(reach_host *host, reach_point_i32 *out_pointer)
{
    return host != nullptr && out_pointer != nullptr && REACH_PORT_PRESENT(host->input_source) &&
           host->input_source.ops.get_pointer_position(host->input_source.source, out_pointer) ==
               REACH_OK;
}

const reach_feature_runtime *reach_host_event_source(const reach_host *host,
                                                     reach_surface_id source)
{
    if (host == nullptr || source >= host->surface_count)
    {
        return nullptr;
    }
    const auto *runtime = &host->feature_runtimes[source];
    return runtime->definition->capsule_ops != nullptr ? runtime : nullptr;
}

int32_t reach_host_surface_is_open(const reach_feature_runtime *desc)
{
    return desc->definition->capsule_ops->is_open == nullptr ||
           desc->definition->capsule_ops->is_open(desc->capsule);
}

int32_t reach_host_surface_needs_frame(const reach_feature_runtime *desc)
{
    return desc->definition->capsule_ops->needs_frame != nullptr &&
           desc->definition->capsule_ops->needs_frame(desc->capsule);
}

int32_t reach_host_surface_presented(const reach_feature_runtime *desc)
{
    return reach_host_surface_is_open(desc) ||
           (desc->definition->capsule_ops->presentation_visible != nullptr &&
            desc->definition->capsule_ops->presentation_visible(desc->capsule));
}

int32_t reach_host_resolve_popup_owner(const reach_feature_runtime *popup,
                                       reach_feature_layout_anchor *out)
{
    if (popup == nullptr || popup->definition == nullptr || out == nullptr)
    {
        return 0;
    }
    if (popup->popup_owner.surface != REACH_SURFACE_ID_INVALID && reach_host_surface_is_open(popup))
    {
        *out = popup->popup_owner;
    }
    else
    {
        *out = {popup->links->layout_anchor, popup->definition->layout.anchor_slot, 0, 0};
    }
    return out->surface != REACH_SURFACE_ID_INVALID;
}

int32_t reach_host_any_surface_open(reach_host *host, uint32_t class_mask)
{
    if (host == nullptr)
    {
        return 0;
    }
    for (size_t index = 0; index < host->surface_count; ++index)
    {
        const reach_feature_runtime *desc = &host->feature_runtimes[index];
        if ((class_mask & reach_surface_class_bit(desc->definition->surface.cls)) != 0 &&
            desc->definition->surface.cls != REACH_SURFACE_CLASS_PERSISTENT &&
            desc->definition->capsule_ops != nullptr &&
            desc->definition->capsule_ops->is_open != nullptr &&
            desc->definition->capsule_ops->is_open(desc->capsule))
        {
            return 1;
        }
    }
    return 0;
}

void reach_host_mark_surface_dirty(reach_host *host, reach_surface_id id)
{
    reach_feature_runtime *runtime = reach_host_surface_runtime(host, id);
    if (runtime != nullptr && runtime->surface != nullptr)
    {
        runtime->surface->dirty_flags = 1;
    }
}

void reach_host_mark_all_surfaces_dirty(reach_host *host)
{
    if (host == nullptr)
    {
        return;
    }
    for (size_t index = 0; index < host->surface_count; ++index)
    {
        reach_surface_runtime *surface = host->feature_runtimes[index].surface;
        if (surface != nullptr)
        {
            surface->dirty_flags = 1;
        }
    }
}
