#include "notification_popups_common.h"

#include "reach/core/metrics.h"
#include "reach/core/motion_presets.h"
#include "reach/core/typography.h"
#include "reach/features/common/notification_text.h"
#include "reach/features/common/popup.h"

#include <math.h>
#include <new>
#include <stdio.h>

static const double REACH_NOTIFICATION_POPUPS_LIFETIME_SECONDS = 5.0;
static const float REACH_NOTIFICATION_POPUPS_WIDTH = 340.0f;
static const float REACH_NOTIFICATION_POPUPS_PADDING = 12.0f;
static const float REACH_NOTIFICATION_POPUPS_CARD_GAP = 8.0f;
static const float REACH_NOTIFICATION_POPUPS_EDGE_GAP = 8.0f;
static const float REACH_NOTIFICATION_POPUPS_ICON_SIZE = 16.0f;
static const float REACH_NOTIFICATION_POPUPS_HEADER_HEIGHT = 16.0f;
static const float REACH_NOTIFICATION_POPUPS_HEADER_GAP = 6.0f;
static const float REACH_NOTIFICATION_POPUPS_TEXT_HEIGHT = 18.0f;
static const float REACH_NOTIFICATION_POPUPS_TEXT_GAP = 8.0f;
static const float REACH_NOTIFICATION_POPUPS_GLYPH_ADVANCE = 0.55f;

static int32_t reach_notification_popups_splits_pair(const uint16_t *text, size_t at)
{
    return at > 0 && text[at - 1] >= 0xD800 && text[at - 1] <= 0xDBFF && text[at] >= 0xDC00 &&
           text[at] <= 0xDFFF;
}

void reach_notification_popups_dismiss(reach_notification_card *card, double now)
{
    if (reach_notification_card_exiting(card))
    {
        return;
    }
    float hidden = 1.0f - reach_motion_value_at(&card->enter_progress, now);
    reach_motion_start_spec_at(&card->exit_progress, hidden, 1.0f, 0.0f,
                               reach_motion_preset_spec(REACH_MOTION_PRESET_CARD_FADE_OUT), now);
}

void reach_notification_popups_mark_showing_missed(reach_notification_popups *popups)
{
    for (uint32_t index = 0; index < popups->state.card_count; ++index)
    {
        const reach_notification_card *card = &popups->state.cards[index];
        if (!reach_notification_card_exiting(card))
        {
            reach_notification_service_mark_missed(popups->notifications, &card->record);
        }
    }
}

static void reach_notification_popups_remove_at(reach_notification_popups_state *state,
                                                uint32_t index)
{
    for (uint32_t next = index + 1; next < state->card_count; ++next)
    {
        state->cards[next - 1] = state->cards[next];
    }
    --state->card_count;
    if (state->card_count == 0)
    {
        state->folded_count = 0;
    }
}

static uint32_t
reach_notification_popups_evicted_index(const reach_notification_popups_state *state)
{
    uint32_t evicted = state->card_count - 1;
    int32_t found = 0;
    for (uint32_t index = state->card_count; index > 0; --index)
    {
        const reach_notification_card *card = &state->cards[index - 1];
        if (reach_notification_card_exiting(card))
        {
            return index - 1;
        }
        if (!found && !card->hovered)
        {
            evicted = index - 1;
            found = 1;
        }
    }
    return evicted;
}

static void reach_notification_popups_add(reach_notification_popups *popups,
                                          const reach_notification_record *record, double now)
{
    reach_notification_popups_state *state = &popups->state;
    if (state->card_count == REACH_NOTIFICATION_POPUPS_CARD_CAPACITY)
    {
        uint32_t evicted = reach_notification_popups_evicted_index(state);
        if (!reach_notification_card_exiting(&state->cards[evicted]))
        {
            ++state->folded_count;
            reach_notification_service_mark_missed(popups->notifications,
                                                   &state->cards[evicted].record);
        }
        reach_notification_popups_remove_at(state, evicted);
    }
    for (uint32_t index = state->card_count; index > 0; --index)
    {
        state->cards[index] = state->cards[index - 1];
    }
    ++state->card_count;

    reach_notification_card *card = &state->cards[0];
    *card = {};
    card->record = *record;
    reach_notification_clean_record(&card->record);
    card->render_id = ++popups->next_render_id;
    card->deadline_seconds = now + REACH_NOTIFICATION_POPUPS_LIFETIME_SECONDS;
    reach_motion_start_spec_at(&card->enter_progress, 0.0f, 1.0f, 0.0f,
                               reach_motion_preset_spec(REACH_MOTION_PRESET_POPUP_RISE), now);
    reach_motion_set(&card->exit_progress, 0.0f);
}

