#include "workspace_slide_internal.h"

#include "reach/features/common/page_track.h"
#include "reach/features/common/window_thumbnail.h"
#include "reach/support/util.h"

#include <math.h>
#include <stdint.h>
#include <new>

static_assert(REACH_MAX_OPEN_WINDOWS + REACH_DISPLAY_MAX_MONITORS <= REACH_MAX_RENDER_GROUPS,
              "workspace_slide groups fit in render buffer");
static_assert(REACH_MAX_OPEN_WINDOWS <= REACH_MAX_RENDER_COMMANDS,
              "workspace_slide commands fit in render buffer");

namespace
{
enum reach_workspace_slide_phase
{
    REACH_WORKSPACE_SLIDE_CLOSED = 0,
    REACH_WORKSPACE_SLIDE_PRE_COVER,
    REACH_WORKSPACE_SLIDE_COVERING,
    REACH_WORKSPACE_SLIDE_SLIDING,
    REACH_WORKSPACE_SLIDE_EXIT_SYNC,
    REACH_WORKSPACE_SLIDE_LOWERED
};

enum
{
    REACH_WORKSPACE_SLIDE_GROUP_MONITOR = 1,
    REACH_WORKSPACE_SLIDE_GROUP_WINDOW
};

struct reach_workspace_slide_tile
{
    uintptr_t window;
    uint64_t icon_id;
    reach_rect_f32 frame;
    float page_offset;
    int32_t paged;
    size_t monitor;
    size_t stack_rank;
};
}

struct reach_workspace_slide
{
    reach_window_tracking *windows;
    reach_icon_service *icons;
    reach_display_environment display;
    float animation_seconds;
    int32_t game_mode;

    reach_workspace_slide_phase phase;
    reach_rect_f32 bounds;
    reach_motion track;
    float pending_impulse;
    int32_t handoff_pending;
    int32_t edge_bouncing;
    reach_workspace_slide_tile tiles[REACH_MAX_OPEN_WINDOWS];
    size_t tile_count;
};

static int32_t reach_workspace_slide_is_covering(const reach_workspace_slide *slide)
{
    return slide->phase == REACH_WORKSPACE_SLIDE_PRE_COVER ||
           slide->phase == REACH_WORKSPACE_SLIDE_COVERING;
}

static int32_t reach_workspace_slide_needs_presentation_sync(const reach_workspace_slide *slide)
{
    return reach_workspace_slide_is_covering(slide) ||
           slide->phase == REACH_WORKSPACE_SLIDE_EXIT_SYNC ||
           slide->phase == REACH_WORKSPACE_SLIDE_LOWERED;
}

static int32_t reach_workspace_slide_rect_equal(reach_rect_f32 a, reach_rect_f32 b)
{
    return a.x == b.x && a.y == b.y && a.width == b.width && a.height == b.height;
}

static int32_t reach_workspace_slide_display_geometry_changed(const reach_display_environment *a,
                                                              const reach_display_environment *b)
{
    if (!reach_workspace_slide_rect_equal(a->primary_bounds, b->primary_bounds) ||
        a->monitor_count != b->monitor_count || a->desktop_window != b->desktop_window ||
        a->dpi_scale != b->dpi_scale)
    {
        return 1;
    }
    const size_t count = a->monitor_count < REACH_DISPLAY_MAX_MONITORS ? a->monitor_count
                                                                       : REACH_DISPLAY_MAX_MONITORS;
    for (size_t index = 0; index < count; ++index)
    {
        if (!reach_workspace_slide_rect_equal(a->monitors[index], b->monitors[index]))
        {
            return 1;
        }
    }
    return 0;
}

static uint64_t reach_workspace_slide_group_id(uint32_t role, uintptr_t value)
{
    return ((uint64_t)role << 52) | ((uint64_t)value & UINT64_C(0xfffffffffffff));
}

static size_t reach_workspace_slide_monitor_count(const reach_workspace_slide *slide)
{
    if (slide->display.monitor_count == 0)
    {
        return 1;
    }
    return slide->display.monitor_count < REACH_DISPLAY_MAX_MONITORS ? slide->display.monitor_count
                                                                     : REACH_DISPLAY_MAX_MONITORS;
}

static reach_rect_f32 reach_workspace_slide_monitor(const reach_workspace_slide *slide,
                                                    size_t index)
{
    return slide->display.monitor_count > 0 ? slide->display.monitors[index]
                                            : slide->display.primary_bounds;
}

