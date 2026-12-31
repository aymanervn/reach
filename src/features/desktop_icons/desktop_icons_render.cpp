#include "desktop_icons_internal.h"

#include "reach/core/metrics.h"
#include "reach/core/typography.h"
#include "reach/features/common/ui_controls.h"
#include "reach/support/motion.h"

#include <algorithm>
#include <cmath>
#include <iterator>

static constexpr float reach_desktop_icons_min_cell_width_dp = 96.0f;
static constexpr float reach_desktop_icons_icon_margin_dp = 20.0f;
static constexpr float reach_desktop_icons_label_gap_dp = 6.0f;
static constexpr float reach_desktop_icons_label_height_dp = 36.0f;
static constexpr float reach_desktop_icons_overlay_max_width_dp = 280.0f;
static constexpr float reach_desktop_icons_overlay_padding_dp = 6.0f;
static constexpr float reach_desktop_icons_icon_top_dp = 6.0f;
static constexpr float reach_desktop_icons_square_margin_dp = 6.0f;
static constexpr float reach_desktop_icons_label_margin_dp = 2.0f;
static constexpr float reach_desktop_icons_label_padding_x_dp = 6.0f;
static constexpr float reach_desktop_icons_label_padding_y_dp = 2.0f;
static constexpr float reach_desktop_icons_line_height_dp = 15.0f;
static constexpr float reach_desktop_icons_glyph_ratio = 0.6f;
static constexpr uint64_t reach_desktop_icons_icon_stride = 6;
static constexpr uint64_t reach_desktop_icons_icon_group = 1;
static constexpr uint64_t reach_desktop_icons_target_group = UINT64_C(0x100000000);
static constexpr uint64_t reach_desktop_icons_box_group = uint64_t(1) << 62;
static constexpr uint64_t reach_desktop_icons_more_group = reach_desktop_icons_box_group + 1;
static constexpr uint64_t reach_desktop_icons_edit_group = reach_desktop_icons_more_group + 1;
static constexpr uint64_t reach_desktop_icons_tip_group = reach_desktop_icons_edit_group + 1;

static_assert(reach_desktop_icons_icon_stride * (uint64_t(1) << 24) <
                      reach_desktop_icons_target_group &&
                  reach_desktop_icons_target_group + (uint64_t(1) << 24) <
                      reach_desktop_icons_box_group,
              "desktop icon group ids overlap the drop-outline or overlay groups");

int32_t reach_desktop_icons_icon_px(const reach_desktop_icons *icons)
{
    return static_cast<int32_t>(std::lround((float)icons->icon_size * icons->scale));
}

reach_desktop_icon_metrics reach_desktop_icons_metrics(const reach_desktop_icons *icons)
{
    const float size = (float)icons->icon_size;
    const float label_top =
        reach_desktop_icons_icon_top_dp + size + reach_desktop_icons_label_gap_dp;
    return {std::max(reach_desktop_icons_min_cell_width_dp,
                     size + 2.0f * reach_desktop_icons_icon_margin_dp),
            label_top + reach_desktop_icons_label_height_dp, label_top};
}

static reach_rect_f32 reach_desktop_icons_icon_rect(const reach_desktop_icons *icons)
{
    const float size = (float)reach_desktop_icons_icon_px(icons);
    return {std::floor((icons->cell_width - size) * 0.5f),
            std::round(reach_desktop_icons_icon_top_dp * icons->scale), size, size};
}

static reach_rect_f32 reach_desktop_icons_square_rect(const reach_desktop_icons *icons)
{
    const reach_rect_f32 icon = reach_desktop_icons_icon_rect(icons);
    const float margin = std::round(reach_desktop_icons_square_margin_dp * icons->scale);
    return {icon.x - margin, icon.y - margin, icon.width + 2.0f * margin,
            icon.height + 2.0f * margin};
}

static float reach_desktop_icons_text_size(const reach_desktop_icons *icons)
{
    return REACH_TEXT_SIZE_SMALL * icons->scale;
}

