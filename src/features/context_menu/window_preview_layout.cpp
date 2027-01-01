#include "context_menu_internal.h"
#include "context_menu_common.h"
#include "reach/support/buffer_capacity.h"
#include "reach/core/typography.h"
#include "reach/features/common/window_preview_layout.h"

#include <math.h>
#include "reach/core/metrics.h"
#include "reach/core/motion_presets.h"

static constexpr float reach_preview_height_dp = 100.0f;
static constexpr float reach_preview_min_slot_aspect = 1.2f;
static constexpr float reach_preview_max_slot_aspect = reach_preview_min_slot_aspect * 2.0f;
static constexpr float reach_preview_gap_dp = 10.0f;
static constexpr size_t reach_preview_max_page_items = 20;
static constexpr float reach_preview_card_header_dp = 20.0f;
static constexpr float reach_preview_card_header_gap_dp = 4.0f;
static constexpr float reach_preview_card_close_dp = 18.0f;
static constexpr float reach_preview_nav_size_dp = 28.0f;
static constexpr float reach_preview_header_dp = reach_context_menu_label_height;
static constexpr double reach_preview_reopen_close_grace_seconds = 1.5;

static size_t reach_preview_pack_forward(const float *slot_widths, size_t count, size_t start,
                                         float gap, float room)
{
    size_t len = 0;
    float width = 0.0f;
    for (size_t index = start; index < count && len < reach_preview_max_page_items; ++index)
    {
        float next = len > 0 ? width + gap + slot_widths[index] : slot_widths[index];
        if (len > 0 && next > room + 0.01f)
            break;
        width = next;
        ++len;
    }
    return len;
}

static size_t reach_preview_pack_backward(const float *slot_widths, size_t end, float gap,
                                          float room)
{
    if (end == 0)
        return 0;
    size_t start = end;
    size_t len = 0;
    float width = 0.0f;
    while (start > 0 && len < reach_preview_max_page_items)
    {
        float item = slot_widths[start - 1];
        float next = len > 0 ? width + gap + item : item;
        if (len > 0 && next > room + 0.01f)
            break;
        width = next;
        --start;
        ++len;
    }
    return start;
}

void reach_context_menu_attach_services(reach_context_menu *menu, reach_window_tracking *windows,
                                        reach_icon_service *icons)
{
    if (menu != nullptr)
    {
        menu->windows = windows;
        menu->icons = icons;
    }
}

const uint16_t *reach_context_menu_preview_icon_path(const reach_context_menu *menu,
                                                     reach_window_id window_id)
{
    const reach_window_snapshot *window =
        reach_window_tracking_window_by_id(menu->windows, window_id);
    return window != nullptr
               ? (window->icon_ref[0] != 0
                      ? window->icon_ref
                      : reach_application_identity_primary_runtime_path(&window->identity))
               : menu->request.icon_ref;
}

void reach_context_menu_touch_icons(reach_context_menu *menu, int32_t icon_size_px)
{
    if (menu == nullptr || !menu->state.window_list_open)
    {
        return;
    }
    for (size_t index = 0; index < menu->previews.count; ++index)
    {
        const reach_context_menu_preview_card *card = &menu->previews.cards[index];
        if (!card->live)
        {
            reach_icon_service_touch(menu->icons,
                                     reach_context_menu_preview_icon_path(menu, card->window),
                                     icon_size_px);
        }
    }
}

static void reach_context_menu_prune_closing_windows(reach_context_menu *menu, int32_t expire)
{
    if (menu == nullptr || menu->closing_windows.empty())
    {
        return;
    }
    const double now = expire ? reach_motion_now_seconds() : 0.0;
    size_t write = 0;
    for (size_t index = 0; index < menu->closing_windows.size(); ++index)
    {
        const reach_context_menu_closing_window entry = menu->closing_windows[index];
        if (entry.window == 0)
        {
            continue;
        }
        if (menu->windows != nullptr &&
            reach_window_tracking_window_by_id(menu->windows, entry.window) == nullptr)
        {
            continue;
        }
        if (expire && now - entry.closed_seconds >= reach_preview_reopen_close_grace_seconds)
        {
            continue;
        }
        menu->closing_windows[write++] = entry;
    }
    menu->closing_windows.resize(write);
}

static int32_t reach_context_menu_window_is_closing(const reach_context_menu *menu,
                                                    reach_window_id window)
{
    if (menu == nullptr || window == 0)
    {
        return 0;
    }
    for (const reach_context_menu_closing_window &entry : menu->closing_windows)
    {
        if (entry.window == window)
        {
            return 1;
        }
    }
    return 0;
}

static void reach_context_menu_mark_window_closing(reach_context_menu *menu, reach_window_id window)
{
    if (menu == nullptr || window == 0)
    {
        return;
    }
    const double now = reach_motion_now_seconds();
    for (reach_context_menu_closing_window &entry : menu->closing_windows)
    {
        if (entry.window == window)
        {
            entry.closed_seconds = now;
            return;
        }
    }
    menu->closing_windows.push_back({window, now});
}