static size_t reach_workspace_slide_monitor_of(const reach_workspace_slide *slide,
                                               reach_rect_f32 frame)
{
    const float x = frame.x + frame.width * 0.5f;
    const float y = frame.y + frame.height * 0.5f;
    for (size_t index = 0; index < reach_workspace_slide_monitor_count(slide); ++index)
    {
        reach_rect_f32 monitor = reach_workspace_slide_monitor(slide, index);
        if (x >= monitor.x && x < monitor.x + monitor.width && y >= monitor.y &&
            y < monitor.y + monitor.height)
        {
            return index;
        }
    }
    return 0;
}

static float reach_workspace_slide_page_width(const reach_workspace_slide *slide)
{
    return slide->display.primary_bounds.width > 0.0f ? slide->display.primary_bounds.width : 1.0f;
}

static reach_workspace_slide_tile *reach_workspace_slide_find(reach_workspace_slide *slide,
                                                              uintptr_t window)
{
    for (size_t index = 0; index < slide->tile_count; ++index)
    {
        if (slide->tiles[index].window == window)
        {
            return &slide->tiles[index];
        }
    }
    return nullptr;
}

static void reach_workspace_slide_sort_back_to_front(reach_workspace_slide *slide)
{
    for (size_t index = 1; index < slide->tile_count; ++index)
    {
        reach_workspace_slide_tile tile = slide->tiles[index];
        size_t at = index;
        for (; at > 0 && slide->tiles[at - 1].stack_rank < tile.stack_rank; --at)
        {
            slide->tiles[at] = slide->tiles[at - 1];
        }
        slide->tiles[at] = tile;
    }
}

static void reach_workspace_slide_add_tiles(reach_workspace_slide *slide, const uintptr_t *ids,
                                            size_t id_count, int32_t paged)
{
    for (size_t at = 0; at < id_count; ++at)
    {
        const reach_window_snapshot *window =
            reach_window_tracking_window_by_id(slide->windows, ids[at]);
        reach_workspace_slide_tile *tile = reach_workspace_slide_find(slide, ids[at]);
        if (tile != nullptr)
        {
            tile->page_offset = 0.0f;
            if (window != nullptr)
            {
                reach_rect_f32 frame = {};
                if (reach_window_tracking_window_frame_bounds(slide->windows, window->id, &frame) ==
                        REACH_OK &&
                    frame.width > 0.0f && frame.height > 0.0f)
                {
                    tile->frame = frame;
                    tile->monitor = reach_workspace_slide_monitor_of(slide, frame);
                }
                tile->icon_id = reach_icon_service_get(slide->icons, window->icon_ref,
                                                       slide->display.icon_size_px);
                tile->stack_rank = (size_t)(window - reach_window_tracking_windows(slide->windows));
            }
            continue;
        }
        if (window == nullptr || window->id == slide->display.desktop_window)
        {
            continue;
        }
        reach_rect_f32 frame = {};
        if (reach_window_tracking_window_frame_bounds(slide->windows, window->id, &frame) !=
                REACH_OK ||
            frame.width <= 0.0f || frame.height <= 0.0f)
        {
            continue;
        }
        if (slide->tile_count >= REACH_MAX_OPEN_WINDOWS)
        {
            return;
        }
        tile = &slide->tiles[slide->tile_count++];
        *tile = {};
        tile->window = window->id;
        tile->icon_id =
            reach_icon_service_get(slide->icons, window->icon_ref, slide->display.icon_size_px);
        tile->frame = frame;
        tile->paged = paged;
        tile->monitor = reach_workspace_slide_monitor_of(slide, frame);
        tile->stack_rank = (size_t)(window - reach_window_tracking_windows(slide->windows));
    }
    reach_workspace_slide_sort_back_to_front(slide);
}

static void reach_workspace_slide_collect_presented(reach_workspace_slide *slide)
{
    uintptr_t ids[REACH_MAX_OPEN_WINDOWS] = {};
    reach_workspace_slide_add_tiles(
        slide, ids,
        reach_window_tracking_collect_parkable(slide->windows, ids, REACH_MAX_OPEN_WINDOWS), 1);
}

