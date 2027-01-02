#include "top_bar_internal.h"

#include "top_bar_common.h"
#include "top_bar_metrics.h"
#include "top_bar_now_playing.h"
#include "reach/features/common/ui_controls.h"

#include <math.h>
#include <stdio.h>
#include <string.h>
#include "reach/core/metrics.h"

static const uint64_t REACH_TOP_BAR_POWER_CLOCK_BG_ID = UINT64_C(0x4000000000000010);
static const uint64_t REACH_TOP_BAR_CURRENT_APP_BG_ID = UINT64_C(0x4000000000000018);
static const uint64_t REACH_TOP_BAR_RIGHT_PILL_BG_ID = UINT64_C(0x4000000000000020);
static const uint64_t REACH_TOP_BAR_UNIFIED_BG_ID = UINT64_C(0x4000000000000028);
static const uint64_t REACH_TOP_BAR_BATTERY_BG_ID = UINT64_C(0x4000000000000040);
static const uint64_t REACH_TOP_BAR_QS_LEFT_PARENT_ID = UINT64_C(0x4000000000000060);
static const uint64_t REACH_TOP_BAR_TRAY_PARENT_ID = UINT64_C(0x4000000000000061);
static const uint64_t REACH_TOP_BAR_QS_POS_PARENT_ID = UINT64_C(0x4000000000000062);
static const uint64_t REACH_TOP_BAR_TRAY_OVERFLOW_GROUP_ID = UINT64_C(0x4000000000000063);
static const uint64_t REACH_TOP_BAR_SHADOW_QS_LEFT_ID = UINT64_C(0x4000000000000070);
static const uint64_t REACH_TOP_BAR_SHADOW_TRAY_ID = UINT64_C(0x4000000000000071);
static const uint64_t REACH_TOP_BAR_SHADOW_QS_POS_ID = UINT64_C(0x4000000000000072);
static const uint64_t REACH_TOP_BAR_SHADOW_QS_CLIP_ID = UINT64_C(0x4000000000000073);
static const uint64_t REACH_TOP_BAR_SHADE_GROUP_ID = UINT64_C(0x4000000000000080);
static const uint64_t REACH_TOP_BAR_BUTTON_BACKGROUND_GROUP_ID = UINT64_C(0x4000000000000100);
static const uint64_t REACH_TOP_BAR_QS_BUTTON_BG_MOTION_ID = UINT64_C(0x4000000000000200);

typedef struct reach_top_bar_render_input
{
    const reach_theme *theme;
    const reach_top_bar_layout *layout;
    const uint16_t *time_text;
    const uint16_t *date_text;
    float dpi_scale;
    uint64_t current_app_icon_id;
    int32_t current_app_icon_pending;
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
    const uint16_t *stats_cpu_text;
    const uint16_t *stats_memory_text;
    const uint16_t *stats_download_text;
    const uint16_t *stats_upload_text;
    float stats_label_advances[REACH_TOP_BAR_STATS_SLOT_COUNT];
    int32_t transparent_bare;
    int32_t battery_valid;
    int32_t battery_percent;
    int32_t battery_saver_on;
    int32_t battery_charging;
    int32_t notifications_missed;
    int32_t do_not_disturb;
    size_t click_feedback_index;
    const reach_motion *click_feedback;
    const reach_motion *menu_backgrounds;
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

static reach_rect_f32 reach_top_bar_render_pill(const reach_top_bar_layout *layout, size_t index)
{
    return index == REACH_TOP_BAR_PILL_QUICK_SETTINGS &&
                   layout->pill_visible[REACH_TOP_BAR_PILL_TRAY]
               ? reach_top_bar_rect_union(layout->pills[REACH_TOP_BAR_PILL_TRAY],
                                          layout->pills[index])
               : layout->pills[index];
}

static reach_result reach_top_bar_push_group_background(const reach_theme *theme,
                                                        const reach_top_bar_style_profile &profile,
                                                        reach_render_command_buffer *commands,
                                                        const reach_rect_motion *bounds,
                                                        float pill_height, float dpi_scale,
                                                        uint64_t first_id, uint64_t parent_id)
{
    if (pill_height <= 0.0f)
    {
        return REACH_OK;
    }
    reach_color background = profile.background == REACH_TOP_BAR_BACKGROUND_TRANSPARENT
                                 ? reach_color{}
                                 : theme->surface.base;
    float border = profile.border ? reach_border_thickness(dpi_scale) : 0.0f;
    const reach_shadow *shadow =
        profile.background == REACH_TOP_BAR_BACKGROUND_TRANSPARENT ? nullptr : &theme->shadow;
    reach_glass glass = profile.glass ? theme->glass : reach_glass{};
    if (background.a <= 0.0f && border <= 0.0f && shadow == nullptr)
    {
        return REACH_OK;
    }
    return reach_ui_motion_background_render(commands, bounds, pill_height * 0.5f, border,
                                             background, theme->border, shadow, dpi_scale, first_id,
                                             parent_id, glass);
}

static reach_result reach_top_bar_push_battery_track(const reach_theme *theme,
                                                     int32_t transparent_bare,
                                                     reach_render_command_buffer *commands,
                                                     reach_rect_f32 rect, float dpi_scale,
                                                     uint64_t first_id, uint64_t parent_id)
{
    if (rect.width <= 0.0f || rect.height <= 0.0f)
    {
        return REACH_OK;
    }
    if (transparent_bare)
    {
        reach_rect_motion bounds = reach_top_bar_fixed_rect_motion(rect);
        return reach_ui_motion_background_render(commands, &bounds, rect.height * 0.5f,
                                                 reach_border_thickness(dpi_scale),
                                                 theme->surface.base, theme->border, &theme->shadow,
                                                 dpi_scale, first_id, parent_id, reach_glass{});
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
            reach_top_bar_push_rect(commands, rect, theme->fill.primary, rect.height * 0.5f);
            reach_render_command_buffer_end_group(commands);
        }
        return result;
    }
    reach_top_bar_push_rect(commands, rect, theme->fill.primary, rect.height * 0.5f);
    return REACH_OK;
}

