#include "stage_internal.h"

#include "stage_common.h"

#include <math.h>
#include <vector>

#define REACH_STAGE_FALLBACK_ASPECT (16.0f / 9.0f)
#define REACH_STAGE_CONTENT_INSET 24.0f
#define REACH_STAGE_TILE_GAP 20.0f
#define REACH_STAGE_AREA_EXPONENT 0.5f
#define REACH_STAGE_MIN_LONG_SIDE 144.0f
#define REACH_STAGE_ANCHOR_PULL 0.5f
#define REACH_STAGE_FIT_ITERATIONS 24

typedef struct reach_stage_layout_item
{
    size_t tile;
    reach_point_f32 anchor;
    float width;
    float height;
    float scale_per_fit;
    float floor_scale;
    float thumbnail_width;
    float thumbnail_height;
    float slot_width;
    float slot_height;
} reach_stage_layout_item;

typedef struct reach_stage_layout_row
{
    size_t begin;
    size_t count;
    float width;
    float height;
} reach_stage_layout_row;

typedef struct reach_stage_layout
{
    std::vector<reach_stage_layout_item> items;
    size_t count;
    std::vector<size_t> order;
    std::vector<reach_stage_layout_row> rows;
    size_t row_count;
    float margin;
    float gap;
} reach_stage_layout;

static float reach_stage_tile_aspect(const reach_stage_tile *tile)
{
    return tile->source_rect.width > 0.0f && tile->source_rect.height > 0.0f
               ? tile->source_rect.width / tile->source_rect.height
               : REACH_STAGE_FALLBACK_ASPECT;
}

static reach_rect_f32 reach_stage_content_area(reach_rect_f32 monitor_bounds, float dpi_scale,
                                               int32_t workspace_bar_expanded)
{
    float inset = REACH_STAGE_CONTENT_INSET * dpi_scale;
    float strip = (workspace_bar_expanded ? REACH_STAGE_WORKSPACE_BAR_EXPANDED_HEIGHT
                                          : REACH_STAGE_WORKSPACE_BAR_STRIP_HEIGHT) *
                  dpi_scale;

    reach_rect_f32 area = {};
    area.x = monitor_bounds.x + inset;
    area.y = monitor_bounds.y + strip + inset;
    area.width = monitor_bounds.width - inset * 2.0f;
    area.height = monitor_bounds.height - strip - inset * 2.0f;
    return area;
}

typedef struct reach_stage_workspace_card_positions
{
    reach_reorder_position centers[REACH_MAX_WORKSPACES * 2];
    reach_reorder_position widths[REACH_MAX_WORKSPACES];
    size_t count;
} reach_stage_workspace_card_positions;

static reach_stage_workspace_card_positions
reach_stage_workspace_card_positions_at(const reach_stage *stage, double now)
{
    reach_stage_workspace_card_positions positions = {};
    positions.count = stage->workspace_count;
    for (size_t index = 0; index < positions.count; ++index)
    {
        uint64_t key = stage->workspace_ids[index];
        reach_rect_f32 card = stage->workspace_cards[index];
        const float rest = card.x + card.width * 0.5f;
        reach_motion center = reach_reorder_offset(&stage->workspace_card_centers[index],
                                                   &stage->workspace_drag, key, rest);
        reach_motion width =
            reach_reorder_offset(&stage->workspace_card_widths[index], nullptr, key, card.width);
        positions.centers[index] = {key, rest + reach_motion_value_at(&center, now)};
        positions.widths[index] = {key, card.width + reach_motion_value_at(&width, now)};
    }
    return positions;
}

static int32_t
reach_stage_workspace_order_changed(const reach_stage *stage,
                                    const reach_stage_workspace_card_positions *previous)
{
    if (previous->count != stage->workspace_count)
    {
        return 1;
    }
    for (size_t index = 0; index < previous->count; ++index)
    {
        if (previous->centers[index].key != stage->workspace_ids[index])
        {
            return 1;
        }
    }
    return 0;
}

