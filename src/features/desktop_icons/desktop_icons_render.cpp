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
static constexpr float reach_desktop_icons_label_gap_dp = 8.0f;
static constexpr float reach_desktop_icons_label_height_dp = 46.0f;
static constexpr float reach_desktop_icons_overlay_max_width_dp = 280.0f;
static constexpr float reach_desktop_icons_overlay_padding_dp = 6.0f;
static constexpr float reach_desktop_icons_icon_top_dp = 8.0f;
static constexpr float reach_desktop_icons_square_margin_dp = 6.0f;
static constexpr float reach_desktop_icons_label_margin_dp = 2.0f;
static constexpr float reach_desktop_icons_label_padding_x_dp = 6.0f;
static constexpr float reach_desktop_icons_label_padding_y_dp = 2.0f;
static constexpr float reach_desktop_icons_line_height_dp = 15.0f;
static constexpr float reach_desktop_icons_glyph_ratio = 0.6f;
static constexpr uint64_t reach_desktop_icons_icon_group = 1;
static constexpr uint64_t reach_desktop_icons_target_group =
    reach_desktop_icons_icon_group + REACH_MAX_DESKTOP_ITEMS;
static constexpr uint64_t reach_desktop_icons_box_group =
    reach_desktop_icons_target_group + REACH_MAX_DESKTOP_ITEMS;
static constexpr uint64_t reach_desktop_icons_more_group = reach_desktop_icons_box_group + 1;
static constexpr uint64_t reach_desktop_icons_edit_group = reach_desktop_icons_more_group + 1;
static constexpr uint64_t reach_desktop_icons_tip_group = reach_desktop_icons_edit_group + 1;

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