static float reach_desktop_icons_measure(const reach_desktop_icons *icons,
                                         const reach_text_measure_port *text_measure,
                                         const uint16_t *text, size_t length)
{
    uint16_t part[REACH_DESKTOP_ITEM_TEXT_CAPACITY] = {};
    std::copy_n(text, std::min(length, std::size(part) - 1), part);
    return reach_text_width_or_estimate(text_measure, part, reach_desktop_icons_text_size(icons),
                                        REACH_TEXT_WEIGHT_NORMAL, reach_desktop_icons_glyph_ratio);
}

static bool reach_desktop_icons_joins_words(uint16_t character)
{
    return character == '-' || character == '_';
}

static size_t reach_desktop_icons_first_line(const reach_desktop_icons *icons,
                                             const reach_text_measure_port *text_measure,
                                             const uint16_t *name, size_t length, float width)
{
    size_t fits = 1;
    size_t too_long = length;
    while (too_long - fits > 1)
    {
        const size_t middle = fits + (too_long - fits) / 2;
        if (reach_desktop_icons_measure(icons, text_measure, name, middle) <= width)
        {
            fits = middle;
        }
        else
        {
            too_long = middle;
        }
    }
    for (size_t index = fits; index > 0; --index)
    {
        if (name[index] == ' ' || reach_desktop_icons_joins_words(name[index]) ||
            (index > 1 && reach_desktop_icons_joins_words(name[index - 1])))
        {
            return index;
        }
    }
    const bool splits_pair = name[fits] >= 0xDC00 && name[fits] <= 0xDFFF;
    return splits_pair ? (fits > 1 ? fits - 1 : fits + 1) : fits;
}

static float reach_desktop_icons_label_width(const reach_desktop_icons *icons)
{
    return icons->cell_width -
           2.0f * icons->scale *
               (reach_desktop_icons_label_margin_dp + reach_desktop_icons_label_padding_x_dp);
}

static void reach_desktop_icons_finish_label(reach_desktop_icon_label *label,
                                             const reach_desktop_icons *icons,
                                             const reach_text_measure_port *text_measure,
                                             const uint16_t *name)
{
    const float first = reach_desktop_icons_measure(icons, text_measure, name, label->first_length);
    const float second = reach_desktop_icons_measure(icons, text_measure, label->second_line.data(),
                                                     label->second_line.size());
    label->width =
        std::min(std::max(first, second), std::floor(reach_desktop_icons_label_width(icons)));
}

reach_desktop_icon_label reach_desktop_icons_wrap(const reach_desktop_icons *icons,
                                                  const reach_text_measure_port *text_measure,
                                                  const uint16_t *name, bool extension_aware)
{
    const float available = std::floor(reach_desktop_icons_label_width(icons));
    const size_t length = reach_strlen_utf16(name);
    const float full = reach_desktop_icons_measure(icons, text_measure, name, length);
    if (full <= available || length < 2)
    {
        reach_desktop_icon_label label = {};
        label.first_length = length;
        label.second_start = length;
        label.width = std::min(full, available);
        label.measured = true;
        return label;
    }
    reach_desktop_icon_label label = {};
    label.measured = true;
    label.first_length =
        reach_desktop_icons_first_line(icons, text_measure, name, length, available);
    label.second_start = label.first_length;
    while (name[label.second_start] == ' ')
    {
        ++label.second_start;
    }
    size_t dot = 0;
    if (extension_aware)
    {
        for (size_t index = 1; index + 1 < length; ++index)
        {
            if (name[index] == u'.')
            {
                dot = index;
            }
        }
    }
    const float second_full = reach_desktop_icons_measure(
        icons, text_measure, name + label.second_start, length - label.second_start);
    if (dot > 0 && dot >= label.second_start && second_full > available)
    {
        std::vector<uint16_t> suffix;
        suffix.reserve(length - dot + 1);
        suffix.push_back(u'\u2026');
        suffix.insert(suffix.end(), name + dot, name + length);
        if (reach_desktop_icons_measure(icons, text_measure, suffix.data(), suffix.size()) <=
            available)
        {
            size_t end = label.second_start;
            for (;;)
            {
                size_t candidate = end + 1;
                if (candidate >= dot)
                {
                    break;
                }
                if (candidate > label.second_start && candidate < length &&
                    name[candidate - 1] >= 0xD800 && name[candidate - 1] <= 0xDBFF &&
                    name[candidate] >= 0xDC00 && name[candidate] <= 0xDFFF)
                {
                    candidate += 1;
                }
                if (candidate > dot)
                {
                    break;
                }
                std::vector<uint16_t> probe;
                probe.reserve(candidate - label.second_start + suffix.size());
                probe.insert(probe.end(), name + label.second_start, name + candidate);
                probe.insert(probe.end(), suffix.begin(), suffix.end());
                if (reach_desktop_icons_measure(icons, text_measure, probe.data(), probe.size()) >
                    available)
                {
                    break;
                }
                end = candidate;
            }
            label.second_line.assign(name + label.second_start, name + end);
            label.second_line.insert(label.second_line.end(), suffix.begin(), suffix.end());
            reach_desktop_icons_finish_label(&label, icons, text_measure, name);
            return label;
        }
    }
    label.second_line.assign(name + label.second_start, name + length);
    reach_desktop_icons_finish_label(&label, icons, text_measure, name);
    return label;
}