static const reach_theme *reach_top_bar_effective_theme(const reach_top_bar *top_bar,
                                                        const reach_theme *theme,
                                                        reach_theme *storage)
{
    if (top_bar == nullptr || theme == nullptr || storage == nullptr)
    {
        return theme;
    }
    const reach_top_bar_state *state = &top_bar->state;
    if (state->style != REACH_CONFIG_TOP_BAR_STYLE_TRANSPARENT)
    {
        return theme;
    }
    *storage = *theme;
    reach_wallpaper_tone tone =
        top_bar->wallpaper_tone != nullptr && top_bar->wallpaper_tone_target != 0
            ? reach_wallpaper_tone_service_tone(top_bar->wallpaper_tone,
                                                top_bar->wallpaper_tone_target)
            : REACH_WALLPAPER_TONE_UNSET;
    if (tone == REACH_WALLPAPER_TONE_UNSET)
    {
        storage->text.secondary = theme->top_bar_transparent_text_secondary;
        return storage;
    }
    reach_theme_mode tone_mode =
        tone == REACH_WALLPAPER_TONE_LIGHT_TEXT ? REACH_THEME_MODE_DARK : REACH_THEME_MODE_LIGHT;
    const reach_theme *tone_theme = reach_theme_for_mode(tone_mode);
    storage->text = tone_theme->text;
    storage->text.secondary = tone_theme->top_bar_transparent_text_secondary;
    storage->top_bar_text_shadow = tone_theme->top_bar_text_shadow;
    storage->top_bar_transparent_scrim = tone_theme->top_bar_transparent_scrim;
    storage->border = tone_theme->border;
    storage->fill = tone_theme->fill;
    storage->surface.well = tone_theme->surface.well;
    if (tone_mode != theme->mode)
    {
        storage->accent.text = theme->accent.fill;
    }
    return storage;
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
}

static void reach_top_bar_push_clock(const reach_top_bar_render_input *input,
                                     reach_render_command_buffer *commands)
{
    const reach_top_bar_metrics &metrics = reach_top_bar_metrics_values;
    const reach_top_bar_layout *layout = input->layout;
    const float text_size = metrics.text_size * input->dpi_scale;
    reach_top_bar_push_text(commands, layout->clock_time, input->time_text, text_size,
                            metrics.clock_time_text_weight, REACH_TEXT_ALIGNMENT_LEADING,
                            input->theme->text.primary);
    if (layout->clock_date.width > 0.0f)
    {
        reach_top_bar_push_text(commands, layout->clock_date, input->date_text, text_size,
                                metrics.clock_date_text_weight, REACH_TEXT_ALIGNMENT_LEADING,
                                input->theme->text.secondary);
    }
}

static void reach_top_bar_push_separator(const reach_top_bar_render_input *input,
                                         reach_render_command_buffer *commands,
                                         reach_rect_f32 bounds)
{
    if (bounds.width <= 0.0f || bounds.height <= 0.0f)
    {
        return;
    }
    const reach_color color = input->transparent_bare ? input->theme->text.secondary
                                                      : reach_ui_separator_color(input->theme);
    (void)reach_ui_separator_render(commands, bounds, color);
}

static const reach_motion *
reach_top_bar_button_background_opacity(const reach_top_bar_render_input *input,
                                        size_t feedback_index, reach_top_bar_control_slot menu)
{
    const reach_motion *menu_opacity =
        menu != REACH_TOP_BAR_CONTROL_NONE ? &input->menu_backgrounds[menu] : nullptr;
    const int32_t pressed = input->click_feedback_index == feedback_index;
    if (menu_opacity != nullptr && menu_opacity->to > 0.0f)
    {
        return menu_opacity;
    }
    if (pressed && input->click_feedback->to > 0.0f)
    {
        return input->click_feedback;
    }
    if (menu_opacity != nullptr &&
        (reach_motion_active(menu_opacity) || reach_motion_value(menu_opacity) > 0.0f))
    {
        return menu_opacity;
    }
    return pressed ? input->click_feedback : nullptr;
}

