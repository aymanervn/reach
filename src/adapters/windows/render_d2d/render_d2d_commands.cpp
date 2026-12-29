#include "render_d2d_internal.h"
#include "reach/support/workload.h"

#include <math.h>

static reach_result reach_d2d_execute_command(reach_render_backend *backend,
                                              ID2D1RenderTarget *target,
                                              const reach_render_command *command,
                                              float caret_opacity = 1)
{
    if (command->type == REACH_RENDER_COMMAND_BLURRED_IMAGE)
    {
        if (command->icon_id == 0)
        {
            return REACH_OK;
        }

        (void)reach_d2d_draw_blurred_image(backend, command);
        return REACH_OK;
    }

    if (command->type == REACH_RENDER_COMMAND_ICON)
    {
        if (command->icon_id == 0)
        {
            return REACH_OK;
        }

        (void)reach_d2d_draw_icon(backend, command);
        return REACH_OK;
    }

    if (command->type == REACH_RENDER_COMMAND_VECTOR_ICON && command->icon_id != 0)
    {
        return reach_d2d_draw_vector_icon(backend, command);
    }

    if (command->type == REACH_RENDER_COMMAND_SHADOW)
    {
        return reach_d2d_draw_shadow(backend, command);
    }

    if (command->type == REACH_RENDER_COMMAND_NOTCHED_ROUNDED_RECT)
    {
        return reach_d2d_fill_notched_rounded_rect(target, command,
                                                   backend->drawing_wuc_glass_paint);
    }

    if (command->type == REACH_RENDER_COMMAND_TRIANGLE)
    {
        return reach_d2d_draw_triangle(target, command);
    }

    if (command->type == REACH_RENDER_COMMAND_ICON_TINT)
    {
        if (command->icon_id == 0)
        {
            return REACH_OK;
        }

        (void)reach_d2d_draw_icon_tint(backend, command);
        return REACH_OK;
    }

    if (command->type == REACH_RENDER_COMMAND_LINE)
        return reach_d2d_draw_line(target, command);

    if (command->type == REACH_RENDER_COMMAND_RECT)
    {
        return reach_d2d_fill_rect_or_rounded_rect(target, command,
                                                   backend->drawing_wuc_glass_paint);
    }

    if (command->type == REACH_RENDER_COMMAND_ARC_STROKE)
    {
        return reach_d2d_draw_arc_stroke(target, command);
    }

    if (command->type == REACH_RENDER_COMMAND_CLIPPED_ROUNDED_RECT)
    {
        return reach_d2d_draw_clipped_rounded_rect(target, command);
    }

    if (command->type == REACH_RENDER_COMMAND_TEXT)
    {
        return reach_d2d_draw_text(backend, command);
    }

    if (command->type == REACH_RENDER_COMMAND_TEXTBOX)
    {
        return reach_d2d_draw_textbox(backend, command, caret_opacity);
    }

    if (command->type == REACH_RENDER_COMMAND_WINDOW_THUMBNAIL)
    {
        reach_render_command bg = *command;
        bg.type = REACH_RENDER_COMMAND_RECT;
        reach_result result = reach_d2d_fill_rect_or_rounded_rect(target, &bg);
        if (result == REACH_OK && command->icon_id != 0 && command->rect.width > 0.0f &&
            command->rect.height > 0.0f)
        {
            float size = fminf(fminf(command->rect.width, command->rect.height) * 0.45f, 48.0f);
            if (size > 0.0f)
            {
                reach_render_command icon = {};
                icon.type = REACH_RENDER_COMMAND_ICON;
                icon.icon_id = command->icon_id;
                icon.rect = {command->rect.x + (command->rect.width - size) * 0.5f,
                             command->rect.y + (command->rect.height - size) * 0.5f, size, size};
                icon.color = {1.0f, 1.0f, 1.0f, 1.0f};
                (void)reach_d2d_draw_icon(backend, &icon);
            }
        }
        return result;
    }

    return REACH_OK;
}

