#include "reach/features/common/loader_render.h"

#include <cmath>

static reach_rect_f32 reach_loader_intersection(reach_rect_f32 a, reach_rect_f32 b)
{
    float right = fminf(a.x + a.width, b.x + b.width);
    float bottom = fminf(a.y + a.height, b.y + b.height);
    a.x = fmaxf(a.x, b.x);
    a.y = fmaxf(a.y, b.y);
    a.width = fmaxf(0, right - a.x);
    a.height = fmaxf(0, bottom - a.y);
    return a;
}

static reach_result reach_loader_push_sampled(const reach_loader_model *model,
                                              reach_rect_f32 container, reach_color color,
                                              reach_render_command_buffer *out)
{
    reach_rect_f32 bar = reach_loader_bar_rect(model, container);
    reach_render_command shape = {};
    shape.type = REACH_RENDER_COMMAND_CLIPPED_ROUNDED_RECT;
    shape.rect = bar;
    shape.clip_rect = container;
    shape.radius = fminf(container.height, bar.width) * 0.5f;
    shape.clip_radius = container.height * 0.5f;
    shape.color = color;
    out->requires_content_sampling = 1;
    return reach_render_command_buffer_push(out, &shape);
}

reach_result reach_loader_build_render_commands(const reach_loader_model *model,
                                                reach_rect_f32 container, reach_rect_f32 origin,
                                                reach_color bar_color, int32_t retained_supported,
                                                uint64_t id, reach_render_command_buffer *out)
{
    if (model == nullptr || out == nullptr || id == 0 || id > UINT64_C(0x7ffffffffffffff5))
        return REACH_INVALID_ARGUMENT;
    if (container.width <= 0 || container.height <= 0)
        return REACH_OK;
    container.x -= origin.x;
    container.y -= origin.y;
    int32_t clipped = out->has_scissor;
    reach_rect_f32 scissor = out->scissor_rect;
    if (clipped)
    {
        reach_rect_f32 visible = reach_loader_intersection(container, scissor);
        if (visible.width <= 0 || visible.height <= 0)
            return REACH_OK;
    }
    if (!retained_supported)
        return reach_loader_push_sampled(model, container, bar_color, out);
    float radius = container.height * 0.5f;
    float cap = ceilf(radius);
    float min_bar_width = 0.0f, max_bar_width = 0.0f;
    reach_motion bar_width = reach_motion_affine(&model->width, container.width, 0.0f);
    if (container.width * REACH_LOADER_MINIMUM_WIDTH_RATIO < container.height ||
        reach_motion_range(&bar_width, &min_bar_width, &max_bar_width) != REACH_OK ||
        min_bar_width <= 2.0f * cap)
        return reach_loader_push_sampled(model, container, bar_color, out);
    float src_w = 2.0f * cap + 2.0f;
    float src_h = fmaxf(1.0f, ceilf(container.height));
    uint64_t parent = reach_render_command_buffer_current_group(out);
    reach_render_group viewport = {};
    viewport.id = id;
    viewport.parent_id = parent;
    viewport.bounds = {floorf(container.x), floorf(container.y), ceilf(container.width), src_h};
    viewport.has_clip = clipped;
    viewport.clip = scissor;
    reach_result result = reach_render_command_buffer_push_group(out, &viewport, &parent);
    if (result == REACH_OK)
    {
        reach_render_command_buffer_end_group(out);
    }
    viewport.id = id + 1;
    viewport.parent_id = id;
    viewport.has_clip = 1;
    viewport.clip = container;
    viewport.clip_radius = radius;
    viewport.x = reach_motion_affine(&model->x, container.width, 0);
    if (result == REACH_OK)
    {
        result = reach_render_command_buffer_push_group(out, &viewport, nullptr);
        if (result == REACH_OK)
        {
            reach_render_command_buffer_end_group(out);
        }
    }
    if (result == REACH_OK)
    {
        reach_render_command_buffer_clear_scissor(out);
        reach_render_group bar_group = {};
        bar_group.id = id + 2;
        bar_group.parent_id = id + 1;
        bar_group.bounds = {container.x, container.y, src_w, src_h};
        bar_group.has_nine_grid = 1;
        bar_group.nine_grid_left = cap;
        bar_group.nine_grid_right = cap;
        bar_group.nine_grid_top = 0.0f;
        bar_group.nine_grid_bottom = 0.0f;
        bar_group.nine_grid_hollow = 0;
        bar_group.nine_grid_width = bar_width;
        reach_motion_set(&bar_group.nine_grid_height, src_h);
        result = reach_render_command_buffer_push_group(out, &bar_group, nullptr);
        reach_render_command shape = {};
        shape.type = REACH_RENDER_COMMAND_RECT;
        shape.rect = {container.x, container.y, src_w, container.height};
        shape.radius = radius;
        shape.color = bar_color;
        if (result == REACH_OK)
            result = reach_render_command_buffer_push(out, &shape);
        reach_render_command_buffer_end_group(out);
    }
    reach_render_command_buffer_pop_group(out, parent);
    if (clipped)
        reach_render_command_buffer_set_scissor(out, scissor);
    return result;
}
