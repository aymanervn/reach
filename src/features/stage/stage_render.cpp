#include "stage_internal.h"

#include "stage_common.h"

#include "reach/core/typography.h"
#include "reach/features/common/ui_controls.h"
#include "reach/features/common/window_thumbnail.h"

#include <math.h>
#include <new>
#include "reach/core/metrics.h"
#include "reach/core/motion_presets.h"

static float reach_stage_scaled(const reach_stage_render_context *ctx, float value)
{
    float scale = ctx != nullptr && ctx->dpi_scale > 0.0f ? ctx->dpi_scale : 1.0f;
    return value * scale;
}

float reach_stage_tile_pill_width(const reach_stage_tile *tile, float container_width,
                                  float dpi_scale, const reach_text_measure_port *measure)
{
    if (tile == nullptr || reach_stage_tile_fading(tile) || container_width <= 0.0f)
    {
        return 0.0f;
    }
    float scale = dpi_scale > 0.0f ? dpi_scale : 1.0f;
    float text_width =
        tile->label[0] != 0
            ? reach_text_width_or_estimate(measure, tile->label, REACH_TEXT_SIZE_MEDIUM * scale,
                                           REACH_TEXT_WEIGHT_SEMIBOLD, 0.56f)
            : 0.0f;
    float desired = 42.0f * scale + ceilf(text_width);
    float cap = REACH_STAGE_NAME_PILL_MAX_WIDTH * scale;
    float available = container_width - REACH_STAGE_NAME_PILL_MARGIN * 2.0f * scale;
    float maximum = available < cap ? available : cap;
    if (maximum <= 0.0f)
    {
        return 0.0f;
    }
    return desired < maximum ? desired : maximum;
}

#define REACH_STAGE_NOTICE_WIDTH 560.0f
#define REACH_STAGE_NOTICE_TITLE_HEIGHT 32.0f
#define REACH_STAGE_NOTICE_SUBTITLE_HEIGHT 20.0f
#define REACH_STAGE_NOTICE_GAP 4.0f

typedef struct reach_stage_notice_layout
{
    reach_rect_f32 block;
    reach_rect_f32 title;
    reach_rect_f32 subtitle;
} reach_stage_notice_layout;

static reach_stage_notice_layout reach_stage_notice_layout_in(const reach_stage_render_context *ctx,
                                                              reach_rect_f32 bounds)
{
    float width = ceilf(reach_stage_scaled(ctx, REACH_STAGE_NOTICE_WIDTH));
    float title = ceilf(reach_stage_scaled(ctx, REACH_STAGE_NOTICE_TITLE_HEIGHT));
    float subtitle = ceilf(reach_stage_scaled(ctx, REACH_STAGE_NOTICE_SUBTITLE_HEIGHT));
    float gap = roundf(reach_stage_scaled(ctx, REACH_STAGE_NOTICE_GAP));
    float height = title + gap + subtitle;
    reach_stage_notice_layout layout = {};
    layout.block = {roundf((bounds.width - width) * 0.5f), roundf((bounds.height - height) * 0.5f),
                    width, height};
    layout.title = {layout.block.x, layout.block.y, width, title};
    layout.subtitle = {layout.block.x, layout.block.y + title + gap, width, subtitle};
    return layout;
}

static reach_render_command reach_stage_notice_text(const reach_stage_render_context *ctx,
                                                    reach_rect_f32 rect, const char16_t *text,
                                                    float size, int32_t weight, reach_color color)
{
    reach_render_command command = {};
    command.type = REACH_RENDER_COMMAND_TEXT;
    command.rect = rect;
    command.text_size = reach_stage_scaled(ctx, size);
    command.text_weight = weight;
    command.text_alignment = REACH_TEXT_ALIGNMENT_CENTER;
    command.text_ellipsis = 1;
    command.color = color;
    command.text_color = color;
    (void)reach_copy_utf16(command.text, 260, reinterpret_cast<const uint16_t *>(text));
    return command;
}

static reach_result reach_stage_push_notice_lines(const reach_stage_render_context *ctx,
                                                  const reach_stage_notice_layout *layout,
                                                  reach_point_f32 offset, reach_color override,
                                                  reach_render_command_buffer *commands)
{
    reach_rect_f32 title_rect = layout->title;
    reach_rect_f32 subtitle_rect = layout->subtitle;
    title_rect.x += offset.x;
    title_rect.y += offset.y;
    subtitle_rect.x += offset.x;
    subtitle_rect.y += offset.y;
    reach_color title_color = override.a > 0.0f ? override : ctx->theme->text.primary;
    reach_color subtitle_color = override.a > 0.0f ? override : ctx->theme->text.secondary;
    reach_render_command title =
        reach_stage_notice_text(ctx, title_rect, u"No open windows", REACH_TEXT_SIZE_HEADING,
                                REACH_TEXT_WEIGHT_SEMIBOLD, title_color);
    reach_render_command subtitle =
        reach_stage_notice_text(ctx, subtitle_rect, u"Apps you open will appear here.",
                                REACH_TEXT_SIZE_MEDIUM, REACH_TEXT_WEIGHT_NORMAL, subtitle_color);
    reach_result result = reach_render_command_buffer_push(commands, &title);
    if (result == REACH_OK)
        result = reach_render_command_buffer_push(commands, &subtitle);
    return result;
}

static float reach_stage_notice_rise_distance(const reach_stage *stage)
{
    return stage->notice.rise_distance * stage->notice.dpi_scale;
}

enum
{
    REACH_STAGE_GROUP_NAME_PILL = 1,
    REACH_STAGE_GROUP_CLOSE_BACKING,
    REACH_STAGE_GROUP_CLOSE_GLYPH,
    REACH_STAGE_GROUP_PLACEHOLDER,
    REACH_STAGE_GROUP_PLACEHOLDER_ICON,
    REACH_STAGE_GROUP_THUMBNAIL,
    REACH_STAGE_GROUP_HOVER_PILL,
    REACH_STAGE_GROUP_SCRIM,
    REACH_STAGE_GROUP_NOTICE,
    REACH_STAGE_GROUP_NOTICE_BODY,
    REACH_STAGE_GROUP_NOTICE_SHADOW,
    REACH_STAGE_GROUP_NOTICE_TEXT,
    REACH_STAGE_GROUP_WORKSPACE_BAR,
    REACH_STAGE_GROUP_WORKSPACE_SLOT,
    REACH_STAGE_GROUP_WORKSPACE_CARD,
    REACH_STAGE_GROUP_WORKSPACE_THUMBNAIL,
    REACH_STAGE_GROUP_WORKSPACE_ADD,
    REACH_STAGE_GROUP_WORKSPACE_ADD_HIGHLIGHT,
    REACH_STAGE_GROUP_WORKSPACE_BORDER,
    REACH_STAGE_GROUP_WORKSPACE_CONTENT,
    REACH_STAGE_GROUP_WORKSPACE_LABEL,
    REACH_STAGE_GROUP_WORKSPACE_INDICATOR,
    REACH_STAGE_GROUP_WORKSPACE_CLOSE_BACKING,
    REACH_STAGE_GROUP_WORKSPACE_CLOSE_GLYPH,
    REACH_STAGE_GROUP_DRAGGED_TILE,
    REACH_STAGE_GROUP_DRAGGED_TILE_BACKGROUND
};

#define REACH_STAGE_COMPOSITOR_TILE_GROUPS 4
#define REACH_STAGE_COMPOSITOR_TILE_COMMANDS 7
#define REACH_STAGE_COMPOSITOR_WORKSPACE_BAR_GROUPS (7 + REACH_MAX_WORKSPACES * 9)
#define REACH_STAGE_COMPOSITOR_WORKSPACE_BAR_COMMANDS (5 + REACH_MAX_WORKSPACES * 13)
static_assert(REACH_STAGE_MAX_TILES * REACH_STAGE_COMPOSITOR_TILE_GROUPS +
                      REACH_STAGE_COMPOSITOR_WORKSPACE_BAR_GROUPS + 13 <=
                  REACH_MAX_RENDER_GROUPS,
              "every tracked window fits the render group budget on the compositor path");
static_assert(REACH_STAGE_MAX_TILES * REACH_STAGE_COMPOSITOR_TILE_COMMANDS +
                      REACH_STAGE_COMPOSITOR_WORKSPACE_BAR_COMMANDS + 14 <=
                  REACH_MAX_RENDER_COMMANDS,
              "every tracked window fits the render command budget on the compositor path");

static uint64_t reach_stage_group_id(uint32_t role, uintptr_t window)
{
    return ((uint64_t)role << 52) | ((uint64_t)window & UINT64_C(0xfffffffffffff));
}

static const reach_rect_f32 reach_stage_fill_base = {0.0f, 0.0f, 8.0f, 8.0f};

static int32_t reach_stage_motion_visible(const reach_motion *motion)
{
    float minimum = 0.0f, maximum = 0.0f;
    return reach_motion_range(motion, &minimum, &maximum) != REACH_OK || maximum > 0.0f;
}

static reach_rect_motion reach_stage_local_rect(const reach_rect_motion *rect,
                                                reach_rect_f32 bounds)
{
    reach_rect_motion local = *rect;
    local.x = reach_motion_affine(&rect->x, 1.0f, -bounds.x);
    local.y = reach_motion_affine(&rect->y, 1.0f, -bounds.y);
    return local;
}

