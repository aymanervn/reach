#include "dock_internal.h"

#include "dock_common_state.h"

#include "dock_attention.h"
#include "dock_common.h"
#include "dock_metrics.h"
#include "reach/features/common/icon_feedback.h"
#include "reach/features/common/ui_controls.h"

static const uint64_t REACH_DOCK_ITEM_POSITION_GROUP_BIT = UINT64_C(0x1000000000000000);
static constexpr float REACH_DOCK_AIM_MARGIN_DP = 4.0f;
static const uint64_t REACH_DOCK_INDICATOR_GROUP_ID = UINT64_C(0x2000000000000000);
static const uint64_t REACH_DOCK_FEEDBACK_GROUP_ID = UINT64_C(0x4000000000000000);
static const uint64_t REACH_DOCK_RUNNING_SEPARATOR_GROUP_ID = UINT64_C(0x4000000000000001);
static const uint64_t REACH_DOCK_TRIGGER_GROUP_ID = UINT64_C(0x4000000000000002);
static const uint64_t REACH_DOCK_RECYCLE_BIN_GROUP_ID = UINT64_C(0x4000000000000003);
static const uint64_t REACH_DOCK_RECYCLE_SEP_GROUP_ID = UINT64_C(0x4000000000000004);
static const uint64_t REACH_DOCK_CONTENT_SCALE_GROUP_ID = UINT64_C(0x4000000000000005);
static const uint64_t REACH_DOCK_BACKGROUND_GROUP_ID = UINT64_C(0x4000000000000010);
static const uint64_t REACH_DOCK_DRAGGED_CLIP_GROUP_ID = UINT64_C(0x4000000000000020);
static const uint64_t REACH_DOCK_DRAGGED_GROUP_ID = UINT64_C(0x4000000000000100);
#include "reach/core/typography.h"
#include "reach/core/metrics.h"

static_assert(
    REACH_MAX_DOCK_ITEMS * 2 + 128 <= REACH_MAX_RENDER_GROUPS,
    "the render group budget covers every dock item and its indicator with room for its chrome");

static uint16_t reach_dock_item_fallback_initial(const reach_dock_item_model *item)
{
    if (item == nullptr)
    {
        return '?';
    }
    const uint16_t *path =
        reach_application_identity_primary_runtime_path(&item->application.identity);
    if (path == nullptr)
    {
        path = item->application.launch.path;
    }
    if (path[0] == 0)
    {
        return '?';
    }
    size_t stem = 0;
    for (size_t index = 0; path[index] != 0; ++index)
    {
        if (path[index] == '\\' || path[index] == '/')
        {
            stem = index + 1;
        }
    }
    return path[stem] != 0 ? path[stem] : '?';
}

static void reach_dock_push_rect(reach_render_command_buffer *commands, reach_rect_f32 rect,
                                 reach_color color, float radius)
{
    reach_render_command command = {};
    command.type = REACH_RENDER_COMMAND_RECT;
    command.rect = rect;
    command.color = color;
    command.radius = radius;
    reach_render_command_buffer_push(commands, &command);
}

static void reach_dock_push_vector_icon(reach_render_command_buffer *commands, reach_rect_f32 rect,
                                        uint32_t icon_id, reach_color color)
{
    reach_render_command command = {};
    command.type = REACH_RENDER_COMMAND_VECTOR_ICON;
    command.rect = rect;
    command.icon_id = icon_id;
    command.color = color;
    reach_render_command_buffer_push(commands, &command);
}

static void reach_dock_push_icon(reach_render_command_buffer *commands, reach_rect_f32 rect,
                                 uint64_t icon_id, reach_color color)
{
    reach_render_command command = {};
    command.type = REACH_RENDER_COMMAND_ICON;
    command.rect = rect;
    command.icon_id = icon_id;
    command.color = color;
    reach_render_command_buffer_push(commands, &command);
}

