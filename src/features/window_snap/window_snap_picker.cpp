#include "window_snap_internal.h"

#include "reach/core/typography.h"
#include "reach/features/common/ui_controls.h"

#include <math.h>
#include "reach/core/metrics.h"
#include "reach/core/motion_presets.h"

static const float REACH_WINDOW_SNAP_PICKER_CELL_LONG = 100.0f;
static const float REACH_WINDOW_SNAP_PICKER_CELL_SHORT = 56.0f;
static const float REACH_WINDOW_SNAP_PICKER_PADDING = 14.0f;
static const float REACH_WINDOW_SNAP_PICKER_GAP = 14.0f;
static const float REACH_WINDOW_SNAP_PICKER_SPLIT = 3.0f;
static const float REACH_WINDOW_SNAP_PICKER_TOP = 8.0f;
static const float REACH_WINDOW_SNAP_PICKER_ICON = 16.0f;
static const float REACH_WINDOW_SNAP_PICKER_HANDLE_WIDTH = 148.0f;
static const float REACH_WINDOW_SNAP_PICKER_HANDLE_HEIGHT = 88.0f;
static const float REACH_WINDOW_SNAP_PICKER_GLYPH_LEFT_WIDTH = 34.0f;
static const float REACH_WINDOW_SNAP_PICKER_GLYPH_RIGHT_WIDTH = 24.0f;
static const float REACH_WINDOW_SNAP_PICKER_GLYPH_HEIGHT = 38.0f;
static const float REACH_WINDOW_SNAP_PICKER_GLYPH_GAP = 4.0f;
static const float REACH_WINDOW_SNAP_PICKER_GLYPH_RADIUS = REACH_RADIUS_MIN;
static const float REACH_WINDOW_SNAP_PICKER_GLYPH_LABEL_GAP = 10.0f;
static const float REACH_WINDOW_SNAP_PICKER_GLYPH_LABEL_HEIGHT = 18.0f;
static const float REACH_WINDOW_SNAP_PICKER_GLYPH_LABEL_INSET = 10.0f;
static const float REACH_WINDOW_SNAP_PICKER_REACH = 20.0f;
static const float REACH_WINDOW_SNAP_PICKER_REACH_BELOW = 36.0f;
static const float REACH_WINDOW_SNAP_PICKER_POINTER_ROOM = 8.0f;
static const int32_t REACH_WINDOW_SNAP_PICKER_UNIT = 10000;

enum
{
    REACH_WINDOW_SNAP_PICKER_GROUP_BACKGROUND = 1,
    REACH_WINDOW_SNAP_PICKER_GROUP_GLYPH = 14,
    REACH_WINDOW_SNAP_PICKER_GROUP_CONTENT = 15,
    REACH_WINDOW_SNAP_PICKER_GROUP_SPOTS = 16,
    REACH_WINDOW_SNAP_PICKER_GROUP_PILL = 17,
    REACH_WINDOW_SNAP_PICKER_GROUP_ICONS = 20
};

void reach_window_snap_picker_init(reach_window_snap_picker *picker)
{
    reach_feature_transition_init(&picker->transition, REACH_FEATURE_TRANSITION_FROM_ABOVE);
    reach_feature_transition_enable_rise(&picker->transition);
    reach_motion_set(&picker->pill_opacity, 0.0f);
    picker->pill_layout = -1;
    picker->scale = 1.0f;
}

static reach_point_f32 reach_window_snap_picker_cell(const reach_monitor_info *monitor, float scale)
{
    const float wide = roundf(REACH_WINDOW_SNAP_PICKER_CELL_LONG * scale);
    const float narrow = roundf(REACH_WINDOW_SNAP_PICKER_CELL_SHORT * scale);
    return reach_monitor_portrait(monitor) ? reach_point_f32{narrow, wide}
                                           : reach_point_f32{wide, narrow};
}

static float reach_window_snap_picker_inset(float scale)
{
    return reach_border_thickness(scale) + roundf(REACH_WINDOW_SNAP_PICKER_PADDING * scale);
}

