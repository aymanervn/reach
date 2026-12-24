#include "reach/features/feature_contract.h"
#include "screenshot_internal.h"

static int32_t reach_screenshot_control_open(void *capsule, int32_t open,
                                             reach_feature_tick_result *out)
{
    int32_t changed = reach_screenshot_set_open(static_cast<reach_screenshot *>(capsule), open);
    if (changed && out != nullptr)
    {
        out->redraw = 1;
        out->relayout = 1;
        out->request_update = 1;
    }
    return changed;
}

static void reach_screenshot_notify(void *capsule, const reach_feature_notification *notification,
                                    reach_feature_tick_result *out)
{
    (void)out;
    if (notification != nullptr && notification->kind == REACH_FEATURE_NOTIFICATION_DISPLAY_CHANGED)
    {
        reach_screenshot_set_display(static_cast<reach_screenshot *>(capsule),
                                     &notification->display);
    }
}

static size_t reach_screenshot_resources_take_retired(void *capsule,
                                                      reach_feature_render_resource *out,
                                                      size_t cap)
{
    if (out == nullptr)
    {
        return 0;
    }
    uint64_t ids[REACH_DISPLAY_MAX_MONITORS * 2] = {};
    size_t count = reach_screenshot_take_retired_images(
        static_cast<reach_screenshot *>(capsule), ids,
        cap < REACH_DISPLAY_MAX_MONITORS * 2 ? cap : REACH_DISPLAY_MAX_MONITORS * 2);
    for (size_t index = 0; index < count; ++index)
    {
        out[index] = {ids[index], ids[index], 1};
    }
    return count;
}

static size_t reach_screenshot_resources_active_count(const void *capsule)
{
    return reach_screenshot_image_count(static_cast<const reach_screenshot *>(capsule));
}

static int32_t reach_screenshot_resources_active_at(const void *capsule, size_t index,
                                                    reach_feature_render_resource *out)
{
    uint64_t image_id =
        reach_screenshot_image_at(static_cast<const reach_screenshot *>(capsule), index);
    if (out == nullptr || image_id == 0)
    {
        return 0;
    }
    *out = {image_id, image_id, 1};
    return 1;
}

static void reach_screenshot_resources_release_source(void *capsule,
                                                      const reach_feature_render_resource *resource)
{
    if (resource != nullptr && resource->release_source)
    {
        reach_screenshot_release_image(static_cast<reach_screenshot *>(capsule),
                                       resource->source_id);
    }
}

static void reach_screenshot_resources_clear_active(void *capsule)
{
    reach_screenshot_forget_images(static_cast<reach_screenshot *>(capsule));
}

static const reach_feature_render_resource_ops reach_screenshot_resource_ops = []
{
    reach_feature_render_resource_ops value = {};
    value.take_retired = reach_screenshot_resources_take_retired;
    value.active_count = reach_screenshot_resources_active_count;
    value.active_at = reach_screenshot_resources_active_at;
    value.release_source = reach_screenshot_resources_release_source;
    value.clear_active = reach_screenshot_resources_clear_active;
    return value;
}();

const reach_feature_control_ops *reach_screenshot_control_ops(void)
{
    static const reach_feature_control_ops ops = []
    {
        reach_feature_control_ops value = {};
        value.set_open = reach_screenshot_control_open;
        value.notify = reach_screenshot_notify;
        value.render_resources = &reach_screenshot_resource_ops;
        return value;
    }();
    return &ops;
}

static int32_t reach_screenshot_surface_arrange(void *capsule,
                                                const reach_feature_surface_context *ctx)
{
    return reach_screenshot_arrange(static_cast<reach_screenshot *>(capsule), ctx->monitor_bounds);
}

static reach_result reach_screenshot_surface_render(void *capsule,
                                                    const reach_feature_surface_context *ctx,
                                                    reach_render_command_buffer *out_commands)
{
    return reach_screenshot_append_render_commands(static_cast<const reach_screenshot *>(capsule),
                                                   ctx->theme, ctx->dpi_scale, out_commands);
}

const reach_feature_surface_ops *reach_screenshot_surface_ops(void)
{
    static const reach_feature_surface_ops ops = []
    {
        reach_feature_surface_ops value = {};
        value.arrange = reach_screenshot_surface_arrange;
        value.append_render_commands = reach_screenshot_surface_render;
        return value;
    }();
    return &ops;
}

reach_surface_traits reach_screenshot_surface_traits(void)
{
    reach_surface_traits traits = {};
    traits.cls = REACH_SURFACE_CLASS_OVERLAY;
    traits.pointer_flags = REACH_SURFACE_POINTER_CAPTURE_CONSUMES_RELEASE;
    traits.behavior_flags = REACH_SURFACE_BEHAVIOR_EXCLUSIVE;
    traits.window_flags = REACH_WINDOW_ACTIVATE | REACH_WINDOW_CROSSHAIR_CURSOR;
    traits.restores_focus_on_close = 1;
    traits.refresh_world_on_open = 1;
    return traits;
}
