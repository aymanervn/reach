#include "launcher_internal.h"

#include "launcher_common.h"

#include <math.h>
#include <new>
#include <vector>

#include "reach/core/typography.h"
#include "reach/features/common/presentation.h"

static constexpr float reach_launcher_presentation_outer_scale = 1.06f;
static constexpr double reach_launcher_open_delay_seconds = 0.7;
static constexpr double reach_launcher_files_grace_seconds = 0.08;
static constexpr double reach_launcher_refresh_wait_seconds = 3.0;
static constexpr size_t reach_launcher_row_overscan = 1;
static constexpr size_t reach_launcher_row_window = REACH_LAUNCHER_ROW_CAPACITY - 4;
#include "reach/features/common/blink.h"
#include "reach/support/util.h"
#include "reach/core/metrics.h"
#include "reach/core/motion_presets.h"

struct reach_launcher_found
{
    std::vector<reach_search_candidate> results;
    size_t count;
    int32_t ready;
};

struct reach_launcher
{
    reach_motion body_height;
    reach_motion results_opacity;
    double results_deadline;
    float dpi_scale;
    float row_pitch;
    reach_keyed_row rows[REACH_LAUNCHER_ROW_CAPACITY];
    std::vector<reach_launcher_result> row_results;
    reach_selection_pill selection;
    int32_t selection_valid;
    reach_motion press_feedback;
    reach_motion hover_opacity;
    size_t hover_index;
    int32_t hover_valid;
    uint32_t results_revision;
    uint32_t synced_revision;
    size_t synced_scroll;
    size_t synced_first;
    size_t synced_selected;
    float synced_pitch;
    reach_feature_transition surface_transition;
    reach_motion presentation_scale;
    reach_blink caret;
    int32_t caret_retained;
    reach_launcher_state state;
    reach_search_service *search;
    uint32_t search_generation;
    reach_launcher_found names;
    reach_launcher_found files;
    int32_t files_error;
    int32_t results_open;
    double open_deadline;
    double files_deadline;
    uint32_t rows_generation;
    int32_t rows_have_files;
    reach_search_candidate suggestion;
    int32_t suggestion_valid;
    int32_t completion_dismissed;
    int32_t shift_down;
    int32_t alt_down;
    int32_t query_restored;
    reach_window_layout *layouts;
    reach_icon_service *icons;
    uint16_t terminal_icon_ref[REACH_SEARCH_RESULT_PATH_CAPACITY];
    reach_launcher_layout pointer_layout;
    int32_t pointer_layout_valid;
    reach_launcher_text_cache text_cache;
    int32_t icon_prefetch_valid;
    uint32_t icon_prefetch_revision;
    float icon_prefetch_scale;
    size_t icon_prefetch_selection;
    size_t icon_prefetch_window_first;
    size_t icon_prefetch_window_count;
    int32_t icon_prefetch_suggestion;
};

void reach_launcher_text_cache_reset(reach_launcher_text_cache *cache, float dpi_scale,
                                     const reach_text_measure_port *measure)
{
    if (cache == nullptr)
    {
        return;
    }
    const reach_text_measure_port empty = {};
    reach_text_measure_port current = measure != nullptr ? *measure : empty;
    int32_t changed = !cache->valid || cache->dpi_scale != dpi_scale ||
                      cache->measure.context != current.context ||
                      cache->measure.measure != current.measure;
    cache->valid = 1;
    cache->dpi_scale = dpi_scale;
    cache->measure = current;
    if (changed)
    {
        cache->entry_count = 0;
    }
}

reach_launcher_text_cache *reach_launcher_text_cache_mut(reach_launcher *launcher)
{
    return launcher != nullptr ? &launcher->text_cache : nullptr;
}

float reach_launcher_text_width(reach_launcher_text_cache *cache,
                                const reach_text_measure_port *measure, const uint16_t *text,
                                float size, int32_t weight, float tracking)
{
    if (cache == nullptr || measure == nullptr)
    {
        return reach_text_width_or_estimate(measure, text, size, weight, tracking);
    }
    for (size_t index = 0; index < cache->entry_count; ++index)
    {
        reach_launcher_text_cache_entry *entry = &cache->entries[index];
        if (entry->size == size && entry->weight == weight && entry->tracking == tracking &&
            reach_utf16_equal(entry->text, text))
        {
            return entry->width;
        }
    }
    float width = reach_text_width_or_estimate(measure, text, size, weight, tracking);
    if (cache->entry_count < REACH_LAUNCHER_TEXT_CACHE_SLOTS)
    {
        reach_launcher_text_cache_entry *entry = &cache->entries[cache->entry_count];
        entry->text = text;
        entry->size = size;
        entry->weight = weight;
        entry->tracking = tracking;
        entry->width = width;
        cache->entry_count += 1;
    }
    return width;
}

static int32_t reach_launcher_results_attached(const reach_launcher_state *state)
{
    return state != nullptr &&
           (state->model.result_count > 0 || reach_launcher_message_row_visible(&state->model));
}

reach_motion reach_launcher_body_height_motion(const reach_launcher *launcher)
{
    return launcher != nullptr ? launcher->body_height : reach_motion{};
}

reach_motion reach_launcher_results_opacity_motion(const reach_launcher *launcher)
{
    return launcher != nullptr ? launcher->results_opacity : reach_motion{};
}

static int32_t reach_launcher_results_animated(const reach_launcher *launcher)
{
    return launcher->state.model.open && launcher->pointer_layout_valid &&
           reach_feature_transition_visible(&launcher->surface_transition);
}

reach_pressable_feedback_style reach_launcher_pressable_feedback(reach_launcher *launcher)
{
    reach_pressable_feedback_style feedback = {};
    feedback.motion = launcher != nullptr ? &launcher->press_feedback : nullptr;
    feedback.pressed_value = 1.0f;
    return feedback;
}

static int32_t reach_launcher_fade_to(reach_launcher *launcher, reach_motion *motion,
                                      int32_t visible)
{
    float target = visible ? 1.0f : 0.0f;
    if (motion->generation != 0 && motion->to == target)
        return 0;
    if (!reach_launcher_results_animated(launcher))
        reach_motion_set(motion, target);
    else
        reach_motion_animate_spec_to_at(
            motion, target,
            visible ? reach_motion_preset_spec(REACH_MOTION_PRESET_FADE_IN)
                    : reach_motion_preset_spec(REACH_MOTION_PRESET_FADE_OUT),
            reach_motion_now_seconds());
    return 1;
}

static int32_t reach_launcher_set_hover(reach_launcher *launcher, size_t index, int32_t hovered)
{
    int32_t changed = 0;
    if (hovered && (!launcher->hover_valid || launcher->hover_index != index))
    {
        launcher->hover_index = index;
        launcher->hover_valid = 1;
        changed = 1;
    }
    return reach_launcher_fade_to(launcher, &launcher->hover_opacity, hovered) || changed;
}

static void reach_launcher_refresh_results_deadline(reach_launcher *launcher)
{
    launcher->results_deadline = 0;
    if (reach_motion_active(&launcher->body_height))
        launcher->results_deadline = reach_motion_deadline(&launcher->body_height);
    if (reach_motion_active(&launcher->results_opacity))
        launcher->results_deadline =
            fmax(launcher->results_deadline, reach_motion_deadline(&launcher->results_opacity));
    if (reach_scroll_view_active(&launcher->state.scroll))
        launcher->results_deadline =
            fmax(launcher->results_deadline, reach_scroll_view_deadline(&launcher->state.scroll));
    if (reach_keyed_rows_active(launcher->rows, REACH_LAUNCHER_ROW_CAPACITY))
        launcher->results_deadline =
            fmax(launcher->results_deadline,
                 reach_keyed_rows_deadline(launcher->rows, REACH_LAUNCHER_ROW_CAPACITY));
    const reach_motion *selection[] = {&launcher->selection.rect.x, &launcher->selection.rect.y,
                                       &launcher->selection.rect.width,
                                       &launcher->selection.rect.height};
    for (const reach_motion *motion : selection)
    {
        if (reach_motion_active(motion))
            launcher->results_deadline =
                fmax(launcher->results_deadline, reach_motion_deadline(motion));
    }
}

struct reach_launcher_row_match
{
    const reach_launcher *launcher;
    size_t start;
};

static int32_t reach_launcher_row_same(const void *context, size_t slot, size_t item_index)
{
    const reach_launcher_row_match *match = static_cast<const reach_launcher_row_match *>(context);
    if (slot >= match->launcher->row_results.size() ||
        match->start + item_index >= match->launcher->state.model.results.size())
        return 0;
    const reach_launcher_result &held = match->launcher->row_results[slot];
    const reach_launcher_result &item =
        match->launcher->state.model.results[match->start + item_index];
    if (held.action != item.action)
        return 0;
    if (item.action == REACH_LAUNCHER_RESULT_OPEN_LAYOUT)
        return held.payload.layout.id == item.payload.layout.id;
    if (item.action != REACH_LAUNCHER_RESULT_OPEN_SEARCH)
        return 1;
    return reach_utf16_equal(held.payload.search.path, item.payload.search.path) &&
           reach_utf16_equal(held.payload.search.arguments, item.payload.search.arguments) &&
           reach_utf16_equal(held.payload.search.app_user_model_id,
                             item.payload.search.app_user_model_id);
}

static int32_t reach_launcher_rows_held(const reach_launcher *launcher)
{
    for (const reach_keyed_row &row : launcher->rows)
    {
        if (row.lifecycle != REACH_KEYED_ROW_EMPTY)
            return 1;
    }
    return 0;
}

static reach_rect_f32 reach_launcher_selection_rect(const reach_launcher *launcher)
{
    const reach_launcher_layout &layout = launcher->pointer_layout;
    float scale = launcher->dpi_scale;
    const reach_launcher_model &model = launcher->state.model;
    float row_y_dp = model.selected_result_index < model.result_count
                         ? model.results[model.selected_result_index].y_dp
                         : 0.0f;
    reach_rect_f32 rect = {};
    rect.x = layout.search_result_items.x - layout.bounds.x + 6.0f * scale;
    rect.y = layout.search_result_items.y - layout.bounds.y + row_y_dp * scale + 5.0f * scale;
    rect.width = fmaxf(0.0f, layout.search_result_items.width - 12.0f * scale);
    rect.height = fmaxf(0.0f, launcher->row_pitch - 10.0f * scale);
    return rect;
}

static void reach_launcher_row_window_range(const reach_launcher *launcher, size_t *out_first,
                                            size_t *out_count)
{
    const reach_launcher_model &model = launcher->state.model;
    float scale = launcher->dpi_scale > 0.0f ? launcher->dpi_scale : 1.0f;
    float tops[REACH_SEARCH_MAX_RESULTS] = {};
    size_t count = model.result_count < REACH_SEARCH_MAX_RESULTS ? model.result_count
                                                                 : REACH_SEARCH_MAX_RESULTS;
    for (size_t index = 0; index < count; ++index)
        tops[index] = model.results[index].y_dp * scale;
    reach_scroll_view_window window = reach_scroll_view_offset_window(
        &launcher->state.scroll, tops, count, launcher->row_pitch,
        launcher->pointer_layout.search_result_items.height,
        (float)reach_launcher_row_overscan * launcher->row_pitch, reach_launcher_row_window);
    *out_first = window.first;
    *out_count = window.count;
}