static void reach_context_menu_load_windows(reach_context_menu *menu,
                                            const reach_menu_request *request,
                                            int32_t expire_closing)
{
    const size_t count = request->windows ? request->window_count : 0;
    reach_window_id hovered_window = menu->state.open && menu->state.window_list_open &&
                                             menu->state.hovered_index < menu->state.item_count
                                         ? menu->state.item_windows[menu->state.hovered_index]
                                         : 0;
    reach_window_id close_hovered_window =
        menu->state.open && menu->state.window_list_open &&
                menu->state.close_hovered_index < menu->state.item_count
            ? menu->state.item_windows[menu->state.close_hovered_index]
            : 0;
    reach_context_menu_prune_closing_windows(menu, expire_closing);
    menu->request = *request;
    menu->request.label[0] = reach_ascii_upper(menu->request.label[0]);
    menu->request.windows = nullptr;
    menu->request.window_count = 0;
    size_t required = count;
    for (size_t index = 0; index < menu->previews.count; ++index)
        if (menu->previews.cards[index].index >= required)
            required = menu->previews.cards[index].index + 1;
    size_t capacity = reach_buffer_capacity(menu->title_capacity, required,
                                            SIZE_MAX / sizeof(reach_context_menu::title));
    if (capacity != menu->title_capacity)
    {
        menu->titles.reset(capacity ? new reach_context_menu::title[capacity]{} : nullptr);
        menu->title_capacity = capacity;
    }
    menu->slots.resize(required);
    menu->preview_windows.resize(required);
    menu->state.item_slots = menu->slots.data();
    menu->state.item_windows = menu->preview_windows.data();
    menu->state.item_titles = menu->titles.get();
    menu->state.item_count = 0;
    menu->state.hovered_index = REACH_CONTEXT_MENU_NO_ITEM;
    menu->state.close_hovered_index = REACH_CONTEXT_MENU_NO_ITEM;
    for (size_t index = 0; index < count; ++index)
    {
        reach_window_id window = request->windows[index].window;
        if (window == 0 || reach_context_menu_window_is_closing(menu, window) ||
            (menu->windows != nullptr &&
             reach_window_tracking_window_by_id(menu->windows, window) == nullptr))
        {
            continue;
        }
        size_t out = menu->state.item_count++;
        menu->state.item_windows[out] = window;
        reach_copy_utf16(menu->state.item_titles[out], REACH_MENU_TEXT_CAPACITY,
                         request->windows[index].title);
        if (window == hovered_window)
        {
            menu->state.hovered_index = out;
        }
        if (window == close_hovered_window)
        {
            menu->state.close_hovered_index = out;
        }
    }
}

