#include "host_internal.h"

#include "reach/services/theme.h"
#include "reach/services/wallpaper.h"

#include <math.h>

reach_result reach_host_create_registered_surface_ports(reach_host *host,
                                                        const reach_host_dependencies *dependencies)
{
    if (host == nullptr || dependencies == nullptr || dependencies->create_surface_ports == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }

    for (size_t index = 0; index < host->surface_count; ++index)
    {
        auto &runtime = host->feature_runtimes[index];
        auto &window = runtime.surface->window;
        auto &renderer = runtime.surface->renderer;
        const auto &spec = runtime.definition->surface;
        reach_window_id owner = 0;
        if (spec.plane == REACH_SURFACE_PLANE_DESKTOP &&
            REACH_PORT_PRESENT(dependencies->desktop_host))
        {
            owner = dependencies->desktop_host.ops.primary_surface(dependencies->desktop_host.host);
        }
        const uint32_t window_flags =
            spec.window_flags |
            (spec.plane == REACH_SURFACE_PLANE_APPS ? (uint32_t)REACH_WINDOW_AMONG_APPS : 0u);
        const reach_result result = dependencies->create_surface_ports(
            dependencies->surface_factory_user, window_flags, owner, &window, &renderer);
        if (result != REACH_OK)
        {
            return result;
        }
        if (window.window == nullptr || renderer.backend == nullptr)
        {
            return REACH_INVALID_ARGUMENT;
        }
        if (REACH_PORT_PRESENT(window))
        {
            const int32_t enabled =
                (spec.behavior_flags & REACH_SURFACE_BEHAVIOR_INPUT_PASSTHROUGH) != 0;
            (void)window.ops.set_input_passthrough(window.window, enabled);
        }
    }
    return REACH_OK;
}

void reach_host_destroy_registered_surface_ports(reach_host *host)
{
    for (size_t index = host->surface_count; index > 0; --index)
    {
        auto *surface = host->feature_runtimes[index - 1].surface;
        if (REACH_PORT_PRESENT(surface->renderer))
        {
            surface->renderer.ops.destroy(surface->renderer.backend);
        }
        if (REACH_PORT_PRESENT(surface->window))
        {
            surface->window.ops.destroy(surface->window.window);
        }
        reach_surface_runtime_init(surface);
    }
}

int32_t reach_host_scalar_equal(float a, float b)
{
    return fabsf(a - b) < 0.001f;
}

const reach_shadow *reach_host_surface_shadow(const reach_host *host, reach_surface_id id)
{
    if (host == nullptr || id >= host->surface_count)
    {
        return nullptr;
    }

    const reach_feature_runtime *runtime = &host->feature_runtimes[id];
    const reach_theme *theme = reach_theme_service_theme(host->theme);
    switch (runtime->definition->surface.shadow)
    {
    case REACH_SURFACE_SHADOW_BAR:
        return &theme->shadow;
    case REACH_SURFACE_SHADOW_POPUP:
        return &theme->shadow;
    default:
        return nullptr;
    }
}

float reach_host_surface_dpi_scale(const reach_host *host, reach_surface_id id)
{
    if (host != nullptr && id < host->surface_count && host->feature_runtimes[id].dpi_scale > 0.0f)
    {
        return host->feature_runtimes[id].dpi_scale;
    }
    return reach_host_layout_dpi_scale(host);
}

reach_shadow_pad reach_host_surface_shadow_pad(const reach_host *host, reach_surface_id id)
{
    reach_shadow_pad pad = {};
    const reach_shadow *shadow = reach_host_surface_shadow(host, id);
    if (shadow == nullptr)
    {
        return pad;
    }
    return reach_theme_shadow_pad(shadow, reach_host_surface_dpi_scale(host, id));
}

static reach_rect_f32 reach_host_surface_window_bounds(reach_rect_f32 content, reach_shadow_pad pad)
{
    content.x -= pad.left;
    content.y -= pad.top;
    content.width += pad.left + pad.right;
    content.height += pad.top + pad.bottom;
    return content;
}