static reach_render_group reach_stage_scaled_group(uint64_t id, const reach_rect_motion *rect,
                                                   reach_rect_f32 base, const reach_motion *opacity)
{
    reach_render_group group = {};
    group.id = id;
    group.bounds = base;
    group.x = rect->x;
    group.y = rect->y;
    group.scale = reach_motion_affine(&rect->width, 1.0f / base.width, 0.0f);
    group.scale_y = reach_motion_affine(&rect->height, 1.0f / base.height, 0.0f);
    group.opacity = *opacity;
    return group;
}

static reach_result reach_stage_round_clip(reach_render_group *group,
                                           const reach_stage_render_context *ctx)
{
    return reach_render_group_round_clip(
        group, {0.0f, 0.0f, ctx->bounds.width, ctx->bounds.height}, group->bounds.width,
        group->bounds.height,
        reach_nested_radius(REACH_RADIUS_SMALL,
                            REACH_STAGE_TILE_MARGIN + REACH_SELECTION_PILL_INSET,
                            REACH_RADIUS_MIN) *
            ctx->dpi_scale);
}

static reach_result reach_stage_push_grouped(reach_render_command_buffer *commands,
                                             const reach_render_group *group,
                                             const reach_render_command *command)
{
    reach_result result = reach_render_command_buffer_begin_group(commands, group);
    if (result != REACH_OK)
        return result;
    result = reach_render_command_buffer_push(commands, command);
    reach_render_command_buffer_end_group(commands);
    return result;
}

static reach_result reach_stage_push_name_pill(const reach_stage *stage,
                                               const reach_stage_render_context *ctx, size_t index,
                                               const reach_stage_tile_motion *motion,
                                               reach_render_command_buffer *commands)
{
    const reach_stage_state *state = &stage->state;
    const reach_stage_tile *tile = &state->tiles[index];
    if (reach_stage_tile_fading(tile) || !reach_stage_motion_visible(&motion->alpha))
    {
        return REACH_OK;
    }

    const reach_theme *theme = ctx->theme;
    float scale = ctx->dpi_scale > 0.0f ? ctx->dpi_scale : 1.0f;
    reach_rect_f32 container = reach_stage_pill_container_bounds(state);
    float container_width = container.width > 0.0f ? container.width : ctx->bounds.width;
    float pill_width =
        reach_stage_tile_pill_width(tile, container_width, scale, &ctx->text_measure);
    float pill_height = 28.0f * scale;
    if (pill_width <= 0.0f || pill_height <= 0.0f)
    {
        return REACH_OK;
    }

    reach_rect_motion rect = reach_stage_local_rect(&motion->rect, ctx->bounds);
    reach_render_group pill_group = {};
    pill_group.id = reach_stage_group_id(REACH_STAGE_GROUP_NAME_PILL, tile->window);
    reach_shadow_pad pad = theme->shadow.blur > 0.0f && theme->shadow.color.a > 0.0f
                               ? reach_theme_shadow_pad(&theme->shadow, scale)
                               : reach_shadow_pad{};
    const float pad_l = ceilf(pad.left);
    const float pad_t = ceilf(pad.top);
    const float pad_r = ceilf(pad.right);
    const float pad_b = ceilf(pad.bottom);
    pill_group.bounds = {-pad_l, -pad_t, ceilf(pill_width) + pad_l + pad_r,
                         ceilf(pill_height) + pad_t + pad_b};
    float pill_offset_x = reach_stage_tile_pill_offset_x(state, tile, pill_width, scale);
    if (reach_motion_combine(&rect.x, 1.0f, &rect.width, 0.5f, pill_offset_x, &pill_group.x) !=
        REACH_OK)
    {
        return REACH_ERROR;
    }
    if (reach_motion_combine(&rect.y, 1.0f, &rect.height, 0.5f, -0.5f * pill_height,
                             &pill_group.y) != REACH_OK)
    {
        return REACH_ERROR;
    }
    pill_group.opacity = motion->alpha;

    reach_result result = reach_render_command_buffer_begin_group(commands, &pill_group);
    if (result != REACH_OK)
    {
        return result;
    }

    reach_render_command shape = {};
    shape.type = REACH_RENDER_COMMAND_RECT;
    shape.rect = {0.0f, 0.0f, pill_width, pill_height};
    shape.radius = 14.0f * scale;
    shape.glass = theme->glass;
    result =
        reach_render_push_bordered_background(commands, &shape, theme->surface.base, theme->border,
                                              reach_border_thickness(scale), &theme->shadow, scale);

    float left_inset = 12.0f * scale;
    float close_size = 20.0f * scale;
    float right_inset = 4.0f * scale;
    float text_gap = 6.0f * scale;
    float label_width = pill_width - left_inset - text_gap - close_size - right_inset;
    if (result == REACH_OK && tile->label[0] != 0 && label_width > 0.0f)
    {
        reach_render_command label = {};
        label.type = REACH_RENDER_COMMAND_TEXT;
        label.rect = {left_inset, 0.0f, label_width, pill_height};
        label.text_size = REACH_TEXT_SIZE_MEDIUM * scale;
        label.text_weight = REACH_TEXT_WEIGHT_SEMIBOLD;
        label.text_alignment = REACH_TEXT_ALIGNMENT_LEADING;
        label.text_ellipsis = 1;
        label.color = theme->text.primary;
        label.text_color = label.color;
        (void)reach_copy_utf16(label.text, 260, tile->label);
        result = reach_render_command_buffer_push(commands, &label);
    }

    float close_x = pill_width - right_inset - close_size;
    float close_y = (pill_height - close_size) * 0.5f;
    int32_t close_hovered =
        state->close_hover_index == index &&
        (stage->close_hover.to > 0.0f || reach_motion_active(&stage->close_hover));
    float glyph_size = 10.0f * scale;
    reach_render_command glyph = {};
    glyph.type = REACH_RENDER_COMMAND_VECTOR_ICON;
    glyph.icon_id = REACH_VECTOR_ICON_CLOSE;
    glyph.rect = {close_x + (close_size - glyph_size) * 0.5f,
                  close_y + (close_size - glyph_size) * 0.5f, glyph_size, glyph_size};
    glyph.color = theme->text.secondary;

    if (result == REACH_OK && !close_hovered && close_x >= 0.0f)
    {
        result = reach_render_command_buffer_push(commands, &glyph);
    }
    reach_render_command_buffer_end_group(commands);
    if (result != REACH_OK || !close_hovered || close_x < 0.0f)
    {
        return result;
    }

    reach_render_group backing_group = {};
    backing_group.id = reach_stage_group_id(REACH_STAGE_GROUP_CLOSE_BACKING, tile->window);
    backing_group.parent_id = pill_group.id;
    backing_group.bounds = {close_x, close_y, close_size, close_size};
    backing_group.opacity = reach_motion_clamp(&stage->close_hover, 0.0f, 1.0f);
    reach_render_command backing = {};
    backing.type = REACH_RENDER_COMMAND_RECT;
    backing.rect = backing_group.bounds;
    backing.radius = close_size * 0.5f;
    backing.color = theme->fill.secondary;
    result = reach_stage_push_grouped(commands, &backing_group, &backing);
    if (result != REACH_OK)
    {
        return result;
    }

    reach_render_group glyph_group = {};
    glyph_group.id = reach_stage_group_id(REACH_STAGE_GROUP_CLOSE_GLYPH, tile->window);
    glyph_group.parent_id = pill_group.id;
    glyph_group.bounds = backing_group.bounds;
    return reach_stage_push_grouped(commands, &glyph_group, &glyph);
}

static reach_result reach_stage_push_compositor_placeholder(const reach_stage_render_context *ctx,
                                                            const reach_stage_tile *tile,
                                                            const reach_rect_motion *rect,
                                                            const reach_stage_tile_motion *motion,
                                                            double now,
                                                            reach_render_command_buffer *commands)
{
    reach_rect_f32 base = reach_stage_fill_base;
    reach_render_command plate = {};
    plate.type = REACH_RENDER_COMMAND_RECT;
    plate.rect = base;
    plate.color = ctx->theme->surface.item;
    reach_render_group group =
        reach_stage_scaled_group(reach_stage_group_id(REACH_STAGE_GROUP_PLACEHOLDER, tile->window),
                                 rect, base, &motion->alpha);
    if (reach_stage_round_clip(&group, ctx) != REACH_OK)
        return REACH_ERROR;
    reach_result result = reach_stage_push_grouped(commands, &group, &plate);
    if (result != REACH_OK || tile->icon_id == 0)
        return result;

    reach_rect_f32 sampled = reach_rect_motion_value_at(rect, now);
    float icon_size =
        fminf(reach_stage_scaled(ctx, 48.0f), fminf(sampled.width, sampled.height) * 0.5f);
    if (icon_size <= 0.0f)
        return REACH_OK;
    reach_render_group icon_group = {};
    icon_group.id = reach_stage_group_id(REACH_STAGE_GROUP_PLACEHOLDER_ICON, tile->window);
    icon_group.bounds = {0.0f, 0.0f, icon_size, icon_size};
    if (reach_motion_combine(&rect->x, 1.0f, &rect->width, 0.5f, -icon_size * 0.5f,
                             &icon_group.x) != REACH_OK ||
        reach_motion_combine(&rect->y, 1.0f, &rect->height, 0.5f, -icon_size * 0.5f,
                             &icon_group.y) != REACH_OK)
        return REACH_ERROR;
    icon_group.opacity = motion->alpha;
    reach_render_command icon = {};
    icon.type = REACH_RENDER_COMMAND_ICON;
    icon.icon_id = tile->icon_id;
    icon.rect = icon_group.bounds;
    icon.color = ctx->theme->on_color;
    return reach_stage_push_grouped(commands, &icon_group, &icon);
}