static void reach_dock_push_running_indicator(const reach_dock_render_input *input,
                                              reach_render_command_buffer *commands, size_t index,
                                              reach_rect_f32 icon_box)
{
    if (input->model == nullptr || index >= input->model->item_count ||
        input->model->items[index].window == 0)
    {
        return;
    }

    const reach_dock_metrics &metrics = reach_dock_metrics_values;
    const float content_scale =
        input->layout->content_scale > 0.0f ? input->layout->content_scale : 1.0f;
    const float indicator_size = metrics.running_indicator_size * content_scale;
    const float indicator_gap = metrics.running_indicator_gap * content_scale;
    const float indicator_bottom_inset = metrics.running_indicator_bottom_inset * content_scale;
    const int32_t vertical = reach_dock_position_is_vertical(input->layout->position);
    float indicator_x;
    float indicator_y;
    if (vertical)
    {
        if (input->layout->position == REACH_CONFIG_DOCK_POSITION_LEFT)
        {
            indicator_x =
                fmaxf(indicator_bottom_inset, icon_box.x - indicator_gap - indicator_size);
        }
        else
        {
            indicator_x =
                fminf(input->layout->bounds.width - indicator_size - indicator_bottom_inset,
                      icon_box.x + icon_box.width + indicator_gap);
        }
        indicator_y = icon_box.y + (icon_box.height - indicator_size) * 0.5f;
    }
    else
    {
        indicator_x = icon_box.x + (icon_box.width - indicator_size) * 0.5f;
        indicator_y = icon_box.y + icon_box.height + indicator_gap;
        float max_indicator_y =
            input->layout->bounds.height - indicator_size - indicator_bottom_inset;
        if (indicator_y > max_indicator_y)
        {
            indicator_y = max_indicator_y;
        }
    }

    reach_color color =
        reach_theme_color_alpha(input->theme->accent.text, metrics.running_indicator_alpha);

    reach_dock_push_rect(commands,
                         reach_dock_rect(indicator_x, indicator_y, indicator_size, indicator_size),
                         color, indicator_size * 0.5f);
}

static void reach_dock_push_attention_badge(const reach_dock_render_input *input,
                                            reach_render_command_buffer *commands,
                                            reach_rect_f32 icon_box)
{
    const reach_dock_metrics &metrics = reach_dock_metrics_values;
    const float content_scale =
        input->layout->content_scale > 0.0f ? input->layout->content_scale : 1.0f;
    const float size = metrics.attention_badge_size * content_scale;
    const float overhang = metrics.attention_badge_overhang * content_scale;
    reach_dock_push_rect(commands,
                         reach_dock_rect(icon_box.x + icon_box.width - size + overhang,
                                         icon_box.y - overhang, size, size),
                         input->theme->danger, size * 0.5f);
}

