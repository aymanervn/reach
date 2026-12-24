#include "open_with_internal.h"
#include "open_with_common.h"

#include "reach/core/geometry.h"
#include "reach/core/typography.h"
#include "reach/features/common/ui_controls.h"

#include <math.h>

static const uint64_t REACH_OPEN_WITH_BACKGROUND_ID = UINT64_C(0x7300000000000000);
static const uint64_t REACH_OPEN_WITH_CHROME_ID = UINT64_C(0x7300000000000010);
static const uint64_t REACH_OPEN_WITH_VIEWPORT_ID = UINT64_C(0x7300000000000020);
static const uint64_t REACH_OPEN_WITH_SCROLLBAR_ID = UINT64_C(0x7300000000000028);
static const uint64_t REACH_OPEN_WITH_TARGET_ID = UINT64_C(0x7300000000000100);
static const uint64_t REACH_OPEN_WITH_TARGET_ID_STRIDE = 4;

static const float REACH_OPEN_WITH_ICON_DP = 24.0f;
static const float REACH_OPEN_WITH_ICON_INSET_DP = 10.0f;
static const float REACH_OPEN_WITH_BADGE_WIDTH_DP = 92.0f;
static const int32_t REACH_OPEN_WITH_ICON_REQUEST_PX = 48;

struct reach_open_with_painter
{
    const reach_open_with *open_with;
    const reach_theme *theme;
    float scale;
    reach_render_command_buffer *commands;
};

struct reach_open_with_text_style
{
    float size_dp;
    int32_t weight;
    int32_t alignment;
    reach_color color;
};

static reach_rect_f32 reach_open_with_local(const reach_open_with *open_with, reach_rect_f32 rect)
{
    rect.x -= open_with->layout.bounds.x;
    rect.y -= open_with->layout.bounds.y;
    return rect;
}

static reach_result reach_open_with_push_text(const reach_open_with_painter &painter,
                                              reach_rect_f32 rect, const uint16_t *text,
                                              const reach_open_with_text_style &style)
{
    reach_render_command command = {};
    command.type = REACH_RENDER_COMMAND_TEXT;
    command.rect = rect;
    command.color = style.color;
    command.text_size = style.size_dp * painter.scale;
    command.text_weight = style.weight;
    command.text_alignment = style.alignment;
    command.text_ellipsis = 1;
    reach_copy_utf16(command.text, 260, text);
    return reach_render_command_buffer_push(painter.commands, &command);
}

static reach_result reach_open_with_push_chrome(const reach_open_with_painter &painter)
{
    const reach_open_with *open_with = painter.open_with;
    const reach_open_with_layout &layout = open_with->layout;
    const reach_theme *theme = painter.theme;
    reach_render_group chrome = {};
    chrome.id = REACH_OPEN_WITH_CHROME_ID;
    chrome.bounds = {0.0f, 0.0f, layout.bounds.width, layout.bounds.height};
    reach_result result = reach_render_command_buffer_begin_group(painter.commands, &chrome);
    if (result != REACH_OK)
    {
        return result;
    }
    result = reach_open_with_push_text(painter, reach_open_with_local(open_with, layout.title),
                                       (const uint16_t *)u"Open with",
                                       {REACH_TEXT_SIZE_LARGE, REACH_TEXT_WEIGHT_SEMIBOLD,
                                        REACH_TEXT_ALIGNMENT_LEADING, theme->text.primary});
    if (result == REACH_OK)
    {
        const int32_t failed = open_with->request.previous_open_failed;
        result = reach_open_with_push_text(
            painter, reach_open_with_local(open_with, layout.subtitle),
            failed ? (const uint16_t *)u"That app could not open the file. Choose another one."
                   : open_with->request.file_name,
            {REACH_TEXT_SIZE_SMALL, REACH_TEXT_WEIGHT_NORMAL, REACH_TEXT_ALIGNMENT_LEADING,
             failed ? theme->danger : theme->text.secondary});
    }
    if (result == REACH_OK && open_with->request.handler_count == 0)
    {
        result =
            reach_open_with_push_text(painter, reach_open_with_local(open_with, layout.viewport),
                                      (const uint16_t *)u"No suggested apps for this file",
                                      {REACH_TEXT_SIZE_MEDIUM, REACH_TEXT_WEIGHT_NORMAL,
                                       REACH_TEXT_ALIGNMENT_CENTER, theme->text.secondary});
    }
    if (result == REACH_OK)
    {
        const reach_rect_f32 line = reach_open_with_local(open_with, layout.separator);
        result = reach_ui_separator_render(
            painter.commands, reach_ui_horizontal_separator_bounds(line.x, line.y, line.width),
            reach_ui_separator_color(theme));
    }
    reach_render_command_buffer_end_group(painter.commands);
    return result;
}