static void reach_workspace_slide_collect_restorable(reach_workspace_slide *slide,
                                                     reach_workspace_id workspace)
{
    uintptr_t ids[REACH_MAX_OPEN_WINDOWS] = {};
    const size_t count = reach_window_tracking_collect_restorable_in(slide->windows, workspace, ids,
                                                                     REACH_MAX_OPEN_WINDOWS);
    reach_workspace_slide_add_tiles(slide, ids, count, 1);
}

static int32_t reach_workspace_slide_can_open(const reach_workspace_slide *slide)
{
    return slide->windows != nullptr && !slide->game_mode && slide->display.desktop_window != 0 &&
           slide->display.primary_bounds.width > 0.0f &&
           slide->display.primary_bounds.height > 0.0f;
}

static void reach_workspace_slide_open(reach_workspace_slide *slide)
{
    slide->tile_count = 0;
    slide->bounds = reach_display_environment_union_bounds(&slide->display);
    slide->phase = REACH_WORKSPACE_SLIDE_PRE_COVER;
    slide->pending_impulse = 0.0f;
    slide->edge_bouncing = 0;
    reach_motion_set(&slide->track, 0.0f);
    reach_workspace_slide_collect_presented(slide);
}

static void reach_workspace_slide_finish_set(reach_workspace_slide *slide)
{
    uintptr_t ids[REACH_MAX_OPEN_WINDOWS] = {};
    reach_workspace_slide_add_tiles(slide, ids,
                                    reach_window_tracking_collect_presented_every_workspace(
                                        slide->windows, ids, REACH_MAX_OPEN_WINDOWS),
                                    0);
}

static reach_motion_spec reach_workspace_slide_spec(const reach_workspace_slide *slide)
{
    return reach_page_track_spec(slide->animation_seconds);
}

reach_workspace_slide_cover reach_workspace_slide_cover_switch(reach_workspace_slide *slide,
                                                               reach_workspace_id target,
                                                               int32_t direction)
{
    if (slide == nullptr || direction == 0 ||
        ((slide->phase == REACH_WORKSPACE_SLIDE_CLOSED ||
          slide->phase == REACH_WORKSPACE_SLIDE_LOWERED) &&
         !reach_workspace_slide_can_open(slide)))
    {
        return REACH_WORKSPACE_SLIDE_DECLINED;
    }
    if (slide->phase == REACH_WORKSPACE_SLIDE_LOWERED)
    {
        reach_workspace_slide_force_close(slide);
    }
    if (slide->phase == REACH_WORKSPACE_SLIDE_CLOSED)
    {
        reach_workspace_slide_open(slide);
    }
    const float distance = (float)direction * reach_workspace_slide_page_width(slide);
    for (size_t index = 0; index < slide->tile_count; ++index)
    {
        if (slide->tiles[index].paged)
        {
            slide->tiles[index].page_offset -= distance;
        }
    }
    reach_workspace_slide_collect_restorable(slide, target);
    reach_workspace_slide_finish_set(slide);
    slide->pending_impulse = 0.0f;
    slide->edge_bouncing = 0;
    if (reach_workspace_slide_is_covering(slide))
    {
        reach_motion_set(&slide->track, reach_motion_value(&slide->track) + distance);
        return REACH_WORKSPACE_SLIDE_PENDING;
    }
    slide->phase = REACH_WORKSPACE_SLIDE_SLIDING;
    reach_page_track_turn(&slide->track, distance, reach_workspace_slide_spec(slide),
                          reach_motion_now_seconds());
    return REACH_WORKSPACE_SLIDE_READY;
}

reach_workspace_slide_cover reach_workspace_slide_cover_edge(reach_workspace_slide *slide,
                                                             int32_t direction)
{
    if (slide == nullptr || direction == 0 ||
        ((slide->phase == REACH_WORKSPACE_SLIDE_CLOSED ||
          slide->phase == REACH_WORKSPACE_SLIDE_LOWERED) &&
         !reach_workspace_slide_can_open(slide)))
    {
        return REACH_WORKSPACE_SLIDE_DECLINED;
    }
    if (slide->phase == REACH_WORKSPACE_SLIDE_LOWERED)
    {
        reach_workspace_slide_force_close(slide);
    }
    const float impulse = REACH_PAGE_TRACK_BOUNCE_DISTANCE * slide->display.dpi_scale *
                          (direction > 0 ? -1.0f : 1.0f);
    if (slide->phase == REACH_WORKSPACE_SLIDE_CLOSED)
    {
        reach_workspace_slide_open(slide);
        reach_workspace_slide_finish_set(slide);
    }
    if (reach_workspace_slide_is_covering(slide))
    {
        slide->pending_impulse = impulse;
    }
    else
    {
        slide->phase = REACH_WORKSPACE_SLIDE_SLIDING;
        const double now = reach_motion_now_seconds();
        if (!slide->edge_bouncing || !reach_motion_active_at(&slide->track, now))
        {
            reach_page_track_bounce(&slide->track, impulse, reach_workspace_slide_spec(slide), now);
            slide->edge_bouncing = 1;
        }
    }
    return REACH_WORKSPACE_SLIDE_READY;
}