static void reach_notification_popups_apply_removed(reach_notification_popups *popups, double now)
{
    const reach_notification_batch *batch = &popups->batch;
    for (uint32_t removed = 0; removed < batch->removed_count; ++removed)
    {
        for (uint32_t index = 0; index < popups->state.card_count; ++index)
        {
            reach_notification_card *card = &popups->state.cards[index];
            if (card->record.id == batch->removed_ids[removed])
            {
                reach_notification_popups_dismiss(card, now);
            }
        }
    }
}

static void reach_notification_popups_apply_added(reach_notification_popups *popups, double now)
{
    const reach_notification_batch *batch = &popups->batch;
    uint32_t shown = batch->from_hold && batch->added_count > 1 ? 1 : batch->added_count;
    for (uint32_t index = shown; index > 0; --index)
    {
        reach_notification_popups_add(popups, &batch->added[index - 1], now);
    }
    for (uint32_t index = shown; index < batch->added_count; ++index)
    {
        reach_notification_service_mark_missed(popups->notifications, &batch->added[index]);
    }
    if (popups->state.card_count > 0)
    {
        popups->state.folded_count += batch->added_count - shown + batch->folded_count;
    }
}

static int32_t reach_notification_popups_advance_cards(reach_notification_popups *popups,
                                                       double now)
{
    reach_notification_popups_state *state = &popups->state;
    int32_t changed = 0;
    for (uint32_t index = state->card_count; index > 0; --index)
    {
        reach_notification_card *card = &state->cards[index - 1];
        if (reach_notification_card_exiting(card))
        {
            if (!reach_motion_active_at(&card->exit_progress, now))
            {
                reach_notification_popups_remove_at(state, index - 1);
                changed = 1;
            }
            continue;
        }
        if (!card->hovered && now >= card->deadline_seconds)
        {
            reach_notification_popups_dismiss(card, now);
            reach_notification_service_mark_missed(popups->notifications, &card->record);
            changed = 1;
        }
        else if (card->time_refresh_seconds > 0.0 && now >= card->time_refresh_seconds)
        {
            card->time_refresh_seconds =
                reach_notification_next_age_change(card->record.created_unix_ms, now);
            changed = 1;
        }
    }
    return changed;
}

const reach_notification_popups_state *
reach_notification_popups_state_ptr(const reach_notification_popups *popups)
{
    return popups != nullptr ? &popups->state : nullptr;
}

void reach_notification_popups_reset(reach_notification_popups *popups)
{
    if (popups != nullptr)
    {
        popups->state = {};
        reach_pressable_init(&popups->pressable);
        popups->pointer_inside = 0;
        popups->settle_seconds = 0.0;
    }
}

void reach_notification_popups_attach_services(reach_notification_popups *popups,
                                               reach_notification_service *notifications,
                                               reach_icon_service *icons,
                                               reach_window_tracking *windows)
{
    if (popups != nullptr)
    {
        popups->notifications = notifications;
        popups->icons = icons;
        popups->windows = windows;
    }
}

int32_t reach_notification_popups_set_enabled(reach_notification_popups *popups, int32_t enabled)
{
    if (popups == nullptr)
    {
        return 0;
    }
    reach_notification_service_set_enabled(popups->notifications, enabled);
    if (enabled || popups->state.card_count == 0)
    {
        return 0;
    }
    reach_notification_popups_mark_showing_missed(popups);
    reach_notification_popups_reset(popups);
    return 1;
}