static void reach_launcher_sync_rows(reach_launcher *launcher, int32_t refill = 0)
{
    if (launcher == nullptr || !launcher->pointer_layout_valid || launcher->row_pitch <= 0.0f)
        return;
    const reach_launcher_model &model = launcher->state.model;
    size_t start = reach_launcher_result_scroll_offset_state(&launcher->state);
    int32_t results_changed = launcher->synced_revision != launcher->results_revision;
    int32_t pitch_changed = launcher->synced_pitch != launcher->row_pitch;
    int32_t scroll_changed = launcher->synced_scroll != start;
    int32_t selected_changed = launcher->synced_selected != model.selected_result_index;
    if (!results_changed && !pitch_changed && !scroll_changed && !selected_changed && !refill)
        return;
    double now = reach_motion_now_seconds();
    int32_t animated = !pitch_changed && reach_launcher_results_animated(launcher);
    reach_keyed_row_change changes[REACH_KEYED_ROWS_MAX_CHANGES(REACH_LAUNCHER_ROW_CAPACITY)];
    (void)reach_keyed_rows_release_settled(launcher->rows, REACH_LAUNCHER_ROW_CAPACITY, changes,
                                           REACH_LAUNCHER_ROW_CAPACITY);
    reach_scroll_view_mode scroll_mode = REACH_SCROLL_VIEW_SET;
    if (animated && (results_changed || selected_changed))
        scroll_mode = REACH_SCROLL_VIEW_GLIDE;
    else if (animated && !reach_scroll_view_dragging(&launcher->state.scroll))
        scroll_mode = REACH_SCROLL_VIEW_WHEEL;
    (void)reach_scroll_view_sync(&launcher->state.scroll, scroll_mode, now);
    size_t first = 0;
    size_t count = 0;
    reach_launcher_row_window_range(launcher, &first, &count);
    if (results_changed || pitch_changed || scroll_changed || refill ||
        first != launcher->synced_first)
    {
        float scale = launcher->dpi_scale > 0.0f ? launcher->dpi_scale : 1.0f;
        float targets[REACH_LAUNCHER_ROW_CAPACITY] = {};
        for (size_t index = 0; index < count; ++index)
            targets[index] = model.results[first + index].y_dp * scale;
        reach_launcher_row_match match = {launcher, first};
        reach_keyed_rows_sync_input input = {};
        input.count = count;
        input.targets = targets;
        input.same = reach_launcher_row_same;
        input.context = &match;
        input.animate = animated;
        input.now_seconds = now;
        (void)reach_keyed_rows_sync(launcher->rows, REACH_LAUNCHER_ROW_CAPACITY, &input, changes,
                                    REACH_KEYED_ROWS_MAX_CHANGES(REACH_LAUNCHER_ROW_CAPACITY));
        for (size_t slot = 0; slot < REACH_LAUNCHER_ROW_CAPACITY; ++slot)
        {
            const reach_keyed_row &row = launcher->rows[slot];
            if (row.lifecycle == REACH_KEYED_ROW_LIVE && first + row.index < model.result_count)
            {
                if (launcher->row_results.size() < REACH_LAUNCHER_ROW_CAPACITY)
                    launcher->row_results.resize(REACH_LAUNCHER_ROW_CAPACITY);
                launcher->row_results[slot] = model.results[first + row.index];
            }
        }
        launcher->synced_first = first;
    }
    first = launcher->synced_first;
    if (model.result_count > 0)
    {
        reach_selection_pill_mode mode = REACH_SELECTION_PILL_SET;
        if (animated && launcher->selection_valid)
            mode = results_changed ? REACH_SELECTION_PILL_JUMP
                                   : reach_selection_pill_mode_for_distance(
                                         launcher->synced_selected, model.selected_result_index);
        reach_selection_pill_retarget(&launcher->selection, reach_launcher_selection_rect(launcher),
                                      model.selected_result_index, mode, now);
        launcher->selection_valid = 1;
    }
    else if (!reach_launcher_rows_held(launcher))
        launcher->selection_valid = 0;
    launcher->synced_revision = launcher->results_revision;
    launcher->synced_pitch = launcher->row_pitch;
    launcher->synced_scroll = start;
    launcher->synced_selected = model.selected_result_index;
    reach_launcher_refresh_results_deadline(launcher);
}

void reach_launcher_fill_row_render_input(const reach_launcher *launcher,
                                          reach_launcher_render_input *input)
{
    if (launcher == nullptr || input == nullptr)
        return;
    input->rows = launcher->rows;
    input->row_results = launcher->row_results.data();
    input->row_start = launcher->synced_first;
    input->row_pitch = launcher->row_pitch;
    input->scroll = &launcher->state.scroll;
    input->selection = launcher->selection.rect;
    input->has_selection = launcher->selection_valid && !launcher->state.model.selection_none;
    input->press_feedback = launcher->press_feedback;
    input->press_index = reach_pressable_feedback_index(&launcher->state.pressable);
    input->has_press = input->press_index < launcher->state.model.result_count &&
                       launcher->press_feedback.generation != 0;
    input->press_category = input->press_index - REACH_SEARCH_MAX_RESULTS;
    input->has_category_press = input->press_index >= REACH_SEARCH_MAX_RESULTS &&
                                input->press_category < REACH_SEARCH_CATEGORY_COUNT &&
                                launcher->press_feedback.generation != 0;
    input->hover_opacity = launcher->hover_opacity;
    input->hover_index = launcher->hover_index;
    input->has_hover =
        launcher->hover_valid && launcher->hover_index < launcher->state.model.result_count;
    input->show_full_paths = launcher->alt_down;
}

static void reach_launcher_sync_results_opacity(reach_launcher *launcher, int32_t was_attached)
{
    if (launcher == nullptr)
    {
        return;
    }
    int32_t attached = reach_launcher_results_attached(&launcher->state);
    float target = attached ? 1.0f : 0.0f;
    launcher->results_revision += 1;
    if (launcher->hover_valid && launcher->hover_index >= launcher->state.model.result_count)
    {
        launcher->hover_valid = 0;
        (void)reach_launcher_fade_to(launcher, &launcher->hover_opacity, 0);
    }
    if (!reach_launcher_results_animated(launcher))
        reach_motion_set(&launcher->results_opacity, target);
    else if (attached != was_attached || launcher->results_opacity.to != target)
        reach_motion_animate_spec_to_at(
            &launcher->results_opacity, target,
            attached ? reach_motion_preset_spec(REACH_MOTION_PRESET_FADE_IN)
                     : reach_motion_preset_spec(REACH_MOTION_PRESET_FADE_OUT),
            reach_motion_now_seconds());
    reach_launcher_refresh_results_deadline(launcher);
}

static void reach_launcher_sync_body_height(reach_launcher *launcher, float target, int32_t animate)
{
    REACH_ASSERT(isfinite(target) && target >= 0.0f);
    if (!animate || launcher->body_height.generation == 0)
        reach_motion_set(&launcher->body_height, target);
    else if (launcher->body_height.to != target)
    {
        double now = reach_motion_now_seconds();
        int32_t grows = target > reach_motion_value_at(&launcher->body_height, now);
        reach_motion_animate_spec_to_at(
            &launcher->body_height, target,
            grows ? reach_motion_preset_spec(REACH_MOTION_PRESET_PANEL_GROW_BOUNCE)
                  : reach_motion_preset_spec(REACH_MOTION_PRESET_SMOOTH),
            now);
    }
    reach_launcher_refresh_results_deadline(launcher);
}

uint32_t reach_launcher_search_generation(const reach_launcher *launcher)
{
    return launcher != nullptr ? launcher->search_generation : 0;
}

uint32_t reach_launcher_results_revision(const reach_launcher *launcher)
{
    return launcher != nullptr ? launcher->results_revision : 0;
}

void reach_launcher_set_pointer_context(reach_launcher *launcher,
                                        const reach_launcher_layout *layout)
{
    if (launcher == nullptr)
    {
        return;
    }
    launcher->pointer_layout_valid = layout != nullptr;
    if (layout != nullptr)
    {
        launcher->pointer_layout = *layout;
    }
}

int32_t reach_launcher_arrange(reach_launcher *launcher, const reach_launcher_arrange_context *ctx)
{
    if (launcher == nullptr || ctx == nullptr)
    {
        return 0;
    }
    reach_feature_transition_configure(&launcher->surface_transition, ctx->dpi_scale,
                                       REACH_FEATURE_TRANSITION_FROM_ABOVE);

    float scale = ctx->dpi_scale > 0.0f ? ctx->dpi_scale : 1.0f;
    float border = reach_border_thickness(scale);
    float available_results_height =
        ctx->monitor_bounds.height - REACH_LAUNCHER_SCREEN_MARGIN_DP * 2.0f * scale -
        (REACH_LAUNCHER_SEARCH_HEIGHT_DP * scale + border * 2.0f) -
        REACH_LAUNCHER_RESULTS_PADDING_DP * 2.0f * scale -
        (REACH_LAUNCHER_CATEGORY_HEIGHT_DP + REACH_LAUNCHER_RESULTS_PADDING_DP) * scale -
        REACH_LAUNCHER_FOOTER_HEIGHT_DP * scale;
    size_t visible_capacity =
        available_results_height > 0.0f
            ? (size_t)(available_results_height / (REACH_LAUNCHER_ROW_HEIGHT_DP * scale))
            : 1;
    if (visible_capacity < 1)
    {
        visible_capacity = 1;
    }
    if (visible_capacity > REACH_LAUNCHER_VISIBLE_RESULTS)
    {
        visible_capacity = REACH_LAUNCHER_VISIBLE_RESULTS;
    }
    launcher->state.model.visible_result_capacity = visible_capacity;

    reach_ui_layout_input input = {};
    input.monitor_bounds = ctx->monitor_bounds;
    input.work_area = ctx->monitor_bounds;
    input.dpi_scale = ctx->dpi_scale;
    input.border_thickness = reach_border_thickness(ctx->dpi_scale);

    reach_launcher_layout layout = {};
    if (reach_launcher_layout_compute(&launcher->state.model, &input, &layout) != REACH_OK)
    {
        return 0;
    }
    reach_launcher_text_cache_reset(&launcher->text_cache, scale, &ctx->text_measure);
    float label_widths[REACH_SEARCH_CATEGORY_COUNT] = {};
    for (size_t category = 0; category < REACH_SEARCH_CATEGORY_COUNT; ++category)
    {
        label_widths[category] = ceilf(reach_launcher_text_width(
            &launcher->text_cache, &ctx->text_measure, reach_launcher_category_label(category),
            REACH_TEXT_SIZE_SMALL * scale, REACH_TEXT_WEIGHT_NORMAL, 0.55f));
    }
    reach_launcher_layout_place_categories(&layout, label_widths, scale);

    int32_t changed = !launcher->pointer_layout_valid ||
                      !reach_rect_equal(launcher->pointer_layout.bounds, layout.bounds);
    int32_t animate = reach_launcher_results_animated(launcher) &&
                      reach_rect_equal(launcher->pointer_layout.search_box, layout.search_box);
    reach_launcher_set_pointer_context(launcher, &layout);
    launcher->dpi_scale = scale;
    launcher->row_pitch = REACH_LAUNCHER_ROW_HEIGHT_DP * scale;
    reach_scroll_view_config scroll = launcher->state.scroll.config;
    scroll.unit = scale;
    scroll.step = 1.0f;
    scroll.wheel_delta = REACH_LAUNCHER_ROW_HEIGHT_DP * (float)REACH_LAUNCHER_SCROLL_STEP;
    scroll.minimum_thumb = 22.0f * scale;
    scroll.max_travel =
        REACH_LAUNCHER_ROW_HEIGHT_DP *
            (float)(reach_launcher_row_window - reach_launcher_row_overscan * 2 - 2) -
        layout.search_result_items.height / scale;
    reach_scroll_view_configure(&launcher->state.scroll, &scroll);
    float viewport_dp = layout.search_result_items.height / scale;
    reach_scroll_view_set_extents(&launcher->state.scroll, launcher->state.model.content_height_dp,
                                  viewport_dp);
    reach_scroll_view_set_frame(&launcher->state.scroll, layout.search_results,
                                layout.search_result_scrollbar_track);
    reach_launcher_sync_body_height(launcher, layout.bounds.height, animate);
    reach_launcher_sync_rows(launcher);
    return changed;
}

reach_result reach_launcher_append_surface_render_commands(
    reach_launcher *launcher, const reach_theme *theme, float dpi_scale, int32_t retained_supported,
    const reach_text_measure_port *text_measure, reach_render_command_buffer *out_commands)
{
    if (launcher == nullptr || !launcher->pointer_layout_valid)
    {
        return REACH_INVALID_ARGUMENT;
    }
    reach_launcher_render_context render = {};
    render.theme = theme;
    render.layout = &launcher->pointer_layout;
    render.dpi_scale = dpi_scale;
    render.retained_supported = retained_supported;
    if (text_measure != nullptr)
        render.text_measure = *text_measure;
    return reach_launcher_append_render_commands(launcher, &render, out_commands);
}

void reach_launcher_attach_layouts(reach_launcher *launcher, reach_window_layout *layouts)
{
    if (launcher != nullptr)
    {
        launcher->layouts = layouts;
    }
}

void reach_launcher_attach_icons(reach_launcher *launcher, reach_icon_service *icons)
{
    if (launcher != nullptr)
    {
        launcher->icons = icons;
        launcher->icon_prefetch_valid = 0;
    }
}

void reach_launcher_set_terminal_icon_ref(reach_launcher *launcher, const uint16_t *icon_ref)
{
    if (launcher != nullptr)
    {
        launcher->icon_prefetch_valid = 0;
        reach_copy_utf16(launcher->terminal_icon_ref, REACH_SEARCH_RESULT_PATH_CAPACITY,
                         icon_ref != nullptr ? icon_ref : (const uint16_t *)u"");
    }
}

reach_icon_service *reach_launcher_icons(reach_launcher *launcher)
{
    return launcher != nullptr ? launcher->icons : nullptr;
}

static float reach_launcher_viewport_height_dp(const reach_launcher_state *state)
{
    if (state == nullptr)
        return 0.0f;
    size_t capacity = state->model.visible_result_capacity > 0
                          ? state->model.visible_result_capacity
                          : REACH_LAUNCHER_VISIBLE_RESULTS;
    float max_dp = REACH_LAUNCHER_GROUP_HEADER_HEIGHT_DP * 3.0f +
                   REACH_LAUNCHER_ROW_HEIGHT_DP * (float)capacity;
    float content_dp = state->model.content_height_dp;
    return content_dp < max_dp ? content_dp : max_dp;
}

static float reach_launcher_max_scroll_dp(const reach_launcher_state *state)
{
    if (state == nullptr)
        return 0.0f;
    float viewport_dp = reach_launcher_viewport_height_dp(state);
    return state->model.content_height_dp > viewport_dp
               ? state->model.content_height_dp - viewport_dp
               : 0.0f;
}

