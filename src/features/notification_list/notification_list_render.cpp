#include "notification_list_common.h"

#include "reach/core/metrics.h"
#include "reach/core/typography.h"
#include "reach/features/common/notification_text.h"
#include "reach/features/common/popup.h"

#include <math.h>
#include <stdio.h>

static const uint64_t REACH_NOTIFICATION_LIST_VIEWPORT_ID = UINT64_C(0x7600000000000010);
static const uint64_t REACH_NOTIFICATION_LIST_SCROLLBAR_ID = UINT64_C(0x7600000000000020);
static const uint64_t REACH_NOTIFICATION_LIST_MESSAGE_ID = UINT64_C(0x7600000000000030);
static const uint64_t REACH_NOTIFICATION_LIST_ROW_ID = UINT64_C(0x7600000000000100);
static const uint64_t REACH_NOTIFICATION_LIST_EXIT_ID =
    REACH_NOTIFICATION_LIST_ROW_ID + REACH_NOTIFICATION_LIST_ROW_CAPACITY;
static const size_t REACH_NOTIFICATION_LIST_LABEL_CAPACITY = 32;

static reach_result reach_notification_list_push_label(reach_render_command_buffer *commands,
                                                       reach_rect_f32 rect, const char *label,
                                                       float size, int32_t weight,
                                                       int32_t alignment, reach_color color)
{
    uint16_t text[REACH_NOTIFICATION_LINE_CAPACITY] = {};
    (void)reach_copy_ascii_to_utf16(text, REACH_NOTIFICATION_LINE_CAPACITY, label);
    return reach_notification_push_text(commands, rect, text, size, weight, alignment, color);
}

static reach_result reach_notification_list_push_rect(reach_render_command_buffer *commands,
                                                      reach_rect_f32 rect, float radius,
                                                      reach_color color)
{
    reach_render_command command = {};
    command.type = REACH_RENDER_COMMAND_RECT;
    command.rect = rect;
    command.radius = radius;
    command.color = color;
    return reach_render_command_buffer_push(commands, &command);
}

static reach_result reach_notification_list_push_item(
    const reach_notification_list_panel *panel, const reach_notification_list_render_context *ctx,
    const reach_notification_record *record, int32_t hovered, int32_t close_shown,
    int32_t close_pressed, reach_rect_f32 bounds, reach_render_command_buffer *commands)
{
    const reach_theme *theme = ctx->theme;
    const float scale = panel->state.scale;
    const float inset = reach_border_thickness(scale) + REACH_NOTIFICATION_LIST_PADDING * scale;
    const float radius =
        reach_nested_radius(reach_popup_radius(scale), inset, REACH_RADIUS_MIN * scale);
    reach_result result =
        reach_notification_list_push_rect(commands, bounds, radius, theme->surface.item);
    if (result == REACH_OK && hovered)
    {
        result = reach_notification_list_push_rect(commands, bounds, radius, theme->accent.faint);
    }

    const float pad_x = REACH_NOTIFICATION_LIST_ITEM_PADDING_X * scale;
    const float text_height = REACH_NOTIFICATION_LIST_TEXT_HEIGHT * scale;
    const float small_size = REACH_TEXT_SIZE_SMALL * scale;
    const float medium_size = REACH_TEXT_SIZE_MEDIUM * scale;
    reach_rect_f32 line = {bounds.x + pad_x,
                           bounds.y + REACH_NOTIFICATION_LIST_ITEM_PADDING_Y * scale,
                           fmaxf(0.0f, bounds.width - pad_x * 2.0f), text_height};

    uint16_t age[REACH_NOTIFICATION_LIST_LABEL_CAPACITY] = {};
    reach_notification_format_age(record->created_unix_ms, age,
                                  REACH_NOTIFICATION_LIST_LABEL_CAPACITY);
    const float age_width =
        fminf(line.width, ceilf(reach_text_width_or_estimate(
                              &ctx->text_measure, age, small_size, REACH_TEXT_WEIGHT_NORMAL,
                              REACH_NOTIFICATION_LIST_GLYPH_ADVANCE)) +
                              1.0f);
    if (result == REACH_OK && close_shown)
    {
        const reach_rect_f32 close_bounds = reach_notification_list_close_rect(panel, bounds);
        const float close_radius =
            reach_nested_radius(radius, close_bounds.y - bounds.y, REACH_RADIUS_MIN * scale);
        result =
            reach_notification_push_close(commands, close_bounds, close_radius,
                                          REACH_NOTIFICATION_LIST_CLOSE_GLYPH_SIZE * scale, theme);
        if (result == REACH_OK && close_pressed)
        {
            result = reach_notification_list_push_rect(commands, close_bounds, close_radius,
                                                       theme->pressed_overlay);
        }
    }
    else if (result == REACH_OK)
    {
        result = reach_notification_push_text(
            commands, {line.x + line.width - age_width, line.y, age_width, line.height}, age,
            small_size, REACH_TEXT_WEIGHT_NORMAL, REACH_TEXT_ALIGNMENT_TRAILING,
            theme->text.secondary);
    }
    if (record->line_count == 0)
    {
        return result;
    }
    reach_rect_f32 title = line;
    title.width = fmaxf(0.0f, line.width - age_width - REACH_NOTIFICATION_LIST_TEXT_GAP * scale);
    if (result == REACH_OK)
    {
        result = reach_notification_push_text(commands, title, record->lines[0], medium_size,
                                              REACH_TEXT_WEIGHT_BOLD, REACH_TEXT_ALIGNMENT_LEADING,
                                              theme->text.primary);
    }
    reach_notification_body body;
    (void)reach_notification_wrap_body(record, &ctx->text_measure, medium_size, line.width, &body);
    for (uint32_t index = 0; index < body.line_count && result == REACH_OK; ++index)
    {
        line.y += line.height;
        result = reach_notification_push_text(commands, line, body.lines[index], medium_size,
                                              REACH_TEXT_WEIGHT_NORMAL,
                                              REACH_TEXT_ALIGNMENT_LEADING, theme->text.primary);
    }
    return result;
}

