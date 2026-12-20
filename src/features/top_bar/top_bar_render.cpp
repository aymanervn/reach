#include "reach/features/top_bar.h"

#include "top_bar_common.h"
#include "top_bar_metrics.h"
#include "top_bar_now_playing.h"
#include "reach/features/common/icon_feedback.h"
#include "reach/features/common/ui_controls.h"

#include <math.h>
#include <stdio.h>
#include <string.h>
#include <wchar.h>

static const uint64_t REACH_TOP_BAR_FEEDBACK_GROUP_ID = UINT64_C(0x4000000000000000);

typedef struct reach_top_bar_render_input
{
    const reach_theme *theme;
    const reach_top_bar_layout *layout;
    const uint16_t *time_text;
    const uint16_t *date_text;
    float dpi_scale;
    uint64_t current_app_icon_id;
    const reach_top_bar_tray_item *tray_items;
    size_t tray_item_count;
    int32_t tray_overflow;
    int32_t tray_popup_open;
    const uint16_t *volume_text;
    int32_t volume_muted;
    const uint16_t *language_code;
    const uint16_t *network_name;
    uint32_t network_icon_id;
    uint32_t bluetooth_icon_id;
    int32_t network_connected;
    int32_t bluetooth_enabled;
    const uint16_t *stats_cpu_text;
    const uint16_t *stats_memory_text;
    const uint16_t *stats_download_text;
    const uint16_t *stats_upload_text;
    float stats_label_advances[REACH_TOP_BAR_STATS_SLOT_COUNT];
    reach_top_bar_chip_background chip_background;
    int32_t transparent_bare;
    int32_t battery_valid;
    int32_t battery_percent;
    int32_t battery_saver_on;
    int32_t battery_charging;
    size_t click_feedback_index;
    const reach_motion *click_feedback;
    reach_motion workspace_motion[REACH_MAX_WORKSPACES];
    reach_motion tray_motion[REACH_TOP_BAR_MAX_TRAY_ICONS];
    size_t tray_dragged_index;
} reach_top_bar_render_input;

static reach_rect_f32 reach_top_bar_center_square(reach_rect_f32 outer, float size)
{
    return reach_top_bar_rect(outer.x + (outer.width - size) * 0.5f,
                              outer.y + (outer.height - size) * 0.5f, size, size);
}

static void reach_top_bar_push_rect(reach_render_command_buffer *commands, reach_rect_f32 rect,
                                    reach_color color, float radius)
{
    reach_render_command command = {};
    command.type = REACH_RENDER_COMMAND_RECT;
    command.rect = rect;
    command.color = color;
    command.radius = radius;
    reach_render_command_buffer_push(commands, &command);
}

static void reach_top_bar_push_vector_icon(reach_render_command_buffer *commands,
                                           reach_rect_f32 rect, uint32_t icon_id, reach_color color)
{
    reach_render_command command = {};
    command.type = REACH_RENDER_COMMAND_VECTOR_ICON;
    command.rect = rect;
    command.icon_id = icon_id;
    command.color = color;
    reach_render_command_buffer_push(commands, &command);
}

static void reach_top_bar_push_text(reach_render_command_buffer *commands, reach_rect_f32 rect,
                                    const uint16_t *text, float text_size, int32_t text_weight,
                                    int32_t text_alignment, reach_color color)
{
    reach_render_command command = {};
    command.type = REACH_RENDER_COMMAND_TEXT;
    command.rect = rect;
    command.text_size = text_size;
    command.text_weight = text_weight;
    command.text_alignment = text_alignment;
    command.text_ellipsis = 1;
    command.color = color;
    reach_copy_utf16(command.text, 260, text != nullptr ? text : (const uint16_t *)L"");
    reach_render_command_buffer_push(commands, &command);
}

static reach_rect_f32 reach_top_bar_rect_union(reach_rect_f32 left, reach_rect_f32 right)
{
    return reach_top_bar_rect(left.x, left.y, right.x + right.width - left.x, left.height);
}

static reach_result reach_top_bar_push_pill_background(const reach_theme *theme,
                                                       reach_render_command_buffer *commands,
                                                       reach_rect_f32 pill, float dpi_scale,
                                                       int32_t border, int32_t glass)
{
    float radius = pill.height * 0.5f;

    reach_render_command shape = {};
    shape.type = REACH_RENDER_COMMAND_RECT;
    shape.rect = pill;
    shape.radius = radius;
    if (glass)
    {
        shape.glass = theme->glass;
    }
    return reach_render_push_bordered_background(
        commands, &shape, theme->surface.base, theme->border,
        border ? reach_theme_border_thickness(theme, dpi_scale) : 0.0f, &theme->shadow, dpi_scale);
}

