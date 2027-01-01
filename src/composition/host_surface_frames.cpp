#include "host_internal.h"

#include "reach/services/theme.h"
#include "reach/services/window_tracking.h"
#include "reach/support/workload.h"

#include <math.h>

void reach_host_sync_surface_input_regions(const reach_host *host,
                                           const reach_feature_runtime *desc)
{
    if (desc->surface == nullptr || desc->definition->capsule_ops == nullptr ||
        desc->definition->capsule_ops->input_regions == nullptr ||
        !REACH_PORT_PRESENT(desc->surface->window))
    {
        return;
    }

    reach_rect_f32 regions[REACH_PLATFORM_WINDOW_MAX_INPUT_REGIONS] = {};
    size_t region_count = desc->definition->capsule_ops->input_regions(
        desc->capsule, regions, REACH_PLATFORM_WINDOW_MAX_INPUT_REGIONS);

    reach_shadow_pad pad = reach_host_surface_shadow_pad(host, desc->definition->id);
    for (size_t index = 0; index < region_count; ++index)
    {
        regions[index].x += pad.left;
        regions[index].y += pad.top;
    }
    (void)desc->surface->window.ops.set_input_regions(desc->surface->window.window, regions,
                                                      region_count);
}

static void reach_host_sync_surface_cursor_region(reach_feature_runtime *desc,
                                                  const reach_feature_surface_geometry *geometry,
                                                  reach_transform_f32 transform)
{
    if (desc->surface == nullptr || !REACH_PORT_PRESENT(desc->surface->window))
        return;
    reach_cursor_kind kind =
        geometry->cursor_region.width > 0.0f && geometry->cursor_region.height > 0.0f
            ? geometry->cursor_kind
            : REACH_CURSOR_DEFAULT;
    reach_rect_f32 region = {};
    if (kind != REACH_CURSOR_DEFAULT)
    {
        region = geometry->cursor_region;
        region.x = region.x * transform.scale_x + transform.offset_x;
        region.y = region.y * transform.scale_y + transform.offset_y;
        region.width *= transform.scale_x;
        region.height *= transform.scale_y;
    }
    reach_platform_window *window = desc->surface->window.window;
    if (desc->cursor_region_window == window && desc->cursor_kind == kind &&
        (kind == REACH_CURSOR_DEFAULT || reach_rect_equal(desc->cursor_region, region)))
        return;
    if (desc->surface->window.ops.set_cursor_region(window, &region, kind) != REACH_OK)
        return;
    desc->cursor_region_window = window;
    desc->cursor_kind = kind;
    desc->cursor_region = region;
}

static void reach_host_set_surface_visible(reach_host *host, reach_surface_id id, int32_t visible)
{
    reach_layout_set_visible(&host->layout_manager, host->feature_runtimes[id].layout_participant,
                             visible);
}

static int32_t reach_host_bar_auto_hide_active(const reach_host *host,
                                               const reach_feature_runtime *desc,
                                               const reach_feature_surface_geometry *geometry,
                                               reach_rect_f32 monitor_bounds)
{
    if (host == nullptr || desc == nullptr || geometry == nullptr || desc->definition == nullptr ||
        desc->definition->surface.bar_reveal.ops == nullptr)
    {
        return 0;
    }
    if (geometry->bar_reveal_policy == REACH_FEATURE_BAR_REVEAL_ALWAYS)
    {
        return 1;
    }
    if (geometry->bar_reveal_policy == REACH_FEATURE_BAR_REVEAL_FULLSCREEN)
    {
        return reach_window_tracking_front_non_game_fullscreen(host->window_tracking,
                                                               monitor_bounds);
    }
    return 0;
}

static reach_rect_i32 reach_host_monitor_rect(reach_rect_f32 bounds)
{
    return {(int32_t)floorf(bounds.x), (int32_t)floorf(bounds.y),
            (int32_t)ceilf(bounds.x + bounds.width), (int32_t)ceilf(bounds.y + bounds.height)};
}

static void reach_host_apply_work_area_claim(reach_rect_i32 *work_area, reach_rect_i32 monitor,
                                             const reach_host_work_area_claim *claim)
{
    if (!claim->active || claim->monitor.left != monitor.left ||
        claim->monitor.top != monitor.top || claim->monitor.right != monitor.right ||
        claim->monitor.bottom != monitor.bottom)
    {
        return;
    }
    if (claim->edge == REACH_LAYOUT_RESERVATION_TOP)
    {
        int32_t top = (int32_t)ceilf(claim->edge_value);
        work_area->top = top > work_area->top ? top : work_area->top;
    }
    else if (claim->edge == REACH_LAYOUT_RESERVATION_BOTTOM)
    {
        int32_t bottom = (int32_t)floorf(claim->edge_value);
        work_area->bottom = bottom < work_area->bottom ? bottom : work_area->bottom;
    }
    else if (claim->edge == REACH_LAYOUT_RESERVATION_LEFT)
    {
        int32_t left = (int32_t)ceilf(claim->edge_value);
        work_area->left = left > work_area->left ? left : work_area->left;
    }
    else if (claim->edge == REACH_LAYOUT_RESERVATION_RIGHT)
    {
        int32_t right = (int32_t)floorf(claim->edge_value);
        work_area->right = right < work_area->right ? right : work_area->right;
    }
}

reach_rect_i32 reach_host_merge_work_area(reach_rect_i32 monitor,
                                          const reach_host_work_area_claim *claims, size_t count)
{
    reach_rect_i32 work_area = monitor;
    for (size_t index = 0; claims != nullptr && index < count; ++index)
    {
        reach_host_apply_work_area_claim(&work_area, monitor, &claims[index]);
    }
    return work_area;
}

static reach_layout_reservation_edge reach_host_reservation_edge_from_bar(reach_bar_edge edge)
{
    switch (edge)
    {
    case REACH_BAR_EDGE_TOP:
        return REACH_LAYOUT_RESERVATION_TOP;
    case REACH_BAR_EDGE_LEFT:
        return REACH_LAYOUT_RESERVATION_LEFT;
    case REACH_BAR_EDGE_RIGHT:
        return REACH_LAYOUT_RESERVATION_RIGHT;
    default:
        return REACH_LAYOUT_RESERVATION_BOTTOM;
    }
}

static reach_bar_edge reach_host_bar_edge_from_reservation(reach_layout_reservation_edge edge)
{
    switch (edge)
    {
    case REACH_LAYOUT_RESERVATION_TOP:
        return REACH_BAR_EDGE_TOP;
    case REACH_LAYOUT_RESERVATION_LEFT:
        return REACH_BAR_EDGE_LEFT;
    case REACH_LAYOUT_RESERVATION_RIGHT:
        return REACH_BAR_EDGE_RIGHT;
    default:
        return REACH_BAR_EDGE_BOTTOM;
    }
}