void reach_host_stamp_surface_content(const reach_host *host, reach_surface_id id,
                                      reach_render_command_buffer *commands)
{
    if (host == nullptr || commands == nullptr || id >= host->surface_count)
    {
        return;
    }

    const reach_surface_runtime *surface = host->feature_runtimes[id].surface;
    if (surface == nullptr || !surface->bounds_valid)
    {
        return;
    }

    reach_shadow_pad pad = reach_host_surface_shadow_pad(host, id);
    reach_rect_f32 content = {pad.left, pad.top, surface->last_bounds.width,
                              surface->last_bounds.height};
    reach_render_command_buffer_set_content_rect(commands, content);
}

reach_result reach_host_apply_window_state(reach_platform_window_port *window,
                                           reach_rect_f32 bounds, reach_shadow_pad pad,
                                           reach_rect_f32 *last_bounds, int32_t *bounds_valid,
                                           int32_t *out_changed)
{
    REACH_ASSERT(window != nullptr);
    REACH_ASSERT(last_bounds != nullptr);
    REACH_ASSERT(bounds_valid != nullptr);
    REACH_ASSERT(out_changed != nullptr);
    if (window == nullptr || last_bounds == nullptr || bounds_valid == nullptr ||
        out_changed == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }

    *out_changed = 0;
    if (REACH_PORT_PTR_PRESENT(window) &&
        (!*bounds_valid || !reach_rect_identical(*last_bounds, bounds)))
    {
        reach_result result =
            window->ops.set_bounds(window->window, reach_host_surface_window_bounds(bounds, pad));
        if (result != REACH_OK)
        {
            return result;
        }
        *last_bounds = bounds;
        *bounds_valid = 1;
        *out_changed = 1;
    }

    return REACH_OK;
}

reach_host_surface_presentation_frame reach_host_surface_presentation_frame_compute(
    reach_rect_f32 target_bounds, reach_rect_f32 envelope_bounds, reach_shadow_pad shadow_pad,
    reach_rect_f32 translation_bounds, float max_scale)
{
    reach_host_surface_presentation_frame frame = {};
    reach_rect_f32 envelope = envelope_bounds.width > 0.0f && envelope_bounds.height > 0.0f
                                  ? envelope_bounds
                                  : target_bounds;
    float maximum_scale = max_scale > 1.0f ? max_scale : 1.0f;
    float minimum_y = translation_bounds.y;
    float maximum_y = translation_bounds.y + translation_bounds.height;
    float raw_width = envelope.width * maximum_scale + translation_bounds.width;
    float raw_height = envelope.height * maximum_scale + maximum_y - minimum_y;
    float raw_left = envelope.x + envelope.width * 0.5f - envelope.width * maximum_scale * 0.5f +
                     translation_bounds.x;
    float raw_top =
        envelope.y + envelope.height * 0.5f - envelope.height * maximum_scale * 0.5f + minimum_y;
    float raw_right = raw_left + raw_width;
    float raw_bottom = raw_top + raw_height;
    float target_x = roundf(target_bounds.x);
    float target_y = roundf(target_bounds.y);
    float win_left = fminf(floorf(raw_left), target_x);
    float win_top = fminf(floorf(raw_top), target_y);
    float win_right = fmaxf(ceilf(raw_right), ceilf(target_x + target_bounds.width));
    float win_bottom = fmaxf(ceilf(raw_bottom), ceilf(target_y + target_bounds.height));
    frame.window_bounds = {win_left, win_top, win_right - win_left, win_bottom - win_top};
    frame.content_rect = {ceilf(shadow_pad.left) + target_x - win_left,
                          ceilf(shadow_pad.top) + target_y - win_top, target_bounds.width,
                          target_bounds.height};
    frame.render_transform = {1.0f, 1.0f, frame.content_rect.x, frame.content_rect.y};
    return frame;
}