reach_desktop_icon_label reach_desktop_icons_wrap(const reach_desktop_icons *icons,
                                                  const reach_text_measure_port *text_measure,
                                                  const uint16_t *name)
{
    const float available = std::floor(reach_desktop_icons_label_width(icons));
    const size_t length = reach_strlen_utf16(name);
    const float full = reach_desktop_icons_measure(icons, text_measure, name, length);
    if (full <= available || length < 2)
    {
        return {length, length, std::min(full, available), true};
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
    const float first = reach_desktop_icons_measure(icons, text_measure, name, label.first_length);
    const float second = reach_desktop_icons_measure(icons, text_measure, name + label.second_start,
                                                     length - label.second_start);
    label.width = std::min(std::max(first, second), available);
    return label;
}

static void reach_desktop_icons_push_line(const reach_desktop_icons *icons,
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
    (void)reach_render_command_buffer_push(commands, &command);
}

static void reach_desktop_icons_render_label(const reach_desktop_icons *icons,
                                             const reach_desktop_icon &source, bool selected,
                                             float top, const reach_theme *theme,
                                             reach_render_command_buffer *commands)
{
    const float scale = icons->scale;
    const uint16_t *name = source.item.name;
    const reach_desktop_icon_label &label = source.label;
    const size_t second_length = reach_strlen_utf16(name + label.second_start);
    const float line_height = reach_desktop_icons_line_height_dp * scale;
    const float padding_x = reach_desktop_icons_label_padding_x_dp * scale;
    const float padding_y = reach_desktop_icons_label_padding_y_dp * scale;
    const float width = std::ceil(label.width) + 2.0f * padding_x;

    reach_render_command pill = {};
    pill.type = REACH_RENDER_COMMAND_RECT;
    pill.rect = {std::floor((icons->cell_width - width) * 0.5f), top, width,
                 (second_length > 0 ? 2.0f : 1.0f) * line_height + 2.0f * padding_y};
    pill.radius = REACH_RADIUS_MIN * scale;
    pill.color = selected ? theme->accent.fill : theme->surface.base;
    (void)reach_render_command_buffer_push(commands, &pill);

    const float text_width = reach_desktop_icons_label_width(icons);
    reach_rect_f32 line = {(icons->cell_width - text_width) * 0.5f, pill.rect.y + padding_y,
                           text_width, line_height};
    reach_desktop_icons_push_line(icons, theme, line, name, label.first_length, commands);
    if (second_length > 0)
    {
        line.y += line_height;
        reach_desktop_icons_push_line(icons, theme, line, name + label.second_start, second_length,
                                      commands);
    }
}

static reach_result reach_desktop_icons_begin_group(const reach_desktop_icons *icons,
                                                    reach_render_command_buffer *commands,
                                                    uint64_t id, reach_rect_f32 rect,
                                                    uint64_t parent_id = 0)
{
    reach_render_group group = {};
    group.id = id;
    group.parent_id = parent_id;
    group.bounds = {0.0f, 0.0f, rect.width, rect.height};
    group.opacity = icons->presence;
    reach_motion_set(&group.x, std::round(rect.x));
    reach_motion_set(&group.y, std::round(rect.y));
    return reach_render_command_buffer_begin_group(commands, &group);
}

static void reach_desktop_icons_push_selection(const reach_desktop_icons *icons,
                                               const reach_theme *theme, reach_rect_f32 rect,
                                               float radius, reach_render_command_buffer *commands)
{
    reach_render_command command = {};
    command.type = REACH_RENDER_COMMAND_RECT;
    command.rect = rect;
    command.radius = radius * icons->scale;
    command.color = theme->accent.selection;
    (void)reach_render_command_buffer_push(commands, &command);
}

static reach_result reach_desktop_icons_render_selection(const reach_desktop_icons *icons,
                                                         const reach_theme *theme, uint64_t id,
                                                         reach_rect_f32 rect, float radius,
                                                         reach_render_command_buffer *commands)
{
    const reach_result result = reach_desktop_icons_begin_group(icons, commands, id, rect);
    if (result == REACH_OK)
    {
        reach_desktop_icons_push_selection(icons, theme, {0.0f, 0.0f, rect.width, rect.height},
                                           radius, commands);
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
    const reach_result result =
        reach_desktop_icons_begin_group(icons, commands, group_id, cell, parent_id);
    if (result != REACH_OK)
    {
        return result;
    }
    const bool selected = source.selected || index == icons->drop_target;
    if (selected)
    {
        reach_desktop_icons_push_selection(icons, theme, reach_desktop_icons_square_rect(icons),
                                           REACH_RADIUS_SMALL, commands);
    }
    reach_render_command icon = {};
    icon.type = REACH_RENDER_COMMAND_ICON;
    icon.rect = reach_desktop_icons_icon_rect(icons);
    icon.icon_id = reach_desktop_icons_icon_id(icons, index);
    icon.color.a = 1.0f;
    if (icon.icon_id != 0)
    {
        (void)reach_render_command_buffer_push(commands, &icon);
    }
    if (index != icons->editing)
    {
        reach_desktop_icons_render_label(
            icons, source, selected, reach_desktop_icons_metrics(icons).label_top * icons->scale,
            theme, commands);
    }
    reach_render_command_buffer_end_group(commands);
    return REACH_OK;
}

static reach_result reach_desktop_icons_render_more(const reach_desktop_icons *icons,
                                                    const reach_theme *theme,
                                                    reach_render_command_buffer *commands)
{
    const reach_rect_f32 cell = reach_desktop_icons_cell_rect(icons, icons->more.cell);
    const reach_result result =
        reach_desktop_icons_begin_group(icons, commands, reach_desktop_icons_more_group, cell);
    if (result != REACH_OK)
    {
        return result;
    }
    const float height =
        (reach_desktop_icons_line_height_dp + 2.0f * reach_desktop_icons_label_padding_y_dp) *
        icons->scale;
    reach_desktop_icons_render_label(icons, icons->more, icons->more.selected,
                                     std::round((cell.height - height) * 0.5f), theme, commands);
    reach_render_command_buffer_end_group(commands);
    return REACH_OK;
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
    return {std::round(x), std::round(y), width, height};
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
        (void)reach_render_command_buffer_push(commands, &panel);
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
    const reach_result result = reach_desktop_icons_begin_overlay(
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
            reach_desktop_icons_push_line(icons, theme, line, text, length, commands,
                                          REACH_TEXT_ALIGNMENT_LEADING);
            line.y += line.height;
        }
    }
    reach_render_command_buffer_end_group(commands);
    return REACH_OK;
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
            (void)reach_desktop_icons_render_icon(icons, index, theme, first_id + index, cell,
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
    reach_result result = REACH_OK;
    for (size_t index = 0; dragging && index < icons->list.size() && result == REACH_OK; ++index)
    {
        const reach_desktop_cell target = icons->list[index].target;
        if (target.placed && icons->drop_target == reach_desktop_icons_none)
        {
            const reach_rect_f32 cell = reach_desktop_icons_cell_rect(icons, target);
            reach_rect_f32 square = reach_desktop_icons_square_rect(icons);
            square.x += cell.x;
            square.y += cell.y;
            result = reach_desktop_icons_render_selection(icons, theme,
                                                          reach_desktop_icons_target_group + index,
                                                          square, REACH_RADIUS_SMALL, commands);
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
                    icons, index, theme, reach_desktop_icons_icon_group + index,
                    reach_desktop_icons_cell_rect(icons, icon.cell), commands);
            }
        }
    }
    if (result == REACH_OK && icons->box.width >= 1.0f && icons->box.height >= 1.0f)
    {
        result = reach_desktop_icons_render_selection(icons, theme, reach_desktop_icons_box_group,
                                                      icons->box, REACH_RADIUS_MIN, commands);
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