static reach_result reach_notification_list_push_app_clear(reach_render_command_buffer *commands,
                                                           reach_rect_f32 bounds,
                                                           uint32_t label_count, int32_t pressed,
                                                           const reach_theme *theme, float scale)
{
    if (label_count == 0)
    {
        return reach_notification_push_close_glyph(
            commands, bounds, REACH_NOTIFICATION_LIST_CLOSE_GLYPH_SIZE * scale, theme);
    }
    reach_result result = reach_notification_list_push_rect(commands, bounds, bounds.height * 0.5f,
                                                            theme->accent.selection);
    if (result == REACH_OK && pressed)
    {
        result = reach_notification_list_push_rect(commands, bounds, bounds.height * 0.5f,
                                                   theme->pressed_overlay);
    }
    if (result != REACH_OK)
    {
        return result;
    }
    char label[REACH_NOTIFICATION_LIST_LABEL_CAPACITY] = {};
    snprintf(label, sizeof(label), "Clear %u", label_count);
    return reach_notification_list_push_label(
        commands, bounds, label, REACH_TEXT_SIZE_SMALL * scale, REACH_TEXT_WEIGHT_NORMAL,
        REACH_TEXT_ALIGNMENT_CENTER, theme->text.primary);
}

static reach_result reach_notification_list_push_app(
    const reach_notification_list_panel *panel, const reach_notification_list_render_context *ctx,
    const reach_notification_list_row *row, const reach_notification_record *record,
    int32_t exiting, reach_rect_f32 bounds, reach_render_command_buffer *commands)
{
    const float scale = panel->state.scale;
    const float icon_size = REACH_NOTIFICATION_LIST_ICON_SIZE * scale;
    const reach_rect_f32 icon = {bounds.x + REACH_NOTIFICATION_LIST_ITEM_PADDING_X * scale,
                                 bounds.y + (bounds.height - icon_size) * 0.5f, icon_size,
                                 icon_size};
    reach_result result = reach_notification_push_icon(commands, panel->icons, record->aumid,
                                                       ctx->icon_size_px, icon, ctx->theme);
    const float gap = REACH_NOTIFICATION_LIST_TEXT_GAP * scale;
    const float name_x = icon.x + icon.width + gap;
    float name_right = bounds.x + bounds.width;
    if (result == REACH_OK && row->app_count >= REACH_NOTIFICATION_LIST_APP_CLEAR_MINIMUM)
    {
        const uint32_t label_count =
            exiting ? 0 : reach_notification_list_app_clear_label(panel, row);
        const reach_rect_f32 clear =
            reach_notification_list_app_clear_rect(panel, bounds, label_count);
        const int32_t app_clear_pressed = !exiting && reach_pressable_tracking(&panel->pressable) &&
                                          !panel->pressable.activation_blocked &&
                                          panel->pressable.target == row->key;
        name_right = clear.x - gap;
        result = reach_notification_list_push_app_clear(commands, clear, label_count,
                                                        app_clear_pressed, ctx->theme, scale);
    }
    if (result == REACH_OK)
    {
        result = reach_notification_push_text(
            commands, {name_x, bounds.y, name_right - name_x, bounds.height}, record->app_name,
            REACH_TEXT_SIZE_SMALL * scale, REACH_TEXT_WEIGHT_DEMIBOLD, REACH_TEXT_ALIGNMENT_LEADING,
            ctx->theme->text.secondary);
    }
    return result;
}