static void reach_host_record_work_area_claim(reach_feature_runtime *desc,
                                              const reach_feature_surface_geometry *geometry,
                                              reach_rect_f32 monitor_bounds)
{
    if (desc == nullptr || geometry == nullptr || desc->definition == nullptr)
    {
        return;
    }
    desc->resolved_reservation_edge =
        geometry->has_work_area_edge
            ? reach_host_reservation_edge_from_bar(geometry->work_area_edge)
            : desc->definition->layout.reservation_edge;
    if (!geometry->manage_monitor_work_area)
    {
        return;
    }

    reach_rect_i32 monitor = reach_host_monitor_rect(monitor_bounds);
    reach_host_work_area_claim claim = {};
    claim.monitor = monitor;
    if (geometry->reserve_monitor_work_area &&
        desc->resolved_reservation_edge != REACH_LAYOUT_RESERVATION_NONE)
    {
        float clearance =
            geometry->work_area_clearance > 0.0f ? geometry->work_area_clearance : 0.0f;
        reach_bar_edge edge = reach_host_bar_edge_from_reservation(desc->resolved_reservation_edge);
        claim.edge = desc->resolved_reservation_edge;
        claim.active = 1;
        reach_rect_f32 reserved_bounds =
            geometry->work_area_bounds.width > 0.0f && geometry->work_area_bounds.height > 0.0f
                ? geometry->work_area_bounds
                : geometry->visible_bounds;
        claim.edge_value = reach_bar_reserved_edge(edge, reserved_bounds, clearance);
    }
    desc->work_area_claim = claim;
}

static void reach_host_stream_work_area_refit(reach_host *host, reach_rect_i32 work_area)
{
    if (host == nullptr || host->app_control == nullptr || work_area.right <= work_area.left ||
        work_area.bottom <= work_area.top)
    {
        return;
    }
    reach_window_placement refit = {};
    refit.bounds = reach_rect_i32_to_f32(work_area);
    refit.flags = REACH_WINDOW_PLACE_WORK_AREA;
    if (reach_app_control_stream_windows(host->app_control, &refit, 1) == REACH_OK)
    {
        host->work_area_refit_pending = 0;
    }
}

void reach_host_commit_work_area(reach_host *host, reach_rect_f32 monitor_bounds)
{
    if (host == nullptr || host->monitors.list == nullptr || !REACH_PORT_PRESENT(host->monitors))
    {
        return;
    }

    reach_rect_i32 monitor = reach_host_monitor_rect(monitor_bounds);
    reach_rect_i32 work_area = monitor;
    for (size_t index = 0; index < host->surface_count; ++index)
    {
        reach_host_apply_work_area_claim(&work_area, monitor,
                                         &host->feature_runtimes[index].work_area_claim);
    }
    if (work_area.right <= work_area.left || work_area.bottom <= work_area.top)
    {
        return;
    }

    int32_t os_mismatch = 0;
    size_t monitor_count = host->monitors.ops.count(host->monitors.list);
    for (size_t index = 0; index < monitor_count; ++index)
    {
        reach_monitor_info info = {};
        if (host->monitors.ops.get(host->monitors.list, index, &info) &&
            reach_rect_i32_equal(info.bounds, monitor))
        {
            os_mismatch = !reach_rect_i32_equal(info.work_area, work_area);
            break;
        }
    }

    int32_t policy_changed = !host->has_committed_work_area ||
                             !reach_rect_i32_equal(host->committed_work_area_monitor, monitor) ||
                             !reach_rect_i32_equal(host->committed_work_area, work_area);
    if (policy_changed || os_mismatch)
    {
        if (host->monitors.ops.set_work_area(host->monitors.list, monitor, work_area) != REACH_OK)
        {
            return;
        }
        host->committed_work_area_monitor = monitor;
        host->committed_work_area = work_area;
        host->has_committed_work_area = 1;
        if (policy_changed)
        {
            host->work_area_refit_pending = 1;
        }
        reach_host_sync_window_layout(host);
    }

    if (host->work_area_refit_pending)
    {
        reach_host_stream_work_area_refit(host, host->committed_work_area);
    }
}

void reach_host_release_work_area(reach_host *host)
{
    if (host == nullptr)
    {
        return;
    }
    if (host->has_committed_work_area &&
        !reach_rect_i32_equal(host->committed_work_area, host->committed_work_area_monitor))
    {
        if (host->monitors.list != nullptr && REACH_PORT_PRESENT(host->monitors))
        {
            (void)host->monitors.ops.set_work_area(host->monitors.list,
                                                   host->committed_work_area_monitor,
                                                   host->committed_work_area_monitor);
        }
        reach_host_stream_work_area_refit(host, host->committed_work_area_monitor);
    }
    host->has_committed_work_area = 0;
    host->work_area_refit_pending = 0;
}

static void reach_host_union_reserved(reach_rect_f32 *bounds, reach_rect_f32 reserved)
{
    if (reserved.width <= 0.0f || reserved.height <= 0.0f)
    {
        return;
    }
    if (bounds->width <= 0.0f || bounds->height <= 0.0f)
    {
        *bounds = reserved;
        return;
    }
    float left = fminf(bounds->x, reserved.x);
    float top = fminf(bounds->y, reserved.y);
    float right = fmaxf(bounds->x + bounds->width, reserved.x + reserved.width);
    float bottom = fmaxf(bounds->y + bounds->height, reserved.y + reserved.height);
    bounds->x = left;
    bounds->y = top;
    bounds->width = right > left ? right - left : 0.0f;
    bounds->height = bottom > top ? bottom - top : 0.0f;
}