static reach_result reach_desktop_icons_push_line(const reach_desktop_icons *icons,
                                                  const reach_theme *theme, reach_rect_f32 rect,
                                                  const uint16_t *text, size_t length,
                                                  reach_render_command_buffer *commands,
                                                  int32_t alignment = REACH_TEXT_ALIGNMENT_CENTER)
{
    reach_render_command command = {};
    command.type = REACH_RENDER_COMMAND_TEXT;
    command.rect = rect;
    command.text_size = reach_desktop_icons_text_size(icons);
    command.text_weight = REACH_TEXT_WEIGHT_NORMAL;
    command.text_alignment = alignment;
    command.text_ellipsis = 1;
    command.color = theme->text.primary;
    std::copy_n(text, std::min(length, std::size(command.text) - 1), command.text);
    return reach_render_command_buffer_push(commands, &command);
}

static void reach_desktop_icons_label_lines(const reach_desktop_icon &source, size_t *first_length,
                                            const uint16_t **second, size_t *second_length)
{
    const size_t name_length = reach_strlen_utf16(source.item.name);
    *first_length = std::min(source.label.first_length, name_length);
    const size_t second_start =
        std::min(std::max(source.label.second_start, *first_length), name_length);
    *second = source.label.second_line.empty() ? source.item.name + second_start
                                               : source.label.second_line.data();
    *second_length = source.label.second_line.empty() ? name_length - second_start
                                                      : source.label.second_line.size();
}

static reach_result
reach_desktop_icons_push_label_lines(const reach_desktop_icons *icons, const reach_theme *theme,
                                     const uint16_t *name, float top, size_t first_length,
                                     const uint16_t *second, size_t second_length,
                                     reach_render_command_buffer *commands)
{
    const float line_height = reach_desktop_icons_line_height_dp * icons->scale;
    const float padding_y = reach_desktop_icons_label_padding_y_dp * icons->scale;
    const float text_width = reach_desktop_icons_label_width(icons);
    reach_rect_f32 line = {(icons->cell_width - text_width) * 0.5f, top + padding_y, text_width,
                           line_height};
    reach_result result =
        reach_desktop_icons_push_line(icons, theme, line, name, first_length, commands);
    if (second_length > 0 && result == REACH_OK)
    {
        line.y += line_height;
        result = reach_desktop_icons_push_line(icons, theme, line, second, second_length, commands);
    }
    return result;
}

static reach_rect_f32 reach_desktop_icons_label_rect(const reach_desktop_icons *icons, float top,
                                                     size_t second_length)
{
    const float line_height = reach_desktop_icons_line_height_dp * icons->scale;
    const float padding_y = reach_desktop_icons_label_padding_y_dp * icons->scale;
    const float text_width = reach_desktop_icons_label_width(icons);
    return {(icons->cell_width - text_width) * 0.5f, top + padding_y, text_width,
            (second_length > 0 ? 2.0f : 1.0f) * line_height};
}