static reach_result
reach_notification_list_push_more(const reach_notification_list_panel *panel,
                                  const reach_notification_list_render_context *ctx,
                                  const reach_notification_list_row *row, int32_t hovered,
                                  reach_rect_f32 bounds, reach_render_command_buffer *commands)
{
    const float scale = panel->state.scale;
    reach_result result = REACH_OK;
    if (hovered)
    {
        result = reach_notification_list_push_rect(commands, bounds, bounds.height * 0.5f,
                                                   ctx->theme->accent.selection);
    }
    char label[REACH_NOTIFICATION_LIST_LABEL_CAPACITY] = {};
    snprintf(label, sizeof(label), "Show %u more", row->hidden_count);
    if (result == REACH_OK)
    {
        result = reach_notification_list_push_label(
            commands, bounds, label, REACH_TEXT_SIZE_SMALL * scale, REACH_TEXT_WEIGHT_NORMAL,
            REACH_TEXT_ALIGNMENT_CENTER,
            hovered ? ctx->theme->text.primary : ctx->theme->text.secondary);
    }
    return result;
}

static reach_result reach_notification_list_push_content(
    const reach_notification_list_panel *panel, const reach_notification_list_render_context *ctx,
    const reach_notification_list_row *row, const reach_notification_record *record,
    int32_t exiting, const reach_render_group *group, reach_render_command_buffer *commands)
{
    reach_result result = reach_render_command_buffer_begin_group(commands, group);
    if (result != REACH_OK)
    {
        return result;
    }
    const int32_t hovered = !exiting && row->key == panel->state.hovered_key;
    if (row->kind == REACH_NOTIFICATION_LIST_ROW_ITEM)
    {
        const int32_t close_pressed =
            !exiting && reach_pressable_tracking(&panel->pressable) &&
            !panel->pressable.activation_blocked &&
            panel->pressable.target == (row->key | REACH_NOTIFICATION_LIST_CLOSE_TARGET_BIT);
        result = reach_notification_list_push_item(
            panel, ctx, record, hovered,
            !exiting && reach_notification_list_close_shown(panel, row), close_pressed,
            group->bounds, commands);
    }
    else if (row->kind == REACH_NOTIFICATION_LIST_ROW_APP)
    {
        result = reach_notification_list_push_app(panel, ctx, row, record, exiting, group->bounds,
                                                  commands);
    }
    else
    {
        result =
            reach_notification_list_push_more(panel, ctx, row, hovered, group->bounds, commands);
    }
    reach_render_command_buffer_end_group(commands);
    return result;
}

static reach_result
reach_notification_list_push_row(const reach_notification_list_panel *panel,
                                 const reach_notification_list_render_context *ctx, uint32_t index,
                                 reach_render_command_buffer *commands)
{
    const reach_notification_list_data *data = panel->data;
    const reach_notification_list_row *row = &data->rows[index];
    reach_render_group group = {};
    group.id = REACH_NOTIFICATION_LIST_ROW_ID + index;
    group.parent_id = REACH_NOTIFICATION_LIST_VIEWPORT_ID + 1;
    group.bounds = reach_notification_list_row_rect(panel, row, 0.0f);
    const reach_motion remaining = reach_notification_list_remaining(panel);
    if (data->offsets[index] != 0.0f)
    {
        group.y = reach_motion_affine(&remaining, data->offsets[index], 0.0f);
    }
    if (data->fades[index] > 0.0f)
    {
        group.opacity = reach_notification_list_fade_in(&remaining, data->fades[index]);
    }
    return reach_notification_list_push_content(
        panel, ctx, row, &data->list.records[row->record_index], 0, &group, commands);
}