static reach_result reach_stage_push_compositor_thumbnail(const reach_stage_render_context *ctx,
                                                          const reach_stage_tile *tile,
                                                          const reach_stage_tile_motion *motion,
                                                          reach_render_command_buffer *commands)
{
    if (!reach_stage_motion_visible(&motion->presence) || tile->source_rect.width <= 0.0f ||
        tile->source_rect.height <= 0.0f)
        return REACH_OK;
    reach_rect_motion rect = reach_stage_local_rect(&motion->rect, ctx->bounds);
    reach_rect_f32 base = {0.0f, 0.0f, ceilf(tile->source_rect.width),
                           ceilf(tile->source_rect.height)};
    reach_motion opacity = reach_motion_clamp(&motion->presence, 0.0f, 1.0f);
    reach_render_group group = reach_stage_scaled_group(
        reach_stage_group_id(REACH_STAGE_GROUP_THUMBNAIL, tile->window), &rect, base, &opacity);
    if (reach_stage_round_clip(&group, ctx) != REACH_OK)
        return REACH_ERROR;
    reach_window_thumbnail thumbnail = {};
    thumbnail.window = tile->window;
    thumbnail.icon_id = tile->icon_id;
    thumbnail.placeholder = ctx->theme->surface.item;
    thumbnail.content = base;
    return reach_window_thumbnail_push(commands, &group, &thumbnail);
}

void reach_stage_update_hover_pill(reach_stage *stage, double now)
{
    if (stage == nullptr)
    {
        return;
    }
    const reach_stage_state *state = &stage->state;
    if (state->closing)
    {
        reach_motion_set(&stage->hover_pill_opacity, 0.0f);
        return;
    }

    int32_t resting = !reach_stage_track_active(stage, REACH_STAGE_ANIMATION_PROGRESS) &&
                      !reach_stage_track_active(stage, REACH_STAGE_ANIMATION_PAGE);
    if (!resting || now >= stage->hover_pill_fade_at)
        stage->hover_pill_fade_at = 0.0;
    const reach_stage_tile *tile =
        resting && state->has_hover && state->hover_index < state->tile_count
            ? &state->tiles[state->hover_index]
            : nullptr;
    if (tile != nullptr && tile->departing)
        tile = nullptr;

    if (tile != nullptr)
    {
        float scale = reach_stage_dpi_scale(stage);
        float inset = (REACH_STAGE_TILE_MARGIN + REACH_SELECTION_PILL_INSET) * scale;
        reach_rect_f32 target = {tile->target_rect.x - inset, tile->target_rect.y - inset,
                                 tile->target_rect.width + inset * 2.0f,
                                 tile->target_rect.height + inset * 2.0f};
        int32_t shown = stage->hover_pill_opacity.to > 0.0f ||
                        reach_motion_value_at(&stage->hover_pill_opacity, now) > 0.0f;
        reach_selection_pill_retarget(&stage->hover_pill, target, state->hover_index,
                                      shown ? REACH_SELECTION_PILL_STEP : REACH_SELECTION_PILL_SET,
                                      now);
        if (stage->hover_pill_opacity.to != 1.0f)
            reach_motion_animate_spec_to_at(&stage->hover_pill_opacity, 1.0f,
                                            reach_motion_preset_spec(REACH_MOTION_PRESET_FADE_IN),
                                            now);
    }
    else if (stage->hover_pill_fade_at <= 0.0 && stage->hover_pill_opacity.to != 0.0f)
    {
        reach_motion_animate_spec_to_at(&stage->hover_pill_opacity, 0.0f,
                                        reach_motion_preset_spec(REACH_MOTION_PRESET_FADE_OUT),
                                        now);
    }
}

static float reach_stage_hover_pill_radius(const reach_stage *stage,
                                           const reach_stage_render_context *ctx)
{
    float width = 0.0f, height = 0.0f, unused = 0.0f;
    (void)reach_motion_range(&stage->hover_pill.rect.width, &width, &unused);
    (void)reach_motion_range(&stage->hover_pill.rect.height, &height, &unused);
    return fminf(REACH_RADIUS_SMALL * ctx->dpi_scale, fmaxf(0.0f, fminf(width, height) * 0.5f));
}

static reach_result reach_stage_push_compositor_hover_pill(const reach_stage *stage,
                                                           const reach_stage_render_context *ctx,
                                                           double now,
                                                           reach_render_command_buffer *commands)
{
    if (stage->state.closing || (stage->hover_pill_opacity.to <= 0.0f &&
                                 reach_motion_value_at(&stage->hover_pill_opacity, now) <= 0.0f))
        return REACH_OK;
    float width = 0.0f, height = 0.0f, unused = 0.0f;
    if (reach_motion_range(&stage->hover_pill.rect.width, &unused, &width) != REACH_OK ||
        reach_motion_range(&stage->hover_pill.rect.height, &unused, &height) != REACH_OK)
        return REACH_OK;
    reach_render_group pill = {};
    pill.id = reach_stage_group_id(REACH_STAGE_GROUP_HOVER_PILL, 0);
    pill.bounds = {0.0f, 0.0f, fmaxf(1.0f, ceilf(width)), fmaxf(1.0f, ceilf(height))};
    pill.opacity = reach_motion_clamp(&stage->hover_pill_opacity, 0.0f, 1.0f);
    const reach_rect_motion local = reach_stage_local_rect(&stage->hover_pill.rect, ctx->bounds);
    return reach_render_push_rect_motion(commands, &pill, &local,
                                         reach_stage_hover_pill_radius(stage, ctx),
                                         ctx->theme->accent.fill);
}

int32_t reach_stage_hover_pill_moving(const reach_stage *stage)
{
    const reach_rect_motion *rect = &stage->hover_pill.rect;
    return reach_motion_active(&stage->hover_pill_opacity) || reach_motion_active(&rect->x) ||
           reach_motion_active(&rect->y) || reach_motion_active(&rect->width) ||
           reach_motion_active(&rect->height);
}

static reach_rect_f32 reach_stage_local_rect_f32(reach_rect_f32 rect, reach_rect_f32 bounds)
{
    rect.x -= bounds.x;
    rect.y -= bounds.y;
    return rect;
}

static reach_motion reach_stage_presented_motion(const reach_stage *stage,
                                                 const reach_motion *motion, double now)
{
    reach_motion presented = *motion;
    if (stage->compositor_sampled || !reach_motion_active_at(motion, now))
        reach_motion_set(&presented, reach_motion_value_at(motion, now));
    return presented;
}

static reach_motion reach_stage_motion_between(const reach_motion *progress, float from, float to)
{
    return reach_motion_affine(progress, to - from, from);
}

static size_t reach_stage_collect_workspace_icons(const reach_stage *stage,
                                                  reach_workspace_id workspace, uint64_t *out_icons,
                                                  size_t capacity)
{
    if (stage == nullptr || stage->windows == nullptr || stage->icons == nullptr ||
        out_icons == nullptr || capacity == 0)
    {
        return 0;
    }
    std::vector<uintptr_t> windows(reach_window_tracking_window_count(stage->windows));
    size_t count = reach_window_tracking_collect_workspace_windows(stage->windows, workspace,
                                                                   windows.data(), windows.size());
    size_t found = 0;
    for (size_t index = 0; index < count && found < capacity; ++index)
    {
        const reach_window_snapshot *snapshot =
            reach_window_tracking_window_by_id(stage->windows, windows[index]);
        if (snapshot == nullptr || snapshot->id == stage->display.desktop_window)
        {
            continue;
        }
        uint64_t icon = reach_icon_service_lookup(stage->icons, snapshot->window_icon_ref,
                                                  stage->display.icon_size_px);
        if (!icon)
            icon = reach_icon_service_lookup(stage->icons, snapshot->icon_ref,
                                             stage->display.icon_size_px);
        if (icon == 0)
        {
            continue;
        }
        out_icons[found++] = icon;
    }
    return found;
}

static reach_result reach_stage_push_plus_glyph(reach_render_command_buffer *commands,
                                                reach_rect_f32 rect, float thickness,
                                                reach_color color)
{
    float half = thickness * 0.5f;
    reach_render_command horizontal = {};
    horizontal.type = REACH_RENDER_COMMAND_RECT;
    horizontal.rect = {rect.x + rect.width * 0.25f, rect.y + (rect.height - thickness) * 0.5f,
                       rect.width * 0.5f, thickness};
    horizontal.radius = half;
    horizontal.color = color;
    reach_result result = reach_render_command_buffer_push(commands, &horizontal);
    if (result != REACH_OK)
    {
        return result;
    }
    reach_render_command vertical = {};
    vertical.type = REACH_RENDER_COMMAND_RECT;
    vertical.rect = {rect.x + (rect.width - thickness) * 0.5f, rect.y + rect.height * 0.25f,
                     thickness, rect.height * 0.5f};
    vertical.radius = half;
    vertical.color = color;
    return reach_render_command_buffer_push(commands, &vertical);
}

static void reach_stage_fade_highlight(reach_motion *motion, int32_t on, double now)
{
    const float target = on ? 1.0f : 0.0f;
    if (motion->to == target)
        return;
    reach_motion_animate_spec_to_at(
        motion, target,
        reach_motion_preset_spec(on ? REACH_MOTION_PRESET_FADE_IN : REACH_MOTION_PRESET_FADE_OUT),
        now);
}