static void reach_dock_push_item(const reach_dock_render_input *input,
                                 reach_render_command_buffer *commands, size_t index,
                                 float icon_box_size, float icon_box_radius,
                                 uint64_t content_parent_id)
{
    const reach_theme *theme = input->theme;
    const reach_dock_layout *layout = input->layout;
    const int32_t vertical = reach_dock_position_is_vertical(layout->position);
    const int32_t gpu_slots =
        input->gpu_motion != nullptr && input->gpu_motion->mode == REACH_DOCK_GPU_SLOTS;
    const int32_t gpu_appearing = gpu_slots && index < input->gpu_motion->item_count &&
                                  input->gpu_motion->item_reveal[index].generation != 0;
    float reveal = 1.0f;
    if (!gpu_appearing && input->item_reveal != nullptr && index < input->item_reveal_count)
    {
        reveal = input->item_reveal[index];
    }
    if (!gpu_appearing && reveal <= 0.0f)
    {
        return;
    }
    uint16_t fallback_initial = '?';
    uint64_t icon_id = 0;
    if (input->render_items != nullptr && index < input->render_item_count)
    {
        const reach_dock_render_item *item = &input->render_items[index];
        icon_id = item->icon_id;
        fallback_initial = item->fallback_initial != 0 ? item->fallback_initial : '?';
    }
    reach_rect_f32 icon_box = reach_dock_icon_box_for_slot(layout->app_slots[index], icon_box_size);
    reach_render_group group = {};
    const int32_t grouped = input->item_motion != nullptr || gpu_slots || content_parent_id != 0;
    if (grouped)
    {
        if (gpu_appearing)
        {
            const reach_motion &item_reveal = input->gpu_motion->item_reveal[index];
            reach_rect_f32 item_bounds = icon_box;
            if (vertical)
            {
                item_bounds =
                    layout->position == REACH_CONFIG_DOCK_POSITION_LEFT
                        ? reach_rect_f32{0.0f, icon_box.y, icon_box.x + icon_box.width,
                                         icon_box.height}
                        : reach_rect_f32{icon_box.x, icon_box.y, layout->bounds.width - icon_box.x,
                                         icon_box.height};
            }
            else
            {
                item_bounds.height = layout->bounds.height - icon_box.y;
            }
            reach_render_group outer = {};
            outer.id = input->model->items[index].key | REACH_DOCK_ITEM_POSITION_GROUP_BIT;
            outer.parent_id = content_parent_id;
            outer.bounds = item_bounds;
            if (vertical)
            {
                outer.y = input->gpu_motion->item_x[index];
            }
            else
            {
                outer.x = input->gpu_motion->item_x[index];
            }
            reach_render_command_buffer_begin_group(commands, &outer);
            reach_render_command_buffer_end_group(commands);

            group.id = input->model->items[index].key;
            group.parent_id = outer.id;
            group.bounds = item_bounds;
            group.opacity = item_reveal;
            group.scale = item_reveal;
            const float pivot_x = (icon_box.x - item_bounds.x) + icon_box.width * 0.5f;
            const float pivot_y = (icon_box.y - item_bounds.y) + icon_box.height * 0.5f;
            group.x = reach_motion_affine(&item_reveal, -pivot_x, pivot_x);
            group.y = reach_motion_affine(&item_reveal, -pivot_y, pivot_y);
            reach_render_command_buffer_begin_group(commands, &group);
        }
        else
        {
            group.id = input->model->items[index].key;
            group.parent_id = content_parent_id;
            if (vertical)
            {
                group.bounds =
                    layout->position == REACH_CONFIG_DOCK_POSITION_LEFT
                        ? reach_rect_f32{0.0f, icon_box.y, icon_box.x + icon_box.width,
                                         icon_box.height}
                        : reach_rect_f32{icon_box.x, icon_box.y, layout->bounds.width - icon_box.x,
                                         icon_box.height};
            }
            else
            {
                group.bounds = icon_box;
                group.bounds.height = layout->bounds.height - icon_box.y;
            }
            if (input->item_attention != nullptr && input->item_attention[index])
            {
                const float overhang =
                    reach_dock_metrics_values.attention_badge_overhang * layout->content_scale;
                group.bounds.y -= overhang;
                group.bounds.height += overhang;
                if (layout->position != REACH_CONFIG_DOCK_POSITION_RIGHT)
                {
                    group.bounds.width += overhang;
                }
            }
            if (vertical)
            {
                if (gpu_slots && index < input->gpu_motion->item_count)
                {
                    group.y = input->gpu_motion->item_x[index];
                }
                else if (input->item_motion != nullptr)
                {
                    group.y = input->item_motion[index];
                }
            }
            else
            {
                if (gpu_slots && index < input->gpu_motion->item_count)
                {
                    group.x = input->gpu_motion->item_x[index];
                }
                else if (input->item_motion != nullptr)
                {
                    group.x = input->item_motion[index];
                }
            }
            if (input->item_hop != nullptr && input->item_hop[index].generation != 0)
            {
                const float hop_height = reach_dock_attention_hop_height(
                    theme, layout, input->dpi_scale, layout->app_slots[index]);
                if (vertical)
                {
                    group.x = reach_motion_affine(
                        &input->item_hop[index],
                        layout->position == REACH_CONFIG_DOCK_POSITION_LEFT ? hop_height
                                                                            : -hop_height,
                        0.0f);
                }
                else
                {
                    group.y = reach_motion_affine(&input->item_hop[index], -hop_height, 0.0f);
                }
            }
            reach_render_command_buffer_begin_group(commands, &group);
        }
    }
    if (!gpu_appearing && reveal < 1.0f)
    {
        const float inset = icon_box.width * (1.0f - reveal) * 0.5f;
        icon_box.x += inset;
        icon_box.y += inset;
        icon_box.width -= inset * 2.0f;
        icon_box.height -= inset * 2.0f;
    }

    if (icon_id != 0)
    {
        reach_color color = {};
        color.a = gpu_appearing ? 1.0f : reveal;
        reach_dock_push_icon(commands, icon_box, icon_id, color);
    }
    else
    {
        reach_color fallback_background = theme->dock_fallback_icon_background;
        fallback_background.a *= gpu_appearing ? 1.0f : reveal;
        reach_dock_push_rect(commands, icon_box, fallback_background, icon_box_radius);

        reach_render_command command = {};
        command.type = REACH_RENDER_COMMAND_TEXT;
        command.rect = icon_box;
        command.color = theme->bar_fallback_icon_text;
        command.text_weight = REACH_TEXT_WEIGHT_BOLD;
        command.text_size = REACH_TEXT_SIZE_HEADING * input->dpi_scale;
        command.color.a *= gpu_appearing ? 1.0f : reveal;
        command.text_alignment = input->text_alignment_center;
        command.text[0] = fallback_initial;
        command.text[1] = 0;
        reach_render_command_buffer_push(commands, &command);
    }

    if (gpu_appearing)
    {
        reach_dock_push_running_indicator(input, commands, index, icon_box);
    }
    else if (reveal >= 1.0f)
    {
        if (input->item_attention != nullptr && input->item_attention[index])
            reach_dock_push_attention_badge(input, commands, icon_box);
        if ((vertical ? group.x.generation : group.y.generation) != 0)
        {
            reach_render_group indicator = group;
            indicator.id |= REACH_DOCK_INDICATOR_GROUP_ID;
            if (vertical)
            {
                indicator.x = {};
            }
            else
            {
                indicator.y = {};
            }
            reach_render_command_buffer_end_group(commands);
            reach_render_command_buffer_begin_group(commands, &indicator);
        }
        reach_dock_push_running_indicator(input, commands, index, icon_box);
    }

    if (grouped)
        reach_render_command_buffer_end_group(commands);
    if (input->click_feedback_index == index)
        (void)reach_push_icon_press_feedback_motion(
            commands, REACH_DOCK_FEEDBACK_GROUP_ID, icon_box, icon_box_radius, icon_id,
            theme->surface.base, input->click_feedback, grouped ? &group : nullptr);
}