static reach_result reach_top_bar_push_chip_background(const reach_top_bar_render_input *input,
                                                       reach_render_command_buffer *commands,
                                                       reach_rect_f32 rect)
{
    if (rect.width <= 0.0f || rect.height <= 0.0f)
    {
        return REACH_OK;
    }
    if (input->chip_background == REACH_TOP_BAR_CHIP_SURFACE)
    {
        return reach_top_bar_push_pill_background(input->theme, commands, rect, input->dpi_scale, 1,
                                                  0);
    }
    reach_top_bar_push_rect(commands, rect, input->theme->fill.secondary, rect.height * 0.5f);
    return REACH_OK;
}

static reach_rect_f32 reach_top_bar_render_pill(const reach_top_bar_layout *layout, size_t index)
{
    return index == REACH_TOP_BAR_PILL_QUICK_SETTINGS &&
                   layout->pill_visible[REACH_TOP_BAR_PILL_TRAY]
               ? reach_top_bar_rect_union(layout->pills[REACH_TOP_BAR_PILL_TRAY],
                                          layout->pills[index])
               : layout->pills[index];
}

static void reach_top_bar_push_power_button(const reach_top_bar_render_input *input,
                                            reach_render_command_buffer *commands)
{
    const reach_top_bar_metrics &metrics = reach_top_bar_metrics_values;
    const reach_theme *theme = input->theme;
    reach_rect_f32 power_box = input->layout->power_button;
    if (power_box.width <= 0.0f)
    {
        return;
    }

    reach_top_bar_push_vector_icon(
        commands,
        reach_top_bar_center_square(power_box, metrics.reach_icon_size * input->dpi_scale),
        REACH_VECTOR_ICON_REACH, theme->text.primary);

    if (input->click_feedback_index == REACH_TOP_BAR_FEEDBACK_POWER_BUTTON)
    {
        (void)reach_ui_feedback_render(commands, REACH_TOP_BAR_FEEDBACK_GROUP_ID, power_box,
                                       power_box.height * 0.5f, theme->surface.item,
                                       input->click_feedback, nullptr);
    }
}

static void reach_top_bar_push_clock(const reach_top_bar_render_input *input,
                                     reach_render_command_buffer *commands)
{
    const reach_top_bar_metrics &metrics = reach_top_bar_metrics_values;
    const reach_top_bar_layout *layout = input->layout;

    reach_top_bar_push_text(commands, layout->clock_time, input->time_text,
                            metrics.clock_time_text_size * input->dpi_scale,
                            metrics.clock_time_text_weight, REACH_TEXT_ALIGNMENT_LEADING,
                            input->theme->text.primary);
    reach_top_bar_push_text(commands, layout->clock_date, input->date_text,
                            metrics.clock_date_text_size * input->dpi_scale,
                            metrics.clock_date_text_weight, REACH_TEXT_ALIGNMENT_LEADING,
                            input->theme->text.secondary);
}

static void reach_top_bar_push_button_feedback_colored(const reach_top_bar_render_input *input,
                                                       reach_render_command_buffer *commands,
                                                       reach_rect_f32 button, size_t feedback_slot,
                                                       reach_color color)
{
    if (input->click_feedback_index != feedback_slot)
        return;
    reach_render_command_buffer_end_group(commands);
    color.a = 1.0f;
    (void)reach_ui_feedback_render(commands, REACH_TOP_BAR_FEEDBACK_GROUP_ID, button,
                                   button.height * 0.5f, color, input->click_feedback, nullptr);
}

static void reach_top_bar_push_button_feedback(const reach_top_bar_render_input *input,
                                               reach_render_command_buffer *commands,
                                               reach_rect_f32 button, size_t feedback_slot)
{
    reach_top_bar_push_button_feedback_colored(input, commands, button, feedback_slot,
                                               input->theme->surface.item);
}

static reach_color reach_top_bar_workspace_inactive_color(const reach_top_bar_render_input *input)
{
    return input->transparent_bare ? input->theme->text.secondary : input->theme->fill.secondary;
}

static reach_rect_f32 reach_top_bar_workspace_squircle(const reach_top_bar_metrics &metrics,
                                                       reach_rect_f32 slot)
{
    float side = slot.width < slot.height ? slot.width : slot.height;
    return reach_top_bar_center_square(slot, side * metrics.workspace_squircle_scale);
}

static float reach_top_bar_workspace_squircle_radius(const reach_top_bar_metrics &metrics,
                                                     reach_rect_f32 squircle)
{
    float side = squircle.width < squircle.height ? squircle.width : squircle.height;
    return side * metrics.workspace_squircle_radius_ratio;
}