void reach_stage_update_workspace_highlights(reach_stage *stage, double now)
{
    if (stage == nullptr)
    {
        return;
    }
    reach_motion highlight[REACH_MAX_WORKSPACES] = {};
    reach_motion close[REACH_MAX_WORKSPACES] = {};
    for (size_t index = 0; index < stage->workspace_count; ++index)
    {
        reach_motion_set(&highlight[index], 0.0f);
        reach_motion_set(&close[index], 0.0f);
        for (size_t previous = 0; previous < stage->workspace_feedback_count; ++previous)
        {
            if (stage->workspace_feedback_ids[previous] == stage->workspace_ids[index])
            {
                highlight[index] = stage->workspace_highlight[previous];
                close[index] = stage->workspace_close_highlight[previous];
            }
        }
        const int32_t dropping =
            stage->dragged_tile_index != SIZE_MAX && stage->drag_drop_workspace_index == index;
        reach_stage_fade_highlight(&highlight[index],
                                   index == stage->active_workspace_index ||
                                       index == stage->workspace_hover_index || dropping,
                                   now);
        reach_stage_fade_highlight(&close[index], index == stage->workspace_close_hover_index, now);
        stage->workspace_feedback_ids[index] = stage->workspace_ids[index];
    }
    for (size_t index = 0; index < stage->workspace_count; ++index)
    {
        stage->workspace_highlight[index] = highlight[index];
        stage->workspace_close_highlight[index] = close[index];
    }
    stage->workspace_feedback_count = stage->workspace_count;
    reach_stage_fade_highlight(
        &stage->workspace_add_highlight,
        stage->workspace_add_hovered != 0 ||
            (stage->dragged_tile_index != SIZE_MAX && stage->drag_drop_add != 0),
        now);
}

void reach_stage_prepare_surface(reach_stage *stage, float dpi_scale,
                                 const reach_text_measure_port *text_measure)
{
    if (stage == nullptr)
    {
        return;
    }
    float scale = dpi_scale > 0.0f ? dpi_scale : reach_stage_dpi_scale(stage);
    reach_rect_f32 container = reach_stage_pill_container_bounds(&stage->state);
    for (size_t index = 0; index < stage->state.tile_count; ++index)
    {
        reach_stage_tile *tile = &stage->state.tiles[index];
        if (reach_stage_tile_fading(tile))
        {
            tile->pill_width = 0.0f;
            tile->pill_width_tile_width = 0.0f;
            tile->pill_width_dpi_scale = 0.0f;
            continue;
        }
        if (tile->pill_width <= 0.0f || tile->pill_width_tile_width != container.width ||
            tile->pill_width_dpi_scale != scale)
        {
            tile->pill_width =
                reach_stage_tile_pill_width(tile, container.width, scale, text_measure);
            tile->pill_width_tile_width = container.width;
            tile->pill_width_dpi_scale = scale;
        }
    }
    if (stage->workspace_icons_dirty && stage->windows != nullptr && stage->icons != nullptr)
    {
        std::vector<uintptr_t> windows(reach_window_tracking_window_count(stage->windows));
        for (size_t workspace = 0; workspace < stage->workspace_count; ++workspace)
        {
            size_t count = reach_window_tracking_collect_workspace_windows(
                stage->windows, stage->workspace_ids[workspace], windows.data(), windows.size());
            for (size_t index = 0; index < count; ++index)
            {
                const reach_window_snapshot *snapshot =
                    reach_window_tracking_window_by_id(stage->windows, windows[index]);
                if (snapshot == nullptr || snapshot->id == stage->display.desktop_window)
                {
                    continue;
                }
                reach_icon_service_prefetch(stage->icons, snapshot->window_icon_ref,
                                            stage->display.icon_size_px);
                reach_icon_service_prefetch(stage->icons, snapshot->icon_ref,
                                            stage->display.icon_size_px);
            }
        }
        stage->workspace_icons_dirty = 0;
    }
    double now = reach_motion_now_seconds();
    reach_stage_update_hover_pill(stage, now);
    reach_stage_update_workspace_highlights(stage, now);
    reach_stage_prepare_frame(stage, now);
}

static reach_result reach_stage_push_child(reach_render_command_buffer *commands,
                                           reach_render_group group,
                                           const reach_render_command *content, size_t count)
{
    uint64_t parent_id = reach_render_command_buffer_current_group(commands);
    group.parent_id = parent_id;
    reach_result result = reach_render_command_buffer_push_group(commands, &group, &parent_id);
    if (result != REACH_OK)
    {
        return result;
    }
    for (size_t index = 0; index < count && result == REACH_OK; ++index)
        result = reach_render_command_buffer_push(commands, &content[index]);
    reach_render_command_buffer_pop_group(commands, parent_id);
    return result;
}

static reach_render_group reach_stage_tint_group(uint64_t id, reach_rect_f32 bounds,
                                                 reach_color from, reach_color to,
                                                 const reach_motion *progress)
{
    reach_render_group group = {};
    group.id = id;
    group.bounds = {floorf(bounds.x), floorf(bounds.y), 0.0f, 0.0f};
    group.bounds.width = ceilf(bounds.x + bounds.width) - group.bounds.x;
    group.bounds.height = ceilf(bounds.y + bounds.height) - group.bounds.y;
    reach_motion_set(&group.opacity, 1.0f);
    reach_motion_set(&group.scale, 1.0f);
    reach_motion clamped = reach_motion_clamp(progress, 0.0f, 1.0f);
    reach_ui_color_feedback_apply(&group, from, to, &clamped);
    return group;
}

static reach_result reach_stage_push_tinted(reach_render_command_buffer *commands, uint64_t id,
                                            reach_color from, reach_color to,
                                            const reach_motion *progress,
                                            reach_render_command content)
{
    content.color = {1.0f, 1.0f, 1.0f, 1.0f};
    content.text_color = content.color;
    return reach_stage_push_child(
        commands, reach_stage_tint_group(id, content.rect, from, to, progress), &content, 1);
}

static reach_render_command reach_stage_workspace_index_label(const reach_stage_render_context *ctx,
                                                              reach_rect_f32 rect, size_t index,
                                                              reach_color color, float text_size,
                                                              int32_t weight, int32_t alignment)
{
    uint16_t text[8] = {};
    uint16_t reversed[8] = {};
    size_t length = 0;
    size_t value = index + 1;
    while (value > 0 && length < 8)
    {
        reversed[length++] = (uint16_t)('0' + value % 10);
        value /= 10;
    }
    for (size_t at = 0; at < length; ++at)
    {
        text[at] = reversed[length - 1 - at];
    }
    reach_render_command command = {};
    command.type = REACH_RENDER_COMMAND_TEXT;
    command.rect = rect;
    command.text_size = reach_stage_scaled(ctx, text_size);
    command.text_weight = weight;
    command.text_alignment = alignment;
    command.text_ellipsis = 0;
    command.color = color;
    command.text_color = color;
    (void)reach_copy_utf16(command.text, 260, text);
    return command;
}

static reach_motion reach_stage_progress_motion(const reach_stage *stage, double now);

static reach_rect_f32 reach_stage_desktop_thumbnail_source(const reach_stage *stage,
                                                           reach_rect_f32 card_rect)
{
    reach_rect_f32 primary =
        stage->display.primary_bounds.width > 0.0f && stage->display.primary_bounds.height > 0.0f
            ? stage->display.primary_bounds
            : stage->state.bounds;
    if (primary.width <= 0.0f || primary.height <= 0.0f || card_rect.width <= 0.0f ||
        card_rect.height <= 0.0f)
    {
        return primary;
    }
    const float source_aspect = primary.width / primary.height;
    const float target_aspect = card_rect.width / card_rect.height;
    if (source_aspect > target_aspect)
    {
        const float width =
            fminf(primary.width, fmaxf(1.0f, roundf(primary.height * target_aspect)));
        return {primary.x + floorf((primary.width - width) * 0.5f), primary.y, width,
                primary.height};
    }
    if (source_aspect < target_aspect)
    {
        const float height =
            fminf(primary.height, fmaxf(1.0f, roundf(primary.width / target_aspect)));
        return {primary.x, primary.y + floorf((primary.height - height) * 0.5f), primary.width,
                height};
    }
    return primary;
}

