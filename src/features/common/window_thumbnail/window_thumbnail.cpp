#include "reach/features/common/window_thumbnail.h"

reach_result reach_render_group_round_clip(reach_render_group *group, reach_rect_f32 container,
                                           float content_width, float content_height, float radius)
{
    if (group == nullptr)
        return REACH_INVALID_ARGUMENT;
    group->has_clip = 1;
    group->clip = container;
    group->clip_radius = radius;
    group->clip_insets[REACH_RENDER_CLIP_LEFT] = reach_motion_affine(&group->x, 1.0f, -container.x);
    group->clip_insets[REACH_RENDER_CLIP_TOP] = reach_motion_affine(&group->y, 1.0f, -container.y);
    const float right = container.x + container.width;
    const float bottom = container.y + container.height;
    const reach_motion scale_y = reach_render_group_y_scale(group);
    if (reach_motion_combine(&group->x, -1.0f, &group->scale, -content_width, right,
                             &group->clip_insets[REACH_RENDER_CLIP_RIGHT]) != REACH_OK ||
        reach_motion_combine(&group->y, -1.0f, &scale_y, -content_height, bottom,
                             &group->clip_insets[REACH_RENDER_CLIP_BOTTOM]) != REACH_OK)
        return REACH_INVALID_ARGUMENT;
    return REACH_OK;
}

reach_result reach_window_thumbnail_push(reach_render_command_buffer *commands,
                                         const reach_render_group *group,
                                         const reach_window_thumbnail *thumbnail)
{
    if (commands == nullptr || group == nullptr || thumbnail == nullptr || thumbnail->window == 0)
        return REACH_INVALID_ARGUMENT;
    reach_result result = reach_render_command_buffer_begin_group(commands, group);
    if (result != REACH_OK)
        return result;
    reach_render_command command = {};
    command.type = REACH_RENDER_COMMAND_WINDOW_THUMBNAIL;
    command.rect = thumbnail->content;
    command.window_id = thumbnail->window;
    command.icon_id = thumbnail->icon_id;
    command.color = thumbnail->placeholder;
    command.source_screen = thumbnail->source_screen;
    command.source_whole = thumbnail->source_whole;
    command.source_frozen = thumbnail->frozen;
    result = reach_render_command_buffer_push(commands, &command);
    reach_render_command_buffer_end_group(commands);
    return result;
}