static reach_rect_f32 reach_window_snap_picker_spot_rect(const reach_snap_layout *layout,
                                                         uint32_t spot, reach_rect_f32 cell,
                                                         float scale)
{
    const reach_rect_i32 unit = {0, 0, REACH_WINDOW_SNAP_PICKER_UNIT,
                                 REACH_WINDOW_SNAP_PICKER_UNIT};
    reach_rect_i32 share = {};
    if (reach_snap_layout_spot_rect(layout, unit, spot, &share) != REACH_OK)
    {
        return {};
    }
    const float half = REACH_WINDOW_SNAP_PICKER_SPLIT * scale * 0.5f;
    const float per = 1.0f / (float)REACH_WINDOW_SNAP_PICKER_UNIT;
    const float left = share.left > 0 ? (float)share.left * per * cell.width + half : 0.0f;
    const float top = share.top > 0 ? (float)share.top * per * cell.height + half : 0.0f;
    const float right =
        share.right < unit.right ? (float)share.right * per * cell.width - half : cell.width;
    const float bottom =
        share.bottom < unit.bottom ? (float)share.bottom * per * cell.height - half : cell.height;
    return {roundf(cell.x + left), roundf(cell.y + top), roundf(right) - roundf(left),
            roundf(bottom) - roundf(top)};
}

static reach_rect_f32 reach_window_snap_picker_frame(const reach_window_snap_picker *picker,
                                                     int32_t expanded)
{
    if (expanded)
    {
        return {0.0f, picker->drop, picker->bounds.width, picker->bounds.height - picker->drop};
    }
    const float width = roundf(REACH_WINDOW_SNAP_PICKER_HANDLE_WIDTH * picker->scale);
    const float height = roundf(REACH_WINDOW_SNAP_PICKER_HANDLE_HEIGHT * picker->scale);
    return {roundf((picker->bounds.width - width) * 0.5f), 0.0f, width, height};
}

int32_t reach_window_snap_picker_reached(const reach_window_snap *snap,
                                         const reach_monitor_info *monitor, reach_point_i32 pointer)
{
    const reach_window_snap_picker *picker = &snap->picker;
    const reach_rect_f32 frame = reach_window_snap_picker_frame(picker, picker->expanded);
    const float reach = roundf(REACH_WINDOW_SNAP_PICKER_REACH * picker->scale);
    const float left = picker->bounds.x + frame.x - reach;
    const float top = (float)monitor->bounds.top;
    const float bottom = fmaxf(picker->bounds.y + frame.y + frame.height +
                                   roundf(REACH_WINDOW_SNAP_PICKER_REACH_BELOW * picker->scale),
                               (float)picker->pointer_top + reach);
    return picker->monitor == monitor->id &&
           reach_rect_contains({left, top, frame.width + reach * 2.0f, bottom - top},
                               (float)pointer.x, (float)pointer.y);
}

int32_t reach_window_snap_picker_expand(reach_window_snap *snap, int32_t expanded)
{
    reach_window_snap_picker *picker = &snap->picker;
    if (picker->expanded == expanded)
    {
        return 0;
    }
    picker->expanded = expanded;
    reach_window_snap_rect_animate(&picker->frame, reach_window_snap_picker_frame(picker, expanded),
                                   REACH_MOTION_PRESET_SMOOTH, reach_motion_now_seconds());
    return 1;
}

int32_t reach_window_snap_picker_make_reachable(reach_window_snap *snap, int32_t pointer_top)
{
    reach_window_snap_picker *picker = &snap->picker;
    if (picker->expanded || picker->pointer_top == pointer_top)
    {
        return 0;
    }
    picker->pointer_top = pointer_top;
    const float items = picker->bounds.y + reach_window_snap_picker_inset(picker->scale);
    const float room = roundf(REACH_WINDOW_SNAP_PICKER_POINTER_ROOM * picker->scale);
    const float drop = fmaxf(0.0f, (float)pointer_top + room - items);
    if (drop == picker->drop)
    {
        return 0;
    }
    picker->bounds.height += drop - picker->drop;
    picker->drop = drop;
    return 1;
}