static reach_result reach_dock_push_background(const reach_dock_render_input *input,
                                               reach_render_command_buffer *commands,
                                               float dock_radius, uint64_t parent_id)
{
    const reach_theme *theme = input->theme;
    const reach_dock_layout *layout = input->layout;

    reach_rect_motion body_motion = {};
    if (parent_id == 0 && input->gpu_motion != nullptr &&
        input->gpu_motion->mode == REACH_DOCK_GPU_SLOTS)
    {
        body_motion = input->gpu_motion->body_motion;
    }
    else
    {
        reach_motion_set(&body_motion.x, 0.0f);
        reach_motion_set(&body_motion.y, 0.0f);
        reach_motion_set(&body_motion.width, layout->bounds.width);
        reach_motion_set(&body_motion.height, layout->bounds.height);
    }
    const float border =
        reach_line_thickness(reach_border_thickness(input->dpi_scale) * layout->content_scale);
    return reach_ui_motion_background_render(commands, &body_motion, dock_radius, border,
                                             theme->surface.base, theme->border, &theme->shadow,
                                             input->dpi_scale, REACH_DOCK_BACKGROUND_GROUP_ID,
                                             parent_id, theme->liquid_glass);
}

static void reach_dock_push_trigger_button(const reach_dock_render_input *input,
                                           reach_render_command_buffer *commands,
                                           float icon_box_size, uint64_t content_parent_id)
{
    const reach_dock_metrics &metrics = reach_dock_metrics_values;
    const reach_theme *theme = input->theme;
    reach_rect_f32 trigger_box =
        reach_dock_icon_box_for_slot(input->layout->trigger_button, icon_box_size);
    if (trigger_box.width <= 0.0f || trigger_box.height <= 0.0f)
    {
        return;
    }
    float glyph_size = icon_box_size * metrics.trigger_glyph_scale;
    reach_rect_f32 glyph_box = {trigger_box.x + (trigger_box.width - glyph_size) * 0.5f,
                                trigger_box.y + (trigger_box.height - glyph_size) * 0.5f,
                                glyph_size, glyph_size};

    const int32_t gpu_slots =
        input->gpu_motion != nullptr && input->gpu_motion->mode == REACH_DOCK_GPU_SLOTS;
    const int32_t feedback = input->click_feedback_index == input->trigger_feedback_index &&
                             input->click_feedback != nullptr;
    reach_render_group group = {};
    group.id = REACH_DOCK_TRIGGER_GROUP_ID;
    group.parent_id = content_parent_id;
    group.bounds = trigger_box;
    if (gpu_slots)
    {
        if (reach_dock_position_is_vertical(input->layout->position))
        {
            group.y = input->gpu_motion->trigger_x;
        }
        else
        {
            group.x = input->gpu_motion->trigger_x;
        }
    }
    if (feedback)
    {
        reach_ui_color_feedback_apply(&group, theme->text.primary, theme->surface.item,
                                      input->click_feedback);
        reach_motion_set(&group.opacity, 1.0f);
        reach_motion_set(&group.scale, 1.0f);
    }
    reach_render_command_buffer_begin_group(commands, &group);
    reach_dock_push_vector_icon(commands, glyph_box, REACH_VECTOR_ICON_MENU,
                                feedback ? reach_color{1, 1, 1, 1} : theme->text.primary);
    reach_render_command_buffer_end_group(commands);
}

