#include "notification_popups_common.h"

#include "reach/core/metrics.h"
#include "reach/core/typography.h"
#include "reach/features/common/notification_text.h"
#include "reach/features/common/popup.h"

#include <math.h>

static const float REACH_NOTIFICATION_POPUPS_CLOSE_FILL_ALPHA = 0.12f;

static reach_result reach_notification_popups_push_text(reach_render_command_buffer *commands,
                                                        reach_rect_f32 rect, const uint16_t *text,
                                                        float size, int32_t weight,
                                                        int32_t alignment, reach_color color)
{
    if (text[0] == 0 || rect.width <= 0.0f)
    {
        return REACH_OK;
    }
    reach_render_command command = {};
    command.type = REACH_RENDER_COMMAND_TEXT;
    command.rect = rect;
    command.text_size = size;
    command.text_weight = weight;
    command.text_alignment = alignment;
    command.text_ellipsis = 1;
    command.color = color;
    (void)reach_copy_utf16(command.text, 260, text);
    return reach_render_command_buffer_push(commands, &command);
}

static reach_result reach_notification_popups_push_close(const reach_notification_card *card,
                                                         const reach_theme *theme, float scale,
                                                         reach_render_command_buffer *commands)
{
    const reach_rect_f32 bounds = card->layout.close;
    reach_render_command shape = {};
    shape.type = REACH_RENDER_COMMAND_RECT;
    shape.rect = bounds;
    shape.radius =
        fminf(bounds.height * 0.5f,
              reach_nested_radius(reach_popup_radius(scale), bounds.y, REACH_RADIUS_MIN * scale));
    shape.color = theme->text.secondary;
    shape.color.a = REACH_NOTIFICATION_POPUPS_CLOSE_FILL_ALPHA;
    reach_result result = reach_render_command_buffer_push(commands, &shape);
    if (result != REACH_OK)
    {
        return result;
    }
    float size = REACH_NOTIFICATION_POPUPS_CLOSE_GLYPH_SIZE * scale;
    reach_render_command glyph = {};
    glyph.type = REACH_RENDER_COMMAND_VECTOR_ICON;
    glyph.icon_id = REACH_VECTOR_ICON_CLOSE;
    glyph.rect = {bounds.x + (bounds.width - size) * 0.5f, bounds.y + (bounds.height - size) * 0.5f,
                  size, size};
    glyph.color = theme->text.secondary;
    return reach_render_command_buffer_push(commands, &glyph);
}

static reach_result reach_notification_popups_push_texts(const reach_notification_card *card,
                                                         const reach_theme *theme, float scale,
                                                         reach_render_command_buffer *commands)
{
    const reach_notification_card_layout *layout = &card->layout;
    const float small_size = REACH_TEXT_SIZE_SMALL * scale;
    const float medium_size = REACH_TEXT_SIZE_MEDIUM * scale;
    reach_result result = reach_notification_popups_push_text(
        commands, layout->app_name, card->record.app_name, small_size, REACH_TEXT_WEIGHT_NORMAL,
        REACH_TEXT_ALIGNMENT_LEADING, theme->text.secondary);
    if (result == REACH_OK && !card->hovered)
    {
        result = reach_notification_popups_push_text(
            commands, layout->time, layout->time_text, small_size, REACH_TEXT_WEIGHT_NORMAL,
            REACH_TEXT_ALIGNMENT_TRAILING, theme->text.secondary);
    }
    if (result == REACH_OK && card->record.line_count > 0)
    {
        result = reach_notification_popups_push_text(
            commands, layout->title, card->record.lines[0], medium_size, REACH_TEXT_WEIGHT_BOLD,
            REACH_TEXT_ALIGNMENT_LEADING, theme->text.primary);
    }
    for (uint32_t line = 0; line < layout->body_line_count && result == REACH_OK; ++line)
    {
        result = reach_notification_popups_push_text(
            commands, layout->body[line], layout->body_text[line], medium_size,
            REACH_TEXT_WEIGHT_NORMAL, REACH_TEXT_ALIGNMENT_LEADING, theme->text.primary);
    }
    if (result == REACH_OK)
    {
        result = reach_notification_popups_push_text(
            commands, layout->folded, layout->folded_text, small_size, REACH_TEXT_WEIGHT_NORMAL,
            REACH_TEXT_ALIGNMENT_TRAILING, theme->text.secondary);
    }
    return result;
}

static reach_result reach_notification_popups_render_card(
    const reach_notification_popups *popups, const reach_notification_card *card,
    const reach_notification_popups_render_context *ctx, reach_render_command_buffer *commands)
{
    const reach_theme *theme = ctx->theme;
    const float scale = popups->state.scale;
    const reach_rect_f32 bounds = card->layout.bounds;
    const float slide = REACH_NOTIFICATION_POPUPS_SLIDE_DISTANCE * scale;
    const reach_shadow_pad pad = reach_theme_shadow_pad(&theme->shadow, scale);
    const float left = ceilf(pad.left);
    const float top = ceilf(pad.top);

    reach_render_group group = {};
    group.id = card->render_id;
    group.bounds = {-left, -top, left + ceilf(bounds.width + pad.right),
                    top + ceilf(bounds.height + pad.bottom)};
    group.x = reach_motion_affine(&card->enter_progress, -slide, slide);
    group.y = card->y;
    group.opacity = reach_notification_card_exiting(card)
                        ? reach_motion_affine(&card->exit_progress, -1.0f, 1.0f)
                        : card->enter_progress;
    reach_result result = reach_render_command_buffer_begin_group(commands, &group);
    if (result != REACH_OK)
    {
        return result;
    }

    reach_render_command shape = {};
    shape.type = REACH_RENDER_COMMAND_RECT;
    shape.rect = bounds;
    shape.radius = fminf(reach_popup_radius(scale), bounds.height * 0.5f);
    shape.glass = theme->glass;
    result = reach_render_push_bordered_background(commands, &shape, theme->surface.raised,
                                                   theme->border, reach_border_thickness(scale),
                                                   &theme->shadow, scale);
    if (result == REACH_OK)
    {
        result = reach_notification_push_icon(commands, popups->icons, card->record.aumid,
                                              ctx->icon_size_px, card->layout.icon, theme);
    }
    if (result == REACH_OK)
    {
        result = reach_notification_popups_push_texts(card, theme, scale, commands);
    }
    if (result == REACH_OK && card->hovered)
    {
        result = reach_notification_popups_push_close(card, theme, scale, commands);
    }
    reach_render_command_buffer_end_group(commands);
    return result;
}

reach_result reach_notification_popups_append_render_commands(
    const reach_notification_popups *popups, const reach_notification_popups_render_context *ctx,
    reach_render_command_buffer *out_commands)
{
    if (popups == nullptr || ctx == nullptr || ctx->theme == nullptr || out_commands == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }
    for (uint32_t index = popups->state.card_count; index > 0; --index)
    {
        reach_result result = reach_notification_popups_render_card(
            popups, &popups->state.cards[index - 1], ctx, out_commands);
        if (result != REACH_OK)
        {
            return result;
        }
    }
    return REACH_OK;
}