static reach_result
reach_notification_list_push_exits(const reach_notification_list_panel *panel,
                                   const reach_notification_list_render_context *ctx,
                                   reach_render_command_buffer *commands)
{
    reach_result result = REACH_OK;
    for (uint32_t index = 0; index < panel->data->exit_count && result == REACH_OK; ++index)
    {
        const reach_notification_list_exit *exit = &panel->data->exits[index];
        reach_render_group group = {};
        group.id = REACH_NOTIFICATION_LIST_EXIT_ID + index;
        group.parent_id = REACH_NOTIFICATION_LIST_VIEWPORT_ID + 1;
        group.bounds = reach_notification_list_row_rect(panel, &exit->row, 0.0f);
        group.bounds.width = exit->width;
        group.opacity = reach_motion_affine(&exit->progress, -exit->opacity, exit->opacity);
        if (exit->slides)
        {
            group.x = reach_motion_affine(&exit->progress, panel->state.viewport.width, 0.0f);
        }
        result = reach_notification_list_push_content(panel, ctx, &exit->row, &exit->record, 1,
                                                      &group, commands);
    }
    return result;
}

static int32_t reach_notification_list_passes_view(const reach_notification_list_panel *panel,
                                                   uint32_t index)
{
    const reach_scroll_view *scroll = &panel->state.scroll;
    float low = reach_scroll_view_position(scroll);
    float high = low;
    (void)reach_motion_range(&scroll->offset, &low, &high);
    const reach_notification_list_row *row = &panel->data->rows[index];
    const float offset = panel->data->offsets[index];
    return row->y + fminf(offset, 0.0f) < high + panel->state.viewport.height &&
           row->y + fmaxf(offset, 0.0f) + row->height > low;
}

size_t
reach_notification_list_drawn_rows(const reach_notification_list_panel *panel,
                                   uint32_t out_rows[REACH_NOTIFICATION_LIST_WINDOW_CAPACITY])
{
    const reach_notification_list_state *state = &panel->state;
    float tops[REACH_NOTIFICATION_LIST_ROW_CAPACITY] = {};
    for (uint32_t index = 0; index < state->row_count; ++index)
    {
        tops[index] = panel->data->rows[index].y;
    }
    const float extent = roundf(REACH_NOTIFICATION_LIST_ITEM_HEIGHT * state->scale);
    const reach_scroll_view_window window = reach_scroll_view_offset_window(
        &state->scroll, tops, state->row_count, extent, state->viewport.height, extent,
        REACH_NOTIFICATION_LIST_WINDOW_CAPACITY);
    size_t spare = reach_notification_list_moving(panel)
                       ? REACH_NOTIFICATION_LIST_WINDOW_CAPACITY - window.count
                       : 0;
    size_t count = 0;
    for (uint32_t index = 0; index < state->row_count; ++index)
    {
        if (index < window.first || index >= window.first + window.count)
        {
            if (spare == 0 || !reach_notification_list_passes_view(panel, index))
            {
                continue;
            }
            --spare;
        }
        out_rows[count++] = index;
    }
    return count;
}

static reach_result
reach_notification_list_push_rows(const reach_notification_list_panel *panel,
                                  const reach_notification_list_render_context *ctx,
                                  reach_render_command_buffer *commands)
{
    uint32_t drawn[REACH_NOTIFICATION_LIST_WINDOW_CAPACITY] = {};
    const size_t count = reach_notification_list_drawn_rows(panel, drawn);
    reach_result result = REACH_OK;
    for (size_t index = 0; index < count && result == REACH_OK; ++index)
    {
        result = reach_notification_list_push_row(panel, ctx, drawn[index], commands);
    }
    return result;
}

static reach_result
reach_notification_list_push_message(const reach_notification_list_panel *panel,
                                     const reach_notification_list_render_context *ctx,
                                     reach_render_command_buffer *commands)
{
    const reach_notification_list_state *state = &panel->state;
    const char *message = "";
    if (state->status == REACH_NOTIFICATION_LIST_READY)
    {
        message = "No notifications";
    }
    else if (state->status == REACH_NOTIFICATION_LIST_UNAVAILABLE)
    {
        message = "Notifications are not available";
    }
    else if (state->status == REACH_NOTIFICATION_LIST_TURNED_OFF)
    {
        message = "Notifications are turned off";
    }
    reach_rect_f32 bounds = state->viewport;
    bounds.height = panel->resting_height;
    const int32_t moving = reach_notification_list_moving(panel);
    if (moving)
    {
        const reach_motion remaining = reach_notification_list_remaining(panel);
        reach_render_group group = {};
        group.id = REACH_NOTIFICATION_LIST_MESSAGE_ID;
        group.bounds = bounds;
        group.opacity = reach_notification_list_fade_in(&remaining, 1.0f);
        const reach_result result = reach_render_command_buffer_begin_group(commands, &group);
        if (result != REACH_OK)
        {
            return result;
        }
    }
    const reach_result result = reach_notification_list_push_label(
        commands, bounds, message, REACH_TEXT_SIZE_SMALL * state->scale, REACH_TEXT_WEIGHT_NORMAL,
        REACH_TEXT_ALIGNMENT_CENTER, ctx->theme->text.secondary);
    if (moving)
    {
        reach_render_command_buffer_end_group(commands);
    }
    return result;
}