size_t reach_launcher_result_scroll_offset_state(const reach_launcher_state *state)
{
    float position = state != 0 ? reach_scroll_view_position(&state->scroll) : 0.0f;
    return position > 0.0f ? (size_t)(position + 0.5f) : 0;
}

static void reach_launcher_set_scroll_immediate_dp(reach_launcher_state *state, float offset_dp)
{
    if (state == 0)
    {
        return;
    }
    if (offset_dp < 0.0f)
        offset_dp = 0.0f;
    (void)reach_scroll_view_set_position(&state->scroll, offset_dp);
}

static void reach_launcher_clamp_result_scroll(reach_launcher_state *state)
{
    if (state == 0)
    {
        return;
    }

    float max_offset = reach_launcher_max_scroll_dp(state);
    if (reach_scroll_view_position(&state->scroll) > max_offset)
    {
        reach_launcher_set_scroll_immediate_dp(state, max_offset);
    }
}

static void reach_launcher_keep_selected_visible(reach_launcher_state *state)
{
    if (state == 0)
    {
        return;
    }

    reach_launcher_clamp_result_scroll(state);
    float viewport_dp = reach_launcher_viewport_height_dp(state);
    if (viewport_dp <= 0.0f || state->model.result_count == 0 ||
        state->model.selected_result_index >= state->model.result_count)
    {
        reach_launcher_set_scroll_immediate_dp(state, 0.0f);
        return;
    }

    float offset = reach_scroll_view_position(&state->scroll);
    float row_top = state->model.results[state->model.selected_result_index].y_dp;
    float row_bottom = row_top + REACH_LAUNCHER_ROW_HEIGHT_DP;
    float visible_top = state->model.selected_result_index == 0 ? 0.0f : row_top;
    for (const reach_launcher_group_info &group : state->model.groups)
    {
        if (group.present && group.row_count > 0 &&
            group.first_row == state->model.selected_result_index)
        {
            visible_top = group.header_y_dp;
        }
    }
    if (visible_top < offset)
    {
        reach_launcher_set_scroll_immediate_dp(state, visible_top);
    }
    else if (row_bottom > offset + viewport_dp)
    {
        reach_launcher_set_scroll_immediate_dp(state, row_bottom - viewport_dp);
    }

    reach_launcher_clamp_result_scroll(state);
}

void reach_launcher_state_init(reach_launcher_state *state)
{
    if (state == 0)
    {
        return;
    }

    state->model.open = 0;
    state->model.query[0] = 0;
    state->model.query_length = 0;
    state->model.result_count = 0;
    state->model.selected_result_index = 0;
    state->model.search_error = 0;
    state->model.category = REACH_SEARCH_CATEGORY_ALL;
    state->model.categories_visible = 1;
    state->model.category_empty = 0;
    reach_scroll_view_config scroll = {};
    scroll.unit = 1.0f;
    scroll.step = 1.0f;
    scroll.wheel_delta = REACH_LAUNCHER_ROW_HEIGHT_DP * (float)REACH_LAUNCHER_SCROLL_STEP;
    reach_scroll_view_init(&state->scroll, &scroll);
    reach_pressable_init(&state->pressable);
    reach_text_edit_init(&state->launcher_text_edit, REACH_MAX_SEARCH_CHARS);
    state->launcher_caret_visible = 1;
}

reach_result reach_launcher_open_state(reach_launcher_state *state)
{
    if (state == 0)
    {
        return REACH_INVALID_ARGUMENT;
    }
    state->model.open = 1;
    return REACH_OK;
}

reach_result reach_launcher_close_state(reach_launcher_state *state)
{
    if (state == 0)
    {
        return REACH_INVALID_ARGUMENT;
    }
    state->model.open = 0;
    return REACH_OK;
}

reach_result reach_launcher_set_query_state(reach_launcher_state *state, const uint16_t *query)
{
    if (state == 0 || query == 0)
    {
        return REACH_INVALID_ARGUMENT;
    }

    size_t length = reach_strlen_utf16(query);
    if (length > REACH_MAX_SEARCH_CHARS)
    {
        length = REACH_MAX_SEARCH_CHARS;
    }

    for (size_t index = 0; index < length; ++index)
    {
        state->model.query[index] = query[index];
    }
    state->model.query[length] = 0;
    state->model.query_length = length;
    return REACH_OK;
}

reach_result reach_launcher_clear_results_state(reach_launcher_state *state)
{
    if (state == 0)
    {
        return REACH_INVALID_ARGUMENT;
    }

    std::vector<reach_launcher_result>().swap(state->model.results);
    for (size_t g = 0; g < REACH_LAUNCHER_GROUP_COUNT; ++g)
    {
        state->model.groups[g] = reach_launcher_group_info{};
    }
    state->model.category_empty = 0;
    state->model.content_height_dp = 0.0f;
    state->model.result_count = 0;
    state->model.selected_result_index = 0;
    state->model.selection_moved = 0;
    state->model.selection_none = 0;
    state->model.search_error = 0;
    reach_scroll_view_set_extents(&state->scroll, 0.0f, 0.0f);
    reach_launcher_set_scroll_immediate_dp(state, 0.0f);
    return REACH_OK;
}

static int32_t reach_launcher_ends_with_ci(const uint16_t *text, const char *suffix)
{
    size_t len = reach_strlen_utf16(text);
    size_t slen = 0;
    while (suffix[slen] != 0)
        ++slen;
    if (len < slen)
        return 0;
    for (size_t i = 0; i < slen; ++i)
    {
        if (reach_ascii_lower(text[len - slen + i]) != reach_ascii_lower((uint16_t)suffix[i]))
            return 0;
    }
    return 1;
}

static int32_t reach_launcher_starts_with_ci(const uint16_t *text, const char *prefix)
{
    for (size_t i = 0; prefix[i] != 0; ++i)
    {
        if (text[i] == 0 || reach_ascii_lower(text[i]) != reach_ascii_lower((uint16_t)prefix[i]))
            return 0;
    }
    return 1;
}

static void reach_launcher_format_title(uint16_t *dst, size_t capacity, const uint16_t *name,
                                        const uint16_t *path)
{
    if (!reach_launcher_ends_with_ci(path, ".evtx") && !reach_launcher_ends_with_ci(name, ".evtx"))
    {
        reach_copy_utf16(dst, capacity, name);
        return;
    }
    size_t start = 0;
    if (reach_launcher_starts_with_ci(name, "Microsoft-Windows-"))
        start = 18;
    size_t end = reach_strlen_utf16(name);
    if (end >= start + 5 && reach_launcher_ends_with_ci(name, ".evtx"))
        end -= 5;
    size_t out = 0;
    for (size_t i = start; i < end && out + 1 < capacity; ++i)
    {
        if (name[i] == '%' && i + 1 < end && name[i + 1] == '4')
        {
            if (out + 3 < capacity)
            {
                dst[out++] = ' ';
                dst[out++] = '/';
                dst[out++] = ' ';
            }
            ++i;
            continue;
        }
        dst[out++] = name[i];
    }
    dst[out] = 0;
    if (out == 0)
        reach_copy_utf16(dst, capacity, name);
}

static void reach_launcher_append_utf16(uint16_t *dst, size_t capacity, size_t *pos,
                                        const uint16_t *src, size_t count)
{
    for (size_t i = 0; i < count && *pos + 1 < capacity; ++i)
        dst[(*pos)++] = src[i];
    if (capacity > 0)
        dst[*pos] = 0;
}

static void reach_launcher_append_cstr(uint16_t *dst, size_t capacity, size_t *pos,
                                       const char16_t *src)
{
    for (size_t i = 0; src[i] != 0 && *pos + 1 < capacity; ++i)
        dst[(*pos)++] = (uint16_t)src[i];
    if (capacity > 0)
        dst[*pos] = 0;
}

static void reach_launcher_format_subtitle(uint16_t *dst, size_t capacity,
                                           const reach_search_candidate *candidate)
{
    size_t pos = 0;
    dst[0] = 0;
    if (candidate->kind == REACH_SEARCH_RESULT_APP)
    {
        if (candidate->packaged)
        {
            reach_launcher_append_cstr(dst, capacity, &pos, u"Store app");
            if (candidate->publisher[0] != 0)
            {
                reach_launcher_append_cstr(dst, capacity, &pos, u" \u00B7 ");
                reach_launcher_append_utf16(dst, capacity, &pos, candidate->publisher,
                                            reach_strlen_utf16(candidate->publisher));
            }
            return;
        }
        if (candidate->system_app)
        {
            reach_launcher_append_cstr(dst, capacity, &pos, u"System app");
            return;
        }
        reach_launcher_append_cstr(dst, capacity, &pos, u"App");
        return;
    }

    if (candidate->type_name[0] != 0)
    {
        reach_launcher_append_utf16(dst, capacity, &pos, candidate->type_name,
                                    reach_strlen_utf16(candidate->type_name));
    }

    const uint16_t *path = candidate->path;
    size_t len = reach_strlen_utf16(path);
    while (len > 0 && (path[len - 1] == '\\' || path[len - 1] == '/'))
        --len;
    size_t last_sep = len;
    while (last_sep > 0 && path[last_sep - 1] != '\\' && path[last_sep - 1] != '/')
        --last_sep;
    size_t seg_starts[3] = {};
    size_t seg_lens[3] = {};
    size_t seg_count = 0;
    size_t cursor = last_sep;
    while (cursor > 0 && seg_count < 3)
    {
        while (cursor > 0 && (path[cursor - 1] == '\\' || path[cursor - 1] == '/'))
            --cursor;
        if (cursor == 0)
            break;
        size_t seg_end = cursor;
        while (cursor > 0 && path[cursor - 1] != '\\' && path[cursor - 1] != '/')
            --cursor;
        seg_starts[seg_count] = cursor;
        seg_lens[seg_count] = seg_end - cursor;
        ++seg_count;
    }
    if (seg_count > 0)
    {
        if (pos > 0)
            reach_launcher_append_cstr(dst, capacity, &pos, u" \u00B7 ");
        for (size_t i = seg_count; i > 0; --i)
        {
            if (i < seg_count)
                reach_launcher_append_cstr(dst, capacity, &pos, u" \u203A ");
            reach_launcher_append_utf16(dst, capacity, &pos, path + seg_starts[i - 1],
                                        seg_lens[i - 1]);
        }
    }
    if (pos == 0)
        reach_copy_utf16(dst, capacity, candidate->path);
}

static void reach_launcher_fill_candidate_row(reach_launcher_result *result,
                                              const reach_search_candidate *candidate,
                                              reach_launcher_group_kind group, float y_dp)
{
    *result = {};
    reach_launcher_format_title(result->title, REACH_SEARCH_RESULT_NAME_CAPACITY, candidate->name,
                                candidate->path);
    reach_launcher_format_subtitle(result->subtitle, REACH_SEARCH_RESULT_PATH_CAPACITY, candidate);
    reach_copy_utf16(result->full_path, REACH_SEARCH_RESULT_PATH_CAPACITY, candidate->path);
    reach_copy_utf16(result->icon_path, REACH_SEARCH_RESULT_PATH_CAPACITY,
                     candidate->icon_ref[0] != 0 ? candidate->icon_ref : candidate->path);
    result->visual_kind = candidate->kind;
    result->action = REACH_LAUNCHER_RESULT_OPEN_SEARCH;
    result->payload.search = *candidate;
    result->group = (uint8_t)group;
    result->y_dp = y_dp;
}

static reach_launcher_group_kind
reach_launcher_candidate_group(const reach_search_candidate *candidate)
{
    return reach_search_candidate_category(candidate) == REACH_SEARCH_CATEGORY_APPS
               ? REACH_LAUNCHER_GROUP_APPS
               : REACH_LAUNCHER_GROUP_FILES;
}

