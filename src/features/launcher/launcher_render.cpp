#include "reach/features/launcher.h"

#include "launcher_common.h"

#include "reach/core/typography.h"
#include "reach/features/common/ui_controls.h"

#include <math.h>

static uint64_t reach_launcher_fallback_icon(reach_search_result_kind kind)
{
    switch (kind)
    {
    case REACH_SEARCH_RESULT_APP:
        return REACH_VECTOR_ICON_EXECUTABLE;
    case REACH_SEARCH_RESULT_FOLDER:
        return REACH_VECTOR_ICON_FOLDER;
    case REACH_SEARCH_RESULT_PHOTO:
        return REACH_VECTOR_ICON_PHOTO;
    case REACH_SEARCH_RESULT_VIDEO:
        return REACH_VECTOR_ICON_VIDEO;
    case REACH_SEARCH_RESULT_MUSIC:
        return REACH_VECTOR_ICON_MUSIC;
    case REACH_SEARCH_RESULT_DOCUMENT:
        return REACH_VECTOR_ICON_DOCUMENT;
    case REACH_SEARCH_RESULT_FILE:
    default:
        return REACH_VECTOR_ICON_FILE;
    }
}

static int32_t reach_launcher_error_row_visible(const reach_launcher_model *model)
{
    return model != nullptr && model->search_error && model->result_count == 0 &&
           model->query_length > 0;
}

static float reach_launcher_scale(const reach_launcher_render_input *input, float value)
{
    float scale = input != nullptr && input->dpi_scale > 0.0f ? input->dpi_scale : 1.0f;
    return value * scale;
}

static int32_t reach_launcher_query_overflows_slot(const reach_launcher_render_input *input)
{
    float size = reach_launcher_scale(input, REACH_TEXT_SIZE_XLARGE);
    float inner = input->layout->search_text_input.width - size * REACH_TEXTBOX_INSET_RATIO * 2.0f;
    return input->model->query[0] != 0 &&
           reach_text_width_or_estimate(&input->text_measure, input->model->query, size,
                                        REACH_TEXT_WEIGHT_NORMAL, 0.6f) > inner;
}

static float reach_launcher_text_input_width(const reach_launcher_render_input *input)
{
    const reach_launcher_layout *layout = input->layout;
    if (!reach_launcher_query_overflows_slot(input))
        return layout->search_text_input.width;
    return layout->search_suggestion_icon.x + layout->search_suggestion_icon.width -
           layout->search_text_input.x;
}

