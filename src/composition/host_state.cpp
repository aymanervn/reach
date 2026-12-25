#include "host_internal.h"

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
    return host != nullptr && out_pointer != nullptr &&
           host->input_source.ops.get_pointer_position != nullptr &&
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
