#include "reach/features/feature_contract.h"
#include "clipboard_internal.h"

static int32_t reach_clipboard_control_open(void *capsule, int32_t open,
                                            reach_feature_tick_result *out)
{
    int32_t changed =
        reach_clipboard_set_open(static_cast<reach_clipboard_feature *>(capsule), open);
    if (changed && out != nullptr)
    {
        out->redraw = 1;
        out->relayout = 1;
        out->request_update = 1;
    }
    return changed;
}

static size_t reach_clipboard_resources_take_retired(void *capsule,
                                                     reach_feature_render_resource *out, size_t cap)
{
    if (out == nullptr)
    {
        return 0;
    }
    reach_clipboard_retired_resource resources[REACH_CLIPBOARD_MAX_ITEMS * 2] = {};
    size_t count = reach_clipboard_feature_take_retired_resources(
        static_cast<reach_clipboard_feature *>(capsule), resources,
        cap < REACH_CLIPBOARD_MAX_ITEMS * 2 ? cap : REACH_CLIPBOARD_MAX_ITEMS * 2);
    for (size_t index = 0; index < count; ++index)
    {
        out[index] = {resources[index].thumbnail_id, resources[index].item_id, 1};
    }
    return count;
}

static size_t reach_clipboard_resources_active_count(const void *capsule)
{
    return reach_clipboard_item_count(const_cast<reach_clipboard_feature *>(
        static_cast<const reach_clipboard_feature *>(capsule)));
}

static int32_t reach_clipboard_resources_active_at(const void *capsule, size_t index,
                                                   reach_feature_render_resource *out)
{
    const reach_clipboard_item *item =
        reach_clipboard_item_at(const_cast<reach_clipboard_feature *>(
                                    static_cast<const reach_clipboard_feature *>(capsule)),
                                index);
    if (item == nullptr || out == nullptr)
    {
        return 0;
    }
    *out = {item->thumbnail_id, item->id, 1};
    return 1;
}

static void reach_clipboard_resources_release_source(void *capsule,
                                                     const reach_feature_render_resource *resource)
{
    if (resource != nullptr && resource->release_source)
    {
        reach_clipboard_retired_resource retired = {resource->source_id, resource->render_icon_id};
        reach_clipboard_feature_release_resource(static_cast<reach_clipboard_feature *>(capsule),
                                                 &retired);
    }
}

static void reach_clipboard_resources_clear_active(void *capsule)
{
    reach_clipboard_reset_items(static_cast<reach_clipboard_feature *>(capsule));
}

static const reach_feature_render_resource_ops reach_clipboard_resource_ops = []
{
    reach_feature_render_resource_ops value = {};
    value.take_retired = reach_clipboard_resources_take_retired;
    value.active_count = reach_clipboard_resources_active_count;
    value.active_at = reach_clipboard_resources_active_at;
    value.release_source = reach_clipboard_resources_release_source;
    value.clear_active = reach_clipboard_resources_clear_active;
    return value;
}();

const reach_feature_control_ops *reach_clipboard_control_ops(void)
{
    static const reach_feature_control_ops ops = []
    {
        reach_feature_control_ops value = {};
        value.set_open = reach_clipboard_control_open;
        value.render_resources = &reach_clipboard_resource_ops;
        return value;
    }();
    return &ops;
}

static int32_t reach_clipboard_surface_arrange(void *capsule,
                                               const reach_feature_surface_context *ctx)
{
    return reach_clipboard_feature_relayout(static_cast<reach_clipboard_feature *>(capsule),
                                            ctx->monitor_bounds, ctx->anchor_bounds,
                                            ctx->dpi_scale);
}

static reach_result reach_clipboard_surface_render(void *capsule,
                                                   const reach_feature_surface_context *ctx,
                                                   reach_render_command_buffer *out_commands)
{
    return reach_clipboard_append_render_commands(static_cast<reach_clipboard_feature *>(capsule),
                                                  ctx->theme, ctx->dpi_scale, out_commands);
}

const reach_feature_surface_ops *reach_clipboard_surface_ops(void)
{
    static const reach_feature_surface_ops ops = []
    {
        reach_feature_surface_ops value = {};
        value.arrange = reach_clipboard_surface_arrange;
        value.append_render_commands = reach_clipboard_surface_render;
        return value;
    }();
    return &ops;
}

reach_surface_traits reach_clipboard_surface_traits(void)
{
    reach_surface_traits traits = {};
    traits.cls = REACH_SURFACE_CLASS_TRANSIENT;
    traits.shadow = REACH_SURFACE_SHADOW_POPUP;
    traits.pointer_flags =
        REACH_SURFACE_POINTER_SOURCE_GATED | REACH_SURFACE_POINTER_CANCEL_BEFORE_DOWN;
    traits.behavior_flags = REACH_SURFACE_BEHAVIOR_DISMISS_ON_ESCAPE;
    return traits;
}