void reach_host_surface_presentation_extent(const reach_render_group *group,
                                            reach_rect_f32 *translation_bounds, float *max_scale)
{
    if (group == nullptr || translation_bounds == nullptr || max_scale == nullptr)
        return;
    float maximum_scale = *max_scale > 1.0f ? *max_scale : 1.0f;
    float minimum = 0.0f, maximum = 0.0f;
    reach_motion scales[] = {group->scale, reach_render_group_y_scale(group)};
    for (const reach_motion &scale : scales)
        if (scale.generation != 0 && reach_motion_range(&scale, &minimum, &maximum) == REACH_OK)
            maximum_scale = fmaxf(maximum_scale, fmaxf(fabsf(minimum), maximum));
    auto cover = [&](const reach_motion &motion, float *origin, float *extent)
    {
        if (motion.generation == 0 || reach_motion_range(&motion, &minimum, &maximum) != REACH_OK)
            return;
        float low = *origin, high = *origin + *extent;
        if (minimum >= low && maximum <= high)
            return;
        low = fminf(low, minimum);
        high = fmaxf(high, maximum);
        *origin = low;
        *extent = high - low;
    };
    cover(group->x, &translation_bounds->x, &translation_bounds->width);
    cover(group->y, &translation_bounds->y, &translation_bounds->height);
    *max_scale = maximum_scale;
}

static reach_result
reach_host_register_edge_reveal_participant(reach_host *host,
                                            reach_host_edge_reveal_runtime *runtime)
{
    reach_layout_participant participant = 0;
    reach_result result =
        reach_layout_register(&host->layout_manager, REACH_SURFACE_PLANE_SHELL,
                              runtime->owner->definition->surface.edge_reveal.layer, &participant);
    if (result != REACH_OK)
    {
        return result;
    }
    runtime->participant = participant;
    host->layout_targets[participant].edge_reveal = &runtime->port;
    reach_layout_set_visible(&host->layout_manager, participant, 0);
    return REACH_OK;
}

reach_result reach_host_init_layout(reach_host *host)
{
    REACH_ASSERT(host != nullptr);
    if (host == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }

    host->layout_manager = {};
    host->applied_layout_plan = {};
    host->has_applied_layout_plan = 0;
    host->bars_forced_shown = 0;
    host->bars_held_open = 0;
    host->dirty.z_order = 0;
    for (size_t index = 0; index < REACH_LAYOUT_MAX_PARTICIPANTS; ++index)
    {
        host->layout_targets[index] = {};
    }

    for (size_t index = 0; index < host->surface_count; ++index)
    {
        reach_feature_runtime *desc = &host->feature_runtimes[index];
        reach_layout_participant participant = 0;
        reach_result result =
            reach_layout_register(&host->layout_manager, desc->definition->surface.plane,
                                  desc->definition->surface.layer, &participant);
        if (result != REACH_OK)
        {
            return result;
        }
        host->layout_targets[participant].runtime = desc;
        desc->layout_participant = participant;
        reach_layout_set_visible(&host->layout_manager, participant, 0);
    }

    for (size_t index = 0; index < host->surface_count; ++index)
    {
        reach_host_edge_reveal_runtime *runtime = &host->feature_runtimes[index].edge_reveal;
        if (runtime->port.hotspot != nullptr)
        {
            const reach_result result = reach_host_register_edge_reveal_participant(host, runtime);
            if (result != REACH_OK)
            {
                return result;
            }
        }
    }

    for (reach_layout_participant participant = 0;
         participant < (reach_layout_participant)host->layout_manager.participant_count;
         ++participant)
    {
        const reach_host_layout_target *target = &host->layout_targets[participant];
        if (target->runtime != nullptr && (target->runtime->definition->surface.behavior_flags &
                                           REACH_SURFACE_BEHAVIOR_GAME_MODE_VISIBLE) != 0)
        {
            continue;
        }
        reach_layout_register_visibility(&host->layout_manager, participant,
                                         REACH_LAYOUT_CONDITION_GAME_MODE, 0);
    }
    return REACH_OK;
}