static reach_result reach_open_with_push_icon(const reach_open_with_painter &painter,
                                              reach_rect_f32 rect,
                                              const reach_file_handler *handler)
{
    reach_render_command command = {};
    command.rect = rect;
    command.icon_id = handler != nullptr && handler->icon_ref[0] != 0
                          ? reach_icon_service_get(painter.open_with->icons, handler->icon_ref,
                                                   REACH_OPEN_WITH_ICON_REQUEST_PX)
                          : 0;
    if (command.icon_id != 0)
    {
        command.type = REACH_RENDER_COMMAND_ICON;
        command.color.a = 1.0f;
    }
    else
    {
        command.type = REACH_RENDER_COMMAND_VECTOR_ICON;
        command.icon_id =
            handler != nullptr ? REACH_VECTOR_ICON_EXECUTABLE : REACH_VECTOR_ICON_SEARCH;
        command.color = painter.theme->text.secondary;
    }
    return reach_render_command_buffer_push(painter.commands, &command);
}

static reach_result reach_open_with_push_highlights(const reach_open_with_painter &painter,
                                                    size_t target, reach_rect_f32 row,
                                                    uint64_t parent_id, uint64_t id)
{
    const reach_open_with_layout &layout = painter.open_with->layout;
    const float radius = reach_nested_radius(painter.theme->radius_large * painter.scale,
                                             layout.viewport.x - layout.bounds.x,
                                             painter.theme->radius_min * painter.scale);
    reach_render_group placement = {};
    placement.bounds = row;
    placement.parent_id = parent_id;
    if (target == painter.open_with->selected)
    {
        reach_motion opaque = {};
        reach_motion_set(&opaque, 1.0f);
        reach_result result =
            reach_ui_feedback_render(painter.commands, id, row, radius,
                                     painter.theme->accent.selection, &opaque, &placement);
        if (result != REACH_OK)
        {
            return result;
        }
    }
    return reach_ui_feedback_render(painter.commands, id + 1, row, radius,
                                    painter.theme->accent.fill, &painter.open_with->hover[target],
                                    &placement);
}

static reach_result reach_open_with_push_target(const reach_open_with_painter &painter,
                                                size_t target, uint64_t parent_id)
{
    const reach_open_with *open_with = painter.open_with;
    const reach_file_handler *handler =
        target < open_with->request.handler_count ? &open_with->request.handlers[target] : nullptr;
    const reach_rect_f32 row =
        reach_open_with_local(open_with, reach_open_with_target_bounds(open_with, target));
    const uint64_t id =
        REACH_OPEN_WITH_TARGET_ID + (uint64_t)target * REACH_OPEN_WITH_TARGET_ID_STRIDE;
    reach_result result = reach_open_with_push_highlights(painter, target, row, parent_id, id);
    if (result != REACH_OK)
    {
        return result;
    }

    reach_render_group content = {};
    content.id = id + 2;
    content.parent_id = parent_id;
    content.bounds = row;
    result = reach_render_command_buffer_begin_group(painter.commands, &content);
    if (result != REACH_OK)
    {
        return result;
    }
    const float inset = REACH_OPEN_WITH_ICON_INSET_DP * painter.scale;
    const float icon = REACH_OPEN_WITH_ICON_DP * painter.scale;
    const float badge = handler != nullptr && handler->recommended
                            ? REACH_OPEN_WITH_BADGE_WIDTH_DP * painter.scale
                            : 0.0f;
    const float text_x = row.x + inset * 2.0f + icon;
    const float text_right = row.x + row.width - inset;
    result = reach_open_with_push_icon(
        painter, {row.x + inset, row.y + (row.height - icon) * 0.5f, icon, icon}, handler);
    if (result == REACH_OK)
    {
        result = reach_open_with_push_text(
            painter, {text_x, row.y, fmaxf(0.0f, text_right - badge - text_x), row.height},
            handler != nullptr ? handler->name : (const uint16_t *)u"Choose another app on this PC",
            {REACH_TEXT_SIZE_MEDIUM, REACH_TEXT_WEIGHT_NORMAL, REACH_TEXT_ALIGNMENT_LEADING,
             painter.theme->text.primary});
    }
    if (result == REACH_OK && badge > 0.0f)
    {
        result = reach_open_with_push_text(painter, {text_right - badge, row.y, badge, row.height},
                                           (const uint16_t *)u"Recommended",
                                           {REACH_TEXT_SIZE_SMALL, REACH_TEXT_WEIGHT_NORMAL,
                                            REACH_TEXT_ALIGNMENT_TRAILING,
                                            painter.theme->text.secondary});
    }
    reach_render_command_buffer_end_group(painter.commands);
    return result;
}

