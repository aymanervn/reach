#include "top_bar_internal.h"

#include "top_bar_common.h"
#include "top_bar_metrics.h"
#include "top_bar_now_playing.h"
#include "reach/features/common/icon_feedback.h"
#include "reach/features/common/ui_controls.h"

#include <math.h>
#include <stdio.h>
#include <string.h>
#include "reach/core/metrics.h"

static const uint64_t REACH_TOP_BAR_FEEDBACK_GROUP_ID = UINT64_C(0x4000000000000000);
static const uint64_t REACH_TOP_BAR_POWER_CLOCK_BG_ID = UINT64_C(0x4000000000000010);
static const uint64_t REACH_TOP_BAR_CURRENT_APP_BG_ID = UINT64_C(0x4000000000000018);
static const uint64_t REACH_TOP_BAR_RIGHT_PILL_BG_ID = UINT64_C(0x4000000000000020);
static const uint64_t REACH_TOP_BAR_UNIFIED_BG_ID = UINT64_C(0x4000000000000028);
static const uint64_t REACH_TOP_BAR_QS_BUTTON_BG_ID = UINT64_C(0x4000000000000038);
static const uint64_t REACH_TOP_BAR_BATTERY_BG_ID = UINT64_C(0x4000000000000040);
static const uint64_t REACH_TOP_BAR_LANGUAGE_BG_ID = UINT64_C(0x4000000000000048);
static const uint64_t REACH_TOP_BAR_TRAY_BG_ID = UINT64_C(0x4000000000000050);
static const uint64_t REACH_TOP_BAR_QS_LEFT_PARENT_ID = UINT64_C(0x4000000000000060);
static const uint64_t REACH_TOP_BAR_TRAY_PARENT_ID = UINT64_C(0x4000000000000061);
static const uint64_t REACH_TOP_BAR_QS_POS_PARENT_ID = UINT64_C(0x4000000000000062);
static const uint64_t REACH_TOP_BAR_TRAY_OVERFLOW_GROUP_ID = UINT64_C(0x4000000000000063);
static const uint64_t REACH_TOP_BAR_SHADOW_QS_LEFT_ID = UINT64_C(0x4000000000000070);
static const uint64_t REACH_TOP_BAR_SHADOW_TRAY_ID = UINT64_C(0x4000000000000071);
static const uint64_t REACH_TOP_BAR_SHADOW_QS_POS_ID = UINT64_C(0x4000000000000072);
static const uint64_t REACH_TOP_BAR_SHADOW_QS_CLIP_ID = UINT64_C(0x4000000000000073);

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
    reach_motion workspace_offset[REACH_MAX_WORKSPACES];
    reach_motion workspace_reveal[REACH_MAX_WORKSPACES];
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
    reach_copy_utf16(command.text, 260, text != nullptr ? text : (const uint16_t *)u"");
    reach_render_command_buffer_push(commands, &command);
}

static reach_rect_f32 reach_top_bar_rect_union(reach_rect_f32 left, reach_rect_f32 right)
{
    return reach_top_bar_rect(left.x, left.y, right.x + right.width - left.x, left.height);
}

static reach_rect_motion reach_top_bar_fixed_rect_motion(reach_rect_f32 rect)
{
    reach_rect_motion motion = {};
    reach_motion_set(&motion.x, rect.x);
    reach_motion_set(&motion.y, rect.y);
    reach_motion_set(&motion.width, rect.width);
    reach_motion_set(&motion.height, rect.height);
    return motion;
}

static reach_result reach_top_bar_push_pill_motion_background(const reach_theme *theme,
                                                              reach_render_command_buffer *commands,
                                                              const reach_rect_motion *bounds,
                                                              float pill_height, float dpi_scale,
                                                              int32_t border, int32_t glass,
                                                              uint64_t first_id, uint64_t parent_id)
{
    if (pill_height <= 0.0f)
    {
        return REACH_OK;
    }
    reach_glass active_glass = glass ? theme->glass : reach_glass{};
    return reach_ui_motion_background_render(commands, bounds, pill_height * 0.5f,
                                             border ? reach_border_thickness(dpi_scale) : 0.0f,
                                             theme->surface.base, theme->border, &theme->shadow,
                                             dpi_scale, first_id, parent_id, active_glass);
}