void reach_host_surface_opening(reach_host *host, reach_surface_id opening, reach_surface_id origin)
{
    if (host == nullptr || opening >= host->surface_count)
    {
        return;
    }

    const reach_feature_runtime *self = &host->feature_runtimes[opening];
    const int32_t self_exclusive =
        (self->definition->surface.behavior_flags & REACH_SURFACE_BEHAVIOR_EXCLUSIVE) != 0;
    const int32_t self_dismissable =
        self->definition->surface.cls == REACH_SURFACE_CLASS_TRANSIENT ||
        self->definition->surface.cls == REACH_SURFACE_CLASS_POPUP;

    for (size_t index = 0; index < host->surface_count; ++index)
    {
        const reach_feature_runtime *desc = &host->feature_runtimes[index];
        if (desc->definition->id == opening || desc->definition->id == origin ||
            !reach_host_surface_closable(desc) || !reach_host_surface_is_open(desc))
        {
            continue;
        }

        const int32_t other_exclusive =
            (desc->definition->surface.behavior_flags & REACH_SURFACE_BEHAVIOR_EXCLUSIVE) != 0;
        const int32_t other_dismissable =
            desc->definition->surface.cls == REACH_SURFACE_CLASS_TRANSIENT ||
            desc->definition->surface.cls == REACH_SURFACE_CLASS_POPUP;

        if (other_exclusive || ((self_exclusive || self_dismissable) && other_dismissable))
        {
            const reach_surface_close_intent intent = self_exclusive || self_dismissable
                                                          ? REACH_SURFACE_CLOSE_SUPERSEDED
                                                          : REACH_SURFACE_CLOSE_DISMISS;
            reach_host_close_registered_surface(host, desc->definition->id, intent);
        }
    }

    if (self_exclusive)
    {
        reach_host_notify_popups_closed(host);
    }
}

void reach_host_apply_feature_tick_result(reach_host *host, reach_feature_runtime *runtime,
                                          const reach_feature_tick_result *result)
{
    if (host == nullptr || runtime == nullptr || result == nullptr)
    {
        return;
    }
    if (result->redraw)
    {
        for (size_t index = 0; index < host->surface_count; ++index)
        {
            reach_feature_runtime *sibling = &host->feature_runtimes[index];
            if (sibling->surface != nullptr && sibling->capsule == runtime->capsule)
            {
                sibling->surface->dirty_flags = 1;
            }
        }
    }
    if (result->relayout)
    {
        host->dirty.layout = 1;
    }
    if (result->request_update)
    {
        reach_host_request_update(host);
    }
    if (result->workspace_change_ready && host->pending_workspace_change.active &&
        host->pending_workspace_change.cover == runtime)
    {
        host->pending_workspace_change.ready = 1;
        reach_host_request_update(host);
    }
}

void reach_host_apply_surface_open_change(reach_host *host, reach_feature_runtime *runtime,
                                          int32_t open)
{
    if (host == nullptr || runtime == nullptr)
    {
        return;
    }
    int32_t next = open ? 1 : 0;
    if (next)
    {
        reach_host_capture_focus_restore(host, runtime->definition->id);
        reach_host_cancel_close_handoff(host, runtime);
        runtime->presentation_visible = 1;
    }
    reach_host_sync_pointer_move_subscriptions(host);
    reach_host_sync_popup_mouse_hook(host);
    if (!next)
    {
        reach_host_flush_focus_restore(host, runtime->definition->id);
        runtime->popup_owner = {};
        reach_host_request_bar_visibility_update(host);
    }
}

int32_t reach_host_surface_closable(const reach_feature_runtime *runtime)
{
    if (runtime == nullptr || runtime->definition == nullptr)
    {
        return 0;
    }
    const reach_feature_control_ops *control = runtime->definition->control_ops;
    return runtime->capsule != nullptr && control != nullptr && control->set_open != nullptr;
}

void reach_host_set_registered_surface_open(reach_host *host, reach_surface_id id, int32_t open)
{
    if (host == nullptr || id >= host->surface_count)
    {
        return;
    }
    reach_feature_runtime *runtime = &host->feature_runtimes[id];
    const reach_feature_control_ops *control = runtime->definition->control_ops;
    if (runtime->capsule == nullptr || control == nullptr || control->set_open == nullptr)
    {
        return;
    }
    int32_t next = open ? 1 : 0;
    if (next && !reach_host_surface_is_open(runtime))
    {
        if (runtime->definition->surface.refresh_world_on_open)
        {
            if (host->monitors.list != nullptr && REACH_PORT_PRESENT(host->monitors))
            {
                (void)host->monitors.ops.refresh(host->monitors.list);
            }
            reach_host_refresh_window_world(host);
            reach_host_notify_display_changed(host);
        }
        reach_host_surface_opening(host, id, runtime->links->opening_origin);
    }
    reach_feature_tick_result result = {};
    if (!control->set_open(runtime->capsule, next, &result))
    {
        return;
    }
    reach_host_apply_surface_open_change(host, runtime, next);
    reach_host_apply_feature_tick_result(host, runtime, &result);
}