void reach_workspace_slide_force_close(reach_workspace_slide *slide)
{
    if (slide == nullptr)
    {
        return;
    }
    slide->phase = REACH_WORKSPACE_SLIDE_CLOSED;
    slide->handoff_pending = 0;
    slide->tile_count = 0;
    slide->pending_impulse = 0.0f;
    slide->edge_bouncing = 0;
    reach_motion_set(&slide->track, 0.0f);
}

int32_t reach_workspace_slide_surface_hidden(reach_workspace_slide *slide)
{
    if (slide == nullptr)
    {
        return 0;
    }
    const int32_t covering = reach_workspace_slide_is_covering(slide);
    reach_workspace_slide_force_close(slide);
    return covering;
}

reach_result reach_workspace_slide_create(reach_workspace_slide **out_slide)
{
    if (out_slide == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }
    *out_slide = nullptr;
    reach_workspace_slide *slide = new (std::nothrow) reach_workspace_slide();
    if (slide == nullptr)
    {
        return REACH_ERROR;
    }
    slide->animation_seconds = REACH_PAGE_ANIMATION_SECONDS;
    reach_motion_set(&slide->track, 0.0f);
    *out_slide = slide;
    return REACH_OK;
}

void reach_workspace_slide_destroy(reach_workspace_slide *slide)
{
    delete slide;
}

void reach_workspace_slide_attach_services(reach_workspace_slide *slide,
                                           reach_window_tracking *windows,
                                           reach_icon_service *icons)
{
    if (slide != nullptr)
    {
        slide->windows = windows;
        slide->icons = icons;
    }
}

void reach_workspace_slide_set_display(reach_workspace_slide *slide,
                                       const reach_display_environment *display,
                                       reach_feature_tick_result *out)
{
    if (slide == nullptr || display == nullptr)
    {
        return;
    }
    const int32_t changed =
        reach_workspace_slide_display_geometry_changed(&slide->display, display);
    slide->display = *display;
    if (slide->phase == REACH_WORKSPACE_SLIDE_CLOSED || !changed)
    {
        return;
    }
    const int32_t covering = reach_workspace_slide_is_covering(slide);
    reach_workspace_slide_force_close(slide);
    if (out != nullptr)
    {
        out->redraw = 1;
        out->request_update = 1;
        if (covering)
        {
            out->workspace_change_ready = 1;
        }
    }
}

void reach_workspace_slide_set_animation_seconds(reach_workspace_slide *slide, float seconds)
{
    if (slide != nullptr && seconds > 0.0f)
    {
        slide->animation_seconds = seconds;
    }
}

static reach_result reach_workspace_slide_begin_monitor(size_t index, reach_rect_f32 local,
                                                        reach_render_command_buffer *out)
{
    reach_render_group clip = {};
    clip.id = reach_workspace_slide_group_id(REACH_WORKSPACE_SLIDE_GROUP_MONITOR, index);
    clip.bounds = local;
    clip.has_clip = 1;
    clip.clip = local;
    reach_motion_set(&clip.scale, 1.0f);
    reach_motion_set(&clip.opacity, 1.0f);
    reach_result result = reach_render_command_buffer_begin_group(out, &clip);
    reach_render_command_buffer_end_group(out);
    return result;
}