static reach_result reach_open_with_push_list(const reach_open_with_painter &painter)
{
    const reach_open_with *open_with = painter.open_with;
    reach_scroll_view_group viewport = {};
    viewport.id = REACH_OPEN_WITH_VIEWPORT_ID;
    viewport.bounds = reach_open_with_local(open_with, open_with->layout.viewport);
    reach_result result =
        reach_scroll_view_push_viewport(&open_with->scroll, &viewport, painter.commands);
    for (size_t index = 0; result == REACH_OK && index < open_with->request.handler_count; ++index)
    {
        result = reach_open_with_push_target(painter, index, viewport.id + 1);
    }
    if (result != REACH_OK)
    {
        return result;
    }
    reach_motion opaque = {};
    reach_motion_set(&opaque, 1.0f);
    reach_scroll_view_group scrollbar = {};
    scrollbar.id = REACH_OPEN_WITH_SCROLLBAR_ID;
    scrollbar.opacity = &opaque;
    return reach_scroll_view_push_scrollbar(&open_with->scroll, open_with->layout.bounds,
                                            {reach_color{}, painter.theme->text.secondary},
                                            &scrollbar, reach_motion_now_seconds(),
                                            painter.commands);
}

reach_result reach_open_with_append_render_commands(reach_open_with *open_with,
                                                    const reach_theme *theme, float dpi_scale,
                                                    reach_render_command_buffer *out_commands)
{
    if (open_with == nullptr || theme == nullptr || out_commands == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }
    reach_render_command_buffer_clear(out_commands);
    const reach_rect_f32 &bounds = open_with->layout.bounds;
    if (open_with->request.generation == 0 || bounds.width <= 0.0f || bounds.height <= 0.0f)
    {
        return REACH_OK;
    }
    const reach_open_with_painter painter = {open_with, theme, dpi_scale > 0.0f ? dpi_scale : 1.0f,
                                             out_commands};
    reach_rect_motion background = {};
    reach_motion_set(&background.x, 0.0f);
    reach_motion_set(&background.y, 0.0f);
    reach_motion_set(&background.width, bounds.width);
    reach_motion_set(&background.height, bounds.height);
    reach_result result = reach_ui_motion_background_render(
        out_commands, &background, theme->radius_large * painter.scale,
        reach_theme_border_thickness(theme, painter.scale), theme->surface.base, theme->border,
        &theme->shadow, painter.scale, REACH_OPEN_WITH_BACKGROUND_ID, 0, theme->glass);
    if (result == REACH_OK)
    {
        result = reach_open_with_push_chrome(painter);
    }
    if (result == REACH_OK)
    {
        result = reach_open_with_push_target(painter, open_with->request.handler_count, 0);
    }
    if (result == REACH_OK && open_with->layout.viewport.height > 0.0f)
    {
        result = reach_open_with_push_list(painter);
    }
    return result;
}