static reach_result reach_desktop_icons_render_label(const reach_desktop_icons *icons,
                                                     const reach_desktop_icon &source,
                                                     bool selected, bool pill, float top,
                                                     const reach_theme *theme,
                                                     reach_render_command_buffer *commands)
{
    if (!source.label.measured)
    {
        return REACH_OK;
    }
    size_t first_length = 0;
    const uint16_t *second = nullptr;
    size_t second_length = 0;
    reach_desktop_icons_label_lines(source, &first_length, &second, &second_length);
    if (pill)
    {
        const float scale = icons->scale;
        const float line_height = reach_desktop_icons_line_height_dp * scale;
        const float padding_x = reach_desktop_icons_label_padding_x_dp * scale;
        const float padding_y = reach_desktop_icons_label_padding_y_dp * scale;
        const float width = std::ceil(source.label.width) + 2.0f * padding_x;
        reach_render_command background = {};
        background.type = REACH_RENDER_COMMAND_RECT;
        background.rect = {std::floor((icons->cell_width - width) * 0.5f), top, width,
                           (second_length > 0 ? 2.0f : 1.0f) * line_height + 2.0f * padding_y};
        background.radius = REACH_RADIUS_MIN * scale;
        background.color = selected ? theme->accent.fill : theme->surface.base;
        const reach_result result = reach_render_command_buffer_push(commands, &background);
        if (result != REACH_OK)
        {
            return result;
        }
    }
    return reach_desktop_icons_push_label_lines(icons, theme, source.item.name, top, first_length,
                                                second, second_length, commands);
}

static reach_rect_f32 reach_desktop_icons_shadow_bounds(const reach_desktop_icons *icons,
                                                        reach_rect_f32 rect,
                                                        const reach_shadow *shadow)
{
    const reach_shadow_pad pad = reach_theme_shadow_pad(shadow, icons->scale);
    return {rect.x - pad.left, rect.y - pad.top, rect.width + pad.left + pad.right,
            rect.height + pad.top + pad.bottom};
}

static reach_result reach_desktop_icons_begin_shadow_caster(const reach_desktop_icons *icons,
                                                            uint64_t id, uint64_t parent_id,
                                                            reach_rect_f32 bounds,
                                                            const reach_shadow *shadow,
                                                            reach_render_command_buffer *commands)
{
    reach_render_group caster = {};
    caster.id = id;
    caster.parent_id = parent_id;
    caster.bounds = bounds;
    caster.has_shadow = 1;
    caster.shadow = *shadow;
    caster.shadow.offset_x *= icons->scale;
    caster.shadow.offset_y *= icons->scale;
    caster.shadow.blur *= icons->scale;
    return reach_render_command_buffer_begin_group(commands, &caster);
}

static reach_result reach_desktop_icons_begin_shadow_source(const reach_desktop_icons *icons,
                                                            uint64_t id, uint64_t parent_id,
                                                            reach_rect_f32 bounds,
                                                            reach_render_command_buffer *commands)
{
    reach_render_group group = {};
    group.id = id;
    group.parent_id = parent_id;
    group.bounds = bounds;
    return reach_render_command_buffer_begin_group(commands, &group);
}

static reach_result reach_desktop_icons_push_shadowed_icon(const reach_desktop_icons *icons,
                                                           uint64_t caster_id, uint64_t parent_id,
                                                           reach_rect_f32 icon_rect,
                                                           uint64_t icon_id,
                                                           const reach_theme *theme,
                                                           reach_render_command_buffer *commands)
{
    const reach_rect_f32 bounds =
        reach_desktop_icons_shadow_bounds(icons, icon_rect, &theme->shadow);
    reach_result result = reach_desktop_icons_begin_shadow_caster(icons, caster_id, parent_id,
                                                                  bounds, &theme->shadow, commands);
    if (result == REACH_OK)
    {
        reach_render_command_buffer_end_group(commands);
        result = reach_desktop_icons_begin_shadow_source(icons, caster_id + 1, caster_id, bounds,
                                                         commands);
    }
    if (result == REACH_OK)
    {
        reach_render_command command = {};
        command.type = REACH_RENDER_COMMAND_ICON;
        command.rect = icon_rect;
        command.icon_id = icon_id;
        command.color.a = 1.0f;
        result = reach_render_command_buffer_push(commands, &command);
    }
    reach_render_command_buffer_end_group(commands);
    return result;
}