static reach_result reach_stage_push_workspace_bar(const reach_stage *stage,
                                                   const reach_stage_render_context *ctx,
                                                   double now,
                                                   reach_render_command_buffer *commands)
{
    const reach_theme *theme = ctx->theme;
    reach_rect_f32 collapsed = stage->workspace_bar_rect;
    reach_rect_f32 expanded = stage->workspace_bar_expanded_rect;
    if (collapsed.width <= 0.0f || collapsed.height <= 0.0f || expanded.width <= 0.0f ||
        expanded.height <= 0.0f)
    {
        return REACH_OK;
    }
    reach_motion progress = reach_stage_progress_motion(stage, now);
    if (!reach_stage_motion_visible(&progress))
    {
        return REACH_OK;
    }
    reach_motion expand = reach_stage_presented_motion(stage, &stage->workspace_bar_expand, now);
    expand = reach_motion_clamp(&expand, 0.0f, 1.0f);
    float rest = reach_motion_value_at(&expand, reach_motion_deadline(&expand));
    reach_motion collapsed_alpha = reach_motion_affine(&expand, -2.0f, 1.0f);
    collapsed_alpha = reach_motion_clamp(&collapsed_alpha, 0.0f, 1.0f);
    float scale = ctx->dpi_scale > 0.0f ? ctx->dpi_scale : 1.0f;
    reach_shadow_pad shadow_pad = theme->shadow.blur > 0.0f && theme->shadow.color.a > 0.0f
                                      ? reach_theme_shadow_pad(&theme->shadow, ctx->dpi_scale)
                                      : reach_shadow_pad{};
    const float pad_l = ceilf(shadow_pad.left);
    const float pad_t = ceilf(shadow_pad.top);
    const float pad_r = ceilf(shadow_pad.right);
    const float pad_b = ceilf(shadow_pad.bottom);
    float line_travel = reach_stage_workspace_bar_line_y(stage, 1.0f) -
                        reach_stage_workspace_bar_line_y(stage, 0.0f);
    float line_y = reach_stage_workspace_bar_line_y(stage, rest);
    reach_rect_f32 line_rect =
        reach_ui_horizontal_separator_bounds(collapsed.x, line_y - 1.0f, collapsed.width);
    reach_rect_f32 line_local = reach_stage_local_rect_f32(line_rect, ctx->bounds);
    line_local.y = roundf(line_local.y);
    line_local.height = roundf(line_local.height);
    if (line_local.width <= 0.0f || line_local.height <= 0.0f)
    {
        return REACH_OK;
    }
    reach_rect_f32 full_bounds = {0.0f, 0.0f, ctx->bounds.width, ctx->bounds.height};

    reach_render_group bar_group = {};
    bar_group.id = reach_stage_group_id(REACH_STAGE_GROUP_WORKSPACE_BAR, 0);
    bar_group.bounds = full_bounds;
    bar_group.opacity = progress;
    reach_result result = reach_render_command_buffer_begin_group(commands, &bar_group);
    if (result != REACH_OK)
    {
        return result;
    }
    reach_render_command_buffer_end_group(commands);

    reach_render_group line_group = {};
    line_group.id = reach_stage_group_id(REACH_STAGE_GROUP_WORKSPACE_BAR, 2);
    line_group.parent_id = bar_group.id;
    line_group.bounds = line_local;
    line_group.y = reach_motion_affine(&expand, line_travel, -line_travel * rest);
    reach_motion_set(&line_group.opacity, 1.0f);
    result = reach_render_command_buffer_begin_group(commands, &line_group);
    if (result == REACH_OK)
    {
        result = reach_ui_separator_render(commands, line_local, theme->text.secondary);
    }
    reach_render_command_buffer_end_group(commands);
    if (result != REACH_OK)
    {
        return result;
    }

    if (reach_stage_motion_visible(&collapsed_alpha))
    {
        reach_render_group collapsed_group = {};
        collapsed_group.id = reach_stage_group_id(REACH_STAGE_GROUP_WORKSPACE_BAR, 1);
        collapsed_group.parent_id = bar_group.id;
        collapsed_group.bounds = full_bounds;
        collapsed_group.opacity = collapsed_alpha;
        result = reach_render_command_buffer_begin_group(commands, &collapsed_group);
        if (result != REACH_OK)
        {
            return result;
        }
        for (size_t index = 0; index < stage->workspace_count && result == REACH_OK; ++index)
        {
            reach_rect_f32 button =
                reach_stage_workspace_collapsed_indicator_rect(stage, index, scale);
            button = reach_stage_local_rect_f32(button, ctx->bounds);
            int32_t active = index == stage->active_workspace_index;
            int32_t weight = active ? REACH_TEXT_WEIGHT_BOLD : REACH_TEXT_WEIGHT_SEMIBOLD;
            reach_render_command label = reach_stage_workspace_index_label(
                ctx, button, index, theme->text.secondary, REACH_TEXT_SIZE_MEDIUM, weight,
                REACH_TEXT_ALIGNMENT_CENTER);
            reach_motion highlight =
                reach_stage_presented_motion(stage, &stage->workspace_highlight[index], now);
            result = reach_stage_push_tinted(
                commands,
                reach_stage_group_id(REACH_STAGE_GROUP_WORKSPACE_INDICATOR,
                                     stage->workspace_ids[index]),
                theme->text.secondary, theme->text.primary, &highlight, label);
        }
        reach_render_command_buffer_end_group(commands);
        if (result != REACH_OK)
        {
            return result;
        }
    }

    if (reach_stage_motion_visible(&expand))
    {
        const size_t dragged = reach_stage_dragged_workspace_index(stage);
        for (size_t order = 0; order < stage->workspace_count && result == REACH_OK; ++order)
        {
            size_t index = order;
            if (dragged < stage->workspace_count && order >= dragged)
            {
                index = order + 1 < stage->workspace_count ? order + 1 : dragged;
            }
            reach_rect_f32 card = stage->workspace_cards[index];
            if (card.width <= 0.0f || card.height <= 0.0f)
            {
                continue;
            }
            reach_rect_f32 card_local = reach_stage_local_rect_f32(card, ctx->bounds);
            float bounds_width = ceilf(card_local.width + pad_l + pad_r);
            float bounds_height = ceilf(card_local.height + pad_t + pad_b);
            if (bounds_width <= 0.0f || bounds_height <= 0.0f)
            {
                continue;
            }
            reach_rect_f32 collapsed_button =
                reach_stage_workspace_collapsed_indicator_rect(stage, index, scale);
            reach_rect_f32 collapsed_local =
                reach_stage_local_rect_f32(collapsed_button, ctx->bounds);
            float start_scale = fmaxf(0.25f, collapsed_local.height / card_local.height);
            float start_center_x = collapsed_local.x + collapsed_local.width * 0.5f;
            float start_center_y = collapsed_local.y + collapsed_local.height * 0.5f;
            float end_center_x = card_local.x + card_local.width * 0.5f;
            float end_center_y = card_local.y + card_local.height * 0.5f;
            float offset_x = pad_l + card_local.width * 0.5f;
            float offset_y = pad_t + card_local.height * 0.5f;

            uint64_t key = stage->workspace_ids[index];
            reach_motion center =
                reach_reorder_offset(&stage->workspace_card_centers[index], &stage->workspace_drag,
                                     key, card.x + card.width * 0.5f);
            center = reach_stage_presented_motion(stage, &center, now);
            reach_motion width = reach_reorder_offset(&stage->workspace_card_widths[index], nullptr,
                                                      key, card.width);
            width = reach_stage_presented_motion(stage, &width, now);

            reach_render_group slot_group = {};
            slot_group.id =
                reach_stage_group_id(REACH_STAGE_GROUP_WORKSPACE_SLOT, stage->workspace_ids[index]);
            slot_group.parent_id = bar_group.id;
            slot_group.bounds = {0.0f, 0.0f, bounds_width, bounds_height};
            slot_group.x = reach_motion_affine(&center, 1.0f, end_center_x);
            reach_motion_set(&slot_group.y, end_center_y);
            slot_group.scale = reach_motion_affine(&width, 1.0f / card_local.width, 1.0f);
            slot_group.scale_y = slot_group.scale;
            result = reach_render_command_buffer_begin_group(commands, &slot_group);
            reach_render_command_buffer_end_group(commands);
            if (result != REACH_OK)
            {
                return result;
            }

            reach_render_group card_group = {};
            card_group.id =
                reach_stage_group_id(REACH_STAGE_GROUP_WORKSPACE_CARD, stage->workspace_ids[index]);
            card_group.parent_id = slot_group.id;
            card_group.bounds = {0.0f, 0.0f, bounds_width, bounds_height};
            card_group.x = reach_stage_motion_between(
                &expand, start_center_x - end_center_x - offset_x * start_scale, -offset_x);
            card_group.y = reach_stage_motion_between(
                &expand, start_center_y - end_center_y - offset_y * start_scale, -offset_y);
            card_group.scale = reach_stage_motion_between(&expand, start_scale, 1.0f);
            card_group.scale_y = card_group.scale;
            card_group.opacity = expand;
            result = reach_render_command_buffer_begin_group(commands, &card_group);
            if (result != REACH_OK)
            {
                return result;
            }
            reach_motion highlight =
                reach_stage_presented_motion(stage, &stage->workspace_highlight[index], now);
            float content_scale =
                REACH_STAGE_WORKSPACE_CARD_WIDTH * scale > 0.0f
                    ? card_local.width / (REACH_STAGE_WORKSPACE_CARD_WIDTH * scale)
                    : 1.0f;
            reach_rect_f32 card_rect = reach_render_pixel_aligned_rect(
                {pad_l, pad_t, card_local.width, card_local.height});
            float card_radius = fminf(REACH_RADIUS_SMALL * scale, card_rect.height * 0.5f);
            reach_render_command shape = {};
            shape.type = REACH_RENDER_COMMAND_RECT;
            shape.rect = card_rect;
            shape.radius = card_radius;
            result = reach_render_push_shadow(commands, &shape, &theme->shadow, scale);
            if (result == REACH_OK && stage->display.desktop_window == 0)
            {
                reach_render_command fallback = shape;
                fallback.color = theme->surface.item;
                fallback.color.a = 1.0f;
                result = reach_render_command_buffer_push(commands, &fallback);
            }
            reach_render_command_buffer_end_group(commands);
            if (result == REACH_OK && stage->display.desktop_window != 0 &&
                card_rect.width > 0.0f && card_rect.height > 0.0f)
            {
                reach_render_group thumb = {};
                thumb.id = reach_stage_group_id(REACH_STAGE_GROUP_WORKSPACE_THUMBNAIL,
                                                stage->workspace_ids[index]);
                thumb.parent_id = card_group.id;
                thumb.bounds = {0.0f, 0.0f, fmaxf(1.0f, ceilf(card_rect.width)),
                                fmaxf(1.0f, ceilf(card_rect.height))};
                reach_motion_set(&thumb.x, card_rect.x);
                reach_motion_set(&thumb.y, card_rect.y);
                reach_motion_set(&thumb.opacity, 1.0f);
                reach_motion_set(&thumb.scale, 1.0f);
                thumb.has_clip = 1;
                thumb.clip = card_rect;
                thumb.clip_radius = card_radius;
                reach_window_thumbnail thumbnail = {};
                thumbnail.window = stage->display.desktop_window;
                thumbnail.placeholder = theme->surface.item;
                thumbnail.content = {0.0f, 0.0f, card_rect.width, card_rect.height};
                thumbnail.source_screen = reach_stage_desktop_thumbnail_source(stage, card_rect);
                result = reach_window_thumbnail_push(commands, &thumb, &thumbnail);
            }
            if (result == REACH_OK && reach_stage_motion_visible(&highlight))
            {
                float card_border = reach_line_thickness(2.0f * scale);
                reach_render_command border_ring = shape;
                border_ring.fill_gradient = REACH_RENDER_FILL_BORDER_RING;
                border_ring.color = theme->accent.fill;
                border_ring.clip_rect = {card_rect.x + card_border, card_rect.y + card_border,
                                         fmaxf(0.0f, card_rect.width - card_border * 2.0f),
                                         fmaxf(0.0f, card_rect.height - card_border * 2.0f)};
                border_ring.clip_radius = fmaxf(0.0f, card_radius - card_border);
                reach_render_group border_group = {};
                border_group.id = reach_stage_group_id(REACH_STAGE_GROUP_WORKSPACE_BORDER,
                                                       stage->workspace_ids[index]);
                border_group.parent_id = card_group.id;
                border_group.bounds = card_group.bounds;
                border_group.opacity = reach_motion_clamp(&highlight, 0.0f, 1.0f);
                reach_motion_set(&border_group.scale, 1.0f);
                result = reach_stage_push_grouped(commands, &border_group, &border_ring);
            }
            if (result != REACH_OK)
            {
                return result;
            }
            reach_render_group content = {};
            content.id = reach_stage_group_id(REACH_STAGE_GROUP_WORKSPACE_CONTENT,
                                              stage->workspace_ids[index]);
            content.parent_id = card_group.id;
            content.bounds = card_group.bounds;
            reach_motion_set(&content.opacity, 1.0f);
            reach_motion_set(&content.scale, 1.0f);
            result = reach_render_command_buffer_begin_group(commands, &content);
            if (result != REACH_OK)
            {
                return result;
            }
            uint64_t icons[REACH_STAGE_WORKSPACE_MAX_ICONS] = {};
            size_t icon_count = reach_stage_collect_workspace_icons(
                stage, stage->workspace_ids[index], icons, REACH_STAGE_WORKSPACE_MAX_ICONS);
            if (result == REACH_OK && icon_count > 0)
            {
                size_t columns = icon_count < REACH_STAGE_WORKSPACE_ICON_COLUMNS
                                     ? icon_count
                                     : REACH_STAGE_WORKSPACE_ICON_COLUMNS;
                size_t rows = (icon_count + REACH_STAGE_WORKSPACE_ICON_COLUMNS - 1) /
                              REACH_STAGE_WORKSPACE_ICON_COLUMNS;
                float icon_size = REACH_STAGE_WORKSPACE_ICON_SIZE * scale * content_scale;
                float gap = icon_size * 0.25f;
                float step = icon_size + gap;
                float start_x = pad_l + (card_local.width - ((float)columns * step - gap)) * 0.5f;
                float start_y =
                    pad_t + card_local.height * 0.55f - ((float)rows * step - gap) * 0.5f;
                for (size_t at = 0; at < icon_count && result == REACH_OK; ++at)
                {
                    reach_render_command icon = {};
                    icon.type = REACH_RENDER_COMMAND_ICON;
                    icon.rect = {start_x + (float)(at % REACH_STAGE_WORKSPACE_ICON_COLUMNS) * step,
                                 start_y + (float)(at / REACH_STAGE_WORKSPACE_ICON_COLUMNS) * step,
                                 icon_size, icon_size};
                    icon.icon_id = icons[at];
                    icon.color = theme->text.primary;
                    result = reach_render_command_buffer_push(commands, &icon);
                }
            }
            float label_inset = 8.0f * scale * content_scale;
            float label_height = 18.0f * scale * content_scale;
            reach_rect_f32 label_rect = {pad_l + label_inset, pad_t + label_inset * 0.5f,
                                         card_local.width - label_inset * 2.0f, label_height};
            if (result == REACH_OK)
            {
                reach_render_command label = reach_stage_workspace_index_label(
                    ctx, label_rect, index, theme->text.secondary, REACH_TEXT_SIZE_SMALL,
                    index == stage->active_workspace_index ? REACH_TEXT_WEIGHT_BOLD
                                                           : REACH_TEXT_WEIGHT_SEMIBOLD,
                    REACH_TEXT_ALIGNMENT_LEADING);
                result = reach_stage_push_tinted(
                    commands,
                    reach_stage_group_id(REACH_STAGE_GROUP_WORKSPACE_LABEL,
                                         stage->workspace_ids[index]),
                    theme->text.secondary, theme->text.primary, &highlight, label);
            }
            if (result == REACH_OK && stage->workspace_count > 1 &&
                stage->workspace_close_buttons[index].width > 0.0f)
            {
                reach_rect_f32 close_absolute = stage->workspace_close_buttons[index];
                reach_rect_f32 close = {pad_l + close_absolute.x - card.x,
                                        pad_t + close_absolute.y - card.y, close_absolute.width,
                                        close_absolute.height};
                reach_motion close_highlight = reach_stage_presented_motion(
                    stage, &stage->workspace_close_highlight[index], now);
                if (reach_stage_motion_visible(&close_highlight))
                {
                    reach_render_command backing = {};
                    backing.type = REACH_RENDER_COMMAND_RECT;
                    backing.rect = close;
                    backing.radius = close.height * 0.5f;
                    backing.color = theme->fill.secondary;
                    reach_render_group fade = {};
                    fade.id = reach_stage_group_id(REACH_STAGE_GROUP_WORKSPACE_CLOSE_BACKING,
                                                   stage->workspace_ids[index]);
                    fade.bounds = close;
                    reach_motion_set(&fade.scale, 1.0f);
                    fade.opacity = reach_motion_clamp(&close_highlight, 0.0f, 1.0f);
                    result = reach_stage_push_child(commands, fade, &backing, 1);
                }
                if (result == REACH_OK)
                {
                    float glyph_size = close.width * 0.5f;
                    reach_render_command glyph = {};
                    glyph.type = REACH_RENDER_COMMAND_VECTOR_ICON;
                    glyph.icon_id = REACH_VECTOR_ICON_CLOSE;
                    glyph.rect = {close.x + (close.width - glyph_size) * 0.5f,
                                  close.y + (close.height - glyph_size) * 0.5f, glyph_size,
                                  glyph_size};
                    result = reach_stage_push_tinted(
                        commands,
                        reach_stage_group_id(REACH_STAGE_GROUP_WORKSPACE_CLOSE_GLYPH,
                                             stage->workspace_ids[index]),
                        theme->text.secondary, theme->text.primary, &close_highlight, glyph);
                }
            }
            reach_render_command_buffer_end_group(commands);
        }
    }

    if (result == REACH_OK && reach_stage_can_add_workspace(stage))
    {
        reach_rect_f32 collapsed_plus = reach_stage_workspace_collapsed_plus_rect(stage, scale);
        reach_rect_f32 expanded_plus = stage->workspace_add_button;
        if (collapsed_plus.width > 0.0f && collapsed_plus.height > 0.0f &&
            expanded_plus.width > 0.0f && expanded_plus.height > 0.0f)
        {
            reach_rect_f32 collapsed_local =
                reach_stage_local_rect_f32(collapsed_plus, ctx->bounds);
            reach_rect_f32 expanded_local = reach_stage_local_rect_f32(expanded_plus, ctx->bounds);
            reach_rect_motion add = {};
            add.x = reach_stage_motion_between(&expand, collapsed_local.x, expanded_local.x);
            add.y = reach_stage_motion_between(&expand, collapsed_local.y, expanded_local.y);
            add.width =
                reach_stage_motion_between(&expand, collapsed_local.width, expanded_local.width);
            add.height =
                reach_stage_motion_between(&expand, collapsed_local.height, expanded_local.height);
            reach_motion highlight =
                reach_stage_presented_motion(stage, &stage->workspace_add_highlight, now);
            const float add_radius =
                fminf(collapsed_local.width * 0.5f, REACH_RADIUS_SMALL * scale);
            result = reach_ui_motion_background_render(
                commands, &add, add_radius, 0.0f, theme->fill.secondary, theme->fill.secondary,
                nullptr, scale, reach_stage_group_id(REACH_STAGE_GROUP_WORKSPACE_ADD, 0),
                bar_group.id, {});
            if (result == REACH_OK && reach_stage_motion_visible(&highlight))
            {
                reach_render_group fade = {};
                fade.id = reach_stage_group_id(REACH_STAGE_GROUP_WORKSPACE_ADD_HIGHLIGHT, 0);
                fade.parent_id = bar_group.id;
                fade.bounds = full_bounds;
                fade.opacity = reach_motion_clamp(&highlight, 0.0f, 1.0f);
                result = reach_render_command_buffer_begin_group(commands, &fade);
                reach_render_command_buffer_end_group(commands);
                if (result == REACH_OK)
                    result = reach_ui_motion_background_render(
                        commands, &add, add_radius, 0.0f, theme->accent.fill, theme->accent.fill,
                        nullptr, scale,
                        reach_stage_group_id(REACH_STAGE_GROUP_WORKSPACE_ADD_HIGHLIGHT, 8), fade.id,
                        {});
            }
            if (result != REACH_OK)
            {
                return result;
            }
            reach_rect_f32 add_rest =
                reach_rect_motion_value_at(&add, reach_motion_deadline(&expand));
            float glyph_size = fminf(add_rest.width, add_rest.height) * 0.5f;
            reach_rect_f32 glyph = {add_rest.x + (add_rest.width - glyph_size) * 0.5f,
                                    add_rest.y + (add_rest.height - glyph_size) * 0.5f, glyph_size,
                                    glyph_size};
            float glyph_travel = expanded_local.y + expanded_local.height * 0.5f -
                                 collapsed_local.y - collapsed_local.height * 0.5f;
            reach_render_group glyph_group = {};
            glyph_group.id = reach_stage_group_id(REACH_STAGE_GROUP_WORKSPACE_ADD, 8);
            glyph_group.parent_id = bar_group.id;
            glyph_group.bounds = {floorf(glyph.x), floorf(glyph.y), 0.0f, 0.0f};
            glyph_group.bounds.width = ceilf(glyph.x + glyph.width) - glyph_group.bounds.x;
            glyph_group.bounds.height = ceilf(glyph.y + glyph.height) - glyph_group.bounds.y;
            glyph_group.y = reach_motion_affine(&expand, glyph_travel, -glyph_travel * rest);
            reach_ui_color_feedback_apply(&glyph_group, theme->text.primary, theme->on_color,
                                          &highlight);
            result = reach_render_command_buffer_begin_group(commands, &glyph_group);
            if (result == REACH_OK)
            {
                result = reach_stage_push_plus_glyph(commands, glyph, fmaxf(1.0f, 2.0f * scale),
                                                     {1.0f, 1.0f, 1.0f, 1.0f});
            }
            reach_render_command_buffer_end_group(commands);
        }
    }
    return result;
}