reach_result reach_workspace_slide_append_render_commands(const reach_workspace_slide *slide,
                                                          const reach_theme *theme,
                                                          reach_rect_f32 bounds,
                                                          reach_render_command_buffer *out)
{
    if (slide == nullptr || out == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }
    reach_render_command_buffer_clear(out);
    if (slide->phase == REACH_WORKSPACE_SLIDE_CLOSED)
    {
        return REACH_OK;
    }
    const float page_width = reach_workspace_slide_page_width(slide);
    reach_result result = REACH_OK;
    for (size_t monitor = 0;
         monitor < reach_workspace_slide_monitor_count(slide) && result == REACH_OK; ++monitor)
    {
        reach_rect_f32 local = reach_workspace_slide_monitor(slide, monitor);
        local.x -= bounds.x;
        local.y -= bounds.y;
        result = reach_workspace_slide_begin_monitor(monitor, local, out);
        const float ratio = local.width / page_width;
        for (int32_t fixed = 0; fixed < 2 && result == REACH_OK; ++fixed)
        {
            for (size_t index = 0; index < slide->tile_count && result == REACH_OK; ++index)
            {
                const reach_workspace_slide_tile *tile = &slide->tiles[index];
                if (tile->monitor != monitor || tile->paged == fixed)
                {
                    continue;
                }
                const float x = tile->frame.x - bounds.x;
                reach_render_group group = {};
                group.id = reach_workspace_slide_group_id(REACH_WORKSPACE_SLIDE_GROUP_WINDOW,
                                                          tile->window);
                group.parent_id =
                    reach_workspace_slide_group_id(REACH_WORKSPACE_SLIDE_GROUP_MONITOR, monitor);
                group.bounds = {0.0f, 0.0f, ceilf(tile->frame.width), ceilf(tile->frame.height)};
                if (tile->paged)
                {
                    group.x =
                        reach_motion_affine(&slide->track, ratio, x + tile->page_offset * ratio);
                }
                else
                {
                    reach_motion_set(&group.x, x);
                }
                reach_motion_set(&group.y, tile->frame.y - bounds.y);
                reach_motion_set(&group.scale, 1.0f);
                reach_motion_set(&group.opacity, 1.0f);
                reach_window_thumbnail thumbnail = {};
                thumbnail.window = tile->window;
                thumbnail.icon_id = tile->icon_id;
                thumbnail.content = {0.0f, 0.0f, tile->frame.width, tile->frame.height};
                if (theme != nullptr)
                {
                    thumbnail.placeholder = theme->surface.item;
                }
                result = reach_window_thumbnail_push(out, &group, &thumbnail);
            }
        }
    }
    return result;
}

static void reach_workspace_slide_capsule_reset(void *capsule)
{
    reach_workspace_slide_force_close(static_cast<reach_workspace_slide *>(capsule));
}

static void reach_workspace_slide_capsule_tick(void *capsule, double delta_seconds,
                                               reach_feature_tick_result *out)
{
    (void)delta_seconds;
    reach_workspace_slide *slide = static_cast<reach_workspace_slide *>(capsule);
    if (slide == nullptr || slide->phase != REACH_WORKSPACE_SLIDE_SLIDING ||
        slide->handoff_pending || reach_motion_active_at(&slide->track, reach_motion_now_seconds()))
    {
        return;
    }
    slide->tile_count = 0;
    reach_workspace_slide_collect_presented(slide);
    reach_workspace_slide_finish_set(slide);
    reach_motion_set(&slide->track, 0.0f);
    slide->phase = REACH_WORKSPACE_SLIDE_EXIT_SYNC;
    slide->edge_bouncing = 0;
    out->redraw = 1;
    out->request_update = 1;
}

static int32_t reach_workspace_slide_capsule_is_open(const void *capsule)
{
    const reach_workspace_slide *slide = static_cast<const reach_workspace_slide *>(capsule);
    return slide != nullptr && slide->phase != REACH_WORKSPACE_SLIDE_CLOSED;
}

static void reach_workspace_slide_capsule_on_game_mode(void *capsule, int32_t enabled)
{
    reach_workspace_slide *slide = static_cast<reach_workspace_slide *>(capsule);
    if (slide == nullptr)
    {
        return;
    }
    slide->game_mode = enabled;
    if (enabled)
    {
        reach_workspace_slide_force_close(slide);
    }
}

static int32_t reach_workspace_slide_capsule_needs_frame(const void *capsule)
{
    const reach_workspace_slide *slide = static_cast<const reach_workspace_slide *>(capsule);
    return slide != nullptr && reach_workspace_slide_needs_presentation_sync(slide);
}