static reach_result reach_top_bar_begin_shadow_source(reach_render_command_buffer *commands,
                                                      uint64_t first_id, reach_rect_f32 bounds,
                                                      reach_rect_f32 source_bounds,
                                                      const reach_shadow *shadow, float dpi_scale)
{
    reach_render_group caster = {};
    caster.id = first_id;
    caster.bounds = bounds;
    caster.has_shadow = 1;
    caster.shadow = *shadow;
    caster.shadow.offset_x *= dpi_scale;
    caster.shadow.offset_y *= dpi_scale;
    caster.shadow.blur *= dpi_scale;
    reach_result result = reach_render_command_buffer_begin_group(commands, &caster);
    reach_render_command_buffer_end_group(commands);
    if (result != REACH_OK)
    {
        return result;
    }
    reach_render_group source = {};
    source.id = first_id + 1;
    source.parent_id = caster.id;
    source.bounds = source_bounds;
    return reach_render_command_buffer_begin_group(commands, &source);
}

static void reach_top_bar_push_workspace_squircles(const reach_top_bar_render_input *input,
                                                   reach_render_command_buffer *commands,
                                                   int32_t skip_active_icon)
{
    const reach_top_bar_layout *layout = input->layout;
    if (layout->pills[REACH_TOP_BAR_PILL_CURRENT_APP].width <= 0.0f ||
        layout->workspace_slot_count == 0)
    {
        return;
    }
    const reach_top_bar_metrics &metrics = reach_top_bar_metrics_values;
    for (size_t index = 0; index < layout->workspace_slot_count && index < REACH_MAX_WORKSPACES;
         ++index)
    {
        int32_t active = index == layout->active_workspace_slot;
        if (active && skip_active_icon && input->current_app_icon_id != 0)
        {
            continue;
        }
        reach_rect_f32 slot = layout->workspace_slots[index];
        if (slot.width <= 0.0f || slot.height <= 0.0f)
        {
            continue;
        }
        reach_rect_f32 squircle = reach_top_bar_workspace_squircle(metrics, slot);
        reach_top_bar_push_rect(commands, squircle,
                                active ? input->theme->accent.fill
                                       : reach_top_bar_workspace_inactive_color(input),
                                reach_top_bar_workspace_squircle_radius(metrics, squircle));
    }
}

static void reach_top_bar_push_workspaces(const reach_top_bar_render_input *input,
                                          reach_render_command_buffer *commands)
{
    const reach_top_bar_layout *layout = input->layout;
    if (layout->pills[REACH_TOP_BAR_PILL_CURRENT_APP].width <= 0.0f ||
        layout->workspace_slot_count == 0)
    {
        return;
    }
    const reach_top_bar_metrics &metrics = reach_top_bar_metrics_values;
    for (size_t index = 0; index < layout->workspace_slot_count && index < REACH_MAX_WORKSPACES;
         ++index)
    {
        reach_rect_f32 slot = layout->workspace_slots[index];
        if (slot.width <= 0.0f || slot.height <= 0.0f)
        {
            continue;
        }
        reach_render_group group = {};
        group.id = UINT64_C(0x10000000000) + 0x100 + index;
        group.bounds = slot;
        reach_motion scale = input->workspace_motion[index];
        if (scale.generation == 0)
        {
            reach_motion_set(&scale, 1.0f);
        }
        group.scale = scale;
        float half_x = slot.width * 0.5f;
        float half_y = slot.height * 0.5f;
        group.x = reach_motion_affine(&scale, -half_x, half_x);
        group.y = reach_motion_affine(&scale, -half_y, half_y);
        if (reach_render_command_buffer_begin_group(commands, &group) != REACH_OK)
        {
            return;
        }
        int32_t active = index == layout->active_workspace_slot;
        if (active && input->current_app_icon_id != 0)
        {
            reach_render_command icon = {};
            icon.type = REACH_RENDER_COMMAND_ICON;
            icon.rect = slot;
            icon.icon_id = input->current_app_icon_id;
            icon.color.a = 1.0f;
            reach_render_command_buffer_push(commands, &icon);
        }
        else
        {
            reach_rect_f32 squircle = reach_top_bar_workspace_squircle(metrics, slot);
            reach_top_bar_push_rect(commands, squircle,
                                    active ? input->theme->accent.fill
                                           : reach_top_bar_workspace_inactive_color(input),
                                    reach_top_bar_workspace_squircle_radius(metrics, squircle));
        }
        reach_render_command_buffer_end_group(commands);
    }
}

static void reach_top_bar_push_tray_item(const reach_top_bar_render_input *input,
                                         reach_render_command_buffer *commands, size_t index)
{
    const reach_top_bar_metrics &metrics = reach_top_bar_metrics_values;
    reach_rect_f32 slot = input->layout->tray_icons[index];
    reach_render_group group = {};
    group.id = input->tray_items[index].id;
    group.bounds = slot;
    group.x = reach_motion_affine(&input->tray_motion[index], 1.0f, -slot.x);
    reach_render_command_buffer_begin_group(commands, &group);
    if (input->tray_items[index].icon_id != 0)
    {
        reach_render_command icon = {};
        icon.type = REACH_RENDER_COMMAND_ICON;
        icon.rect = slot;
        icon.icon_id = input->tray_items[index].icon_id;
        icon.color.a = 1.0f;
        reach_render_command_buffer_push(commands, &icon);
    }

    reach_render_command_buffer_end_group(commands);
    if (input->click_feedback_index == REACH_TOP_BAR_FEEDBACK_TRAY_BASE + index)
        (void)reach_push_icon_press_feedback_motion(
            commands, REACH_TOP_BAR_FEEDBACK_GROUP_ID, slot, slot.height * 0.5f,
            input->tray_items[index].icon_id, input->theme->surface.item, input->click_feedback,
            &group);
}