static reach_result reach_stage_push_dragged_tile(const reach_stage *stage,
                                                  const reach_stage_render_context *ctx, double now,
                                                  reach_render_command_buffer *commands)
{
    const reach_stage_state *state = &stage->state;
    if (!reach_draggable_moved(&stage->tile_drag) || stage->dragged_tile_index >= state->tile_count)
    {
        return REACH_OK;
    }
    const reach_stage_tile *tile = &state->tiles[stage->dragged_tile_index];
    const float width = stage->drag_size.x;
    const float height = stage->drag_size.y;
    if (tile->departing || width <= 0.0f || height <= 0.0f || tile->current_rect.width <= 0.0f)
    {
        return REACH_OK;
    }
    const reach_theme *theme = ctx->theme;
    const float scale = ctx->dpi_scale > 0.0f ? ctx->dpi_scale : 1.0f;
    const reach_point_f32 cursor = {stage->drag_cursor.x - ctx->bounds.x,
                                    stage->drag_cursor.y - ctx->bounds.y};
    const float anchor_x = stage->drag_anchor.x * width;
    const float anchor_y = stage->drag_anchor.y * height;
    const reach_motion drag_scale = reach_stage_presented_motion(stage, &stage->drag_scale, now);
    reach_render_group overlay = {};
    overlay.id = reach_stage_group_id(REACH_STAGE_GROUP_DRAGGED_TILE, tile->window);
    overlay.bounds = {0.0f, 0.0f, ceilf(width), ceilf(height)};
    overlay.x = reach_motion_affine(&drag_scale, -anchor_x, cursor.x);
    overlay.y = reach_motion_affine(&drag_scale, -anchor_y, cursor.y);
    overlay.scale = drag_scale;
    overlay.scale_y = drag_scale;
    reach_motion_set(&overlay.opacity, 1.0f);
    reach_result result = reach_render_command_buffer_begin_group(commands, &overlay);
    reach_render_command_buffer_end_group(commands);
    if (result != REACH_OK)
    {
        return result;
    }
    const reach_rect_f32 local = {0.0f, 0.0f, width, height};
    reach_shadow_pad pad = theme->shadow.blur > 0.0f && theme->shadow.color.a > 0.0f
                               ? reach_theme_shadow_pad(&theme->shadow, scale)
                               : reach_shadow_pad{};
    const float pad_l = ceilf(pad.left);
    const float pad_t = ceilf(pad.top);
    const float pad_r = ceilf(pad.right);
    const float pad_b = ceilf(pad.bottom);
    reach_render_group background = {};
    background.id = reach_stage_group_id(REACH_STAGE_GROUP_DRAGGED_TILE_BACKGROUND, tile->window);
    background.parent_id = overlay.id;
    background.bounds = {-pad_l, -pad_t, ceilf(width) + pad_l + pad_r,
                         ceilf(height) + pad_t + pad_b};
    reach_motion_set(&background.opacity, 1.0f);
    reach_motion_set(&background.scale, 1.0f);
    result = reach_render_command_buffer_begin_group(commands, &background);
    if (result != REACH_OK)
    {
        return result;
    }
    reach_render_command shape = {};
    shape.type = REACH_RENDER_COMMAND_RECT;
    shape.rect = local;
    shape.radius = fminf(REACH_RADIUS_SMALL * scale, local.height * 0.5f);
    shape.glass = theme->glass;
    result =
        reach_render_push_bordered_background(commands, &shape, theme->surface.item, theme->border,
                                              reach_border_thickness(scale), &theme->shadow, scale);
    const int32_t has_thumbnail =
        tile->window != 0 && tile->source_rect.width > 0.0f && tile->source_rect.height > 0.0f;
    if (result == REACH_OK && !has_thumbnail && tile->icon_id != 0)
    {
        const float icon_size = fminf(local.width, local.height) * 0.5f;
        reach_render_command icon = {};
        icon.type = REACH_RENDER_COMMAND_ICON;
        icon.icon_id = tile->icon_id;
        icon.rect = {(local.width - icon_size) * 0.5f, (local.height - icon_size) * 0.5f, icon_size,
                     icon_size};
        icon.color = theme->text.primary;
        result = reach_render_command_buffer_push(commands, &icon);
    }
    reach_render_command_buffer_end_group(commands);
    if (result != REACH_OK || !has_thumbnail)
    {
        return result;
    }
    const reach_rect_f32 source = {0.0f, 0.0f, ceilf(tile->source_rect.width),
                                   ceilf(tile->source_rect.height)};
    reach_render_group thumbnail = {};
    thumbnail.id = reach_stage_group_id(REACH_STAGE_GROUP_THUMBNAIL, tile->window);
    thumbnail.parent_id = overlay.id;
    thumbnail.bounds = source;
    reach_motion_set(&thumbnail.scale, width / source.width);
    reach_motion_set(&thumbnail.scale_y, height / source.height);
    reach_motion_set(&thumbnail.opacity, 1.0f);
    const float radius = fminf(REACH_RADIUS_SMALL * scale, local.height * 0.5f);
    if (reach_render_group_round_clip(&thumbnail, local, source.width, source.height, radius) !=
        REACH_OK)
        return REACH_ERROR;
    reach_window_thumbnail image = {};
    image.window = tile->window;
    image.icon_id = tile->icon_id;
    image.placeholder = theme->surface.item;
    image.content = source;
    return reach_window_thumbnail_push(commands, &thumbnail, &image);
}