static void reach_workspace_slide_capsule_surface_geometry(const void *capsule,
                                                           reach_feature_surface_geometry *out)
{
    if (out == nullptr)
    {
        return;
    }
    *out = {};
    const reach_workspace_slide *slide = static_cast<const reach_workspace_slide *>(capsule);
    if (slide == nullptr || slide->phase == REACH_WORKSPACE_SLIDE_CLOSED)
    {
        return;
    }
    out->visible_bounds = slide->bounds;
    if (reach_workspace_slide_needs_presentation_sync(slide))
    {
        out->presentation_sync = REACH_FEATURE_PRESENTATION_SYNC_AFTER_LAYOUT;
    }
    out->raise_desktop = slide->phase != REACH_WORKSPACE_SLIDE_PRE_COVER &&
                         slide->phase != REACH_WORKSPACE_SLIDE_LOWERED;
    if (slide->phase == REACH_WORKSPACE_SLIDE_SLIDING && !slide->handoff_pending)
    {
        out->deadline_seconds = reach_motion_deadline(&slide->track);
    }
}

static int32_t reach_workspace_slide_capsule_presentation_visible(const void *capsule)
{
    return reach_workspace_slide_capsule_is_open(capsule);
}

static void reach_workspace_slide_capsule_presentation_committed(void *capsule, reach_result result,
                                                                 reach_feature_tick_result *out)
{
    reach_workspace_slide *slide = static_cast<reach_workspace_slide *>(capsule);
    if (slide == nullptr)
    {
        return;
    }
    if (slide->phase == REACH_WORKSPACE_SLIDE_PRE_COVER)
    {
        if (result == REACH_OK)
        {
            slide->phase = REACH_WORKSPACE_SLIDE_COVERING;
        }
        else
        {
            out->workspace_change_ready = 1;
            reach_workspace_slide_force_close(slide);
        }
        out->redraw = 1;
        out->request_update = 1;
        return;
    }
    if (slide->phase == REACH_WORKSPACE_SLIDE_LOWERED)
    {
        reach_workspace_slide_force_close(slide);
        out->redraw = 1;
        out->request_update = 1;
        return;
    }
    if (slide->phase == REACH_WORKSPACE_SLIDE_EXIT_SYNC)
    {
        if (result == REACH_OK)
        {
            slide->phase = REACH_WORKSPACE_SLIDE_LOWERED;
        }
        else
        {
            reach_workspace_slide_force_close(slide);
        }
        out->redraw = 1;
        out->request_update = 1;
        return;
    }
    if (slide->phase != REACH_WORKSPACE_SLIDE_COVERING)
    {
        return;
    }
    out->workspace_change_ready = 1;
    out->redraw = 1;
    out->request_update = 1;
    if (result != REACH_OK)
    {
        reach_workspace_slide_force_close(slide);
        return;
    }
    slide->phase = REACH_WORKSPACE_SLIDE_SLIDING;
    const double now = reach_motion_now_seconds();
    reach_page_track_turn(&slide->track, 0.0f, reach_workspace_slide_spec(slide), now);
    if (slide->pending_impulse != 0.0f)
    {
        reach_page_track_bounce(&slide->track, slide->pending_impulse,
                                reach_workspace_slide_spec(slide), now);
        slide->pending_impulse = 0.0f;
        slide->edge_bouncing = 1;
    }
}

static void reach_workspace_slide_capsule_set_close_handoff_pending(void *capsule, int32_t pending,
                                                                    reach_feature_tick_result *out)
{
    reach_workspace_slide *slide = static_cast<reach_workspace_slide *>(capsule);
    if (slide == nullptr || slide->phase == REACH_WORKSPACE_SLIDE_CLOSED)
    {
        return;
    }
    slide->handoff_pending = pending;
    out->request_update = 1;
}

const reach_feature_capsule_ops *reach_workspace_slide_capsule_ops(void)
{
    static const reach_feature_capsule_ops ops = []
    {
        reach_feature_capsule_ops value = {};
        value.reset = reach_workspace_slide_capsule_reset;
        value.tick = reach_workspace_slide_capsule_tick;
        value.is_open = reach_workspace_slide_capsule_is_open;
        value.on_game_mode = reach_workspace_slide_capsule_on_game_mode;
        value.needs_frame = reach_workspace_slide_capsule_needs_frame;
        value.surface_geometry = reach_workspace_slide_capsule_surface_geometry;
        value.presentation_visible = reach_workspace_slide_capsule_presentation_visible;
        value.presentation_committed = reach_workspace_slide_capsule_presentation_committed;
        value.set_close_handoff_pending = reach_workspace_slide_capsule_set_close_handoff_pending;
        return value;
    }();
    return &ops;
}