void reach_window_snap_picker_open(reach_window_snap *snap, const reach_monitor_info *monitor)
{
    reach_window_snap_picker *picker = &snap->picker;
    const float scale = reach_window_snap_scale(monitor);
    const reach_point_f32 size = reach_window_snap_picker_cell(monitor, scale);
    const float gap = roundf(REACH_WINDOW_SNAP_PICKER_GAP * scale);
    const float inset = reach_window_snap_picker_inset(scale);
    const int32_t fresh =
        picker->monitor != monitor->id || !reach_feature_transition_visible(&picker->transition);
    if (fresh)
    {
        reach_feature_transition_reset(&picker->transition);
        picker->pill_layout = -1;
        reach_motion_set(&picker->pill_opacity, 0.0f);
    }
    picker->monitor = monitor->id;
    picker->scale = scale;
    picker->drop = 0.0f;
    picker->pointer_top = INT32_MIN;
    picker->bounds.width = (float)REACH_WINDOW_SNAP_PICKER_COLUMNS * size.x +
                           (float)(REACH_WINDOW_SNAP_PICKER_COLUMNS - 1) * gap + inset * 2.0f;
    picker->bounds.height = (float)REACH_WINDOW_SNAP_PICKER_ROWS * size.y +
                            (float)(REACH_WINDOW_SNAP_PICKER_ROWS - 1) * gap + inset * 2.0f;
    picker->bounds.x = roundf((float)(monitor->bounds.left + monitor->bounds.right) * 0.5f -
                              picker->bounds.width * 0.5f);
    picker->bounds.y = (float)monitor->work_area.top + roundf(REACH_WINDOW_SNAP_PICKER_TOP * scale);

    if (fresh)
    {
        picker->expanded = 0;
        reach_window_snap_rect_set(&picker->frame, reach_window_snap_picker_frame(picker, 0));
    }
    else
    {
        (void)reach_window_snap_picker_expand(snap, 0);
    }

    const int32_t portrait = reach_monitor_portrait(monitor);
    const reach_window_layout_group *current =
        reach_window_layout_current_group(snap->layout, monitor->id);
    const int32_t shown =
        current != nullptr ? (int32_t)reach_snap_layout_nearest_preset(&current->layout, portrait)
                           : -1;
    for (int32_t index = 0; index < REACH_SNAP_PRESET_COUNT; ++index)
    {
        reach_snap_layout *layout = &picker->layouts[index];
        (void)reach_snap_layout_preset((reach_snap_preset)index, portrait, layout);
        const int32_t is_shown =
            index == shown && reach_snap_layout_same_shape(layout, &current->layout);
        const reach_rect_f32 cell = {
            inset + (float)(index % REACH_WINDOW_SNAP_PICKER_COLUMNS) * (size.x + gap),
            inset + (float)(index / REACH_WINDOW_SNAP_PICKER_COLUMNS) * (size.y + gap), size.x,
            size.y};
        for (uint32_t spot = 0; spot < REACH_SNAP_LAYOUT_MAX_SPOTS; ++spot)
        {
            reach_window_snap_spot_view *view = &picker->spots[index][spot];
            *view = {};
            if (spot >= reach_snap_layout_spot_count(layout))
            {
                continue;
            }
            view->rect = reach_window_snap_picker_spot_rect(layout, spot, cell, scale);
            view->fits = reach_window_layout_fits(snap->layout, snap->drag.last.window, monitor->id,
                                                  is_shown ? &current->layout : layout, spot);
            if (is_shown && current->members[spot] != snap->drag.last.window &&
                reach_window_snap_window_visible(snap, current->members[spot]))
            {
                view->icon_window = current->members[spot];
            }
        }
    }
    (void)reach_feature_transition_set_open(&picker->transition, 1);
}

void reach_window_snap_picker_close(reach_window_snap *snap)
{
    (void)reach_feature_transition_set_open(&snap->picker.transition, 0);
}

static int32_t reach_window_snap_picker_nearest(float offset, float size, float gap, int32_t count)
{
    const int32_t index = (int32_t)floorf((offset + gap * 0.5f) / (size + gap));
    return index < 0 ? 0 : index >= count ? count - 1 : index;
}