static void reach_stage_sampled_motions(const reach_stage *stage, reach_stage_tile_motion *motions)
{
    const reach_stage_state *state = &stage->state;
    for (size_t index = 0; index < state->tile_count; ++index)
    {
        const reach_stage_tile *tile = &state->tiles[index];
        reach_stage_tile_motion *motion = &motions[index];
        *motion = {};
        reach_motion_set(&motion->rect.x, tile->current_rect.x);
        reach_motion_set(&motion->rect.y, tile->current_rect.y);
        reach_motion_set(&motion->rect.width, tile->current_rect.width);
        reach_motion_set(&motion->rect.height, tile->current_rect.height);
        reach_motion_set(&motion->alpha, state->progress * tile->presence);
        reach_motion_set(&motion->presence, tile->presence);
    }
}

static reach_motion reach_stage_progress_motion(const reach_stage *stage, double now)
{
    reach_motion progress = stage->motions[REACH_STAGE_ANIMATION_PROGRESS];
    if (stage->compositor_sampled || !reach_motion_active_at(&progress, now))
        reach_motion_set(&progress, stage->state.progress);
    return reach_motion_clamp(&progress, 0.0f, 1.0f);
}

static reach_result reach_stage_push_compositor_scrim(const reach_stage *stage,
                                                      const reach_stage_render_context *ctx,
                                                      double now,
                                                      reach_render_command_buffer *commands)
{
    reach_render_command scrim = {};
    scrim.type = REACH_RENDER_COMMAND_RECT;
    scrim.rect = reach_stage_fill_base;
    scrim.color = ctx->theme->artwork_scrim;
    reach_render_group group = {};
    group.id = reach_stage_group_id(REACH_STAGE_GROUP_SCRIM, 0);
    group.bounds = reach_stage_fill_base;
    reach_motion_set(&group.x, stage->state.bounds.x - ctx->bounds.x);
    reach_motion_set(&group.y, stage->state.bounds.y - ctx->bounds.y);
    reach_motion_set(&group.scale, stage->state.bounds.width / reach_stage_fill_base.width);
    reach_motion_set(&group.scale_y, stage->state.bounds.height / reach_stage_fill_base.height);
    group.opacity = reach_stage_progress_motion(stage, now);
    return reach_stage_push_grouped(commands, &group, &scrim);
}