int32_t reach_notification_popups_set_hovered(reach_notification_popups *popups, uint32_t index,
                                              int32_t hovered)
{
    if (popups == nullptr || index >= popups->state.card_count)
    {
        return 0;
    }
    reach_notification_card *card = &popups->state.cards[index];
    int32_t next = hovered != 0;
    if (card->hovered == next)
    {
        return 0;
    }
    double now = reach_motion_now_seconds();
    card->hovered = next;
    card->deadline_seconds = now + REACH_NOTIFICATION_POPUPS_LIFETIME_SECONDS;
    card->time_refresh_seconds =
        next ? reach_notification_next_age_change(card->record.created_unix_ms, now) : 0.0;
    return 1;
}

void reach_notification_popups_touch_icons(reach_notification_popups *popups, int32_t icon_size_px)
{
    if (popups == nullptr || popups->icons == nullptr)
    {
        return;
    }
    for (uint32_t index = 0; index < popups->state.card_count; ++index)
    {
        reach_notification_touch_icon(popups->icons, popups->state.cards[index].record.aumid,
                                      icon_size_px);
    }
}

void reach_notification_popups_prefetch_icons(reach_notification_popups *popups,
                                              int32_t icon_size_px)
{
    if (popups == nullptr || popups->icons == nullptr)
    {
        return;
    }
    for (uint32_t index = 0; index < popups->state.card_count; ++index)
    {
        reach_notification_prefetch_icon(popups->icons, popups->state.cards[index].record.aumid,
                                         icon_size_px);
    }
}

static void reach_notification_popups_capsule_reset(void *capsule)
{
    reach_notification_popups_reset(static_cast<reach_notification_popups *>(capsule));
}

static void reach_notification_popups_capsule_tick(void *capsule, double delta_seconds,
                                                   reach_feature_tick_result *out)
{
    (void)delta_seconds;
    if (out != nullptr)
    {
        *out = {};
    }
    reach_notification_popups *popups = static_cast<reach_notification_popups *>(capsule);
    if (popups == nullptr || out == nullptr)
    {
        return;
    }
    double now = reach_motion_now_seconds();
    int32_t taken = reach_notification_service_take(popups->notifications, &popups->batch);
    if (taken)
    {
        reach_notification_popups_apply_removed(popups, now);
    }
    if (popups->settle_seconds > 0.0 && now >= popups->settle_seconds)
    {
        popups->settle_seconds = 0.0;
    }
    if (popups->pointer_inside)
    {
        out->redraw = reach_notification_popups_refresh_hover(popups, now);
    }
    out->redraw |= reach_notification_popups_advance_cards(popups, now);
    if (taken)
    {
        reach_notification_popups_apply_added(popups, now);
        out->redraw = 1;
    }
    if (popups->state.card_count == 0)
    {
        popups->pointer_inside = 0;
    }
}

static int32_t reach_notification_popups_capsule_is_open(const void *capsule)
{
    const reach_notification_popups *popups =
        static_cast<const reach_notification_popups *>(capsule);
    return popups != nullptr && popups->state.card_count > 0;
}

static void reach_notification_popups_capsule_surface_geometry(const void *capsule,
                                                               reach_feature_surface_geometry *out)
{
    if (out == nullptr)
    {
        return;
    }
    *out = {};
    const reach_notification_popups *popups =
        static_cast<const reach_notification_popups *>(capsule);
    if (popups == nullptr)
    {
        return;
    }
    out->visible_bounds = popups->state.bounds;
    out->envelope_bounds = popups->state.bounds;
    out->presentation.retained = 1;
    out->presentation.max_scale = 1.0f;
    reach_motion_set(&out->presentation.group.opacity, 1.0f);
    reach_motion_set(&out->presentation.group.scale, 1.0f);
    reach_motion_set(&out->presentation.center_x, 0.0f);
    reach_motion_set(&out->presentation.center_y, 0.0f);
    if (popups->pointer_inside)
    {
        out->deadline_seconds = popups->settle_seconds;
    }
    for (uint32_t index = 0; index < popups->state.card_count; ++index)
    {
        const reach_notification_card *card = &popups->state.cards[index];
        double deadline = card->deadline_seconds;
        if (reach_notification_card_exiting(card))
        {
            deadline = reach_motion_deadline(&card->exit_progress);
        }
        else if (card->hovered)
        {
            deadline = card->time_refresh_seconds;
        }
        if (deadline > 0.0 && (out->deadline_seconds <= 0.0 || deadline < out->deadline_seconds))
        {
            out->deadline_seconds = deadline;
        }
    }
}