static void reach_top_bar_push_tray(const reach_top_bar_render_input *input,
                                    reach_render_command_buffer *commands)
{
    const reach_top_bar_metrics &metrics = reach_top_bar_metrics_values;
    const reach_top_bar_layout *layout = input->layout;

    if (layout->tray_background.width > 0.0f && !input->transparent_bare)
    {
        (void)reach_top_bar_push_chip_background(input, commands, layout->tray_background);
    }

    for (size_t index = 0; index < layout->tray_icon_count && index < input->tray_item_count;
         ++index)
    {
        if (index != input->tray_dragged_index)
        {
            reach_top_bar_push_tray_item(input, commands, index);
        }
    }

    if (input->tray_dragged_index < layout->tray_icon_count &&
        input->tray_dragged_index < input->tray_item_count)
    {
        reach_top_bar_push_tray_item(input, commands, input->tray_dragged_index);
    }

    if (!input->tray_overflow || layout->tray_overflow_button.width <= 0.0f)
    {
        return;
    }

    reach_rect_f32 overflow = layout->tray_overflow_button;
    reach_rect_f32 glyph =
        reach_top_bar_center_square(overflow, overflow.height * metrics.tray_overflow_glyph_scale);
    int32_t feedback =
        input->click_feedback_index == REACH_TOP_BAR_FEEDBACK_TRAY_OVERFLOW &&
        reach_ui_color_feedback_begin(commands, REACH_TOP_BAR_FEEDBACK_GROUP_ID, glyph,
                                      input->theme->text.primary, input->theme->surface.item,
                                      input->click_feedback);
    reach_top_bar_push_vector_icon(commands, glyph,
                                   input->tray_popup_open ? REACH_VECTOR_ICON_ARROW_UP
                                                          : REACH_VECTOR_ICON_ARROW_DOWN,
                                   feedback ? reach_color{1, 1, 1, 1} : input->theme->text.primary);
    if (feedback)
        reach_render_command_buffer_end_group(commands);
}

static void reach_top_bar_push_stat(const reach_top_bar_render_input *input,
                                    reach_render_command_buffer *commands, reach_rect_f32 slot,
                                    const uint16_t *label, float label_advance,
                                    const uint16_t *value)
{
    const reach_top_bar_metrics &metrics = reach_top_bar_metrics_values;
    if (slot.width <= 0.0f)
    {
        return;
    }
    const float text_size = metrics.stats_text_size * input->dpi_scale;
    const float label_gap = metrics.stats_label_gap * input->dpi_scale;
    reach_rect_f32 label_rect = reach_top_bar_rect(slot.x, slot.y, label_advance, slot.height);
    float value_x = slot.x + label_advance + label_gap;
    float value_width = slot.width - label_advance - label_gap;
    if (value_width < 0.0f)
    {
        value_width = 0.0f;
    }
    reach_rect_f32 value_rect = reach_top_bar_rect(value_x, slot.y, value_width, slot.height);
    reach_top_bar_push_text(commands, label_rect, label, text_size, metrics.stats_text_weight,
                            REACH_TEXT_ALIGNMENT_LEADING, input->theme->text.secondary);
    reach_top_bar_push_text(commands, value_rect, value, text_size, metrics.stats_text_weight,
                            REACH_TEXT_ALIGNMENT_LEADING, input->theme->text.primary);
}

static void reach_top_bar_push_stats(const reach_top_bar_render_input *input,
                                     reach_render_command_buffer *commands)
{
    const reach_top_bar_layout *layout = input->layout;

    reach_top_bar_push_stat(input, commands, layout->stats_cpu, (const uint16_t *)L"CPU",
                            input->stats_label_advances[0], input->stats_cpu_text);
    reach_top_bar_push_stat(input, commands, layout->stats_memory, (const uint16_t *)L"RAM",
                            input->stats_label_advances[1], input->stats_memory_text);
    reach_top_bar_push_stat(input, commands, layout->stats_download, (const uint16_t *)L"\u2193",
                            input->stats_label_advances[2], input->stats_download_text);
    reach_top_bar_push_stat(input, commands, layout->stats_upload, (const uint16_t *)L"\u2191",
                            input->stats_label_advances[3], input->stats_upload_text);
}

