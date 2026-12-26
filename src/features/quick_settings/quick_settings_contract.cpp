#include "reach/features/feature_contract.h"
#include "quick_settings_internal.h"

static int32_t reach_quick_settings_control_open(void *capsule, int32_t open,
                                                 reach_feature_tick_result *out)
{
    int32_t changed =
        reach_quick_settings_set_open(static_cast<reach_quick_settings *>(capsule), open);
    if (changed && out != nullptr)
    {
        out->redraw = 1;
        out->relayout = 1;
        out->request_update = 1;
    }
    return changed;
}

static void reach_quick_settings_notify(void *capsule,
                                        const reach_feature_notification *notification,
                                        reach_feature_tick_result *out)
{
    reach_quick_settings *quick_settings = static_cast<reach_quick_settings *>(capsule);
    if (quick_settings == nullptr || notification == nullptr || out == nullptr)
    {
        return;
    }
    if (notification->kind == REACH_FEATURE_NOTIFICATION_CONFIG_CHANGED &&
        notification->config != nullptr)
    {
        int32_t relayout = 0;
        if (reach_quick_settings_apply_config(quick_settings, notification->config->light_theme,
                                              notification->config->night_light,
                                              notification->config->night_light_kelvin, &relayout))
        {
            out->redraw = 1;
            if (relayout)
            {
                out->relayout = 1;
            }
        }
        return;
    }
    if (!reach_quick_settings_is_open(quick_settings))
    {
        return;
    }
    if (notification->kind == REACH_FEATURE_NOTIFICATION_MAIN_VOLUME)
    {
        reach_quick_settings_apply_main_volume(quick_settings, notification->volume.level,
                                               notification->volume.muted);
        out->redraw = 1;
        out->request_update = 1;
    }
    else if (notification->kind == REACH_FEATURE_NOTIFICATION_BRIGHTNESS)
    {
        const reach_quick_settings_model *model =
            &reach_quick_settings_state_ptr(quick_settings)->model;
        reach_quick_settings_system_apply_result applied = {};
        reach_quick_settings_apply_system_states(quick_settings, &model->network, &model->bluetooth,
                                                 &notification->brightness, 0, 0, &applied);
        out->redraw = 1;
        out->relayout = applied.relayout;
        out->request_update = 1;
    }
}

static size_t reach_quick_settings_resources_take_retired(void *capsule,
                                                          reach_feature_render_resource *out,
                                                          size_t cap)
{
    if (out == nullptr)
    {
        return 0;
    }
    uint64_t ids[REACH_AUDIO_VOLUME_MAX_SESSIONS + REACH_AUDIO_VOLUME_MAX_OUTPUT_DEVICES] = {};
    size_t count = reach_quick_settings_take_retired_render_icons(
        static_cast<reach_quick_settings *>(capsule), ids,
        cap < REACH_AUDIO_VOLUME_MAX_SESSIONS + REACH_AUDIO_VOLUME_MAX_OUTPUT_DEVICES
            ? cap
            : REACH_AUDIO_VOLUME_MAX_SESSIONS + REACH_AUDIO_VOLUME_MAX_OUTPUT_DEVICES);
    for (size_t index = 0; index < count; ++index)
    {
        out[index].render_icon_id = ids[index];
    }
    return count;
}

static size_t reach_quick_settings_resources_active_count(const void *capsule)
{
    const reach_quick_settings_state *state = reach_quick_settings_state_ptr(
        const_cast<reach_quick_settings *>(static_cast<const reach_quick_settings *>(capsule)));
    return state != nullptr ? state->model.sessions.count + state->model.output_devices.count : 0;
}

static int32_t reach_quick_settings_resources_active_at(const void *capsule, size_t index,
                                                        reach_feature_render_resource *out)
{
    const reach_quick_settings_state *state = reach_quick_settings_state_ptr(
        const_cast<reach_quick_settings *>(static_cast<const reach_quick_settings *>(capsule)));
    if (state == nullptr || out == nullptr)
    {
        return 0;
    }
    if (index < state->model.sessions.count)
    {
        out->render_icon_id = state->model.sessions.sessions[index].icon_id;
        return 1;
    }
    index -= state->model.sessions.count;
    if (index < state->model.output_devices.count)
    {
        out->render_icon_id = state->model.output_devices.devices[index].icon_id;
        return 1;
    }
    return 0;
}

static const reach_feature_render_resource_ops reach_quick_settings_resource_ops = []
{
    reach_feature_render_resource_ops value = {};
    value.take_retired = reach_quick_settings_resources_take_retired;
    value.active_count = reach_quick_settings_resources_active_count;
    value.active_at = reach_quick_settings_resources_active_at;
    return value;
}();

const reach_feature_control_ops *reach_quick_settings_control_ops(void)
{
    static const reach_feature_control_ops ops = []
    {
        reach_feature_control_ops value = {};
        value.set_open = reach_quick_settings_control_open;
        value.notify = reach_quick_settings_notify;
        value.render_resources = &reach_quick_settings_resource_ops;
        return value;
    }();
    return &ops;
}

static int32_t reach_quick_settings_surface_arrange(void *capsule,
                                                    const reach_feature_surface_context *ctx)
{
    if (!ctx->anchor_valid)
    {
        return 0;
    }
    reach_quick_settings *quick_settings = static_cast<reach_quick_settings *>(capsule);
    reach_rect_f32 before = reach_quick_settings_state_ptr(quick_settings)->bounds;
    reach_quick_settings_layout_context layout = {};
    layout.dpi_scale = ctx->dpi_scale;
    layout.anchor_button = ctx->anchor_button;
    layout.monitor = ctx->monitor_bounds;
    layout.bar_edge_y = ctx->anchor_bar_edge_y;
    layout.drop_direction = ctx->anchor_direction;
    reach_quick_settings_refresh_layout(quick_settings, &layout);
    return !reach_rect_equal(before, reach_quick_settings_state_ptr(quick_settings)->bounds);
}

static reach_result reach_quick_settings_surface_render(void *capsule,
                                                        const reach_feature_surface_context *ctx,
                                                        reach_render_command_buffer *out_commands)
{
    return reach_quick_settings_append_render_commands(static_cast<reach_quick_settings *>(capsule),
                                                       ctx->theme, ctx->dpi_scale,
                                                       &ctx->text_measure, out_commands);
}

const reach_feature_surface_ops *reach_quick_settings_surface_ops(void)
{
    static const reach_feature_surface_ops ops = []
    {
        reach_feature_surface_ops value = {};
        value.arrange = reach_quick_settings_surface_arrange;
        value.append_render_commands = reach_quick_settings_surface_render;
        return value;
    }();
    return &ops;
}

reach_surface_traits reach_quick_settings_surface_traits(void)
{
    reach_surface_traits traits = {};
    traits.cls = REACH_SURFACE_CLASS_POPUP;
    traits.shadow = REACH_SURFACE_SHADOW_POPUP;
    traits.pointer_flags =
        REACH_SURFACE_POINTER_CAPTURE_CONSUMES_RELEASE | REACH_SURFACE_POINTER_CAPTURE_OWNS_MOVE;
    traits.window_flags = REACH_WINDOW_TEXT_INPUT;
    return traits;
}