const reach_feature_capsule_ops *reach_notification_popups_capsule_ops(void)
{
    static const reach_feature_capsule_ops ops = []
    {
        reach_feature_capsule_ops value = {};
        value.reset = reach_notification_popups_capsule_reset;
        value.tick = reach_notification_popups_capsule_tick;
        value.is_open = reach_notification_popups_capsule_is_open;
        value.on_game_mode = reach_notification_popups_capsule_on_game_mode;
        value.wants_pointer_move = reach_notification_popups_capsule_wants_pointer_move;
        value.handle_pointer = reach_notification_popups_capsule_handle_pointer;
        value.pointer_sequence_active = reach_notification_popups_capsule_pointer_sequence_active;
        value.surface_geometry = reach_notification_popups_capsule_surface_geometry;
        value.input_regions_at = reach_notification_popups_capsule_input_regions_at;
        return value;
    }();
    return &ops;
}

reach_result reach_notification_popups_create(reach_notification_popups **out_popups)
{
    if (out_popups == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }
    *out_popups = new (std::nothrow) reach_notification_popups();
    if (*out_popups == nullptr)
    {
        return REACH_ERROR;
    }
    reach_pressable_init(&(*out_popups)->pressable);
    return REACH_OK;
}

void reach_notification_popups_destroy(reach_notification_popups *popups)
{
    delete popups;
}

static float reach_notification_popups_label_width(const reach_text_measure_port *measure,
                                                   const uint16_t *text, float scale)
{
    return ceilf(reach_text_width_or_estimate(measure, text, REACH_TEXT_SIZE_SMALL * scale,
                                              REACH_TEXT_WEIGHT_NORMAL,
                                              REACH_NOTIFICATION_POPUPS_GLYPH_ADVANCE)) +
           1.0f;
}

static size_t reach_notification_popups_fitting_length(const reach_text_measure_port *measure,
                                                       uint16_t *text, size_t length,
                                                       float text_size, float width)
{
    size_t low = 0;
    size_t high =
        length < REACH_NOTIFICATION_LINE_CAPACITY ? length : REACH_NOTIFICATION_LINE_CAPACITY - 1;
    while (low < high)
    {
        size_t middle = (low + high + 1) / 2;
        uint16_t next = text[middle];
        text[middle] = 0;
        float measured =
            reach_text_width_or_estimate(measure, text, text_size, REACH_TEXT_WEIGHT_NORMAL,
                                         REACH_NOTIFICATION_POPUPS_GLYPH_ADVANCE);
        text[middle] = next;
        if (measured <= width)
        {
            low = middle;
        }
        else
        {
            high = middle - 1;
        }
    }
    if (reach_notification_popups_splits_pair(text, low))
    {
        --low;
    }
    if (low == 0 && length > 0)
    {
        low = reach_notification_popups_splits_pair(text, 1) ? 2 : 1;
    }
    return low;
}

static void reach_notification_popups_copy_line(uint16_t *out, const uint16_t *text, size_t length)
{
    if (length >= REACH_NOTIFICATION_LINE_CAPACITY)
    {
        length = REACH_NOTIFICATION_LINE_CAPACITY - 1;
        if (reach_notification_popups_splits_pair(text, length))
        {
            --length;
        }
    }
    for (size_t index = 0; index < length; ++index)
    {
        out[index] = text[index];
    }
    out[length] = 0;
}