static int32_t reach_host_owner_identity_equal(size_t left_index, uint64_t left_identity,
                                               size_t right_index, uint64_t right_identity)
{
    return left_identity != 0 || right_identity != 0 ? left_identity == right_identity
                                                     : left_index == right_index;
}

int32_t reach_host_layout_anchor_equal(const reach_feature_layout_anchor *left,
                                       const reach_feature_layout_anchor *right)
{
    return left != nullptr && right != nullptr && left->surface == right->surface &&
           left->slot == right->slot &&
           reach_host_owner_identity_equal(left->index, left->identity, right->index,
                                           right->identity);
}

int32_t reach_host_layout_anchor_matches_control(const reach_feature_layout_anchor *anchor,
                                                 const reach_feature_control *control)
{
    return anchor != nullptr && control != nullptr && control->valid &&
           anchor->slot == control->slot &&
           reach_host_owner_identity_equal(anchor->index, anchor->identity, control->index,
                                           control->identity);
}

reach_popup_activation_decision
reach_host_popup_activation_decide(int32_t open, const reach_feature_layout_anchor *current,
                                   const reach_feature_layout_anchor *requested,
                                   reach_popup_activation_mode mode)
{
    if (requested == nullptr || requested->surface == REACH_SURFACE_ID_INVALID)
    {
        return REACH_POPUP_ACTIVATION_NONE;
    }
    if (!open || !reach_host_layout_anchor_equal(current, requested))
    {
        return REACH_POPUP_ACTIVATION_PRESENT;
    }
    if (mode == REACH_POPUP_ACTIVATION_REPLACE)
    {
        return REACH_POPUP_ACTIVATION_PRESENT;
    }
    return mode == REACH_POPUP_ACTIVATION_TOGGLE ? REACH_POPUP_ACTIVATION_CLOSE
                                                 : REACH_POPUP_ACTIVATION_NONE;
}

reach_popup_activation_decision
reach_host_prepare_registered_popup(reach_host *host, reach_surface_id id,
                                    const reach_feature_layout_anchor *owner,
                                    reach_popup_activation_mode mode)
{
    if (host == nullptr || id >= host->surface_count || owner == nullptr ||
        owner->surface >= host->surface_count)
    {
        return REACH_POPUP_ACTIVATION_NONE;
    }
    reach_feature_runtime *runtime = &host->feature_runtimes[id];
    if (runtime->definition == nullptr ||
        runtime->definition->surface.cls != REACH_SURFACE_CLASS_POPUP)
    {
        return REACH_POPUP_ACTIVATION_NONE;
    }

    reach_feature_layout_anchor current = {};
    const int32_t open = reach_host_surface_is_open(runtime);
    const reach_feature_layout_anchor *current_owner =
        open && reach_host_resolve_popup_owner(runtime, &current) &&
                current.surface < host->surface_count
            ? &current
            : nullptr;
    reach_popup_activation_decision decision =
        reach_host_popup_activation_decide(open, current_owner, owner, mode);
    if (decision == REACH_POPUP_ACTIVATION_CLOSE)
    {
        reach_host_close_registered_surface(host, id, REACH_SURFACE_CLOSE_DISMISS);
    }
    else if (decision == REACH_POPUP_ACTIVATION_PRESENT && open && runtime->surface != nullptr &&
             REACH_PORT_PRESENT(runtime->surface->window) &&
             !runtime->definition->surface.retarget_in_place &&
             runtime->surface->window.ops.hide(runtime->surface->window.window) == REACH_OK)
    {
        runtime->surface->activated = 0;
        runtime->surface->native_visibility_invalidated = 1;
        runtime->surface->dirty_flags = 1;
        reach_host_request_update(host);
    }
    return decision;
}

void reach_host_toggle_registered_popup(reach_host *host, reach_surface_id id)
{
    if (host == nullptr || id >= host->surface_count)
    {
        return;
    }
    reach_feature_layout_anchor owner = {};
    if (!reach_host_resolve_popup_owner(&host->feature_runtimes[id], &owner) ||
        reach_host_prepare_registered_popup(host, id, &owner, REACH_POPUP_ACTIVATION_TOGGLE) !=
            REACH_POPUP_ACTIVATION_PRESENT)
    {
        return;
    }
    reach_host_set_registered_surface_open(host, id, 1);
}