static reach_result reach_desktop_icons_begin_group(const reach_desktop_icons *icons,
                                                    reach_render_command_buffer *commands,
                                                    uint64_t id, reach_rect_f32 rect,
                                                    uint64_t parent_id = 0,
                                                    const reach_motion *opacity = nullptr)
{
    reach_render_group group = {};
    group.id = id;
    group.parent_id = parent_id;
    group.bounds = {0.0f, 0.0f, rect.width, rect.height};
    group.opacity = opacity != nullptr ? *opacity : icons->presence;
    reach_motion_set(&group.x, std::round(rect.x));
    reach_motion_set(&group.y, std::round(rect.y));
    return reach_render_command_buffer_begin_group(commands, &group);
}

static reach_result reach_desktop_icons_push_selection(const reach_desktop_icons *icons,
                                                       const reach_theme *theme,
                                                       reach_rect_f32 rect, float radius,
                                                       reach_render_command_buffer *commands)
{
    reach_render_command command = {};
    command.type = REACH_RENDER_COMMAND_RECT;
    command.rect = rect;
    command.radius = radius * icons->scale;
    command.color = theme->accent.selection;
    return reach_render_command_buffer_push(commands, &command);
}

static reach_result reach_desktop_icons_render_selection(const reach_desktop_icons *icons,
                                                         const reach_theme *theme, uint64_t id,
                                                         reach_rect_f32 rect, float radius,
                                                         const reach_motion *opacity,
                                                         reach_render_command_buffer *commands)
{
    const reach_result result =
        reach_desktop_icons_begin_group(icons, commands, id, rect, 0, opacity);
    if (result == REACH_OK)
    {
        const reach_result pushed = reach_desktop_icons_push_selection(
            icons, theme, {0.0f, 0.0f, rect.width, rect.height}, radius, commands);
        if (pushed != REACH_OK)
        {
            return pushed;
        }
        reach_render_command_buffer_end_group(commands);
    }
    return result;
}

static reach_result reach_desktop_icons_render_icon(const reach_desktop_icons *icons, size_t index,
                                                    const reach_theme *theme, uint64_t group_id,
                                                    reach_rect_f32 cell,
                                                    reach_render_command_buffer *commands,
                                                    uint64_t parent_id = 0)
{
    const reach_desktop_icon &source = icons->list[index];
    if (source.selected)
    {
        cell.x += icons->drag_offset.x;
        cell.y += icons->drag_offset.y;
    }
    reach_result result =
        reach_desktop_icons_begin_group(icons, commands, group_id, cell, parent_id);
    if (result != REACH_OK)
    {
        return result;
    }
    const bool selected = source.selected || index == icons->drop_target;
    if (selected)
    {
        result = reach_desktop_icons_push_selection(
            icons, theme, reach_desktop_icons_square_rect(icons), REACH_RADIUS_SMALL, commands);
    }
    reach_render_command_buffer_end_group(commands);
    if (result != REACH_OK)
    {
        return result;
    }
    size_t first_length = 0;
    const uint16_t *second = nullptr;
    size_t second_length = 0;
    reach_desktop_icons_label_lines(source, &first_length, &second, &second_length);
    const uint64_t icon = reach_desktop_icons_icon_id(icons, index);
    const reach_rect_f32 icon_rect = reach_desktop_icons_icon_rect(icons);
    const float label_top = reach_desktop_icons_metrics(icons).label_top * icons->scale;
    if (icon != 0)
    {
        result = reach_desktop_icons_push_shadowed_icon(icons, group_id + 1, group_id, icon_rect,
                                                        icon, theme, commands);
    }
    if (result == REACH_OK && source.label.measured && !selected && index != icons->editing)
    {
        const reach_rect_f32 bounds = reach_desktop_icons_shadow_bounds(
            icons, reach_desktop_icons_label_rect(icons, label_top, second_length),
            &theme->top_bar_text_shadow);
        result = reach_desktop_icons_begin_shadow_caster(icons, group_id + 3, group_id, bounds,
                                                         &theme->top_bar_text_shadow, commands);
        if (result == REACH_OK)
        {
            reach_render_command_buffer_end_group(commands);
            result = reach_desktop_icons_begin_shadow_source(icons, group_id + 4, group_id + 3,
                                                             bounds, commands);
        }
        if (result == REACH_OK)
        {
            result =
                reach_desktop_icons_push_label_lines(icons, theme, source.item.name, label_top,
                                                     first_length, second, second_length, commands);
        }
        reach_render_command_buffer_end_group(commands);
    }
    if (result == REACH_OK)
    {
        reach_render_group content = {};
        content.id = group_id + 5;
        content.parent_id = group_id;
        content.bounds = {0.0f, 0.0f, cell.width, cell.height};
        result = reach_render_command_buffer_begin_group(commands, &content);
        if (result == REACH_OK && icon != 0)
        {
            reach_render_command command = {};
            command.type = REACH_RENDER_COMMAND_ICON;
            command.rect = icon_rect;
            command.icon_id = icon;
            command.color.a = 1.0f;
            result = reach_render_command_buffer_push(commands, &command);
        }
        if (result == REACH_OK && index != icons->editing)
        {
            result = reach_desktop_icons_render_label(icons, source, selected, selected, label_top,
                                                      theme, commands);
        }
        reach_render_command_buffer_end_group(commands);
    }
    return result;
}