static void reach_notification_popups_break_body(reach_notification_card *card,
                                                 const reach_text_measure_port *measure,
                                                 float text_size, float width)
{
    reach_notification_card_layout *layout = &card->layout;
    layout->body_line_count = 0;
    uint16_t text[(REACH_NOTIFICATION_LINE_COUNT - 1) * REACH_NOTIFICATION_LINE_CAPACITY] = {};
    size_t length = 0;
    for (uint32_t line = 1; line < card->record.line_count; ++line)
    {
        if (length > 0)
        {
            text[length++] = ' ';
        }
        for (const uint16_t *cursor = card->record.lines[line]; *cursor != 0; ++cursor)
        {
            text[length++] = *cursor;
        }
    }
    if (length == 0)
    {
        return;
    }

    size_t end = reach_notification_popups_fitting_length(measure, text, length, text_size, width);
    size_t next = end;
    if (end < length)
    {
        for (size_t at = end + 1; at > 0; --at)
        {
            if (text[at - 1] == ' ')
            {
                end = at - 1;
                next = at;
                break;
            }
        }
    }
    reach_notification_popups_copy_line(layout->body_text[0], text, end);
    layout->body_line_count = 1;
    if (next < length)
    {
        reach_notification_popups_copy_line(layout->body_text[1], text + next, length - next);
        layout->body_line_count = 2;
    }
}

static void
reach_notification_popups_arrange_card(reach_notification_card *card,
                                       const reach_notification_popups_arrange_context *ctx,
                                       float scale, float width, uint32_t folded_count)
{
    reach_notification_card_layout *layout = &card->layout;
    float inset = reach_border_thickness(scale) + REACH_NOTIFICATION_POPUPS_PADDING * scale;
    float text_height = REACH_NOTIFICATION_POPUPS_TEXT_HEIGHT * scale;
    float text_gap = REACH_NOTIFICATION_POPUPS_TEXT_GAP * scale;
    float content_width = fmaxf(0.0f, width - inset * 2.0f);
    float right = inset + content_width;

    layout->icon = {inset, inset, REACH_NOTIFICATION_POPUPS_ICON_SIZE * scale,
                    REACH_NOTIFICATION_POPUPS_ICON_SIZE * scale};
    reach_rect_f32 header = {inset, inset, content_width,
                             REACH_NOTIFICATION_POPUPS_HEADER_HEIGHT * scale};
    reach_notification_format_age(card->record.created_unix_ms, layout->time_text,
                                  REACH_NOTIFICATION_POPUPS_LABEL_CAPACITY);
    float time_width =
        reach_notification_popups_label_width(&ctx->text_measure, layout->time_text, scale);
    layout->time = {right - time_width, header.y, time_width, header.height};
    header.width = fmaxf(0.0f, content_width - time_width - text_gap);
    reach_rect_f32 *last_row = &header;
    float bottom = header.y + header.height;

    layout->title = {};
    layout->body_line_count = 0;
    if (card->record.line_count > 0)
    {
        layout->title = {inset, bottom + REACH_NOTIFICATION_POPUPS_HEADER_GAP * scale,
                         content_width, text_height};
        last_row = &layout->title;
        bottom = layout->title.y + text_height;
        reach_notification_popups_break_body(card, &ctx->text_measure,
                                             REACH_TEXT_SIZE_MEDIUM * scale, content_width);
        for (uint32_t line = 0; line < layout->body_line_count; ++line)
        {
            layout->body[line] = {inset, bottom, content_width, text_height};
            last_row = &layout->body[line];
            bottom += text_height;
        }
    }

    layout->folded = {};
    layout->folded_text[0] = 0;
    if (folded_count > 0)
    {
        char text[REACH_NOTIFICATION_POPUPS_LABEL_CAPACITY] = {};
        snprintf(text, sizeof(text), "+%u", folded_count);
        (void)reach_copy_ascii_to_utf16(layout->folded_text,
                                        REACH_NOTIFICATION_POPUPS_LABEL_CAPACITY, text);
        float folded_width =
            reach_notification_popups_label_width(&ctx->text_measure, layout->folded_text, scale);
        layout->folded = {last_row->x + last_row->width - folded_width, last_row->y, folded_width,
                          last_row->height};
        last_row->width = fmaxf(0.0f, last_row->width - folded_width - text_gap);
    }

    float name_x = layout->icon.x + layout->icon.width + text_gap;
    layout->app_name = {name_x, header.y, fmaxf(0.0f, header.x + header.width - name_x),
                        header.height};

    layout->bounds = {0.0f, 0.0f, width, ceilf(bottom + inset)};
    float close_size = REACH_NOTIFICATION_POPUPS_CLOSE_SIZE * scale;
    float close_glyph_size = REACH_NOTIFICATION_POPUPS_CLOSE_GLYPH_SIZE * scale;
    layout->close = {right - (close_size + close_glyph_size) * 0.5f,
                     header.y + (header.height - close_size) * 0.5f, close_size, close_size};
}