static reach_result reach_stage_push_compositor_notice(const reach_stage *stage,
                                                       const reach_stage_render_context *ctx,
                                                       const reach_feature_transition *notice,
                                                       size_t page, float page_offset, double now,
                                                       reach_render_command_buffer *commands)
{
    const reach_theme *theme = ctx->theme;
    reach_render_group container = {};
    container.id = reach_stage_group_id(REACH_STAGE_GROUP_NOTICE, page);
    container.bounds = {0.0f, 0.0f, stage->state.bounds.width, stage->state.bounds.height};
    container.opacity = reach_stage_progress_motion(stage, now);
    const reach_motion slide =
        reach_stage_presented_motion(stage, &stage->motions[REACH_STAGE_ANIMATION_PAGE], now);
    container.x =
        reach_motion_affine(&slide, 1.0f, page_offset + stage->state.bounds.x - ctx->bounds.x);
    reach_motion_set(&container.y, stage->state.bounds.y - ctx->bounds.y);
    reach_result result = reach_render_command_buffer_begin_group(commands, &container);
    reach_render_command_buffer_end_group(commands);
    if (result != REACH_OK)
        return result;

    reach_stage_notice_layout layout = reach_stage_notice_layout_in(ctx, stage->state.bounds);
    const reach_shadow *shadow = &theme->shadow;
    int32_t casts = shadow->blur > 0.0f && shadow->color.a > 0.0f;
    reach_shadow_pad pad =
        casts ? reach_theme_shadow_pad(shadow, ctx->dpi_scale) : reach_shadow_pad{};
    reach_render_group body = {};
    body.id = reach_stage_group_id(REACH_STAGE_GROUP_NOTICE_BODY, page);
    body.parent_id = container.id;
    body.bounds = {layout.block.x - pad.left, layout.block.y - pad.top,
                   layout.block.width + pad.left + pad.right,
                   layout.block.height + pad.top + pad.bottom};
    body.opacity = reach_motion_clamp(&notice->opacity, 0.0f, 1.0f);
    float shrink = 1.0f - notice->rise_scale;
    float centre_x = body.bounds.width * 0.5f * shrink;
    float start_y = reach_stage_notice_rise_distance(stage) + body.bounds.height * 0.5f * shrink;
    body.scale = reach_motion_affine(&notice->rise, shrink, notice->rise_scale);
    body.x = reach_motion_affine(&notice->rise, -centre_x, centre_x);
    body.y = reach_motion_affine(&notice->rise, -start_y, start_y);
    result = reach_render_command_buffer_begin_group(commands, &body);
    reach_render_command_buffer_end_group(commands);
    if (result != REACH_OK)
        return result;

    if (casts)
    {
        reach_render_group shadow_group = {};
        shadow_group.id = reach_stage_group_id(REACH_STAGE_GROUP_NOTICE_SHADOW, page);
        shadow_group.parent_id = body.id;
        shadow_group.bounds = body.bounds;
        reach_motion_set(&shadow_group.blur, shadow->blur * ctx->dpi_scale * 0.5f);
        result = reach_render_command_buffer_begin_group(commands, &shadow_group);
        if (result == REACH_OK)
            result = reach_stage_push_notice_lines(
                ctx, &layout,
                {shadow->offset_x * ctx->dpi_scale, shadow->offset_y * ctx->dpi_scale},
                shadow->color, commands);
        reach_render_command_buffer_end_group(commands);
        if (result != REACH_OK)
            return result;
    }

    reach_render_group text = {};
    text.id = reach_stage_group_id(REACH_STAGE_GROUP_NOTICE_TEXT, page);
    text.parent_id = body.id;
    text.bounds = layout.block;
    result = reach_render_command_buffer_begin_group(commands, &text);
    if (result == REACH_OK)
        result = reach_stage_push_notice_lines(ctx, &layout, {}, {}, commands);
    reach_render_command_buffer_end_group(commands);
    return result;
}

static reach_result reach_stage_push_compositor_notices(const reach_stage *stage,
                                                        const reach_stage_render_context *ctx,
                                                        double now,
                                                        reach_render_command_buffer *commands)
{
    reach_result result = REACH_OK;
    if (reach_feature_transition_visible(&stage->notice))
        result =
            reach_stage_push_compositor_notice(stage, ctx, &stage->notice, 0, 0.0f, now, commands);
    if (result != REACH_OK || !stage->has_departed_notice)
        return result;
    reach_feature_transition departed = stage->notice;
    reach_feature_transition_show(&departed);
    return reach_stage_push_compositor_notice(stage, ctx, &departed, 1,
                                              stage->departed_notice_offset, now, commands);
}

static reach_result reach_stage_push_compositor_scene(const reach_stage *stage,
                                                      const reach_stage_render_context *ctx,
                                                      const reach_stage_tile_motion *motions,
                                                      double now,
                                                      reach_render_command_buffer *commands)
{
    const reach_stage_state *state = &stage->state;
    reach_result result = reach_stage_push_compositor_scrim(stage, ctx, now, commands);
    if (result == REACH_OK)
        result = reach_stage_push_compositor_notices(stage, ctx, now, commands);
    if (result == REACH_OK)
        result = reach_stage_push_compositor_hover_pill(stage, ctx, now, commands);
    int32_t drag_moved = reach_draggable_moved(&stage->tile_drag);
    for (size_t pass = 0; pass < 4 && result == REACH_OK; ++pass)
    {
        for (size_t at = 0; at < state->tile_count && result == REACH_OK; ++at)
        {
            size_t index = pass >= 2 ? state->tile_count - 1 - at : at;
            const reach_stage_tile *tile = &state->tiles[index];
            if ((drag_moved && index == stage->dragged_tile_index) ||
                reach_stage_tile_dropping(tile))
                continue;
            int32_t preferred =
                ctx->preferred_front_window != 0 && tile->window == ctx->preferred_front_window;
            if (preferred != (int32_t)(pass & 1))
                continue;
            if (pass >= 2)
            {
                result =
                    reach_stage_push_compositor_thumbnail(ctx, tile, &motions[index], commands);
                if (result == REACH_OK)
                    result =
                        reach_stage_push_name_pill(stage, ctx, index, &motions[index], commands);
            }
            else if (reach_stage_tile_fading(tile) &&
                     reach_stage_motion_visible(&motions[index].alpha))
            {
                reach_rect_motion rect = reach_stage_local_rect(&motions[index].rect, ctx->bounds);
                result = reach_stage_push_compositor_placeholder(ctx, tile, &rect, &motions[index],
                                                                 now, commands);
            }
        }
    }
    if (result == REACH_OK)
        result = reach_stage_push_workspace_bar(stage, ctx, now, commands);
    for (size_t index = 0; index < state->tile_count && result == REACH_OK; ++index)
    {
        const reach_stage_tile *tile = &state->tiles[index];
        if (!reach_stage_tile_dropping(tile) || !reach_stage_motion_visible(&motions[index].alpha))
            continue;
        result = reach_stage_push_compositor_thumbnail(ctx, tile, &motions[index], commands);
    }
    if (result == REACH_OK)
        result = reach_stage_push_dragged_tile(stage, ctx, now, commands);
    return result;
}

static int32_t reach_stage_tile_secondary_motions_ok(const reach_stage_tile_motion *motion)
{
    reach_motion combined = {};
    return reach_motion_combine(&motion->rect.x, 1.0f, &motion->rect.width, 0.5f, 0.0f,
                                &combined) == REACH_OK &&
           reach_motion_combine(&motion->rect.y, 1.0f, &motion->rect.height, 0.5f, 0.0f,
                                &combined) == REACH_OK;
}

void reach_stage_prepare_frame(reach_stage *stage, double now)
{
    if (stage == nullptr)
        return;
    reach_stage_state *state = &stage->state;
    stage->compositor_sampled = 0;
    stage->compositor_event_seconds = 0.0;
    stage->frame_prepared = 0;
    if (!state->open || state->close_failed)
        return;

    reach_stage_sample_at(stage, now);
    stage->prepared_motions.resize(state->tile_count);
    int32_t sampled = 0;
    for (size_t index = 0; index < state->tile_count && !sampled; ++index)
    {
        if (!reach_stage_tile_motion_at(stage, index, now, &stage->prepared_motions[index]) ||
            !reach_stage_tile_secondary_motions_ok(&stage->prepared_motions[index]))
        {
            sampled = 1;
        }
    }

    if (sampled)
    {
        reach_stage_sampled_motions(stage, stage->prepared_motions.data());
        stage->compositor_sampled = 1;
    }
    else
    {
        double event = reach_stage_motion_event_seconds(stage, now);
        stage->compositor_event_seconds = event > 0.0 ? fmax(event, now + 1.0 / 120.0) : 0.0;
    }
    stage->prepared_motion_count = state->tile_count;
    stage->prepared_seconds = now;
    stage->frame_prepared = 1;
}

static reach_result reach_stage_append_compositor_commands(const reach_stage *stage,
                                                           const reach_stage_render_context *ctx,
                                                           reach_render_command_buffer *commands)
{
    const reach_stage_state *state = &stage->state;
    if (!state->open || state->close_failed)
        return REACH_OK;
    if (state->tile_count > 0 &&
        (!stage->frame_prepared || stage->prepared_motions.size() != state->tile_count ||
         stage->prepared_motion_count < state->tile_count))
        return REACH_ERROR;
    double now = stage->frame_prepared ? stage->prepared_seconds : stage->sampled_seconds;
    return reach_stage_push_compositor_scene(stage, ctx, stage->prepared_motions.data(), now,
                                             commands);
}

reach_result reach_stage_append_render_commands(const reach_stage *stage,
                                                const reach_stage_render_context *ctx,
                                                reach_render_command_buffer *out_commands)
{
    REACH_ASSERT(out_commands != nullptr);
    if (stage == nullptr || ctx == nullptr || out_commands == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }

    reach_render_command_buffer_clear(out_commands);
    return reach_stage_append_compositor_commands(stage, ctx, out_commands);
}
