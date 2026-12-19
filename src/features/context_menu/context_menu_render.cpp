#include "context_menu_common.h"

#include "reach/features/common/ui_controls.h"

#include <math.h>

static float reach_context_menu_scale(const reach_context_menu_render_input *input, float value)
{
    float scale = input != nullptr && input->dpi_scale > 0.0f ? input->dpi_scale : 1.0f;
    return value * scale;
}

reach_result reach_context_menu_build_render_commands(const reach_context_menu_render_input *input,
                                                      reach_render_command_buffer *out_commands)
{
    if (input == nullptr || input->theme == nullptr || input->item_slots == nullptr ||
        input->item_commands == nullptr || out_commands == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }

    reach_render_command_buffer_clear(out_commands);
    reach_render_command command = {};

    reach_popup_background_input popup = {};
    popup.theme = input->theme;
    popup.bounds = input->bounds;
    popup.notch_center_x = input->notch_center_x;
    popup.notch_side = input->notch_side;
    popup.dpi_scale = input->dpi_scale;
    popup.glass = input->theme->glass;
    popup.corner_radius = reach_context_menu_scale(input, input->theme->radius_medium);
    if (input->top_bar_dropdown)
    {
        popup.background_color_override = input->theme->surface.base;
        popup.has_background_color_override = 1;
        popup.hide_notch = 1;
    }
    reach_result popup_result = reach_popup_push_background(&popup, out_commands);
    if (popup_result != REACH_OK)
    {
        return popup_result;
    }

    const reach_color separator = reach_ui_separator_color(input->theme);
    reach_render_command_buffer_set_scissor(out_commands, input->item_viewport);
    float hover_radius =
        reach_nested_radius(popup.corner_radius,
                            reach_theme_border_thickness(input->theme, input->dpi_scale) +
                                reach_context_menu_scale(input, reach_context_menu_padding),
                            input->theme->radius_min * input->dpi_scale);

    for (size_t index = 0; index < input->item_count; ++index)
    {
        reach_rect_f32 item = input->item_slots[index];
        if (reach_context_menu_separator_before(input->item_commands, index))
        {
            float gap = reach_context_menu_scale(input, reach_context_menu_separator_gap);
            reach_rect_f32 line = reach_ui_horizontal_separator_bounds(item.x, item.y, item.width);
            line.y = item.y - (gap + line.height) * 0.5f;
            (void)reach_ui_separator_render(out_commands, reach_render_pixel_aligned_rect(line),
                                            separator);
        }
        int32_t armed = input->reset_armed &&
                        input->item_commands[index] == REACH_CONTEXT_MENU_COMMAND_RESET_TO_EXPLORER;
        reach_color foreground = armed ? input->theme->on_color : input->theme->text.primary;

        if (armed || input->hovered_index == index)
        {
            command = {};
            command.type = REACH_RENDER_COMMAND_RECT;
            command.rect = item;
            command.color = armed ? input->theme->danger : input->theme->accent.selection;
            command.radius = hover_radius;
            reach_render_command_buffer_push(out_commands, &command);
        }

        int32_t has_icon = input->item_icon_ids != nullptr && input->item_icon_ids[index] != 0;
        if (has_icon)
        {
            float icon_size = reach_context_menu_scale(input, reach_context_menu_icon_size);
            reach_render_command icon_command = {};
            icon_command.type = REACH_RENDER_COMMAND_VECTOR_ICON;
            icon_command.rect.x =
                item.x + reach_context_menu_scale(input, reach_context_menu_item_inset);
            icon_command.rect.y = item.y + (item.height - icon_size) * 0.5f;
            icon_command.rect.width = icon_size;
            icon_command.rect.height = icon_size;
            icon_command.color = foreground;
            icon_command.icon_id = input->item_icon_ids[index];
            reach_render_command_buffer_push(out_commands, &icon_command);
        }

        float text_left = reach_context_menu_scale(
            input, has_icon ? reach_context_menu_icon_text_inset : reach_context_menu_item_inset);
        float text_right = reach_context_menu_scale(input, reach_context_menu_item_inset);

        command = {};
        command.type = REACH_RENDER_COMMAND_TEXT;
        command.rect.x = item.x + text_left;
        command.rect.y = item.y;
        command.rect.width = item.width - text_left - text_right;
        command.rect.height = item.height;
        command.color = foreground;
        command.text_size = reach_context_menu_scale(input, reach_context_menu_text_size);
        command.text_alignment = input->text_alignment_leading;
        command.text_ellipsis = 1;
        reach_copy_utf16(command.text, 260,
                         armed ? (const uint16_t *)L"Click again to reset"
                               : reach_context_menu_command_text(input->item_commands[index]));
        reach_render_command_buffer_push(out_commands, &command);

        reach_context_menu_shortcut shortcut = {};
        if (reach_context_menu_command_shortcut(input->item_commands[index], &shortcut))
        {
            float shortcut_size =
                reach_context_menu_scale(input, reach_context_menu_shortcut_text_size);
            if (shortcut.icon_id == 0)
            {
                if (shortcut.prefix != nullptr && shortcut.prefix[0] != 0)
                {
                    command = {};
                    command.type = REACH_RENDER_COMMAND_TEXT;
                    command.rect.x = item.x + text_left;
                    command.rect.y = item.y;
                    command.rect.width = item.width - text_left - text_right;
                    command.rect.height = item.height;
                    command.color = input->theme->text.tertiary;
                    command.text_size = shortcut_size;
                    command.text_weight = REACH_TEXT_WEIGHT_NORMAL;
                    command.text_alignment = REACH_TEXT_ALIGNMENT_TRAILING;
                    reach_copy_utf16(command.text, 260, shortcut.prefix);
                    reach_render_command_buffer_push(out_commands, &command);
                }
            }
            else
            {
                float cursor_x = item.x + item.width - text_right;
                float part_gap =
                    reach_context_menu_scale(input, reach_context_menu_shortcut_part_gap);
                float icon_size =
                    reach_context_menu_scale(input, reach_context_menu_shortcut_icon_size);
                if (shortcut.suffix != nullptr && shortcut.suffix[0] != 0)
                {
                    float suffix_w = ceilf(reach_text_width_or_estimate(
                                         &input->text_measure, shortcut.suffix, shortcut_size,
                                         REACH_TEXT_WEIGHT_NORMAL, 0.55f)) +
                                     1.0f;
                    cursor_x -= suffix_w;
                    command = {};
                    command.type = REACH_RENDER_COMMAND_TEXT;
                    command.rect = {cursor_x, item.y, suffix_w, item.height};
                    command.color = input->theme->text.tertiary;
                    command.text_size = shortcut_size;
                    command.text_weight = REACH_TEXT_WEIGHT_NORMAL;
                    command.text_alignment = REACH_TEXT_ALIGNMENT_TRAILING;
                    reach_copy_utf16(command.text, 260, shortcut.suffix);
                    reach_render_command_buffer_push(out_commands, &command);
                    cursor_x -= part_gap;
                }
                cursor_x -= icon_size;
                reach_render_command icon_command = {};
                icon_command.type = REACH_RENDER_COMMAND_VECTOR_ICON;
                icon_command.rect = {cursor_x, item.y + (item.height - icon_size) * 0.5f, icon_size,
                                     icon_size};
                icon_command.color = input->theme->text.tertiary;
                icon_command.icon_id = shortcut.icon_id;
                reach_render_command_buffer_push(out_commands, &icon_command);
                if (shortcut.prefix != nullptr && shortcut.prefix[0] != 0)
                {
                    cursor_x -= part_gap;
                    float prefix_w = ceilf(reach_text_width_or_estimate(
                                         &input->text_measure, shortcut.prefix, shortcut_size,
                                         REACH_TEXT_WEIGHT_NORMAL, 0.55f)) +
                                     1.0f;
                    cursor_x -= prefix_w;
                    command = {};
                    command.type = REACH_RENDER_COMMAND_TEXT;
                    command.rect = {cursor_x, item.y, prefix_w, item.height};
                    command.color = input->theme->text.tertiary;
                    command.text_size = shortcut_size;
                    command.text_weight = REACH_TEXT_WEIGHT_NORMAL;
                    command.text_alignment = REACH_TEXT_ALIGNMENT_TRAILING;
                    reach_copy_utf16(command.text, 260, shortcut.prefix);
                    reach_render_command_buffer_push(out_commands, &command);
                }
            }
        }
    }

    reach_render_command_buffer_clear_scissor(out_commands);

    return REACH_OK;
}

