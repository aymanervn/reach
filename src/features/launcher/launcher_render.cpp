#include "launcher_internal.h"

#include "launcher_common.h"

#include "reach/core/typography.h"
#include "reach/features/common/ui_controls.h"

#include <math.h>
#include <stdio.h>
#include "reach/core/metrics.h"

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

static float reach_launcher_scale(const reach_launcher_render_input *input, float value)
{
    float scale = input != nullptr && input->dpi_scale > 0.0f ? input->dpi_scale : 1.0f;
    return value * scale;
}

static int32_t reach_launcher_query_overflows_slot(const reach_launcher_render_input *input)
{
    float size = reach_launcher_scale(input, REACH_TEXT_SIZE_LARGE);
    float inner = input->layout->search_text_input.width - size * REACH_TEXTBOX_INSET_RATIO * 2.0f;
    return input->model->query[0] != 0 && input->query_width > inner;
}

static float reach_launcher_key_cap_width(const reach_launcher_render_input *input,
                                          const uint16_t *label, float label_size)
{
    float scale = input->dpi_scale > 0.0f ? input->dpi_scale : 1.0f;
    float text_w =
        ceilf(reach_launcher_text_width(input->text_cache, &input->text_measure, label,
                                        label_size * scale, REACH_TEXT_WEIGHT_DEMIBOLD, 0.58f));
    float width = text_w + 10.0f * scale;
    float min_w = 18.0f * scale;
    return width > min_w ? width : min_w;
}

static const float reach_launcher_icon_cap_width_dp = 22.0f;
static const float reach_launcher_key_cap_icon_dp = REACH_TEXT_SIZE_XSMALL;

static float reach_launcher_icon_key_cap_width(const reach_launcher_render_input *input)
{
    return reach_launcher_scale(input, reach_launcher_icon_cap_width_dp);
}

static float reach_launcher_combo_icon_key_cap_width(const reach_launcher_render_input *input,
                                                     const uint16_t *prefix, float label_size)
{
    float scale = input->dpi_scale > 0.0f ? input->dpi_scale : 1.0f;
    float text_w =
        ceilf(reach_launcher_text_width(input->text_cache, &input->text_measure, prefix,
                                        label_size * scale, REACH_TEXT_WEIGHT_DEMIBOLD, 0.58f));
    return (10.0f + 4.0f + reach_launcher_key_cap_icon_dp) * scale + text_w;
}

struct reach_launcher_completion_hint
{
    float cap_x;
    float cap_width;
    float caption_x;
    float caption_width;
};

static const uint16_t *const reach_launcher_completion_caption = (const uint16_t *)u"complete";

static reach_launcher_completion_hint
reach_launcher_completion_hint_at(const reach_launcher_render_input *input)
{
    reach_launcher_completion_hint hint = {};
    hint.cap_width = reach_launcher_icon_key_cap_width(input);
    hint.caption_width = ceilf(reach_launcher_text_width(
        input->text_cache, &input->text_measure, reach_launcher_completion_caption,
        reach_launcher_scale(input, REACH_TEXT_SIZE_SMALL), REACH_TEXT_WEIGHT_NORMAL, 0.55f));
    hint.caption_x =
        input->layout->bounds.width - reach_launcher_scale(input, 22.0f) - hint.caption_width;
    hint.cap_x = hint.caption_x - reach_launcher_scale(input, 6.0f) - hint.cap_width;
    return hint;
}

static float reach_launcher_text_input_width(const reach_launcher_render_input *input)
{
    const reach_launcher_layout *layout = input->layout;
    float width = layout->search_text_input.width;
    if (reach_launcher_query_overflows_slot(input))
        width = layout->search_suggestion_icon.x + layout->search_suggestion_icon.width -
                layout->search_text_input.x;
    if (input->completion_visible)
    {
        float hint_left = reach_launcher_completion_hint_at(input).cap_x -
                          reach_launcher_scale(input, 8.0f) + layout->bounds.x;
        width = fminf(width, fmaxf(0.0f, hint_left - layout->search_text_input.x));
    }
    return width;
}

static void reach_launcher_push_key_cap(const reach_launcher_render_input *input,
                                        reach_render_command_buffer *commands, float x,
                                        float center_y, const uint16_t *label, float cap_width,
                                        float label_size)
{
    float scale = input->dpi_scale > 0.0f ? input->dpi_scale : 1.0f;
    float height = 18.0f * scale;
    reach_rect_f32 rect = {x, center_y - height * 0.5f, cap_width, height};

    reach_render_command bg = {};
    bg.type = REACH_RENDER_COMMAND_RECT;
    bg.rect = rect;
    bg.radius = height * 0.5f;
    bg.color = input->theme->fill.secondary;
    reach_render_command_buffer_push(commands, &bg);

    reach_render_command text = {};
    text.type = REACH_RENDER_COMMAND_TEXT;
    text.rect = rect;
    text.color = input->theme->text.primary;
    text.text_size = label_size * scale;
    text.text_weight = REACH_TEXT_WEIGHT_DEMIBOLD;
    text.text_alignment = REACH_TEXT_ALIGNMENT_CENTER;
    reach_copy_utf16(text.text, 260, label);
    reach_render_command_buffer_push(commands, &text);
}