static void reach_launcher_populate_results(reach_launcher_state *state,
                                            const reach_search_candidate *results, size_t count)
{
    reach_launcher_model *model = &state->model;
    (void)reach_launcher_clear_results_state(state);
    model->categories_visible = 1;
    size_t out = 0;
    float y_dp = 0.0f;
    if (model->category != REACH_SEARCH_CATEGORY_ALL)
    {
        for (size_t index = 0; index < count && out < REACH_SEARCH_MAX_RESULTS; ++index)
        {
            if (!reach_search_category_includes(model->category, &results[index]))
            {
                continue;
            }
            model->results.emplace_back();
            reach_launcher_fill_candidate_row(&model->results[out++], &results[index],
                                              reach_launcher_candidate_group(&results[index]),
                                              y_dp);
            y_dp += REACH_LAUNCHER_ROW_HEIGHT_DP;
        }
        model->category_empty = out == 0;
    }
    else if (count > 0)
    {
        size_t members[REACH_LAUNCHER_GROUP_COUNT][REACH_LAUNCHER_GROUP_ROW_LIMIT] = {};
        size_t member_count[REACH_LAUNCHER_GROUP_COUNT] = {};
        size_t match_count[REACH_LAUNCHER_GROUP_COUNT] = {};
        for (size_t index = 0; index < count; ++index)
        {
            reach_launcher_group_kind group = reach_launcher_candidate_group(&results[index]);
            ++match_count[group];
            if (index > 0 && member_count[group] < REACH_LAUNCHER_GROUP_ROW_LIMIT)
            {
                members[group][member_count[group]++] = index;
            }
        }
        member_count[REACH_LAUNCHER_GROUP_BEST_MATCH] = 1;
        for (size_t g = 0; g < REACH_LAUNCHER_GROUP_COUNT; ++g)
        {
            if (member_count[g] == 0)
            {
                continue;
            }
            reach_launcher_group_info *group = &model->groups[g];
            group->present = 1;
            group->first_row = out;
            group->row_count = member_count[g];
            group->match_count = g == REACH_LAUNCHER_GROUP_BEST_MATCH ? 0 : match_count[g];
            group->header_y_dp = y_dp;
            y_dp += REACH_LAUNCHER_GROUP_HEADER_HEIGHT_DP;
            for (size_t i = 0; i < member_count[g]; ++i)
            {
                size_t index = g == REACH_LAUNCHER_GROUP_BEST_MATCH ? 0 : members[g][i];
                model->results.emplace_back();
                reach_launcher_fill_candidate_row(&model->results[out++], &results[index],
                                                  (reach_launcher_group_kind)g, y_dp);
                y_dp += REACH_LAUNCHER_ROW_HEIGHT_DP;
            }
        }
    }

    model->result_count = out;
    model->content_height_dp = y_dp;
    reach_scroll_view_set_extents(&state->scroll, model->content_height_dp,
                                  reach_launcher_viewport_height_dp(state));
}

reach_result reach_launcher_set_results_state(reach_launcher_state *state,
                                              const reach_search_candidate *results, size_t count)
{
    if (state == 0 || (results == 0 && count != 0))
    {
        return REACH_INVALID_ARGUMENT;
    }

    if (count > REACH_SEARCH_MERGE_CAPACITY)
    {
        count = REACH_SEARCH_MERGE_CAPACITY;
    }

    reach_launcher_populate_results(state, results, count);
    state->model.selected_result_index = 0;
    reach_launcher_set_scroll_immediate_dp(state, 0.0f);
    return REACH_OK;
}

static void reach_launcher_fill_layout_row(reach_launcher_result *result,
                                           const reach_saved_layout *layout, float y_dp)
{
    static const char16_t *const names[REACH_SNAP_PRESET_COUNT] = {
        u"Halves",  u"Wide first",  u"Wide second", u"Thirds",       u"Wide middle",
        u"Stacked", u"One and two", u"Two and one", u"One over two", u"Quarters"};
    *result = {};
    size_t pos = 0;
    for (size_t spot = 0; spot < REACH_SNAP_LAYOUT_MAX_SPOTS; ++spot)
    {
        const reach_saved_layout_spot *item = &layout->spots[spot];
        if (item->name[0] != 0)
        {
            if (pos > 0)
                reach_launcher_append_cstr(result->title, REACH_SEARCH_RESULT_NAME_CAPACITY, &pos,
                                           u" + ");
            reach_launcher_append_utf16(result->title, REACH_SEARCH_RESULT_NAME_CAPACITY, &pos,
                                        item->name, reach_strlen_utf16(item->name));
        }
        (void)reach_copy_utf16(result->payload.layout.icons[spot],
                               REACH_SEARCH_RESULT_PATH_CAPACITY, item->icon_ref);
    }
    const reach_snap_preset preset = reach_snap_layout_nearest_preset(&layout->layout, 0);
    if (preset < REACH_SNAP_PRESET_COUNT)
        reach_copy_utf16(result->subtitle, REACH_SEARCH_RESULT_PATH_CAPACITY,
                         reinterpret_cast<const uint16_t *>(names[preset]));
    result->visual_kind = REACH_SEARCH_RESULT_APP;
    result->action = REACH_LAUNCHER_RESULT_OPEN_LAYOUT;
    result->payload.layout.id = layout->id;
    result->payload.layout.shape = layout->layout;
    result->group = (uint8_t)REACH_LAUNCHER_GROUP_APPS;
    result->y_dp = y_dp;
}

static int32_t reach_launcher_layout_matches(const reach_saved_layout *layout,
                                             const uint16_t *query)
{
    for (const reach_saved_layout_spot &spot : layout->spots)
    {
        if (spot.name[0] != 0 &&
            reach_search_match_name(spot.name, query) != REACH_SEARCH_MATCH_NONE)
        {
            return 1;
        }
    }
    return 0;
}

static void reach_launcher_populate_layouts(reach_launcher_state *state,
                                            const reach_window_layout *layouts)
{
    reach_launcher_model *model = &state->model;
    (void)reach_launcher_clear_results_state(state);
    model->categories_visible = 1;
    size_t out = 0;
    float y_dp = 0.0f;
    for (int32_t matching = 1; matching >= 0; --matching)
    {
        for (size_t index = reach_window_layout_saved_count(layouts);
             index > 0 && out < REACH_SEARCH_MAX_RESULTS; --index)
        {
            const reach_saved_layout *layout = reach_window_layout_saved_at(layouts, index - 1);
            if (reach_launcher_layout_matches(layout, model->query) == matching)
            {
                model->results.emplace_back();
                reach_launcher_fill_layout_row(&model->results[out++], layout, y_dp);
                y_dp += REACH_LAUNCHER_ROW_HEIGHT_DP;
            }
        }
    }
    model->category_empty = out == 0;
    model->selection_none = out == 0;
    model->result_count = out;
    model->content_height_dp = y_dp;
    reach_scroll_view_set_extents(&state->scroll, model->content_height_dp,
                                  reach_launcher_viewport_height_dp(state));
}

reach_result reach_launcher_set_terminal_command_result_state(reach_launcher_state *state,
                                                              const uint16_t *command,
                                                              const uint16_t *icon_ref)
{
    if (state == nullptr || command == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }

    (void)reach_launcher_clear_results_state(state);
    state->model.categories_visible = 0;
    state->model.groups[REACH_LAUNCHER_GROUP_BEST_MATCH].present = 1;
    state->model.groups[REACH_LAUNCHER_GROUP_BEST_MATCH].first_row = 0;
    state->model.groups[REACH_LAUNCHER_GROUP_BEST_MATCH].row_count = 1;
    state->model.groups[REACH_LAUNCHER_GROUP_BEST_MATCH].header_y_dp = 0.0f;
    state->model.results.resize(1);
    reach_launcher_result *result = &state->model.results[0];
    reach_copy_utf16(result->title, REACH_SEARCH_RESULT_NAME_CAPACITY,
                     (const uint16_t *)u"Run in Windows Terminal");
    reach_copy_utf16(result->subtitle, REACH_SEARCH_RESULT_PATH_CAPACITY, command);
    reach_copy_utf16(result->icon_path, REACH_SEARCH_RESULT_PATH_CAPACITY,
                     icon_ref != nullptr ? icon_ref : (const uint16_t *)u"");
    result->visual_kind = REACH_SEARCH_RESULT_APP;
    result->action = REACH_LAUNCHER_RESULT_RUN_TERMINAL_COMMAND;
    result->group = (uint8_t)REACH_LAUNCHER_GROUP_BEST_MATCH;
    result->y_dp = REACH_LAUNCHER_GROUP_HEADER_HEIGHT_DP;
    reach_copy_utf16(result->payload.terminal_command, REACH_MAX_SEARCH_CHARS + 1, command);
    state->model.result_count = 1;
    state->model.content_height_dp =
        REACH_LAUNCHER_GROUP_HEADER_HEIGHT_DP + REACH_LAUNCHER_ROW_HEIGHT_DP;
    state->model.selected_result_index = 0;
    reach_scroll_view_set_extents(&state->scroll, state->model.content_height_dp,
                                  state->model.content_height_dp);
    reach_launcher_set_scroll_immediate_dp(state, 0.0f);
    return REACH_OK;
}

reach_result reach_launcher_select_next_result_state(reach_launcher_state *state)
{
    if (state == 0)
    {
        return REACH_INVALID_ARGUMENT;
    }
    if (state->model.result_count == 0)
    {
        state->model.selected_result_index = 0;
        return REACH_OK;
    }
    if (state->model.selected_result_index + 1 < state->model.result_count)
    {
        state->model.selected_result_index += 1;
        state->model.selection_moved = 1;
    }
    reach_launcher_keep_selected_visible(state);
    return REACH_OK;
}

reach_result reach_launcher_select_previous_result_state(reach_launcher_state *state)
{
    if (state == 0)
    {
        return REACH_INVALID_ARGUMENT;
    }
    if (state->model.result_count == 0 || state->model.selected_result_index == 0)
    {
        state->model.selected_result_index = 0;
        return REACH_OK;
    }
    state->model.selected_result_index -= 1;
    state->model.selection_moved = 1;
    reach_launcher_keep_selected_visible(state);
    return REACH_OK;
}

reach_result reach_launcher_set_selected_result_state(reach_launcher_state *state, size_t index)
{
    if (state == 0)
    {
        return REACH_INVALID_ARGUMENT;
    }
    if (state->model.result_count == 0)
    {
        state->model.selected_result_index = 0;
        reach_launcher_set_scroll_immediate_dp(state, 0.0f);
        return REACH_OK;
    }
    if (index >= state->model.result_count)
    {
        index = state->model.result_count - 1;
    }
    if (state->model.selected_result_index != index || state->model.selection_none)
    {
        state->model.selection_moved = 1;
    }
    state->model.selected_result_index = index;
    state->model.selection_none = 0;
    reach_launcher_keep_selected_visible(state);
    return REACH_OK;
}

reach_result reach_launcher_create(reach_launcher **out_launcher)
{
    if (out_launcher == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }
    reach_launcher *launcher = new (std::nothrow) reach_launcher();
    if (launcher == nullptr)
    {
        return REACH_ERROR;
    }
    reach_feature_transition_init(&launcher->surface_transition,
                                  REACH_FEATURE_TRANSITION_FROM_ABOVE);
    reach_motion_set(&launcher->body_height, 0);
    reach_motion_set(&launcher->results_opacity, 0);
    reach_motion_set(&launcher->presentation_scale, reach_launcher_presentation_outer_scale);
    reach_launcher_state_init(&launcher->state);
    *out_launcher = launcher;
    return REACH_OK;
}

void reach_launcher_destroy(reach_launcher *launcher)
{
    delete launcher;
}

const reach_launcher_state *reach_launcher_state_ptr(reach_launcher *launcher)
{
    return launcher != nullptr ? &launcher->state : nullptr;
}

reach_launcher_state *reach_launcher_state_mut(reach_launcher *launcher)
{
    return launcher != nullptr ? &launcher->state : nullptr;
}

int32_t reach_launcher_is_open(reach_launcher *launcher)
{
    return launcher != nullptr && reach_launcher_state_ptr(launcher)->model.open;
}

static size_t reach_launcher_query_length(reach_launcher *launcher)
{
    return launcher != nullptr ? reach_launcher_state_ptr(launcher)->model.query_length : 0;
}

static int32_t reach_launcher_terminal_command_mode(const reach_launcher *launcher)
{
    return launcher != nullptr && launcher->state.model.query[0] == '!';
}

static int32_t reach_launcher_has_terminal_command_result(const reach_launcher *launcher)
{
    return launcher != nullptr && launcher->state.model.result_count == 1 &&
           launcher->state.model.results[0].action == REACH_LAUNCHER_RESULT_RUN_TERMINAL_COMMAND;
}

static void reach_launcher_reset_search(reach_launcher *launcher)
{
    launcher->results_open = 0;
    launcher->open_deadline = 0.0;
    launcher->files_deadline = 0.0;
    launcher->suggestion_valid = 0;
    launcher->completion_dismissed = 0;
}

static int32_t reach_launcher_rows_current(const reach_launcher *launcher)
{
    return launcher->state.model.result_count > 0 &&
           launcher->rows_generation == launcher->search_generation;
}

static int32_t reach_launcher_completes(const reach_search_candidate *candidate,
                                        const uint16_t *query)
{
    return reach_search_match_name(candidate->name, query) >= REACH_SEARCH_MATCH_PREFIX;
}

const reach_search_candidate *reach_launcher_suggestion(const reach_launcher *launcher)
{
    return launcher != nullptr && launcher->suggestion_valid ? &launcher->suggestion : nullptr;
}

int32_t reach_launcher_completion_visible(const reach_launcher *launcher)
{
    return launcher != nullptr && launcher->suggestion_valid &&
           launcher->state.launcher_text_edit.caret ==
               (int32_t)launcher->state.launcher_text_edit.length;
}

int32_t reach_launcher_completion_replaces_query(const reach_launcher *launcher)
{
    return reach_launcher_completion_visible(launcher) && launcher->state.model.selection_moved &&
           !reach_launcher_completes(&launcher->suggestion, launcher->state.model.query);
}

int32_t reach_launcher_suggestion_elevates(const reach_launcher *launcher)
{
    return launcher != nullptr && launcher->shift_down && launcher->suggestion_valid &&
           launcher->suggestion.can_elevate;
}

static int32_t reach_launcher_set_shift_down(reach_launcher *launcher, uint32_t modifiers)
{
    int32_t shift_down = (modifiers & REACH_UI_EVENT_MODIFIER_SHIFT) != 0;
    int32_t changed = launcher->shift_down != shift_down;
    launcher->shift_down = shift_down;
    return changed;
}