reach_result reach_context_menu_append_render_commands(reach_context_menu *menu,
                                                       const reach_context_menu_render_context *ctx,
                                                       reach_render_command_buffer *out_commands)
{
    if (menu == nullptr || ctx == nullptr || ctx->theme == nullptr || out_commands == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }

    if (menu->state.window_list_open)
    {
        return reach_context_menu_render_previews(menu, ctx, out_commands);
    }
    const reach_context_menu_state *state = reach_context_menu_state_ptr(menu);

    reach_context_menu_render_input input = {};
    input.theme = ctx->theme;
    input.bounds = state->bounds;
    input.item_viewport = state->item_viewport;
    input.item_slots = state->item_slots;
    input.item_commands = state->item_commands;
    input.item_icon_ids = state->item_icon_ids;
    input.item_count = state->item_count;
    input.hovered_index = state->hovered_index;
    input.reset_armed = menu->reset_armed;
    input.notch_center_x = state->notch_anchor_x - state->bounds.x;
    input.notch_side = reach_popup_notch_side(state->drop_direction);
    input.top_bar_dropdown = state->power_open;
    input.dpi_scale = ctx->dpi_scale;
    input.text_alignment_leading = REACH_TEXT_ALIGNMENT_LEADING;
    input.text_measure = ctx->text_measure;

    return reach_context_menu_build_render_commands(&input, out_commands);
}