static void reach_stage_move_workspace_cards(reach_stage *stage,
                                             reach_stage_workspace_card_positions *previous,
                                             double now)
{
    if (!reach_stage_workspace_order_changed(stage, previous))
    {
        return;
    }
    if (previous->count == 0 || stage->state.closing || stage->workspace_bar_expand.to <= 0.0f)
    {
        reach_reorder_slides_reset(stage->workspace_card_centers, REACH_MAX_WORKSPACES);
        reach_reorder_slides_reset(stage->workspace_card_widths, REACH_MAX_WORKSPACES);
        return;
    }
    reach_shadow_pad pad = reach_ambient_shadow_pad(reach_stage_dpi_scale(stage));
    float right_edge = stage->state.bounds.x + stage->state.bounds.width;
    reach_reorder_position centers[REACH_MAX_WORKSPACES] = {};
    reach_reorder_position widths[REACH_MAX_WORKSPACES] = {};
    size_t origin_count = previous->count;
    for (size_t index = 0; index < stage->workspace_count; ++index)
    {
        uint64_t key = stage->workspace_ids[index];
        reach_rect_f32 card = stage->workspace_cards[index];
        centers[index] = {key, card.x + card.width * 0.5f};
        widths[index] = {key, card.width};
        previous->centers[origin_count++] = {key, right_edge + pad.left + card.width * 0.5f};
    }
    reach_reorder_slides_rebind(stage->workspace_card_centers, REACH_MAX_WORKSPACES,
                                previous->centers, origin_count, centers, stage->workspace_count,
                                &stage->workspace_drag, now);
    reach_reorder_slides_rebind(stage->workspace_card_widths, REACH_MAX_WORKSPACES,
                                previous->widths, previous->count, widths, stage->workspace_count,
                                nullptr, now);
}