static reach_rect_f32 reach_host_available_bounds(const reach_host *host,
                                                  reach_rect_f32 monitor_bounds,
                                                  reach_rect_f32 *out_left_reserved,
                                                  reach_rect_f32 *out_right_reserved)
{
    if (out_left_reserved != nullptr)
    {
        *out_left_reserved = {};
    }
    if (out_right_reserved != nullptr)
    {
        *out_right_reserved = {};
    }
    reach_rect_f32 available = monitor_bounds;
    float right = monitor_bounds.x + monitor_bounds.width;
    float bottom = monitor_bounds.y + monitor_bounds.height;
    for (size_t index = 0; index < host->surface_count; ++index)
    {
        const reach_feature_runtime *runtime = &host->feature_runtimes[index];
        if (!runtime->resolved_bounds_valid || runtime->definition == nullptr)
        {
            continue;
        }

        reach_rect_f32 reserved = runtime->resolved_bounds;
        if (runtime->resolved_reservation_edge == REACH_LAYOUT_RESERVATION_TOP)
        {
            float edge = reserved.y + reserved.height;
            if (edge > available.y)
            {
                available.y = edge;
            }
        }
        else if (runtime->resolved_reservation_edge == REACH_LAYOUT_RESERVATION_BOTTOM)
        {
            if (reserved.y < bottom)
            {
                bottom = reserved.y;
            }
        }
        else if (runtime->resolved_reservation_edge == REACH_LAYOUT_RESERVATION_LEFT)
        {
            float edge = reserved.x + reserved.width;
            if (edge > available.x)
            {
                available.x = edge;
            }
            if (out_left_reserved != nullptr)
            {
                reach_host_union_reserved(out_left_reserved, reserved);
            }
        }
        else if (runtime->resolved_reservation_edge == REACH_LAYOUT_RESERVATION_RIGHT)
        {
            if (reserved.x < right)
            {
                right = reserved.x;
            }
            if (out_right_reserved != nullptr)
            {
                reach_host_union_reserved(out_right_reserved, reserved);
            }
        }
    }

    available.height = bottom > available.y ? bottom - available.y : 0.0f;
    available.width = right > available.x ? right - available.x : 0.0f;
    return available;
}

static void reach_host_fill_surface_context(reach_host *host, const reach_feature_runtime *desc,
                                            const reach_host_frame_context *ctx,
                                            reach_feature_surface_context *out)
{
    *out = {};
    out->theme = reach_theme_service_theme(host->theme);
    out->theme_revision = reach_theme_service_revision(host->theme);
    out->monitor_bounds = ctx != nullptr ? ctx->monitor_bounds : reach_rect_f32{};
    out->available_bounds = out->monitor_bounds;
    if (ctx != nullptr && desc->definition != nullptr &&
        desc->definition->layout.uses_reserved_bounds)
    {
        out->available_bounds = reach_host_available_bounds(
            host, out->monitor_bounds, &out->left_reserved_bounds, &out->right_reserved_bounds);
    }
    out->last_bounds = desc->surface->last_bounds;
    out->text_measure.context = desc->surface->renderer.backend;
    out->text_measure.measure = desc->surface->renderer.ops.measure_text;
    out->dpi_scale = reach_host_surface_dpi_scale(host, desc->definition->id);
    out->icon_size_px = reach_host_icon_size_px_for_scale(out->dpi_scale);
    out->bounds_valid = desc->surface->bounds_valid;
    out->retained_supported =
        REACH_PORT_PRESENT(desc->surface->renderer) &&
        desc->surface->renderer.ops.retained_supported(desc->surface->renderer.backend);
    out->window_thumbnails_supported =
        out->retained_supported && REACH_PORT_PRESENT(desc->surface->renderer) &&
        desc->surface->renderer.ops.window_thumbnails_supported(desc->surface->renderer.backend);
    out->preferred_front_source = desc->preferred_front_source;
}

static reach_result
reach_host_execute_registered_surface(reach_host *host, reach_feature_runtime *desc,
                                      const reach_feature_surface_context *ctx,
                                      const reach_feature_surface_geometry *geometry)
{
    reach_render_command_buffer *commands = host->render_commands.begin();
    reach_workload_add(REACH_WORKLOAD_COMMAND_BUILDS, 1);
    reach_result result =
        desc->definition->surface_ops->append_render_commands(desc->capsule, ctx, commands);
    if (result != REACH_OK)
    {
        return result;
    }
    desc->surface->commands_require_content_sampling = commands->requires_content_sampling;
    const reach_feature_definition *definition = desc->definition;
    if (geometry->presentation.retained)
    {
        commands->has_presentation = 1;
        commands->presentation = geometry->presentation.group;
        if (ctx->content_transform_active)
        {
            reach_render_command_buffer_set_content_transform(commands, ctx->content_rect,
                                                              ctx->render_transform);
        }
        else if (desc->surface->retained_presentation)
        {
            reach_render_command_buffer_set_content_transform(
                commands, desc->surface->render_content_rect, desc->surface->render_transform);
        }
        else
        {
            reach_host_stamp_surface_content(host, desc->definition->id, commands);
        }
        commands->presentation.bounds = commands->content_rect;
        commands->presentation_center_x =
            geometry->presentation.center_x.generation
                ? reach_motion_affine(&geometry->presentation.center_x,
                                      commands->content_transform.scale_x,
                                      commands->content_transform.offset_x)
                : reach_motion{};
        commands->presentation_center_y =
            geometry->presentation.center_y.generation
                ? reach_motion_affine(&geometry->presentation.center_y,
                                      commands->content_transform.scale_y,
                                      commands->content_transform.offset_y)
                : reach_motion{};
    }
    desc->surface->fallback_animation_active =
        reach_render_backend_content_sampling_active(&desc->surface->renderer, commands);
    if (definition != nullptr && definition->surface.popup_chrome)
    {
        result = reach_host_render_popup_surface(host, desc->definition->id, desc->surface,
                                                 geometry->visible_bounds, geometry->notch_anchor_x,
                                                 geometry->notch_side, commands);
        desc->surface->fallback_animation_active =
            reach_render_backend_content_sampling_active(&desc->surface->renderer, commands);
        return result;
    }
    if (!geometry->presentation.retained)
    {
        reach_host_stamp_surface_content(host, desc->definition->id, commands);
    }
    if (ctx->content_transform_active)
    {
        reach_render_command_buffer_set_content_transform(commands, ctx->content_rect,
                                                          ctx->render_transform);
    }

    if (!REACH_PORT_PRESENT(desc->surface->renderer))
    {
        return REACH_OK;
    }
    result = desc->surface->renderer.ops.begin_frame(desc->surface->renderer.backend);
    if (result != REACH_OK)
    {
        return result;
    }
    result = desc->surface->renderer.ops.execute(desc->surface->renderer.backend, commands);
    reach_result end_result =
        desc->surface->renderer.ops.end_frame(desc->surface->renderer.backend);
    desc->surface->fallback_animation_active =
        reach_render_backend_content_sampling_active(&desc->surface->renderer, commands);
    return result != REACH_OK ? result : end_result;
}

static int32_t reach_host_bar_position_only(const reach_feature_runtime *desc)
{
    if (!reach_host_bar_reveal_enabled(desc) ||
        desc->definition->surface.bar_reveal.ops->animation == nullptr)
    {
        return 0;
    }
    reach_bar_reveal_animation animation =
        desc->definition->surface.bar_reveal.ops->animation(desc->capsule);
    return animation.position_animating && !animation.content_animating;
}