static void reach_top_bar_push_button_background(const reach_top_bar_render_input *input,
                                                 reach_render_command_buffer *commands,
                                                 reach_rect_f32 button, size_t feedback_index,
                                                 reach_top_bar_control_slot menu,
                                                 const reach_render_group *placement)
{
    const reach_motion *opacity =
        reach_top_bar_button_background_opacity(input, feedback_index, menu);
    if (opacity == nullptr || button.width <= 0.0f)
    {
        return;
    }
    reach_render_group group = placement != nullptr ? *placement : reach_render_group{};
    if (placement == nullptr)
    {
        group.bounds = button;
    }
    reach_motion_set(&group.scale, 1.0f);
    const reach_color color =
        input->transparent_bare ? input->theme->surface.well : input->theme->fill.primary;
    (void)reach_ui_feedback_render(commands,
                                   REACH_TOP_BAR_BUTTON_BACKGROUND_GROUP_ID + feedback_index,
                                   button, button.height * 0.5f, color, opacity, &group);
}

static reach_color reach_top_bar_workspace_inactive_color(const reach_top_bar_render_input *input)
{
    return input->transparent_bare ? input->theme->text.secondary : input->theme->text.tertiary;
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
    float min_x = first.x;
    float max_x = first.x + first.width;
    float min_y = first.y;
    float max_y = first.y + first.height;
    float max_width = first.width;
    for (size_t index = 1; index < layout->workspace_slot_count; ++index)
    {
        reach_rect_f32 slot = layout->workspace_slots[index];
        if (slot.x < min_x)
            min_x = slot.x;
        if (slot.x + slot.width > max_x)
            max_x = slot.x + slot.width;
        if (slot.y < min_y)
            min_y = slot.y;
        if (slot.y + slot.height > max_y)
            max_y = slot.y + slot.height;
        if (slot.width > max_width)
            max_width = slot.width;
    }
    reach_shadow_pad pad = reach_theme_shadow_pad(shadow, dpi_scale);
    float travel = max_width * 2.0f;
    float left = floorf(min_x - pad.left - travel);
    float top = floorf(min_y - pad.top);
    return {left, top, ceilf(max_x + pad.right + travel) - left, ceilf(max_y + pad.bottom) - top};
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
    if (active)
    {
        if (input->current_app_icon_id != 0)
        {
            reach_rect_f32 icon_box =
                reach_top_bar_center_square(local, metrics.workspace_icon_size * input->dpi_scale);
            reach_render_command icon = {};
            icon.type = REACH_RENDER_COMMAND_ICON;
            icon.rect = icon_box;
            icon.icon_id = input->current_app_icon_id;
            icon.color.a = 1.0f;
            reach_render_command_buffer_push(commands, &icon);
        }
        else if (input->current_app_icon_pending)
        {
            const reach_rect_f32 dot =
                reach_top_bar_center_square(local, metrics.workspace_dot_size * input->dpi_scale);
            reach_top_bar_push_rect(commands, dot, reach_top_bar_workspace_inactive_color(input),
                                    dot.height * 0.5f);
        }
        else
        {
            reach_top_bar_push_rect(commands, local, input->theme->accent.fill,
                                    local.height * 0.5f);
        }
    }
    else
    {
        reach_top_bar_push_rect(commands, local, reach_top_bar_workspace_inactive_color(input),
                                local.height * 0.5f);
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

static reach_rect_f32 reach_top_bar_tray_button_background(const reach_top_bar_render_input *input,
                                                           reach_rect_f32 slot)
{
    return reach_top_bar_center_square(slot, reach_top_bar_metrics_values.quick_settings_height *
                                                 input->dpi_scale);
}

static void reach_top_bar_push_tray_item(const reach_top_bar_render_input *input,
                                         reach_render_command_buffer *commands, size_t index,
                                         uint64_t tray_parent_id)
{
    reach_rect_f32 slot = input->layout->tray_icons[index];
    reach_rect_f32 background = reach_top_bar_tray_button_background(input, slot);
    reach_render_group placement = {};
    placement.parent_id = tray_parent_id;
    placement.bounds = background;
    placement.x = input->tray_motion[index];
    reach_top_bar_push_button_background(input, commands, background,
                                         REACH_TOP_BAR_FEEDBACK_TRAY_BASE + index,
                                         REACH_TOP_BAR_CONTROL_NONE, &placement);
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
}

static reach_rect_f32
reach_top_bar_tray_overflow_glyph_rect(const reach_top_bar_render_input *input)
{
    const reach_top_bar_metrics &metrics = reach_top_bar_metrics_values;
    reach_rect_f32 overflow = input->layout->tray_overflow_button;
    return reach_top_bar_center_square(overflow,
                                       overflow.height * metrics.tray_overflow_glyph_scale);
}

static void reach_top_bar_push_tray_overflow_glyph(const reach_top_bar_render_input *input,
                                                   reach_render_command_buffer *commands,
                                                   uint64_t tray_parent_id)
{
    const reach_top_bar_layout *layout = input->layout;
    if (!input->tray_overflow || layout->tray_overflow_button.width <= 0.0f)
    {
        return;
    }
    reach_rect_f32 glyph = reach_top_bar_tray_overflow_glyph_rect(input);
    reach_rect_f32 background =
        reach_top_bar_tray_button_background(input, layout->tray_overflow_button);
    reach_render_group placement = {};
    placement.parent_id = tray_parent_id;
    placement.bounds = background;
    reach_top_bar_push_button_background(input, commands, background,
                                         REACH_TOP_BAR_FEEDBACK_TRAY_OVERFLOW,
                                         REACH_TOP_BAR_CONTROL_TRAY, &placement);
    reach_render_group overflow_group = {};
    overflow_group.id = REACH_TOP_BAR_TRAY_OVERFLOW_GROUP_ID;
    overflow_group.parent_id = tray_parent_id;
    overflow_group.bounds = glyph;
    reach_render_command_buffer_begin_group(commands, &overflow_group);
    reach_top_bar_push_vector_icon(commands, glyph,
                                   input->tray_popup_open ? REACH_VECTOR_ICON_ARROW_UP
                                                          : REACH_VECTOR_ICON_ARROW_DOWN,
                                   input->theme->text.primary);
    reach_render_command_buffer_end_group(commands);
}

static void reach_top_bar_push_tray_overflow_glyph_direct(const reach_top_bar_render_input *input,
                                                          reach_render_command_buffer *commands)
{
    if (!input->tray_overflow || input->layout->tray_overflow_button.width <= 0.0f)
    {
        return;
    }
    reach_top_bar_push_vector_icon(commands, reach_top_bar_tray_overflow_glyph_rect(input),
                                   input->tray_popup_open ? REACH_VECTOR_ICON_ARROW_UP
                                                          : REACH_VECTOR_ICON_ARROW_DOWN,
                                   input->theme->text.primary);
}

static void reach_top_bar_push_tray(const reach_top_bar_render_input *input,
                                    reach_render_command_buffer *commands, uint64_t tray_parent_id)
{
    const reach_top_bar_layout *layout = input->layout;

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

    reach_top_bar_push_tray_overflow_glyph(input, commands, tray_parent_id);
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
    const float text_size = metrics.text_size * input->dpi_scale;
    const float label_gap = metrics.stats_label_gap * input->dpi_scale;
    reach_rect_f32 label_rect = reach_top_bar_rect(slot.x, slot.y, label_advance, slot.height);
    float value_x = slot.x + label_advance + label_gap;
    float value_width = slot.width - label_advance - label_gap;
    if (value_width < 0.0f)
    {
        value_width = 0.0f;
    }
    reach_rect_f32 value_rect = reach_top_bar_rect(value_x, slot.y, value_width, slot.height);
    reach_top_bar_push_text(commands, label_rect, label, text_size, metrics.stats_label_text_weight,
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
                                        reach_render_command_buffer *commands)
{
    const reach_top_bar_metrics &metrics = reach_top_bar_metrics_values;
    reach_rect_f32 button = input->layout->language_button;
    if (button.width <= 0.0f)
    {
        return;
    }
    const float text_size = metrics.text_size * input->dpi_scale;
    reach_top_bar_push_text(commands, button, input->language_code, text_size,
                            metrics.language_text_weight, REACH_TEXT_ALIGNMENT_CENTER,
                            input->theme->text.primary);
}

static reach_rect_f32
reach_top_bar_battery_button_background(const reach_top_bar_render_input *input)
{
    const float margin = reach_top_bar_metrics_values.battery_background_margin * input->dpi_scale;
    const reach_rect_f32 button = input->layout->battery_button;
    if (button.width <= 0.0f)
    {
        return {};
    }
    return reach_top_bar_rect(button.x - margin, button.y - margin, button.width + margin * 2.0f,
                              button.height + margin * 2.0f);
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
        input->transparent_bare ? reach_border_content_rect(input->dpi_scale, shell) : shell;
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
    float battery_text_size = metrics.text_size * input->dpi_scale;
    reach_top_bar_push_text(commands, shell, percentage, battery_text_size,
                            metrics.volume_text_weight, REACH_TEXT_ALIGNMENT_CENTER,
                            theme->text.primary);
}

static void reach_top_bar_push_quick_settings(const reach_top_bar_render_input *input,
                                              reach_render_command_buffer *commands)
{
    const reach_top_bar_metrics &metrics = reach_top_bar_metrics_values;
    const reach_top_bar_layout *layout = input->layout;
    const float text_size = metrics.text_size * input->dpi_scale;
    reach_rect_f32 button = layout->quick_settings_button;
    if (button.width <= 0.0f)
    {
        return;
    }

    reach_top_bar_push_vector_icon(commands, layout->network_icon, input->network_icon_id,
                                   input->theme->text.primary);
    if (layout->network_label.width > 0.0f)
    {
        reach_top_bar_push_text(commands, layout->network_label, input->network_name, text_size,
                                metrics.network_name_text_weight, REACH_TEXT_ALIGNMENT_LEADING,
                                input->theme->text.primary);
    }
    if (input->bluetooth_icon_id != REACH_VECTOR_ICON_NONE && layout->bluetooth_icon.width > 0.0f)
    {
        reach_top_bar_push_vector_icon(commands, layout->bluetooth_icon, input->bluetooth_icon_id,
                                       input->theme->text.primary);
    }
    if (layout->volume_label.width > 0.0f)
    {
        reach_top_bar_push_text(commands, layout->volume_label, input->volume_text, text_size,
                                metrics.volume_text_weight, REACH_TEXT_ALIGNMENT_LEADING,
                                input->volume_muted ? input->theme->text.secondary
                                                    : input->theme->text.primary);
    }
}

static void reach_top_bar_push_notifications(const reach_top_bar_render_input *input,
                                             reach_render_command_buffer *commands)
{
    const reach_top_bar_metrics &metrics = reach_top_bar_metrics_values;
    reach_rect_f32 button = input->layout->notifications_button;
    if (button.width <= 0.0f)
    {
        return;
    }

    reach_rect_f32 glyph =
        reach_top_bar_center_square(button, metrics.notifications_icon_size * input->dpi_scale);
    reach_top_bar_push_vector_icon(commands, glyph,
                                   input->do_not_disturb ? REACH_VECTOR_ICON_BELL_OFF
                                                         : REACH_VECTOR_ICON_BELL,
                                   input->theme->text.primary);
    if (input->notifications_missed)
    {
        float size = roundf(metrics.notification_dot_size * input->dpi_scale);
        reach_rect_f32 dot = reach_top_bar_rect(roundf(glyph.x + glyph.width - size * 0.5f),
                                                roundf(glyph.y - size * 0.5f), size, size);
        reach_top_bar_push_rect(commands, dot, input->theme->danger, size * 0.5f);
    }
}

static void reach_top_bar_now_playing_render_context_for(
    const reach_top_bar_render_input *input, const reach_theme *theme,
    const reach_theme *idle_theme, int32_t surface_chip_background, uint64_t app_icon_id,
    int32_t has_width_motion, reach_rect_motion width_bounds,
    reach_top_bar_now_playing_render_context *out)
{
    *out = {};
    out->theme = theme;
    out->idle_theme = idle_theme;
    out->dpi_scale = input->dpi_scale;
    out->animate_text = 0;
    out->surface_chip_background = surface_chip_background;
    out->app_icon_id = app_icon_id;
    out->has_width_motion = has_width_motion;
    out->width_bounds = width_bounds;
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
    const reach_top_bar_style_profile profile = reach_top_bar_style_profile_for(state->style);
    const int32_t transparent_bare = profile.background == REACH_TOP_BAR_BACKGROUND_TRANSPARENT;
    const float dpi_scale = ctx->dpi_scale > 0.0f ? ctx->dpi_scale : 1.0f;

    reach_theme effective_storage = {};
    const reach_theme *effective_theme =
        reach_top_bar_effective_theme(top_bar, ctx->theme, &effective_storage);

    reach_rect_f32 unified = reach_top_bar_background_bounds(top_bar);
    if (profile.background == REACH_TOP_BAR_BACKGROUND_UNIFIED)
    {
        reach_rect_motion unified_motion = reach_top_bar_fixed_rect_motion(unified);
        result = reach_top_bar_push_group_background(ctx->theme, profile, out_commands,
                                                     &unified_motion, unified.height, dpi_scale,
                                                     REACH_TOP_BAR_UNIFIED_BG_ID, 0);
        if (result != REACH_OK)
        {
            return result;
        }
    }
    else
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
            result =
                reach_top_bar_push_group_background(ctx->theme, profile, out_commands, &pill_motion,
                                                    pill.height, dpi_scale, pill_bg_ids[index], 0);
            if (result != REACH_OK)
            {
                return result;
            }
        }
    }

    reach_top_bar_render_input input = {};
    input.theme = effective_theme;
    input.layout = layout;
    input.time_text = state->clock_time_text;
    input.date_text = state->clock_date_text;
    input.dpi_scale = dpi_scale;
    input.battery_valid = state->battery_valid;
    input.battery_percent = state->battery_percent;
    input.battery_saver_on = state->battery_saver_pending ? state->battery_saver_pending_enabled
                                                          : state->battery_saver_on;
    input.battery_charging = state->battery_charging;
    input.notifications_missed = state->notifications_missed;
    input.do_not_disturb = state->do_not_disturb;
    input.click_feedback_index = reach_pressable_feedback_index(&state->pressable);
    input.click_feedback = &top_bar->press_feedback;
    input.menu_backgrounds = top_bar->menu_backgrounds;
    input.transparent_bare = transparent_bare;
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
    input.volume_text = state->volume_text;
    input.volume_muted = state->volume_muted;
    input.stats_cpu_text = state->stats_cpu_text;
    input.stats_memory_text = state->stats_memory_text;
    input.stats_download_text = state->stats_download_text;
    input.stats_upload_text = state->stats_upload_text;
    memcpy(input.stats_label_advances, top_bar->stats_label_advances,
           sizeof(input.stats_label_advances));
    if (state->current_app_icon_ref[0] != 0)
    {
        input.current_app_icon_id = reach_icon_service_lookup(
            reach_top_bar_icons(top_bar), state->current_app_icon_ref, ctx->icon_size_px);
        input.current_app_icon_pending =
            input.current_app_icon_id == 0 &&
            !reach_icon_service_failed(reach_top_bar_icons(top_bar), state->current_app_icon_ref,
                                       ctx->icon_size_px);
    }
    uint64_t now_playing_app_icon_id = 0;
    const uint16_t *media_icon_ref =
        reach_top_bar_now_playing_icon_ref(reach_top_bar_now_playing_subfeature(top_bar));
    if (media_icon_ref != nullptr && media_icon_ref[0] != 0 &&
        reach_top_bar_icons(top_bar) != nullptr)
    {
        now_playing_app_icon_id =
            reach_icon_service_lookup_monochrome(reach_top_bar_icons(top_bar), media_icon_ref,
                                                 reach_top_bar_now_playing_icon_size_px(dpi_scale));
    }

    const int32_t qs_animating = gpu_ok && gpu->qs_active;
    const int32_t tray_animating = gpu_ok && gpu->right_active;
    const reach_rect_f32 bar_local = {0.0f, 0.0f, fmaxf(1.0f, layout->bounds.width),
                                      fmaxf(1.0f, layout->bounds.height)};
    const int32_t np_visible = reach_top_bar_now_playing_visible(top_bar->now_playing_subfeature);
    const int32_t np_animating = gpu_ok && gpu->power_clock_active;

    if (profile.text_shadow)
    {
        const uint64_t text_caster = UINT64_C(0x10000000000) + 9;
        result = reach_top_bar_push_shadow_caster(out_commands, text_caster, unified,
                                                  &effective_theme->top_bar_text_shadow, dpi_scale);
        if (result == REACH_OK)
        {
            reach_render_group source = {};
            source.id = text_caster + 1;
            source.parent_id = text_caster;
            source.bounds = unified;
            result = reach_render_command_buffer_begin_group(out_commands, &source);
            if (result == REACH_OK)
            {
                reach_top_bar_push_power_button(&input, out_commands);
                reach_top_bar_push_clock(&input, out_commands);
                if (!qs_animating)
                {
                    reach_top_bar_push_stats(&input, out_commands);
                    reach_top_bar_push_language(&input, out_commands);
                    reach_top_bar_push_notifications(&input, out_commands);
                    reach_top_bar_push_quick_settings(&input, out_commands);
                }
                if (!tray_animating)
                {
                    reach_top_bar_push_tray_overflow_glyph_direct(&input, out_commands);
                }
                if (!np_visible && !np_animating)
                {
                    reach_rect_f32 idle_glyph = {};
                    if (reach_top_bar_now_playing_idle_glyph_rect(
                            reach_top_bar_now_playing_subfeature(top_bar), dpi_scale, &idle_glyph))
                    {
                        reach_top_bar_push_vector_icon(out_commands, idle_glyph,
                                                       REACH_VECTOR_ICON_MUSIC_NOTE,
                                                       effective_theme->text.secondary);
                    }
                }
                reach_render_command_buffer_end_group(out_commands);
            }
        }
        if (result == REACH_OK && np_visible)
        {
            reach_top_bar_now_playing_render_context np_shadow = {};
            reach_rect_motion np_bounds = {};
            if (np_animating)
            {
                np_bounds = gpu->now_playing_bounds;
            }
            reach_top_bar_now_playing_render_context_for(&input, effective_theme, effective_theme,
                                                         0, now_playing_app_icon_id, np_animating,
                                                         np_bounds, &np_shadow);
            np_shadow.shadow_only = 1;
            np_shadow.parent_id = text_caster;
            np_shadow.group_id_offset = UINT64_C(0x1000);
            result = reach_top_bar_now_playing_append_render_commands(
                reach_top_bar_now_playing_subfeature(top_bar), &np_shadow, out_commands);
        }
        if (result == REACH_OK && qs_animating)
        {
            reach_render_group qs_left = {};
            qs_left.id = REACH_TOP_BAR_SHADOW_QS_LEFT_ID;
            qs_left.parent_id = text_caster;
            qs_left.bounds = unified;
            qs_left.x = gpu->qs_left_dx;
            result = reach_render_command_buffer_begin_group(out_commands, &qs_left);
            if (result == REACH_OK)
            {
                reach_top_bar_push_stats(&input, out_commands);
                reach_top_bar_push_language(&input, out_commands);
                reach_top_bar_push_notifications(&input, out_commands);
                reach_render_command_buffer_end_group(out_commands);
            }
            if (result == REACH_OK && layout->quick_settings_button.width > 0.0f)
            {
                reach_render_group qs_pos = {};
                qs_pos.id = REACH_TOP_BAR_SHADOW_QS_POS_ID;
                qs_pos.parent_id = text_caster;
                qs_pos.bounds = unified;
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
                        reach_top_bar_push_quick_settings(&input, out_commands);
                        reach_render_command_buffer_end_group(out_commands);
                    }
                }
            }
        }
        if (result == REACH_OK && tray_animating && input.tray_overflow &&
            layout->tray_overflow_button.width > 0.0f)
        {
            reach_rect_f32 glyph = reach_top_bar_tray_overflow_glyph_rect(&input);
            reach_render_group tray_shadow = {};
            tray_shadow.id = REACH_TOP_BAR_SHADOW_TRAY_ID;
            tray_shadow.parent_id = text_caster;
            tray_shadow.bounds = glyph;
            tray_shadow.x = gpu->tray_dx;
            result = reach_render_command_buffer_begin_group(out_commands, &tray_shadow);
            if (result == REACH_OK)
            {
                reach_top_bar_push_vector_icon(out_commands, glyph,
                                               input.tray_popup_open ? REACH_VECTOR_ICON_ARROW_UP
                                                                     : REACH_VECTOR_ICON_ARROW_DOWN,
                                               effective_theme->text.primary);
                reach_render_command_buffer_end_group(out_commands);
            }
        }
        if (result != REACH_OK)
        {
            return result;
        }
        result = reach_top_bar_push_workspace_shadows(&input, out_commands);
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

    reach_top_bar_push_button_background(&input, out_commands, layout->power_button,
                                         REACH_TOP_BAR_FEEDBACK_POWER_BUTTON,
                                         REACH_TOP_BAR_CONTROL_POWER, nullptr);
    reach_top_bar_push_power_button(&input, out_commands);
    {
        reach_render_group group = {};
        group.id = UINT64_C(0x10000000000) + 2;
        reach_render_command_buffer_begin_group(out_commands, &group);
        reach_top_bar_push_clock(&input, out_commands);
        reach_top_bar_push_separator(&input, out_commands, layout->clock_separator);
        reach_render_command_buffer_end_group(out_commands);
    }
    reach_top_bar_push_workspaces(&input, out_commands);
    reach_top_bar_push_tray(&input, out_commands, tray_parent_id);
    {
        reach_render_group group = {};
        group.id = UINT64_C(0x10000000000) + 4;
        group.parent_id = qs_left_parent_id;
        reach_render_command_buffer_begin_group(out_commands, &group);
        reach_top_bar_push_separator(&input, out_commands, layout->tray_separator);
        reach_top_bar_push_stats(&input, out_commands);
        reach_top_bar_push_separator(&input, out_commands, layout->stats_separator);
        reach_render_command_buffer_end_group(out_commands);
    }
    {
        reach_render_group placement = {};
        placement.parent_id = qs_left_parent_id;
        placement.bounds = layout->language_button;
        reach_top_bar_push_button_background(&input, out_commands, layout->language_button,
                                             REACH_TOP_BAR_FEEDBACK_LANGUAGE_BUTTON,
                                             REACH_TOP_BAR_CONTROL_NONE, &placement);
    }
    {
        reach_render_group group = {};
        group.id = UINT64_C(0x10000000000) + 5;
        group.parent_id = qs_left_parent_id;
        reach_render_command_buffer_begin_group(out_commands, &group);
        reach_top_bar_push_language(&input, out_commands);
        reach_render_command_buffer_end_group(out_commands);
    }
    {
        reach_render_group placement = {};
        placement.parent_id = qs_left_parent_id;
        placement.bounds = reach_top_bar_battery_button_background(&input);
        reach_top_bar_push_button_background(&input, out_commands, placement.bounds,
                                             REACH_TOP_BAR_FEEDBACK_BATTERY_BUTTON,
                                             REACH_TOP_BAR_CONTROL_BATTERY, &placement);
    }
    if (input.battery_valid)
    {
        result = reach_top_bar_push_battery_track(ctx->theme, transparent_bare, out_commands,
                                                  layout->battery_shell, dpi_scale,
                                                  REACH_TOP_BAR_BATTERY_BG_ID, qs_left_parent_id);
        if (result != REACH_OK)
        {
            return result;
        }
    }
    {
        reach_top_bar_render_input battery_input = input;
        battery_input.theme = ctx->theme;
        reach_render_group group = {};
        group.id = UINT64_C(0x10000000000) + 6;
        group.parent_id = qs_left_parent_id;
        reach_render_command_buffer_begin_group(out_commands, &group);
        reach_top_bar_push_battery(&battery_input, out_commands);
        reach_render_command_buffer_end_group(out_commands);
    }
    {
        reach_render_group placement = {};
        placement.parent_id = qs_left_parent_id;
        placement.bounds = reach_top_bar_center_square(layout->notifications_button,
                                                       layout->notifications_button.height);
        reach_top_bar_push_button_background(&input, out_commands, placement.bounds,
                                             REACH_TOP_BAR_FEEDBACK_NOTIFICATIONS_BUTTON,
                                             REACH_TOP_BAR_CONTROL_NOTIFICATIONS, &placement);
    }
    {
        reach_render_group group = {};
        group.id = UINT64_C(0x10000000000) + 8;
        group.parent_id = qs_left_parent_id;
        reach_render_command_buffer_begin_group(out_commands, &group);
        reach_top_bar_push_notifications(&input, out_commands);
        reach_render_command_buffer_end_group(out_commands);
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
        if (qs_animating && layout->quick_settings_button.width > 0.0f)
        {
            const reach_motion *opacity = reach_top_bar_button_background_opacity(
                &input, REACH_TOP_BAR_FEEDBACK_QUICK_SETTINGS_BUTTON,
                REACH_TOP_BAR_CONTROL_QUICK_SETTINGS);
            if (opacity != nullptr)
            {
                reach_render_group bg_parent = {};
                bg_parent.id = REACH_TOP_BAR_BUTTON_BACKGROUND_GROUP_ID +
                               REACH_TOP_BAR_FEEDBACK_QUICK_SETTINGS_BUTTON;
                bg_parent.bounds = bar_local;
                bg_parent.opacity = *opacity;
                if (bg_parent.opacity.generation == 0)
                    reach_motion_set(&bg_parent.opacity, reach_motion_value(opacity));
                if (reach_render_command_buffer_begin_group(out_commands, &bg_parent) == REACH_OK)
                {
                    reach_render_command_buffer_end_group(out_commands);
                    const reach_color bg_color = transparent_bare ? effective_theme->surface.well
                                                                  : effective_theme->fill.primary;
                    (void)reach_ui_motion_background_render(
                        out_commands, &gpu->qs_button_bounds,
                        layout->quick_settings_button.height * 0.5f, 0.0f, bg_color, reach_color{},
                        nullptr, dpi_scale, REACH_TOP_BAR_QS_BUTTON_BG_MOTION_ID, bg_parent.id,
                        reach_glass{});
                }
            }
        }
        else
        {
            reach_render_group placement = {};
            placement.parent_id = qs_parent_id;
            placement.bounds = layout->quick_settings_button;
            reach_top_bar_push_button_background(&input, out_commands,
                                                 layout->quick_settings_button,
                                                 REACH_TOP_BAR_FEEDBACK_QUICK_SETTINGS_BUTTON,
                                                 REACH_TOP_BAR_CONTROL_QUICK_SETTINGS, &placement);
        }
        reach_render_command_buffer_begin_group(out_commands, &group);
        reach_top_bar_push_quick_settings(&input, out_commands);
        reach_render_command_buffer_end_group(out_commands);
    }

    reach_top_bar_now_playing_render_context now_playing = {};
    reach_rect_motion np_bounds = {};
    if (np_animating)
    {
        np_bounds = gpu->now_playing_bounds;
    }
    const reach_theme *np_theme = np_visible ? effective_theme : ctx->theme;
    reach_top_bar_now_playing_render_context_for(&input, np_theme, effective_theme,
                                                 transparent_bare ? 1 : 0, now_playing_app_icon_id,
                                                 np_animating, np_bounds, &now_playing);
    now_playing.animate_text = ctx->retained_supported && !state->visibility.target_hidden;
    result = reach_top_bar_now_playing_append_render_commands(
        reach_top_bar_now_playing_subfeature(top_bar), &now_playing, out_commands);
    if (result != REACH_OK)
    {
        return result;
    }

    return REACH_OK;
}