static int32_t reach_d2d_scissor_visible(const reach_render_command *command)
{
    return command->scissor_rect.width > 0.0f && command->scissor_rect.height > 0.0f;
}

reach_result reach_d2d_execute_commands(reach_render_backend *backend,
                                        const reach_render_command *commands, size_t count,
                                        float caret_opacity)
{
    ID2D1RenderTarget *target = reach_d2d_target(backend);
    for (size_t index = 0; index < count; ++index)
    {
        const reach_render_command *command = &commands[index];
        if (command->has_scissor && !reach_d2d_scissor_visible(command))
        {
            continue;
        }
        if (command->has_scissor)
        {
            target->PushAxisAlignedClip(
                D2D1::RectF(command->scissor_rect.x, command->scissor_rect.y,
                            command->scissor_rect.x + command->scissor_rect.width,
                            command->scissor_rect.y + command->scissor_rect.height),
                D2D1_ANTIALIAS_MODE_ALIASED);
        }
        reach_result result = reach_d2d_execute_command(backend, target, command, caret_opacity);
        if (command->has_scissor)
        {
            target->PopAxisAlignedClip();
        }
        if (result != REACH_OK)
        {
            return result;
        }
    }
    return REACH_OK;
}

static reach_result reach_d2d_execute_nine_grid_group(
    reach_render_backend *backend, ID2D1RenderTarget *target, const reach_render_group &group,
    const reach_render_command *commands, size_t count, float opacity, double now_seconds)
{
    UINT src_w = (UINT)ceilf(group.bounds.width);
    UINT src_h = (UINT)ceilf(group.bounds.height);
    if (src_w == 0 || src_h == 0 || opacity <= 0.0f)
        return REACH_OK;
    float dst_w = reach_motion_value_at(&group.nine_grid_width, now_seconds);
    float dst_h = reach_motion_value_at(&group.nine_grid_height, now_seconds);
    if (dst_w <= 0.0f || dst_h <= 0.0f)
        return REACH_OK;

    ComPtr<ID2D1BitmapRenderTarget> offscreen;
    HRESULT hr = target->CreateCompatibleRenderTarget(D2D1::SizeF((float)src_w, (float)src_h),
                                                      D2D1::SizeU(src_w, src_h), &offscreen);
    if (FAILED(hr))
        return REACH_ERROR;
    offscreen->BeginDraw();
    offscreen->Clear(D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.0f));
    offscreen->SetTransform(D2D1::Matrix3x2F::Translation(-group.bounds.x, -group.bounds.y));
    ID2D1RenderTarget *previous_target = backend->command_target;
    backend->command_target = offscreen.Get();
    reach_result outcome = REACH_OK;
    for (size_t index = 0; index < count && outcome == REACH_OK; ++index)
        outcome = reach_d2d_execute_command(backend, offscreen.Get(), &commands[index], 1.0f);
    backend->command_target = previous_target;
    HRESULT end_hr = offscreen->EndDraw();
    if (outcome != REACH_OK || FAILED(end_hr))
        return outcome != REACH_OK ? outcome : REACH_ERROR;

    ComPtr<ID2D1Bitmap> bitmap;
    if (FAILED(offscreen->GetBitmap(&bitmap)))
        return REACH_ERROR;

    float sx[4] = {0.0f, group.nine_grid_left, (float)src_w - group.nine_grid_right, (float)src_w};
    float sy[4] = {0.0f, group.nine_grid_top, (float)src_h - group.nine_grid_bottom, (float)src_h};
    float dx[4] = {group.bounds.x, group.bounds.x + group.nine_grid_left,
                   group.bounds.x + dst_w - group.nine_grid_right, group.bounds.x + dst_w};
    float dy[4] = {group.bounds.y, group.bounds.y + group.nine_grid_top,
                   group.bounds.y + dst_h - group.nine_grid_bottom, group.bounds.y + dst_h};
    if (dx[2] < dx[1])
        dx[1] = dx[2] = group.bounds.x + dst_w * 0.5f;
    if (dy[2] < dy[1])
        dy[1] = dy[2] = group.bounds.y + dst_h * 0.5f;

    for (int row = 0; row < 3; ++row)
    {
        for (int col = 0; col < 3; ++col)
        {
            if (group.nine_grid_hollow && row == 1 && col == 1)
                continue;
            if (sx[col + 1] <= sx[col] || sy[row + 1] <= sy[row] || dx[col + 1] <= dx[col] ||
                dy[row + 1] <= dy[row])
                continue;
            D2D1_RECT_F s = D2D1::RectF(sx[col], sy[row], sx[col + 1], sy[row + 1]);
            D2D1_RECT_F d = D2D1::RectF(dx[col], dy[row], dx[col + 1], dy[row + 1]);
            target->DrawBitmap(bitmap.Get(), &d, opacity, D2D1_BITMAP_INTERPOLATION_MODE_LINEAR,
                               &s);
        }
    }
    return REACH_OK;
}