int32_t reach_window_snap_picker_hit(const reach_window_snap *snap, reach_point_i32 pointer,
                                     reach_snap_target *out_target, int32_t *out_layout)
{
    const reach_window_snap_picker *picker = &snap->picker;
    if (!picker->expanded ||
        !reach_rect_contains(picker->bounds, (float)pointer.x, (float)pointer.y))
    {
        return 0;
    }
    const reach_monitor_info *monitor = reach_window_layout_monitor(snap->layout, picker->monitor);
    if (monitor == nullptr)
    {
        return 0;
    }
    const reach_point_f32 size = reach_window_snap_picker_cell(monitor, picker->scale);
    const float gap = roundf(REACH_WINDOW_SNAP_PICKER_GAP * picker->scale);
    const float inset = reach_window_snap_picker_inset(picker->scale);
    const float x = (float)pointer.x - picker->bounds.x - inset;
    const float y = (float)pointer.y - picker->bounds.y - picker->drop - inset;
    const int32_t column =
        reach_window_snap_picker_nearest(x, size.x, gap, REACH_WINDOW_SNAP_PICKER_COLUMNS);
    const int32_t row =
        reach_window_snap_picker_nearest(y, size.y, gap, REACH_WINDOW_SNAP_PICKER_ROWS);
    const int32_t index = row * REACH_WINDOW_SNAP_PICKER_COLUMNS + column;
    const reach_snap_layout *layout = &picker->layouts[index];
    const reach_rect_i32 unit = {0, 0, REACH_WINDOW_SNAP_PICKER_UNIT,
                                 REACH_WINDOW_SNAP_PICKER_UNIT};
    const float share_x = (x - (float)column * (size.x + gap)) / size.x;
    const float share_y = (y - (float)row * (size.y + gap)) / size.y;
    const int32_t unit_x =
        (int32_t)(fminf(fmaxf(share_x, 0.0f), 0.9999f) * (float)REACH_WINDOW_SNAP_PICKER_UNIT);
    const int32_t unit_y =
        (int32_t)(fminf(fmaxf(share_y, 0.0f), 0.9999f) * (float)REACH_WINDOW_SNAP_PICKER_UNIT);
    for (uint32_t spot = 0; spot < reach_snap_layout_spot_count(layout); ++spot)
    {
        reach_rect_i32 share = {};
        if (reach_snap_layout_spot_rect(layout, unit, spot, &share) != REACH_OK ||
            !reach_rect_i32_contains(share, unit_x, unit_y))
        {
            continue;
        }
        if (!picker->spots[index][spot].fits)
        {
            return 0;
        }
        *out_target = {};
        out_target->monitor = monitor->id;
        out_target->layout = *layout;
        out_target->spot = spot;
        out_target->picked = 1;
        *out_layout = index;
        return 1;
    }
    return 0;
}

void reach_window_snap_picker_select(reach_window_snap *snap, int32_t layout, uint32_t spot)
{
    reach_window_snap_picker *picker = &snap->picker;
    const double now = reach_motion_now_seconds();
    if (layout < 0)
    {
        if (picker->pill_opacity.to != 0.0f)
        {
            reach_motion_animate_spec_to_at(&picker->pill_opacity, 0.0f,
                                            reach_motion_preset_spec(REACH_MOTION_PRESET_FADE_OUT),
                                            now);
        }
        return;
    }
    const int32_t hidden = picker->pill_opacity.to == 0.0f &&
                           reach_motion_value_at(&picker->pill_opacity, now) <= 0.0f;
    const reach_selection_pill_mode mode =
        picker->pill_layout < 0 || hidden ? REACH_SELECTION_PILL_SET
        : picker->pill_layout == layout   ? REACH_SELECTION_PILL_STEP
                                          : REACH_SELECTION_PILL_JUMP;
    reach_selection_pill_retarget(&picker->pill, picker->spots[layout][spot].rect,
                                  (size_t)layout * REACH_SNAP_LAYOUT_MAX_SPOTS + spot, mode, now);
    picker->pill_layout = layout;
    if (picker->pill_opacity.to != 1.0f)
    {
        reach_motion_animate_spec_to_at(&picker->pill_opacity, 1.0f,
                                        reach_motion_preset_spec(REACH_MOTION_PRESET_FADE_IN), now);
    }
}

uint32_t reach_window_snap_picker_monitor(const void *capsule)
{
    if (capsule == nullptr)
    {
        return 0;
    }
    return static_cast<const reach_window_snap *>(capsule)->picker.monitor;
}

int32_t reach_window_snap_picker_arrange(reach_window_snap *snap, float dpi_scale)
{
    reach_feature_transition_configure(&snap->picker.transition, dpi_scale,
                                       REACH_FEATURE_TRANSITION_FROM_ABOVE);
    return 0;
}

static reach_color reach_window_snap_picker_solid(reach_color base, reach_color fill)
{
    return reach_theme_color_mix(base, reach_theme_color_alpha(fill, 1.0f), fill.a);
}

static reach_motion reach_window_snap_picker_fade(const reach_window_snap_picker *picker,
                                                  float from, float to)
{
    const float handle = reach_window_snap_picker_frame(picker, 0).width;
    const float travel = picker->bounds.width - handle;
    const float slope = 1.0f / ((to - from) * travel);
    const reach_motion fade =
        reach_motion_affine(&picker->frame.width, slope, -(handle + from * travel) * slope);
    return reach_motion_clamp(&fade, 0.0f, 1.0f);
}