static int32_t reach_context_menu_arrange_previews_as(reach_context_menu *menu,
                                                      const reach_context_menu_open_context *ctx,
                                                      int32_t force_cut)
{
    if (ctx->monitor.width <= 0.0f || ctx->monitor.height <= 0.0f)
    {
        return 0;
    }
    reach_context_menu_state *state = &menu->state;
    if (!state->open && menu->layout_initialized &&
        reach_feature_transition_visible(&menu->popup_transition))
        return 0;
    reach_context_menu_open_context previous_context = menu->preview_context;
    int32_t monitor_changed = !reach_rect_equal(previous_context.monitor, ctx->monitor);
    menu->preview_context = *ctx;
    menu->preview_context.request = nullptr;
    menu->preview_context.item_commands = nullptr;
    const int32_t side_drop = ctx->drop_direction == REACH_POPUP_DROP_LEFT ||
                              ctx->drop_direction == REACH_POPUP_DROP_RIGHT;
    float available_width = ctx->monitor.width;
    if (ctx->anchored && side_drop)
    {
        available_width = ctx->drop_direction == REACH_POPUP_DROP_RIGHT
                              ? ctx->monitor.x + ctx->monitor.width - ctx->bar_edge_x
                              : ctx->bar_edge_x - ctx->monitor.x;
        available_width = fmaxf(1.0f, fminf(available_width, ctx->monitor.width));
    }
    float available_height = ctx->monitor.height;
    if (ctx->anchored && !side_drop)
    {
        available_height = ctx->drop_direction == REACH_POPUP_DROP_UP
                               ? ctx->bar_edge_y - ctx->monitor.y
                               : ctx->monitor.y + ctx->monitor.height - ctx->bar_edge_y;
        available_height = fmaxf(1.0f, fminf(available_height, ctx->monitor.height));
    }
    float scale = ctx->dpi_scale > 0.0f ? ctx->dpi_scale : 1.0f;
    int32_t label_mode = state->item_count == 0;
    float base_border = reach_border_thickness(1.0f);
    float margin_dp = reach_context_menu_screen_margin;
    float pad_x_dp =
        label_mode ? reach_context_menu_label_padding_x : reach_context_menu_preview_padding;
    float pad_y_dp =
        label_mode ? reach_context_menu_label_padding_y : reach_context_menu_preview_padding;
    float card_header_dp =
        label_mode ? 0.0f : reach_preview_card_header_dp + reach_preview_card_header_gap_dp;
    float width_chrome = 2.0f * (margin_dp + pad_x_dp + base_border) +
                         (side_drop ? reach_popup_notch_height() : 0.0f);
    scale = fminf(scale, available_width / (width_chrome + 1.0f));
    float chrome_units = 2.0f * (margin_dp + pad_y_dp + base_border) +
                         (side_drop ? 0.0f : reach_popup_notch_height()) +
                         (label_mode ? reach_preview_header_dp : card_header_dp);
    scale = fminf(scale, available_height / (chrome_units + 1.0f));
    float border = reach_border_thickness(scale);
    float gap = reach_preview_gap_dp * scale;
    float nav_size = reach_preview_nav_size_dp * scale;
    float header = reach_preview_header_dp * scale;
    float margin = margin_dp * scale;
    float notch = reach_popup_notch_height_scaled(scale);
    const float left_notch = ctx->drop_direction == REACH_POPUP_DROP_RIGHT ? notch : 0.0f;
    const float right_notch = ctx->drop_direction == REACH_POPUP_DROP_LEFT ? notch : 0.0f;
    const float layout_notch = side_drop ? 0.0f : notch;
    float label_padding_x = reach_context_menu_label_padding_x * scale;
    float label_padding_y = reach_context_menu_label_padding_y * scale;
    float preview_pad = reach_context_menu_preview_padding * scale;
    const float room_notch = side_drop ? notch : 0.0f;
    float room =
        label_mode
            ? fmaxf(0.0f, available_width - 2.0f * (margin + border + label_padding_x) - room_notch)
            : fmaxf(1.0f, available_width - 2.0f * (margin + border + preview_pad) - room_notch);
    float card_header_total =
        (reach_preview_card_header_dp + reach_preview_card_header_gap_dp) * scale;
    float max_card_height = fmaxf(1.0f, available_height - 2.0f * (margin + border + preview_pad) -
                                            layout_notch - (label_mode ? 0.0f : card_header_total));
    std::vector<float> aspects(state->item_count);
    std::vector<int32_t> live(state->item_count);
    for (size_t index = 0; index < state->item_count; ++index)
    {
        reach_rect_f32 frame = {};
        int32_t valid = reach_window_tracking_window_frame_bounds(
                            menu->windows, state->item_windows[index], &frame) == REACH_OK &&
                        isfinite(frame.width) && isfinite(frame.height);
        aspects[index] = reach_window_preview_aspect(frame);
        const reach_window_snapshot *window =
            reach_window_tracking_window_by_id(menu->windows, state->item_windows[index]);
        live[index] = valid && window != nullptr;
        if (window != nullptr)
        {
            if (window->title[0] != 0)
            {
                reach_copy_utf16(state->item_titles[index], REACH_MENU_TEXT_CAPACITY,
                                 window->title);
            }
            else
            {
                reach_window_tracking_app_display_name(window, state->item_titles[index],
                                                       REACH_MENU_TEXT_CAPACITY);
            }
        }
    }
    std::vector<float> slot_aspects(state->item_count);
    std::vector<float> natural_slot_widths(state->item_count);
    float base_height = fminf(reach_preview_height_dp * scale, max_card_height);
    for (size_t index = 0; index < state->item_count; ++index)
    {
        slot_aspects[index] = fminf(fmaxf(aspects[index], reach_preview_min_slot_aspect),
                                    reach_preview_max_slot_aspect);
        natural_slot_widths[index] = slot_aspects[index] * base_height;
    }
    size_t page_start = 0;
    size_t page_len = state->item_count;
    size_t prev_start = 0;
    size_t next_start = 0;
    int32_t paginated = 0;
    float page_room = room;
    if (!label_mode && state->item_count > 0)
    {
        float total_width = 0.0f;
        for (size_t index = 0; index < state->item_count; ++index)
            total_width += (index > 0 ? gap : 0.0f) + natural_slot_widths[index];
        int32_t fits_single =
            state->item_count <= reach_preview_max_page_items && total_width <= room + 0.01f;
        if (state->item_count > 1 && !fits_single)
        {
            float nav_total = nav_size * 2.0f;
            if (room > nav_total + 1.0f)
            {
                paginated = 1;
                page_room = room - nav_total;
                size_t max_start = reach_preview_pack_backward(natural_slot_widths.data(),
                                                               state->item_count, gap, page_room);
                if (max_start == 0)
                {
                    paginated = 0;
                    page_room = room;
                    menu->preview_page_start = 0;
                }
                else
                {
                    if (menu->preview_page_start > max_start)
                        menu->preview_page_start = max_start;
                    page_start = menu->preview_page_start;
                    page_len = reach_preview_pack_forward(
                        natural_slot_widths.data(), state->item_count, page_start, gap, page_room);
                    prev_start = reach_preview_pack_backward(natural_slot_widths.data(), page_start,
                                                             gap, page_room);
                    next_start = page_start + page_len < state->item_count
                                     ? (page_start + page_len < max_start ? page_start + page_len
                                                                          : max_start)
                                     : page_start;
                }
            }
        }
        else
        {
            menu->preview_page_start = 0;
        }
    }
    else
    {
        menu->preview_page_start = 0;
    }

    float height = label_mode
                       ? 0.0f
                       : reach_window_preview_height(slot_aspects.data() + page_start, page_len,
                                                     base_height, max_card_height, page_room);
    float fit_scale = label_mode ? 1.0f
                                 : reach_window_preview_row_fit(slot_aspects.data() + page_start,
                                                                page_len, height, gap, page_room);
    float tallest_popup =
        label_mode ? (border + label_padding_y) * 2.0f + layout_notch + header
                   : (border + preview_pad) * 2.0f + layout_notch + base_height + card_header_total;
    float label_width = label_mode ? fminf(room, ceilf(reach_text_width_or_estimate(
                                                     &ctx->text_measure, menu->request.label,
                                                     reach_context_menu_label_text_size * scale,
                                                     REACH_TEXT_WEIGHT_SEMIBOLD, .56f)))
                                   : 0.0f;
    height *= fit_scale;
    float card_scale = label_mode ? scale : scale * fit_scale;
    float card_header_height = reach_preview_card_header_dp * card_scale;
    float card_header_gap = reach_preview_card_header_gap_dp * card_scale;
    float card_total_height = label_mode ? 0.0f : height + card_header_height + card_header_gap;
    float card_gap = gap * fit_scale;
    float content_width = 0.0f;
    for (size_t visible = 0; visible < page_len; ++visible)
    {
        size_t index = page_start + visible;
        content_width += (visible > 0 ? card_gap : 0.0f) + slot_aspects[index] * height;
    }
    reach_context_menu_preview_layout layout = {};
    layout.card_scale = card_scale;
    layout.label_mode = label_mode;
    layout.label_width = label_width;
    layout.label_height = header;
    layout.page_start = paginated ? page_start : 0;
    layout.prev_start = paginated ? prev_start : 0;
    layout.next_start = paginated ? next_start : 0;
    layout.paginated = paginated;
    layout.nav_size = paginated ? nav_size : 0.0f;
    layout.nav_gap = 0.0f;
    float side_inset = border + (label_mode ? label_padding_x : preview_pad) +
                       (paginated ? layout.nav_size : 0.0f);
    float row_width = fminf(page_room, content_width);
    float target_width =
        label_mode ? label_width + (label_padding_x + border) * 2.0f
                   : fminf(room + (border + preview_pad) * 2.0f, row_width + side_inset * 2.0f);
    target_width += side_drop ? notch : 0.0f;
    float content = label_mode ? header : card_total_height;
    float chrome_y = label_mode ? (border + label_padding_y) * 2.0f + layout_notch
                                : (border + preview_pad) * 2.0f + layout_notch;
    double now = reach_motion_now_seconds();
    int32_t cut = force_cut || !menu->layout_initialized ||
                  !reach_feature_transition_visible(&menu->popup_transition) || monitor_changed ||
                  scale != state->dpi_scale || border != menu->previews.border ||
                  label_mode != menu->previews.label_mode ||
                  (menu->previews.paginated && layout.paginated &&
                   layout.page_start != menu->previews.page_start) ||
                  !reach_rect_equal(previous_context.anchor_button, ctx->anchor_button) ||
                  previous_context.drop_direction != ctx->drop_direction ||
                  previous_context.bar_edge_y != ctx->bar_edge_y ||
                  previous_context.bar_edge_x != ctx->bar_edge_x;
    layout.count = label_mode ? 0 : page_len;
    layout.cards.resize(layout.count);
    if (menu->previews.cards.size() < layout.count)
        menu->previews.cards.resize(layout.count);
    layout.border = border;
    layout.header_y = border + (label_mode ? label_padding_y : preview_pad) +
                      (ctx->drop_direction == REACH_POPUP_DROP_DOWN ? notch : 0.0f);
    int32_t sources_changed = layout.count != menu->previews.count ||
                              label_mode != menu->previews.label_mode ||
                              layout.paginated != menu->previews.paginated ||
                              layout.page_start != menu->previews.page_start;
    int32_t membership_changed = sources_changed;
    int32_t source_geometry_changed = 0;
    size_t survivors = 0;
    float close_size = fminf(reach_preview_card_close_dp * layout.card_scale, card_header_height);
    float thumb_top = card_header_height + card_header_gap;
    for (size_t visible = 0; visible < layout.count; ++visible)
    {
        size_t index = page_start + visible;
        auto &card = layout.cards[visible];
        card.window = state->item_windows[index];
        card.index = index;
        card.live = live[index];
        card.slot_width = slot_aspects[index] * height;
        card.height = card_total_height;
        card.header_height = card_header_height;
        card.thumb_height = height;
        if (aspects[index] < reach_preview_min_slot_aspect)
        {
            card.source_width = aspects[index] * height;
            card.source_height = height;
            card.thumb_x = (card.slot_width - card.source_width) * 0.5f;
            card.thumb_y = thumb_top;
        }
        else if (aspects[index] > reach_preview_max_slot_aspect)
        {
            card.source_width = card.slot_width;
            card.source_height = card.slot_width / aspects[index];
            card.thumb_x = 0.0f;
            card.thumb_y = thumb_top + (height - card.source_height) * 0.5f;
        }
        else
        {
            card.source_width = card.slot_width;
            card.source_height = height;
            card.thumb_x = 0.0f;
            card.thumb_y = thumb_top;
        }
        float close_x = fmaxf(0.0f, card.slot_width - close_size);
        float close_y = (card_header_height - close_size) * 0.5f;
        card.close_local = {close_x, close_y, close_size, close_size};
        source_geometry_changed |=
            card.slot_width != menu->previews.cards[visible].slot_width ||
            card.height != menu->previews.cards[visible].height ||
            card.header_height != menu->previews.cards[visible].header_height ||
            card.thumb_height != menu->previews.cards[visible].thumb_height ||
            card.thumb_x != menu->previews.cards[visible].thumb_x ||
            card.thumb_y != menu->previews.cards[visible].thumb_y ||
            card.source_width != menu->previews.cards[visible].source_width ||
            card.source_height != menu->previews.cards[visible].source_height;
        sources_changed |= card.window != menu->previews.cards[visible].window;
        membership_changed |= card.window != menu->previews.cards[visible].window ||
                              card.live != menu->previews.cards[visible].live;
        for (size_t old = 0; old < menu->previews.count; ++old)
            if (menu->previews.cards[old].window == card.window)
            {
                ++survivors;
                card.render_id = menu->previews.cards[old].render_id;
            }
        if (card.render_id == 0)
        {
            card.render_id = menu->next_card_id;
            menu->next_card_id += 16;
        }
    }
    int32_t restart =
        sources_changed || source_geometry_changed || fabsf(menu->width.to - target_width) >= .5f;
    if (cut)
    {
        reach_motion_set(&menu->reflow, 1);
        reach_motion_set(&menu->width, target_width);
        menu->layout_cleanup_pending = 0;
    }
    else if (state->open && restart)
    {
        float current = reach_motion_value_at(&menu->width, now);
        reach_motion_start_spec_at(&menu->reflow, 0, 1, 0,
                                   reach_motion_preset_spec(REACH_MOTION_PRESET_SMOOTH), now);
        menu->width = reach_motion_affine(&menu->reflow, target_width - current, current);
        menu->layout_cleanup_pending = 1;
    }
    else if (state->open && !reach_motion_active_at(&menu->reflow, now) &&
             menu->width.to != target_width)
        reach_motion_set(&menu->width, target_width);
    reach_motion_set(&layout.card_size, 1);
    if (!cut && state->open && restart)
    {
        float previous = menu->previews.card_size.generation
                             ? reach_motion_value_at(&menu->previews.card_size, now)
                             : 1.0f;
        float from = previous * menu->previews.card_scale / layout.card_scale;
        if (isfinite(from) && from > 0.0f)
            layout.card_size = reach_motion_affine(&menu->reflow, 1.0f - from, from);
    }
    else if (!cut && menu->previews.card_size.generation &&
             menu->previews.card_scale == layout.card_scale)
        layout.card_size = menu->previews.card_size;
    auto popup_height = reach_motion_affine(&layout.card_size, content, chrome_y);
    reach_popup_anchor anchor = {};
    anchor.button = ctx->anchor_button;
    anchor.monitor = ctx->monitor;
    anchor.bar_edge_y = ctx->bar_edge_y;
    anchor.bar_edge_x = ctx->bar_edge_x;
    anchor.direction = ctx->drop_direction;
    anchor.bar_offset = reach_popup_hidden_notch_bar_offset_scaled(scale);
    anchor.has_bar_offset = 1;
    if (reach_popup_width_motion(&anchor, &menu->width, &popup_height, margin, scale, &layout.body,
                                 &layout.notch) != REACH_OK)
        return 0;
    float near_x = 0, far_x = 0, minimum = 0, maximum = 0, top = 0, bottom = 0;
    reach_motion far = {}, lower = {};
    if (reach_motion_range(&layout.body.x, &near_x, &maximum) != REACH_OK ||
        reach_motion_combine(&layout.body.x, 1, &layout.body.width, 1, 0, &far) != REACH_OK ||
        reach_motion_range(&far, &minimum, &far_x) != REACH_OK ||
        reach_motion_range(&layout.body.y, &top, &maximum) != REACH_OK ||
        reach_motion_combine(&layout.body.y, 1, &layout.body.height, 1, 0, &lower) != REACH_OK ||
        reach_motion_range(&lower, &minimum, &bottom) != REACH_OK)
        return 0;
    float envelope_x = near_x;
    float envelope_far = far_x;
    float envelope_top = top;
    float envelope_bottom = bottom;
    if (ctx->anchored && side_drop)
    {
        float band_width =
            fmaxf(target_width, label_width + (label_padding_x + border) * 2.0f + notch);
        float horizontal_margin = margin * 2.0f < ctx->monitor.width ? margin : 0.0f;
        float vertical_margin = margin * 2.0f < ctx->monitor.height ? margin : 0.0f;
        float band_offset = reach_popup_hidden_notch_bar_offset_scaled(scale);
        float band_left = ctx->drop_direction == REACH_POPUP_DROP_RIGHT
                              ? ctx->bar_edge_x + band_offset
                              : ctx->bar_edge_x - band_width - band_offset;
        band_left = fmaxf(
            ctx->monitor.x + horizontal_margin,
            fminf(band_left, ctx->monitor.x + ctx->monitor.width - band_width - horizontal_margin));
        envelope_x = fminf(near_x, band_left);
        envelope_far = fmaxf(far_x, band_left + band_width);
        envelope_top = fminf(top, ctx->monitor.y + vertical_margin);
        envelope_bottom = fmaxf(bottom, ctx->monitor.y + ctx->monitor.height - vertical_margin);
    }
    else if (ctx->anchored)
    {
        float band_height =
            fmaxf((border + label_padding_y) * 2.0f + notch + header,
                  (border + preview_pad) * 2.0f + notch + base_height + card_header_total);
        float horizontal_margin = margin * 2.0f < ctx->monitor.width ? margin : 0.0f;
        float vertical_margin = margin * 2.0f < ctx->monitor.height ? margin : 0.0f;
        float band_offset = reach_popup_hidden_notch_bar_offset_scaled(scale);
        float band_top = ctx->drop_direction == REACH_POPUP_DROP_DOWN
                             ? ctx->bar_edge_y + band_offset
                             : ctx->bar_edge_y - band_height - band_offset;
        band_top = fmaxf(
            ctx->monitor.y + vertical_margin,
            fminf(band_top, ctx->monitor.y + ctx->monitor.height - band_height - vertical_margin));
        envelope_x = fminf(near_x, ctx->monitor.x + horizontal_margin);
        envelope_far = fmaxf(far_x, ctx->monitor.x + ctx->monitor.width - horizontal_margin);
        envelope_top = fminf(top, band_top);
        envelope_bottom = fmaxf(bottom, band_top + band_height);
    }
    else if (ctx->drop_direction == REACH_POPUP_DROP_UP)
        envelope_top = fminf(top, bottom - tallest_popup);
    else
        envelope_bottom = fmaxf(bottom, top + tallest_popup);
    layout.envelope = {envelope_x, envelope_top, envelope_far - envelope_x,
                       envelope_bottom - envelope_top};
    layout.body_envelope = {near_x, top, far_x - near_x, bottom - top};
    if (!cut)
    {
        float envelope_right =
            fmaxf(envelope_far, menu->previews.envelope.x + menu->previews.envelope.width);
        float envelope_floor =
            fmaxf(envelope_bottom, menu->previews.envelope.y + menu->previews.envelope.height);
        layout.envelope.x = fminf(envelope_x, menu->previews.envelope.x);
        layout.envelope.y = fminf(envelope_top, menu->previews.envelope.y);
        layout.envelope.width = envelope_right - layout.envelope.x;
        layout.envelope.height = envelope_floor - layout.envelope.y;
        far_x = fmaxf(far_x, menu->previews.body_envelope.x + menu->previews.body_envelope.width);
        bottom =
            fmaxf(bottom, menu->previews.body_envelope.y + menu->previews.body_envelope.height);
        layout.body_envelope.x = fminf(near_x, menu->previews.body_envelope.x);
        layout.body_envelope.y = fminf(top, menu->previews.body_envelope.y);
        layout.body_envelope.width = far_x - layout.body_envelope.x;
        layout.body_envelope.height = bottom - layout.body_envelope.y;
    }
    layout.body.x = reach_motion_affine(&layout.body.x, 1, -layout.envelope.x);
    layout.body.y = reach_motion_affine(&layout.body.y, 1, -layout.envelope.y);
    reach_motion fit = {};
    float viewport_inset = side_inset;
    auto available =
        reach_motion_affine(&menu->width, 1, -(viewport_inset * 2.0f + (side_drop ? notch : 0.0f)));
    available = reach_motion_clamp(&available, 0, page_room);
    if (content_width > 0)
    {
        fit = reach_motion_affine(&available, 1 / content_width, 0);
        fit = reach_motion_clamp(&fit, 0, 1);
    }
    else
        reach_motion_set(&fit, 1);
    reach_motion size = {};
    if (reach_motion_min(&fit, &layout.card_size, &size) != REACH_OK)
        return 0;
    reach_motion_set(&layout.viewport.x, left_notch + viewport_inset);
    reach_motion_set(&layout.viewport.y, layout.header_y);
    layout.viewport.width = available;
    layout.viewport.height = reach_motion_affine(&layout.card_size, content, 0);
    float prefix = 0;
    auto center = reach_motion_affine(&menu->width, .5f, .5f * (left_notch - right_notch));
    for (size_t visible = 0; visible < layout.count; ++visible)
    {
        auto &card = layout.cards[visible];
        card.size = size;
        if (reach_motion_combine(&center, 1, &size, prefix - content_width * .5f, 0,
                                 &card.motion.x) != REACH_OK ||
            reach_motion_combine(&layout.card_size, content * .5f, &size, -card_total_height * .5f,
                                 layout.header_y, &card.motion.y) != REACH_OK)
            return 0;
        card.motion.width = reach_motion_affine(&size, card.slot_width, 0);
        card.motion.height = reach_motion_affine(&size, card_total_height, 0);
        prefix += card.slot_width + card_gap;
    }
    state->dpi_scale = scale;
    if (reach_context_menu_reflow_previews(menu, &layout, now, restart,
                                           cut || (sources_changed && survivors == 0)) != REACH_OK)
        return 0;
    int32_t changed = !reach_rect_equal(layout.envelope, menu->previews.envelope) ||
                      !reach_motion_equal(&layout.body.width, &menu->previews.body.width) ||
                      !reach_motion_equal(&layout.body.x, &menu->previews.body.x) ||
                      !reach_motion_equal(&layout.body.y, &menu->previews.body.y) ||
                      !reach_motion_equal(&layout.body.height, &menu->previews.body.height) ||
                      !reach_motion_equal(&layout.notch, &menu->previews.notch) ||
                      layout.card_scale != menu->previews.card_scale ||
                      layout.label_mode != menu->previews.label_mode ||
                      layout.label_width != menu->previews.label_width ||
                      layout.page_start != menu->previews.page_start ||
                      layout.paginated != menu->previews.paginated;
    for (size_t index = 0; index < layout.count; ++index)
    {
        const auto &card = layout.cards[index];
        const auto &old = menu->previews.cards[index];
        changed |=
            card.index != old.index ||
            (card.slot_width != old.slot_width || card.height != old.height ||
             card.thumb_x != old.thumb_x || card.thumb_y != old.thumb_y ||
             card.source_width != old.source_width || card.source_height != old.source_height ||
             card.header_height != old.header_height || card.thumb_height != old.thumb_height) ||
            !reach_motion_equal(&card.motion.x, &old.motion.x) ||
            !reach_motion_equal(&card.motion.y, &old.motion.y) ||
            !reach_motion_equal(&card.motion.width, &old.motion.width) ||
            !reach_motion_equal(&card.motion.height, &old.motion.height);
    }
    if (membership_changed)
    {
        ++menu->preview_generation;
        changed = 1;
    }

    menu->layout_initialized = 1;
    state->anchored = ctx->anchored;
    state->drop_direction = ctx->drop_direction;
    state->notch_anchor_x = side_drop ? (ctx->anchor_button.y + ctx->anchor_button.height * .5f)
                                      : (ctx->anchor_button.x + ctx->anchor_button.width * .5f);
    state->visible_count = layout.count;
    state->page_start = layout.page_start;
    state->paginated = layout.paginated;
    menu->previews = std::move(layout);
    reach_context_menu_sync_sampled_state(menu);
    menu->request.anchor_button = ctx->anchor_button;
    menu->request.bar_edge_y = ctx->bar_edge_y;
    menu->request.bar_edge_x = ctx->bar_edge_x;
    menu->request.anchored = ctx->anchored;
    menu->request.drop_direction = ctx->drop_direction;
    menu->hover_margin = 12.0f * scale;
    reach_context_menu_anchor_presentation(menu);
    return changed;
}

