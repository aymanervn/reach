#include "notification_popups_common.h"

#include "reach/core/metrics.h"
#include "reach/core/typography.h"
#include "reach/features/common/notification_text.h"
#include "reach/features/common/popup.h"

#include <math.h>

static reach_result reach_notification_popups_push_texts(const reach_notification_card *card,
                                                         int32_t close_shown,
                                                         const reach_theme *theme, float scale,
                                                         reach_render_command_buffer *commands)
{
    const reach_notification_card_layout *layout = &card->layout;
    const float small_size = REACH_TEXT_SIZE_SMALL * scale;
    const float medium_size = REACH_TEXT_SIZE_MEDIUM * scale;
    reach_result result = reach_notification_push_text(
        commands, layout->app_name, card->record.app_name, small_size, REACH_TEXT_WEIGHT_NORMAL,
        REACH_TEXT_ALIGNMENT_LEADING, theme->text.secondary);
    if (result == REACH_OK && !close_shown)
    {
        result = reach_notification_push_text(commands, layout->time, layout->time_text, small_size,
                                              REACH_TEXT_WEIGHT_NORMAL,
                                              REACH_TEXT_ALIGNMENT_TRAILING, theme->text.secondary);
    }
    if (result == REACH_OK && card->record.line_count > 0)
    {
        result = reach_notification_push_text(commands, layout->title, card->record.lines[0],
                                              medium_size, REACH_TEXT_WEIGHT_BOLD,
                                              REACH_TEXT_ALIGNMENT_LEADING, theme->text.primary);
    }
    for (uint32_t line = 0; line < layout->body_text.line_count && result == REACH_OK; ++line)
    {
        result = reach_notification_push_text(
            commands, layout->body[line], layout->body_text.lines[line], medium_size,
            REACH_TEXT_WEIGHT_NORMAL, REACH_TEXT_ALIGNMENT_LEADING, theme->text.primary);
    }
    if (result == REACH_OK)
    {
        result = reach_notification_push_text(commands, layout->folded, layout->folded_text,
                                              small_size, REACH_TEXT_WEIGHT_NORMAL,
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
    shape.glass = theme->liquid_glass;
    result = reach_render_push_bordered_background(commands, &shape, theme->surface.raised,
                                                   theme->border, reach_border_thickness(scale),
                                                   &theme->shadow, scale);
    if (result == REACH_OK)
    {
        result = reach_notification_push_icon(commands, popups->icons, card->record.aumid,
                                              ctx->icon_size_px, card->layout.icon, theme);
    }
    const int32_t close_shown = !reach_notification_card_exiting(card) &&
                                reach_notification_popups_close_active(popups, card);
    const int32_t close_pressed =
        close_shown && reach_pressable_tracking(&popups->pressable) &&
        !popups->pressable.activation_blocked &&
        popups->pressable.target ==
            reach_notification_card_target(card, REACH_NOTIFICATION_TARGET_CLOSE);
    if (result == REACH_OK)
    {
        result = reach_notification_popups_push_texts(card, close_shown, theme, scale, commands);
    }
    if (result == REACH_OK && close_shown)
    {
        const float close_radius = reach_nested_radius(
            reach_popup_radius(scale), card->layout.close.y, REACH_RADIUS_MIN * scale);
        result = reach_notification_push_close(commands, card->layout.close, close_radius,
                                               REACH_NOTIFICATION_POPUPS_CLOSE_GLYPH_SIZE * scale,
                                               theme);
        if (result == REACH_OK && close_pressed)
        {
            reach_render_command overlay = {};
            overlay.type = REACH_RENDER_COMMAND_RECT;
            overlay.rect = card->layout.close;
            overlay.radius = close_radius;
            overlay.color = theme->pressed_overlay;
            result = reach_render_command_buffer_push(commands, &overlay);
        }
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
