#include "context_menu_internal.h"
#include "context_menu_common.h"

#include "reach/core/geometry.h"
#include "reach/core/typography.h"
#include "reach/features/common/ui_controls.h"
#include "reach/features/common/window_thumbnail.h"

#include <math.h>
#include "reach/core/metrics.h"

static reach_result reach_preview_push_grouped(reach_render_command_buffer *out,
                                               const reach_render_group *group,
                                               const reach_render_command *command)
{
    reach_result result = reach_render_command_buffer_begin_group(out, group);
    if (result != REACH_OK)
        return result;
    result = reach_render_command_buffer_push(out, command);
    reach_render_command_buffer_end_group(out);
    return result;
}

static reach_result reach_preview_push_nav_button(reach_render_command_buffer *out, uint64_t id,
                                                  uint64_t parent_id, const reach_theme *theme,
                                                  float scale, const reach_motion &x, float y,
                                                  float nav_width, float nav_height,
                                                  float corner_radius, int32_t left_arrow,
                                                  int32_t enabled, int32_t hovered)
{
    reach_render_group button = {};
    button.id = id;
    button.parent_id = parent_id;
    button.bounds = {0.0f, 0.0f, fmaxf(1.0f, ceilf(nav_width)), fmaxf(1.0f, ceilf(nav_height))};
    button.x = x;
    reach_motion_set(&button.y, y);
    reach_result result = reach_render_command_buffer_begin_group(out, &button);
    if (result != REACH_OK)
        return result;
    if (enabled && hovered)
    {
        float inset = 3.0f * scale;
        float w = fmaxf(0.0f, nav_width - inset * 2.0f);
        float h = fmaxf(0.0f, nav_height - inset * 2.0f);
        if (w > 0.0f && h > 0.0f)
        {
            reach_render_command fill = {};
            fill.type = REACH_RENDER_COMMAND_RECT;
            fill.rect = {inset, inset, w, h};
            fill.radius = fmaxf(REACH_RADIUS_MIN * scale, corner_radius - inset);
            fill.color = theme->fill.secondary;
            result = reach_render_command_buffer_push(out, &fill);
        }
    }
    reach_render_command_buffer_end_group(out);
    if (result != REACH_OK)
        return result;

    float glyph_size =
        fmaxf(1.0f, roundf(fminf(11.0f * scale, fminf(nav_width, nav_height) * 0.45f)));
    reach_render_group icon_group = {};
    icon_group.id = id + 1;
    icon_group.parent_id = button.id;
    icon_group.bounds = {0.0f, 0.0f, glyph_size, glyph_size};
    reach_motion_set(&icon_group.x, (nav_width - glyph_size) * 0.5f);
    reach_motion_set(&icon_group.y, (nav_height - glyph_size) * 0.5f);
    if (left_arrow)
        reach_motion_set(&icon_group.rotation, 180.0f);
    reach_render_command icon = {};
    icon.type = REACH_RENDER_COMMAND_VECTOR_ICON;
    icon.icon_id = REACH_VECTOR_ICON_ARROW_RIGHT;
    icon.rect = {0.0f, 0.0f, glyph_size, glyph_size};
    icon.color = enabled ? theme->text.primary : theme->text.tertiary;
    return reach_preview_push_grouped(out, &icon_group, &icon);
}