static void reach_dock_push_running_separator(const reach_dock_render_input *input,
                                              reach_render_command_buffer *commands,
                                              uint64_t content_parent_id)
{
    const reach_dock_layout *layout = input->layout;
    if (layout->running_separator.width <= 0.0f || layout->running_separator.height <= 0.0f)
    {
        return;
    }
    const int32_t gpu_slots =
        input->gpu_motion != nullptr && input->gpu_motion->mode == REACH_DOCK_GPU_SLOTS;
    const int32_t gpu_appearing =
        gpu_slots && input->gpu_motion->running_sep_reveal.generation != 0;
    float reveal = !gpu_appearing && input->running_separator_reveal != nullptr
                       ? *input->running_separator_reveal
                       : 1.0f;
    if (!gpu_appearing && reveal <= 0.0f)
    {
        return;
    }
    reach_rect_f32 separator = reach_render_pixel_aligned_rect(layout->running_separator);
    const int32_t vertical = reach_dock_position_is_vertical(layout->position);
    if (!gpu_appearing && reveal < 1.0f)
    {
        if (vertical)
        {
            const float inset = separator.width * (1.0f - reveal) * 0.5f;
            separator.x += inset;
            separator.width -= inset * 2.0f;
            if (separator.width <= 0.0f)
            {
                return;
            }
        }
        else
        {
            const float inset = separator.height * (1.0f - reveal) * 0.5f;
            separator.y += inset;
            separator.height -= inset * 2.0f;
            if (separator.height <= 0.0f)
            {
                return;
            }
        }
    }
    reach_render_group group = {};
    const int32_t grouped =
        input->running_separator_motion != nullptr || gpu_slots || content_parent_id != 0;
    if (grouped)
    {
        group.id = REACH_DOCK_RUNNING_SEPARATOR_GROUP_ID;
        group.parent_id = content_parent_id;
        group.bounds = separator;
        if (gpu_slots)
        {
            if (vertical)
            {
                group.y = input->gpu_motion->running_sep_x;
            }
            else
            {
                group.x = input->gpu_motion->running_sep_x;
            }
        }
        else if (input->running_separator_motion != nullptr)
        {
            if (vertical)
            {
                group.y = *input->running_separator_motion;
            }
            else
            {
                group.x = *input->running_separator_motion;
            }
        }
        if (gpu_appearing)
        {
            const reach_motion &sep_reveal = input->gpu_motion->running_sep_reveal;
            if (vertical)
            {
                group.x = reach_motion_affine(&sep_reveal, -separator.width * 0.5f,
                                              separator.width * 0.5f);
                group.scale = sep_reveal;
                reach_motion_set(&group.scale_y, 1.0f);
            }
            else
            {
                group.y = reach_motion_affine(&sep_reveal, -separator.height * 0.5f,
                                              separator.height * 0.5f);
                reach_motion_set(&group.scale, 1.0f);
                group.scale_y = sep_reveal;
            }
            group.opacity = sep_reveal;
        }
        reach_render_command_buffer_begin_group(commands, &group);
    }
    reach_color color = reach_ui_separator_color(input->theme);
    color.a *= gpu_appearing ? 1.0f : reveal;
    (void)reach_ui_separator_render(commands, separator, color);
    if (grouped)
    {
        reach_render_command_buffer_end_group(commands);
    }
}

