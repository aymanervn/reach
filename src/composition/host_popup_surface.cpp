#include "host_internal.h"

#include "reach/services/theme.h"

reach_result reach_host_render_popup_surface(reach_host *host, reach_surface_id surface_id,
                                             reach_surface_runtime *surface, reach_rect_f32 bounds,
                                             float notch_anchor_x, int32_t notch_side,
                                             const reach_render_command_buffer *content_commands)
{
    if (host == nullptr || surface == nullptr || !REACH_PORT_PRESENT(surface->renderer))
    {
        return REACH_OK;
    }

    reach_render_command_buffer *commands = host->popup_render_commands.begin();

    reach_host_stamp_surface_content(host, surface_id, commands);

    reach_popup_background_input popup = {};
    popup.theme = reach_theme_service_theme(host->theme);
    popup.bounds = bounds;
    popup.notch_center_x =
        notch_side == REACH_NOTCH_SIDE_LEFT || notch_side == REACH_NOTCH_SIDE_RIGHT
            ? notch_anchor_x - bounds.y
            : notch_anchor_x - bounds.x;
    popup.notch_side = notch_side;
    popup.dpi_scale = reach_host_surface_dpi_scale(host, surface_id);
    popup.glass = popup.theme->glass;

    reach_result result = reach_popup_push_background(&popup, commands);
    if (result != REACH_OK)
    {
        return result;
    }

    if (content_commands != nullptr)
    {
        result = reach_render_command_buffer_reserve(
            commands, commands->count + content_commands->count, content_commands->group_count);
        if (result != REACH_OK)
        {
            return result;
        }
        commands->group_count = content_commands->group_count;
        for (size_t index = 0; index < commands->group_count; ++index)
        {
            commands->groups[index] = content_commands->groups[index];
        }
        commands->has_presentation = content_commands->has_presentation;
        commands->presentation = content_commands->presentation;
        if (content_commands->has_presentation)
        {
            reach_render_command_buffer_set_content_transform(
                commands, content_commands->content_rect, content_commands->content_transform);
            commands->presentation_center_x = content_commands->presentation_center_x;
            commands->presentation_center_y = content_commands->presentation_center_y;
        }
        for (size_t index = 0; index < content_commands->count; ++index)
        {
            result = reach_render_command_buffer_push(commands, &content_commands->commands[index]);
            if (result != REACH_OK)
            {
                return result;
            }
        }
    }

    result = surface->renderer.ops.begin_frame(surface->renderer.backend);
    if (result != REACH_OK)
    {
        return result;
    }

    result = surface->renderer.ops.execute(surface->renderer.backend, commands);
    reach_result end_result = surface->renderer.ops.end_frame(surface->renderer.backend);
    return result != REACH_OK ? result : end_result;
}