reach_result reach_context_menu_render_previews(reach_context_menu *menu,
                                                const reach_context_menu_render_context *ctx,
                                                reach_render_command_buffer *out)
{
    const auto *theme = ctx->theme;
    const auto &state = menu->state;
    const auto &layout = menu->previews;
    float scale = state.dpi_scale;
    float card_scale = layout.card_scale;
    const float layout_notch = reach_popup_notch_height_scaled(scale);
    const float left_notch = state.drop_direction == REACH_POPUP_DROP_RIGHT ? layout_notch : 0.0f;
    const float right_notch = state.drop_direction == REACH_POPUP_DROP_LEFT ? layout_notch : 0.0f;
    reach_render_command_buffer_clear(out);
    float minimum = 0, maximum_width = 0;
    if (reach_motion_range(&layout.body.width, &minimum, &maximum_width) != REACH_OK)
        return REACH_INVALID_ARGUMENT;
    float minimum_height = 0, maximum_height = 0;
    if (reach_motion_range(&layout.body.height, &minimum_height, &maximum_height) != REACH_OK)
        return REACH_INVALID_ARGUMENT;
    reach_render_group body = {};
    body.id = 1;
    body.bounds = {0, 0, fmaxf(1, ceilf(maximum_width)), fmaxf(1, ceilf(maximum_height))};
    body.x = layout.body.x;
    body.y = layout.body.y;
    reach_result result = reach_render_command_buffer_begin_group(out, &body);
    reach_render_command_buffer_end_group(out);
    if (result != REACH_OK)
        return result;

    reach_popup_background_input popup = {};
    popup.theme = theme;
    popup.bounds = {0, 0, maximum_width, maximum_height};
    popup.notch_side = reach_popup_notch_side(state.drop_direction);
    popup.dpi_scale = scale;
    popup.hide_notch = 1;
    popup.background_color_override = theme->surface.base;
    popup.has_background_color_override = 1;
    popup.glass = theme->glass;
    popup.corner_radius = layout.label_mode ? 0.0f : REACH_RADIUS_MEDIUM * scale;
    result = reach_popup_push_width_background(&popup, &layout.body.width, &layout.body.height,
                                               &layout.notch, body.id, 8, out);
    if (result != REACH_OK)
        return result;

    if (layout.label_mode)
    {
        if (menu->request.label[0] == 0)
            return REACH_OK;
        reach_render_group label = {};
        label.id = 4;
        label.parent_id = body.id;
        label.bounds = {0, 0, ceilf(layout.label_width) + 1, ceilf(layout.label_height)};
        label.x = reach_motion_affine(&menu->width, .5f,
                                      .5f * (left_notch - right_notch) - layout.label_width * .5f);
        reach_motion_set(&label.y, layout.header_y);
        label.opacity = menu->reflow;
        reach_render_command text = {};
        text.type = REACH_RENDER_COMMAND_TEXT;
        text.rect = {0, 0, ceilf(layout.label_width) + 1, layout.label_height};
        text.color = theme->text.primary;
        text.text_size = reach_context_menu_label_text_size * scale;
        text.text_weight = REACH_TEXT_WEIGHT_NORMAL;
        text.text_alignment = REACH_TEXT_ALIGNMENT_CENTER;
        text.text_ellipsis = 1;
        reach_copy_utf16(text.text, REACH_MENU_TEXT_CAPACITY, menu->request.label);
        return reach_preview_push_grouped(out, &label, &text);
    }

    reach_shadow_pad pill_pad = reach_theme_shadow_pad(&theme->shadow, card_scale);
    float thumb_radius =
        reach_nested_radius(REACH_RADIUS_MEDIUM, REACH_BORDER_THICKNESS, REACH_RADIUS_MIN) *
        card_scale;
    float pill_border = reach_border_thickness(card_scale);
    for (size_t visible = 0; visible < layout.count; ++visible)
    {
        const auto &card = layout.cards[visible];
        const auto *label = state.item_titles[card.index][0] ? state.item_titles[card.index]
                                                             : (const uint16_t *)u"App";
        const auto *path = reach_context_menu_preview_icon_path(menu, card.window);
        uint64_t icon =
            path && path[0] ? reach_icon_service_get(menu->icons, path, ctx->icon_size_px) : 0;
        float icon_size = fminf(48.0f * card_scale, fminf(card.slot_width, card.height));

        reach_render_group frame = {};
        frame.id = card.render_id;
        frame.parent_id = body.id;
        frame.bounds = {0.0f, 0.0f, fmaxf(1.0f, ceilf(card.slot_width)),
                        fmaxf(1.0f, ceilf(card.height))};
        frame.x = card.motion.x;
        frame.y = card.motion.y;
        frame.scale = card.size;
        result = reach_render_command_buffer_begin_group(out, &frame);
        if (result != REACH_OK)
            return result;

        if (!card.live)
        {
            reach_render_command plate = {};
            plate.type = REACH_RENDER_COMMAND_RECT;
            plate.rect = {0.0f, 0.0f, card.slot_width, card.height};
            plate.radius = thumb_radius;
            plate.color = theme->surface.item;
            result = reach_render_command_buffer_push(out, &plate);
            if (result == REACH_OK && icon != 0 && icon_size > 0.0f)
            {
                reach_render_command image = {};
                image.type = REACH_RENDER_COMMAND_ICON;
                image.rect = {(card.slot_width - icon_size) * 0.5f,
                              (card.height - icon_size) * 0.5f, icon_size, icon_size};
                image.icon_id = icon;
                image.color = {1, 1, 1, 1};
                result = reach_render_command_buffer_push(out, &image);
            }
        }
        reach_render_command_buffer_end_group(out);
        if (result != REACH_OK)
            return result;

        if (card.live && card.window != 0 && card.source_width > 0.0f && card.source_height > 0.0f)
        {
            reach_render_group thumb = {};
            thumb.id = card.render_id + 2;
            thumb.parent_id = frame.id;
            thumb.bounds = {0.0f, 0.0f, fmaxf(1.0f, ceilf(card.source_width)),
                            fmaxf(1.0f, ceilf(card.source_height))};
            reach_motion_set(&thumb.x, card.thumb_x);
            reach_motion_set(&thumb.y, card.thumb_y);
            thumb.has_clip = 1;
            thumb.clip = {card.thumb_x, card.thumb_y, card.source_width, card.source_height};
            thumb.clip_radius = thumb_radius;
            reach_window_thumbnail thumbnail = {};
            thumbnail.window = card.window;
            thumbnail.icon_id = icon;
            thumbnail.placeholder = theme->surface.item;
            thumbnail.content = {0.0f, 0.0f, card.source_width, card.source_height};
            result = reach_window_thumbnail_push(out, &thumb, &thumbnail);
            if (result != REACH_OK)
                return result;
        }

        if (card.pill_width <= 0.0f || card.pill_height <= 0.0f)
            continue;

        reach_render_group pill_group = {};
        pill_group.id = card.render_id + 4;
        pill_group.parent_id = frame.id;
        pill_group.bounds = {-pill_pad.left, -pill_pad.top,
                             ceilf(card.pill_width + pill_pad.left + pill_pad.right),
                             ceilf(card.pill_height + pill_pad.top + pill_pad.bottom)};
        reach_motion_set(&pill_group.x, card.pill_x);
        reach_motion_set(&pill_group.y, card.pill_y);
        result = reach_render_command_buffer_begin_group(out, &pill_group);
        if (result != REACH_OK)
            return result;

        reach_render_command pill_shape = {};
        pill_shape.type = REACH_RENDER_COMMAND_RECT;
        pill_shape.rect = {0.0f, 0.0f, card.pill_width, card.pill_height};
        pill_shape.radius = card.pill_height * 0.5f;
        result = reach_render_push_bordered_background(out, &pill_shape, theme->surface.base,
                                                       theme->border, pill_border, &theme->shadow,
                                                       card_scale);

        float left_inset = 10.0f * card_scale;
        float text_gap = 4.0f * card_scale;
        float label_width = card.close_local.x - left_inset - text_gap;
        if (result == REACH_OK && label_width > 0.0f)
        {
            reach_render_command text = {};
            text.type = REACH_RENDER_COMMAND_TEXT;
            text.rect = {left_inset, 0.0f, label_width, card.pill_height};
            text.color = theme->text.primary;
            text.text_color = text.color;
            text.text_size = reach_context_menu_label_text_size * card_scale;
            text.text_weight = REACH_TEXT_WEIGHT_SEMIBOLD;
            text.text_alignment = REACH_TEXT_ALIGNMENT_LEADING;
            text.text_ellipsis = 1;
            reach_copy_utf16(text.text, REACH_MENU_TEXT_CAPACITY, label);
            result = reach_render_command_buffer_push(out, &text);
        }

        float glyph_size = fminf(9.0f * card_scale, card.close_local.width * 0.55f);
        reach_render_command glyph = {};
        glyph.type = REACH_RENDER_COMMAND_VECTOR_ICON;
        glyph.icon_id = REACH_VECTOR_ICON_CLOSE;
        glyph.rect = {card.close_local.x + (card.close_local.width - glyph_size) * 0.5f,
                      card.close_local.y + (card.close_local.height - glyph_size) * 0.5f,
                      glyph_size, glyph_size};
        glyph.color = theme->text.secondary;

        int32_t close_hovered =
            state.close_hovered_index == card.index &&
            (menu->close_hover.to > 0.0f || reach_motion_active(&menu->close_hover));
        if (result == REACH_OK && !close_hovered && card.close_local.width > 0.0f)
            result = reach_render_command_buffer_push(out, &glyph);
        reach_render_command_buffer_end_group(out);
        if (result != REACH_OK || !close_hovered || card.close_local.width <= 0.0f)
            continue;

        reach_render_group backing_group = {};
        backing_group.id = card.render_id + 8;
        backing_group.parent_id = pill_group.id;
        backing_group.bounds = card.close_local;
        backing_group.opacity = reach_motion_clamp(&menu->close_hover, 0.0f, 1.0f);
        reach_render_command backing = {};
        backing.type = REACH_RENDER_COMMAND_RECT;
        backing.rect = card.close_local;
        backing.radius = card.close_local.width * 0.5f;
        backing.color = theme->fill.secondary;
        result = reach_preview_push_grouped(out, &backing_group, &backing);
        if (result != REACH_OK)
            return result;

        reach_render_group glyph_group = {};
        glyph_group.id = card.render_id + 10;
        glyph_group.parent_id = pill_group.id;
        glyph_group.bounds = card.close_local;
        glyph.color = theme->text.primary;
        result = reach_preview_push_grouped(out, &glyph_group, &glyph);
        if (result != REACH_OK)
            return result;
    }

    if (layout.paginated && layout.nav_size > 0.0f && layout.count > 0)
    {
        float nav_width = layout.nav_size;
        float nav_height = layout.cards[0].height;
        reach_motion prev_x = {};
        reach_motion_set(&prev_x, left_notch + layout.border);
        reach_motion next_x = reach_motion_affine(&layout.body.width, 1.0f,
                                                  -(right_notch + layout.border + nav_width));
        int32_t prev_enabled = layout.page_start > 0;
        int32_t next_enabled = layout.page_start + layout.count < state.item_count;
        result = reach_preview_push_nav_button(out, 64, body.id, theme, scale, prev_x,
                                               layout.header_y, nav_width, nav_height, thumb_radius,
                                               1, prev_enabled, menu->nav_hovered < 0);
        if (result == REACH_OK)
            result = reach_preview_push_nav_button(
                out, 68, body.id, theme, scale, next_x, layout.header_y, nav_width, nav_height,
                thumb_radius, 0, next_enabled, menu->nav_hovered > 0);
    }
    return result;
}