static void reach_dock_push_recycle_bin(const reach_dock_render_input *input,
                                        reach_render_command_buffer *commands, float icon_box_size,
                                        float icon_box_radius, uint64_t content_parent_id)
{
    const reach_dock_layout *layout = input->layout;
    const int32_t gpu_slots =
        input->gpu_motion != nullptr && input->gpu_motion->mode == REACH_DOCK_GPU_SLOTS;
    reach_dock_push_running_separator(input, commands, content_parent_id);
    if (layout->recycle_bin.width <= 0.0f)
    {
        return;
    }
    reach_rect_f32 sep = reach_render_pixel_aligned_rect(layout->recycle_bin_separator);
    if (sep.width > 0.0f && sep.height > 0.0f)
    {
        reach_render_group sep_group = {};
        sep_group.id = REACH_DOCK_RECYCLE_SEP_GROUP_ID;
        sep_group.parent_id = content_parent_id;
        sep_group.bounds = sep;
        if (gpu_slots)
        {
            if (reach_dock_position_is_vertical(layout->position))
            {
                sep_group.y = input->gpu_motion->recycle_sep_x;
            }
            else
            {
                sep_group.x = input->gpu_motion->recycle_sep_x;
            }
        }
        reach_render_command_buffer_begin_group(commands, &sep_group);
        (void)reach_ui_separator_render(commands, sep, reach_ui_separator_color(input->theme));
        reach_render_command_buffer_end_group(commands);
    }
    if (input->recycle_bin_icon_id == 0)
    {
        return;
    }
    reach_rect_f32 icon_box = reach_dock_icon_box_for_slot(layout->recycle_bin, icon_box_size);
    if (icon_box.width <= 0.0f || icon_box.height <= 0.0f)
    {
        return;
    }
    reach_render_group bin_group = {};
    bin_group.id = REACH_DOCK_RECYCLE_BIN_GROUP_ID;
    bin_group.parent_id = content_parent_id;
    const float aim_margin = REACH_DOCK_AIM_MARGIN_DP * input->dpi_scale;
    const reach_rect_f32 aim_box = {icon_box.x - aim_margin, icon_box.y - aim_margin,
                                    icon_box.width + 2.0f * aim_margin,
                                    icon_box.height + 2.0f * aim_margin};
    bin_group.bounds = input->recycle_bin_aimed ? aim_box : icon_box;
    if (gpu_slots)
    {
        if (reach_dock_position_is_vertical(layout->position))
        {
            bin_group.y = input->gpu_motion->recycle_bin_x;
        }
        else
        {
            bin_group.x = input->gpu_motion->recycle_bin_x;
        }
    }
    reach_render_command_buffer_begin_group(commands, &bin_group);
    if (input->recycle_bin_aimed)
    {
        const float dock_radius = reach_dock_corner_radius(reach_dock_layout_thickness(layout));
        const float inset = fminf(fminf(aim_box.x, aim_box.y),
                                  fminf(layout->bounds.width - (aim_box.x + aim_box.width),
                                        layout->bounds.height - (aim_box.y + aim_box.height)));
        reach_render_command aim = {};
        aim.type = REACH_RENDER_COMMAND_RECT;
        aim.rect = aim_box;
        aim.radius = reach_nested_radius(dock_radius, inset, REACH_RADIUS_MIN * input->dpi_scale);
        aim.color = input->theme->accent.selection;
        (void)reach_render_command_buffer_push(commands, &aim);
    }
    reach_color color = {};
    color.a = 1.0f;
    reach_dock_push_icon(commands, icon_box, input->recycle_bin_icon_id, color);
    reach_render_command_buffer_end_group(commands);
    if (input->click_feedback_index == input->recycle_bin_feedback_index)
    {
        (void)reach_push_icon_press_feedback_motion(
            commands, REACH_DOCK_FEEDBACK_GROUP_ID, icon_box, icon_box_radius,
            input->recycle_bin_icon_id, input->theme->surface.base, input->click_feedback,
            &bin_group);
    }
}