static void reach_top_bar_push_language(const reach_top_bar_render_input *input,
                                        reach_render_command_buffer *commands)
{
    const reach_top_bar_metrics &metrics = reach_top_bar_metrics_values;
    reach_rect_f32 button = input->layout->language_button;
    if (button.width <= 0.0f)
    {
        return;
    }

    reach_top_bar_push_text(
        commands, button, input->language_code, metrics.language_text_size * input->dpi_scale,
        metrics.language_text_weight, REACH_TEXT_ALIGNMENT_CENTER, input->theme->text.primary);
    reach_top_bar_push_button_feedback(input, commands, button,
                                       REACH_TOP_BAR_FEEDBACK_LANGUAGE_BUTTON);
}

static void reach_top_bar_push_battery(const reach_top_bar_render_input *input,
                                       reach_render_command_buffer *commands)
{
    const reach_top_bar_metrics &metrics = reach_top_bar_metrics_values;
    const reach_theme *theme = input->theme;
    reach_rect_f32 shell = input->layout->battery_shell;
    if (!input->battery_valid || shell.width <= 0.0f)
    {
        return;
    }

    int32_t percent = input->battery_percent;
    if (percent < 0)
    {
        percent = 0;
    }
    if (percent > 100)
    {
        percent = 100;
    }

    reach_rect_f32 fill_bounds =
        input->chip_background == REACH_TOP_BAR_CHIP_SURFACE
            ? reach_theme_border_content_rect(theme, input->dpi_scale, shell)
            : shell;
    float fill_radius = fill_bounds.height * 0.5f;

    reach_color fill_color = theme->top_bar_battery_fill;
    if (input->battery_charging)
    {
        fill_color = theme->top_bar_battery_charging_fill;
    }
    else if ((float)percent <= metrics.battery_low_percent)
    {
        fill_color = theme->top_bar_battery_low_fill;
    }
    else if (input->battery_saver_on)
    {
        fill_color = theme->top_bar_battery_saver_fill;
    }

    float fill_width = fill_bounds.width * (float)percent / 100.0f;
    if (fill_width > 0.0f)
    {
        reach_render_command fill = {};
        fill.type = REACH_RENDER_COMMAND_CLIPPED_ROUNDED_RECT;
        fill.rect =
            reach_top_bar_rect(fill_bounds.x, fill_bounds.y, fill_width, fill_bounds.height);
        fill.clip_rect = fill_bounds;
        fill.radius = fill_width < fill_bounds.height ? fill_width * 0.5f : fill_radius;
        fill.clip_radius = fill_radius;
        fill.color = fill_color;
        reach_render_command_buffer_push(commands, &fill);
    }

    uint16_t percentage[6] = {};
    size_t digit = 0;
    if (input->battery_charging)
    {
        percentage[digit++] = '+';
    }
    if (percent == 100)
    {
        percentage[digit++] = '1';
    }
    if (percent >= 10)
    {
        percentage[digit++] = (uint16_t)('0' + (percent / 10) % 10);
    }
    percentage[digit++] = (uint16_t)('0' + percent % 10);
    percentage[digit] = '%';
    float battery_text_size = (input->chip_background == REACH_TOP_BAR_CHIP_SURFACE
                                   ? metrics.battery_transparent_text_size
                                   : metrics.volume_text_size) *
                              input->dpi_scale;
    reach_top_bar_push_text(commands, shell, percentage, battery_text_size,
                            metrics.volume_text_weight, REACH_TEXT_ALIGNMENT_CENTER,
                            theme->text.primary);

    reach_top_bar_push_button_feedback(input, commands, input->layout->battery_button,
                                       REACH_TOP_BAR_FEEDBACK_BATTERY_BUTTON);
}

static reach_color reach_top_bar_status_glyph_color(const reach_top_bar_render_input *input,
                                                    int32_t active)
{
    return active ? input->theme->accent.text : input->theme->text.primary;
}

static void reach_top_bar_push_quick_settings(const reach_top_bar_render_input *input,
                                              reach_render_command_buffer *commands)
{
    const reach_top_bar_metrics &metrics = reach_top_bar_metrics_values;
    const reach_top_bar_layout *layout = input->layout;
    reach_rect_f32 button = layout->quick_settings_button;
    if (button.width <= 0.0f)
    {
        return;
    }

    reach_top_bar_push_vector_icon(
        commands, layout->network_icon, input->network_icon_id,
        reach_top_bar_status_glyph_color(input, input->network_connected));
    if (layout->network_label.width > 0.0f)
    {
        reach_top_bar_push_text(commands, layout->network_label, input->network_name,
                                metrics.network_name_text_size * input->dpi_scale,
                                metrics.network_name_text_weight, REACH_TEXT_ALIGNMENT_LEADING,
                                input->theme->text.primary);
    }
    if (input->bluetooth_icon_id != REACH_VECTOR_ICON_NONE)
    {
        reach_top_bar_push_vector_icon(
            commands, layout->bluetooth_icon, input->bluetooth_icon_id,
            reach_top_bar_status_glyph_color(input, input->bluetooth_enabled));
    }
    if (layout->volume_label.width > 0.0f)
    {
        reach_top_bar_push_text(commands, layout->volume_label, input->volume_text,
                                metrics.volume_text_size * input->dpi_scale,
                                metrics.volume_text_weight, REACH_TEXT_ALIGNMENT_LEADING,
                                input->volume_muted ? input->theme->text.secondary
                                                    : input->theme->text.primary);
    }
    reach_top_bar_push_button_feedback(input, commands, button,
                                       REACH_TOP_BAR_FEEDBACK_QUICK_SETTINGS_BUTTON);
}