void reach_stage_layout_workspace_bar(reach_stage *stage)
{
    if (stage == nullptr)
    {
        return;
    }
    double now = reach_motion_now_seconds();
    reach_stage_workspace_card_positions previous =
        reach_stage_workspace_card_positions_at(stage, now);
    const reach_stage_state *state = &stage->state;
    float scale = reach_stage_dpi_scale(stage);
    size_t count = 1;
    reach_workspace_id active = REACH_WORKSPACE_DEFAULT;
    if (stage->windows != nullptr)
    {
        count = reach_window_tracking_workspace_count(stage->windows);
        if (count < 1)
        {
            count = 1;
        }
        if (count > REACH_MAX_WORKSPACES)
        {
            count = REACH_MAX_WORKSPACES;
        }
        active = reach_window_tracking_active_workspace(stage->windows);
    }
    stage->workspace_count = count;
    size_t active_index = 0;
    for (size_t index = 0; index < count; ++index)
    {
        reach_workspace_id id = REACH_WORKSPACE_DEFAULT;
        if (stage->windows != nullptr)
        {
            id = reach_window_tracking_workspace_at(stage->windows, index);
            if (id == REACH_WORKSPACE_INVALID)
            {
                id = active;
            }
        }
        stage->workspace_ids[index] = id;
        if (id == active)
        {
            active_index = index;
        }
    }
    for (size_t index = count; index < REACH_MAX_WORKSPACES; ++index)
    {
        stage->workspace_ids[index] = REACH_WORKSPACE_INVALID;
    }
    stage->active_workspace_index = active_index;
    for (size_t index = 0; index < REACH_MAX_WORKSPACES; ++index)
    {
        stage->workspace_cards[index] = {};
        stage->workspace_close_buttons[index] = {};
    }
    stage->workspace_bar_rect = {};
    stage->workspace_bar_expanded_rect = {};
    stage->workspace_add_button = {};
    if (stage->workspace_hover_index >= count)
    {
        stage->workspace_hover_index = SIZE_MAX;
    }
    if (stage->workspace_close_hover_index >= count)
    {
        stage->workspace_close_hover_index = SIZE_MAX;
    }
    if (stage->drag_drop_workspace_index >= count)
    {
        stage->drag_drop_workspace_index = SIZE_MAX;
    }
    if (!reach_stage_can_add_workspace(stage))
    {
        stage->workspace_add_hovered = 0;
        stage->drag_drop_add = 0;
    }

    reach_rect_f32 available = state->available_bounds;
    if (available.width <= 0.0f || available.height <= 0.0f)
    {
        return;
    }
    int32_t can_add = reach_stage_can_add_workspace(stage);
    float full_left = state->bounds.width > 0.0f ? state->bounds.x : available.x;
    float full_width = state->bounds.width > 0.0f ? state->bounds.width : available.width;
    float full_right = full_left + full_width;
    reach_rect_f32 collapsed = {};
    collapsed.x = full_left;
    collapsed.y = available.y;
    collapsed.width = full_width;
    collapsed.height = REACH_STAGE_WORKSPACE_BAR_STRIP_HEIGHT * scale;
    stage->workspace_bar_rect = collapsed;

    float expanded_height = REACH_STAGE_WORKSPACE_BAR_EXPANDED_HEIGHT * scale;
    reach_rect_f32 expanded = {};
    expanded.x = full_left;
    expanded.y = available.y;
    expanded.width = full_width;
    expanded.height = expanded_height;
    stage->workspace_bar_expanded_rect = expanded;

    float expanded_padding = REACH_STAGE_WORKSPACE_BAR_PADDING * scale;
    float plus_width = REACH_STAGE_WORKSPACE_COLLAPSED_PLUS_SIZE * scale;
    float plus_padding = REACH_STAGE_WORKSPACE_BAR_COLLAPSED_PADDING * scale;
    float card_width = roundf(REACH_STAGE_WORKSPACE_CARD_WIDTH * scale);
    float card_height =
        roundf(REACH_STAGE_WORKSPACE_CARD_WIDTH * REACH_STAGE_WORKSPACE_CARD_ASPECT * scale);
    float gap = roundf(REACH_STAGE_WORKSPACE_BAR_GAP * scale);
    float inner = (float)count * card_width + (float)(count > 1 ? count - 1 : 0) * gap;
    float right_reserved = can_add ? plus_width + expanded_padding + gap : expanded_padding;

    float safe_left = full_left;
    if (state->left_reserved_bounds.width > 0.0f && state->left_reserved_bounds.height > 0.0f &&
        state->left_reserved_bounds.y < expanded.y + expanded.height &&
        state->left_reserved_bounds.y + state->left_reserved_bounds.height > expanded.y)
    {
        safe_left =
            fmaxf(safe_left, state->left_reserved_bounds.x + state->left_reserved_bounds.width);
    }
    float safe_right = full_right;
    if (state->right_reserved_bounds.width > 0.0f && state->right_reserved_bounds.height > 0.0f &&
        state->right_reserved_bounds.y < expanded.y + expanded.height &&
        state->right_reserved_bounds.y + state->right_reserved_bounds.height > expanded.y)
    {
        safe_right = fminf(safe_right, state->right_reserved_bounds.x);
    }
    if (safe_right < safe_left)
    {
        safe_right = safe_left;
    }
    stage->workspace_safe_left = safe_left;
    stage->workspace_safe_right = safe_right;

    float safe_width = safe_right - safe_left;
    float available_inner = fmaxf(0.0f, safe_width - expanded_padding - right_reserved);
    if (inner > available_inner && inner > 0.0f)
    {
        float factor = available_inner / inner;
        factor = factor > 1.0f ? 1.0f : (factor < 0.0f ? 0.0f : factor);
        card_width = fmaxf(1.0f, floorf(card_width * factor));
        card_height = fmaxf(1.0f, floorf(card_height * factor));
        gap = floorf(gap * factor);
        inner = (float)count * card_width + (float)(count > 1 ? count - 1 : 0) * gap;
    }
    float content_scale = REACH_STAGE_WORKSPACE_CARD_WIDTH * scale > 0.0f
                              ? card_width / (REACH_STAGE_WORKSPACE_CARD_WIDTH * scale)
                              : 1.0f;
    float close_size = REACH_STAGE_WORKSPACE_CLOSE_SIZE * scale * content_scale;
    float close_inset = REACH_STAGE_WORKSPACE_CLOSE_INSET * scale * content_scale;
    float start_x = roundf(expanded.x + (expanded.width - inner) * 0.5f);
    float min_start_x = ceilf(safe_left + expanded_padding);
    float max_start_x = floorf(safe_right - right_reserved - inner);
    if (max_start_x < min_start_x)
    {
        start_x = min_start_x;
    }
    else if (start_x > max_start_x)
    {
        start_x = max_start_x;
    }
    else if (start_x < min_start_x)
    {
        start_x = min_start_x;
    }
    float card_y = roundf(expanded.y + (expanded.height - card_height) * 0.5f);
    for (size_t index = 0; index < count; ++index)
    {
        reach_rect_f32 card = {};
        card.x = start_x + (float)index * (card_width + gap);
        card.y = card_y;
        card.width = card_width;
        card.height = card_height;
        stage->workspace_cards[index] = card;
        if (count > 1)
        {
            reach_rect_f32 close = {};
            close.x = card.x + card.width - close_inset - close_size;
            close.y = card.y + close_inset;
            close.width = close_size;
            close.height = close_size;
            stage->workspace_close_buttons[index] = close;
        }
    }
    reach_stage_move_workspace_cards(stage, &previous, now);
    if (can_add)
    {
        float add_x = safe_right - plus_padding - plus_width;
        if (add_x < safe_left)
        {
            add_x = safe_left;
        }
        reach_rect_f32 add = {};
        add.x = add_x;
        add.y = card_y;
        add.width = plus_width;
        add.height = card_height;
        stage->workspace_add_button = add;
    }
    reach_stage_update_workspace_highlights(stage, now);
}