void reach_host_sync_surface_pointer_observation(reach_host *host,
                                                 const reach_feature_runtime *desc)
{
    const reach_feature_surface_ops *ops = desc->definition->surface_ops;
    if (ops->pointer_observation != nullptr)
    {
        reach_rect_union shape = {};
        if (!ops->pointer_observation(desc->capsule, &shape))
        {
            shape.count = 0;
        }
        reach_host_set_pointer_observation(host, desc->definition->id, &shape);
    }
}

static int32_t reach_host_surface_layout_context_equal(const reach_feature_surface_context *a,
                                                       const reach_feature_surface_context *b)
{
    return a->theme == b->theme && a->theme_revision == b->theme_revision &&
           reach_rect_equal(a->monitor_bounds, b->monitor_bounds) &&
           reach_rect_equal(a->available_bounds, b->available_bounds) &&
           reach_rect_equal(a->left_reserved_bounds, b->left_reserved_bounds) &&
           reach_rect_equal(a->right_reserved_bounds, b->right_reserved_bounds) &&
           reach_rect_equal(a->anchor_bounds, b->anchor_bounds) &&
           a->text_measure.context == b->text_measure.context &&
           a->text_measure.measure == b->text_measure.measure && a->dpi_scale == b->dpi_scale &&
           a->icon_size_px == b->icon_size_px && a->transition_visible == b->transition_visible &&
           a->bounds_valid == b->bounds_valid &&
           reach_rect_equal(a->anchor_button, b->anchor_button) &&
           a->anchor_bar_edge_y == b->anchor_bar_edge_y &&
           a->anchor_bar_edge_x == b->anchor_bar_edge_x &&
           a->anchor_bar_height == b->anchor_bar_height &&
           a->anchor_direction == b->anchor_direction && a->anchor_valid == b->anchor_valid &&
           a->window_thumbnails_supported == b->window_thumbnails_supported &&
           a->preferred_front_source == b->preferred_front_source;
}

static int32_t reach_host_surface_geometry_equal(const reach_feature_surface_geometry *a,
                                                 const reach_feature_surface_geometry *b)
{
    return reach_rect_equal(a->visible_bounds, b->visible_bounds) &&
           reach_rect_equal(a->envelope_bounds, b->envelope_bounds) &&
           reach_rect_equal(a->window_clip_bounds, b->window_clip_bounds) &&
           a->has_input_bounds == b->has_input_bounds &&
           reach_motion_equal(&a->input_bounds.x, &b->input_bounds.x) &&
           reach_motion_equal(&a->input_bounds.y, &b->input_bounds.y) &&
           reach_motion_equal(&a->input_bounds.width, &b->input_bounds.width) &&
           reach_motion_equal(&a->input_bounds.height, &b->input_bounds.height) &&
           a->presentation_sync == b->presentation_sync && a->raise_desktop == b->raise_desktop &&
           reach_motion_equal(&a->desktop_blur, &b->desktop_blur) &&
           a->manage_monitor_work_area == b->manage_monitor_work_area &&
           a->reserve_monitor_work_area == b->reserve_monitor_work_area &&
           a->has_work_area_edge == b->has_work_area_edge &&
           a->work_area_edge == b->work_area_edge &&
           a->work_area_clearance == b->work_area_clearance &&
           reach_rect_equal(a->work_area_bounds, b->work_area_bounds) &&
           a->bar_reveal_policy == b->bar_reveal_policy && a->bar_hold_shown == b->bar_hold_shown &&
           a->notch_anchor_x == b->notch_anchor_x && a->notch_side == b->notch_side &&
           a->deadline_seconds == b->deadline_seconds &&
           a->wait_for_presentation == b->wait_for_presentation &&
           a->presentation.max_scale == b->presentation.max_scale &&
           reach_rect_equal(a->presentation.translation_bounds,
                            b->presentation.translation_bounds) &&
           a->presentation.retained == b->presentation.retained &&
           reach_motion_equal(&a->presentation.center_x, &b->presentation.center_x) &&
           reach_motion_equal(&a->presentation.center_y, &b->presentation.center_y) &&
           reach_render_group_equal(&a->presentation.group, &b->presentation.group) &&
           a->cursor_kind == b->cursor_kind &&
           reach_rect_equal(a->cursor_region, b->cursor_region) &&
           a->stack_window == b->stack_window && a->stack_in_front == b->stack_in_front;
}

static reach_result reach_host_sync_desktop_blur(reach_host *host, reach_feature_runtime *desc,
                                                 const reach_motion *blur)
{
    const int32_t active = blur != nullptr && blur->generation != 0;
    if (!REACH_PORT_PRESENT(host->wallpaper_surface) ||
        (active && desc->desktop_blur_active && desc->frame_context_valid &&
         reach_motion_equal(blur, &desc->frame_geometry.desktop_blur)) ||
        (!active && !desc->desktop_blur_active))
    {
        return REACH_OK;
    }
    const reach_result result = host->wallpaper_surface.ops.set_blur(
        host->wallpaper_surface.surface, active ? blur : nullptr);
    if (result == REACH_OK)
        desc->desktop_blur_active = active;
    return result;
}

reach_result reach_host_clear_desktop_blur(reach_host *host)
{
    if (host == nullptr || !REACH_PORT_PRESENT(host->wallpaper_surface))
        return REACH_OK;
    for (size_t index = 0; index < host->surface_count; ++index)
    {
        reach_feature_runtime *desc = &host->feature_runtimes[index];
        const reach_result result = reach_host_sync_desktop_blur(host, desc, nullptr);
        if (result != REACH_OK)
            return result;
    }
    return REACH_OK;
}

reach_result reach_host_sync_surface_presentation(reach_host *host, reach_feature_runtime *desc,
                                                  reach_result result)
{
    if (result == REACH_OK)
    {
        result = REACH_PORT_PRESENT(desc->surface->renderer)
                     ? desc->surface->renderer.ops.synchronize(desc->surface->renderer.backend)
                     : REACH_ERROR;
    }
    if (desc->definition->capsule_ops->presentation_committed != nullptr)
    {
        reach_feature_tick_result tick = {};
        desc->definition->capsule_ops->presentation_committed(desc->capsule, result, &tick);
        reach_host_apply_feature_tick_result(host, desc, &tick);
    }
    return result;
}