static reach_result reach_top_bar_push_chip_background(const reach_top_bar_render_input *input,
                                                       reach_render_command_buffer *commands,
                                                       reach_rect_f32 rect, uint64_t first_id,
                                                       uint64_t parent_id)
{
    if (rect.width <= 0.0f || rect.height <= 0.0f)
    {
        return REACH_OK;
    }
    if (input->chip_background == REACH_TOP_BAR_CHIP_SURFACE)
    {
        reach_rect_motion bounds = reach_top_bar_fixed_rect_motion(rect);
        return reach_top_bar_push_pill_motion_background(input->theme, commands, &bounds,
                                                         rect.height, input->dpi_scale, 1, 0,
                                                         first_id, parent_id);
    }
    if (parent_id != 0)
    {
        reach_render_group group = {};
        group.id = first_id;
        group.parent_id = parent_id;
        group.bounds = rect;
        reach_result result = reach_render_command_buffer_begin_group(commands, &group);
        if (result == REACH_OK)
        {
            reach_top_bar_push_rect(commands, rect, input->theme->fill.secondary,
                                    rect.height * 0.5f);
            reach_render_command_buffer_end_group(commands);
        }
        return result;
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
                                                       reach_color color, uint64_t parent_id)
{
    if (input->click_feedback_index != feedback_slot)
        return;
    reach_render_command_buffer_end_group(commands);
    color.a = 1.0f;
    reach_render_group placement = {};
    if (parent_id != 0)
    {
        placement.parent_id = parent_id;
        placement.bounds = button;
        reach_motion_set(&placement.scale, 1.0f);
    }
    (void)reach_ui_feedback_render(commands, REACH_TOP_BAR_FEEDBACK_GROUP_ID, button,
                                   button.height * 0.5f, color, input->click_feedback,
                                   parent_id != 0 ? &placement : nullptr);
}

static void reach_top_bar_push_button_feedback(const reach_top_bar_render_input *input,
                                               reach_render_command_buffer *commands,
                                               reach_rect_f32 button, size_t feedback_slot,
                                               uint64_t parent_id)
{
    reach_top_bar_push_button_feedback_colored(input, commands, button, feedback_slot,
                                               input->theme->surface.item, parent_id);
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

static const uint64_t REACH_TOP_BAR_WORKSPACE_GROUP_ID = UINT64_C(0x10000000000) + 0x100;
static const uint64_t REACH_TOP_BAR_WORKSPACE_SHADOW_GROUP_ID = UINT64_C(0x10000000000) + 0x200;
static const uint64_t REACH_TOP_BAR_WORKSPACE_PRESS_GROUP_OFFSET = 0x80;
static_assert(REACH_MAX_WORKSPACES <= REACH_TOP_BAR_WORKSPACE_PRESS_GROUP_OFFSET,
              "workspace group ids stay disjoint");

static reach_result reach_top_bar_push_shadow_caster(reach_render_command_buffer *commands,
                                                     uint64_t id, reach_rect_f32 bounds,
                                                     const reach_shadow *shadow, float dpi_scale)
{
    reach_render_group caster = {};
    caster.id = id;
    caster.bounds = bounds;
    caster.has_shadow = 1;
    caster.shadow = *shadow;
    caster.shadow.offset_x *= dpi_scale;
    caster.shadow.offset_y *= dpi_scale;
    caster.shadow.blur *= dpi_scale;
    reach_result result = reach_render_command_buffer_begin_group(commands, &caster);
    reach_render_command_buffer_end_group(commands);
    return result;
}

static reach_rect_f32 reach_top_bar_workspace_shadow_bounds(const reach_top_bar_layout *layout,
                                                            const reach_shadow *shadow,
                                                            float dpi_scale)
{
    reach_rect_f32 first = layout->workspace_slots[0];
    reach_rect_f32 last = layout->workspace_slots[layout->workspace_slot_count - 1];
    reach_shadow_pad pad = reach_theme_shadow_pad(shadow, dpi_scale);
    float travel = first.width * 2.0f;
    float left = floorf(first.x - pad.left - travel);
    float top = floorf(first.y - pad.top);
    return {left, top, ceilf(last.x + last.width + pad.right + travel) - left,
            ceilf(first.y + first.height + pad.bottom) - top};
}

static void reach_top_bar_push_workspace(const reach_top_bar_render_input *input,
                                         reach_render_command_buffer *commands, size_t index,
                                         uint64_t first_id, uint64_t parent_id)
{
    const reach_top_bar_metrics &metrics = reach_top_bar_metrics_values;
    const reach_top_bar_layout *layout = input->layout;
    reach_rect_f32 slot = layout->workspace_slots[index];
    if (slot.width <= 0.0f || slot.height <= 0.0f)
    {
        return;
    }
    const uint64_t id = first_id + index;
    const float half_x = slot.width * 0.5f;
    const float half_y = slot.height * 0.5f;
    const reach_rect_f32 local = {0.0f, 0.0f, slot.width, slot.height};

    reach_render_group placement = {};
    placement.id = id;
    placement.parent_id = parent_id;
    placement.bounds = local;
    placement.x = reach_motion_affine(&input->workspace_offset[index], 1.0f, slot.x + half_x);
    reach_motion_set(&placement.y, slot.y + half_y);
    placement.scale = input->workspace_reveal[index];
    placement.scale_y = placement.scale;
    placement.opacity = input->workspace_reveal[index];
    reach_result result = reach_render_command_buffer_begin_group(commands, &placement);
    reach_render_command_buffer_end_group(commands);
    if (result != REACH_OK)
    {
        return;
    }

    reach_render_group press = {};
    press.id = id + REACH_TOP_BAR_WORKSPACE_PRESS_GROUP_OFFSET;
    press.parent_id = placement.id;
    press.bounds = local;
    press.scale = input->workspace_motion[index];
    if (press.scale.generation == 0)
    {
        reach_motion_set(&press.scale, 1.0f);
    }
    press.x = reach_motion_affine(&press.scale, -half_x, 0.0f);
    press.y = reach_motion_affine(&press.scale, -half_y, 0.0f);
    if (reach_render_command_buffer_begin_group(commands, &press) != REACH_OK)
    {
        return;
    }
    int32_t active = index == layout->active_workspace_slot;
    if (active && input->current_app_icon_id != 0)
    {
        reach_render_command icon = {};
        icon.type = REACH_RENDER_COMMAND_ICON;
        icon.rect = local;
        icon.icon_id = input->current_app_icon_id;
        icon.color.a = 1.0f;
        reach_render_command_buffer_push(commands, &icon);
    }
    else
    {
        reach_rect_f32 squircle = reach_top_bar_workspace_squircle(metrics, local);
        reach_top_bar_push_rect(commands, squircle,
                                active ? input->theme->accent.fill
                                       : reach_top_bar_workspace_inactive_color(input),
                                reach_top_bar_workspace_squircle_radius(metrics, squircle));
    }
    reach_render_command_buffer_end_group(commands);
}

static int32_t reach_top_bar_workspaces_visible(const reach_top_bar_layout *layout)
{
    return layout->pills[REACH_TOP_BAR_PILL_CURRENT_APP].width > 0.0f &&
           layout->workspace_slot_count > 0;
}

static reach_result reach_top_bar_push_workspace_shadows(const reach_top_bar_render_input *input,
                                                         reach_render_command_buffer *commands)
{
    const reach_top_bar_layout *layout = input->layout;
    if (!reach_top_bar_workspaces_visible(layout))
    {
        return REACH_OK;
    }
    const reach_shadow *shadow = &input->theme->shadow;
    const uint64_t caster = UINT64_C(0x10000000000) + 11;
    reach_result result = reach_top_bar_push_shadow_caster(
        commands, caster, reach_top_bar_workspace_shadow_bounds(layout, shadow, input->dpi_scale),
        shadow, input->dpi_scale);
    for (size_t index = 0; result == REACH_OK && index < layout->workspace_slot_count; ++index)
    {
        reach_top_bar_push_workspace(input, commands, index,
                                     REACH_TOP_BAR_WORKSPACE_SHADOW_GROUP_ID, caster);
    }
    return result;
}

static void reach_top_bar_push_workspaces(const reach_top_bar_render_input *input,
                                          reach_render_command_buffer *commands)
{
    const reach_top_bar_layout *layout = input->layout;
    for (size_t index = 0;
         reach_top_bar_workspaces_visible(layout) && index < layout->workspace_slot_count; ++index)
    {
        reach_top_bar_push_workspace(input, commands, index, REACH_TOP_BAR_WORKSPACE_GROUP_ID, 0);
    }
}

static void reach_top_bar_push_tray_item(const reach_top_bar_render_input *input,
                                         reach_render_command_buffer *commands, size_t index,
                                         uint64_t tray_parent_id)
{
    const reach_top_bar_metrics &metrics = reach_top_bar_metrics_values;
    reach_rect_f32 slot = input->layout->tray_icons[index];
    reach_render_group group = {};
    group.id = input->tray_items[index].id;
    group.parent_id = tray_parent_id;
    group.bounds = slot;
    group.x = input->tray_motion[index];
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
                                    reach_render_command_buffer *commands, uint64_t tray_parent_id)
{
    const reach_top_bar_metrics &metrics = reach_top_bar_metrics_values;
    const reach_top_bar_layout *layout = input->layout;

    if (layout->tray_background.width > 0.0f && !input->transparent_bare)
    {
        (void)reach_top_bar_push_chip_background(input, commands, layout->tray_background,
                                                 REACH_TOP_BAR_TRAY_BG_ID, tray_parent_id);
    }

    for (size_t index = 0; index < layout->tray_icon_count && index < input->tray_item_count;
         ++index)
    {
        if (index != input->tray_dragged_index)
        {
            reach_top_bar_push_tray_item(input, commands, index, tray_parent_id);
        }
    }

    if (input->tray_dragged_index < layout->tray_icon_count &&
        input->tray_dragged_index < input->tray_item_count)
    {
        reach_top_bar_push_tray_item(input, commands, input->tray_dragged_index, tray_parent_id);
    }

    if (!input->tray_overflow || layout->tray_overflow_button.width <= 0.0f)
    {
        return;
    }

    reach_rect_f32 overflow = layout->tray_overflow_button;
    reach_rect_f32 glyph =
        reach_top_bar_center_square(overflow, overflow.height * metrics.tray_overflow_glyph_scale);
    const int32_t feedback = input->click_feedback_index == REACH_TOP_BAR_FEEDBACK_TRAY_OVERFLOW &&
                             input->click_feedback != nullptr;
    reach_render_group overflow_group = {};
    overflow_group.id = REACH_TOP_BAR_TRAY_OVERFLOW_GROUP_ID;
    overflow_group.parent_id = tray_parent_id;
    overflow_group.bounds = glyph;
    if (feedback)
    {
        reach_ui_color_feedback_apply(&overflow_group, input->theme->text.primary,
                                      input->theme->surface.item, input->click_feedback);
        reach_motion_set(&overflow_group.opacity, 1.0f);
        reach_motion_set(&overflow_group.scale, 1.0f);
    }
    reach_render_command_buffer_begin_group(commands, &overflow_group);
    reach_top_bar_push_vector_icon(commands, glyph,
                                   input->tray_popup_open ? REACH_VECTOR_ICON_ARROW_UP
                                                          : REACH_VECTOR_ICON_ARROW_DOWN,
                                   feedback ? reach_color{1, 1, 1, 1} : input->theme->text.primary);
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

    reach_top_bar_push_stat(input, commands, layout->stats_cpu, (const uint16_t *)u"CPU",
                            input->stats_label_advances[0], input->stats_cpu_text);
    reach_top_bar_push_stat(input, commands, layout->stats_memory, (const uint16_t *)u"RAM",
                            input->stats_label_advances[1], input->stats_memory_text);
    reach_top_bar_push_stat(input, commands, layout->stats_download, (const uint16_t *)u"\u2193",
                            input->stats_label_advances[2], input->stats_download_text);
    reach_top_bar_push_stat(input, commands, layout->stats_upload, (const uint16_t *)u"\u2191",
                            input->stats_label_advances[3], input->stats_upload_text);
}

static void reach_top_bar_push_language(const reach_top_bar_render_input *input,
                                        reach_render_command_buffer *commands,
                                        uint64_t feedback_parent_id)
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
                                       REACH_TOP_BAR_FEEDBACK_LANGUAGE_BUTTON, feedback_parent_id);
}