static void reach_stage_collect_layout_items(const reach_stage_state *state, float dpi_scale,
                                             reach_stage_layout *layout)
{
    layout->count = 0;
    float min_long_side = REACH_STAGE_MIN_LONG_SIDE * dpi_scale;
    for (size_t index = 0; index < state->tile_count; ++index)
    {
        const reach_stage_tile *tile = &state->tiles[index];
        if (tile->departing || tile->dragged)
        {
            continue;
        }

        reach_stage_layout_item *item = &layout->items[layout->count];
        *item = {};
        item->tile = index;
        item->anchor = tile->anchor;
        item->height = tile->source_rect.height > 0.0f ? tile->source_rect.height : 1.0f;
        item->width = item->height * reach_stage_tile_aspect(tile);
        item->scale_per_fit =
            powf(item->width * item->height, (REACH_STAGE_AREA_EXPONENT - 1.0f) * 0.5f);
        float long_side = item->width > item->height ? item->width : item->height;
        item->floor_scale = long_side > min_long_side ? min_long_side / long_side : 1.0f;
        layout->order[layout->count] = layout->count;
        layout->count++;
    }

    for (size_t at = 1; at < layout->count; ++at)
    {
        size_t current = layout->order[at];
        size_t to = at;
        while (to > 0)
        {
            const reach_stage_layout_item *previous = &layout->items[layout->order[to - 1]];
            const reach_stage_layout_item *next = &layout->items[current];
            if (previous->anchor.y < next->anchor.y ||
                (previous->anchor.y == next->anchor.y && previous->anchor.x <= next->anchor.x))
            {
                break;
            }
            layout->order[to] = layout->order[to - 1];
            --to;
        }
        layout->order[to] = current;
    }
}

static void reach_stage_scale_layout_items(reach_stage_layout *layout, float fit, float floor)
{
    for (size_t index = 0; index < layout->count; ++index)
    {
        reach_stage_layout_item *item = &layout->items[index];
        float scale = fit * item->scale_per_fit;
        float minimum = item->floor_scale * floor;
        scale = scale < minimum ? minimum : scale;
        scale = scale > 1.0f ? 1.0f : scale;
        item->thumbnail_width = item->width * scale;
        item->thumbnail_height = item->height * scale;
        item->slot_width = item->thumbnail_width + layout->margin * 2.0f;
        item->slot_height = item->thumbnail_height + layout->margin * 2.0f;
    }
}

static void reach_stage_split_layout_rows(reach_stage_layout *layout, size_t row_count)
{
    float total = layout->gap * (float)(layout->count - row_count);
    for (size_t index = 0; index < layout->count; ++index)
    {
        total += layout->items[index].slot_width;
    }

    layout->row_count = 0;
    size_t begin = 0;
    float consumed = 0.0f;
    for (size_t row = 0; row < row_count; ++row)
    {
        size_t rows_after = row_count - row - 1;
        float target = total * (float)(row + 1) / (float)row_count;
        size_t end = begin + 1;
        consumed += layout->items[layout->order[begin]].slot_width;
        while (end < layout->count - rows_after)
        {
            float width = layout->items[layout->order[end]].slot_width + layout->gap;
            if (rows_after != 0 && consumed + width * 0.5f > target)
            {
                break;
            }
            consumed += width;
            ++end;
        }

        reach_stage_layout_row *line = &layout->rows[layout->row_count++];
        line->begin = begin;
        line->count = end - begin;
        line->width = layout->gap * (float)(line->count - 1);
        line->height = 0.0f;
        for (size_t at = begin; at < end; ++at)
        {
            const reach_stage_layout_item *item = &layout->items[layout->order[at]];
            line->width += item->slot_width;
            line->height = item->slot_height > line->height ? item->slot_height : line->height;
        }
        begin = end;
    }
}

static float reach_stage_layout_block_height(const reach_stage_layout *layout)
{
    float height = layout->gap * (float)(layout->row_count - 1);
    for (size_t row = 0; row < layout->row_count; ++row)
    {
        height += layout->rows[row].height;
    }
    return height;
}