static void reach_launcher_push_completion(const reach_launcher_render_input *input,
                                           reach_render_command_buffer *out_commands)
{
    if (input->suggestion == nullptr || !input->completion_visible)
        return;
    const reach_theme *theme = input->theme;
    const reach_launcher_layout *layout = input->layout;
    const uint16_t *query = input->model->query;
    const uint16_t *name = input->suggestion->name;
    const uint16_t *label =
        (const uint16_t *)(input->suggestion_elevates ? L"- Launch as admin" : L"- Launch");
    float size = reach_launcher_scale(input, REACH_TEXT_SIZE_XLARGE);
    auto measure = [&](const uint16_t *text)
    {
        return reach_text_width_or_estimate(&input->text_measure, text, size,
                                            REACH_TEXT_WEIGHT_NORMAL, 0.6f);
    };
    int32_t prefix = reach_search_match_name(name, query) >= REACH_SEARCH_MATCH_PREFIX;
    if (prefix)
        name += input->model->query_length;

    float padding = reach_launcher_scale(input, 6.0f);
    float height = reach_launcher_scale(input, 32.0f);
    float left = layout->search_text_input.x - layout->bounds.x;
    float right = left + reach_launcher_text_input_width(input);
    int32_t replaces = input->completion_replaces_query;
    float lead = prefix ? 0.0f : padding;
    float x = left + size * REACH_TEXTBOX_INSET_RATIO;
    if (replaces)
        x -= lead;
    else
        x += measure(query) + (prefix ? 0.0f : reach_launcher_scale(input, 8.0f));
    float name_width = name[0] != 0 ? ceilf(measure(name)) + 1.0f : 0.0f;
    float label_gap = name[0] != 0 ? size * 0.4f : 0.0f;
    float label_width = ceilf(measure(label)) + 1.0f;
    float fixed_width = lead + padding + label_gap + label_width;
    float available = right - x - fixed_width;
    if (available < fminf(name_width, size * 2.0f))
        return;
    name_width = fminf(name_width, available);

    reach_render_command command = {};
    command.type = REACH_RENDER_COMMAND_RECT;
    command.rect =
        reach_render_pixel_aligned_rect({x,
                                         layout->search_text_input.y - layout->bounds.y +
                                             (layout->search_text_input.height - height) * 0.5f,
                                         fixed_width + name_width, height});
    command.color = theme->fill.tertiary;
    command.radius = reach_launcher_scale(input, theme->radius_small);
    reach_render_command_buffer_push(out_commands, &command);

    command = {};
    command.type = REACH_RENDER_COMMAND_TEXT;
    command.rect = {x + lead, layout->search_text_input.y - layout->bounds.y, name_width,
                    layout->search_text_input.height};
    command.color = theme->text.primary;
    command.text_size = size;
    command.text_weight = REACH_TEXT_WEIGHT_NORMAL;
    command.text_alignment = input->text_alignment_leading;
    command.text_ellipsis = 1;
    if (name[0] != 0)
    {
        reach_copy_utf16(command.text, 260, name);
        reach_render_command_buffer_push(out_commands, &command);
    }
    command.rect.x += name_width + label_gap;
    command.rect.width = label_width;
    command.color = theme->text.tertiary;
    reach_copy_utf16(command.text, 260, label);
    reach_render_command_buffer_push(out_commands, &command);
}