static reach_result reach_window_snap_picker_glyph_render(const reach_window_snap_picker *picker,
                                                          const reach_theme *theme,
                                                          reach_render_command_buffer *out)
{
    const float scale = picker->scale;
    const float left_w = roundf(REACH_WINDOW_SNAP_PICKER_GLYPH_LEFT_WIDTH * scale);
    const float right_w = roundf(REACH_WINDOW_SNAP_PICKER_GLYPH_RIGHT_WIDTH * scale);
    const float icon_h = roundf(REACH_WINDOW_SNAP_PICKER_GLYPH_HEIGHT * scale);
    const float gap = roundf(REACH_WINDOW_SNAP_PICKER_GLYPH_GAP * scale);
    const float icon_w = left_w + gap + right_w;
    const float right_h = floorf((icon_h - gap) * 0.5f);
    const float bottom_h = icon_h - right_h - gap;
    const float radius = REACH_WINDOW_SNAP_PICKER_GLYPH_RADIUS * scale;
    const float label_gap = roundf(REACH_WINDOW_SNAP_PICKER_GLYPH_LABEL_GAP * scale);
    const float label_h = roundf(REACH_WINDOW_SNAP_PICKER_GLYPH_LABEL_HEIGHT * scale);
    const float width = roundf((REACH_WINDOW_SNAP_PICKER_HANDLE_WIDTH -
                                REACH_WINDOW_SNAP_PICKER_GLYPH_LABEL_INSET * 2.0f) *
                               scale);
    const float height = icon_h + label_gap + label_h;
    const float icon_x = roundf((width - icon_w) * 0.5f);
    const float right_x = icon_x + left_w + gap;
    const reach_color muted =
        reach_window_snap_picker_solid(theme->surface.base, theme->fill.primary);

    reach_render_group glyph = {};
    glyph.id = REACH_WINDOW_SNAP_PICKER_GROUP_GLYPH;
    glyph.bounds = {0.0f, 0.0f, width, height};
    reach_motion_set(&glyph.x, roundf((picker->bounds.width - width) * 0.5f));
    if (reach_motion_combine(&picker->frame.height, 0.5f, &picker->frame.y, 1.0f, -height * 0.5f,
                             &glyph.y) != REACH_OK)
    {
        glyph.y = reach_motion_affine(&picker->frame.height, 0.5f, -height * 0.5f);
    }
    glyph.opacity = reach_window_snap_picker_fade(picker, 0.25f, 0.0f);
    reach_result result = reach_render_command_buffer_begin_group(out, &glyph);

    const struct
    {
        reach_rect_f32 rect;
        reach_color color;
    } tiles[] = {
        {{icon_x, 0.0f, left_w, icon_h}, theme->accent.fill},
        {{right_x, 0.0f, right_w, right_h}, muted},
        {{right_x, right_h + gap, right_w, bottom_h}, muted},
    };
    for (const auto &tile : tiles)
    {
        reach_render_command rect = {};
        rect.type = REACH_RENDER_COMMAND_RECT;
        rect.rect = tile.rect;
        rect.radius = radius;
        rect.color = tile.color;
        result = result == REACH_OK ? reach_render_command_buffer_push(out, &rect) : result;
    }
    if (result == REACH_OK)
    {
        reach_render_command label = {};
        label.type = REACH_RENDER_COMMAND_TEXT;
        label.rect = {0.0f, icon_h + label_gap, width, label_h};
        label.color = theme->text.primary;
        label.text_size = REACH_TEXT_SIZE_MEDIUM * scale;
        label.text_weight = REACH_TEXT_WEIGHT_DEMIBOLD;
        label.text_alignment = REACH_TEXT_ALIGNMENT_CENTER;
        reach_copy_utf16(label.text, 260, (const uint16_t *)u"Drag here to snap");
        result = reach_render_command_buffer_push(out, &label);
    }
    reach_render_command_buffer_end_group(out);
    return result;
}