static int32_t reach_stage_layout_fits(reach_stage_layout *layout, size_t row_count, float fit,
                                       float floor, reach_rect_f32 area)
{
    reach_stage_scale_layout_items(layout, fit, floor);
    reach_stage_split_layout_rows(layout, row_count);
    for (size_t row = 0; row < layout->row_count; ++row)
    {
        if (layout->rows[row].width > area.width)
        {
            return 0;
        }
    }
    return reach_stage_layout_block_height(layout) <= area.height;
}

static float reach_stage_search_fit(reach_stage_layout *layout, size_t row_count, float low,
                                    float high, int32_t floor_factor, reach_rect_f32 area)
{
    for (size_t iteration = 0; iteration < REACH_STAGE_FIT_ITERATIONS; ++iteration)
    {
        float middle = (low + high) * 0.5f;
        int32_t fits = floor_factor
                           ? reach_stage_layout_fits(layout, row_count, 0.0f, middle, area)
                           : reach_stage_layout_fits(layout, row_count, middle, 1.0f, area);
        if (fits)
        {
            low = middle;
        }
        else
        {
            high = middle;
        }
    }
    return low;
}

static float reach_stage_layout_shape_error(const reach_stage_layout *layout, reach_rect_f32 area)
{
    float width = 0.0f;
    for (size_t row = 0; row < layout->row_count; ++row)
    {
        width = layout->rows[row].width > width ? layout->rows[row].width : width;
    }
    float height = reach_stage_layout_block_height(layout);
    if (width <= 0.0f || height <= 0.0f)
    {
        return 0.0f;
    }
    return fabsf(logf((width / height) / (area.width / area.height)));
}

static void reach_stage_resolve_layout(reach_stage_layout *layout, reach_rect_f32 area)
{
    float fit_high = 0.0f;
    for (size_t index = 0; index < layout->count; ++index)
    {
        float full = 1.0f / layout->items[index].scale_per_fit;
        fit_high = full > fit_high ? full : fit_high;
    }

    size_t best_rows = 1;
    float best_fit = 0.0f;
    float best_floor = 0.0f;
    float best_size = -1.0f;
    float best_error = 0.0f;
    for (int32_t floor_factor = 0; floor_factor < 2 && best_size < 0.0f; ++floor_factor)
    {
        for (size_t rows = 1; rows <= layout->count; ++rows)
        {
            float fit = 0.0f;
            float floor = 1.0f;
            if (floor_factor)
            {
                floor = reach_stage_search_fit(layout, rows, 0.0f, 1.0f, 1, area);
            }
            else if (!reach_stage_layout_fits(layout, rows, 0.0f, 1.0f, area))
            {
                continue;
            }
            else if (reach_stage_layout_fits(layout, rows, fit_high, 1.0f, area))
            {
                fit = fit_high;
            }
            else
            {
                fit = reach_stage_search_fit(layout, rows, 0.0f, fit_high, 0, area);
            }
            float size = floor_factor ? floor : fit;
            (void)reach_stage_layout_fits(layout, rows, fit, floor, area);
            float error = reach_stage_layout_shape_error(layout, area);
            if (best_size < 0.0f || size > best_size * 1.0001f ||
                (size >= best_size * 0.9999f && error < best_error))
            {
                best_rows = rows;
                best_fit = fit;
                best_floor = floor;
                best_size = size;
                best_error = error;
            }
        }
    }
    (void)reach_stage_layout_fits(layout, best_rows, best_fit, best_floor, area);
}

static float reach_stage_pull(float packed, float anchored, float low, float high)
{
    float value = packed + (anchored - packed) * REACH_STAGE_ANCHOR_PULL;
    value = value > high ? high : value;
    return value < low ? low : value;
}