static reach_result reach_desktop_icons_render_more(const reach_desktop_icons *icons,
                                                    const reach_theme *theme,
                                                    reach_render_command_buffer *commands)
{
    const reach_rect_f32 cell = reach_desktop_icons_cell_rect(icons, icons->more.cell);
    reach_result result =
        reach_desktop_icons_begin_group(icons, commands, reach_desktop_icons_more_group, cell);
    if (result != REACH_OK)
    {
        return result;
    }
    const float height =
        (reach_desktop_icons_line_height_dp + 2.0f * reach_desktop_icons_label_padding_y_dp) *
        icons->scale;
    result = reach_desktop_icons_render_label(icons, icons->more, icons->more.selected, true,
                                              std::round((cell.height - height) * 0.5f), theme,
                                              commands);
    reach_render_command_buffer_end_group(commands);
    return result;
}

static reach_rect_f32 reach_desktop_icons_overlay_rect(const reach_desktop_icons *icons,
                                                       size_t index, float top, float text_width,
                                                       float lines)
{
    const float scale = icons->scale;
    const float padding = reach_desktop_icons_overlay_padding_dp * scale;
    const reach_rect_f32 cell = reach_desktop_icons_cell_rect(icons, icons->list[index].cell);
    const float width = std::ceil(
        std::min(text_width + 2.0f * padding, reach_desktop_icons_overlay_max_width_dp * scale));
    const float height =
        std::ceil(lines * reach_desktop_icons_line_height_dp * scale + 2.0f * padding);
    const float x = std::clamp(cell.x + (cell.width - width) * 0.5f, 0.0f,
                               std::max(0.0f, icons->bounds.width - width));
    const float below = cell.y + top;
    const float y = below + height <= icons->bounds.height ? below : cell.y - height;
    return {std::round(x), std::round(std::max(0.0f, y)), width, height};
}