void reach_launcher_update_suggestion(reach_launcher *launcher)
{
    if (launcher == nullptr)
    {
        return;
    }
    const reach_launcher_model *model = &launcher->state.model;
    if (model->query[0] == 0 || reach_launcher_terminal_command_mode(launcher) ||
        launcher->completion_dismissed || model->category == REACH_SEARCH_CATEGORY_LAYOUTS)
    {
        launcher->suggestion_valid = 0;
        return;
    }
    if (reach_launcher_rows_current(launcher))
    {
        launcher->suggestion_valid = !model->selection_none &&
                                     model->selected_result_index < model->result_count &&
                                     model->results[model->selected_result_index].action ==
                                         REACH_LAUNCHER_RESULT_OPEN_SEARCH;
        if (launcher->suggestion_valid)
        {
            launcher->suggestion = model->results[model->selected_result_index].payload.search;
        }
        return;
    }
    if (launcher->names.ready)
    {
        launcher->suggestion_valid =
            launcher->names.count > 0 &&
            reach_search_candidate_suggestable(&launcher->names.results[0]);
        if (launcher->suggestion_valid)
        {
            launcher->suggestion = launcher->names.results[0];
        }
        return;
    }
    launcher->suggestion_valid =
        launcher->suggestion_valid && reach_launcher_completes(&launcher->suggestion, model->query);
}

static void reach_launcher_show_layouts(reach_launcher *launcher)
{
    const int32_t was_attached = reach_launcher_results_attached(&launcher->state);
    reach_launcher_populate_layouts(&launcher->state, launcher->layouts);
    launcher->rows_generation = launcher->search_generation;
    launcher->rows_have_files = launcher->files.ready;
    reach_launcher_update_suggestion(launcher);
    reach_launcher_sync_results_opacity(launcher, was_attached);
}

static int32_t reach_launcher_remove_layout(reach_launcher *launcher)
{
    const reach_launcher_model *model = &launcher->state.model;
    const size_t selected = model->selected_result_index;
    if (model->category != REACH_SEARCH_CATEGORY_LAYOUTS || model->selection_none ||
        selected >= model->result_count || !reach_launcher_rows_current(launcher) ||
        model->results[selected].action != REACH_LAUNCHER_RESULT_OPEN_LAYOUT ||
        reach_window_layout_remove_saved(launcher->layouts,
                                         model->results[selected].payload.layout.id) != REACH_OK)
    {
        return 0;
    }
    reach_launcher_show_layouts(launcher);
    (void)reach_launcher_set_selected_result_state(&launcher->state, selected);
    return 1;
}

static int32_t reach_launcher_apply_found(reach_launcher *launcher, int32_t wait_for_files)
{
    if (!launcher->results_open || !launcher->names.ready ||
        (!launcher->files.ready && wait_for_files))
    {
        return 0;
    }
    int32_t same_query = reach_launcher_rows_current(launcher);
    if (same_query && launcher->rows_have_files == launcher->files.ready)
    {
        return 0;
    }
    if (launcher->state.model.category == REACH_SEARCH_CATEGORY_LAYOUTS)
    {
        reach_launcher_show_layouts(launcher);
        return 1;
    }

    reach_launcher_model *model = &launcher->state.model;
    int32_t moved =
        same_query && model->selection_moved && !model->selection_none &&
        model->selected_result_index < model->result_count &&
        model->results[model->selected_result_index].action == REACH_LAUNCHER_RESULT_OPEN_SEARCH;
    reach_search_candidate selected = {};
    if (moved)
    {
        selected = model->results[model->selected_result_index].payload.search;
    }
    std::vector<reach_search_candidate> merged(REACH_SEARCH_MERGE_CAPACITY);
    size_t count = reach_search_merge_candidates(
        model->query, launcher->names.results.data(), launcher->names.count,
        launcher->files.results.data(), launcher->files.ready ? launcher->files.count : 0,
        merged.data());
    (void)reach_launcher_set_results(launcher, merged.data(), count);
    int32_t names_full = launcher->names.count >= REACH_SEARCH_MAX_RESULTS;
    int32_t files_full = launcher->files.ready && launcher->files.count >= REACH_SEARCH_MAX_RESULTS;
    model->groups[REACH_LAUNCHER_GROUP_APPS].match_count_open = names_full;
    model->groups[REACH_LAUNCHER_GROUP_FILES].match_count_open = names_full || files_full;
    launcher->rows_have_files = launcher->files.ready;
    reach_launcher_set_search_error(launcher, launcher->files.ready && launcher->files_error &&
                                                  launcher->names.count == 0);
    for (size_t index = 0; moved && index < model->result_count; ++index)
    {
        if (model->results[index].action != REACH_LAUNCHER_RESULT_OPEN_SEARCH)
            continue;
        if (reach_utf16_equal(model->results[index].payload.search.path, selected.path) &&
            reach_utf16_equal(model->results[index].payload.search.arguments, selected.arguments))
        {
            (void)reach_launcher_set_selected_result_state(&launcher->state, index);
            model->selection_moved = 1;
            break;
        }
    }
    if (launcher->completion_dismissed)
    {
        model->selection_none = 1;
    }
    reach_launcher_update_suggestion(launcher);
    return 1;
}

static void reach_launcher_open_results(reach_launcher *launcher)
{
    launcher->results_open = 1;
    launcher->open_deadline = 0.0;
    (void)reach_launcher_apply_found(launcher, launcher->files_deadline > 0.0);
}

static reach_result reach_launcher_submit_search(reach_launcher *launcher)
{
    if (launcher == nullptr || launcher->search == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }
    if (launcher->state.model.category == REACH_SEARCH_CATEGORY_LAYOUTS)
    {
        reach_launcher_cancel_search(launcher);
        launcher->names.count = 0;
        launcher->names.ready = 1;
        launcher->files.count = 0;
        launcher->files.ready = 1;
        launcher->files_error = 0;
        return REACH_OK;
    }
    uint32_t generation = ++launcher->search_generation;
    launcher->names.ready = 0;
    launcher->files.ready = 0;
    return reach_search_service_submit(launcher->search, launcher->state.model.query,
                                       launcher->state.model.category, generation);
}

static void reach_launcher_restore_query(reach_launcher *launcher)
{
    reach_launcher_reset_text_edit(launcher);
    reach_text_edit_set_text(&launcher->state.launcher_text_edit, launcher->state.model.query);
    launcher->query_restored = launcher->state.model.query[0] != 0;
    if (launcher->state.model.query[0] == 0 || reach_launcher_terminal_command_mode(launcher))
    {
        return;
    }
    launcher->results_open = 1;
    launcher->open_deadline = 0.0;
    launcher->completion_dismissed = 0;
    int32_t rows_kept = reach_launcher_rows_current(launcher);
    if (!rows_kept)
    {
        (void)reach_launcher_clear_results(launcher);
    }
    if (reach_launcher_submit_search(launcher) == REACH_OK)
    {
        if (rows_kept)
        {
            launcher->rows_generation = launcher->search_generation;
            launcher->rows_have_files = -1;
        }
        launcher->files_deadline =
            reach_motion_now_seconds() +
            (rows_kept ? reach_launcher_refresh_wait_seconds : reach_launcher_files_grace_seconds);
    }
    reach_launcher_update_suggestion(launcher);
}

int32_t reach_launcher_set_open(reach_launcher *launcher, int32_t open)
{
    if (launcher == nullptr || launcher->state.model.open == (open ? 1 : 0))
    {
        return 0;
    }
    if (open)
    {
        launcher->shift_down = 0;
        launcher->alt_down = 0;
        if (launcher->state.model.category != REACH_SEARCH_CATEGORY_ALL)
            (void)reach_launcher_clear_results(launcher);
        launcher->state.model.category = REACH_SEARCH_CATEGORY_ALL;
        (void)reach_launcher_open_state(&launcher->state);
        (void)reach_launcher_start(launcher);
        reach_launcher_restore_query(launcher);
    }
    else
    {
        launcher->alt_down = 0;
        (void)reach_scroll_view_pointer_up(&launcher->state.scroll);
        reach_pressable_feedback_style feedback = reach_launcher_pressable_feedback(launcher);
        reach_pressable_reset(&launcher->state.pressable, &feedback);
        (void)reach_launcher_close_state(&launcher->state);
        reach_blink_stop(&launcher->caret);
    }
    if (open && !reach_feature_transition_visible(&launcher->surface_transition))
        reach_motion_set(&launcher->presentation_scale, reach_launcher_presentation_outer_scale);
    (void)reach_feature_transition_set_open(&launcher->surface_transition, open);
    reach_motion_animate_spec_to_at(
        &launcher->presentation_scale, open ? 1.0f : reach_launcher_presentation_outer_scale,
        open ? reach_motion_preset_spec(REACH_MOTION_PRESET_PANEL_OPEN_BOUNCE)
             : launcher->surface_transition.fade_out,
        reach_motion_now_seconds());
    return 1;
}

void reach_launcher_surface_hidden(reach_launcher *launcher)
{
    if (launcher == nullptr)
    {
        return;
    }
    int32_t rows_kept = reach_launcher_rows_current(launcher);
    reach_launcher_cancel_search(launcher);
    reach_launcher_reset_search(launcher);
    if (rows_kept)
        launcher->rows_generation = launcher->search_generation;
    else
        (void)reach_launcher_clear_results(launcher);
    (void)reach_launcher_set_selected_result_state(&launcher->state, 0);
    launcher->state.model.selection_moved = 0;
    reach_launcher_set_scroll_immediate_dp(&launcher->state, 0.0f);
    reach_motion_set(&launcher->results_opacity,
                     reach_launcher_results_attached(&launcher->state) ? 1.0f : 0.0f);
    reach_motion_set(&launcher->body_height, launcher->body_height.to);
    for (reach_keyed_row &row : launcher->rows)
        row = {};
    std::vector<reach_launcher_result>().swap(launcher->row_results);
    (void)reach_scroll_view_sync(&launcher->state.scroll, REACH_SCROLL_VIEW_SET,
                                 reach_motion_now_seconds());
    launcher->synced_first = 0;
    launcher->selection_valid = 0;
    launcher->hover_valid = 0;
    reach_motion_set(&launcher->hover_opacity, 0);
    launcher->synced_pitch = 0.0f;
    launcher->results_deadline = 0;
    launcher->icon_prefetch_valid = 0;
    launcher->text_cache.entry_count = 0;
    (void)reach_scroll_view_pointer_up(&launcher->state.scroll);
    reach_pressable_feedback_style feedback = reach_launcher_pressable_feedback(launcher);
    reach_pressable_reset(&launcher->state.pressable, &feedback);
}

reach_result reach_launcher_set_query(reach_launcher *launcher, const uint16_t *query)
{
    return reach_launcher_set_query_state(reach_launcher_state_mut(launcher), query);
}

reach_result reach_launcher_set_results(reach_launcher *launcher,
                                        const reach_search_candidate *results, size_t count)
{
    if (launcher == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }
    int32_t was_attached = reach_launcher_results_attached(&launcher->state);
    reach_result result = reach_launcher_set_results_state(&launcher->state, results, count);
    if (result == REACH_OK)
    {
        launcher->rows_generation = launcher->search_generation;
        reach_launcher_update_suggestion(launcher);
        reach_launcher_sync_results_opacity(launcher, was_attached);
    }
    return result;
}

reach_result reach_launcher_clear_results(reach_launcher *launcher)
{
    if (launcher == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }
    int32_t was_attached = reach_launcher_results_attached(&launcher->state);
    reach_result result = reach_launcher_clear_results_state(&launcher->state);
    if (result == REACH_OK)
    {
        reach_launcher_sync_results_opacity(launcher, was_attached);
    }
    return result;
}

void reach_launcher_set_search_error(reach_launcher *launcher, int32_t error)
{
    if (launcher != nullptr)
    {
        int32_t was_attached = reach_launcher_results_attached(&launcher->state);
        launcher->state.model.search_error = error ? 1 : 0;
        reach_launcher_sync_results_opacity(launcher, was_attached);
    }
}

void reach_launcher_attach_search(reach_launcher *launcher, reach_search_service *search)
{
    if (launcher != nullptr)
    {
        launcher->search = search;
    }
}

reach_result reach_launcher_start(reach_launcher *launcher)
{
    return launcher != nullptr && launcher->search != nullptr
               ? reach_search_service_refresh_names(launcher->search)
               : REACH_OK;
}

void reach_launcher_cancel_search(reach_launcher *launcher)
{
    if (launcher == nullptr)
    {
        return;
    }
    ++launcher->search_generation;
    launcher->names.ready = 0;
    launcher->names.count = 0;
    std::vector<reach_search_candidate>().swap(launcher->names.results);
    launcher->files.ready = 0;
    launcher->files.count = 0;
    std::vector<reach_search_candidate>().swap(launcher->files.results);
    if (launcher->search != nullptr)
    {
        reach_search_service_cancel(launcher->search);
    }
}