static reach_result reach_d2d_execute_tinted_group(reach_render_backend *backend,
                                                   ID2D1RenderTarget *target,
                                                   const reach_render_group &group,
                                                   const reach_render_command *commands,
                                                   size_t count, float opacity, double now_seconds,
                                                   float caret_opacity)
{
    if (!isfinite(group.bounds.width) || !isfinite(group.bounds.height) ||
        group.bounds.width <= 0.0f || group.bounds.height <= 0.0f ||
        group.bounds.width > 16384.0f || group.bounds.height > 16384.0f)
        return REACH_INVALID_ARGUMENT;
    UINT width = (UINT)ceilf(group.bounds.width);
    UINT height = (UINT)ceilf(group.bounds.height);
    if ((uint64_t)width * height * 4 > UINT64_C(128) * 1024 * 1024)
        return REACH_ERROR;
    reach_color tint = reach_render_group_tint_at(&group, now_seconds);
    tint.a *= opacity;
    if (count == 1 &&
        (commands[0].type == REACH_RENDER_COMMAND_TEXT ||
         (commands[0].type == REACH_RENDER_COMMAND_RECT && commands[0].stroke_width <= 0 &&
          commands[0].fill_gradient == REACH_RENDER_FILL_SOLID)) &&
        commands[0].rect.x >= group.bounds.x && commands[0].rect.y >= group.bounds.y &&
        commands[0].rect.x + commands[0].rect.width <= group.bounds.x + group.bounds.width &&
        commands[0].rect.y + commands[0].rect.height <= group.bounds.y + group.bounds.height)
    {
        reach_render_command command = commands[0];
        tint.a *= command.color.a;
        command.color = tint;
        return reach_d2d_execute_commands(backend, &command, 1);
    }
    ComPtr<ID2D1BitmapRenderTarget> coverage;
    D2D1_SIZE_F size = D2D1::SizeF((float)width, (float)height);
    D2D1_SIZE_U pixels = D2D1::SizeU(width, height);
    D2D1_PIXEL_FORMAT format =
        D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED);
    HRESULT hr = target->CreateCompatibleRenderTarget(
        &size, &pixels, &format, D2D1_COMPATIBLE_RENDER_TARGET_OPTIONS_NONE, &coverage);
    if (FAILED(hr))
        return reach_d2d_device_check(backend->device, hr, L"CreateCompatibleRenderTarget");
    coverage->BeginDraw();
    coverage->Clear(D2D1::ColorF(0, 0, 0, 0));
    coverage->SetTransform(D2D1::Matrix3x2F::Translation(-group.bounds.x, -group.bounds.y));
    ID2D1RenderTarget *previous = backend->command_target;
    backend->command_target = coverage.Get();
    reach_result result = reach_d2d_execute_commands(backend, commands, count, caret_opacity);
    backend->command_target = previous;
    hr = coverage->EndDraw();
    if (result != REACH_OK)
        return result;
    if (FAILED(hr))
        return reach_d2d_device_check(backend->device, hr, L"EndDraw");
    ComPtr<ID2D1Bitmap> bitmap;
    ComPtr<ID2D1SolidColorBrush> brush;
    hr = coverage->GetBitmap(&bitmap);
    if (SUCCEEDED(hr))
        hr = target->CreateSolidColorBrush(reach_d2d_color(tint), &brush);
    if (FAILED(hr))
        return reach_d2d_device_check(backend->device, hr, L"CreateSolidColorBrush");
    D2D1_ANTIALIAS_MODE antialias = target->GetAntialiasMode();
    target->SetAntialiasMode(D2D1_ANTIALIAS_MODE_ALIASED);
    D2D1_RECT_F destination =
        D2D1::RectF(group.bounds.x, group.bounds.y, group.bounds.x + (float)width,
                    group.bounds.y + (float)height);
    target->FillOpacityMask(bitmap.Get(), brush.Get(), D2D1_OPACITY_MASK_CONTENT_GRAPHICS,
                            &destination);
    target->SetAntialiasMode(antialias);
    return REACH_OK;
}

