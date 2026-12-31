#include "host_internal.h"

static void reach_host_on_edge_reveal_event(void *user, reach_screen_hotspot_event event)
{
    REACH_ASSERT_UI_THREAD();
    reach_host_edge_reveal_runtime *runtime = static_cast<reach_host_edge_reveal_runtime *>(user);
    if (runtime == nullptr || !runtime->callback_bound)
    {
        return;
    }
    const reach_feature_runtime *owner = runtime->owner;
    int32_t bar_reveal = owner->definition->surface.bar_reveal.ops != nullptr;
    if (bar_reveal && event == REACH_SCREEN_HOTSPOT_LEAVE)
    {
        runtime->enter_suppressed = 0;
    }
    if (runtime->host->window_manipulation.relevant)
    {
        if (bar_reveal && event == REACH_SCREEN_HOTSPOT_ENTER)
        {
            runtime->enter_suppressed = 1;
            reach_host_request_bar_visibility_update(runtime->host);
        }
        return;
    }

    if (bar_reveal)
    {
        if (!reach_host_bar_reveal_enabled(owner) || !owner->bar_auto_hide_active)
        {
            if (event == REACH_SCREEN_HOTSPOT_ENTER)
            {
                runtime->enter_suppressed = 1;
                reach_host_request_bar_visibility_update(runtime->host);
            }
            return;
        }
        if (event == REACH_SCREEN_HOTSPOT_ENTER &&
            owner->definition->surface.bar_reveal.ops->begin_session != nullptr)
        {
            owner->definition->surface.bar_reveal.ops->begin_session(owner->capsule);
        }
        reach_host_request_bar_visibility_update(runtime->host);
        return;
    }

    if (event == REACH_SCREEN_HOTSPOT_ENTER && owner->definition->surface.edge_reveal.open_on_enter)
    {
        reach_host_set_registered_surface_open(runtime->host, owner->definition->id, 1);
    }
}

static int32_t reach_host_resolve_edge_reveal_bounds(const reach_edge_reveal_geometry *geometry,
                                                     reach_rect_f32 monitor_bounds, float dpi_scale,
                                                     reach_rect_f32 *out_bounds)
{
    if (geometry == nullptr || out_bounds == nullptr ||
        geometry->anchor == REACH_EDGE_REVEAL_ANCHOR_MANAGED || geometry->width_dp <= 0.0f ||
        geometry->height_dp <= 0.0f)
    {
        return 0;
    }

    float scale = dpi_scale > 0.0f ? dpi_scale : 1.0f;
    reach_rect_f32 bounds = {};
    bounds.width = geometry->width_dp * scale;
    bounds.height = geometry->height_dp * scale;
    bounds.x = monitor_bounds.x;
    bounds.y = monitor_bounds.y;

    switch (geometry->anchor)
    {
    case REACH_EDGE_REVEAL_ANCHOR_TOP:
        bounds.x += (monitor_bounds.width - bounds.width) * 0.5f;
        break;
    case REACH_EDGE_REVEAL_ANCHOR_TOP_RIGHT:
        bounds.x += monitor_bounds.width - bounds.width;
        break;
    case REACH_EDGE_REVEAL_ANCHOR_RIGHT:
        bounds.x += monitor_bounds.width - bounds.width;
        bounds.y += (monitor_bounds.height - bounds.height) * 0.5f;
        break;
    case REACH_EDGE_REVEAL_ANCHOR_BOTTOM_RIGHT:
        bounds.x += monitor_bounds.width - bounds.width;
        bounds.y += monitor_bounds.height - bounds.height;
        break;
    case REACH_EDGE_REVEAL_ANCHOR_BOTTOM:
        bounds.x += (monitor_bounds.width - bounds.width) * 0.5f;
        bounds.y += monitor_bounds.height - bounds.height;
        break;
    case REACH_EDGE_REVEAL_ANCHOR_BOTTOM_LEFT:
        bounds.y += monitor_bounds.height - bounds.height;
        break;
    case REACH_EDGE_REVEAL_ANCHOR_LEFT:
        bounds.y += (monitor_bounds.height - bounds.height) * 0.5f;
        break;
    case REACH_EDGE_REVEAL_ANCHOR_TOP_LEFT:
        break;
    case REACH_EDGE_REVEAL_ANCHOR_MANAGED:
    default:
        return 0;
    }

    *out_bounds = bounds;
    return 1;
}

reach_host_edge_reveal_runtime *reach_host_edge_reveal_for_surface(reach_host *host,
                                                                   reach_surface_id id)
{
    if (host == nullptr || (size_t)id >= host->surface_count)
    {
        return nullptr;
    }
    return host->feature_runtimes[id].definition->surface.edge_reveal.enabled
               ? &host->feature_runtimes[id].edge_reveal
               : nullptr;
}