static int32_t reach_launcher_take_found(reach_launcher *launcher)
{
    uint32_t generation = 0;
    int32_t taken = 0;
    if (launcher->search == nullptr || (launcher->names.ready && launcher->files.ready))
    {
        return 0;
    }
    std::vector<reach_search_candidate> scratch(REACH_SEARCH_MAX_RESULTS);
    size_t count = 0;
    if (reach_search_service_take_names(launcher->search, &generation, scratch.data(), &count) &&
        generation == launcher->search_generation)
    {
        launcher->names.results.assign(scratch.begin(), scratch.begin() + count);
        launcher->names.count = count;
        launcher->names.ready = 1;
        taken = 1;
    }
    count = 0;
    if (reach_search_service_take_files(launcher->search, &generation, scratch.data(), &count,
                                        &launcher->files_error) &&
        generation == launcher->search_generation)
    {
        launcher->files.results.assign(scratch.begin(), scratch.begin() + count);
        launcher->files.count = count;
        launcher->files.ready = 1;
        taken = 1;
    }
    return taken && launcher->state.model.open;
}

const reach_ui_event_type *reach_launcher_activation_events(size_t *out_count)
{
    static const reach_ui_event_type events[] = {REACH_UI_EVENT_WINDOWS_KEY};
    if (out_count != nullptr)
    {
        *out_count = sizeof(events) / sizeof(events[0]);
    }
    return events;
}

const reach_ui_event_type *reach_launcher_window_events(size_t *out_count)
{
    static const reach_ui_event_type events[] = {
        REACH_UI_EVENT_ENTER,     REACH_UI_EVENT_ARROW_UP,  REACH_UI_EVENT_ARROW_DOWN,
        REACH_UI_EVENT_TEXT_CHAR, REACH_UI_EVENT_TEXT_EDIT, REACH_UI_EVENT_MODIFIERS_CHANGED,
        REACH_UI_EVENT_TAB};
    if (out_count != nullptr)
    {
        *out_count = sizeof(events) / sizeof(events[0]);
    }
    return events;
}

#define REACH_LAUNCHER_CARET_BLINK_SECONDS 0.53

static void reach_launcher_reset_caret(reach_launcher *launcher)
{
    if (launcher == nullptr)
    {
        return;
    }
    if (launcher->state.model.open)
        reach_blink_reset_at(&launcher->caret, REACH_LAUNCHER_CARET_BLINK_SECONDS,
                             REACH_LAUNCHER_CARET_BLINK_SECONDS, reach_motion_now_seconds());
    else
        reach_blink_stop(&launcher->caret);
    launcher->state.launcher_caret_visible = 1;
}

static int32_t reach_launcher_update_caret(reach_launcher *launcher)
{
    if (launcher == nullptr)
        return 0;
    if (!launcher->state.model.open)
    {
        reach_blink_stop(&launcher->caret);
        launcher->state.launcher_caret_visible = 1;
        return 0;
    }
    if (launcher->caret.deadline_seconds <= 0.0)
        reach_launcher_reset_caret(launcher);
    if (launcher->caret_retained)
        return 0;
    int32_t changed = reach_blink_update_at(&launcher->caret, reach_motion_now_seconds());
    launcher->state.launcher_caret_visible = launcher->caret.visible;
    return changed;
}

void reach_launcher_reset_text_edit(reach_launcher *launcher)
{
    if (launcher == nullptr)
    {
        return;
    }
    reach_text_edit_init(&launcher->state.launcher_text_edit, REACH_MAX_SEARCH_CHARS);
    reach_launcher_reset_caret(launcher);
}

void reach_launcher_handle_text_event(reach_launcher *launcher, const reach_ui_event *event,
                                      reach_launcher_text_event_result *out_result)
{
    if (out_result != nullptr)
    {
        *out_result = {};
    }
    if (launcher == nullptr || event == nullptr || out_result == nullptr ||
        !reach_launcher_is_open(launcher))
    {
        return;
    }

    reach_text_edit *edit = &launcher->state.launcher_text_edit;
    reach_text_edit_event te = REACH_TEXT_EDIT_EVENT_NONE;
    int32_t replaces_query = reach_launcher_completion_replaces_query(launcher);
    if (event->type == REACH_UI_EVENT_TEXT_CHAR && (launcher->query_restored || replaces_query))
    {
        reach_text_edit_select_all(edit);
    }
    launcher->query_restored = 0;
    if (event->type == REACH_UI_EVENT_TAB)
    {
        if (!reach_launcher_completion_visible(launcher) || launcher->suggestion.name[0] == 0)
        {
            return;
        }
        reach_text_edit_set_text(edit, launcher->suggestion.name);
        te = REACH_TEXT_EDIT_EVENT_TEXT_CHANGED;
    }
    else if (event->type == REACH_UI_EVENT_TEXT_EDIT && event->id == REACH_UI_EDIT_KEY_BACKSPACE &&
             ((event->modifiers & REACH_UI_EVENT_MODIFIER_CTRL) != 0 || replaces_query))
    {
        if (reach_launcher_completion_visible(launcher))
        {
            launcher->completion_dismissed = 1;
            launcher->state.model.selection_none = launcher->state.model.result_count > 0;
            reach_launcher_update_suggestion(launcher);
        }
        else if (edit->length > 0)
        {
            reach_text_edit_clear(edit);
            te = REACH_TEXT_EDIT_EVENT_TEXT_CHANGED;
        }
    }
    else if (!reach_text_edit_apply_ui_event(edit, event, &te))
    {
        return;
    }

    reach_launcher_reset_caret(launcher);
    out_result->redraw = 1;

    if (te == REACH_TEXT_EDIT_EVENT_TEXT_CHANGED)
    {
        (void)reach_launcher_set_query_state(&launcher->state, edit->text);
        launcher->completion_dismissed = 0;
        if (reach_launcher_query_length(launcher) == 0)
        {
            reach_launcher_cancel_search(launcher);
            reach_launcher_reset_search(launcher);
            (void)reach_launcher_clear_results(launcher);
        }
        else if (reach_launcher_terminal_command_mode(launcher))
        {
            reach_launcher_cancel_search(launcher);
            reach_launcher_reset_search(launcher);
            int32_t was_attached = reach_launcher_results_attached(&launcher->state);
            launcher->rows_generation = launcher->search_generation;
            (void)reach_launcher_set_terminal_command_result_state(&launcher->state, edit->text + 1,
                                                                   launcher->terminal_icon_ref);
            reach_launcher_sync_results_opacity(launcher, was_attached);
        }
        else
        {
            if (reach_launcher_has_terminal_command_result(launcher))
            {
                (void)reach_launcher_clear_results(launcher);
            }
            double now = reach_motion_now_seconds();
            if (reach_launcher_submit_search(launcher) != REACH_OK)
            {
                ++launcher->search_generation;
                launcher->names.count = 0;
                launcher->names.ready = 1;
                launcher->files.count = 0;
                launcher->files.ready = 1;
            }
            launcher->files_deadline = now + reach_launcher_files_grace_seconds;
            if (!launcher->results_open)
            {
                launcher->open_deadline = now + reach_launcher_open_delay_seconds;
            }
            (void)reach_launcher_apply_found(launcher, 1);
            reach_launcher_update_suggestion(launcher);
        }
        out_result->relayout = 1;
    }
}

static void reach_launcher_capsule_reset(void *capsule)
{
    reach_launcher *launcher = static_cast<reach_launcher *>(capsule);
    if (launcher != nullptr)
    {
        (void)reach_scroll_view_pointer_up(&launcher->state.scroll);
        reach_pressable_feedback_style feedback = reach_launcher_pressable_feedback(launcher);
        reach_pressable_reset(&launcher->state.pressable, &feedback);
        reach_motion_set(&launcher->press_feedback, launcher->press_feedback.to);
        launcher->pointer_layout_valid = 0;
        launcher->hover_valid = 0;
        reach_motion_set(&launcher->hover_opacity, 0);
        launcher->shift_down = 0;
        launcher->alt_down = 0;
        for (reach_keyed_row &row : launcher->rows)
            row = {};
        (void)reach_feature_transition_reset(&launcher->surface_transition);
        reach_launcher_cancel_search(launcher);
        reach_launcher_reset_search(launcher);
        reach_motion_set(&launcher->results_opacity,
                         reach_launcher_results_attached(&launcher->state) ? 1.0f : 0.0f);
        reach_motion_set(&launcher->body_height, launcher->body_height.to);
        launcher->synced_pitch = 0.0f;
        launcher->results_deadline = 0;
        launcher->files_deadline = 0.0;
        launcher->open_deadline = 0.0;
        launcher->icon_prefetch_valid = 0;
        launcher->text_cache.entry_count = 0;
        reach_motion_set(&launcher->presentation_scale, 1.0f);
    }
}

static int32_t reach_launcher_advance_search(reach_launcher *launcher)
{
    if (launcher == nullptr || !launcher->state.model.open)
    {
        return 0;
    }
    int32_t changed = reach_launcher_take_found(launcher);
    if (launcher->files_deadline > 0.0 && reach_motion_wait_ms(launcher->files_deadline) == 0)
    {
        launcher->files_deadline = 0.0;
        changed = 1;
    }
    if (launcher->open_deadline > 0.0 && reach_motion_wait_ms(launcher->open_deadline) == 0)
    {
        launcher->open_deadline = 0.0;
        launcher->results_open = 1;
        changed = 1;
    }
    if (changed)
    {
        (void)reach_launcher_apply_found(launcher, launcher->files_deadline > 0.0);
        reach_launcher_update_suggestion(launcher);
    }
    return changed;
}

static void reach_launcher_capsule_tick(void *capsule, double, reach_feature_tick_result *out)
{
    reach_launcher *launcher = static_cast<reach_launcher *>(capsule);
    if (reach_launcher_advance_search(launcher) && out != nullptr)
    {
        out->redraw = 1;
        out->relayout = 1;
        out->request_update = 1;
    }
    int32_t surface_was_visible =
        launcher != nullptr && reach_feature_transition_visible(&launcher->surface_transition);
    int32_t expansion_complete = 0;
    int32_t settled_redraw = 0;
    int32_t settled_relayout = 0;
    if (launcher != nullptr)
    {
        if (launcher->results_deadline > 0 && reach_motion_wait_ms(launcher->results_deadline) == 0)
        {
            reach_motion_set(&launcher->body_height, launcher->body_height.to);
            reach_motion_set(&launcher->results_opacity, launcher->results_opacity.to);
            reach_scroll_view_settle(&launcher->state.scroll);
            reach_keyed_row_change released[REACH_LAUNCHER_ROW_CAPACITY];
            if (reach_keyed_rows_release_settled(launcher->rows, REACH_LAUNCHER_ROW_CAPACITY,
                                                 released, REACH_LAUNCHER_ROW_CAPACITY) > 0 &&
                launcher->synced_revision == launcher->results_revision)
                reach_launcher_sync_rows(launcher, 1);
            if (launcher->state.model.result_count == 0 && !reach_launcher_rows_held(launcher))
                launcher->selection_valid = 0;
            reach_launcher_refresh_results_deadline(launcher);
            expansion_complete = 1;
        }
        if (launcher->state.model.open && launcher->presentation_scale.duration_seconds > 0.0 &&
            !reach_motion_active(&launcher->presentation_scale))
        {
            reach_motion_set(&launcher->presentation_scale, launcher->presentation_scale.to);
            settled_relayout = 1;
        }
        size_t prev_press_index = reach_pressable_feedback_index(&launcher->state.pressable);
        reach_pressable_feedback_style feedback = reach_launcher_pressable_feedback(launcher);
        reach_pressable_settle_feedback(&launcher->state.pressable, &feedback);
        if (prev_press_index != reach_pressable_feedback_index(&launcher->state.pressable))
        {
            settled_redraw = 1;
        }
        if (launcher->hover_valid && launcher->hover_opacity.to == 0.0f &&
            !reach_motion_active(&launcher->hover_opacity))
        {
            launcher->hover_valid = 0;
            settled_redraw = 1;
        }
        (void)reach_feature_transition_tick(&launcher->surface_transition, 0.0);
    }
    int32_t surface_visible =
        launcher != nullptr && reach_feature_transition_visible(&launcher->surface_transition);
    if (out != nullptr && (reach_launcher_update_caret(launcher) || expansion_complete ||
                           settled_redraw || surface_was_visible != surface_visible))
        out->redraw = 1;
    if (out != nullptr && settled_relayout)
        out->relayout = 1;
    if (out != nullptr && (expansion_complete || settled_redraw || settled_relayout))
        out->request_update = 1;
}

static int32_t reach_launcher_capsule_is_open(const void *capsule)
{
    return reach_launcher_is_open(
        const_cast<reach_launcher *>(static_cast<const reach_launcher *>(capsule)));
}

static int32_t reach_launcher_capsule_presentation_visible(const void *capsule)
{
    const reach_launcher *launcher = static_cast<const reach_launcher *>(capsule);
    return launcher != nullptr && reach_feature_transition_visible(&launcher->surface_transition);
}

static int32_t reach_launcher_capsule_needs_frame(const void *)
{
    return 0;
}