int32_t reach_notification_popups_arrange(reach_notification_popups *popups,
                                          const reach_notification_popups_arrange_context *ctx)
{
    if (popups == nullptr || ctx == nullptr || popups->state.card_count == 0)
    {
        return 0;
    }
    reach_notification_popups_state *state = &popups->state;
    float scale = ctx->dpi_scale > 0.0f ? ctx->dpi_scale : 1.0f;
    float edge_gap = REACH_NOTIFICATION_POPUPS_EDGE_GAP * scale;
    float card_gap = roundf(REACH_NOTIFICATION_POPUPS_CARD_GAP * scale);
    float width = roundf(REACH_NOTIFICATION_POPUPS_WIDTH * scale);
    float available_width = ctx->monitor_bounds.width - edge_gap * 2.0f;
    if (available_width > 0.0f && width > available_width)
    {
        width = floorf(available_width);
    }

    double now = reach_motion_now_seconds();
    int32_t scale_changed = state->scale != scale;
    int32_t moved = 0;
    double settle_seconds = now;
    float next_y = 0.0f;
    float stack_height = 0.0f;
    float extent = 0.0f;
    for (uint32_t index = 0; index < state->card_count; ++index)
    {
        reach_notification_card *card = &state->cards[index];
        reach_notification_popups_arrange_card(card, ctx, scale, width,
                                               index == 0 ? state->folded_count : 0);
        if (card->y.generation == 0 || scale_changed)
        {
            reach_motion_set(&card->y, next_y);
            card->moved_seconds = now;
            moved = 1;
        }
        else if (card->y.to != next_y)
        {
            reach_motion_animate_spec_to_at(
                &card->y, next_y, reach_motion_preset_spec(REACH_MOTION_PRESET_SMOOTH), now);
            card->moved_seconds = now;
            moved = 1;
        }
        if (reach_motion_active_at(&card->y, now))
        {
            settle_seconds = fmax(settle_seconds, reach_motion_deadline(&card->y));
        }
        if (reach_motion_active_at(&card->enter_progress, now))
        {
            settle_seconds = fmax(settle_seconds, reach_motion_deadline(&card->enter_progress));
        }
        float minimum = 0.0f;
        float maximum = next_y;
        (void)reach_motion_range(&card->y, &minimum, &maximum);
        extent = fmaxf(extent, maximum + card->layout.bounds.height);
        stack_height = next_y + card->layout.bounds.height;
        next_y = stack_height + card_gap;
    }
    state->scale = scale;

    reach_popup_anchor anchor = {};
    anchor.monitor = ctx->monitor_bounds;
    anchor.bar_edge_y = ctx->bar_edge_valid ? ctx->bar_edge_y : ctx->monitor_bounds.y;
    anchor.direction = REACH_POPUP_DROP_DOWN;
    anchor.bar_offset = ctx->bar_edge_valid ? reach_popup_bar_gap_scaled(scale) : edge_gap;
    anchor.has_bar_offset = 1;
    anchor.alignment = REACH_POPUP_ALIGN_MONITOR_RIGHT;
    anchor.edge_gap = edge_gap;
    reach_rect_f32 placed = reach_popup_place(&anchor, width, stack_height, edge_gap).bounds;

    reach_rect_f32 previous = state->bounds;
    state->bounds = {roundf(placed.x), roundf(placed.y),
                     width + ceilf(REACH_NOTIFICATION_POPUPS_SLIDE_DISTANCE * scale),
                     ceilf(extent)};
    int32_t bounds_changed = !reach_rect_equal(previous, state->bounds);
    if (previous.x != state->bounds.x || previous.y != state->bounds.y)
    {
        for (uint32_t index = 0; index < state->card_count; ++index)
        {
            state->cards[index].moved_seconds = now;
        }
    }
    if (moved || bounds_changed)
    {
        popups->settle_seconds = settle_seconds;
    }
    return bounds_changed;
}