static reach_result
reach_notification_list_push_header(const reach_notification_list_panel *panel,
                                    const reach_notification_list_render_context *ctx,
                                    reach_render_command_buffer *commands)
{
    const reach_notification_list_state *state = &panel->state;
    const reach_theme *theme = ctx->theme;
    const float scale = state->scale;
    reach_result result = reach_notification_list_push_label(
        commands, state->title, "Notifications", REACH_TEXT_SIZE_MEDIUM * scale,
        REACH_TEXT_WEIGHT_DEMIBOLD, REACH_TEXT_ALIGNMENT_LEADING, theme->text.primary);
    if (result != REACH_OK || state->record_count == 0 || state->clear_all.width <= 0.0f)
    {
        return result;
    }
    const int32_t confirming = panel->clear_count > 0;
    const int32_t clear_pressed = reach_pressable_tracking(&panel->pressable) &&
                                  !panel->pressable.activation_blocked &&
                                  !panel->clear_press_ignored &&
                                  panel->pressable.target == REACH_NOTIFICATION_LIST_CLEAR_TARGET;
    const reach_color clear_fill =
        confirming ? theme->accent.fill
                   : (panel->clear_hovered ? theme->accent.selection : theme->fill.secondary);
    const reach_color clear_text =
        confirming ? theme->text.primary
                   : (panel->clear_hovered ? theme->text.primary : theme->text.secondary);
    result = reach_notification_list_push_rect(commands, state->clear_all,
                                               state->clear_all.height * 0.5f, clear_fill);
    if (result == REACH_OK && clear_pressed)
    {
        result = reach_notification_list_push_rect(
            commands, state->clear_all, state->clear_all.height * 0.5f, theme->pressed_overlay);
    }
    if (result == REACH_OK)
    {
        char label[REACH_NOTIFICATION_LIST_LABEL_CAPACITY] = "Clear all";
        if (confirming)
        {
            snprintf(label, sizeof(label), "Clear %u?", panel->clear_count);
        }
        result = reach_notification_list_push_label(
            commands, state->clear_all, label, REACH_TEXT_SIZE_SMALL * scale,
            confirming ? REACH_TEXT_WEIGHT_DEMIBOLD : REACH_TEXT_WEIGHT_NORMAL,
            REACH_TEXT_ALIGNMENT_CENTER, clear_text);
    }
    return result;
}

reach_result reach_notification_list_panel_append_render_commands(
    const reach_notification_list_panel *panel, const reach_notification_list_render_context *ctx,
    reach_render_command_buffer *out_commands)
{
    if (panel == nullptr || ctx == nullptr || ctx->theme == nullptr || out_commands == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }
    const reach_notification_list_state *state = &panel->state;
    if (panel->data == nullptr || state->bounds.width <= 0.0f || state->scale <= 0.0f)
    {
        return REACH_OK;
    }
    reach_result result = reach_notification_list_push_header(panel, ctx, out_commands);
    if (result != REACH_OK)
    {
        return result;
    }
    if (state->row_count == 0 && !reach_notification_list_moving(panel))
    {
        return reach_notification_list_push_message(panel, ctx, out_commands);
    }

    reach_scroll_view_group viewport = {};
    viewport.id = REACH_NOTIFICATION_LIST_VIEWPORT_ID;
    viewport.bounds = state->viewport;
    result = reach_scroll_view_push_viewport(&state->scroll, &viewport, out_commands);
    if (result != REACH_OK)
    {
        return result;
    }

    result = reach_notification_list_push_rows(panel, ctx, out_commands);
    if (result == REACH_OK)
    {
        result = reach_notification_list_push_exits(panel, ctx, out_commands);
    }
    if (result == REACH_OK && state->row_count == 0)
    {
        return reach_notification_list_push_message(panel, ctx, out_commands);
    }
    if (result != REACH_OK)
    {
        return result;
    }

    reach_motion opaque = {};
    reach_motion_set(&opaque, 1.0f);
    reach_scroll_view_group scrollbar = {};
    scrollbar.id = REACH_NOTIFICATION_LIST_SCROLLBAR_ID;
    scrollbar.opacity = &opaque;
    return reach_scroll_view_push_scrollbar(&state->scroll, {},
                                            {ctx->theme->fill.primary, ctx->theme->text.secondary},
                                            &scrollbar, reach_motion_now_seconds(), out_commands);
}