void reach_host_present_registered_popup(reach_host *host, reach_surface_id id,
                                         reach_surface_id origin)
{
    if (host == nullptr || id >= host->surface_count)
    {
        return;
    }
    reach_feature_runtime *runtime = &host->feature_runtimes[id];
    reach_host_surface_opening(host, id, origin);
    reach_host_apply_surface_open_change(host, runtime, 1);
    if (runtime->surface != nullptr)
    {
        runtime->surface->dirty_flags = 1;
    }
    reach_host_sync_pointer_move_subscriptions(host);
    reach_host_sync_popup_mouse_hook(host);
    reach_host_request_bar_visibility_update(host);
}

void reach_host_notify_surface_route_change(reach_host *host, reach_surface_id id, int32_t was_open,
                                            int32_t relayout)
{
    reach_feature_runtime *runtime = reach_host_surface_runtime(host, id);
    if (runtime == nullptr)
    {
        return;
    }
    if (!was_open && reach_host_surface_is_open(runtime))
    {
        reach_host_apply_surface_open_change(host, runtime, 1);
    }
    reach_feature_tick_result result = {};
    result.redraw = 1;
    result.relayout = relayout ? 1 : 0;
    result.request_update = 1;
    reach_host_apply_feature_tick_result(host, runtime, &result);
}

void reach_host_close_surfaces_on_persistent_press(reach_host *host)
{
    if (host == nullptr)
    {
        return;
    }
    for (size_t index = 0; index < host->surface_count; ++index)
    {
        const reach_feature_runtime *runtime = &host->feature_runtimes[index];
        if (runtime->definition->surface.close_on_persistent_press &&
            reach_host_surface_is_open(runtime))
        {
            reach_host_close_registered_surface(host, runtime->definition->id,
                                                REACH_SURFACE_CLOSE_SUPERSEDED);
        }
    }
}

void reach_host_close_registered_surface(reach_host *host, reach_surface_id id,
                                         reach_surface_close_intent intent)
{
    if (host == nullptr || id >= host->surface_count)
    {
        return;
    }
    reach_feature_runtime *runtime = &host->feature_runtimes[id];
    if (!reach_host_surface_is_open(runtime))
    {
        return;
    }
    if (intent == REACH_SURFACE_CLOSE_DISMISS)
    {
        reach_host_arm_focus_restore(host, id);
    }
    else
    {
        reach_host_cancel_focus_restore(host, id);
    }

    reach_host_set_registered_surface_open(host, id, 0);
}

void reach_host_post_feature_work_ready(reach_host *host)
{
    reach_host_post_event_any_thread(host, REACH_UI_EVENT_FEATURE_WORK_READY);
}

void reach_host_post_event_any_thread(reach_host *host, reach_ui_event_type event)
{
    if (host == nullptr)
    {
        return;
    }
    for (size_t index = 0; index < host->surface_count; ++index)
    {
        const reach_surface_runtime *surface = host->feature_runtimes[index].surface;
        if (surface != nullptr && REACH_PORT_PRESENT(surface->window) &&
            surface->window.ops.post_event_any_thread(surface->window.window, event) == REACH_OK)
        {
            return;
        }
    }
    if (reach_ui_thread_is_current())
    {
        reach_host_request_update(host);
    }
}

void reach_host_invalidate_surface_content(reach_host *host, reach_surface_redraw_reason reason)
{
    for (size_t index = 0; index < host->surface_count; ++index)
    {
        auto &runtime = host->feature_runtimes[index];
        if ((runtime.definition->surface.redraw_on & reason) != 0)
        {
            runtime.surface->dirty_flags = 1;
        }
    }
}

void reach_host_toggle_registered_surface(reach_host *host, reach_surface_id id)
{
    if (host == nullptr || id >= host->surface_count)
    {
        return;
    }
    if (reach_host_surface_is_open(&host->feature_runtimes[id]))
    {
        reach_host_close_registered_surface(host, id, REACH_SURFACE_CLOSE_DISMISS);
    }
    else
    {
        reach_host_set_registered_surface_open(host, id, 1);
    }
}

