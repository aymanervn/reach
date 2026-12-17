#include "reach/features/stage.h"

#include "stage_common.h"

#include "reach/core/typography.h"
#include "reach/features/common/ui_controls.h"

#include <math.h>

static reach_color reach_stage_rgba(float r, float g, float b, float a)
{
    reach_color color = {};
    color.r = r;
    color.g = g;
    color.b = b;
    color.a = a;
    return color;
}

static float reach_stage_scaled(const reach_stage_render_context *ctx, float value)
{
    float scale = ctx != nullptr && ctx->dpi_scale > 0.0f ? ctx->dpi_scale : 1.0f;
    return value * scale;
}

float reach_stage_tile_pill_width(const reach_stage_tile *tile, float tile_width, float dpi_scale,
                                  const reach_text_measure_port *measure)
{
    if (tile == nullptr || tile->desktop || tile->departing || tile_width <= 0.0f)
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
    float maximum = tile_width - 16.0f * scale;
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

static reach_stage_notice_layout reach_stage_notice_layout_in(const reach_stage_render_context *ctx)
{
    float width = ceilf(reach_stage_scaled(ctx, REACH_STAGE_NOTICE_WIDTH));
    float title = ceilf(reach_stage_scaled(ctx, REACH_STAGE_NOTICE_TITLE_HEIGHT));
    float subtitle = ceilf(reach_stage_scaled(ctx, REACH_STAGE_NOTICE_SUBTITLE_HEIGHT));
    float gap = roundf(reach_stage_scaled(ctx, REACH_STAGE_NOTICE_GAP));
    float height = title + gap + subtitle;
    reach_stage_notice_layout layout = {};
    layout.block = {roundf((ctx->bounds.width - width) * 0.5f),
                    roundf((ctx->bounds.height - height) * 0.5f), width, height};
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
                                                  float alpha, reach_point_f32 offset,
                                                  reach_color override,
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
    title_color.a *= alpha;
    subtitle_color.a *= alpha;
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
    REACH_STAGE_GROUP_BACKDROP = 1,
    REACH_STAGE_GROUP_BACKGROUND,
    REACH_STAGE_GROUP_NAME_PILL,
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
    REACH_STAGE_GROUP_NOTICE_TEXT
};

#define REACH_STAGE_COMPOSITOR_TILE_GROUPS 5
#define REACH_STAGE_COMPOSITOR_TILE_COMMANDS 8
static_assert(REACH_STAGE_MAX_TILES * REACH_STAGE_COMPOSITOR_TILE_GROUPS + 4 + 5 <=
                  REACH_MAX_RENDER_GROUPS,
              "every tracked window fits the render group budget on the compositor path");
static_assert(REACH_STAGE_MAX_TILES * REACH_STAGE_COMPOSITOR_TILE_COMMANDS + 1 + 5 <=
                  REACH_MAX_RENDER_COMMANDS,
              "every tracked window fits the render command budget on the compositor path");

static uint64_t reach_stage_group_id(uint32_t role, uintptr_t window)
{
    return ((uint64_t)role << 52) | ((uint64_t)window & UINT64_C(0xfffffffffffff));
}

static const reach_rect_f32 reach_stage_fill_base = {0.0f, 0.0f, 8.0f, 8.0f};

static float reach_stage_motion_extent(const reach_motion *motion, double now)
{
    float rest = reach_motion_value_at(motion, reach_motion_deadline(motion));
    return fmaxf(1.0f, ceilf(fmaxf(rest, reach_motion_value_at(motion, now))));
}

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
                                           const reach_stage_render_context *ctx,
                                           const reach_rect_motion *rect)
{
    group->has_clip = 1;
    group->clip = {0.0f, 0.0f, ctx->bounds.width, ctx->bounds.height};
    group->clip_insets[REACH_RENDER_CLIP_LEFT] = rect->x;
    group->clip_insets[REACH_RENDER_CLIP_TOP] = rect->y;
    group->clip_radius = reach_nested_radius(ctx->theme->radius_small,
                                             REACH_STAGE_TILE_MARGIN + REACH_SELECTION_PILL_INSET,
                                             ctx->theme->radius_min) *
                         ctx->dpi_scale;
    if (reach_motion_combine(&rect->x, -1.0f, &rect->width, -1.0f, ctx->bounds.width,
                             &group->clip_insets[REACH_RENDER_CLIP_RIGHT]) != REACH_OK ||
        reach_motion_combine(&rect->y, -1.0f, &rect->height, -1.0f, ctx->bounds.height,
                             &group->clip_insets[REACH_RENDER_CLIP_BOTTOM]) != REACH_OK)
        return REACH_ERROR;
    return REACH_OK;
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

static reach_result reach_stage_push_name_pill(reach_stage *stage,
                                               const reach_stage_render_context *ctx, size_t index,
                                               const reach_stage_tile_motion *motion,
                                               reach_render_command_buffer *commands)
{
    reach_stage_state *state = &stage->state;
    reach_stage_tile *tile = &state->tiles[index];
    if (tile->desktop || tile->departing || !reach_stage_motion_visible(&motion->alpha))
    {
        return REACH_OK;
    }

    const reach_theme *theme = ctx->theme;
    float scale = ctx->dpi_scale > 0.0f ? ctx->dpi_scale : 1.0f;
    float tile_width =
        reach_motion_value_at(&motion->rect.width, reach_motion_deadline(&motion->rect.width));
    if (tile_width <= 0.0f)
    {
        tile_width = tile->target_rect.width;
    }
    float pill_width = reach_stage_tile_pill_width(tile, tile_width, scale, &ctx->text_measure);
    tile->pill_width = pill_width;
    float pill_height = 28.0f * scale;
    if (pill_width <= 0.0f || pill_height <= 0.0f)
    {
        return REACH_OK;
    }

    reach_rect_motion rect = reach_stage_local_rect(&motion->rect, ctx->bounds);
    reach_render_group pill_group = {};
    pill_group.id = reach_stage_group_id(REACH_STAGE_GROUP_NAME_PILL, tile->window);
    pill_group.bounds = {0.0f, 0.0f, ceilf(pill_width), ceilf(pill_height)};
    if (reach_motion_combine(&rect.x, 1.0f, &rect.width, 0.5f, -0.5f * pill_width, &pill_group.x) !=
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
    result = reach_render_push_bordered_background(
        commands, &shape, theme->surface.base, theme->border,
        reach_theme_border_thickness(theme, scale), &theme->shadow, scale);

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
    icon.color = reach_stage_rgba(1.0f, 1.0f, 1.0f, 1.0f);
    return reach_stage_push_grouped(commands, &icon_group, &icon);
}

static reach_result
reach_stage_push_compositor_chrome(reach_stage *stage, const reach_stage_render_context *ctx,
                                   size_t index, const reach_stage_tile_motion *motion, double now,
                                   reach_render_command_buffer *commands)
{
    const reach_stage_state *state = &stage->state;
    const reach_stage_tile *tile = &state->tiles[index];
    const reach_theme *theme = ctx->theme;
    reach_rect_motion rect = reach_stage_local_rect(&motion->rect, ctx->bounds);

    reach_color background = theme->stage_background;
    background.a = 1.0f;
    reach_render_command shape = {};
    shape.type = REACH_RENDER_COMMAND_RECT;
    shape.rect = reach_stage_fill_base;
    shape.color = background;
    reach_render_group background_group =
        reach_stage_scaled_group(reach_stage_group_id(REACH_STAGE_GROUP_BACKGROUND, tile->window),
                                 &rect, reach_stage_fill_base, &motion->alpha);
    if (!tile->desktop && reach_stage_round_clip(&background_group, ctx, &rect) != REACH_OK)
        return REACH_ERROR;
    reach_result result = reach_stage_push_grouped(commands, &background_group, &shape);
    if (result != REACH_OK)
        return result;

    if (!tile->departing)
        return REACH_OK;
    return reach_stage_push_compositor_placeholder(ctx, tile, &rect, motion, now, commands);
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
    if (!tile->desktop && reach_stage_round_clip(&group, ctx, &rect) != REACH_OK)
        return REACH_ERROR;
    reach_render_command thumbnail = {};
    thumbnail.type = REACH_RENDER_COMMAND_WINDOW_THUMBNAIL;
    thumbnail.rect = base;
    thumbnail.window_id = tile->window;
    thumbnail.icon_id = tile->icon_id;
    thumbnail.color = ctx->theme->surface.item;
    if (tile->desktop)
        thumbnail.source_screen = tile->source_rect;
    return reach_stage_push_grouped(commands, &group, &thumbnail);
}

static int32_t reach_stage_update_hover_pill(reach_stage *stage,
                                             const reach_stage_render_context *ctx, double now)
{
    const reach_stage_state *state = &stage->state;
    if (state->closing)
    {
        reach_motion_set(&stage->hover_pill_opacity, 0.0f);
        return 0;
    }

    int32_t resting = !reach_stage_track_active(stage, REACH_STAGE_ANIMATION_PROGRESS);
    const reach_stage_tile *tile =
        resting && state->has_hover && state->hover_index < state->tile_count
            ? &state->tiles[state->hover_index]
            : nullptr;
    if (tile != nullptr && (tile->desktop || tile->departing))
        tile = nullptr;

    if (tile != nullptr)
    {
        float inset = (REACH_STAGE_TILE_MARGIN + REACH_SELECTION_PILL_INSET) * ctx->dpi_scale;
        reach_rect_f32 target = {tile->target_rect.x - ctx->bounds.x - inset,
                                 tile->target_rect.y - ctx->bounds.y - inset,
                                 tile->target_rect.width + inset * 2.0f,
                                 tile->target_rect.height + inset * 2.0f};
        int32_t shown = stage->hover_pill_opacity.to > 0.0f ||
                        reach_motion_value_at(&stage->hover_pill_opacity, now) > 0.0f;
        reach_selection_pill_retarget(&stage->hover_pill, ctx->theme, target, state->hover_index,
                                      shown ? REACH_SELECTION_PILL_STEP : REACH_SELECTION_PILL_SET,
                                      now);
        if (stage->hover_pill_opacity.to != 1.0f)
            reach_motion_animate_spec_to_at(&stage->hover_pill_opacity, 1.0f,
                                            reach_stage_motion_preset(REACH_MOTION_PRESET_FADE_IN),
                                            now);
    }
    else if (stage->hover_pill_opacity.to != 0.0f)
    {
        reach_motion_animate_spec_to_at(&stage->hover_pill_opacity, 0.0f,
                                        reach_stage_motion_preset(REACH_MOTION_PRESET_FADE_OUT),
                                        now);
    }
    return stage->hover_pill_opacity.to > 0.0f ||
           reach_motion_value_at(&stage->hover_pill_opacity, now) > 0.0f;
}

static float reach_stage_hover_pill_radius(const reach_stage *stage,
                                           const reach_stage_render_context *ctx)
{
    float width = 0.0f, height = 0.0f, unused = 0.0f;
    (void)reach_motion_range(&stage->hover_pill.rect.width, &width, &unused);
    (void)reach_motion_range(&stage->hover_pill.rect.height, &height, &unused);
    return fminf(ctx->theme->radius_small * ctx->dpi_scale,
                 fmaxf(0.0f, fminf(width, height) * 0.5f));
}

static reach_result reach_stage_push_compositor_hover_pill(reach_stage *stage,
                                                           const reach_stage_render_context *ctx,
                                                           double now,
                                                           reach_render_command_buffer *commands)
{
    if (!reach_stage_update_hover_pill(stage, ctx, now))
        return REACH_OK;
    float width = 0.0f, height = 0.0f, unused = 0.0f;
    if (reach_motion_range(&stage->hover_pill.rect.width, &unused, &width) != REACH_OK ||
        reach_motion_range(&stage->hover_pill.rect.height, &unused, &height) != REACH_OK)
        return REACH_OK;
    reach_render_group pill = {};
    pill.id = reach_stage_group_id(REACH_STAGE_GROUP_HOVER_PILL, 0);
    pill.bounds = {0.0f, 0.0f, fmaxf(1.0f, ceilf(width)), fmaxf(1.0f, ceilf(height))};
    pill.opacity = reach_motion_clamp(&stage->hover_pill_opacity, 0.0f, 1.0f);
    return reach_render_push_rect_motion(commands, &pill, &stage->hover_pill.rect,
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
    reach_motion_set(&group.scale, ctx->bounds.width / reach_stage_fill_base.width);
    reach_motion_set(&group.scale_y, ctx->bounds.height / reach_stage_fill_base.height);
    group.opacity = reach_stage_progress_motion(stage, now);
    return reach_stage_push_grouped(commands, &group, &scrim);
}

static reach_result reach_stage_push_compositor_notice(const reach_stage *stage,
                                                       const reach_stage_render_context *ctx,
                                                       double now,
                                                       reach_render_command_buffer *commands)
{
    if (!reach_feature_transition_visible(&stage->notice))
        return REACH_OK;
    const reach_theme *theme = ctx->theme;
    reach_render_group container = {};
    container.id = reach_stage_group_id(REACH_STAGE_GROUP_NOTICE, 0);
    container.bounds = {0.0f, 0.0f, ctx->bounds.width, ctx->bounds.height};
    container.opacity = reach_stage_progress_motion(stage, now);
    reach_result result = reach_render_command_buffer_begin_group(commands, &container);
    reach_render_command_buffer_end_group(commands);
    if (result != REACH_OK)
        return result;

    reach_stage_notice_layout layout = reach_stage_notice_layout_in(ctx);
    const reach_shadow *shadow = &theme->shadow;
    int32_t casts = shadow->blur > 0.0f && shadow->color.a > 0.0f;
    reach_shadow_pad pad =
        casts ? reach_theme_shadow_pad(shadow, ctx->dpi_scale) : reach_shadow_pad{};
    const reach_feature_transition *notice = &stage->notice;
    reach_render_group body = {};
    body.id = reach_stage_group_id(REACH_STAGE_GROUP_NOTICE_BODY, 0);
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
        shadow_group.id = reach_stage_group_id(REACH_STAGE_GROUP_NOTICE_SHADOW, 0);
        shadow_group.parent_id = body.id;
        shadow_group.bounds = body.bounds;
        reach_motion_set(&shadow_group.blur, shadow->blur * ctx->dpi_scale * 0.5f);
        result = reach_render_command_buffer_begin_group(commands, &shadow_group);
        if (result == REACH_OK)
            result = reach_stage_push_notice_lines(
                ctx, &layout, 1.0f,
                {shadow->offset_x * ctx->dpi_scale, shadow->offset_y * ctx->dpi_scale},
                shadow->color, commands);
        reach_render_command_buffer_end_group(commands);
        if (result != REACH_OK)
            return result;
    }

    reach_render_group text = {};
    text.id = reach_stage_group_id(REACH_STAGE_GROUP_NOTICE_TEXT, 0);
    text.parent_id = body.id;
    text.bounds = layout.block;
    result = reach_render_command_buffer_begin_group(commands, &text);
    if (result == REACH_OK)
        result = reach_stage_push_notice_lines(ctx, &layout, 1.0f, {}, {}, commands);
    reach_render_command_buffer_end_group(commands);
    return result;
}

static reach_result reach_stage_push_compositor_scene(reach_stage *stage,
                                                      const reach_stage_render_context *ctx,
                                                      const reach_stage_tile_motion *motions,
                                                      double now,
                                                      reach_render_command_buffer *commands)
{
    const reach_stage_state *state = &stage->state;
    reach_result result = REACH_OK;
    for (size_t index = 0; index < state->tile_count && result == REACH_OK; ++index)
    {
        const reach_stage_tile *tile = &state->tiles[index];
        if (!tile->desktop)
            continue;
        reach_render_command backdrop = {};
        backdrop.type = REACH_RENDER_COMMAND_RECT;
        backdrop.rect = reach_stage_fill_base;
        backdrop.color = ctx->theme->stage_background;
        backdrop.color.a = state->backdrop_opacity;
        reach_render_group group = {};
        group.id = reach_stage_group_id(REACH_STAGE_GROUP_BACKDROP, tile->window);
        group.bounds = backdrop.rect;
        reach_motion_set(&group.scale, ctx->bounds.width / reach_stage_fill_base.width);
        reach_motion_set(&group.scale_y, ctx->bounds.height / reach_stage_fill_base.height);
        result = reach_stage_push_grouped(commands, &group, &backdrop);
        if (result == REACH_OK)
            result = reach_stage_push_compositor_thumbnail(ctx, tile, &motions[index], commands);
    }
    if (result == REACH_OK)
        result = reach_stage_push_compositor_scrim(stage, ctx, now, commands);
    if (result == REACH_OK)
        result = reach_stage_push_compositor_notice(stage, ctx, now, commands);
    if (result == REACH_OK)
        result = reach_stage_push_compositor_hover_pill(stage, ctx, now, commands);
    for (size_t pass = 0; pass < 4 && result == REACH_OK; ++pass)
    {
        for (size_t at = 0; at < state->tile_count && result == REACH_OK; ++at)
        {
            size_t index = pass >= 2 ? state->tile_count - 1 - at : at;
            const reach_stage_tile *tile = &state->tiles[index];
            int32_t preferred =
                ctx->preferred_front_window != 0 && tile->window == ctx->preferred_front_window;
            if (tile->desktop || preferred != (int32_t)(pass & 1))
                continue;
            if (pass >= 2)
            {
                result =
                    reach_stage_push_compositor_thumbnail(ctx, tile, &motions[index], commands);
                if (result == REACH_OK)
                    result =
                        reach_stage_push_name_pill(stage, ctx, index, &motions[index], commands);
            }
            else if (reach_stage_motion_visible(&motions[index].alpha))
                result = reach_stage_push_compositor_chrome(stage, ctx, index, &motions[index], now,
                                                            commands);
        }
    }
    return result;
}

static reach_result reach_stage_append_compositor_commands(reach_stage *stage,
                                                           const reach_stage_render_context *ctx,
                                                           reach_render_command_buffer *commands)
{
    reach_stage_state *state = &stage->state;
    stage->compositor_sampled = 0;
    stage->compositor_event_seconds = 0.0;
    if (!state->open || state->close_failed || state->tile_count == 0)
        return REACH_OK;

    double now = reach_motion_now_seconds();
    reach_stage_sample_at(stage, now);
    static reach_stage_tile_motion motions[REACH_STAGE_MAX_TILES];
    int32_t sampled = 0;
    for (size_t index = 0; index < state->tile_count && !sampled; ++index)
        sampled = !reach_stage_tile_motion_at(stage, index, now, &motions[index]);
    if (!sampled)
    {
        if (reach_stage_push_compositor_scene(stage, ctx, motions, now, commands) == REACH_OK)
        {
            double event = reach_stage_motion_event_seconds(stage, motions, now);
            stage->compositor_event_seconds = event > 0.0 ? fmax(event, now + 1.0 / 120.0) : 0.0;
            return REACH_OK;
        }
        reach_render_command_buffer_clear(commands);
    }
    reach_stage_sampled_motions(stage, motions);
    stage->compositor_sampled = 1;
    return reach_stage_push_compositor_scene(stage, ctx, motions, now, commands);
}

reach_result reach_stage_append_render_commands(reach_stage *stage,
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