static void reach_stage_place_layout(reach_stage_state *state, reach_stage_layout *layout,
                                     reach_rect_f32 area)
{
    float block_height = reach_stage_layout_block_height(layout);
    float row_top = (area.height - block_height) * 0.5f;
    std::vector<size_t> ordered(layout->count);
    std::vector<float> shift_sum(layout->count);
    std::vector<size_t> shift_count(layout->count);
    for (size_t row = 0; row < layout->row_count; ++row)
    {
        const reach_stage_layout_row *line = &layout->rows[row];
        for (size_t at = 0; at < line->count; ++at)
        {
            size_t current = layout->order[line->begin + at];
            size_t to = at;
            while (to > 0 &&
                   layout->items[ordered[to - 1]].anchor.x > layout->items[current].anchor.x)
            {
                ordered[to] = ordered[to - 1];
                --to;
            }
            ordered[to] = current;
        }

        float slack = area.width - line->width;
        size_t blocks = 0;
        float offset = 0.0f;
        for (size_t at = 0; at < line->count; ++at)
        {
            const reach_stage_layout_item *item = &layout->items[ordered[at]];
            float anchored = item->anchor.x * area.width - item->slot_width * 0.5f - offset;
            shift_sum[blocks] = reach_stage_pull(slack * 0.5f, anchored, -1.0e9f, 1.0e9f);
            shift_count[blocks] = 1;
            ++blocks;
            while (blocks > 1 && shift_sum[blocks - 2] * (float)shift_count[blocks - 1] >
                                     shift_sum[blocks - 1] * (float)shift_count[blocks - 2])
            {
                shift_sum[blocks - 2] += shift_sum[blocks - 1];
                shift_count[blocks - 2] += shift_count[blocks - 1];
                --blocks;
            }
            offset += item->slot_width + layout->gap;
        }

        offset = 0.0f;
        size_t at = 0;
        for (size_t block = 0; block < blocks; ++block)
        {
            float shift = shift_sum[block] / (float)shift_count[block];
            shift = shift > slack ? slack : (shift < 0.0f ? 0.0f : shift);
            for (size_t member = 0; member < shift_count[block]; ++member, ++at)
            {
                reach_stage_layout_item *item = &layout->items[ordered[at]];
                reach_stage_tile *tile = &state->tiles[item->tile];
                tile->target_rect.x = area.x + offset + shift + layout->margin;
                offset += item->slot_width + layout->gap;
            }
        }

        for (size_t member = 0; member < line->count; ++member)
        {
            reach_stage_layout_item *item = &layout->items[ordered[member]];
            reach_stage_tile *tile = &state->tiles[item->tile];

            float spare = line->height - item->slot_height;
            float anchored_y = item->anchor.y * area.height - row_top - item->slot_height * 0.5f;
            float y = reach_stage_pull(spare * 0.5f, anchored_y, 0.0f, spare);

            tile->target_rect.y = area.y + row_top + y + layout->margin;
            tile->target_rect.width = item->thumbnail_width;
            tile->target_rect.height = item->thumbnail_height;
        }
        row_top += line->height + layout->gap;
    }
}

reach_rect_f32 reach_stage_interpolate_rect(reach_rect_f32 from, reach_rect_f32 to, float factor)
{
    if (factor >= 1.0f)
    {
        return to;
    }
    if (factor <= 0.0f)
    {
        return from;
    }
    reach_rect_f32 out = {};
    out.x = from.x + (to.x - from.x) * factor;
    out.y = from.y + (to.y - from.y) * factor;
    out.width = from.width + (to.width - from.width) * factor;
    out.height = from.height + (to.height - from.height) * factor;
    return out;
}

reach_rect_f32 reach_stage_offscreen_rect(const reach_stage_state *state, reach_rect_f32 rect)
{
    rect.x = state->bounds.x + (state->bounds.width - rect.width) * 0.5f;
    rect.y = state->bounds.y + state->bounds.height;
    return rect;
}

void reach_stage_rebuild_layout(reach_stage *stage)
{
    REACH_ASSERT(stage != nullptr);
    if (stage == nullptr)
    {
        return;
    }

    reach_stage_state *state = &stage->state;
    reach_stage_layout_workspace_bar(stage);
    if (state->tile_count == 0)
    {
        return;
    }

    float dpi_scale = state->dpi_scale > 0.0f ? state->dpi_scale : 1.0f;
    reach_rect_f32 area = reach_stage_content_area(state->available_bounds, dpi_scale,
                                                   stage->workspace_bar_expanded != 0);
    if (area.width <= 0.0f || area.height <= 0.0f)
    {
        return;
    }

    reach_stage_layout storage = {};
    auto *layout = &storage;
    layout->items.resize(state->tile_count);
    layout->order.resize(state->tile_count);
    layout->rows.resize(state->tile_count);
    layout->margin = REACH_STAGE_TILE_MARGIN * dpi_scale;
    layout->gap = REACH_STAGE_TILE_GAP * dpi_scale;
    reach_stage_collect_layout_items(state, dpi_scale, layout);
    if (layout->count == 0)
    {
        return;
    }
    reach_stage_resolve_layout(layout, area);
    reach_stage_place_layout(state, layout, area);
}