int32_t reach_context_menu_arrange_previews(reach_context_menu *menu,
                                            const reach_context_menu_open_context *ctx)
{
    return reach_context_menu_arrange_previews_as(menu, ctx, 0);
}

int32_t reach_context_menu_settle_previews(reach_context_menu *menu)
{
    return reach_context_menu_arrange_previews_as(menu, &menu->preview_context, 1);
}

void reach_context_menu_open_window_list(reach_context_menu *menu, size_t target_index,
                                         const reach_context_menu_open_context *ctx)
{
    if (menu == nullptr || ctx == nullptr || ctx->request == nullptr ||
        (ctx->request->window_count == 0 && ctx->request->label[0] == 0))
    {
        return;
    }
    if (!menu->state.open)
        reach_context_menu_reset_preview_layout(menu);
    const int32_t switched_target = !menu->state.open || menu->state.target_index != target_index;
    if (switched_target)
    {
        menu->preview_page_start = 0;
        menu->nav_hovered = 0;
    }
    menu->state.item_count = 0;
    reach_context_menu_load_windows(menu, ctx->request, switched_target);
    if (menu->state.item_count == 0 && menu->request.label[0] == 0)
    {
        return;
    }
    menu->aim = {};
    menu->state.power_open = 0;
    menu->state.window_list_open = 1;
    menu->state.target_index = target_index;
    reach_context_menu_arrange_previews(menu, ctx);
    reach_feature_transition_configure(&menu->popup_transition, menu->state.dpi_scale,
                                       ctx->drop_direction);
    reach_context_menu_anchor_presentation(menu);
    menu->state.open = 1;
    reach_feature_transition_set_open(&menu->popup_transition, 1);
    reach_motion_set(&menu->hover, 0.0f);
    reach_motion_set(&menu->close_hover, 0.0f);
}