void reach_desktop_icons_arrange_overlays(reach_desktop_icons *icons,
                                          const reach_text_measure_port *text_measure)
{
    if (icons->editing != reach_desktop_icons_none && !icons->list[icons->editing].cell.placed)
    {
        reach_desktop_icons_end_rename(icons, false);
        icons->layout_dirty = false;
    }
    if (icons->editing != reach_desktop_icons_none)
    {
        const float typed =
            reach_desktop_icons_measure(icons, text_measure, icons->edit.text, icons->edit.length);
        icons->edit_rect = reach_desktop_icons_overlay_rect(
            icons, icons->editing, reach_desktop_icons_metrics(icons).label_top * icons->scale,
            std::max(typed + reach_desktop_icons_line_height_dp * icons->scale,
                     reach_desktop_icons_label_width(icons)),
            1.0f);
    }
    icons->tip_shown = icons->tip_shown && icons->list[icons->hovered].cell.placed;
    if (icons->tip_shown)
    {
        const reach_desktop_item &item = icons->list[icons->hovered].item;
        float width = 0.0f;
        float lines = 0.0f;
        for (const uint16_t *line : {item.name, item.type, item.size_text, item.modified_text})
        {
            const size_t length = reach_strlen_utf16(line);
            width = std::max(width, reach_desktop_icons_measure(icons, text_measure, line, length));
            lines += length > 0 ? 1.0f : 0.0f;
        }
        icons->tip_rect = reach_desktop_icons_overlay_rect(
            icons, icons->hovered, icons->cell_height, std::ceil(width) + 1.0f, lines);
    }
}

static reach_result reach_desktop_icons_begin_overlay(const reach_desktop_icons *icons,
                                                      const reach_theme *theme, uint64_t id,
                                                      reach_rect_f32 rect,
                                                      reach_render_command_buffer *commands)
{
    const reach_result result = reach_desktop_icons_begin_group(icons, commands, id, rect);
    if (result == REACH_OK)
    {
        reach_render_command panel = {};
        panel.type = REACH_RENDER_COMMAND_RECT;
        panel.rect = {0.0f, 0.0f, rect.width, rect.height};
        panel.radius = REACH_RADIUS_MIN * icons->scale;
        panel.color = theme->surface.base;
        return reach_render_command_buffer_push(commands, &panel);
    }
    return result;
}

static reach_result reach_desktop_icons_render_edit(const reach_desktop_icons *icons,
                                                    const reach_theme *theme,
                                                    reach_render_command_buffer *commands)
{
    const reach_rect_f32 rect = icons->edit_rect;
    const reach_result result = reach_desktop_icons_begin_overlay(
        icons, theme, reach_desktop_icons_edit_group, rect, commands);
    if (result != REACH_OK)
    {
        return result;
    }
    const float padding = reach_desktop_icons_overlay_padding_dp * icons->scale;
    reach_ui_selection_item_style style = {};
    style.text_size = reach_desktop_icons_text_size(icons);
    style.text_weight = REACH_TEXT_WEIGHT_NORMAL;
    style.accent = theme->accent.fill;
    reach_ui_textbox_state state = {};
    state.text = icons->edit.text;
    state.text_alignment = REACH_TEXT_ALIGNMENT_LEADING;
    state.caret_index = icons->edit.caret;
    state.caret_visible = 1;
    state.text_color = theme->text.primary;
    state.selection_color = theme->accent.selection;
    reach_text_edit_selection_range(&icons->edit, &state.selection_start, &state.selection_end);
    reach_ui_textbox_render(
        commands, {padding, padding, rect.width - 2.0f * padding, rect.height - 2.0f * padding},
        &style, 0.0f, &state);
    reach_render_command_buffer_end_group(commands);
    return REACH_OK;
}

static reach_result reach_desktop_icons_render_tip(const reach_desktop_icons *icons,
                                                   const reach_theme *theme,
                                                   reach_render_command_buffer *commands)
{
    const reach_rect_f32 rect = icons->tip_rect;
    reach_result result = reach_desktop_icons_begin_overlay(
        icons, theme, reach_desktop_icons_tip_group, rect, commands);
    if (result != REACH_OK)
    {
        return result;
    }
    const float padding = reach_desktop_icons_overlay_padding_dp * icons->scale;
    reach_rect_f32 line = {padding, padding, rect.width - 2.0f * padding,
                           reach_desktop_icons_line_height_dp * icons->scale};
    const reach_desktop_item &item = icons->list[icons->hovered].item;
    for (const uint16_t *text : {item.name, item.type, item.size_text, item.modified_text})
    {
        const size_t length = reach_strlen_utf16(text);
        if (length > 0)
        {
            result = reach_desktop_icons_push_line(icons, theme, line, text, length, commands,
                                                   REACH_TEXT_ALIGNMENT_LEADING);
            line.y += line.height;
        }
    }
    reach_render_command_buffer_end_group(commands);
    return result;
}

