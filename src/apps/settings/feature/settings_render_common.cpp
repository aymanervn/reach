#include "settings_render_internal.h"

#include "reach/core/typography.h"
#include "reach/core/metrics.h"

static const float REACH_SETTINGS_PRESSED_DARKEN = 0.65f;

uint64_t reach_settings_control_group_id(int32_t hit, size_t index)
{
    return UINT64_C(0x2000000000000000) | ((uint64_t)hit << 32) | ((uint64_t)index << 2);
}

float reach_settings_scale(const reach_settings_render_input *input, float value)
{
    return value * (input->dpi_scale > 0.0f ? input->dpi_scale : 1.0f);
}

void reach_settings_push_rect(reach_render_command_buffer *commands, reach_rect_f32 rect,
                              float radius, reach_color color)
{
    reach_render_command command = {};
    command.type = REACH_RENDER_COMMAND_RECT;
    command.rect = rect;
    command.radius = radius;
    command.color = color;
    (void)reach_render_command_buffer_push(commands, &command);
}

void reach_settings_push_masked_rect(reach_render_command_buffer *commands, reach_rect_f32 rect,
                                     float radius, int32_t corner_mask, reach_color color)
{
    reach_render_command command = {};
    command.type = REACH_RENDER_COMMAND_RECT;
    command.rect = rect;
    command.radius = radius;
    command.corner_mask = corner_mask;
    command.color = color;
    (void)reach_render_command_buffer_push(commands, &command);
}

void reach_settings_push_bordered_background(reach_render_command_buffer *commands,
                                             reach_rect_f32 rect, float radius, float width,
                                             reach_color background, reach_color border)
{
    reach_render_command shape = {};
    shape.type = REACH_RENDER_COMMAND_RECT;
    shape.rect = rect;
    shape.radius = radius;
    (void)reach_render_push_bordered_background(commands, &shape, background, border, width,
                                                nullptr, 1.0f);
}

void reach_settings_push_text(reach_render_command_buffer *commands, reach_rect_f32 rect,
                              const uint16_t *text, float size, int32_t weight, int32_t alignment,
                              reach_color color, int32_t ellipsis)
{
    reach_render_command command = {};
    command.type = REACH_RENDER_COMMAND_TEXT;
    command.rect = rect;
    command.text_size = size;
    command.text_weight = weight;
    command.text_alignment = alignment;
    command.text_ellipsis = ellipsis;
    command.color = color;
    reach_copy_utf16(command.text, 260, text);
    (void)reach_render_command_buffer_push(commands, &command);
}

void reach_settings_push_icon(reach_render_command_buffer *commands, reach_rect_f32 rect,
                              reach_color color, reach_vector_icon_id icon_id, float inset_ratio)
{
    reach_render_command command = {};
    command.type = REACH_RENDER_COMMAND_VECTOR_ICON;
    float inset = rect.width * inset_ratio;
    command.rect = {rect.x + inset, rect.y + inset, rect.width - inset * 2.0f,
                    rect.height - inset * 2.0f};
    command.icon_id = icon_id;
    command.color = color;
    (void)reach_render_command_buffer_push(commands, &command);
}

void reach_settings_push_checkbox(const reach_settings_render_input *input,
                                  reach_render_command_buffer *commands, reach_rect_f32 rect,
                                  reach_color background, int32_t checked)
{
    const reach_theme *theme = input->theme;
    reach_settings_push_bordered_background(
        commands, rect, reach_settings_scale(input, REACH_RADIUS_SMALL),
        reach_settings_scale(input, 1.5f), checked ? theme->accent.fill : background,
        checked ? theme->accent.fill : theme->text.secondary);
    if (checked)
    {
        reach_settings_push_icon(commands, rect, theme->text.primary, REACH_VECTOR_ICON_CHECK,
                                 0.18f);
    }
}

void reach_settings_push_app_icon(reach_render_command_buffer *commands, reach_rect_f32 rect,
                                  uint64_t icon_id, float alpha)
{
    reach_render_command command = {};
    command.type = REACH_RENDER_COMMAND_ICON;
    command.rect = rect;
    command.icon_id = icon_id;
    command.color = {1.0f, 1.0f, 1.0f, alpha};
    (void)reach_render_command_buffer_push(commands, &command);
}

reach_ui_button_style reach_settings_button_style(const reach_settings_render_input *input,
                                                  reach_color background)
{
    reach_ui_button_style style = {};
    style.background = background;
    style.radius = reach_settings_scale(input, REACH_RADIUS_SMALL);
    style.disabled_background = input->theme->surface.well;
    style.text = input->theme->text.primary;
    style.disabled_text = input->theme->text.secondary;
    style.text_size = reach_settings_scale(input, REACH_TEXT_SIZE_MEDIUM);
    style.pressed_darken = REACH_SETTINGS_PRESSED_DARKEN;
    style.text_weight = REACH_TEXT_WEIGHT_SEMIBOLD;
    return style;
}

reach_ui_button_style reach_settings_accent_button_style(const reach_settings_render_input *input)
{
    reach_ui_button_style style = reach_settings_button_style(input, input->theme->accent.fill);
    style.text = input->theme->text.primary;
    return style;
}

reach_ui_button_style reach_settings_danger_button_style(const reach_settings_render_input *input)
{
    reach_ui_button_style style = reach_settings_button_style(input, input->theme->danger);
    style.text = input->theme->on_color;
    return style;
}

reach_ui_button_style reach_settings_muted_button_style(const reach_settings_render_input *input)
{
    reach_ui_button_style style = reach_settings_button_style(input, input->theme->fill.secondary);
    style.text = input->theme->text.primary;
    return style;
}

reach_ui_button_style reach_settings_filled_hover_style(const reach_settings_render_input *input,
                                                        reach_settings_hit_type type,
                                                        reach_ui_button_style style)
{
    if (input->model->hovered_button == type)
    {
        style.background = reach_ui_hover_filled(style.background, style.text);
    }
    return style;
}

reach_ui_button_style reach_settings_hover_button_style(const reach_settings_render_input *input,
                                                        reach_settings_hit_type type)
{
    reach_ui_button_style style = reach_settings_muted_button_style(input);
    if (input->model->hovered_button == type)
    {
        style.background = reach_ui_hover_neutral(input->theme, style.background);
    }
    return style;
}

reach_ui_selection_item_style reach_settings_pill_style(const reach_settings_render_input *input)
{
    reach_ui_selection_item_style style = {};
    style.background = input->theme->surface.item;
    style.accent = input->theme->accent.text;
    style.selected_tint = input->theme->accent.tint_amount;
    style.text = input->theme->text.secondary;
    style.border_width = reach_settings_scale(input, 1.0f);
    style.text_size = reach_settings_scale(input, REACH_TEXT_SIZE_MEDIUM);
    style.text_weight = REACH_TEXT_WEIGHT_SEMIBOLD;
    return style;
}