reach_result reach_top_bar_append_shade_render_commands(reach_top_bar *top_bar,
                                                        const reach_theme *theme,
                                                        reach_rect_f32 bounds, float dpi_scale,
                                                        reach_render_command_buffer *out_commands)
{
    if (top_bar == nullptr || theme == nullptr || out_commands == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }
    reach_render_command_buffer_clear(out_commands);
    const reach_top_bar_style_profile profile =
        reach_top_bar_style_profile_for(top_bar->state.style);
    if (profile.scrim_height <= 0.0f || bounds.width <= 0.0f || bounds.height <= 0.0f)
    {
        return REACH_OK;
    }
    (void)dpi_scale;
    reach_theme effective_storage = {};
    const reach_theme *effective_theme =
        reach_top_bar_effective_theme(top_bar, theme, &effective_storage);
    reach_rect_f32 local = {0.0f, 0.0f, bounds.width, bounds.height};
    reach_render_group group = {};
    group.id = REACH_TOP_BAR_SHADE_GROUP_ID;
    group.bounds = local;
    group.opacity = top_bar->shade_opacity;
    reach_result result = reach_render_command_buffer_begin_group(out_commands, &group);
    if (result != REACH_OK)
    {
        return result;
    }
    reach_render_command scrim = {};
    scrim.type = REACH_RENDER_COMMAND_RECT;
    scrim.rect = local;
    scrim.color = effective_theme->top_bar_transparent_scrim;
    scrim.fill_gradient = REACH_RENDER_FILL_EASED_FADE_DOWN;
    result = reach_render_command_buffer_push(out_commands, &scrim);
    reach_render_command_buffer_end_group(out_commands);
    return result;
}