reach_result reach_dock_build_render_commands(const reach_dock_render_input *input,
                                              reach_render_command_buffer *out_commands)
{
    if (input == nullptr || input->theme == nullptr || input->layout == nullptr ||
        input->model == nullptr || out_commands == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }

    reach_render_command_buffer_clear(out_commands);

    reach_dock_render_input content_input = *input;
    uint64_t content_parent_id = 0;
    if (input->gpu_motion != nullptr && input->gpu_motion->mode == REACH_DOCK_GPU_SIZE_SCALE)
    {
        reach_render_group scale_group = {};
        scale_group.id = REACH_DOCK_CONTENT_SCALE_GROUP_ID;
        scale_group.bounds = {0.0f, 0.0f, input->gpu_motion->raster_layout.bounds.width,
                              input->gpu_motion->raster_layout.bounds.height};
        scale_group.scale = input->gpu_motion->content_scale;
        scale_group.x = input->gpu_motion->content_x;
        scale_group.y = input->gpu_motion->content_y;
        reach_result result = reach_render_command_buffer_begin_group(out_commands, &scale_group);
        reach_render_command_buffer_end_group(out_commands);
        if (result != REACH_OK)
        {
            return result;
        }
        content_parent_id = scale_group.id;
        content_input.layout = &input->gpu_motion->raster_layout;
    }

    const reach_dock_layout *content_layout = content_input.layout;
    const float thickness = reach_dock_layout_thickness(content_layout);
    float dock_radius = reach_dock_corner_radius(thickness);
    reach_result result =
        reach_dock_push_background(&content_input, out_commands, dock_radius, content_parent_id);
    if (result != REACH_OK)
    {
        return result;
    }

    float icon_box_size = reach_dock_icon_box_size(thickness);
    float icon_box_radius = reach_icon_box_corner_radius(icon_box_size);

    reach_dock_push_trigger_button(&content_input, out_commands, icon_box_size, content_parent_id);
    reach_dock_push_recycle_bin(&content_input, out_commands, icon_box_size, icon_box_radius,
                                content_parent_id);

    for (size_t index = 0; index < content_layout->app_slot_count; ++index)
    {
        if (index != content_input.dragged_render_index)
        {
            reach_dock_push_item(&content_input, out_commands, index, icon_box_size,
                                 icon_box_radius, content_parent_id);
        }
    }
    if (content_input.dragged_render_index < content_layout->app_slot_count)
    {
        reach_dock_push_item(&content_input, out_commands, content_input.dragged_render_index,
                             icon_box_size, icon_box_radius, content_parent_id);
    }

    return REACH_OK;
}

float reach_dock_item_current_x(reach_dock *dock, const reach_dock_layout *layout, size_t index)
{
    if (dock == nullptr || layout == nullptr)
    {
        return 0.0f;
    }

    reach_dock_state *state = reach_dock_state_mut(dock);

    if (index >= state->model.item_count || index >= layout->app_slot_count)
    {
        return 0.0f;
    }

    uint64_t key = reach_dock_reorder_key(reach_dock_item_key_at(&state->model, index));
    const float rest = reach_dock_slot_box_x(layout, index);
    reach_motion offset =
        reach_reorder_offset(&state->item_slides[index], &state->drag.item, key, rest);
    return rest + reach_motion_value(&offset);
}