static void reach_launcher_push_icon_key_cap(const reach_launcher_render_input *input,
                                             reach_render_command_buffer *commands, float x,
                                             float center_y, uint32_t icon_id, float cap_width)
{
    float scale = input->dpi_scale > 0.0f ? input->dpi_scale : 1.0f;
    float height = 18.0f * scale;
    reach_rect_f32 rect = {x, center_y - height * 0.5f, cap_width, height};

    reach_render_command bg = {};
    bg.type = REACH_RENDER_COMMAND_RECT;
    bg.rect = rect;
    bg.radius = height * 0.5f;
    bg.color = input->theme->fill.secondary;
    reach_render_command_buffer_push(commands, &bg);

    float glyph = reach_launcher_key_cap_icon_dp * scale;
    reach_render_command icon = {};
    icon.type = REACH_RENDER_COMMAND_VECTOR_ICON;
    icon.rect = {rect.x + (rect.width - glyph) * 0.5f, rect.y + (rect.height - glyph) * 0.5f, glyph,
                 glyph};
    icon.icon_id = icon_id;
    icon.color = input->theme->text.primary;
    reach_render_command_buffer_push(commands, &icon);
}

static void reach_launcher_push_combo_icon_key_cap(const reach_launcher_render_input *input,
                                                   reach_render_command_buffer *commands, float x,
                                                   float center_y, const uint16_t *prefix,
                                                   uint32_t icon_id, float cap_width,
                                                   float label_size)
{
    float scale = input->dpi_scale > 0.0f ? input->dpi_scale : 1.0f;
    float height = 18.0f * scale;
    reach_rect_f32 rect = {x, center_y - height * 0.5f, cap_width, height};

    reach_render_command bg = {};
    bg.type = REACH_RENDER_COMMAND_RECT;
    bg.rect = rect;
    bg.radius = height * 0.5f;
    bg.color = input->theme->fill.secondary;
    reach_render_command_buffer_push(commands, &bg);

    float pad = 5.0f * scale;
    float glyph = reach_launcher_key_cap_icon_dp * scale;
    float gap = 4.0f * scale;
    float text_w = fmaxf(0.0f, rect.width - pad * 2.0f - glyph - gap);

    reach_render_command text = {};
    text.type = REACH_RENDER_COMMAND_TEXT;
    text.rect = {rect.x + pad, rect.y, text_w, rect.height};
    text.color = input->theme->text.primary;
    text.text_size = label_size * scale;
    text.text_weight = REACH_TEXT_WEIGHT_DEMIBOLD;
    text.text_alignment = REACH_TEXT_ALIGNMENT_LEADING;
    reach_copy_utf16(text.text, 260, prefix);
    reach_render_command_buffer_push(commands, &text);

    reach_render_command icon = {};
    icon.type = REACH_RENDER_COMMAND_VECTOR_ICON;
    icon.rect = {rect.x + rect.width - pad - glyph, rect.y + (rect.height - glyph) * 0.5f, glyph,
                 glyph};
    icon.icon_id = icon_id;
    icon.color = input->theme->text.primary;
    reach_render_command_buffer_push(commands, &icon);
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
        (const uint16_t *)(input->suggestion_elevates ? u"- Launch as admin" : u"- Launch");
    float size = reach_launcher_scale(input, REACH_TEXT_SIZE_LARGE);
    auto measure = [&](const uint16_t *text)
    {
        return reach_text_width_or_estimate(&input->text_measure, text, size,
                                            REACH_TEXT_WEIGHT_NORMAL, 0.6f);
    };
    float label_width_cached =
        ceilf(reach_launcher_text_width(input->text_cache, &input->text_measure, label, size,
                                        REACH_TEXT_WEIGHT_NORMAL, 0.6f)) +
        1.0f;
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
        x += input->query_width + (prefix ? 0.0f : reach_launcher_scale(input, 8.0f));
    float name_width = name[0] != 0 ? ceilf(measure(name)) + 1.0f : 0.0f;
    float label_gap = name[0] != 0 ? size * 0.4f : 0.0f;
    float label_width = label_width_cached;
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
    command.radius = reach_launcher_scale(input, REACH_RADIUS_SMALL);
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

static const uint64_t reach_launcher_row_group_ids = 16;
static const float reach_launcher_layout_x_dp = 12.0f;
static const float reach_launcher_layout_width_dp = 54.0f;
static const float reach_launcher_layout_height_dp = 34.0f;
static const float reach_launcher_layout_radius_dp = 5.0f;
static const float reach_launcher_layout_icon_dp = 12.0f;
static const float reach_launcher_layout_small_icon_dp = 9.0f;
static const float reach_launcher_layout_text_x_dp = 80.0f;
static const int32_t reach_launcher_layout_unit = 1000;

static void reach_launcher_push_layout(const reach_launcher_render_input *input,
                                       const reach_launcher_layout_result *layout,
                                       const uint64_t *icon_ids, float x, float y,
                                       reach_render_command_buffer *out)
{
    const float width = reach_launcher_scale(input, reach_launcher_layout_width_dp);
    const float height = reach_launcher_scale(input, reach_launcher_layout_height_dp);
    const float half_gap = roundf(fmaxf(1.0f, reach_launcher_scale(input, 1.0f)));
    const reach_rect_i32 unit = {0, 0, reach_launcher_layout_unit, reach_launcher_layout_unit};
    for (size_t spot = 0; spot < reach_snap_layout_spot_count(&layout->shape); ++spot)
    {
        reach_rect_i32 area = {};
        if (reach_snap_layout_spot_rect(&layout->shape, unit, spot, &area) != REACH_OK)
        {
            continue;
        }
        const float left = x + width * (float)area.left / (float)unit.right +
                           (area.left > unit.left ? half_gap : 0.0f);
        const float top = y + height * (float)area.top / (float)unit.bottom +
                          (area.top > unit.top ? half_gap : 0.0f);
        const float right = x + width * (float)area.right / (float)unit.right -
                            (area.right < unit.right ? half_gap : 0.0f);
        const float bottom = y + height * (float)area.bottom / (float)unit.bottom -
                             (area.bottom < unit.bottom ? half_gap : 0.0f);
        reach_render_command command = {};
        command.type = REACH_RENDER_COMMAND_RECT;
        command.rect = {left, top, fmaxf(0.0f, right - left), fmaxf(0.0f, bottom - top)};
        command.color = input->theme->surface.well;
        command.radius = reach_launcher_scale(input, reach_launcher_layout_radius_dp);
        reach_render_command_buffer_push(out, &command);
        if (icon_ids == nullptr || icon_ids[spot] == 0)
        {
            continue;
        }
        const int32_t whole = reach_rect_i32_height(area) == reach_launcher_layout_unit;
        const float size = reach_launcher_scale(input, whole ? reach_launcher_layout_icon_dp
                                                             : reach_launcher_layout_small_icon_dp);
        command = {};
        command.type = REACH_RENDER_COMMAND_ICON;
        command.rect = {(left + right - size) * 0.5f, (top + bottom - size) * 0.5f, size, size};
        command.icon_id = icon_ids[spot];
        command.color.a = 1.0f;
        reach_render_command_buffer_push(out, &command);
    }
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
    float border_thickness = reach_border_thickness(input->dpi_scale);
    float highlight_inset = reach_launcher_scale(input, 6.0f);
    float row_selected_radius = reach_nested_radius(
        launcher_radius, border_thickness + highlight_inset, REACH_RADIUS_MIN * input->dpi_scale);
    float row_icon_size = reach_launcher_scale(input, 27.0f);
    float row_icon_x = reach_launcher_scale(input, 16.0f);
    float row_content_height = reach_launcher_scale(input, REACH_LAUNCHER_ROW_HEIGHT_DP);
    float row_icon_y = (row_content_height - row_icon_size) * 0.5f;
    float row_fallback_icon_padding = reach_launcher_scale(input, 2.0f);
    float row_fallback_icon_radius = reach_launcher_scale(input, REACH_RADIUS_SMALL);
    float row_text_x = reach_launcher_scale(input, 57.0f);
    float row_text_right_padding = reach_launcher_scale(input, 16.0f);
    float row_title_height = reach_launcher_scale(input, 24.0f);
    float row_path_height = reach_launcher_scale(input, 20.0f);
    float row_text_overlap = reach_launcher_scale(input, 2.0f);
    float row_title_y =
        (row_content_height - row_title_height - row_path_height + row_text_overlap) * 0.5f;
    float row_title_size = reach_launcher_scale(input, REACH_TEXT_SIZE_MEDIUM);
    float row_path_y = row_title_y + row_title_height - row_text_overlap;
    float row_path_size = reach_launcher_scale(input, REACH_TEXT_SIZE_SMALL);
    int32_t message_row_visible = reach_launcher_message_row_visible(model);
    int32_t rows_held = 0;
    for (size_t slot = 0; input->rows != nullptr && slot < REACH_LAUNCHER_ROW_CAPACITY; ++slot)
        rows_held |= input->rows[slot].lifecycle != REACH_KEYED_ROW_EMPTY;
    int32_t results_attached = model->result_count > 0 || message_row_visible || rows_held ? 1 : 0;
    auto bounds = reach_launcher_body_motion(layout, &input->body_height);
    reach_result result = reach_ui_motion_background_render_stable_vertical(
        out_commands, &bounds, launcher_radius, border_thickness, theme->surface.base,
        theme->border, &theme->shadow, input->dpi_scale, UINT64_C(0x2900000000040000), 0,
        theme->glass, layout->search_box.height);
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
        command.text_size = reach_launcher_scale(input, REACH_TEXT_SIZE_LARGE);
        command.text_weight = REACH_TEXT_WEIGHT_NORMAL;
        command.text_alignment = input->text_alignment_leading;
        command.text_color = theme->text.primary;
        command.placeholder_color = theme->text.secondary;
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
            reach_copy_utf16(command.placeholder, 128, (const uint16_t *)u"Search for anything");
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
    command.color = theme->text.secondary;
    reach_render_command_buffer_push(out_commands, &command);

    reach_launcher_push_completion(input, out_commands);
    if (input->completion_visible)
    {
        reach_launcher_completion_hint hint = reach_launcher_completion_hint_at(input);
        float center_y =
            (layout->search_box.y - layout->bounds.y) + layout->search_box.height * 0.5f;
        float caption_h = reach_launcher_scale(input, 18.0f);
        reach_launcher_push_icon_key_cap(input, out_commands, hint.cap_x, center_y,
                                         REACH_VECTOR_ICON_TAB, hint.cap_width);
        command = {};
        command.type = REACH_RENDER_COMMAND_TEXT;
        command.rect = {hint.caption_x, center_y - caption_h * 0.5f, hint.caption_width, caption_h};
        command.color = theme->text.secondary;
        command.text_size = reach_launcher_scale(input, REACH_TEXT_SIZE_SMALL);
        command.text_weight = REACH_TEXT_WEIGHT_NORMAL;
        command.text_alignment = REACH_TEXT_ALIGNMENT_LEADING;
        reach_copy_utf16(command.text, 260, reach_launcher_completion_caption);
        reach_render_command_buffer_push(out_commands, &command);
    }
    else if (input->suggestion != nullptr && input->suggestion_icon_id != 0 &&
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
        float minimum_height = 0.0f, maximum_height = 0.0f;
        float envelope_height = layout->bounds.height;
        if (reach_motion_range(&bounds.height, &minimum_height, &maximum_height) == REACH_OK &&
            maximum_height > envelope_height)
            envelope_height = maximum_height;
        reach_render_group interior = {};
        interior.id = UINT64_C(0x2900000000040012);
        interior.bounds = {0.0f, 0.0f, layout->bounds.width, envelope_height};
        interior.clip = interior.bounds;
        interior.has_clip = 1;
        interior.clip_radius = reach_nested_radius(launcher_radius, border_thickness,
                                                   REACH_RADIUS_MIN * input->dpi_scale);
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
        results_clip.y = layout->category_bar.height > 0.0f
                             ? layout->search_result_items.y - layout->bounds.y
                             : layout->search_results.y - layout->bounds.y;
        results_clip.width = layout->bounds.width;
        float clip_bottom =
            layout->footer.height > 0.0f ? (layout->footer.y - layout->bounds.y) : envelope_height;
        results_clip.height = fmaxf(1, clip_bottom - results_clip.y);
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
                border_thickness, layout->search_results.y - layout->bounds.y,
                layout->bounds.width - border_thickness * 2.0f);
            result = reach_ui_separator_render(out_commands, line, reach_ui_separator_color(theme));
            if (result == REACH_OK)
                result =
                    reach_render_retain_commands(out_commands, first, UINT64_C(0x2900000000060040),
                                                 interior.id, &opacity, &stationary);
            if (result != REACH_OK)
                return result;
        }

        if (layout->category_bar.height > 0.0f)
        {
            size_t first = out_commands->count;
            float label_height = reach_launcher_scale(input, 18.0f);
            for (size_t category = 0; category < REACH_SEARCH_CATEGORY_COUNT; ++category)
            {
                reach_rect_f32 pill = layout->category_pills[category];
                if (pill.width <= 0.0f || pill.height <= 0.0f)
                    continue;
                pill.x -= layout->bounds.x;
                pill.y -= layout->bounds.y;
                int32_t selected = (size_t)model->category == category;
                command = {};
                command.type = REACH_RENDER_COMMAND_RECT;
                command.rect = reach_render_pixel_aligned_rect(pill);
                command.color = selected ? theme->accent.fill : theme->fill.secondary;
                command.radius = command.rect.height * 0.5f;
                reach_render_command_buffer_push(out_commands, &command);

                command = {};
                command.type = REACH_RENDER_COMMAND_TEXT;
                command.rect = {pill.x, pill.y + (pill.height - label_height) * 0.5f, pill.width,
                                label_height};
                command.color = selected ? theme->text.primary : theme->text.secondary;
                command.text_size = reach_launcher_scale(input, REACH_TEXT_SIZE_SMALL);
                command.text_weight = REACH_TEXT_WEIGHT_NORMAL;
                command.text_alignment = REACH_TEXT_ALIGNMENT_CENTER;
                reach_copy_utf16(command.text, 260, reach_launcher_category_label(category));
                reach_render_command_buffer_push(out_commands, &command);
            }
            if (out_commands->count > first)
            {
                result =
                    reach_render_retain_commands(out_commands, first, UINT64_C(0x2900000000070000),
                                                 interior.id, &opacity, &stationary);
                if (result != REACH_OK)
                    return result;
            }
            if (input->has_category_press &&
                layout->category_pills[input->press_category].width > 0.0f)
            {
                reach_rect_f32 pressed = reach_render_pixel_aligned_rect(
                    {layout->category_pills[input->press_category].x - layout->bounds.x,
                     layout->category_pills[input->press_category].y - layout->bounds.y,
                     layout->category_pills[input->press_category].width,
                     layout->category_pills[input->press_category].height});
                reach_render_group placement = {};
                placement.bounds = pressed;
                placement.parent_id = interior.id;
                result = reach_ui_feedback_render(
                    out_commands, UINT64_C(0x2900000000070100), pressed, pressed.height * 0.5f,
                    theme->pressed_overlay, &input->press_feedback, &placement);
                if (result != REACH_OK)
                    return result;
            }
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
            result = reach_render_push_rect_motion(out_commands, &pill, &input->selection,
                                                   row_selected_radius, theme->accent.selection);
            if (result != REACH_OK)
                return result;
        }

        float highlight_x = layout->search_result_items.x - layout->bounds.x + highlight_inset;
        float highlight_y =
            layout->search_result_items.y - layout->bounds.y + reach_launcher_scale(input, 5.0f);
        float highlight_width =
            fmaxf(1, layout->search_result_items.width - reach_launcher_scale(input, 12.0f));
        float highlight_height = fmaxf(1, row_height - reach_launcher_scale(input, 10.0f));
        if (input->has_hover && input->hover_index < model->result_count)
        {
            reach_rect_f32 hover = {
                highlight_x,
                highlight_y + reach_launcher_scale(input, model->results[input->hover_index].y_dp),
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
            uint64_t row_id = UINT64_C(0x2900000000050000) + slot * reach_launcher_row_group_ids;
            size_t first = out_commands->count;

            float icon_size = row_icon_size;
            float icon_x = row_x + row_icon_x;
            float icon_y = row_y + row_icon_y;
            uint64_t icon_id = input->row_icon_ids != nullptr ? input->row_icon_ids[slot] : 0;
            const int32_t layout_row = row_result.action == REACH_LAUNCHER_RESULT_OPEN_LAYOUT;
            const float text_x = layout_row
                                     ? reach_launcher_scale(input, reach_launcher_layout_text_x_dp)
                                     : row_text_x;

            if (layout_row)
            {
                reach_launcher_push_layout(
                    input, &row_result.payload.layout,
                    input->row_spot_icon_ids != nullptr ? input->row_spot_icon_ids[slot] : nullptr,
                    row_x + reach_launcher_scale(input, reach_launcher_layout_x_dp),
                    row_y + (row_content_height -
                             reach_launcher_scale(input, reach_launcher_layout_height_dp)) *
                                0.5f,
                    out_commands);
            }
            else if (icon_id != 0)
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

            float text_right_edge = row_x + row_width - row_text_right_padding;
            float open_cap_width = 0.0f;
            float open_caption_width = 0.0f;
            float open_gap = reach_launcher_scale(input, 6.0f);
            float open_cap_x = 0.0f;
            float open_caption_x = 0.0f;
            if (selected && input->has_selection)
            {
                const uint16_t *open_label = (const uint16_t *)u"Open";
                open_cap_width = reach_launcher_icon_key_cap_width(input);
                open_caption_width = ceilf(
                    reach_launcher_text_width(input->text_cache, &input->text_measure, open_label,
                                              reach_launcher_scale(input, REACH_TEXT_SIZE_SMALL),
                                              REACH_TEXT_WEIGHT_NORMAL, 0.55f));
                float panel_right_inset = layout->bounds.width - reach_launcher_scale(input, 24.0f);
                float max_right = row_x + row_width - reach_launcher_scale(input, 12.0f);
                float hint_right = panel_right_inset < max_right ? panel_right_inset : max_right;
                open_cap_x = hint_right - open_cap_width;
                open_caption_x = open_cap_x - open_gap - open_caption_width;
                text_right_edge = open_caption_x - reach_launcher_scale(input, 12.0f);
            }
            float row_text_width = fmaxf(0.0f, text_right_edge - (row_x + text_x));

            int32_t title_weight = row_result.group == REACH_LAUNCHER_GROUP_BEST_MATCH
                                       ? REACH_TEXT_WEIGHT_DEMIBOLD
                                       : REACH_TEXT_WEIGHT_NORMAL;
            command = {};
            command.type = REACH_RENDER_COMMAND_TEXT;
            command.rect.x = row_x + text_x;
            command.rect.y = row_y + row_title_y;
            command.rect.width = row_text_width;
            command.rect.height = row_title_height;
            command.color = theme->text.primary;
            command.text_size = row_title_size;
            command.text_weight = title_weight;
            command.text_alignment = input->text_alignment_leading;
            command.text_ellipsis = 1;
            reach_copy_utf16(command.text, 260, row_result.title);
            reach_motion offset = reach_motion_affine(&row.y, 1, -row.y.to);
            reach_render_command_buffer_push(out_commands, &command);

            command = {};
            command.type = REACH_RENDER_COMMAND_TEXT;
            command.rect.x = row_x + text_x;
            command.rect.y = row_y + row_path_y;
            command.rect.width = row_text_width;
            command.rect.height = row_path_height;
            command.color = theme->text.secondary;
            command.text_size = row_path_size;
            command.text_alignment = input->text_alignment_leading;
            command.text_ellipsis = 1;
            const uint16_t *subtitle_text = input->show_full_paths && row_result.full_path[0] != 0
                                                ? row_result.full_path
                                                : row_result.subtitle;
            reach_copy_utf16(command.text, 260, subtitle_text);
            reach_render_command_buffer_push(out_commands, &command);

            if (selected && input->has_selection && open_cap_width > 0.0f)
            {
                float center_y = row_y + row_content_height * 0.5f;
                float caption_height = reach_launcher_scale(input, 18.0f);
                command = {};
                command.type = REACH_RENDER_COMMAND_TEXT;
                command.rect = {open_caption_x, center_y - caption_height * 0.5f,
                                open_caption_width, caption_height};
                command.color = theme->text.primary;
                command.text_size = reach_launcher_scale(input, REACH_TEXT_SIZE_SMALL);
                command.text_weight = REACH_TEXT_WEIGHT_NORMAL;
                command.text_alignment = REACH_TEXT_ALIGNMENT_LEADING;
                reach_copy_utf16(command.text, 260, (const uint16_t *)u"Open");
                reach_render_command_buffer_push(out_commands, &command);
                reach_launcher_push_icon_key_cap(input, out_commands, open_cap_x, center_y,
                                                 REACH_VECTOR_ICON_RETURN, open_cap_width);
            }
            result = reach_render_retain_commands(out_commands, first, row_id + 7, content_id,
                                                  &row.opacity, &offset);
            if (result != REACH_OK)
                return result;
        }

        if (input->has_press && input->press_index < model->result_count)
        {
            reach_rect_f32 press = {
                highlight_x,
                highlight_y + reach_launcher_scale(input, model->results[input->press_index].y_dp),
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

        if (model->result_count > 0)
        {
            size_t first = out_commands->count;
            static const char *const group_names[REACH_LAUNCHER_GROUP_COUNT] = {"BEST MATCH",
                                                                                "APPS", "FILES"};
            float items_x = layout->search_result_items.x - layout->bounds.x;
            float items_y = layout->search_result_items.y - layout->bounds.y;
            float header_x = items_x + reach_launcher_scale(input, 22.0f);
            float header_width =
                fmaxf(0.0f, layout->search_result_items.width - reach_launcher_scale(input, 44.0f));
            float header_text_offset_y = reach_launcher_scale(input, 6.0f);
            float header_text_height = reach_launcher_scale(input, 18.0f);
            float header_text_size = reach_launcher_scale(input, REACH_TEXT_SIZE_XSMALL);
            for (size_t g = 0; g < REACH_LAUNCHER_GROUP_COUNT; ++g)
            {
                const reach_launcher_group_info &group = model->groups[g];
                if (!group.present)
                    continue;
                uint16_t header_label[64] = {};
                if (group.match_count > 0)
                    (void)reach_format_utf16(
                        header_label, sizeof(header_label) / sizeof(header_label[0]), "%s · %zu%s",
                        group_names[g], group.match_count, group.match_count_open ? "+" : "");
                else
                    (void)reach_copy_ascii_to_utf16(header_label,
                                                    sizeof(header_label) / sizeof(header_label[0]),
                                                    group_names[g]);
                command = {};
                command.type = REACH_RENDER_COMMAND_TEXT;
                command.rect = {header_x,
                                items_y + reach_launcher_scale(input, group.header_y_dp) +
                                    header_text_offset_y,
                                header_width, header_text_height};
                command.color = theme->text.secondary;
                command.text_size = header_text_size;
                command.text_weight = REACH_TEXT_WEIGHT_DEMIBOLD;
                command.text_alignment = input->text_alignment_leading;
                command.text_ellipsis = 1;
                reach_copy_utf16(command.text, 260, header_label);
                reach_render_command_buffer_push(out_commands, &command);
            }
            if (out_commands->count > first)
            {
                result =
                    reach_render_retain_commands(out_commands, first, UINT64_C(0x2900000000060050),
                                                 content_id, &opacity, &stationary);
                if (result != REACH_OK)
                    return result;
            }
        }
        if (model->result_count > 0 && layout->footer.height > 0.0f)
        {
            size_t first = out_commands->count;
            float footer_y = layout->footer.y - layout->bounds.y;
            float footer_content_h = reach_launcher_scale(input, REACH_LAUNCHER_FOOTER_HEIGHT_DP);
            float center_y = footer_y + footer_content_h * 0.5f;
            float gap = reach_launcher_scale(input, 6.0f);
            float item_gap = reach_launcher_scale(input, 18.0f);
            float caption_h = reach_launcher_scale(input, 18.0f);
            float caption_size = reach_launcher_scale(input, REACH_TEXT_SIZE_SMALL);

            reach_rect_f32 line = reach_ui_horizontal_separator_bounds(
                border_thickness, footer_y, layout->bounds.width - border_thickness * 2.0f);
            result = reach_ui_separator_render(out_commands, line, reach_ui_separator_color(theme));
            if (result != REACH_OK)
                return result;

            auto push_footer_caption = [&](float &cursor_x, const char16_t *caption)
            {
                const uint16_t *caption_u16 = reinterpret_cast<const uint16_t *>(caption);
                float caption_w = ceilf(
                    reach_launcher_text_width(input->text_cache, &input->text_measure, caption_u16,
                                              caption_size, REACH_TEXT_WEIGHT_NORMAL, 0.55f));
                command = {};
                command.type = REACH_RENDER_COMMAND_TEXT;
                command.rect = {cursor_x, center_y - caption_h * 0.5f, caption_w, caption_h};
                command.color = theme->text.secondary;
                command.text_size = caption_size;
                command.text_weight = REACH_TEXT_WEIGHT_NORMAL;
                command.text_alignment = REACH_TEXT_ALIGNMENT_LEADING;
                reach_copy_utf16(command.text, 260, caption_u16);
                reach_render_command_buffer_push(out_commands, &command);
                cursor_x += caption_w + item_gap;
            };

            auto push_footer_item =
                [&](float &cursor_x, const char16_t *cap, const char16_t *caption)
            {
                const uint16_t *cap_u16 = reinterpret_cast<const uint16_t *>(cap);
                float cap_w = reach_launcher_key_cap_width(input, cap_u16, REACH_TEXT_SIZE_XSMALL);
                reach_launcher_push_key_cap(input, out_commands, cursor_x, center_y, cap_u16, cap_w,
                                            REACH_TEXT_SIZE_XSMALL);
                cursor_x += cap_w + gap;
                push_footer_caption(cursor_x, caption);
            };

            auto push_footer_icon_item =
                [&](float &cursor_x, uint32_t icon_id, const char16_t *caption)
            {
                float cap_w = reach_launcher_icon_key_cap_width(input);
                reach_launcher_push_icon_key_cap(input, out_commands, cursor_x, center_y, icon_id,
                                                 cap_w);
                cursor_x += cap_w + gap;
                push_footer_caption(cursor_x, caption);
            };

            auto push_footer_combo_icon_item = [&](float &cursor_x, const char16_t *prefix,
                                                   uint32_t icon_id, const char16_t *caption)
            {
                const uint16_t *prefix_u16 = reinterpret_cast<const uint16_t *>(prefix);
                float cap_w = reach_launcher_combo_icon_key_cap_width(input, prefix_u16,
                                                                      REACH_TEXT_SIZE_XSMALL);
                reach_launcher_push_combo_icon_key_cap(input, out_commands, cursor_x, center_y,
                                                       prefix_u16, icon_id, cap_w,
                                                       REACH_TEXT_SIZE_XSMALL);
                cursor_x += cap_w + gap;
                push_footer_caption(cursor_x, caption);
            };

            float cursor_x = border_thickness + reach_launcher_scale(input, 22.0f);
            if (model->category == REACH_SEARCH_CATEGORY_LAYOUTS)
            {
                push_footer_item(cursor_x, u"Shift Del", u"Remove");
            }
            else
            {
                push_footer_combo_icon_item(cursor_x, u"Ctrl", REACH_VECTOR_ICON_RETURN,
                                            u"Open folder");
                push_footer_icon_item(cursor_x, REACH_VECTOR_ICON_SHIFT, u"Open as admin");
                push_footer_item(cursor_x, u"Alt", u"Show paths");
            }
            push_footer_combo_icon_item(cursor_x, u"Ctrl", REACH_VECTOR_ICON_TAB, u"Category");

            const uint16_t *esc_u16 = (const uint16_t *)u"Esc";
            const uint16_t *close_u16 = (const uint16_t *)u"Close";
            float esc_w = reach_launcher_key_cap_width(input, esc_u16, REACH_TEXT_SIZE_XSMALL);
            float close_w =
                ceilf(reach_launcher_text_width(input->text_cache, &input->text_measure, close_u16,
                                                caption_size, REACH_TEXT_WEIGHT_NORMAL, 0.55f));
            float right_x =
                layout->bounds.width - border_thickness - reach_launcher_scale(input, 22.0f);
            float close_x = right_x - close_w;
            float esc_x = close_x - gap - esc_w;
            reach_launcher_push_key_cap(input, out_commands, esc_x, center_y, esc_u16, esc_w,
                                        REACH_TEXT_SIZE_XSMALL);
            command = {};
            command.type = REACH_RENDER_COMMAND_TEXT;
            command.rect = {close_x, center_y - caption_h * 0.5f, close_w, caption_h};
            command.color = theme->text.secondary;
            command.text_size = caption_size;
            command.text_weight = REACH_TEXT_WEIGHT_NORMAL;
            command.text_alignment = REACH_TEXT_ALIGNMENT_LEADING;
            reach_copy_utf16(command.text, 260, close_u16);
            reach_render_command_buffer_push(out_commands, &command);

            result = reach_render_retain_commands(out_commands, first, UINT64_C(0x2900000000060060),
                                                  interior.id, &opacity, &stationary);
            if (result != REACH_OK)
                return result;
        }

        if (message_row_visible)
        {
            uint16_t empty_detail[96] = {};
            const size_t empty_detail_capacity = sizeof(empty_detail) / sizeof(empty_detail[0]);
            (void)reach_copy_utf16(empty_detail, empty_detail_capacity,
                                   (const uint16_t *)u"Nothing in ");
            (void)reach_append_utf16(empty_detail, empty_detail_capacity,
                                     reach_launcher_category_label((size_t)model->category));
            (void)reach_append_utf16(empty_detail, empty_detail_capacity,
                                     (const uint16_t *)u" matches this search");
            const int32_t no_layouts = model->category == REACH_SEARCH_CATEGORY_LAYOUTS;
            const uint16_t *message_title = model->search_error
                                                ? (const uint16_t *)u"Search is unavailable"
                                            : no_layouts ? (const uint16_t *)u"No saved layouts"
                                                         : (const uint16_t *)u"No results";
            const uint16_t *message_detail =
                model->search_error
                    ? (const uint16_t *)u"File search is stopped or starting. Enable it in Reach "
                                        u"Settings."
                : no_layouts
                    ? (const uint16_t *)u"Right-click the edge between snapped windows to save one"
                    : empty_detail;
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
            reach_copy_utf16(command.text, 260, message_title);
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
            reach_copy_utf16(command.text, 260, message_detail);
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

    reach_launcher_state *state = reach_launcher_state_mut(launcher);

    reach_launcher_render_input input = {};
    input.theme = ctx->theme;
    input.model = &state->model;
    input.layout = ctx->layout;
    reach_launcher_fill_row_render_input(launcher, &input);
    uint64_t row_icon_ids[REACH_LAUNCHER_ROW_CAPACITY] = {};
    for (size_t slot = 0; input.row_results != nullptr && slot < REACH_LAUNCHER_ROW_CAPACITY;
         ++slot)
    {
        if (input.rows[slot].lifecycle == REACH_KEYED_ROW_EMPTY)
            continue;
        const uint16_t *path = input.row_results[slot].icon_path;
        if (path[0] != 0)
            row_icon_ids[slot] =
                reach_icon_service_lookup(reach_launcher_icons(launcher), path, 32);
    }
    input.row_icon_ids = row_icon_ids;
    uint64_t row_spot_icon_ids[REACH_LAUNCHER_ROW_CAPACITY][REACH_SNAP_LAYOUT_MAX_SPOTS] = {};
    for (size_t slot = 0; input.row_results != nullptr && slot < REACH_LAUNCHER_ROW_CAPACITY;
         ++slot)
    {
        if (input.rows[slot].lifecycle == REACH_KEYED_ROW_EMPTY)
            continue;
        const reach_launcher_result *row = &input.row_results[slot];
        for (size_t spot = 0; spot < REACH_SNAP_LAYOUT_MAX_SPOTS; ++spot)
        {
            if (row->action == REACH_LAUNCHER_RESULT_OPEN_LAYOUT &&
                row->payload.layout.icons[spot][0] != 0)
                row_spot_icon_ids[slot][spot] = reach_icon_service_lookup(
                    reach_launcher_icons(launcher), row->payload.layout.icons[spot], 32);
        }
    }
    input.row_spot_icon_ids = row_spot_icon_ids;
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
    input.text_cache = reach_launcher_text_cache_mut(launcher);
    input.query_width = reach_text_width_or_estimate(
        &input.text_measure, state->model.query,
        reach_launcher_scale(&input, REACH_TEXT_SIZE_LARGE), REACH_TEXT_WEIGHT_NORMAL, 0.6f);
    input.suggestion = reach_launcher_suggestion(launcher);
    input.completion_visible = reach_launcher_completion_visible(launcher);
    input.completion_replaces_query = reach_launcher_completion_replaces_query(launcher);
    input.suggestion_elevates = reach_launcher_suggestion_elevates(launcher);
    if (input.suggestion != nullptr)
    {
        const uint16_t *icon = input.suggestion->icon_ref[0] != 0 ? input.suggestion->icon_ref
                                                                  : input.suggestion->path;
        input.suggestion_icon_id =
            icon[0] != 0 ? reach_icon_service_lookup(reach_launcher_icons(launcher), icon, 32) : 0;
    }

    return reach_launcher_build_render_commands(&input, out_commands);
}