void reach_context_menu_refresh_window_list(reach_context_menu *menu,
                                            const reach_menu_request *request)
{
    if (menu == nullptr || !menu->state.open || !menu->state.window_list_open || request == nullptr)
    {
        return;
    }
    reach_context_menu_load_windows(menu, request, 0);
    menu->state.target_index = request->target_index;
    if (menu->state.item_count == 0 && menu->request.label[0] == 0)
    {
        reach_context_menu_set_open(menu, 0);
    }
    else
    {
        reach_context_menu_open_context ctx = menu->preview_context;
        ctx.anchor_button = request->anchor_button;
        ctx.bar_edge_y = request->bar_edge_y;
        ctx.bar_edge_x = request->bar_edge_x;
        ctx.drop_direction = request->drop_direction;
        ctx.anchored = request->anchored;
        reach_context_menu_arrange_previews(menu, &ctx);
    }
}

size_t reach_context_menu_window_list_remove(reach_context_menu *menu, uintptr_t window)
{
    if (menu == nullptr || !menu->state.window_list_open)
    {
        return menu != nullptr ? menu->state.item_count : 0;
    }
    for (size_t index = 0; index < menu->state.item_count; ++index)
    {
        if (menu->state.item_windows[index] != window)
        {
            continue;
        }
        for (size_t next = index + 1; next < menu->state.item_count; ++next)
        {
            menu->state.item_windows[next - 1] = menu->state.item_windows[next];
            reach_copy_utf16(menu->state.item_titles[next - 1], REACH_MENU_TEXT_CAPACITY,
                             menu->state.item_titles[next]);
        }
        --menu->state.item_count;
        menu->state.item_windows[menu->state.item_count] = 0;
        menu->state.item_titles[menu->state.item_count][0] = 0;
        menu->state.hovered_index = REACH_CONTEXT_MENU_NO_ITEM;
        menu->state.close_hovered_index = REACH_CONTEXT_MENU_NO_ITEM;
        reach_context_menu_arrange_previews(menu, &menu->preview_context);
        break;
    }
    return menu->state.item_count;
}