reach_result reach_d2d_push_group_masks(reach_render_backend *backend, ID2D1RenderTarget *target,
                                        const reach_render_command_buffer *commands, uint64_t id,
                                        double now_seconds, uint32_t *out_depth)
{
    *out_depth = 0;
    const reach_render_group *group = reach_render_command_buffer_group(commands, id);
    while (group != nullptr)
    {
        if (reach_render_group_has_rounded_clip(group))
        {
            reach_rect_f32 clip = reach_render_group_clip_at(group, now_seconds);
            reach_point_f32 radii = reach_render_group_clip_radii_at(group, now_seconds);
            ComPtr<ID2D1RoundedRectangleGeometry> geometry;
            ComPtr<ID2D1Layer> layer;
            HRESULT hr = backend->device->factory->CreateRoundedRectangleGeometry(
                D2D1::RoundedRect(
                    D2D1::RectF(clip.x, clip.y, clip.x + clip.width, clip.y + clip.height), radii.x,
                    radii.y),
                &geometry);
            if (SUCCEEDED(hr))
                hr = target->CreateLayer(&layer);
            if (FAILED(hr))
                return reach_d2d_device_check(backend->device, hr, L"CreateLayer");
            reach_transform_f32 parent = reach_render_command_buffer_group_transform_at(
                commands, group->parent_id, now_seconds);
            auto transform = D2D1::Matrix3x2F::Scale(parent.scale_x, parent.scale_y) *
                             D2D1::Matrix3x2F::Translation(parent.offset_x, parent.offset_y);
            target->PushLayer(D2D1::LayerParameters(D2D1::InfiniteRect(), geometry.Get(),
                                                    D2D1_ANTIALIAS_MODE_PER_PRIMITIVE, transform),
                              layer.Get());
            ++*out_depth;
        }
        group = reach_render_command_buffer_group(commands, group->parent_id);
    }
    return REACH_OK;
}

static reach_result reach_d2d_execute_impl(reach_render_backend *backend,
                                           const reach_render_command_buffer *commands)
{
    REACH_ASSERT(backend != nullptr);
    REACH_ASSERT(commands != nullptr);

    reach_result sync_result = reach_d2d_backend_sync_device(backend);
    if (sync_result != REACH_OK)
    {
        return sync_result;
    }

    ID2D1RenderTarget *target = reach_d2d_target(backend);
    if (backend == nullptr || target == nullptr || commands == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }

    if (reach_d2d_retained_supported(backend))
    {
        reach_workload_add(REACH_WORKLOAD_RENDER_EXECUTIONS, 1);
        reach_workload_add(backend->compositor != nullptr ? REACH_WORKLOAD_WUC_EXECUTIONS
                                                          : REACH_WORKLOAD_DCOMP_EXECUTIONS,
                           1);
        return reach_d2d_sync_retained(backend, commands);
    }

    if (reach_render_command_buffer_validate_groups(commands) != REACH_OK)
        return REACH_INVALID_ARGUMENT;

    reach_workload_add(REACH_WORKLOAD_RENDER_EXECUTIONS, 1);
    reach_workload_add(REACH_WORKLOAD_FALLBACK_EXECUTIONS, 1);
    return reach_d2d_execute_fallback(backend, commands, reach_motion_now_seconds());
}