void reach_host_drag_over_edge_reveal(reach_host *host, reach_surface_id id, reach_point_i32 point)
{
    reach_host_edge_reveal_runtime *runtime = reach_host_edge_reveal_for_surface(host, id);
    if (runtime != nullptr && runtime->owner->bar_auto_hide_active && runtime->bounds_valid &&
        reach_rect_contains(runtime->bounds, (float)point.x, (float)point.y))
    {
        reach_host_on_edge_reveal_event(runtime, REACH_SCREEN_HOTSPOT_ENTER);
    }
}

reach_result reach_host_create_edge_reveals(reach_host *host)
{
    if (host == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }

    for (size_t index = 0; index < host->surface_count; ++index)
    {
        reach_host_edge_reveal_runtime *runtime = &host->feature_runtimes[index].edge_reveal;
        *runtime = {};
        const reach_feature_runtime *owner = &host->feature_runtimes[index];
        if (!owner->definition->surface.edge_reveal.enabled)
        {
            continue;
        }
        if (!REACH_PORT_PRESENT(host->screen_hotspots))
        {
            reach_host_destroy_edge_reveals(host);
            return REACH_INVALID_ARGUMENT;
        }

        runtime->host = host;
        runtime->owner = owner;
        reach_result result =
            host->screen_hotspots.ops.create(host->screen_hotspots.factory, &runtime->port);
        if (result != REACH_OK)
        {
            reach_host_destroy_edge_reveals(host);
            return result;
        }
    }
    return REACH_OK;
}

reach_result reach_host_start_edge_reveals(reach_host *host)
{
    if (host == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }

    for (size_t index = 0; index < host->surface_count; ++index)
    {
        reach_host_edge_reveal_runtime *runtime = &host->feature_runtimes[index].edge_reveal;
        if (runtime->port.hotspot == nullptr || !REACH_PORT_PRESENT(runtime->port))
        {
            continue;
        }
        reach_result result = runtime->port.ops.set_callback(
            runtime->port.hotspot, reach_host_on_edge_reveal_event, runtime);
        if (result != REACH_OK)
        {
            return result;
        }
        runtime->callback_bound = true;
    }
    return REACH_OK;
}

void reach_host_stop_edge_reveals(reach_host *host)
{
    for (size_t index = host->surface_count; index > 0; --index)
    {
        auto &runtime = host->feature_runtimes[index - 1].edge_reveal;
        if (runtime.callback_bound)
        {
            runtime.callback_bound = false;
            (void)runtime.port.ops.set_callback(runtime.port.hotspot, nullptr, nullptr);
        }
    }
}

void reach_host_destroy_edge_reveals(reach_host *host)
{
    if (host == nullptr)
    {
        return;
    }

    reach_host_stop_edge_reveals(host);
    for (size_t index = host->surface_count; index > 0; --index)
    {
        reach_host_edge_reveal_runtime *runtime = &host->feature_runtimes[index - 1].edge_reveal;
        if (runtime->port.hotspot != nullptr && REACH_PORT_PRESENT(runtime->port))
        {
            (void)runtime->port.ops.hide(runtime->port.hotspot);
        }
        if (runtime->port.hotspot != nullptr && REACH_PORT_PRESENT(runtime->port))
        {
            runtime->port.ops.destroy(runtime->port.hotspot);
        }
        *runtime = {};
    }
}

void reach_host_sync_edge_reveals(reach_host *host, reach_rect_f32 monitor_bounds)
{
    if (host == nullptr)
    {
        return;
    }

    float dpi_scale = reach_host_layout_dpi_scale(host);
    for (size_t index = 0; index < host->surface_count; ++index)
    {
        reach_host_edge_reveal_runtime *runtime = &host->feature_runtimes[index].edge_reveal;
        const reach_edge_reveal_geometry *geometry =
            &host->feature_runtimes[index].definition->surface.edge_reveal.geometry;
        reach_rect_f32 bounds = {};
        if (runtime->port.hotspot == nullptr ||
            !reach_host_resolve_edge_reveal_bounds(geometry, monitor_bounds, dpi_scale, &bounds))
        {
            continue;
        }
        if (geometry->visible)
        {
            reach_host_set_edge_reveal_bounds(runtime, bounds);
        }
        reach_host_set_edge_reveal_visible(host, runtime, geometry->visible);
    }
}

void reach_host_set_edge_reveal_bounds(reach_host_edge_reveal_runtime *runtime,
                                       reach_rect_f32 bounds)
{
    if (runtime == nullptr || runtime->port.hotspot == nullptr)
    {
        return;
    }
    if (runtime->bounds_valid && reach_rect_equal(runtime->bounds, bounds))
    {
        return;
    }
    if (REACH_PORT_PRESENT(runtime->port) &&
        runtime->port.ops.set_bounds(runtime->port.hotspot, bounds) == REACH_OK)
    {
        runtime->bounds = bounds;
        runtime->bounds_valid = 1;
    }
}

void reach_host_set_edge_reveal_visible(reach_host *host, reach_host_edge_reveal_runtime *runtime,
                                        int32_t visible)
{
    if (host == nullptr || runtime == nullptr || runtime->port.hotspot == nullptr)
    {
        return;
    }
    reach_layout_set_visible(&host->layout_manager, runtime->participant,
                             visible && !host->window_manipulation.relevant);
}