reach_result reach_launcher_build_render_commands(const reach_launcher_render_input *input,
                                                  reach_render_command_buffer *out_commands)
{
    if (input == nullptr || input->theme == nullptr || input->model == nullptr ||
        input->layout == nullptr || out_commands == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }

    const reach_theme *theme = input->theme;
    const reach_launcher_model *model = input->model;
    const reach_launcher_layout *layout = input->layout;
    reach_render_command_buffer_clear(out_commands);
    float launcher_radius = layout->search_box.height * 0.5f;
    float border_thickness = reach_theme_border_thickness(theme, input->dpi_scale);
    float highlight_inset = reach_launcher_scale(input, 6.0f);
    float row_selected_radius =
        reach_nested_radius(launcher_radius, border_thickness + highlight_inset);
    float row_icon_size = reach_launcher_scale(input, 32.0f);
    float row_icon_x = reach_launcher_scale(input, 16.0f);
    float row_content_height = reach_launcher_scale(input, REACH_LAUNCHER_ROW_HEIGHT_DP);
    float row_icon_y = (row_content_height - row_icon_size) * 0.5f;
    float row_fallback_icon_padding = reach_launcher_scale(input, 2.0f);
    float row_fallback_icon_radius = reach_launcher_scale(input, theme->radius_small);
    float row_text_x = reach_launcher_scale(input, 62.0f);
    float row_text_right_padding = reach_launcher_scale(input, 16.0f);
    float row_title_height = reach_launcher_scale(input, 24.0f);
    float row_path_height = reach_launcher_scale(input, 20.0f);
    float row_text_overlap = reach_launcher_scale(input, 2.0f);
    float row_title_y =
        (row_content_height - row_title_height - row_path_height + row_text_overlap) * 0.5f;
    float row_title_size = reach_launcher_scale(input, REACH_TEXT_SIZE_LARGE);
    float row_path_y = row_title_y + row_title_height - row_text_overlap;
    float row_path_size = reach_launcher_scale(input, REACH_TEXT_SIZE_SMALL);
    int32_t error_row_visible = reach_launcher_error_row_visible(model);
    int32_t rows_held = 0;
    for (size_t slot = 0; input->rows != nullptr && slot < REACH_LAUNCHER_ROW_CAPACITY; ++slot)
        rows_held |= input->rows[slot].lifecycle != REACH_KEYED_ROW_EMPTY;
    int32_t results_attached = model->result_count > 0 || error_row_visible || rows_held ? 1 : 0;
    auto bounds = reach_launcher_body_motion(layout, &input->body_height);
    reach_result result = reach_ui_motion_background_render(
        out_commands, &bounds, launcher_radius, border_thickness, theme->surface.base,
        theme->border, &theme->shadow, input->dpi_scale, UINT64_C(0x2900000000040000), 0,
        theme->glass);
    reach_render_command command = {};
    if (result != REACH_OK)
    {
        return result;
    }

    {
        reach_color transparent = {};
        command = {};
        command.type = REACH_RENDER_COMMAND_TEXTBOX;
        command.rect.x = layout->search_text_input.x - layout->bounds.x;
        command.rect.y = layout->search_text_input.y - layout->bounds.y;
        command.rect.width = reach_launcher_text_input_width(input);
        command.rect.height = layout->search_text_input.height;
        command.color = transparent;
        command.radius = 0.0f;
        command.text_size = reach_launcher_scale(input, REACH_TEXT_SIZE_XLARGE);
        command.text_weight = REACH_TEXT_WEIGHT_NORMAL;
        command.text_alignment = input->text_alignment_leading;
        command.text_color = theme->text.primary;
        command.placeholder_color = theme->text.tertiary;
        command.selection_color = theme->accent.selection;
        command.caret_index = input->caret_index;
        command.caret_visible = input->caret_visible;
        command.selection_start = input->selection_start;
        command.selection_end = input->selection_end;
        if (input->completion_replaces_query)
        {
            command.caret_index = 0;
            command.caret_visible = 0;
            command.selection_start = 0;
            command.selection_end = 0;
        }
        else
        {
            reach_copy_utf16(command.text, 260, model->query);
            reach_copy_utf16(command.placeholder, 128, (const uint16_t *)L"Search for anything");
        }
        result = reach_render_push_textbox(
            out_commands, &command, UINT64_C(0x2900000000030000),
            input->caret_retained && !input->completion_replaces_query ? &input->caret_opacity
                                                                       : nullptr,
            nullptr);
        if (result != REACH_OK)
            return result;
    }

    command = {};
    command.type = REACH_RENDER_COMMAND_VECTOR_ICON;
    command.rect.x = layout->search_icon.x - layout->bounds.x;
    command.rect.y = layout->search_icon.y - layout->bounds.y;
    command.rect.width = layout->search_icon.width;
    command.rect.height = layout->search_icon.height;
    command.icon_id = REACH_VECTOR_ICON_SEARCH;
    command.color = theme->text.tertiary;
    reach_render_command_buffer_push(out_commands, &command);

    reach_launcher_push_completion(input, out_commands);
    if (input->suggestion != nullptr && input->suggestion_icon_id != 0 &&
        !reach_launcher_query_overflows_slot(input))
    {
        command = {};
        command.type = REACH_RENDER_COMMAND_ICON;
        command.rect = layout->search_suggestion_icon;
        command.rect.x -= layout->bounds.x;
        command.rect.y -= layout->bounds.y;
        command.icon_id = input->suggestion_icon_id;
        command.color.a = 1.0f;
        reach_render_command_buffer_push(out_commands, &command);
    }

    if (results_attached)
    {
        float envelope_height = fmaxf(layout->envelope_bounds.height, layout->bounds.height);
        reach_render_group interior = {};
        interior.id = UINT64_C(0x2900000000040012);
        interior.bounds = {0.0f, 0.0f, layout->bounds.width, envelope_height};
        interior.clip = interior.bounds;
        interior.has_clip = 1;
        interior.clip_radius = fmaxf(0, launcher_radius - border_thickness);
        interior.clip_uniform_radius = interior.clip_radius > 0.0f ? 1 : 0;
        reach_motion_set(&interior.clip_insets[REACH_RENDER_CLIP_LEFT], border_thickness);
        reach_motion_set(&interior.clip_insets[REACH_RENDER_CLIP_TOP], border_thickness);
        reach_motion_set(&interior.clip_insets[REACH_RENDER_CLIP_RIGHT], border_thickness);
        interior.clip_insets[REACH_RENDER_CLIP_BOTTOM] =
            reach_motion_affine(&bounds.height, -1, envelope_height + border_thickness);
        result = reach_render_command_buffer_begin_group(out_commands, &interior);
        reach_render_command_buffer_end_group(out_commands);
        if (result != REACH_OK)
            return result;
        reach_rect_f32 results_clip = {};
        results_clip.x = 0.0f;
        results_clip.y = layout->search_results.y - layout->bounds.y;
        results_clip.width = layout->bounds.width;
        results_clip.height = fmaxf(1, envelope_height - results_clip.y);
        reach_scroll_view_group viewport = {};
        viewport.id = UINT64_C(0x2900000000040010);
        viewport.parent_id = interior.id;
        viewport.bounds = results_clip;
        result = reach_scroll_view_push_viewport(input->scroll, &viewport, out_commands);
        if (result != REACH_OK)
            return result;
        uint64_t content_id = viewport.id + 1;
        reach_motion opacity = input->results_opacity;
        reach_motion stationary = {};
        auto retain = [&](size_t first, uint64_t id)
        {
            return reach_render_retain_commands(out_commands, first, id, viewport.id, &opacity,
                                                &stationary);
        };
        float row_height = input->row_pitch;

        {
            size_t first = out_commands->count;
            reach_rect_f32 line = reach_ui_horizontal_separator_bounds(
                row_icon_x, layout->search_results.y - layout->bounds.y,
                layout->bounds.width - row_icon_x * 2.0f, input->dpi_scale);
            result = reach_ui_separator_render(out_commands, reach_render_pixel_aligned_rect(line),
                                               reach_ui_separator_color(theme, theme->glass));
            if (result == REACH_OK)
                result =
                    reach_render_retain_commands(out_commands, first, UINT64_C(0x2900000000060040),
                                                 interior.id, &opacity, &stationary);
            if (result != REACH_OK)
                return result;
        }

        reach_scroll_view_group scrollbar = {};
        scrollbar.id = UINT64_C(0x2900000000060000);
        scrollbar.parent_id = viewport.id;
        scrollbar.opacity = &opacity;
        result = reach_scroll_view_push_scrollbar(
            input->scroll, layout->bounds, {reach_color{}, theme->text.secondary}, &scrollbar,
            reach_motion_now_seconds(), out_commands);
        if (result != REACH_OK)
            return result;

        if (input->has_selection)
        {
            float minimum = 0, width = 0, height = 0;
            if (reach_motion_range(&input->selection.width, &minimum, &width) != REACH_OK ||
                reach_motion_range(&input->selection.height, &minimum, &height) != REACH_OK)
                return REACH_INVALID_ARGUMENT;
            reach_render_group pill = {};
            pill.id = UINT64_C(0x2900000000060020);
            pill.parent_id = content_id;
            pill.bounds = {0, 0, fmaxf(1, ceilf(width)), fmaxf(1, ceilf(height))};
            pill.opacity = opacity;
            reach_ui_color_feedback_apply(&pill, theme->fill.secondary, theme->accent.fill,
                                          &input->selection_accent);
            result = reach_render_push_rect_motion(out_commands, &pill, &input->selection,
                                                   row_selected_radius, {1.0f, 1.0f, 1.0f, 1.0f});
            if (result != REACH_OK)
                return result;
        }

        float highlight_x = layout->search_result_items.x - layout->bounds.x + highlight_inset;
        float highlight_y =
            layout->search_result_items.y - layout->bounds.y + reach_launcher_scale(input, 5.0f);
        float highlight_width =
            fmaxf(1, layout->search_result_items.width - reach_launcher_scale(input, 12.0f));
        float highlight_height = fmaxf(1, row_height - reach_launcher_scale(input, 10.0f));
        if (input->has_hover)
        {
            reach_rect_f32 hover = {highlight_x,
                                    highlight_y + (float)input->hover_index * row_height,
                                    highlight_width, highlight_height};
            reach_render_group placement = {};
            placement.bounds = hover;
            placement.parent_id = content_id;
            result = reach_ui_feedback_render(out_commands, UINT64_C(0x2900000000060030), hover,
                                              row_selected_radius, theme->accent.fill,
                                              &input->hover_opacity, &placement);
            if (result != REACH_OK)
                return result;
        }

        for (size_t slot = 0; input->rows != nullptr && input->row_results != nullptr &&
                              slot < REACH_LAUNCHER_ROW_CAPACITY;
             ++slot)
        {
            const reach_keyed_row &row = input->rows[slot];
            if (row.lifecycle == REACH_KEYED_ROW_EMPTY)
                continue;
            const reach_launcher_result &row_result = input->row_results[slot];
            float row_x = layout->search_result_items.x - layout->bounds.x;
            float row_y = layout->search_result_items.y - layout->bounds.y + row.y.to;
            float row_width = layout->search_result_items.width;
            int32_t selected = row.lifecycle == REACH_KEYED_ROW_LIVE &&
                               input->row_start + row.index == model->selected_result_index;
            uint64_t row_id = UINT64_C(0x2900000000050000) + slot * 8;
            size_t first = out_commands->count;

            float icon_size = row_icon_size;
            float icon_x = row_x + row_icon_x;
            float icon_y = row_y + row_icon_y;
            uint64_t icon_id = input->row_icon_ids != nullptr ? input->row_icon_ids[slot] : 0;

            if (icon_id != 0)
            {
                command = {};
                command.type = REACH_RENDER_COMMAND_ICON;
                command.rect.x = icon_x;
                command.rect.y = icon_y;
                command.rect.width = icon_size;
                command.rect.height = icon_size;
                command.icon_id = icon_id;
                command.color.a = 1.0f;
                command.radius = 0.0f;
                reach_render_command_buffer_push(out_commands, &command);
            }
            else
            {
                command = {};
                command.type = REACH_RENDER_COMMAND_RECT;
                command.rect.x = icon_x - row_fallback_icon_padding;
                command.rect.y = icon_y - row_fallback_icon_padding;
                command.rect.width = icon_size + row_fallback_icon_padding * 2.0f;
                command.rect.height = icon_size + row_fallback_icon_padding * 2.0f;
                command.color = theme->surface.item;
                command.radius = row_fallback_icon_radius;
                reach_render_command_buffer_push(out_commands, &command);

                command = {};
                command.type = REACH_RENDER_COMMAND_VECTOR_ICON;
                command.rect.x = icon_x;
                command.rect.y = icon_y;
                command.rect.width = icon_size;
                command.rect.height = icon_size;
                command.color = theme->text.secondary;
                command.icon_id = reach_launcher_fallback_icon(row_result.visual_kind);
                reach_render_command_buffer_push(out_commands, &command);
            }

            command = {};
            command.type = REACH_RENDER_COMMAND_TEXT;
            command.rect.x = row_x + row_text_x;
            command.rect.y = row_y + row_title_y;
            command.rect.width = row_width - row_text_x - row_text_right_padding;
            command.rect.height = row_title_height;
            command.color = selected ? theme->text.primary : theme->text.primary;
            command.text_size = row_title_size;
            command.text_weight = REACH_TEXT_WEIGHT_SEMIBOLD;
            command.text_alignment = input->text_alignment_leading;
            command.text_ellipsis = 1;
            reach_copy_utf16(command.text, 260, row_result.title);
            reach_motion offset = reach_motion_affine(&row.y, 1, -row.y.to);
            if (input->row_selected != nullptr && input->row_selected[slot].generation != 0)
            {
                reach_render_group title = {};
                title.id = row_id + 6;
                title.parent_id = content_id;
                if (!reach_render_retained_command_bounds(&command, &title.bounds))
                    return REACH_INVALID_ARGUMENT;
                title.opacity = row.opacity;
                title.y = offset;
                reach_ui_color_feedback_apply(&title, theme->text.primary, theme->text.primary,
                                              &input->row_selected[slot]);
                command.color = {1.0f, 1.0f, 1.0f, 1.0f};
                result = reach_render_retain_commands(out_commands, first, row_id + 1, content_id,
                                                      &row.opacity, &offset);
                if (result == REACH_OK)
                    result = reach_render_command_buffer_begin_group(out_commands, &title);
                if (result == REACH_OK)
                    result = reach_render_command_buffer_push(out_commands, &command);
                reach_render_command_buffer_end_group(out_commands);
                if (result != REACH_OK)
                    return result;
                first = out_commands->count;
            }
            else
                reach_render_command_buffer_push(out_commands, &command);

            command = {};
            command.type = REACH_RENDER_COMMAND_TEXT;
            command.rect.x = row_x + row_text_x;
            command.rect.y = row_y + row_path_y;
            command.rect.width = row_width - row_text_x - row_text_right_padding;
            command.rect.height = row_path_height;
            command.color = theme->text.secondary;
            command.text_size = row_path_size;
            command.text_alignment = input->text_alignment_leading;
            command.text_ellipsis = 1;
            reach_copy_utf16(command.text, 260, row_result.subtitle);
            reach_render_command_buffer_push(out_commands, &command);
            result = reach_render_retain_commands(out_commands, first, row_id + 7, content_id,
                                                  &row.opacity, &offset);
            if (result != REACH_OK)
                return result;
        }

        if (input->has_press)
        {
            reach_rect_f32 press = {highlight_x,
                                    highlight_y + (float)input->press_index * row_height,
                                    highlight_width, highlight_height};
            reach_render_group placement = {};
            placement.bounds = press;
            placement.parent_id = content_id;
            result = reach_ui_feedback_render(out_commands, UINT64_C(0x2900000000060031), press,
                                              row_selected_radius, theme->pressed_overlay,
                                              &input->press_feedback, &placement);
            if (result != REACH_OK)
                return result;
        }

        if (error_row_visible)
        {
            size_t first = out_commands->count;
            float row_x = layout->search_result_items.x - layout->bounds.x;
            float row_y = layout->search_result_items.y - layout->bounds.y;
            float row_width = layout->search_result_items.width;

            command = {};
            command.type = REACH_RENDER_COMMAND_TEXT;
            command.rect.x = row_x;
            command.rect.y = row_y + row_title_y;
            command.rect.width = row_width;
            command.rect.height = row_title_height;
            command.color = theme->text.primary;
            command.text_size = row_title_size;
            command.text_weight = REACH_TEXT_WEIGHT_SEMIBOLD;
            command.text_alignment = REACH_TEXT_ALIGNMENT_CENTER;
            command.text_ellipsis = 1;
            reach_copy_utf16(command.text, 260, (const uint16_t *)L"Search is unavailable");
            reach_render_command_buffer_push(out_commands, &command);

            command = {};
            command.type = REACH_RENDER_COMMAND_TEXT;
            command.rect.x = row_x;
            command.rect.y = row_y + row_path_y;
            command.rect.width = row_width;
            command.rect.height = row_path_height;
            command.color = theme->text.secondary;
            command.text_size = row_path_size;
            command.text_alignment = REACH_TEXT_ALIGNMENT_CENTER;
            command.text_ellipsis = 1;
            reach_copy_utf16(command.text, 260,
                             (const uint16_t *)L"Could not connect to retriever. Is it installed?");
            reach_render_command_buffer_push(out_commands, &command);
            result = retain(first, UINT64_C(0x2900000000060010));
            if (result != REACH_OK)
                return result;
        }
    }

    return REACH_OK;
}