void reach_host_notify_registered_features(reach_host *host,
                                           const reach_feature_notification *notification)
{
    if (host == nullptr || notification == nullptr)
    {
        return;
    }
    for (size_t index = 0; index < host->surface_count; ++index)
    {
        reach_feature_runtime *runtime = &host->feature_runtimes[index];
        const reach_feature_control_ops *control = runtime->definition->control_ops;
        if (runtime->capsule == nullptr || control == nullptr || control->notify == nullptr)
        {
            continue;
        }
        int32_t was_open = reach_host_surface_is_open(runtime);
        reach_feature_tick_result result = {};
        reach_feature_notification contextual = *notification;
        if (runtime->surface != nullptr)
        {
            contextual.text_measure.context = runtime->surface->renderer.backend;
            contextual.text_measure.measure = runtime->surface->renderer.ops.measure_text;
        }
        contextual.dpi_scale = reach_host_layout_dpi_scale(host);
        control->notify(runtime->capsule, &contextual, &result);
        int32_t open = reach_host_surface_is_open(runtime);
        if (open != was_open)
        {
            if (!open)
            {
                const int32_t active =
                    runtime->surface != nullptr && REACH_PORT_PRESENT(runtime->surface->window) &&
                    runtime->surface->window.ops.is_active(runtime->surface->window.window);
                if (active)
                {
                    reach_host_arm_focus_restore(host, runtime->definition->id);
                }
                else
                {
                    reach_host_cancel_focus_restore(host, runtime->definition->id);
                }
            }
            reach_host_apply_surface_open_change(host, runtime, open);
        }
        reach_host_apply_feature_tick_result(host, runtime, &result);
    }
}

void reach_host_close_activating_surfaces_on_focus_loss(reach_host *host)
{
    if (host == nullptr)
    {
        return;
    }

    for (size_t index = 0; index < host->surface_count; ++index)
    {
        const reach_feature_runtime *desc = &host->feature_runtimes[index];
        if ((desc->definition->surface.window_flags & REACH_WINDOW_ACTIVATE) == 0 ||
            !reach_host_surface_closable(desc) || !reach_host_surface_is_open(desc))
        {
            continue;
        }

        if (REACH_PORT_PRESENT(desc->surface->window) &&
            desc->surface->window.ops.is_active(desc->surface->window.window))
        {
            continue;
        }

        reach_host_close_registered_surface(host, desc->definition->id,
                                            REACH_SURFACE_CLOSE_SUPERSEDED);
    }
}

void reach_host_render_device_recovered(reach_host *host)
{
    if (host == nullptr)
    {
        return;
    }
    reach_wallpaper_recover_device(host->wallpaper);
    for (size_t index = 0; index < host->surface_count; ++index)
    {
        host->feature_runtimes[index].frame_context_valid = 0;
    }
    host->dirty.render = 1;
    reach_host_mark_all_surfaces_dirty(host);
    reach_host_request_update(host);
}

void reach_host_invalidate_display_geometry(reach_host *host)
{
    if (host == nullptr)
    {
        return;
    }

    host->dirty.monitors = 1;
    reach_monitor_refresh_retry_reset(&host->monitor_refresh_retry);
    reach_monitor_topology_cancel(&host->monitor_topology);
    host->dirty.layout = 1;
    host->dirty.z_order = 1;
    for (size_t index = 0; index < host->surface_count; ++index)
    {
        reach_feature_runtime *runtime = &host->feature_runtimes[index];
        runtime->resolved_bounds_valid = 0;
        if (runtime->surface != nullptr)
        {
            runtime->surface->bounds_valid = 0;
            runtime->surface->clip_bounds_valid = 0;
            runtime->surface->clip_shrink_pending = 0;
            runtime->surface->pending_clip_fence = 0;
            runtime->surface->native_visibility_invalidated = 1;
            runtime->surface->dirty_flags = 1;
        }
        runtime->edge_reveal.bounds_valid = 0;
    }
    reach_host_invalidate_bar_coverage(host);
    reach_host_request_update(host);
}

int32_t reach_host_any_surface_dirty(const reach_host *host)
{
    if (host == nullptr)
    {
        return 0;
    }
    for (size_t index = 0; index < host->surface_count; ++index)
    {
        const reach_feature_runtime *desc = &host->feature_runtimes[index];
        if (desc->surface != nullptr && desc->surface->dirty_flags)
        {
            return 1;
        }
    }
    return 0;
}