static void reach_host_cache_surface_frame(reach_feature_runtime *desc,
                                           const reach_feature_surface_context *layout,
                                           const reach_feature_surface_geometry *geometry)
{
    desc->layout_context = *layout;
    desc->layout_context.last_bounds = desc->surface->last_bounds;
    desc->layout_context.bounds_valid = desc->surface->bounds_valid;
    desc->frame_geometry = *geometry;
    desc->frame_retained_supported =
        REACH_PORT_PRESENT(desc->surface->renderer) &&
        desc->surface->renderer.ops.retained_supported(desc->surface->renderer.backend);
    desc->frame_window = desc->surface->window.window;
    desc->frame_native_target =
        REACH_PORT_PRESENT(desc->surface->window)
            ? desc->surface->window.ops.native_id(desc->surface->window.window)
            : 0;
    desc->frame_context_valid = 1;
}

static void reach_host_resolve_surface_monitor(const reach_host *host, reach_feature_runtime *desc,
                                               reach_host_frame_context *ctx)
{
    const uint32_t id = desc->definition->surface_ops->monitor != nullptr
                            ? desc->definition->surface_ops->monitor(desc->capsule)
                            : 0;
    desc->dpi_scale = reach_host_layout_dpi_scale(host);
    const size_t count = id != 0 ? host->monitors.ops.count(host->monitors.list) : 0;
    for (size_t index = 0; index < count; ++index)
    {
        reach_monitor_info monitor = {};
        if (host->monitors.ops.get(host->monitors.list, index, &monitor) && monitor.id == id)
        {
            ctx->monitor_bounds = reach_rect_i32_to_f32(monitor.bounds);
            desc->dpi_scale = reach_host_monitor_dpi_scale(&monitor);
            return;
        }
    }
}

int32_t reach_host_surface_clip_shrink_ready(const reach_surface_runtime *surface)
{
    if (surface == nullptr || !surface->clip_shrink_pending)
    {
        return 0;
    }
    if (!REACH_PORT_PRESENT(surface->renderer))
    {
        return 1;
    }
    return surface->renderer.ops.commit_complete(surface->renderer.backend,
                                                 surface->pending_clip_fence);
}

void reach_host_flush_pending_clip_shrinks(reach_host *host)
{
    if (host == nullptr)
    {
        return;
    }
    for (size_t index = 0; index < host->surface_count; ++index)
    {
        reach_surface_runtime *surface = host->feature_runtimes[index].surface;
        if (!reach_host_surface_clip_shrink_ready(surface))
        {
            continue;
        }
        if (REACH_PORT_PRESENT(surface->window))
        {
            (void)surface->window.ops.set_clip_bounds(surface->window.window,
                                                      &surface->pending_clip_bounds);
            surface->last_clip_bounds = surface->pending_clip_bounds;
            surface->clip_bounds_valid = 1;
        }
        surface->clip_shrink_pending = 0;
        surface->pending_clip_fence = 0;
    }
}

static void reach_host_apply_or_fence_clip_shrink(reach_surface_runtime *surface,
                                                  reach_rect_f32 window_clip, int32_t rendered)
{
    if (surface == nullptr || !REACH_PORT_PRESENT(surface->window))
    {
        return;
    }
    if (!rendered)
    {
        if (surface->clip_shrink_pending)
        {
            surface->pending_clip_bounds = window_clip;
            return;
        }
        (void)surface->window.ops.set_clip_bounds(surface->window.window, &window_clip);
        surface->last_clip_bounds = window_clip;
        surface->clip_bounds_valid = 1;
        return;
    }
    if (surface->clip_shrink_pending && reach_rect_equal(surface->pending_clip_bounds, window_clip))
    {
        return;
    }
    uint64_t fence = 0;
    if (REACH_PORT_PRESENT(surface->renderer) &&
        surface->renderer.ops.request_commit(surface->renderer.backend, &fence) == REACH_OK &&
        fence != 0)
    {
        surface->pending_clip_bounds = window_clip;
        surface->pending_clip_fence = fence;
        surface->clip_shrink_pending = 1;
        return;
    }
    (void)surface->window.ops.set_clip_bounds(surface->window.window, &window_clip);
    surface->last_clip_bounds = window_clip;
    surface->clip_bounds_valid = 1;
    surface->clip_shrink_pending = 0;
    surface->pending_clip_fence = 0;
}