static int32_t reach_launcher_capsule_wants_pointer_move(const void *capsule)
{
    const reach_launcher *launcher = static_cast<const reach_launcher *>(capsule);
    if (launcher == nullptr)
    {
        return 0;
    }
    const reach_launcher_state *state =
        reach_launcher_state_ptr(const_cast<reach_launcher *>(launcher));
    return state->model.open || reach_scroll_view_dragging(&state->scroll) ||
           reach_pressable_tracking(&state->pressable);
}

static int32_t reach_launcher_capsule_pointer_sequence_active(const void *capsule)
{
    return reach_launcher_capsule_wants_pointer_move(capsule);
}

static int32_t reach_launcher_query_starts_with_ascii(const uint16_t *text, const char *prefix)
{
    if (text == nullptr || prefix == nullptr)
    {
        return 0;
    }

    size_t index = 0;
    while (prefix[index] != 0)
    {
        uint16_t current = text[index];
        char expected = prefix[index];
        if (current >= 'A' && current <= 'Z')
        {
            current = (uint16_t)(current - 'A' + 'a');
        }
        if (expected >= 'A' && expected <= 'Z')
        {
            expected = (char)(expected - 'A' + 'a');
        }
        if (current != (uint16_t)expected)
        {
            return 0;
        }
        ++index;
    }
    return 1;
}

static reach_feature_target reach_launcher_candidate_target(const reach_search_candidate *search)
{
    reach_feature_target target = {};
    if (search->path[0] == 0 && search->app_user_model_id[0] == 0)
    {
        return target;
    }
    target.kind = search->kind == REACH_SEARCH_RESULT_APP ? REACH_FEATURE_TARGET_APP
                                                          : REACH_FEATURE_TARGET_PATH;
    target.path = search->path;
    target.arguments = search->arguments[0] != 0 ? search->arguments : nullptr;
    target.app_user_model_id =
        search->app_user_model_id[0] != 0 ? search->app_user_model_id : nullptr;
    target.display_name = search->name;
    return target;
}

static reach_feature_target reach_launcher_location_target(const reach_launcher *launcher)
{
    const reach_launcher_model *model = &launcher->state.model;
    reach_feature_target target = {};
    if (model->query[0] == 0)
    {
        target.kind = REACH_FEATURE_TARGET_DEFAULT_LOCATION;
        return target;
    }

    target.kind = reach_launcher_query_starts_with_ascii(model->query, "shell:")
                      ? REACH_FEATURE_TARGET_SHELL_LOCATION
                      : REACH_FEATURE_TARGET_LOCATION;
    target.path = model->query;
    return target;
}

static int32_t reach_launcher_query_is_location(const uint16_t *query)
{
    for (size_t index = 0; query[index] != 0; ++index)
    {
        if (query[index] == '\\' || query[index] == '/' || query[index] == ':')
        {
            return 1;
        }
    }
    return 0;
}

reach_feature_target reach_launcher_reveal_target(const reach_launcher *launcher, size_t index)
{
    reach_feature_target target = {};
    if (launcher == nullptr || index >= launcher->state.model.result_count)
    {
        return target;
    }

    const reach_launcher_result *result = &launcher->state.model.results[index];
    const reach_search_candidate *search = &result->payload.search;
    if (result->action != REACH_LAUNCHER_RESULT_OPEN_SEARCH || search->path[0] == 0 ||
        reach_launcher_query_starts_with_ascii(search->path, "shell:"))
    {
        return target;
    }

    target.kind = search->kind == REACH_SEARCH_RESULT_APP ? REACH_FEATURE_TARGET_APP
                                                          : REACH_FEATURE_TARGET_PATH;
    target.path = search->path;
    return target;
}

static void reach_launcher_set_target_action(const reach_launcher *launcher,
                                             reach_feature_target target, reach_capsule_action *out)
{
    out->kind = REACH_FEATURE_ACTION_OPEN_TARGET;
    out->target = target;
    if ((out->target.kind == REACH_FEATURE_TARGET_APP ||
         out->target.kind == REACH_FEATURE_TARGET_PATH) &&
        launcher->state.model.open)
    {
        out->flags |= REACH_FEATURE_ACTION_FLAG_DEFER_UNTIL_CLOSED;
    }
}

static void reach_launcher_set_candidate_action(const reach_launcher *launcher,
                                                const reach_search_candidate *candidate,
                                                reach_capsule_action *out)
{
    reach_launcher_set_target_action(launcher, reach_launcher_candidate_target(candidate), out);
    if (launcher->shift_down && candidate->can_elevate)
    {
        out->flags |=
            REACH_FEATURE_ACTION_FLAG_RUN_AS_ADMIN | REACH_FEATURE_ACTION_FLAG_NEW_INSTANCE;
    }
}

static void reach_launcher_set_row_action(const reach_launcher *launcher, reach_capsule_action *out)
{
    const reach_launcher_model *model = &launcher->state.model;
    reach_feature_target target = {};
    if (model->selected_result_index >= model->result_count)
    {
        reach_launcher_set_target_action(launcher, target, out);
        return;
    }
    const reach_launcher_result *result = &model->results[model->selected_result_index];
    if (result->action == REACH_LAUNCHER_RESULT_RUN_TERMINAL_COMMAND)
    {
        target.kind = REACH_FEATURE_TARGET_TERMINAL_COMMAND;
        target.path = result->payload.terminal_command;
        reach_launcher_set_target_action(launcher, target, out);
        return;
    }
    if (result->action == REACH_LAUNCHER_RESULT_OPEN_LAYOUT)
    {
        if (reach_window_layout_open_saved(launcher->layouts, result->payload.layout.id) ==
            REACH_OK)
        {
            out->kind = REACH_FEATURE_ACTION_CLOSE_SELF;
        }
        return;
    }
    reach_launcher_set_candidate_action(launcher, &result->payload.search, out);
}

static void reach_launcher_enter(reach_launcher *launcher, reach_capsule_event_result *out)
{
    const reach_launcher_model *model = &launcher->state.model;
    out->handled = 1;
    if (model->query[0] == 0 || launcher->completion_dismissed)
    {
        reach_launcher_set_target_action(launcher, reach_launcher_location_target(launcher),
                                         &out->action);
        return;
    }
    if (reach_launcher_rows_current(launcher) && !model->selection_none)
    {
        reach_launcher_set_row_action(launcher, &out->action);
        return;
    }
    if (!launcher->names.ready)
    {
        if (launcher->search != nullptr)
        {
            std::vector<reach_search_candidate> scratch(REACH_SEARCH_MAX_RESULTS);
            launcher->names.count = reach_search_service_match_names_category(
                launcher->search, model->query, model->category, scratch.data(),
                REACH_SEARCH_MAX_RESULTS);
            launcher->names.results.assign(scratch.begin(),
                                           scratch.begin() + launcher->names.count);
        }
        else
        {
            launcher->names.count = 0;
            std::vector<reach_search_candidate>().swap(launcher->names.results);
        }
        launcher->names.ready = 1;
    }
    if (launcher->names.count > 0 &&
        reach_search_candidate_suggestable(&launcher->names.results[0]))
    {
        reach_launcher_set_candidate_action(launcher, &launcher->names.results[0], &out->action);
        return;
    }
    int32_t files_done = launcher->files.ready || launcher->search == nullptr;
    size_t found = launcher->names.count + (launcher->files.ready ? launcher->files.count : 0);
    if (reach_launcher_query_is_location(model->query) || (files_done && found == 0))
    {
        reach_launcher_set_target_action(launcher, reach_launcher_location_target(launcher),
                                         &out->action);
        return;
    }
    reach_launcher_open_results(launcher);
    out->redraw = 1;
    out->relayout = 1;
    out->request_update = 1;
}

static void reach_launcher_move_selection(reach_launcher *launcher, int32_t up)
{
    reach_launcher_state *state = &launcher->state;
    launcher->completion_dismissed = 0;
    if (!reach_launcher_rows_current(launcher))
    {
        if (state->model.query[0] != 0 && !up)
        {
            launcher->files_deadline = 0.0;
            reach_launcher_open_results(launcher);
        }
    }
    else if (state->model.selection_none)
    {
        (void)reach_launcher_set_selected_result_state(state, 0);
    }
    else if (up)
    {
        (void)reach_launcher_select_previous_result_state(state);
    }
    else
    {
        (void)reach_launcher_select_next_result_state(state);
    }
    reach_launcher_update_suggestion(launcher);
}

static int32_t reach_launcher_select_category(reach_launcher *launcher, size_t category)
{
    reach_launcher_model *model = &launcher->state.model;
    if (category >= REACH_SEARCH_CATEGORY_COUNT || model->category == category ||
        !model->categories_visible || model->query[0] == 0 ||
        reach_launcher_terminal_command_mode(launcher))
    {
        return 0;
    }
    model->category = (reach_search_category)category;
    if (reach_launcher_submit_search(launcher) == REACH_OK)
    {
        launcher->files_deadline = reach_motion_now_seconds() + reach_launcher_files_grace_seconds;
        (void)reach_launcher_apply_found(launcher, 1);
    }
    else
    {
        ++launcher->search_generation;
        launcher->names.count = 0;
        launcher->names.ready = 1;
        launcher->files.count = 0;
        launcher->files.ready = 1;
        (void)reach_launcher_apply_found(launcher, 0);
    }
    reach_launcher_update_suggestion(launcher);
    return 1;
}

static void reach_launcher_capsule_handle_event(void *capsule, const reach_ui_event *event,
                                                reach_capsule_event_result *out)
{
    reach_launcher *launcher = static_cast<reach_launcher *>(capsule);
    if (launcher == nullptr || event == nullptr || out == nullptr || !launcher->state.model.open)
    {
        return;
    }

    switch (event->type)
    {
    case REACH_UI_EVENT_ESCAPE:
        if (reach_launcher_set_open(launcher, 0))
        {
            out->handled = 1;
            out->redraw = 1;
            out->relayout = 1;
            out->request_update = 1;
        }
        return;
    case REACH_UI_EVENT_ENTER:
        (void)reach_launcher_set_shift_down(launcher, event->modifiers);
        if ((event->modifiers & REACH_UI_EVENT_MODIFIER_CTRL) != 0)
        {
            const reach_launcher_model *model = &launcher->state.model;
            if (reach_launcher_rows_current(launcher) && !model->selection_none)
            {
                reach_feature_target target =
                    reach_launcher_reveal_target(launcher, model->selected_result_index);
                if (target.kind != REACH_FEATURE_TARGET_NONE)
                {
                    out->handled = 1;
                    out->action.kind = REACH_FEATURE_ACTION_REVEAL_TARGET;
                    out->action.target = target;
                    return;
                }
            }
            out->handled = 1;
            return;
        }
        reach_launcher_enter(launcher, out);
        return;
    case REACH_UI_EVENT_MODIFIERS_CHANGED:
    {
        int32_t shift_changed = reach_launcher_set_shift_down(launcher, event->modifiers);
        int32_t alt_next = (event->modifiers & REACH_UI_EVENT_MODIFIER_ALT) != 0 ? 1 : 0;
        int32_t alt_changed = launcher->alt_down != alt_next ? 1 : 0;
        launcher->alt_down = alt_next;
        out->handled = 1;
        out->redraw = shift_changed || alt_changed;
        out->request_update = out->redraw;
        return;
    }
    case REACH_UI_EVENT_ARROW_UP:
    case REACH_UI_EVENT_ARROW_DOWN:
        reach_launcher_move_selection(launcher, event->type == REACH_UI_EVENT_ARROW_UP);
        if (launcher->synced_revision == launcher->results_revision)
            reach_launcher_sync_rows(launcher);
        out->handled = 1;
        out->redraw = 1;
        out->request_update = 1;
        return;
    case REACH_UI_EVENT_TEXT_CHAR:
    case REACH_UI_EVENT_TEXT_EDIT:
    case REACH_UI_EVENT_TAB:
    {
        if (event->type == REACH_UI_EVENT_TAB &&
            (event->modifiers & REACH_UI_EVENT_MODIFIER_CTRL) != 0)
        {
            size_t step = (event->modifiers & REACH_UI_EVENT_MODIFIER_SHIFT) != 0
                              ? REACH_SEARCH_CATEGORY_COUNT - 1
                              : 1;
            size_t next =
                ((size_t)launcher->state.model.category + step) % REACH_SEARCH_CATEGORY_COUNT;
            int32_t changed = reach_launcher_select_category(launcher, next);
            out->handled = 1;
            out->redraw = changed;
            out->relayout = changed;
            out->request_update = changed;
            return;
        }
        if (event->type == REACH_UI_EVENT_TEXT_EDIT && event->id == REACH_UI_EDIT_KEY_DELETE &&
            (event->modifiers & REACH_UI_EVENT_MODIFIER_SHIFT) != 0 &&
            reach_launcher_remove_layout(launcher))
        {
            out->handled = 1;
            out->redraw = 1;
            out->relayout = 1;
            out->request_update = 1;
            return;
        }
        reach_launcher_text_event_result text = {};
        reach_launcher_handle_text_event(launcher, event, &text);
        out->handled = 1;
        out->redraw = text.redraw;
        out->relayout = text.relayout;
        out->request_update = text.redraw || text.relayout;
        return;
    }
    default:
        return;
    }
}