void reach_desktop_icons_render_dragged(const reach_desktop_icons *icons, const reach_theme *theme,
                                        reach_rect_f32 area, uint64_t parent_id, uint64_t first_id,
                                        reach_render_command_buffer *commands)
{
    if (icons == nullptr || theme == nullptr || commands == nullptr ||
        icons->gesture != REACH_DESKTOP_ICONS_DRAG)
    {
        return;
    }
    for (size_t index = 0; index < icons->list.size(); ++index)
    {
        const reach_desktop_icon &icon = icons->list[index];
        if (icon.selected && icon.cell.placed)
        {
            reach_rect_f32 cell = reach_desktop_icons_cell_rect(icons, icon.cell);
            cell.x += icons->bounds.x;
            cell.y += icons->bounds.y;
            const float x = cell.x + icons->drag_offset.x;
            const float y = cell.y + icons->drag_offset.y;
            if (x >= area.x + area.width || area.x >= x + cell.width || y >= area.y + area.height ||
                area.y >= y + cell.height)
            {
                continue;
            }
            (void)reach_desktop_icons_render_icon(
                icons, index, theme, first_id + reach_desktop_icons_icon_stride * index, cell,
                commands, parent_id);
        }
    }
}

reach_result reach_desktop_icons_render(const reach_desktop_icons *icons, const reach_theme *theme,
                                        reach_render_command_buffer *commands)
{
    if (icons == nullptr || theme == nullptr || commands == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }
    const bool dragging = icons->gesture == REACH_DESKTOP_ICONS_DRAG;
    const bool outlining = dragging && icons->aim_shown &&
                           icons->drop_target == reach_desktop_icons_none &&
                           icons->external_drop_spot == REACH_DESKTOP_DROP_NONE;
    reach_result result = REACH_OK;
    for (size_t index = 0; outlining && index < icons->list.size() && result == REACH_OK; ++index)
    {
        const reach_desktop_cell target = icons->list[index].target;
        if (target.placed)
        {
            const reach_rect_f32 cell = reach_desktop_icons_cell_rect(icons, target);
            reach_rect_f32 square = reach_desktop_icons_square_rect(icons);
            square.x += cell.x;
            square.y += cell.y;
            result = reach_desktop_icons_render_selection(
                icons, theme, reach_desktop_icons_target_group + index, square, REACH_RADIUS_SMALL,
                &icons->aim_opacity, commands);
        }
    }
    if (result == REACH_OK && icons->more.cell.placed)
    {
        result = reach_desktop_icons_render_more(icons, theme, commands);
    }
    for (const bool lifted : {false, true})
    {
        for (size_t index = 0; index < icons->list.size() && result == REACH_OK; ++index)
        {
            const reach_desktop_icon &icon = icons->list[index];
            if (icon.cell.placed && (dragging && icon.selected) == lifted)
            {
                result = reach_desktop_icons_render_icon(
                    icons, index, theme,
                    reach_desktop_icons_icon_group + reach_desktop_icons_icon_stride * index,
                    reach_desktop_icons_cell_rect(icons, icon.cell), commands);
            }
        }
    }
    if (result == REACH_OK && icons->box.width >= 1.0f && icons->box.height >= 1.0f)
    {
        result =
            reach_desktop_icons_render_selection(icons, theme, reach_desktop_icons_box_group,
                                                 icons->box, REACH_RADIUS_MIN, nullptr, commands);
    }
    if (result == REACH_OK && icons->editing != reach_desktop_icons_none)
    {
        result = reach_desktop_icons_render_edit(icons, theme, commands);
    }
    if (result == REACH_OK && icons->tip_shown)
    {
        result = reach_desktop_icons_render_tip(icons, theme, commands);
    }
    return result;
}