reach_result reach_launcher_append_render_commands(reach_launcher *launcher,
                                                   const reach_launcher_render_context *ctx,
                                                   reach_render_command_buffer *out_commands)
{
    if (launcher == nullptr || ctx == nullptr || ctx->theme == nullptr || ctx->layout == nullptr ||
        out_commands == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }

    reach_launcher_set_retained_supported(launcher, ctx->retained_supported);
    reach_launcher_state *state = reach_launcher_state_mut(launcher);

    const size_t icon_overscan_rows = 4;
    size_t icon_start = reach_launcher_result_scroll_offset_state(state);
    icon_start = icon_start > icon_overscan_rows ? icon_start - icon_overscan_rows : 0;
    size_t icon_end = reach_launcher_result_scroll_offset_state(state) +
                      REACH_SEARCH_VISIBLE_RESULTS + icon_overscan_rows;

    for (size_t index = icon_start;
         index < icon_end && index < state->model.result_count && index < REACH_SEARCH_MAX_RESULTS;
         ++index)
    {
        const uint16_t *path = state->model.results[index].icon_path;
        if (path[0] != 0)
        {
            (void)reach_icon_service_get(reach_launcher_icons(launcher), path, 32);
        }
    }

    reach_launcher_render_input input = {};
    input.theme = ctx->theme;
    input.model = &state->model;
    input.layout = ctx->layout;
    reach_launcher_fill_row_render_input(launcher, &input);
    uint64_t row_icon_ids[REACH_LAUNCHER_ROW_CAPACITY] = {};
    for (size_t slot = 0; slot < REACH_LAUNCHER_ROW_CAPACITY; ++slot)
    {
        const uint16_t *path = input.row_results[slot].icon_path;
        if (input.rows[slot].lifecycle != REACH_KEYED_ROW_EMPTY && path[0] != 0)
            row_icon_ids[slot] = reach_icon_service_get(reach_launcher_icons(launcher), path, 32);
    }
    input.row_icon_ids = row_icon_ids;
    input.dpi_scale = ctx->dpi_scale;
    input.text_alignment_leading = REACH_TEXT_ALIGNMENT_LEADING;
    input.caret_index = state->launcher_text_edit.caret;
    input.caret_visible = state->launcher_caret_visible;
    input.caret_retained = ctx->retained_supported && state->model.open;
    input.caret_opacity = reach_launcher_caret_opacity(launcher);
    reach_text_edit_selection_range(&state->launcher_text_edit, &input.selection_start,
                                    &input.selection_end);
    input.body_height = reach_launcher_body_height_motion(launcher);
    input.results_opacity = reach_launcher_results_opacity_motion(launcher);
    input.text_measure = ctx->text_measure;
    input.suggestion = reach_launcher_suggestion(launcher);
    input.completion_visible = reach_launcher_completion_visible(launcher);
    input.completion_replaces_query = reach_launcher_completion_replaces_query(launcher);
    input.suggestion_elevates = reach_launcher_suggestion_elevates(launcher);
    if (input.suggestion != nullptr)
    {
        const uint16_t *icon = input.suggestion->icon_ref[0] != 0 ? input.suggestion->icon_ref
                                                                  : input.suggestion->path;
        input.suggestion_icon_id =
            icon[0] != 0 ? reach_icon_service_get(reach_launcher_icons(launcher), icon, 32) : 0;
    }

    return reach_launcher_build_render_commands(&input, out_commands);
}