static void
reach_launcher_capsule_apply_event_result(reach_launcher *launcher,
                                          const reach_launcher_event_result *event_result,
                                          reach_capsule_pointer_result *out)
{
    if (event_result == nullptr || out == nullptr)
    {
        return;
    }
    out->handled = event_result->handled;
    out->redraw = event_result->redraw;
    out->capture = event_result->capture_pointer;
    out->sync_pointer_subscriptions = event_result->sync_pointer_subscriptions;
    if (event_result->action.type == REACH_LAUNCHER_ACTION_OPEN_RESULT)
    {
        reach_launcher_set_row_action(launcher, &out->action);
    }
    else if (event_result->action.type == REACH_LAUNCHER_ACTION_REVEAL_RESULT)
    {
        out->action.kind = REACH_FEATURE_ACTION_REVEAL_TARGET;
        out->action.target =
            reach_launcher_reveal_target(launcher, event_result->action.result_index);
    }
    else if (event_result->action.type == REACH_LAUNCHER_ACTION_SELECT_CATEGORY)
    {
        if (reach_launcher_select_category(launcher, event_result->action.result_index))
        {
            out->redraw = 1;
            out->relayout = 1;
        }
    }
}

static void reach_launcher_capsule_handle_pointer(void *capsule, const reach_pointer_event *event,
                                                  reach_capsule_pointer_result *out)
{
    if (out != nullptr)
    {
        *out = {};
    }
    reach_launcher *launcher = static_cast<reach_launcher *>(capsule);
    if (launcher == nullptr || event == nullptr || out == nullptr ||
        !launcher->pointer_layout_valid)
    {
        return;
    }

    auto layout = launcher->pointer_layout;
    double now = reach_motion_now_seconds();
    float height = reach_motion_value_at(&launcher->body_height, now);
    float revealed = reach_motion_value_at(&launcher->results_opacity, now);
    layout.bounds.height = height;
    float results_avail =
        fmaxf(0.0f, height - (layout.search_results.y - layout.bounds.y) - layout.footer.height);
    layout.search_results.height =
        revealed > 0 ? fminf(launcher->pointer_layout.search_results.height, results_avail) : 0.0f;
    reach_scroll_view_set_frame(&launcher->state.scroll, layout.search_results,
                                layout.search_result_scrollbar_track);
    reach_launcher_event_context ctx = {};
    ctx.layout = &layout;
    reach_launcher_event_result event_result = {};
    reach_pointer_event mapped = *event;
    switch (mapped.kind)
    {
    case REACH_POINTER_EVENT_DOWN:
        reach_launcher_pointer_down(launcher, mapped.x, mapped.y, mapped.button, &ctx,
                                    &event_result);
        break;
    case REACH_POINTER_EVENT_UP:
        event_result.redraw = reach_launcher_set_shift_down(launcher, mapped.modifiers);
        if (mapped.button == REACH_POINTER_BUTTON_PRIMARY &&
            reach_scroll_view_dragging(&launcher->state.scroll))
        {
            reach_launcher_scrollbar_release(launcher, &event_result);
        }
        else
        {
            reach_launcher_pointer_up(launcher, mapped.x, mapped.y, mapped.button, &ctx,
                                      &event_result);
        }
        break;
    case REACH_POINTER_EVENT_MOVE:
        reach_launcher_pointer_move(launcher, mapped.x, mapped.y, &ctx, &event_result);
        break;
    case REACH_POINTER_EVENT_WHEEL:
        reach_launcher_wheel(launcher, mapped.x, mapped.y, mapped.wheel_delta, &ctx, &event_result);
        break;
    case REACH_POINTER_EVENT_CANCEL:
        reach_launcher_pointer_cancel(launcher, &event_result);
        break;
    case REACH_POINTER_EVENT_LEAVE:
        reach_launcher_pointer_leave(launcher, &event_result);
        break;
    default:
        return;
    }
    if (launcher->synced_revision == launcher->results_revision)
        reach_launcher_sync_rows(launcher);
    int32_t hover_changed = 0;
    if (mapped.kind == REACH_POINTER_EVENT_LEAVE || mapped.kind == REACH_POINTER_EVENT_CANCEL)
        hover_changed = reach_launcher_set_hover(launcher, 0, 0);
    else if (mapped.kind != REACH_POINTER_EVENT_WHEEL)
    {
        reach_launcher_hit_result hover =
            reach_launcher_hit_test(&launcher->state, &layout, mapped.x, mapped.y);
        hover_changed =
            reach_launcher_set_hover(launcher, hover.index,
                                     hover.type == REACH_LAUNCHER_HIT_SEARCH_RESULT &&
                                         hover.index < launcher->state.model.result_count);
    }
    event_result.redraw = event_result.redraw || hover_changed;
    reach_launcher_capsule_apply_event_result(launcher, &event_result, out);
}

static void reach_launcher_capsule_surface_geometry(const void *capsule,
                                                    reach_feature_surface_geometry *out)
{
    if (out == nullptr)
    {
        return;
    }
    *out = {};
    const reach_launcher *launcher = static_cast<const reach_launcher *>(capsule);
    if (launcher == nullptr || !launcher->pointer_layout_valid)
    {
        return;
    }

    const reach_launcher_layout *layout = &launcher->pointer_layout;
    out->visible_bounds = layout->bounds;
    float minimum_height = 0, maximum_height = 0;
    if (reach_motion_range(&launcher->body_height, &minimum_height, &maximum_height) == REACH_OK)
    {
        if (layout->envelope_bounds.height > 0.0f &&
            maximum_height > layout->envelope_bounds.height)
            maximum_height = layout->envelope_bounds.height;
        if (maximum_height > out->visible_bounds.height)
            out->visible_bounds.height = maximum_height;
    }
    out->envelope_bounds = layout->envelope_bounds;
    out->window_clip_bounds = out->visible_bounds;
    out->has_input_bounds = 1;
    out->input_bounds = reach_launcher_body_motion(layout, &launcher->body_height);
    reach_feature_transition_presentation(&launcher->surface_transition, out);
    out->presentation.max_scale = reach_launcher_presentation_outer_scale;
    out->presentation.group.scale = launcher->presentation_scale;
    reach_motion_set(&out->presentation.center_x, out->visible_bounds.width * 0.5f);
    reach_motion_set(&out->presentation.center_y, layout->search_box.height * 0.5f);
    if (launcher->results_deadline > 0 &&
        (out->deadline_seconds <= 0 || launcher->results_deadline < out->deadline_seconds))
        out->deadline_seconds = launcher->results_deadline;
    const double deadlines[] = {launcher->open_deadline, launcher->files_deadline};
    for (double deadline : deadlines)
    {
        if (launcher->state.model.open && deadline > 0.0 &&
            (out->deadline_seconds <= 0.0 || deadline < out->deadline_seconds))
        {
            out->deadline_seconds = deadline;
        }
    }
    if (!launcher->caret_retained && launcher->state.model.open &&
        launcher->caret.deadline_seconds > 0.0 &&
        (out->deadline_seconds <= 0.0 || launcher->caret.deadline_seconds < out->deadline_seconds))
    {
        out->deadline_seconds = launcher->caret.deadline_seconds;
    }
    if (launcher->state.model.open && reach_motion_active(&launcher->presentation_scale))
    {
        double deadline = reach_motion_deadline(&launcher->presentation_scale);
        if (out->deadline_seconds <= 0.0 || deadline < out->deadline_seconds)
            out->deadline_seconds = deadline;
    }
    if (reach_motion_active(&launcher->press_feedback))
    {
        double deadline = reach_motion_deadline(&launcher->press_feedback);
        if (out->deadline_seconds <= 0.0 || deadline < out->deadline_seconds)
            out->deadline_seconds = deadline;
    }
    if (launcher->hover_valid && launcher->hover_opacity.to == 0.0f &&
        reach_motion_active(&launcher->hover_opacity))
    {
        double deadline = reach_motion_deadline(&launcher->hover_opacity);
        if (out->deadline_seconds <= 0.0 || deadline < out->deadline_seconds)
            out->deadline_seconds = deadline;
    }
}

static int32_t reach_launcher_capsule_pointer_capture_active(const void *capsule)
{
    const reach_launcher *launcher = static_cast<const reach_launcher *>(capsule);
    if (launcher == nullptr)
    {
        return 0;
    }
    const reach_launcher_state *state = &launcher->state;
    return reach_scroll_view_dragging(&state->scroll) ||
           reach_pressable_tracking(&state->pressable);
}

const reach_feature_capsule_ops *reach_launcher_capsule_ops(void)
{
    static const reach_feature_capsule_ops ops = []
    {
        reach_feature_capsule_ops value = {};
        value.reset = reach_launcher_capsule_reset;
        value.tick = reach_launcher_capsule_tick;
        value.is_open = reach_launcher_capsule_is_open;
        value.needs_frame = reach_launcher_capsule_needs_frame;
        value.wants_pointer_move = reach_launcher_capsule_wants_pointer_move;
        value.handle_pointer = reach_launcher_capsule_handle_pointer;
        value.pointer_sequence_active = reach_launcher_capsule_pointer_sequence_active;
        value.surface_geometry = reach_launcher_capsule_surface_geometry;
        value.pointer_capture_active = reach_launcher_capsule_pointer_capture_active;
        value.handle_event = reach_launcher_capsule_handle_event;
        value.presentation_visible = reach_launcher_capsule_presentation_visible;
        return value;
    }();
    return &ops;
}

reach_motion reach_launcher_caret_opacity(const reach_launcher *launcher)
{
    return reach_blink_opacity(launcher != nullptr ? &launcher->caret : nullptr);
}

void reach_launcher_result_window(const reach_launcher *launcher, size_t *out_first,
                                  size_t *out_count)
{
    if (out_first == nullptr || out_count == nullptr)
    {
        return;
    }
    *out_first = 0;
    *out_count = 0;
    if (launcher == nullptr)
    {
        return;
    }
    if (launcher->pointer_layout_valid && launcher->row_pitch > 0.0f)
    {
        reach_launcher_row_window_range(launcher, out_first, out_count);
        return;
    }
    size_t count = launcher->state.model.result_count;
    if (count > REACH_LAUNCHER_VISIBLE_RESULTS)
    {
        count = REACH_LAUNCHER_VISIBLE_RESULTS;
    }
    *out_count = count;
}

void reach_launcher_prefetch_icons(reach_launcher *launcher)
{
    if (launcher == nullptr || launcher->icons == nullptr)
    {
        return;
    }
    const reach_launcher_model &model = launcher->state.model;
    const size_t icon_overscan_rows = 4;
    size_t window_first = 0;
    size_t window_count = 0;
    reach_launcher_result_window(launcher, &window_first, &window_count);
    int32_t suggestion_active = reach_launcher_suggestion(launcher) != nullptr;
    if (launcher->icon_prefetch_valid &&
        launcher->icon_prefetch_revision == launcher->results_revision &&
        launcher->icon_prefetch_scale == launcher->dpi_scale &&
        launcher->icon_prefetch_selection == model.selected_result_index &&
        launcher->icon_prefetch_window_first == window_first &&
        launcher->icon_prefetch_window_count == window_count &&
        launcher->icon_prefetch_suggestion == suggestion_active)
    {
        return;
    }
    launcher->icon_prefetch_valid = 1;
    launcher->icon_prefetch_revision = launcher->results_revision;
    launcher->icon_prefetch_scale = launcher->dpi_scale;
    launcher->icon_prefetch_selection = model.selected_result_index;
    launcher->icon_prefetch_window_first = window_first;
    launcher->icon_prefetch_window_count = window_count;
    launcher->icon_prefetch_suggestion = suggestion_active;
    size_t icon_start = window_first > icon_overscan_rows ? window_first - icon_overscan_rows : 0;
    size_t icon_end = window_first + window_count + icon_overscan_rows;
    for (size_t index = icon_start;
         index < icon_end && index < model.result_count && index < REACH_SEARCH_MAX_RESULTS;
         ++index)
    {
        const reach_launcher_result &row = model.results[index];
        if (row.icon_path[0] != 0)
        {
            reach_icon_service_prefetch(launcher->icons, row.icon_path, 32);
        }
        if (row.action == REACH_LAUNCHER_RESULT_OPEN_LAYOUT)
        {
            for (size_t spot = 0; spot < REACH_SNAP_LAYOUT_MAX_SPOTS; ++spot)
            {
                if (row.payload.layout.icons[spot][0] != 0)
                {
                    reach_icon_service_prefetch(launcher->icons, row.payload.layout.icons[spot],
                                                32);
                }
            }
        }
    }
    const auto *suggestion = reach_launcher_suggestion(launcher);
    if (suggestion != nullptr)
    {
        const uint16_t *icon =
            suggestion->icon_ref[0] != 0 ? suggestion->icon_ref : suggestion->path;
        if (icon[0] != 0)
        {
            reach_icon_service_prefetch(launcher->icons, icon, 32);
        }
    }
}

void reach_launcher_set_retained_supported(reach_launcher *launcher, int32_t supported)
{
    if (launcher != nullptr)
        launcher->caret_retained = supported != 0;
}