static void reach_top_bar_push_battery(const reach_top_bar_render_input *input,
                                       reach_render_command_buffer *commands,
                                       uint64_t feedback_parent_id)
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

    reach_rect_f32 fill_bounds = input->chip_background == REACH_TOP_BAR_CHIP_SURFACE
                                     ? reach_border_content_rect(input->dpi_scale, shell)
                                     : shell;
    float fill_radius = fill_bounds.height * 0.5f;

    reach_color fill_color = theme->status_fill.success;
    if (input->battery_charging)
    {
        fill_color = theme->status_fill.info;
    }
    else if ((float)percent <= metrics.battery_low_percent)
    {
        fill_color = theme->status_fill.error;
    }
    else if (input->battery_saver_on)
    {
        fill_color = theme->status_fill.warning;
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
                                       REACH_TOP_BAR_FEEDBACK_BATTERY_BUTTON, feedback_parent_id);
}

static reach_color reach_top_bar_status_glyph_color(const reach_top_bar_render_input *input,
                                                    int32_t active)
{
    return active ? input->theme->accent.text : input->theme->text.primary;
}

static void reach_top_bar_push_quick_settings(const reach_top_bar_render_input *input,
                                              reach_render_command_buffer *commands,
                                              uint64_t feedback_parent_id)
{
    const reach_top_bar_metrics &metrics = reach_top_bar_metrics_values;
    const reach_top_bar_layout *layout = input->layout;
    reach_rect_f32 button = layout->quick_settings_button;
    if (button.width <= 0.0f)
    {
        return;
    }

    reach_color network_color = reach_top_bar_status_glyph_color(input, input->network_connected);
    reach_top_bar_push_vector_icon(commands, layout->network_icon, input->network_icon_id,
                                   network_color);
    if (layout->network_label.width > 0.0f)
    {
        reach_top_bar_push_text(commands, layout->network_label, input->network_name,
                                metrics.network_name_text_size * input->dpi_scale,
                                metrics.network_name_text_weight, REACH_TEXT_ALIGNMENT_LEADING,
                                network_color);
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
    reach_top_bar_push_button_feedback(
        input, commands, button, REACH_TOP_BAR_FEEDBACK_QUICK_SETTINGS_BUTTON, feedback_parent_id);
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
    const reach_top_bar_gpu_motion *gpu = &top_bar->gpu;
    const int32_t gpu_ok = gpu->any_active && !gpu->cpu_fallback;
    reach_top_bar_style_profile profile = reach_top_bar_style_profile_for(state->style);

    if (profile.background == REACH_TOP_BAR_BACKGROUND_UNIFIED)
    {
        reach_rect_f32 unified = reach_top_bar_background_bounds(top_bar);
        reach_rect_motion unified_motion = reach_top_bar_fixed_rect_motion(unified);
        result = reach_top_bar_push_pill_motion_background(
            ctx->theme, out_commands, &unified_motion, unified.height, ctx->dpi_scale,
            profile.border, 1, REACH_TOP_BAR_UNIFIED_BG_ID, 0);
        if (result != REACH_OK)
        {
            return result;
        }
    }
    else if (profile.background == REACH_TOP_BAR_BACKGROUND_SPLIT)
    {
        const uint64_t pill_bg_ids[REACH_TOP_BAR_PILL_COUNT] = {REACH_TOP_BAR_POWER_CLOCK_BG_ID,
                                                                REACH_TOP_BAR_CURRENT_APP_BG_ID, 0,
                                                                REACH_TOP_BAR_RIGHT_PILL_BG_ID};
        for (size_t index = 0; index < REACH_TOP_BAR_PILL_COUNT; ++index)
        {
            if (!layout->pill_visible[index] || index == REACH_TOP_BAR_PILL_TRAY)
            {
                continue;
            }
            reach_rect_f32 pill = reach_top_bar_render_pill(layout, index);
            reach_rect_motion pill_motion = reach_top_bar_fixed_rect_motion(pill);
            if (gpu_ok && index == REACH_TOP_BAR_PILL_POWER_CLOCK && gpu->power_clock_active)
            {
                pill_motion = gpu->power_clock_pill;
            }
            else if (gpu_ok && index == REACH_TOP_BAR_PILL_CURRENT_APP && gpu->current_app_active)
            {
                pill_motion = gpu->current_app_pill;
            }
            else if (gpu_ok && index == REACH_TOP_BAR_PILL_QUICK_SETTINGS && gpu->right_active)
            {
                pill_motion = gpu->right_pill;
            }
            result = reach_top_bar_push_pill_motion_background(
                ctx->theme, out_commands, &pill_motion, pill.height, ctx->dpi_scale, profile.border,
                1, pill_bg_ids[index], 0);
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
        uint64_t key = state->tray_items[index].id;
        input.tray_motion[index] =
            reach_reorder_offset(&top_bar->tray_slides[index], &top_bar->tray_drag, key,
                                 state->layout.tray_icons[index].x);
    }
    size_t workspace_motion_count = layout->workspace_slot_count < REACH_MAX_WORKSPACES
                                        ? layout->workspace_slot_count
                                        : REACH_MAX_WORKSPACES;
    for (size_t index = 0; index < workspace_motion_count; ++index)
    {
        input.workspace_motion[index] = top_bar->workspace_scale[index];
        input.workspace_offset[index] =
            reach_reorder_offset(&top_bar->workspace_slides[index], nullptr,
                                 layout->workspace_ids[index], layout->workspace_slots[index].x);
        input.workspace_reveal[index] =
            reach_reorder_open_reveal(&top_bar->workspace_openings[index]);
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
        input.current_app_icon_id = reach_icon_service_lookup(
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

    const int32_t qs_animating = gpu_ok && gpu->qs_active;
    const int32_t tray_animating = gpu_ok && gpu->right_active;
    const reach_rect_f32 bar_local = {0.0f, 0.0f, fmaxf(1.0f, layout->bounds.width),
                                      fmaxf(1.0f, layout->bounds.height)};

    reach_top_bar_render_input bare_input = input;
    if (transparent_bare)
    {
        bare_input.theme = &adapted_theme;
        reach_rect_f32 bar_bounds = reach_top_bar_background_bounds(top_bar);
        const uint64_t text_caster = UINT64_C(0x10000000000) + 9;
        result =
            reach_top_bar_push_shadow_caster(out_commands, text_caster, bar_bounds,
                                             &adapted_theme.top_bar_text_shadow, input.dpi_scale);
        reach_top_bar_render_input shadow_input = bare_input;
        shadow_input.click_feedback_index = SIZE_MAX;
        if (result == REACH_OK)
        {
            reach_render_group source = {};
            source.id = text_caster + 1;
            source.parent_id = text_caster;
            source.bounds = bar_bounds;
            result = reach_render_command_buffer_begin_group(out_commands, &source);
            if (result == REACH_OK)
            {
                reach_top_bar_push_power_button(&shadow_input, out_commands);
                reach_top_bar_push_clock(&shadow_input, out_commands);
                if (!qs_animating)
                {
                    reach_top_bar_push_stats(&shadow_input, out_commands);
                    reach_top_bar_push_language(&shadow_input, out_commands, 0);
                    reach_top_bar_push_quick_settings(&shadow_input, out_commands, 0);
                }
                if (!tray_animating && shadow_input.tray_overflow &&
                    layout->tray_overflow_button.width > 0.0f)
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
                reach_rect_f32 idle_glyph = {};
                if ((!gpu_ok || !gpu->power_clock_active) &&
                    reach_top_bar_now_playing_idle_glyph_rect(
                        reach_top_bar_now_playing_subfeature(top_bar), input.dpi_scale,
                        &idle_glyph))
                {
                    reach_top_bar_push_vector_icon(out_commands, idle_glyph,
                                                   REACH_VECTOR_ICON_MUSIC_NOTE,
                                                   adapted_theme.text.secondary);
                }
                reach_render_command_buffer_end_group(out_commands);
            }
        }
        if (result == REACH_OK && qs_animating)
        {
            reach_render_group qs_left = {};
            qs_left.id = REACH_TOP_BAR_SHADOW_QS_LEFT_ID;
            qs_left.parent_id = text_caster;
            qs_left.bounds = bar_bounds;
            qs_left.x = gpu->qs_left_dx;
            result = reach_render_command_buffer_begin_group(out_commands, &qs_left);
            if (result == REACH_OK)
            {
                reach_top_bar_push_stats(&shadow_input, out_commands);
                reach_top_bar_push_language(&shadow_input, out_commands, 0);
                reach_render_command_buffer_end_group(out_commands);
            }
            if (result == REACH_OK && layout->quick_settings_button.width > 0.0f)
            {
                reach_render_group qs_pos = {};
                qs_pos.id = REACH_TOP_BAR_SHADOW_QS_POS_ID;
                qs_pos.parent_id = text_caster;
                qs_pos.bounds = bar_bounds;
                qs_pos.x = gpu->qs_left_dx;
                result = reach_render_command_buffer_begin_group(out_commands, &qs_pos);
                reach_render_command_buffer_end_group(out_commands);
                if (result == REACH_OK)
                {
                    reach_rect_f32 clip = layout->quick_settings_button;
                    clip.width = gpu->qs_content_width;
                    reach_render_group qs_clip = {};
                    qs_clip.id = REACH_TOP_BAR_SHADOW_QS_CLIP_ID;
                    qs_clip.parent_id = qs_pos.id;
                    qs_clip.bounds = clip;
                    qs_clip.has_clip = 1;
                    qs_clip.clip = clip;
                    qs_clip.clip_insets[REACH_RENDER_CLIP_RIGHT] =
                        reach_motion_affine(&gpu->qs_button_bounds.width, -1.0f, clip.width);
                    result = reach_render_command_buffer_begin_group(out_commands, &qs_clip);
                    if (result == REACH_OK)
                    {
                        reach_top_bar_push_quick_settings(&shadow_input, out_commands, 0);
                        reach_render_command_buffer_end_group(out_commands);
                    }
                }
            }
        }
        if (result == REACH_OK && tray_animating && shadow_input.tray_overflow &&
            layout->tray_overflow_button.width > 0.0f)
        {
            const reach_top_bar_metrics &metrics = reach_top_bar_metrics_values;
            reach_rect_f32 overflow = layout->tray_overflow_button;
            reach_rect_f32 glyph = reach_top_bar_center_square(
                overflow, overflow.height * metrics.tray_overflow_glyph_scale);
            reach_render_group tray_shadow = {};
            tray_shadow.id = REACH_TOP_BAR_SHADOW_TRAY_ID;
            tray_shadow.parent_id = text_caster;
            tray_shadow.bounds = glyph;
            tray_shadow.x = gpu->tray_dx;
            result = reach_render_command_buffer_begin_group(out_commands, &tray_shadow);
            if (result == REACH_OK)
            {
                reach_top_bar_push_vector_icon(out_commands, glyph,
                                               shadow_input.tray_popup_open
                                                   ? REACH_VECTOR_ICON_ARROW_UP
                                                   : REACH_VECTOR_ICON_ARROW_DOWN,
                                               adapted_theme.text.primary);
                reach_render_command_buffer_end_group(out_commands);
            }
        }
        if (result != REACH_OK)
        {
            return result;
        }
        result = reach_top_bar_push_workspace_shadows(&bare_input, out_commands);
        if (result != REACH_OK)
        {
            return result;
        }
    }

    uint64_t qs_left_parent_id = 0;
    if (qs_animating)
    {
        reach_render_group parent = {};
        parent.id = REACH_TOP_BAR_QS_LEFT_PARENT_ID;
        parent.bounds = bar_local;
        parent.x = gpu->qs_left_dx;
        result = reach_render_command_buffer_begin_group(out_commands, &parent);
        reach_render_command_buffer_end_group(out_commands);
        if (result != REACH_OK)
            return result;
        qs_left_parent_id = parent.id;
    }

    uint64_t tray_parent_id = 0;
    if (tray_animating)
    {
        reach_render_group parent = {};
        parent.id = REACH_TOP_BAR_TRAY_PARENT_ID;
        parent.bounds = bar_local;
        parent.x = gpu->tray_dx;
        result = reach_render_command_buffer_begin_group(out_commands, &parent);
        reach_render_command_buffer_end_group(out_commands);
        if (result != REACH_OK)
            return result;
        tray_parent_id = parent.id;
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
    reach_top_bar_push_tray(&bare_input, out_commands, tray_parent_id);
    {
        reach_render_group group = {};
        group.id = UINT64_C(0x10000000000) + 4;
        group.parent_id = qs_left_parent_id;
        reach_render_command_buffer_begin_group(out_commands, &group);
        reach_top_bar_push_stats(&bare_input, out_commands);
        reach_render_command_buffer_end_group(out_commands);
    }
    if (!transparent_bare)
    {
        result =
            reach_top_bar_push_chip_background(&input, out_commands, layout->language_button,
                                               REACH_TOP_BAR_LANGUAGE_BG_ID, qs_left_parent_id);
        if (result != REACH_OK)
            return result;
    }
    {
        reach_render_group group = {};
        group.id = UINT64_C(0x10000000000) + 5;
        group.parent_id = qs_left_parent_id;
        reach_render_command_buffer_begin_group(out_commands, &group);
        reach_top_bar_push_language(&bare_input, out_commands, qs_left_parent_id);
        reach_render_command_buffer_end_group(out_commands);
    }
    if (input.battery_valid)
    {
        result = reach_top_bar_push_chip_background(&input, out_commands, layout->battery_shell,
                                                    REACH_TOP_BAR_BATTERY_BG_ID, qs_left_parent_id);
        if (result != REACH_OK)
            return result;
    }
    {
        reach_render_group group = {};
        group.id = UINT64_C(0x10000000000) + 6;
        group.parent_id = qs_left_parent_id;
        reach_render_command_buffer_begin_group(out_commands, &group);
        reach_top_bar_push_battery(&input, out_commands, qs_left_parent_id);
        reach_render_command_buffer_end_group(out_commands);
    }
    if (!transparent_bare && layout->quick_settings_button.width > 0.0f)
    {
        if (qs_animating)
        {
            reach_render_group source = {};
            source.id = REACH_TOP_BAR_QS_BUTTON_BG_ID;
            source.bounds = {0.0f, 0.0f, ceilf(fmaxf(1.0f, gpu->qs_content_width)),
                             ceilf(fmaxf(1.0f, layout->quick_settings_button.height))};
            result = reach_render_push_rect_motion(out_commands, &source, &gpu->qs_button_bounds,
                                                   layout->quick_settings_button.height * 0.5f,
                                                   input.theme->fill.secondary);
        }
        else
        {
            result = reach_top_bar_push_chip_background(&input, out_commands,
                                                        layout->quick_settings_button,
                                                        REACH_TOP_BAR_QS_BUTTON_BG_ID, 0);
        }
        if (result != REACH_OK)
            return result;
    }
    {
        uint64_t qs_parent_id = 0;
        if (qs_animating && layout->quick_settings_button.width > 0.0f)
        {
            reach_render_group pos = {};
            pos.id = REACH_TOP_BAR_QS_POS_PARENT_ID;
            pos.bounds = bar_local;
            pos.x = gpu->qs_left_dx;
            result = reach_render_command_buffer_begin_group(out_commands, &pos);
            reach_render_command_buffer_end_group(out_commands);
            if (result != REACH_OK)
                return result;
            qs_parent_id = pos.id;
        }
        reach_render_group group = {};
        group.id = UINT64_C(0x10000000000) + 7;
        group.parent_id = qs_parent_id;
        if (qs_animating && layout->quick_settings_button.width > 0.0f)
        {
            reach_rect_f32 clip = layout->quick_settings_button;
            clip.width = gpu->qs_content_width;
            group.bounds = clip;
            group.has_clip = 1;
            group.clip = clip;
            group.clip_insets[REACH_RENDER_CLIP_RIGHT] =
                reach_motion_affine(&gpu->qs_button_bounds.width, -1.0f, clip.width);
        }
        reach_render_command_buffer_begin_group(out_commands, &group);
        reach_top_bar_push_quick_settings(&bare_input, out_commands, qs_parent_id);
        reach_render_command_buffer_end_group(out_commands);
    }

    reach_top_bar_now_playing_render_context now_playing = {};
    now_playing.theme = ctx->theme;
    now_playing.idle_theme = transparent_bare ? &adapted_theme : ctx->theme;
    now_playing.dpi_scale = ctx->dpi_scale;
    now_playing.animate_text = ctx->retained_supported && !top_bar->state.visibility.target_hidden;
    now_playing.surface_chip_background =
        profile.chip_background == REACH_TOP_BAR_CHIP_SURFACE ? 1 : 0;
    if (gpu_ok && gpu->power_clock_active)
    {
        now_playing.has_width_motion = 1;
        now_playing.width_bounds = gpu->now_playing_bounds;
    }
    const uint16_t *media_icon_ref =
        reach_top_bar_now_playing_icon_ref(reach_top_bar_now_playing_subfeature(top_bar));
    if (media_icon_ref != nullptr && media_icon_ref[0] != 0 &&
        reach_top_bar_icons(top_bar) != nullptr)
    {
        now_playing.app_icon_id = reach_icon_service_lookup_monochrome(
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