reach_result
reach_window_snap_picker_append_render_commands(reach_window_snap *snap,
                                                const reach_window_snap_render_context *ctx,
                                                reach_render_command_buffer *out)
{
    const reach_window_snap_picker *picker = &snap->picker;
    const reach_theme *theme = ctx->theme;
    const float scale = picker->scale;
    const float border = reach_border_thickness(scale);
    const float outer = REACH_RADIUS_LARGE * scale;
    const float radius =
        reach_nested_radius(outer, reach_window_snap_picker_inset(scale), REACH_RADIUS_MIN * scale);
    reach_render_command_buffer_clear(out);

    reach_result result = reach_ui_motion_background_render(
        out, &picker->frame, outer, border, theme->surface.base, theme->border, &theme->shadow,
        scale, REACH_WINDOW_SNAP_PICKER_GROUP_BACKGROUND, 0, theme->glass);

    if (result == REACH_OK)
    {
        result = reach_window_snap_picker_glyph_render(picker, theme, out);
    }
    reach_render_group menu = {};
    menu.id = REACH_WINDOW_SNAP_PICKER_GROUP_CONTENT;
    const float items_height = picker->bounds.height - picker->drop;
    menu.bounds = {0.0f, 0.0f, ceilf(picker->bounds.width), ceilf(items_height)};
    menu.opacity = reach_window_snap_picker_fade(picker, 0.25f, 0.75f);
    menu.x = picker->frame.x;
    menu.y = picker->frame.y;
    menu.scale = reach_motion_affine(&picker->frame.width, 1.0f / picker->bounds.width, 0.0f);
    menu.scale_y = reach_motion_affine(&picker->frame.height, 1.0f / items_height, 0.0f);
    if (result == REACH_OK)
    {
        result = reach_render_command_buffer_begin_group(out, &menu);
        reach_render_command_buffer_end_group(out);
    }
    reach_render_group content = {};
    content.id = REACH_WINDOW_SNAP_PICKER_GROUP_SPOTS;
    content.parent_id = menu.id;
    content.bounds = menu.bounds;
    const reach_color resting =
        reach_window_snap_picker_solid(theme->surface.base, theme->fill.primary);
    const reach_color small =
        reach_window_snap_picker_solid(theme->surface.base, theme->fill.tertiary);
    if (result == REACH_OK)
    {
        result = reach_render_command_buffer_begin_group(out, &content);
    }
    for (size_t index = 0; index < REACH_SNAP_PRESET_COUNT; ++index)
    {
        for (const reach_window_snap_spot_view &view : picker->spots[index])
        {
            if (result != REACH_OK || view.rect.width <= 0.0f)
            {
                continue;
            }
            reach_render_command rect = {};
            rect.type = REACH_RENDER_COMMAND_RECT;
            rect.rect = view.rect;
            rect.radius = radius;
            rect.color = view.fits ? resting : small;
            result = reach_render_command_buffer_push(out, &rect);
        }
    }
    reach_render_command_buffer_end_group(out);

    if (result == REACH_OK && picker->pill_layout >= 0)
    {
        reach_render_group pill = {};
        pill.id = REACH_WINDOW_SNAP_PICKER_GROUP_PILL;
        pill.parent_id = menu.id;
        pill.bounds = content.bounds;
        pill.opacity = picker->pill_opacity;
        result = reach_render_push_rect_motion(out, &pill, &picker->pill.rect, radius,
                                               theme->accent.fill);
    }

    content.id = REACH_WINDOW_SNAP_PICKER_GROUP_ICONS;
    if (result == REACH_OK)
    {
        result = reach_render_command_buffer_begin_group(out, &content);
    }
    const float size = roundf(REACH_WINDOW_SNAP_PICKER_ICON * scale);
    for (size_t index = 0; index < REACH_SNAP_PRESET_COUNT; ++index)
    {
        for (const reach_window_snap_spot_view &view : picker->spots[index])
        {
            const uint64_t icon_id =
                view.icon_window != 0
                    ? reach_window_snap_window_icon(snap, view.icon_window, ctx->icon_size_px)
                    : 0;
            if (result != REACH_OK || icon_id == 0)
            {
                continue;
            }
            reach_render_command icon = {};
            icon.type = REACH_RENDER_COMMAND_ICON;
            icon.rect = {roundf(view.rect.x + (view.rect.width - size) * 0.5f),
                         roundf(view.rect.y + (view.rect.height - size) * 0.5f), size, size};
            icon.icon_id = icon_id;
            icon.color = {1.0f, 1.0f, 1.0f, 1.0f};
            result = reach_render_command_buffer_push(out, &icon);
        }
    }
    reach_render_command_buffer_end_group(out);
    return result;
}