reach_result reach_host_frame_registered_surface(reach_host *host, reach_feature_runtime *desc,
                                                 const reach_host_frame_context *primary)
{
    REACH_ASSERT(host != nullptr);
    REACH_ASSERT(desc != nullptr);
    REACH_ASSERT(primary != nullptr);
    if (host == nullptr || desc == nullptr || primary == nullptr || desc->definition == nullptr ||
        desc->surface == nullptr || !REACH_PORT_PRESENT(desc->surface->window))
    {
        return REACH_OK;
    }
    if (desc->definition->surface_ops == nullptr ||
        desc->definition->surface_ops->arrange == nullptr ||
        desc->definition->surface_ops->append_render_commands == nullptr ||
        desc->definition->capsule_ops == nullptr ||
        desc->definition->capsule_ops->surface_geometry == nullptr)
    {
        return REACH_ERROR;
    }

    reach_host_frame_context resolved = *primary;
    reach_host_resolve_surface_monitor(host, desc, &resolved);
    const reach_host_frame_context *ctx = &resolved;

    int32_t capsule_needs_frame = reach_host_surface_needs_frame(desc);
    int32_t needs_frame = capsule_needs_frame || desc->surface->fallback_animation_active;
    int32_t active = reach_host_surface_presented(desc);
    int32_t visible = active;
    int32_t frame_active = active;
    if (!visible)
    {
        const reach_result blur_result = reach_host_sync_desktop_blur(host, desc, nullptr);
        if (blur_result != REACH_OK)
            return blur_result;
        desc->surface->fallback_animation_active = 0;
        desc->surface->commands_require_content_sampling = 0;
        desc->surface->clip_bounds_valid = 0;
        desc->surface->clip_shrink_pending = 0;
        desc->surface->pending_clip_fence = 0;
        desc->frame_context_valid = 0;
        desc->resolved_anchor_valid = 0;
        if (REACH_PORT_PRESENT(desc->surface->window))
            (void)desc->surface->window.ops.set_input_presentation(desc->surface->window.window,
                                                                   nullptr);
        reach_host_set_surface_visible(host, desc->definition->id, 0);
        reach_feature_surface_geometry hidden_geometry = {};
        desc->definition->capsule_ops->surface_geometry(desc->capsule, &hidden_geometry);
        hidden_geometry.reserve_monitor_work_area = 0;
        reach_host_record_work_area_claim(desc, &hidden_geometry, ctx->monitor_bounds);
        desc->preferred_front_source = 0;
        reach_host_sync_surface_pointer_observation(host, desc);
        return REACH_OK;
    }
    reach_host_set_surface_visible(host, desc->definition->id, visible);

    reach_feature_surface_context surface_ctx = {};
    reach_host_fill_surface_context(host, desc, ctx, &surface_ctx);
    surface_ctx.transition_visible = visible;
    reach_feature_layout_anchor layout_anchor = {};
    (void)reach_host_resolve_popup_owner(desc, &layout_anchor);
    reach_surface_id anchor_id = layout_anchor.surface;
    if (!reach_host_layout_anchor_equal(&layout_anchor, &desc->resolved_anchor_owner))
        desc->resolved_anchor_valid = 0;
    if (anchor_id < host->surface_count)
    {
        reach_feature_runtime *anchor = &host->feature_runtimes[anchor_id];
        if (reach_host_game_mode_enabled(host) && !anchor->resolved_bounds_valid &&
            (anchor->definition->surface.behavior_flags &
             REACH_SURFACE_BEHAVIOR_GAME_MODE_VISIBLE) == 0)
        {
            reach_feature_surface_context arrange = {};
            arrange.theme = surface_ctx.theme;
            arrange.monitor_bounds = surface_ctx.monitor_bounds;
            arrange.dpi_scale = surface_ctx.dpi_scale;
            reach_workload_add(REACH_WORKLOAD_LAYOUTS, 1);
            (void)anchor->definition->surface_ops->arrange(anchor->capsule, &arrange);
            reach_feature_surface_geometry geometry = {};
            anchor->definition->capsule_ops->surface_geometry(anchor->capsule, &geometry);
            anchor->resolved_bounds = geometry.visible_bounds;
            anchor->resolved_bounds_valid = 1;
        }
        if (anchor->resolved_bounds_valid)
        {
            surface_ctx.anchor_bounds = anchor->resolved_bounds;
        }
        if (anchor->definition->resolve_anchor != nullptr)
        {
            reach_feature_anchor resolved = {};
            if (anchor->definition->resolve_anchor(anchor->capsule, layout_anchor.slot,
                                                   layout_anchor.index, layout_anchor.identity,
                                                   &resolved))
            {
                desc->resolved_anchor_owner = layout_anchor;
                desc->resolved_anchor = resolved;
                desc->resolved_anchor_bounds = surface_ctx.anchor_bounds;
                desc->resolved_anchor_valid = 1;
            }
            else if (layout_anchor.identity == 0)
                desc->resolved_anchor_valid = 0;
            if (desc->resolved_anchor_valid)
            {
                surface_ctx.anchor_bounds = desc->resolved_anchor_bounds;
                surface_ctx.anchor_button = desc->resolved_anchor.button;
                surface_ctx.anchor_bar_edge_y = desc->resolved_anchor.bar_edge_y;
                surface_ctx.anchor_bar_edge_x = desc->resolved_anchor.bar_edge_x;
                surface_ctx.anchor_bar_height = desc->resolved_anchor.bar_height;
                surface_ctx.anchor_direction = desc->resolved_anchor.direction;
                surface_ctx.anchor_valid = 1;
            }
        }
    }

    reach_feature_surface_geometry current_geometry = {};
    desc->definition->capsule_ops->surface_geometry(desc->capsule, &current_geometry);
    const reach_result blur_result =
        reach_host_sync_desktop_blur(host, desc, &current_geometry.desktop_blur);
    if (blur_result != REACH_OK)
        return blur_result;
    int32_t retained_supported =
        REACH_PORT_PRESENT(desc->surface->renderer) &&
        desc->surface->renderer.ops.retained_supported(desc->surface->renderer.backend);
    reach_window_id native_target =
        REACH_PORT_PRESENT(desc->surface->window)
            ? desc->surface->window.ops.native_id(desc->surface->window.window)
            : 0;
    int32_t render_context_changed =
        !desc->frame_context_valid || desc->frame_window != desc->surface->window.window ||
        desc->frame_native_target != native_target ||
        desc->frame_retained_supported != retained_supported ||
        !reach_host_surface_layout_context_equal(&surface_ctx, &desc->layout_context) ||
        !reach_host_surface_geometry_equal(&current_geometry, &desc->frame_geometry);
    int32_t frame_context_changed =
        render_context_changed ||
        !reach_rect_equal(surface_ctx.last_bounds, desc->layout_context.last_bounds);
    const auto &renderer = desc->surface->renderer;
    int32_t renderer_sampling =
        !capsule_needs_frame && !desc->surface->commands_require_content_sampling &&
        REACH_PORT_PRESENT(renderer) && renderer.ops.content_sampling_required(renderer.backend);
    int32_t bar_visibility_pending =
        host->dirty.bar_visibility && desc->definition->surface.bar_reveal.ops != nullptr;
    if ((!needs_frame || renderer_sampling) && !host->dirty.layout && !host->dirty.render &&
        !desc->surface->dirty_flags &&
        current_geometry.presentation_sync == REACH_FEATURE_PRESENTATION_SYNC_NONE &&
        !frame_context_changed && !bar_visibility_pending)
    {
        reach_result sampling_result = REACH_OK;
        if (renderer_sampling)
        {
            sampling_result = renderer.ops.sample_content(renderer.backend);
            desc->surface->fallback_animation_active =
                renderer.ops.content_sampling_required(renderer.backend);
        }
        return sampling_result;
    }
    reach_feature_surface_context layout_context = surface_ctx;
    desc->frame_context_valid = 0;
    reach_workload_add(REACH_WORKLOAD_LAYOUTS, 1);
    int32_t layout_changed = desc->definition->surface_ops->arrange(desc->capsule, &surface_ctx);
    reach_host_sync_surface_pointer_observation(host, desc);
    if (needs_frame)
    {
        desc->surface->dirty_flags = 1;
        reach_host_request_update(host);
    }
    reach_feature_surface_geometry geometry = {};
    desc->definition->capsule_ops->surface_geometry(desc->capsule, &geometry);
    desc->bar_auto_hide_active =
        reach_host_bar_auto_hide_active(host, desc, &geometry, ctx->monitor_bounds);
    int32_t geometry_changed = !desc->resolved_bounds_valid ||
                               !reach_rect_equal(desc->resolved_bounds, geometry.visible_bounds);
    desc->resolved_bounds = geometry.visible_bounds;
    desc->resolved_bounds_valid = 1;
    surface_ctx.visible_bounds = geometry.visible_bounds;
    reach_host_record_work_area_claim(desc, &geometry, ctx->monitor_bounds);

    reach_rect_f32 bounds = geometry.visible_bounds;
    if (desc->definition->surface.bar_reveal.ops != nullptr)
    {
        bounds = reach_host_reconcile_bar_visibility(
            host, desc->definition->id, geometry.visible_bounds, ctx->monitor_bounds, &geometry);
        desc->definition->capsule_ops->surface_geometry(desc->capsule, &geometry);
    }
    int32_t presentation_changed =
        geometry.presentation.retained &&
        (!desc->frame_geometry.presentation.retained ||
         !reach_rect_equal(geometry.presentation.translation_bounds,
                           desc->frame_geometry.presentation.translation_bounds) ||
         !reach_render_group_equal(&geometry.presentation.group,
                                   &desc->frame_geometry.presentation.group));
    if (REACH_PORT_PRESENT(desc->surface->window))
        (void)desc->surface->window.ops.set_input_passthrough(
            desc->surface->window.window, (desc->definition->surface.behavior_flags &
                                           REACH_SURFACE_BEHAVIOR_INPUT_PASSTHROUGH) != 0 ||
                                              geometry.wait_for_presentation);
    reach_shadow_pad shadow_pad = reach_host_surface_shadow_pad(host, desc->definition->id);
    if (geometry.presentation.retained)
    {
        reach_rect_f32 translation = geometry.presentation.translation_bounds;
        float maximum_scale = geometry.presentation.max_scale;
        reach_host_surface_presentation_extent(&geometry.presentation.group, &translation,
                                               &maximum_scale);
        shadow_pad.left = ceilf(shadow_pad.left * maximum_scale);
        shadow_pad.top = ceilf(shadow_pad.top * maximum_scale);
        shadow_pad.right = ceilf(shadow_pad.right * maximum_scale);
        shadow_pad.bottom = ceilf(shadow_pad.bottom * maximum_scale);
        reach_host_surface_presentation_frame frame = reach_host_surface_presentation_frame_compute(
            geometry.visible_bounds, geometry.envelope_bounds, shadow_pad, translation,
            maximum_scale);
        bounds = frame.window_bounds;
        reach_point_f32 parking = reach_host_bar_parking_offset(desc, geometry.visible_bounds);
        bounds.x += parking.x;
        bounds.y += parking.y;
        surface_ctx.content_rect = frame.content_rect;
        surface_ctx.render_transform = frame.render_transform;
        surface_ctx.content_transform_active = 1;
        desc->surface->render_content_rect = surface_ctx.content_rect;
        desc->surface->render_transform = surface_ctx.render_transform;
        desc->surface->retained_presentation = 1;
        if (REACH_PORT_PRESENT(desc->surface->window))
            (void)desc->surface->window.ops.set_input_regions(desc->surface->window.window,
                                                              &surface_ctx.content_rect, 1);
        if (REACH_PORT_PRESENT(desc->surface->window))
        {
            reach_platform_window_input_presentation input = {};
            input.bounds = surface_ctx.content_rect;
            input.x = geometry.presentation.group.x;
            input.y = geometry.presentation.group.y;
            input.scale = geometry.presentation.group.scale;
            input.scale_y = geometry.presentation.group.scale_y;
            if (geometry.presentation.center_x.generation)
                input.center_x = reach_motion_affine(&geometry.presentation.center_x,
                                                     surface_ctx.render_transform.scale_x,
                                                     surface_ctx.render_transform.offset_x);
            if (geometry.presentation.center_y.generation)
                input.center_y = reach_motion_affine(&geometry.presentation.center_y,
                                                     surface_ctx.render_transform.scale_y,
                                                     surface_ctx.render_transform.offset_y);
            input.has_motion_bounds = geometry.has_input_bounds;
            input.input_regions_at = desc->definition->capsule_ops->input_regions_at;
            input.input_regions_user = desc->capsule;
            input.input_regions_transform =
                surface_ctx.content_transform_active
                    ? surface_ctx.render_transform
                    : reach_transform_f32{1, 1, shadow_pad.left, shadow_pad.top};
            if (geometry.has_input_bounds)
            {
                reach_transform_f32 transform =
                    surface_ctx.content_transform_active
                        ? surface_ctx.render_transform
                        : reach_transform_f32{1, 1, shadow_pad.left, shadow_pad.top};
                input.motion_bounds =
                    reach_rect_motion_transform(&geometry.input_bounds, transform);
            }
            (void)desc->surface->window.ops.set_input_presentation(desc->surface->window.window,
                                                                   &input);
        }
    }
    if (!geometry.presentation.retained && REACH_PORT_PRESENT(desc->surface->window))
    {
        reach_platform_window_input_presentation input = {};
        input.has_motion_bounds = geometry.has_input_bounds;
        input.input_regions_at = desc->definition->capsule_ops->input_regions_at;
        input.input_regions_user = desc->capsule;
        input.input_regions_transform =
            surface_ctx.content_transform_active
                ? surface_ctx.render_transform
                : reach_transform_f32{1, 1, shadow_pad.left, shadow_pad.top};
        if (geometry.has_input_bounds)
        {
            reach_transform_f32 transform =
                surface_ctx.content_transform_active
                    ? surface_ctx.render_transform
                    : reach_transform_f32{1, 1, shadow_pad.left, shadow_pad.top};
            input.motion_bounds = reach_rect_motion_transform(&geometry.input_bounds, transform);
            reach_rect_f32 region = {shadow_pad.left, shadow_pad.top, geometry.visible_bounds.width,
                                     geometry.visible_bounds.height};
            if (REACH_PORT_PRESENT(desc->surface->window))
                (void)desc->surface->window.ops.set_input_regions(desc->surface->window.window,
                                                                  &region, 1);
        }
        (void)desc->surface->window.ops.set_input_presentation(
            desc->surface->window.window,
            geometry.has_input_bounds || input.input_regions_at != nullptr ? &input : nullptr);
    }
    int32_t has_window_clip = 0;
    reach_rect_f32 window_clip = {};
    if ((desc->definition->surface.behavior_flags & REACH_SURFACE_BEHAVIOR_CLIP_TO_MONITOR) != 0)
    {
        window_clip = ctx->monitor_bounds;
        has_window_clip = 1;
    }
    if (geometry.window_clip_bounds.width > 0.0f && geometry.window_clip_bounds.height > 0.0f)
    {
        float min_x = 0.0f, max_x = 0.0f, min_y = 0.0f, max_y = 0.0f;
        float max_scale = 1.0f;
        if (geometry.presentation.retained)
        {
            if (geometry.presentation.group.x.generation != 0)
                (void)reach_motion_range(&geometry.presentation.group.x, &min_x, &max_x);
            if (geometry.presentation.group.y.generation != 0)
                (void)reach_motion_range(&geometry.presentation.group.y, &min_y, &max_y);
            reach_rect_f32 unused_translation = {};
            reach_host_surface_presentation_extent(&geometry.presentation.group,
                                                   &unused_translation, &max_scale);
        }
        float extra_left = 0.0f, extra_right = 0.0f, extra_top = 0.0f, extra_bottom = 0.0f;
        if (max_scale > 1.0f)
        {
            float cx = geometry.visible_bounds.width * 0.5f;
            float cy = geometry.visible_bounds.height * 0.5f;
            if (geometry.presentation.retained)
            {
                if (geometry.presentation.center_x.generation != 0)
                    cx = reach_motion_value(&geometry.presentation.center_x);
                if (geometry.presentation.center_y.generation != 0)
                    cy = reach_motion_value(&geometry.presentation.center_y);
            }
            float clip_cx = cx + geometry.visible_bounds.x - geometry.window_clip_bounds.x;
            float clip_cy = cy + geometry.visible_bounds.y - geometry.window_clip_bounds.y;
            float grow = max_scale - 1.0f;
            extra_left = fmaxf(0.0f, clip_cx) * grow;
            extra_right = fmaxf(0.0f, geometry.window_clip_bounds.width - clip_cx) * grow;
            extra_top = fmaxf(0.0f, clip_cy) * grow;
            extra_bottom = fmaxf(0.0f, geometry.window_clip_bounds.height - clip_cy) * grow;
        }
        float left = floorf(geometry.window_clip_bounds.x - extra_left - shadow_pad.left + min_x);
        float top = floorf(geometry.window_clip_bounds.y - extra_top - shadow_pad.top + min_y);
        float right = ceilf(geometry.window_clip_bounds.x + geometry.window_clip_bounds.width +
                            extra_right + shadow_pad.right + max_x);
        float bottom = ceilf(geometry.window_clip_bounds.y + geometry.window_clip_bounds.height +
                             extra_bottom + shadow_pad.bottom + max_y);
        reach_rect_f32 active_clip = {left, top, fmaxf(0.0f, right - left),
                                      fmaxf(0.0f, bottom - top)};
        if (has_window_clip)
        {
            float clip_left = fmaxf(window_clip.x, active_clip.x);
            float clip_top = fmaxf(window_clip.y, active_clip.y);
            float clip_right =
                fminf(window_clip.x + window_clip.width, active_clip.x + active_clip.width);
            float clip_bottom =
                fminf(window_clip.y + window_clip.height, active_clip.y + active_clip.height);
            window_clip = {clip_left, clip_top, fmaxf(0.0f, clip_right - clip_left),
                           fmaxf(0.0f, clip_bottom - clip_top)};
        }
        else
        {
            window_clip = active_clip;
            has_window_clip = 1;
        }
    }
    int32_t defer_clip_shrink = 0;
    if (has_window_clip && REACH_PORT_PRESENT(desc->surface->window))
    {
        int32_t clip_same = desc->surface->clip_bounds_valid &&
                            reach_rect_equal(desc->surface->last_clip_bounds, window_clip);
        int32_t clip_shrinking =
            desc->surface->clip_bounds_valid && !clip_same &&
            window_clip.x >= desc->surface->last_clip_bounds.x - 0.5f &&
            window_clip.y >= desc->surface->last_clip_bounds.y - 0.5f &&
            window_clip.x + window_clip.width <=
                desc->surface->last_clip_bounds.x + desc->surface->last_clip_bounds.width + 0.5f &&
            window_clip.y + window_clip.height <=
                desc->surface->last_clip_bounds.y + desc->surface->last_clip_bounds.height + 0.5f;
        if (clip_shrinking)
        {
            defer_clip_shrink = 1;
        }
        else
        {
            desc->surface->clip_shrink_pending = 0;
            desc->surface->pending_clip_fence = 0;
            if (!clip_same)
            {
                (void)desc->surface->window.ops.set_clip_bounds(desc->surface->window.window,
                                                                &window_clip);
                desc->surface->last_clip_bounds = window_clip;
                desc->surface->clip_bounds_valid = 1;
            }
        }
    }
    else if (!has_window_clip && REACH_PORT_PRESENT(desc->surface->window))
    {
        desc->surface->clip_shrink_pending = 0;
        desc->surface->pending_clip_fence = 0;
        if (desc->surface->clip_bounds_valid)
        {
            (void)desc->surface->window.ops.set_clip_bounds(desc->surface->window.window, nullptr);
            desc->surface->clip_bounds_valid = 0;
        }
    }
    reach_host_sync_surface_cursor_region(
        desc, &geometry,
        surface_ctx.content_transform_active
            ? surface_ctx.render_transform
            : reach_transform_f32{1, 1, shadow_pad.left, shadow_pad.top});
    surface_ctx.render_bounds = bounds;

    int32_t window_changed = 0;
    reach_result result = reach_host_apply_window_state(
        &desc->surface->window, bounds, shadow_pad, &desc->surface->last_bounds,
        &desc->surface->bounds_valid, &window_changed);
    int32_t position_only = reach_host_bar_position_only(desc);
    int32_t render_needed = host->dirty.render || desc->surface->dirty_flags || layout_changed ||
                            geometry_changed || render_context_changed || presentation_changed ||
                            geometry.presentation_sync != REACH_FEATURE_PRESENTATION_SYNC_NONE ||
                            (window_changed && !position_only);
    if (result != REACH_OK)
    {
        if (desc->definition->capsule_ops->presentation_committed != nullptr)
        {
            reach_feature_tick_result tick = {};
            desc->definition->capsule_ops->presentation_committed(desc->capsule, result, &tick);
            reach_host_apply_feature_tick_result(host, desc, &tick);
        }
        return result;
    }
    if (!frame_active || !render_needed)
    {
        if (defer_clip_shrink)
        {
            reach_host_apply_or_fence_clip_shrink(desc->surface, window_clip, 0);
        }
        reach_host_cache_surface_frame(desc, &layout_context, &geometry);
        return result;
    }
    result = reach_host_execute_registered_surface(host, desc, &surface_ctx, &geometry);
    if (defer_clip_shrink && result == REACH_OK)
    {
        reach_host_apply_or_fence_clip_shrink(desc->surface, window_clip, 1);
    }
    if (result == REACH_OK &&
        geometry.presentation_sync == REACH_FEATURE_PRESENTATION_SYNC_AFTER_LAYOUT)
    {
        desc->pending_layout_sync = 1;
    }
    else if (geometry.presentation_sync != REACH_FEATURE_PRESENTATION_SYNC_NONE)
    {
        result = reach_host_sync_surface_presentation(host, desc, result);
    }
    if (result == REACH_OK)
        reach_host_cache_surface_frame(desc, &layout_context, &geometry);
    return result;
}