reach_result reach_d2d_execute(reach_render_backend *backend,
                               const reach_render_command_buffer *commands)
{
    REACH_ASSERT(backend != nullptr);
    if (backend == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }
    return reach_d2d_device_result(backend->device, reach_d2d_execute_impl(backend, commands),
                                   L"execute");
}

reach_result reach_d2d_execute_fallback(reach_render_backend *backend,
                                        const reach_render_command_buffer *commands,
                                        double now_seconds)
{
    ID2D1RenderTarget *target = reach_d2d_target(backend);
    if (!backend || !target || !commands ||
        reach_render_command_buffer_validate_groups(commands) != REACH_OK)
        return REACH_INVALID_ARGUMENT;
    D2D1::Matrix3x2F content = D2D1::Matrix3x2F::Scale(commands->content_transform.scale_x,
                                                       commands->content_transform.scale_y) *
                               D2D1::Matrix3x2F::Translation(commands->content_transform.offset_x,
                                                             commands->content_transform.offset_y);
    D2D1::Matrix3x2F root = D2D1::Matrix3x2F::Identity();
    float root_opacity = 1.0f;
    if (commands->has_presentation)
    {
        const reach_render_group &group = commands->presentation;
        reach_point_f32 scale = reach_render_group_scale_at(&group, now_seconds);
        reach_point_f32 center = reach_render_presentation_center_at(commands, now_seconds);
        root = D2D1::Matrix3x2F::Scale(scale.x, scale.y, D2D1::Point2F(center.x, center.y)) *
               D2D1::Matrix3x2F::Translation(reach_motion_value_at(&group.x, now_seconds),
                                             reach_motion_value_at(&group.y, now_seconds));
        root_opacity =
            group.opacity.generation
                ? fminf(1.0f, fmaxf(0.0f, reach_motion_value_at(&group.opacity, now_seconds)))
                : 1.0f;
    }
    bool has_shadow = false;
    for (size_t index = 0; index < commands->group_count; ++index)
        has_shadow = has_shadow || commands->groups[index].has_shadow;
    reach_result outcome = REACH_OK;
    for (size_t index = 0; index < commands->count && outcome == REACH_OK; ++index)
    {
        reach_render_command command = commands->commands[index];
        if (command.text_color_group_id != 0)
        {
            const reach_render_group *color =
                reach_render_command_buffer_group(commands, command.text_color_group_id);
            command.text_color = reach_render_group_tint_at(color, now_seconds);
            command.text_color_group_id = 0;
        }
        bool overflow_text = command.text_fit_to_clip == REACH_RENDER_TEXT_FIT_VERTICAL_OVERFLOW;
        if (command.text_fit_to_clip)
        {
            const reach_render_group *viewport =
                reach_render_command_buffer_group(commands, command.group_id);
            command.rect.width = reach_render_group_clip_at(viewport, now_seconds).width;
            command.text_fit_to_clip = 0;
        }
        const reach_render_group *shadow =
            has_shadow ? reach_render_command_buffer_group_shadow(commands, command.group_id)
                       : nullptr;
        uint64_t owner_id = shadow ? shadow->id : command.group_id;
        const reach_render_group *group = reach_render_command_buffer_group(commands, owner_id);
        bool fitted_clip = command.rect_fit_to_clip && !shadow;
        uint64_t clip_owner_id = overflow_text && group != nullptr ? group->parent_id : owner_id;
        if (fitted_clip)
        {
            if (group == nullptr)
                return REACH_INVALID_ARGUMENT;
            command.rect = reach_render_group_clip_at(group, now_seconds);
            if (command.rect.width <= 0 || command.rect.height <= 0)
                continue;
            command.radius = reach_render_group_clip_radii_at(group, now_seconds).x;
            command.rect_fit_to_clip = 0;
            clip_owner_id = group->parent_id;
        }
        target->SetTransform(content * root);
        reach_rect_f32 clip = {};
        bool has_clip = reach_render_command_buffer_group_rectangular_clip_at(
                            commands, clip_owner_id, now_seconds, &clip) != 0;
        if (has_clip)
        {
            target->PushAxisAlignedClip(
                D2D1::RectF(clip.x, clip.y, clip.x + clip.width, clip.y + clip.height),
                D2D1_ANTIALIAS_MODE_ALIASED);
        }
        uint32_t rounded_depth = 0;
        outcome = reach_d2d_push_group_masks(backend, target, commands, clip_owner_id, now_seconds,
                                             &rounded_depth);
        if (outcome != REACH_OK)
        {
            while (rounded_depth-- > 0)
                target->PopLayer();
            if (has_clip)
                target->PopAxisAlignedClip();
            break;
        }
        reach_transform_f32 transform =
            reach_render_command_buffer_group_transform_at(commands, owner_id, now_seconds);
        D2D1::Matrix3x2F local =
            D2D1::Matrix3x2F::Scale(transform.scale_x, transform.scale_y) *
            D2D1::Matrix3x2F::Translation(transform.offset_x, transform.offset_y);
        target->SetTransform(local * content * root);
        float opacity = root_opacity * reach_render_command_buffer_group_opacity_at(
                                           commands, owner_id, now_seconds);
        if (shadow)
        {
            size_t end = index + 1;
            while (end < commands->count &&
                   reach_render_command_buffer_group_shadow(
                       commands, commands->commands[end].group_id) == shadow)
                ++end;
            outcome = reach_d2d_draw_group_shadow(backend, commands, *shadow, index, end - index,
                                                  opacity, now_seconds);
            while (rounded_depth-- > 0)
                target->PopLayer();
            if (has_clip)
                target->PopAxisAlignedClip();
            index = end - 1;
            continue;
        }
        float caret_opacity = 1;
        if (command.caret_group_id != 0)
        {
            const reach_render_group *caret =
                reach_render_command_buffer_group(commands, command.caret_group_id);
            caret_opacity = reach_motion_value_at(&caret->opacity, now_seconds);
        }
        if (group != nullptr && group->has_nine_grid)
        {
            size_t end = index + 1;
            while (end < commands->count && commands->commands[end].group_id == group->id)
                ++end;
            outcome = reach_d2d_execute_nine_grid_group(backend, target, *group,
                                                        commands->commands + index, end - index,
                                                        opacity, now_seconds);
            while (rounded_depth-- > 0)
                target->PopLayer();
            if (has_clip)
                target->PopAxisAlignedClip();
            index = end - 1;
            continue;
        }
        if (group != nullptr && group->has_tint)
        {
            size_t end = index + 1;
            while (end < commands->count && commands->commands[end].group_id == group->id)
                ++end;
            outcome = reach_d2d_execute_tinted_group(
                backend, target, *group, fitted_clip ? &command : commands->commands + index,
                end - index, opacity, now_seconds, caret_opacity);
            while (rounded_depth-- > 0)
                target->PopLayer();
            if (has_clip)
                target->PopAxisAlignedClip();
            index = end - 1;
            continue;
        }
        command.color.a *= opacity;
        command.text_color.a *= opacity;
        command.placeholder_color.a *= opacity;
        command.selection_color.a *= opacity;
        bool scissor = command.has_scissor && reach_d2d_scissor_visible(&command);
        if (scissor)
            target->PushAxisAlignedClip(
                D2D1::RectF(command.scissor_rect.x, command.scissor_rect.y,
                            command.scissor_rect.x + command.scissor_rect.width,
                            command.scissor_rect.y + command.scissor_rect.height),
                D2D1_ANTIALIAS_MODE_ALIASED);
        if (!command.has_scissor || scissor)
            outcome = reach_d2d_execute_command(backend, target, &command, caret_opacity);
        if (scissor)
            target->PopAxisAlignedClip();
        while (rounded_depth-- > 0)
            target->PopLayer();
        if (has_clip)
            target->PopAxisAlignedClip();
    }
    target->SetTransform(D2D1::Matrix3x2F::Identity());
    return outcome;
}