size_t reach_context_menu_window_list_close(reach_context_menu *menu, uintptr_t window)
{
    reach_context_menu_mark_window_closing(menu, window);
    return reach_context_menu_window_list_remove(menu, window);
}

void reach_context_menu_notify_windows_changed(reach_context_menu *menu,
                                               reach_feature_tick_result *out)
{
    if (menu == nullptr || out == nullptr || !menu->state.open || !menu->state.window_list_open)
    {
        return;
    }
    reach_context_menu_prune_closing_windows(menu, 0);
    for (size_t index = menu->state.item_count; index > 0; --index)
    {
        if (reach_window_tracking_window_by_id(menu->windows,
                                               menu->state.item_windows[index - 1]) == nullptr)
        {
            reach_context_menu_window_list_remove(menu, menu->state.item_windows[index - 1]);
        }
    }
    if (menu->state.item_count == 0 && menu->request.label[0] == 0)
    {
        reach_context_menu_set_open(menu, 0);
    }
    else
    {
        reach_context_menu_arrange_previews(menu, &menu->preview_context);
    }
    out->redraw = 1;
    out->relayout = 1;
    out->request_update = 1;
}

size_t reach_context_menu_preview_generation(const reach_context_menu *menu)
{
    return menu != nullptr ? menu->preview_generation : 0;
}