reach_result reach_dock_append_render_commands(reach_dock *dock,
                                               const reach_dock_render_context *ctx,
                                               reach_render_command_buffer *out_commands)
{
    if (dock == nullptr || ctx == nullptr || out_commands == nullptr || ctx->theme == nullptr ||
        ctx->layout == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }

    reach_dock_state *state = reach_dock_state_mut(dock);
    reach_dock_render_scratch *scratch = reach_dock_render_scratch_mut(dock);
    if (scratch == nullptr)
    {
        return REACH_ERROR;
    }

    const size_t slot_count = ctx->layout->app_slot_count;
    scratch->item_motion.resize(slot_count);
    scratch->item_hop.resize(slot_count);
    scratch->item_attention.resize(slot_count);
    scratch->item_reveal.resize(slot_count);
    for (size_t index = 0; index < slot_count; ++index)
    {
        uint64_t key = reach_dock_reorder_key(reach_dock_item_key_at(&state->model, index));
        scratch->item_motion[index] =
            reach_reorder_offset(&state->item_slides[index], &state->drag.item, key,
                                 reach_dock_slot_box_x(ctx->layout, index));
        scratch->item_reveal[index] = reach_dock_item_reveal(dock, index);
        scratch->item_hop[index] = {};
        scratch->item_attention[index] =
            reach_dock_item_attention(dock, index, &scratch->item_hop[index]);
    }

    size_t dragged_render_index = reach_reorder_drag_active(&state->drag.item)
                                      ? reach_dock_feature_model_find_item_key(
                                            &state->model, reach_dock_drag_item_key(&state->drag))
                                      : SIZE_MAX;
    const size_t item_count = state->model.item_count;
    scratch->render_items.resize(item_count);
    for (size_t index = 0; index < item_count; ++index)
    {
        const reach_dock_item_model *item = &state->model.items[index];
        const uint16_t *icon_path = item->application.icon_ref;
        uint16_t initial = reach_dock_item_fallback_initial(item);
        const reach_window_snapshot *window =
            item->window != 0
                ? reach_window_tracking_window_by_id(reach_dock_windows(dock), item->window)
                : nullptr;
        if (window != nullptr && window->title[0] != 0)
        {
            initial = window->title[0];
        }
        scratch->render_items[index].fallback_initial = initial;
        auto live = item->window_icon_ref[0]
                        ? reach_icon_service_lookup(reach_dock_icons(dock), item->window_icon_ref,
                                                    ctx->icon_size_px)
                        : 0;
        auto icon = reach_icon_service_lookup(reach_dock_icons(dock), icon_path, ctx->icon_size_px);
        scratch->render_items[index].icon_id =
            live && (item->prefer_window_icon || !icon) ? live : icon;
    }

    float running_separator_reveal = reach_dock_running_separator_reveal(dock);
    reach_dock_render_input input = {};
    input.theme = ctx->theme;
    input.layout = ctx->layout;
    input.model = &state->model;
    input.render_items = scratch->render_items.data();
    input.render_item_count = item_count;
    input.item_motion = scratch->item_motion.data();
    input.item_hop = scratch->item_hop.data();
    input.item_attention = scratch->item_attention.data();
    input.running_separator_motion = &state->running_separator_x;
    input.running_separator_reveal = &running_separator_reveal;
    input.gpu_motion = reach_dock_gpu_motion_ptr(dock);
    input.item_reveal = scratch->item_reveal.data();
    input.item_reveal_count = slot_count;
    input.dragged_render_index = dragged_render_index;
    input.click_feedback_index = reach_pressable_feedback_index(&state->pressable);
    input.click_feedback = reach_dock_press_feedback(dock);
    input.trigger_feedback_index = REACH_DOCK_FEEDBACK_TRIGGER;
    input.recycle_bin_feedback_index = REACH_DOCK_RECYCLE_BIN_INDEX;
    input.recycle_bin_aimed = reach_dock_recycle_bin_aimed(dock);
    input.recycle_bin_icon_id = reach_dock_resolve_recycle_bin_icon(dock, ctx->icon_size_px);
    input.text_alignment_center = REACH_TEXT_ALIGNMENT_CENTER;
    input.dpi_scale = ctx->dpi_scale;

    const reach_result result = reach_dock_build_render_commands(&input, out_commands);
    if (result == REACH_OK)
    {
        reach_dock_render_dragged(dock, ctx->theme, REACH_DOCK_DRAGGED_CLIP_GROUP_ID,
                                  REACH_DOCK_DRAGGED_GROUP_ID, out_commands);
    }
    return result;
}