reach_result reach_top_bar_append_render_commands(reach_top_bar *top_bar,
                                                  const reach_top_bar_render_context *ctx,
                                                  reach_render_command_buffer *out_commands)
{
    if (top_bar == nullptr || ctx == nullptr || ctx->theme == nullptr || out_commands == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }

    reach_render_command_buffer_clear(out_commands);
    reach_result result = REACH_OK;

    const reach_top_bar_state *state = &top_bar->state;
    const reach_top_bar_layout *layout = &state->layout;
    reach_top_bar_style_profile profile = reach_top_bar_style_profile_for(state->style);

    if (profile.background == REACH_TOP_BAR_BACKGROUND_UNIFIED)
    {
        result = reach_top_bar_push_pill_background(ctx->theme, out_commands,
                                                    reach_top_bar_background_bounds(top_bar),
                                                    ctx->dpi_scale, profile.border, 1);
        if (result != REACH_OK)
        {
            return result;
        }
    }
    else if (profile.background == REACH_TOP_BAR_BACKGROUND_SPLIT)
    {
        for (size_t index = 0; index < REACH_TOP_BAR_PILL_COUNT; ++index)
        {
            if (!layout->pill_visible[index] || index == REACH_TOP_BAR_PILL_TRAY)
            {
                continue;
            }
            result = reach_top_bar_push_pill_background(ctx->theme, out_commands,
                                                        reach_top_bar_render_pill(layout, index),
                                                        ctx->dpi_scale, profile.border, 1);
            if (result != REACH_OK)
            {
                return result;
            }
        }
    }

    reach_top_bar_render_input input = {};
    input.theme = ctx->theme;
    input.layout = layout;
    input.time_text = state->clock_time_text;
    input.date_text = state->clock_date_text;
    input.dpi_scale = ctx->dpi_scale > 0.0f ? ctx->dpi_scale : 1.0f;
    input.battery_valid = state->battery_valid;
    input.battery_percent = state->battery_percent;
    input.battery_saver_on = state->battery_saver_pending ? state->battery_saver_pending_enabled
                                                          : state->battery_saver_on;
    input.battery_charging = state->battery_charging;
    input.click_feedback_index = reach_pressable_feedback_index(&state->pressable);
    input.click_feedback = &top_bar->press_feedback;
    for (size_t index = 0; index < state->layout.tray_icon_count; ++index)
    {
        input.tray_motion[index] = top_bar->tray_x[index];
        if (!reach_motion_active(&input.tray_motion[index]))
        {
            input.tray_motion[index].from = input.tray_motion[index].to =
                state->layout.tray_icons[index].x;
            input.tray_motion[index].duration_seconds = 0.0;
        }
        if (reach_top_bar_tray_dragged_index(top_bar) == index)
        {
            input.tray_motion[index] = top_bar->tray_drag.snap;
            if (reach_draggable_tracking(&top_bar->tray_drag.gesture))
            {
                input.tray_motion[index].from = input.tray_motion[index].to = top_bar->tray_drag.x;
                input.tray_motion[index].duration_seconds = 0.0;
            }
        }
    }
    size_t workspace_motion_count = layout->workspace_slot_count < REACH_MAX_WORKSPACES
                                        ? layout->workspace_slot_count
                                        : REACH_MAX_WORKSPACES;
    for (size_t index = 0; index < workspace_motion_count; ++index)
    {
        input.workspace_motion[index] = top_bar->workspace_scale[index];
    }
    input.tray_dragged_index = reach_top_bar_tray_dragged_index(top_bar);
    input.tray_items = state->tray_items;
    input.tray_item_count = state->tray_item_count;
    input.tray_overflow = state->tray_overflow;
    input.tray_popup_open = state->tray_popup_open;
    input.language_code = state->language_code;
    input.network_name = state->network_name;
    input.network_icon_id = state->network_icon_id;
    input.bluetooth_icon_id = state->bluetooth_icon_id;
    input.network_connected = state->network_connected;
    input.bluetooth_enabled = state->bluetooth_enabled;
    input.volume_text = state->volume_text;
    input.volume_muted = state->volume_muted;
    input.stats_cpu_text = state->stats_cpu_text;
    input.stats_memory_text = state->stats_memory_text;
    input.stats_download_text = state->stats_download_text;
    input.stats_upload_text = state->stats_upload_text;
    memcpy(input.stats_label_advances, top_bar->stats_label_advances,
           sizeof(input.stats_label_advances));
    input.chip_background = profile.chip_background;
    if (state->current_app_icon_ref[0] != 0)
    {
        input.current_app_icon_id = reach_icon_service_get(
            reach_top_bar_icons(top_bar), state->current_app_icon_ref, ctx->icon_size_px);
    }

    const int32_t transparent_bare = profile.background == REACH_TOP_BAR_BACKGROUND_TRANSPARENT;
    input.transparent_bare = transparent_bare;
    reach_theme adapted_theme = *ctx->theme;
    const reach_wallpaper_tone transparent_tone =
        transparent_bare && top_bar->wallpaper_tone != nullptr
            ? reach_wallpaper_tone_service_tone(top_bar->wallpaper_tone,
                                                top_bar->wallpaper_tone_target)
            : REACH_WALLPAPER_TONE_UNSET;
    if (transparent_tone != REACH_WALLPAPER_TONE_UNSET)
    {
        const reach_theme_mode tone_mode = transparent_tone == REACH_WALLPAPER_TONE_LIGHT_TEXT
                                               ? REACH_THEME_MODE_DARK
                                               : REACH_THEME_MODE_LIGHT;
        const reach_theme *tone = reach_theme_for_mode(tone_mode);
        adapted_theme.text = tone->text;
        adapted_theme.text.secondary = tone->top_bar_transparent_text_secondary;
        adapted_theme.top_bar_text_shadow = tone->top_bar_text_shadow;
        if (tone_mode != ctx->theme->mode)
        {
            adapted_theme.accent.text = ctx->theme->accent.fill;
        }
    }
    else if (transparent_bare)
    {
        adapted_theme.text.secondary = ctx->theme->top_bar_transparent_text_secondary;
    }
    reach_top_bar_render_input bare_input = input;
    if (transparent_bare)
    {
        bare_input.theme = &adapted_theme;
        reach_rect_f32 bar_bounds = reach_top_bar_background_bounds(top_bar);
        result = reach_top_bar_begin_shadow_source(
            out_commands, UINT64_C(0x10000000000) + 9, bar_bounds, bar_bounds,
            &adapted_theme.top_bar_text_shadow, input.dpi_scale);
        if (result == REACH_OK)
        {
            reach_top_bar_render_input shadow_input = bare_input;
            shadow_input.click_feedback_index = SIZE_MAX;
            reach_top_bar_push_power_button(&shadow_input, out_commands);
            reach_top_bar_push_clock(&shadow_input, out_commands);
            reach_top_bar_push_stats(&shadow_input, out_commands);
            if (shadow_input.tray_overflow && layout->tray_overflow_button.width > 0.0f)
            {
                const reach_top_bar_metrics &metrics = reach_top_bar_metrics_values;
                reach_rect_f32 overflow = layout->tray_overflow_button;
                reach_rect_f32 glyph = reach_top_bar_center_square(
                    overflow, overflow.height * metrics.tray_overflow_glyph_scale);
                reach_top_bar_push_vector_icon(out_commands, glyph,
                                               shadow_input.tray_popup_open
                                                   ? REACH_VECTOR_ICON_ARROW_UP
                                                   : REACH_VECTOR_ICON_ARROW_DOWN,
                                               adapted_theme.text.primary);
            }
            reach_top_bar_push_language(&shadow_input, out_commands);
            reach_top_bar_push_quick_settings(&shadow_input, out_commands);
            reach_rect_f32 idle_glyph = {};
            if (reach_top_bar_now_playing_idle_glyph_rect(
                    reach_top_bar_now_playing_subfeature(top_bar), input.dpi_scale, &idle_glyph))
            {
                reach_top_bar_push_vector_icon(out_commands, idle_glyph,
                                               REACH_VECTOR_ICON_MUSIC_NOTE,
                                               adapted_theme.text.secondary);
            }
            reach_render_command_buffer_end_group(out_commands);
        }
        if (result != REACH_OK)
        {
            return result;
        }
        size_t icon_slots = input.current_app_icon_id != 0 ? 1 : 0;
        if (layout->workspace_slot_count > icon_slots)
        {
            result = reach_top_bar_begin_shadow_source(out_commands, UINT64_C(0x10000000000) + 13,
                                                       bar_bounds, bar_bounds, &ctx->theme->shadow,
                                                       input.dpi_scale);
            if (result != REACH_OK)
            {
                return result;
            }
            reach_top_bar_push_workspace_squircles(&bare_input, out_commands, 1);
            reach_render_command_buffer_end_group(out_commands);
        }
        if (input.current_app_icon_id != 0 && layout->workspace_slot_count > 0 &&
            layout->active_workspace_slot < layout->workspace_slot_count &&
            layout->pills[REACH_TOP_BAR_PILL_CURRENT_APP].width > 0.0f)
        {
            reach_rect_f32 icon_rect = layout->workspace_slots[layout->active_workspace_slot];
            reach_shadow_pad icon_pad =
                reach_theme_shadow_pad(&ctx->theme->shadow, input.dpi_scale);
            reach_rect_f32 icon_bounds = {icon_rect.x - icon_pad.left, icon_rect.y - icon_pad.top,
                                          ceilf(icon_rect.width + icon_pad.left + icon_pad.right),
                                          ceilf(icon_rect.height + icon_pad.top + icon_pad.bottom)};
            result = reach_top_bar_begin_shadow_source(out_commands, UINT64_C(0x10000000000) + 11,
                                                       icon_bounds, icon_rect, &ctx->theme->shadow,
                                                       input.dpi_scale);
            if (result == REACH_OK)
            {
                reach_render_command icon = {};
                icon.type = REACH_RENDER_COMMAND_ICON;
                icon.rect = icon_rect;
                icon.icon_id = bare_input.current_app_icon_id;
                icon.color.a = 1.0f;
                reach_render_command_buffer_push(out_commands, &icon);
                reach_render_command_buffer_end_group(out_commands);
            }
            if (result != REACH_OK)
            {
                return result;
            }
        }
    }

    reach_top_bar_push_power_button(&bare_input, out_commands);
    {
        reach_render_group group = {};
        group.id = UINT64_C(0x10000000000) + 2;
        reach_render_command_buffer_begin_group(out_commands, &group);
        reach_top_bar_push_clock(&bare_input, out_commands);
        reach_render_command_buffer_end_group(out_commands);
    }
    reach_top_bar_push_workspaces(&bare_input, out_commands);
    reach_top_bar_push_tray(&bare_input, out_commands);
    {
        reach_render_group group = {};
        group.id = UINT64_C(0x10000000000) + 4;
        reach_render_command_buffer_begin_group(out_commands, &group);
        reach_top_bar_push_stats(&bare_input, out_commands);
        reach_render_command_buffer_end_group(out_commands);
    }
    if (!transparent_bare)
    {
        result = reach_top_bar_push_chip_background(&input, out_commands, layout->language_button);
        if (result != REACH_OK)
            return result;
    }
    {
        reach_render_group group = {};
        group.id = UINT64_C(0x10000000000) + 5;
        reach_render_command_buffer_begin_group(out_commands, &group);
        reach_top_bar_push_language(&bare_input, out_commands);
        reach_render_command_buffer_end_group(out_commands);
    }
    if (input.battery_valid)
    {
        result = reach_top_bar_push_chip_background(&input, out_commands, layout->battery_shell);
        if (result != REACH_OK)
            return result;
    }
    {
        reach_render_group group = {};
        group.id = UINT64_C(0x10000000000) + 6;
        reach_render_command_buffer_begin_group(out_commands, &group);
        reach_top_bar_push_battery(&input, out_commands);
        reach_render_command_buffer_end_group(out_commands);
    }
    if (!transparent_bare)
    {
        result =
            reach_top_bar_push_chip_background(&input, out_commands, layout->quick_settings_button);
        if (result != REACH_OK)
            return result;
    }
    {
        reach_render_group group = {};
        group.id = UINT64_C(0x10000000000) + 7;
        reach_render_command_buffer_begin_group(out_commands, &group);
        reach_top_bar_push_quick_settings(&bare_input, out_commands);
        reach_render_command_buffer_end_group(out_commands);
    }

    reach_top_bar_now_playing_render_context now_playing = {};
    now_playing.theme = ctx->theme;
    now_playing.idle_theme = transparent_bare ? &adapted_theme : ctx->theme;
    now_playing.dpi_scale = ctx->dpi_scale;
    now_playing.animate_text = ctx->retained_supported && !top_bar->state.visibility.target_hidden;
    now_playing.surface_chip_background =
        profile.chip_background == REACH_TOP_BAR_CHIP_SURFACE ? 1 : 0;
    const uint16_t *media_icon_ref =
        reach_top_bar_now_playing_icon_ref(reach_top_bar_now_playing_subfeature(top_bar));
    if (media_icon_ref != nullptr && media_icon_ref[0] != 0 &&
        reach_top_bar_icons(top_bar) != nullptr)
    {
        now_playing.app_icon_id = reach_icon_service_get_monochrome(
            reach_top_bar_icons(top_bar), media_icon_ref,
            reach_top_bar_now_playing_icon_size_px(input.dpi_scale));
    }
    result = reach_top_bar_now_playing_append_render_commands(
        reach_top_bar_now_playing_subfeature(top_bar), &now_playing, out_commands);
    if (result != REACH_OK)
    {
        return result;
    }

    return REACH_OK;
}
