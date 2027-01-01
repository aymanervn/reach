#include "dock_internal.h"

#include "reach/core/config.h"

#include "dock_attention.h"
#include "dock_common_state.h"
#include "dock_interaction.h"
#include "dock_metrics.h"
#include "reach/features/common/ui_controls.h"

#include "reach/support/buffer_capacity.h"

#include <algorithm>
#include <math.h>
#include <memory>
#include <vector>
#include <new>
#include <stdio.h>
#include <time.h>
#include "reach/core/metrics.h"
#include "reach/core/motion_presets.h"

enum reach_dock_slot_lifecycle
{
    REACH_DOCK_SLOT_EMPTY = 0,
    REACH_DOCK_SLOT_APPEARING = 1,
    REACH_DOCK_SLOT_STEADY = 2,
    REACH_DOCK_SLOT_DYING = 3
};

enum reach_dock_slot_kind
{
    REACH_DOCK_SLOT_KIND_APP = 0,
    REACH_DOCK_SLOT_KIND_RUNNING_SEPARATOR = 1
};

struct reach_dock_slot
{
    int32_t lifecycle;
    int32_t kind;
    uint32_t key;
    reach_dock_attention_slot attention;
};

static const uint32_t REACH_DOCK_RUNNING_SEPARATOR_KEY = UINT32_MAX - 1;
static const float REACH_DOCK_OUTER_PADDING_SCALE = 1.15f;
static const size_t REACH_DOCK_DYING_IDENTITY_CAPACITY = 8;

struct reach_dock_dying_identity
{
    uint32_t key;
    reach_application_identity identity;
};

struct reach_dock;
static void reach_dock_settle_slots(reach_dock *dock);
static void reach_dock_snap_slots(reach_dock *dock);
static void reach_dock_gate_animating_hit(const reach_dock *dock, reach_dock_hit_result *hit);

struct reach_dock
{
    reach_motion y_motion;
    reach_motion presentation_y;
    int32_t presentation_y_valid;
    float reveal_shown_y;
    float reveal_travel;
    float max_reveal_travel;
    std::vector<reach_motion> slot_motions;
    double sampled_seconds;
    reach_dock_state state;
    reach_motion press_feedback;

    std::vector<reach_dock_slot> slots;
    std::vector<size_t> slot_order;
    size_t slot_order_count;
    int32_t slots_synced;
    reach_dock_dying_identity dying_identities[REACH_DOCK_DYING_IDENTITY_CAPACITY];
    size_t dying_identity_count;

    reach_icon_service *icons;
    reach_window_tracking *windows;
    reach_recycle_bin *recycle_bin;
    uint32_t recycle_bin_generation;
    int32_t recycle_bin_shown;
    uint16_t recycle_bin_fallback_icon_ref[REACH_RECYCLE_BIN_ICON_CAPACITY];
    int32_t recycle_bin_aimed;
    int32_t dragged_over;
    std::vector<reach_pinned_app_model> pinned_apps;
    size_t pinned_app_count;
    reach_menu_request action_request;
    reach_menu_request hover_request;
    std::vector<reach_menu_window> menu_windows;
    uint32_t hover_owner_key;
    double hover_deadline;
    int32_t hover_warm;
    int32_t hover_yielding;
    reach_dock_model metrics;
    reach_motion size_scale;
    int32_t size_configured;
    int32_t auto_hide;
    reach_rect_f32 arranged_monitor_bounds;
    reach_rect_f32 envelope_bounds;
    reach_rect_f32 settled_bounds;
    int32_t settled_bounds_valid;
    int32_t configured_size;
    int32_t resize_active;
    int32_t resize_start_y;
    int32_t resize_start_setting;
    float resize_start_visible_percent;
    float resize_start_scale;
    float resize_raster_scale;
    int32_t resize_upper_percent;
    int32_t resize_percent;
    int32_t resize_start_percent;
    double resize_edge_dwell_deadline;
    int32_t resize_edge_armed;
    int32_t model_dirty;
    int32_t icons_dirty;
    int32_t last_prefetch_icon_size_px;
    const reach_pinned_app_model *last_build_pinned_apps;
    size_t last_build_pinned_app_count;
    uint32_t next_app_key;
    reach_dock_routes routes;
    reach_dock_size_writer size_writer;
    reach_dock_layout pointer_layout;
    int32_t pointer_layout_valid;
    reach_dock_gpu_motion gpu;
    reach_dock_render_scratch *render_scratch;
    reach_bar_trespass_cache trespass;
    reach_dock_attention attention;
};

static reach_rect_f32 reach_dock_rect_union(reach_rect_f32 a, reach_rect_f32 b)
{
    if (a.width <= 0.0f || a.height <= 0.0f)
    {
        return b;
    }
    if (b.width <= 0.0f || b.height <= 0.0f)
    {
        return a;
    }
    float left = fminf(a.x, b.x);
    float top = fminf(a.y, b.y);
    float right = fmaxf(a.x + a.width, b.x + b.width);
    float bottom = fmaxf(a.y + a.height, b.y + b.height);
    return {left, top, right - left, bottom - top};
}

static void reach_dock_reset_gpu(reach_dock_gpu_motion *gpu)
{
    if (gpu == nullptr)
    {
        return;
    }
    size_t count = gpu->item_count;
    for (size_t index = 0; index < count; ++index)
    {
        gpu->item_x[index] = {};
        gpu->item_reveal[index] = {};
    }
    gpu->mode = REACH_DOCK_GPU_STATIC;
    gpu->active_bounds = {};
    gpu->body_motion = {};
    gpu->deadline_seconds = 0.0;
    gpu->raster_layout = {};
    gpu->content_scale = {};
    gpu->content_x = {};
    gpu->content_y = {};
    gpu->trigger_x = {};
    gpu->recycle_bin_x = {};
    gpu->recycle_sep_x = {};
    gpu->running_sep_x = {};
    gpu->running_sep_reveal = {};
    gpu->item_count = 0;
}

static void reach_dock_sync_presentation_y(reach_dock *dock, double now_seconds)
{
    if (dock == nullptr)
    {
        return;
    }
    if (!dock->state.visibility.animation_initialized)
    {
        if (!dock->presentation_y_valid || dock->presentation_y.duration_seconds > 0.0 ||
            fabsf(dock->presentation_y.to) > 0.001f)
        {
            reach_motion_set(&dock->presentation_y, 0.0f);
            dock->presentation_y_valid = 1;
        }
        return;
    }
    if (reach_motion_active_at(&dock->y_motion, now_seconds))
    {
        reach_motion desired = reach_motion_affine(&dock->y_motion, 1.0f, -dock->reveal_shown_y);
        if (!dock->presentation_y_valid || !reach_motion_equal(&dock->presentation_y, &desired))
        {
            dock->presentation_y = desired;
            dock->presentation_y_valid = 1;
        }
        return;
    }
    float target_offset = dock->y_motion.to - dock->reveal_shown_y;
    if (!dock->presentation_y_valid || dock->presentation_y.duration_seconds > 0.0 ||
        fabsf(dock->presentation_y.to - target_offset) > 0.001f)
    {
        reach_motion_set(&dock->presentation_y, target_offset);
        dock->presentation_y_valid = 1;
    }
}

static void reach_dock_add_deadline(double *out_deadline, double candidate)
{
    if (candidate > 0.0 && (*out_deadline <= 0.0 || candidate < *out_deadline))
    {
        *out_deadline = candidate;
    }
}

static int32_t reach_dock_size_animating(const reach_dock *dock)
{
    return reach_motion_active_at(&dock->size_scale, dock->sampled_seconds);
}

void reach_dock_set_routes(reach_dock *dock, const reach_dock_routes *routes)
{
    if (dock != nullptr)
    {
        dock->routes = routes != nullptr ? *routes : reach_dock_routes{};
    }
}

void reach_dock_attach_services(reach_dock *dock, reach_icon_service *icons,
                                reach_window_tracking *windows)
{
    if (dock != nullptr)
    {
        dock->icons = icons;
        dock->windows = windows;
        dock->model_dirty = 1;
        dock->icons_dirty = 1;
    }
}

void reach_dock_attach_recycle_bin(reach_dock *dock, reach_recycle_bin *recycle_bin)
{
    if (dock != nullptr)
    {
        dock->recycle_bin = recycle_bin;
        dock->icons_dirty = 1;
        reach_recycle_bin_set_viewed(recycle_bin, REACH_RECYCLE_BIN_VIEWER_DOCK,
                                     dock->recycle_bin_shown);
    }
}

void reach_dock_set_recycle_bin_shown(reach_dock *dock, int32_t shown)
{
    if (dock != nullptr)
    {
        int32_t next = shown ? 1 : 0;
        if (dock->recycle_bin_shown != next)
        {
            dock->recycle_bin_shown = next;
            dock->icons_dirty = 1;
        }
        reach_recycle_bin_set_viewed(dock->recycle_bin, REACH_RECYCLE_BIN_VIEWER_DOCK,
                                     dock->recycle_bin_shown);
    }
}

reach_dock_drop_spot reach_dock_aim_drop(reach_dock *dock, const reach_point_i32 *point,
                                         reach_rect_f32 dragged, int32_t *out_redraw)
{
    if (dock == nullptr || out_redraw == nullptr)
    {
        return REACH_DOCK_DROP_NONE;
    }
    reach_dock_drop_spot spot = REACH_DOCK_DROP_NONE;
    int32_t over = 0;
    if (point != nullptr && dock->pointer_layout_valid)
    {
        const reach_dock_layout *layout = &dock->pointer_layout;
        const int32_t vertical = reach_dock_position_is_vertical(layout->position);
        const double now = reach_motion_now_seconds();
        const int32_t revealing = dock->state.visibility.animation_initialized;
        const float hidden_by =
            revealing ? reach_motion_value_at(&dock->y_motion, now) - dock->reveal_shown_y : 0.0f;
        const int32_t sliding = revealing && reach_motion_active_at(&dock->y_motion, now);
        const reach_rect_f32 visible =
            vertical ? reach_rect_f32{layout->bounds.x + hidden_by, layout->bounds.y,
                                      layout->bounds.width, layout->bounds.height}
                     : reach_rect_f32{layout->bounds.x, layout->bounds.y + hidden_by,
                                      layout->bounds.width, layout->bounds.height};
        if (reach_rect_contains(dock->arranged_monitor_bounds, (float)point->x, (float)point->y) &&
            reach_rect_contains(visible, (float)point->x, (float)point->y))
        {
            const float x = (float)point->x - visible.x;
            const float y = (float)point->y - visible.y;
            const reach_rect_f32 bin = layout->recycle_bin;
            const int32_t over_bin =
                vertical ? (!sliding && bin.height > 0.0f && y >= bin.y && y < bin.y + bin.height)
                         : (!sliding && bin.width > 0.0f && x >= bin.x && x < bin.x + bin.width);
            spot = over_bin ? REACH_DOCK_DROP_RECYCLE_BIN : REACH_DOCK_DROP_REFUSED;
        }
        if (dragged.width > 0.0f && dragged.x < visible.x + visible.width &&
            visible.x < dragged.x + dragged.width && dragged.y < visible.y + visible.height &&
            visible.y < dragged.y + dragged.height)
        {
            over = 1;
        }
    }
    const int32_t aimed = spot == REACH_DOCK_DROP_RECYCLE_BIN;
    *out_redraw = dock->recycle_bin_aimed != aimed || dock->dragged_over || over;
    dock->recycle_bin_aimed = aimed;
    dock->dragged_over = over;
    return spot;
}

void reach_dock_render_dragged(const reach_dock *dock, const reach_theme *theme, uint64_t clip_id,
                               uint64_t first_id, reach_render_command_buffer *commands)
{
    if (dock == nullptr || !dock->dragged_over || dock->routes.render_dragged == nullptr)
    {
        return;
    }
    const reach_dock_layout *layout = &dock->pointer_layout;
    const int32_t vertical = reach_dock_position_is_vertical(layout->position);
    const double now = reach_motion_now_seconds();
    const int32_t revealing = dock->state.visibility.animation_initialized;
    const float hidden_by =
        revealing ? reach_motion_value_at(&dock->y_motion, now) - dock->reveal_shown_y : 0.0f;
    reach_rect_f32 body = {0.0f, 0.0f, layout->bounds.width, layout->bounds.height};
    if (dock->gpu.mode == REACH_DOCK_GPU_SLOTS)
    {
        body.x = reach_motion_value_at(&dock->gpu.body_motion.x, now);
        body.y = reach_motion_value_at(&dock->gpu.body_motion.y, now);
        body.width = reach_motion_value_at(&dock->gpu.body_motion.width, now);
        body.height = reach_motion_value_at(&dock->gpu.body_motion.height, now);
    }
    else if (dock->gpu.mode == REACH_DOCK_GPU_SIZE_SCALE)
    {
        const float scale = reach_motion_value_at(&dock->gpu.content_scale, now);
        body.x = reach_motion_value_at(&dock->gpu.content_x, now);
        body.y = reach_motion_value_at(&dock->gpu.content_y, now);
        body.width = dock->gpu.raster_layout.bounds.width * scale;
        body.height = dock->gpu.raster_layout.bounds.height * scale;
    }
    reach_render_group clip = {};
    clip.id = clip_id;
    clip.bounds = body;
    clip.has_clip = 1;
    clip.clip = clip.bounds;
    clip.clip_radius = reach_dock_corner_radius(vertical ? body.width : body.height);
    reach_result result = reach_render_command_buffer_begin_group(commands, &clip);
    reach_render_command_buffer_end_group(commands);
    reach_render_group still = {};
    still.id = clip_id + 1;
    still.parent_id = clip_id;
    still.bounds = clip.bounds;
    reach_motion_set(&still.x, -layout->bounds.x);
    reach_motion_set(&still.y, -layout->bounds.y);
    if (revealing)
    {
        if (vertical)
        {
            still.x = reach_motion_affine(&dock->y_motion, -1.0f,
                                          dock->reveal_shown_y - layout->bounds.x);
        }
        else
        {
            still.y = reach_motion_affine(&dock->y_motion, -1.0f,
                                          dock->reveal_shown_y - layout->bounds.y);
        }
    }
    if (result == REACH_OK)
    {
        result = reach_render_command_buffer_begin_group(commands, &still);
        reach_render_command_buffer_end_group(commands);
    }
    if (result == REACH_OK)
    {
        const reach_rect_f32 area = {layout->bounds.x + body.x + (vertical ? hidden_by : 0.0f),
                                     layout->bounds.y + body.y + (vertical ? 0.0f : hidden_by),
                                     body.width, body.height};
        dock->routes.render_dragged(dock->routes.user, theme, area, still.id, first_id, commands);
    }
}

int32_t reach_dock_recycle_bin_aimed(const reach_dock *dock)
{
    return dock != nullptr && dock->recycle_bin_aimed;
}

reach_recycle_bin *reach_dock_recycle_bin(reach_dock *dock)
{
    return dock != nullptr ? dock->recycle_bin : nullptr;
}

size_t reach_dock_index_for_key(const reach_dock *dock, uint32_t key)
{
    if (dock == nullptr)
    {
        return SIZE_MAX;
    }
    return key == REACH_DOCK_RECYCLE_BIN_KEY
               ? REACH_DOCK_RECYCLE_BIN_INDEX
               : reach_dock_feature_model_find_item_key(&dock->state.model, key);
}

void reach_dock_bind_size_writer(reach_dock *dock, reach_dock_size_writer writer)
{
    if (dock != nullptr)
    {
        dock->size_writer = writer;
    }
}

reach_icon_service *reach_dock_icons(reach_dock *dock)
{
    return dock != nullptr ? dock->icons : nullptr;
}

reach_window_tracking *reach_dock_windows(reach_dock *dock)
{
    return dock != nullptr ? dock->windows : nullptr;
}

void reach_dock_mark_icons_dirty(reach_dock *dock)
{
    if (dock != nullptr)
    {
        dock->icons_dirty = 1;
    }
}

reach_dock_render_scratch *reach_dock_render_scratch_mut(reach_dock *dock)
{
    return dock != nullptr ? dock->render_scratch : nullptr;
}

uint64_t reach_dock_resolve_recycle_bin_icon(reach_dock *dock, int32_t icon_size_px)
{
    if (dock == nullptr || dock->icons == nullptr)
    {
        return 0;
    }
    reach_recycle_bin_snapshot recycle_bin = {};
    reach_recycle_bin_snapshot_take(dock->recycle_bin, &recycle_bin);
    if (recycle_bin.sample.icon_ref[0] != 0)
    {
        uint64_t icon_id =
            reach_icon_service_lookup(dock->icons, recycle_bin.sample.icon_ref, icon_size_px);
        if (icon_id != 0)
        {
            reach_copy_utf16(dock->recycle_bin_fallback_icon_ref, REACH_RECYCLE_BIN_ICON_CAPACITY,
                             recycle_bin.sample.icon_ref);
            return icon_id;
        }
    }
    if (dock->recycle_bin_fallback_icon_ref[0] != 0)
    {
        return reach_icon_service_lookup(dock->icons, dock->recycle_bin_fallback_icon_ref,
                                         icon_size_px);
    }
    return 0;
}

void reach_dock_touch_icons(reach_dock *dock, int32_t icon_size_px)
{
    if (dock == nullptr || dock->icons == nullptr)
    {
        return;
    }

    for (size_t index = 0; index < dock->state.model.item_count; ++index)
    {
        const reach_dock_item_model *item = &dock->state.model.items[index];
        const uint16_t *icon_path = item->application.icon_ref;
        if (icon_path != nullptr && icon_path[0] != 0)
        {
            reach_icon_service_touch(dock->icons, icon_path, icon_size_px);
        }
        if (item->window_icon_ref[0])
            reach_icon_service_touch(dock->icons, item->window_icon_ref, icon_size_px);
    }

    reach_recycle_bin_snapshot recycle_bin = {};
    reach_recycle_bin_snapshot_take(dock->recycle_bin, &recycle_bin);
    if (dock->recycle_bin_shown && recycle_bin.sample.icon_ref[0] != 0)
    {
        reach_icon_service_touch(dock->icons, recycle_bin.sample.icon_ref, icon_size_px);
    }
    if (dock->recycle_bin_shown && dock->recycle_bin_fallback_icon_ref[0] != 0)
    {
        reach_icon_service_touch(dock->icons, dock->recycle_bin_fallback_icon_ref, icon_size_px);
    }
}

void reach_dock_prefetch_icons(reach_dock *dock, int32_t icon_size_px)
{
    if (dock == nullptr || dock->icons == nullptr)
    {
        return;
    }
    if (!dock->icons_dirty && dock->last_prefetch_icon_size_px == icon_size_px)
    {
        return;
    }

    for (size_t index = 0; index < dock->state.model.item_count; ++index)
    {
        const reach_dock_item_model *item = &dock->state.model.items[index];
        const uint16_t *icon_path = item->application.icon_ref;
        if (icon_path != nullptr && icon_path[0] != 0)
        {
            reach_icon_service_prefetch(dock->icons, icon_path, icon_size_px);
        }
        if (item->window_icon_ref[0])
            reach_icon_service_prefetch(dock->icons, item->window_icon_ref, icon_size_px);
    }

    reach_recycle_bin_snapshot recycle_bin = {};
    reach_recycle_bin_snapshot_take(dock->recycle_bin, &recycle_bin);
    if (dock->recycle_bin_shown && recycle_bin.sample.icon_ref[0] != 0)
    {
        reach_icon_service_prefetch(dock->icons, recycle_bin.sample.icon_ref, icon_size_px);
    }
    dock->icons_dirty = 0;
    dock->last_prefetch_icon_size_px = icon_size_px;
}

reach_dock_state *reach_dock_state_mut(reach_dock *animations)
{
    return animations != nullptr ? &animations->state : nullptr;
}

const reach_motion *reach_dock_press_feedback(const reach_dock *dock)
{
    return dock != nullptr ? &dock->press_feedback : nullptr;
}

const reach_dock_gpu_motion *reach_dock_gpu_motion_ptr(const reach_dock *dock)
{
    return dock != nullptr ? &dock->gpu : nullptr;
}

static reach_pressable_feedback_style reach_dock_pressable_feedback(reach_dock *dock)
{
    reach_pressable_feedback_style feedback = {};
    if (dock != nullptr)
    {
        feedback.motion = &dock->press_feedback;
        feedback.pressed_value = 0.50f;
    }
    return feedback;
}

reach_result reach_dock_create(reach_dock **out_animations)
{
    if (out_animations == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }
    reach_dock *animations = new (std::nothrow) reach_dock();
    if (animations == nullptr)
    {
        return REACH_ERROR;
    }
    animations->render_scratch = new (std::nothrow) reach_dock_render_scratch();
    if (animations->render_scratch == nullptr)
    {
        delete animations;
        return REACH_ERROR;
    }
    if (reach_dock_feature_model_init(&animations->state.model) != REACH_OK)
    {
        delete animations->render_scratch;
        delete animations;
        return REACH_ERROR;
    }
    reach_dock_model_defaults(&animations->metrics);
    reach_motion_set(&animations->size_scale, 1.0f);
    animations->configured_size = REACH_CONFIG_DOCK_SIZE_MAX;
    reach_motion_set(&animations->y_motion, 0.0f);
    reach_motion_set(&animations->presentation_y, 0.0f);
    animations->presentation_y_valid = 1;
    animations->auto_hide = 1;
    animations->model_dirty = 1;
    animations->icons_dirty = 1;
    for (reach_motion &motion : animations->slot_motions)
        reach_motion_set(&motion, 0.0f);
    reach_reorder_drag_reset(&animations->state.drag.item);
    reach_reorder_slides_reset(animations->state.item_slides.data(),
                               animations->state.item_slides.size());
    animations->state.drag.target_index = SIZE_MAX;
    animations->state.hovered_item = SIZE_MAX;
    reach_pressable_init(&animations->state.pressable);
    reach_motion_set(&animations->press_feedback, 0.0f);
    *out_animations = animations;
    return REACH_OK;
}

void reach_dock_destroy(reach_dock *animations)
{
    if (animations != nullptr)
    {
        reach_dock_feature_model_destroy(&animations->state.model);
        delete animations->render_scratch;
    }
    delete animations;
}

static void reach_dock_sample_at(reach_dock *animations, double now_seconds,
                                 reach_feature_tick_result *out)
{
    if (out != nullptr)
    {
        *out = {};
    }
    if (animations == nullptr)
    {
        return;
    }
    reach_dock_state *state = &animations->state;
    const int32_t slots_were_animating =
        reach_dock_slots_animating(animations) || reach_dock_size_animating(animations);
    const int32_t y_was_animating =
        reach_motion_active_at(&animations->y_motion, animations->sampled_seconds);
    const int32_t snap_was_active =
        reach_motion_active_at(&state->drag.item.snap, animations->sampled_seconds);
    const size_t prev_feedback = reach_pressable_feedback_index(&state->pressable);

    animations->sampled_seconds = now_seconds;

    int32_t redraw = 0;

    reach_pressable_feedback_style feedback = reach_dock_pressable_feedback(animations);
    reach_pressable_settle_feedback(&state->pressable, &feedback);
    if (prev_feedback != reach_pressable_feedback_index(&state->pressable))
    {
        redraw = 1;
    }
    if (snap_was_active && !reach_motion_active_at(&state->drag.item.snap, now_seconds))
    {
        redraw = 1;
    }
    if (y_was_animating && !reach_motion_active_at(&animations->y_motion, now_seconds))
    {
        reach_dock_sync_presentation_y(animations, now_seconds);
        if (out != nullptr)
        {
            out->relayout = 1;
        }
    }
    if (state->drag.pending_active && state->drag.pending_deadline > 0.0 &&
        now_seconds >= state->drag.pending_deadline)
    {
        state->drag.pending_active = 0;
        state->drag.pending_key = 0;
        state->drag.pending_pinned = 0;
        state->drag.pending_deadline = 0.0;
        reach_dock_mark_items_changed(animations);
        redraw = 1;
        if (out != nullptr)
        {
            out->relayout = 1;
        }
    }

    reach_dock_settle_slots(animations);
    const int32_t slots_now = reach_dock_slots_animating(animations);
    const int32_t size_now = reach_dock_size_animating(animations);
    const int32_t still_animating = slots_now || size_now;
    const reach_dock_gpu_mode mode = animations->gpu.mode;
    const int32_t gpu_active = !animations->resize_active &&
                               (mode == REACH_DOCK_GPU_SLOTS || mode == REACH_DOCK_GPU_SIZE_SCALE);
    const int32_t gpu_mismatched = (mode == REACH_DOCK_GPU_SLOTS && size_now) ||
                                   (mode == REACH_DOCK_GPU_SIZE_SCALE && slots_now);
    if ((!gpu_active && (slots_were_animating || still_animating)) ||
        (gpu_active && (!still_animating || gpu_mismatched)))
    {
        redraw = 1;
        if (out != nullptr)
        {
            out->relayout = 1;
        }
    }

    if (redraw && out != nullptr)
    {
        out->redraw = 1;
    }
}

void reach_dock_mark_items_changed(reach_dock *dock)
{
    if (dock != nullptr)
    {
        dock->state.items_changed = 1;
        dock->model_dirty = 1;
        dock->icons_dirty = 1;
    }
}

int32_t reach_dock_take_items_changed(reach_dock *dock)
{
    if (dock == nullptr || !dock->state.items_changed)
    {
        return 0;
    }
    dock->state.items_changed = 0;
    return 1;
}

static void reach_dock_bar_begin_session(void *capsule)
{
    reach_dock *dock = static_cast<reach_dock *>(capsule);
    if (dock != nullptr)
    {
        reach_bar_begin_reveal_session(&dock->state.visibility);
    }
}

static void reach_dock_reset_reveal_state(reach_dock *dock)
{
    if (dock == nullptr)
    {
        return;
    }
    reach_bar_visibility_reset(&dock->state.visibility);
    reach_pressable_feedback_style feedback = reach_dock_pressable_feedback(dock);
    reach_pressable_reset(&dock->state.pressable, &feedback);
}

static void reach_dock_reset_model(reach_dock *dock)
{
    if (dock != nullptr)
    {
        reach_dock_feature_model_reset(&dock->state.model);
    }
}

static int32_t reach_dock_window_matches_app_thunk(void *user,
                                                   const reach_pinned_app_model *pinned_app,
                                                   const reach_window_snapshot *window)
{
    (void)user;
    return reach_window_tracking_window_matches_app(pinned_app, window);
}

static void reach_dock_feature_model_build_items_override(
    reach_dock *dock, reach_dock_feature_model *model, uint32_t *next_key,
    const reach_pinned_app_model *pinned_apps, size_t pinned_app_count,
    const reach_window_snapshot *open_windows, const uint32_t *window_group_ids,
    size_t open_window_count, reach_dock_window_matches_pinned_fn window_matches_pinned,
    void *match_user, uint32_t override_key, int32_t override_pinned);

static void reach_dock_build_items(reach_dock *dock, const reach_pinned_app_model *pinned_apps,
                                   size_t pinned_app_count)
{
    if (dock == nullptr)
    {
        return;
    }
    uint32_t override_key = 0;
    int32_t override_pinned = 0;
    if (dock->state.drag.preview_active && reach_dock_drag_item_key(&dock->state.drag) != 0)
    {
        override_key = reach_dock_drag_item_key(&dock->state.drag);
        override_pinned = dock->state.drag.preview_pinned;
    }
    else if (dock->state.drag.pending_active && dock->state.drag.pending_key != 0)
    {
        override_key = dock->state.drag.pending_key;
        override_pinned = dock->state.drag.pending_pinned;
    }
    reach_dock_feature_model_build_items_override(
        dock, &dock->state.model, &dock->next_app_key, pinned_apps, pinned_app_count,
        reach_window_tracking_windows(dock->windows),
        reach_window_tracking_window_group_ids(dock->windows),
        reach_window_tracking_window_count(dock->windows), reach_dock_window_matches_app_thunk,
        nullptr, override_key, override_pinned);
}

size_t reach_dock_collect_item_windows(reach_dock *dock, size_t item_index, reach_menu_window *out,
                                       size_t cap)
{
    if (dock == nullptr || out == nullptr || cap == 0 || item_index >= dock->state.model.item_count)
    {
        return 0;
    }

    const reach_dock_item_model *item = &dock->state.model.items[item_index];
    size_t count = 0;
    for (size_t index = 0; index < item->instance_count && count < cap; ++index)
    {
        const reach_window_snapshot *window =
            reach_window_tracking_window_by_id(dock->windows, item->instances[index]);
        out[count].window = item->instances[index];
        reach_copy_utf16(out[count].title, REACH_MENU_TEXT_CAPACITY,
                         window != nullptr ? window->title : nullptr);
        ++count;
    }
    return count;
}

static void reach_dock_resize_apply_percent(reach_dock *dock, float percent)
{
    reach_motion_set(&dock->size_scale, percent / (float)REACH_CONFIG_DOCK_SIZE_MAX);
}

static void reach_dock_resize_begin(reach_dock *dock, int32_t screen_axis)
{
    const float max_scale = dock->pointer_layout.max_size_scale;
    const int32_t cap = max_scale > 0.0f && max_scale < 1.0f
                            ? (int32_t)floorf(max_scale * (float)REACH_CONFIG_DOCK_SIZE_MAX)
                            : REACH_CONFIG_DOCK_SIZE_MAX;
    dock->resize_active = 1;
    dock->resize_start_scale = dock->size_scale.to;
    dock->resize_start_y = screen_axis;
    dock->resize_start_setting = dock->configured_size;
    dock->resize_start_visible_percent =
        (float)(dock->configured_size < cap ? dock->configured_size : cap);
    dock->resize_upper_percent =
        cap > REACH_CONFIG_DOCK_SIZE_MIN ? cap : REACH_CONFIG_DOCK_SIZE_MIN;
    dock->resize_raster_scale =
        (float)dock->resize_upper_percent / (float)REACH_CONFIG_DOCK_SIZE_MAX;
    int32_t start_percent = (int32_t)lroundf(dock->resize_start_visible_percent);
    if (start_percent < REACH_CONFIG_DOCK_SIZE_MIN)
        start_percent = REACH_CONFIG_DOCK_SIZE_MIN;
    if (start_percent > dock->resize_upper_percent)
        start_percent = dock->resize_upper_percent;
    dock->resize_start_percent = start_percent;
    dock->resize_percent = start_percent;
}

static int32_t reach_dock_resize_move(reach_dock *dock, int32_t screen_axis)
{
    const float native_height = dock->pointer_layout.native_height > 0.0f
                                    ? dock->pointer_layout.native_height
                                    : dock->pointer_layout.bounds.height;
    if (native_height <= 0.0f)
        return 0;
    const float delta = dock->metrics.position == REACH_CONFIG_DOCK_POSITION_LEFT
                            ? (float)(screen_axis - dock->resize_start_y)
                            : (float)(dock->resize_start_y - screen_axis);
    float percent = dock->resize_start_visible_percent + delta / native_height * 100.0f;
    int32_t rounded = (int32_t)lroundf(percent);
    if (rounded < REACH_CONFIG_DOCK_SIZE_MIN)
        rounded = REACH_CONFIG_DOCK_SIZE_MIN;
    if (rounded > dock->resize_upper_percent)
        rounded = dock->resize_upper_percent;
    if (rounded == dock->resize_percent)
        return 0;
    dock->resize_percent = rounded;
    reach_dock_resize_apply_percent(dock, (float)rounded);
    return 1;
}

static void reach_dock_resize_cancel(reach_dock *dock)
{
    if (!dock->resize_active)
        return;
    dock->resize_active = 0;
    reach_motion_set(&dock->size_scale, dock->resize_start_scale);
}

static void reach_dock_resize_commit(reach_dock *dock)
{
    dock->resize_active = 0;
    if (dock->resize_percent == dock->resize_start_percent)
    {
        reach_motion_set(&dock->size_scale, dock->resize_start_scale);
        return;
    }
    const int32_t save = dock->resize_percent;
    dock->configured_size = save;
    reach_dock_resize_apply_percent(dock, (float)save);
    if (save != dock->resize_start_setting && dock->size_writer.submit != nullptr)
        (void)dock->size_writer.submit(dock->size_writer.context, save);
}

static int32_t reach_dock_resize_edge_disarm(reach_dock *dock)
{
    const int32_t was_armed = dock->resize_edge_armed;
    dock->resize_edge_armed = 0;
    dock->resize_edge_dwell_deadline = 0.0;
    return was_armed;
}

static void reach_dock_resize_edge_hover(reach_dock *dock, int32_t on_edge,
                                         reach_capsule_pointer_result *out)
{
    if (!on_edge)
    {
        if (reach_dock_resize_edge_disarm(dock))
            out->relayout = 1;
        return;
    }
    if (dock->resize_edge_armed || dock->resize_edge_dwell_deadline > 0.0)
        return;
    dock->resize_edge_dwell_deadline =
        reach_motion_now_seconds() + reach_dock_metrics_values.resize_edge_dwell_seconds;
}

static void reach_dock_capsule_reset(void *capsule)
{
    reach_dock *dock = static_cast<reach_dock *>(capsule);
    reach_dock_reset_model(dock);
    if (dock != nullptr)
    {
        reach_dock_resize_cancel(dock);
        (void)reach_dock_resize_edge_disarm(dock);
        dock->pointer_layout_valid = 0;
        dock->settled_bounds_valid = 0;
        dock->envelope_bounds = {};
        dock->max_reveal_travel = 0.0f;
        reach_motion_set(&dock->presentation_y, 0.0f);
        dock->presentation_y_valid = 1;
        dock->model_dirty = 1;
        dock->icons_dirty = 1;
        dock->last_prefetch_icon_size_px = 0;
        dock->last_build_pinned_apps = nullptr;
        dock->last_build_pinned_app_count = 0;
        dock->dying_identity_count = 0;
        reach_dock_reset_gpu(&dock->gpu);
        dock->recycle_bin_aimed = 0;
        dock->dragged_over = 0;
        dock->state.hovered_item = SIZE_MAX;
        dock->hover_owner_key = 0;
        dock->hover_deadline = 0.0;
        dock->hover_warm = 0;
        dock->hover_yielding = 0;
        reach_reorder_drag_reset(&dock->state.drag.item);
        dock->state.drag.target_index = SIZE_MAX;
        dock->state.drag.preview_active = 0;
        dock->state.drag.preview_pinned = 0;
        dock->state.drag.started_pinned = 0;
        dock->state.drag.started_pin_id = 0;
        dock->state.drag.pending_active = 0;
        dock->state.drag.pending_key = 0;
        dock->state.drag.pending_pinned = 0;
        dock->state.drag.pending_deadline = 0.0;
        reach_pressable_feedback_style feedback = reach_dock_pressable_feedback(dock);
        reach_pressable_reset(&dock->state.pressable, &feedback);
        reach_bar_trespass_cache_reset(&dock->trespass);

        dock->slots_synced = 0;
        dock->slot_order_count = 0;
        std::vector<reach_dock_slot>().swap(dock->slots);
        std::vector<size_t>().swap(dock->slot_order);
        std::vector<reach_motion>().swap(dock->slot_motions);
        std::vector<reach_menu_window>().swap(dock->menu_windows);
        std::vector<reach_reorder_slide>().swap(dock->state.item_slides);
        dock->pointer_layout = {};
        dock->gpu = {};
        *dock->render_scratch = {};
    }
}

static void reach_dock_reveal_due_hover(reach_dock *dock, double now_seconds);

static void reach_dock_capsule_tick(void *capsule, double, reach_feature_tick_result *out)
{
    reach_dock *dock = static_cast<reach_dock *>(capsule);
    double now = reach_motion_now_seconds();
    reach_dock_sample_at(dock, now, out);
    if (dock != nullptr)
    {
        reach_dock_reveal_due_hover(dock, now);
        reach_recycle_bin_snapshot recycle_bin = {};
        reach_recycle_bin_snapshot_take(dock->recycle_bin, &recycle_bin);
        if (out != nullptr && dock->recycle_bin_generation != recycle_bin.generation)
        {
            dock->recycle_bin_generation = recycle_bin.generation;
            reach_dock_mark_icons_dirty(dock);
            out->redraw = 1;
        }
        if (out != nullptr && dock->resize_edge_dwell_deadline > 0.0 &&
            now >= dock->resize_edge_dwell_deadline)
        {
            dock->resize_edge_dwell_deadline = 0.0;
            dock->resize_edge_armed = 1;
            out->relayout = 1;
        }
        int32_t hopping = 0;
        int32_t advanced = 0;
        for (reach_dock_slot &slot : dock->slots)
        {
            advanced |= reach_dock_attention_slot_tick(&slot.attention, &dock->y_motion, now);
            hopping |= slot.attention.hop_phase > 0;
        }
        const int32_t hold_ended = reach_dock_attention_tick_hold(&dock->attention, hopping, now);
        const int32_t changed = reach_dock_attention_take_changed(&dock->attention, dock->windows);
        if (out != nullptr)
        {
            out->redraw |= advanced || changed;
            out->relayout |= hold_ended || changed;
        }
    }
}

static int32_t reach_dock_capsule_is_open(const void *capsule)
{
    (void)capsule;
    return 1;
}

static void reach_dock_capsule_on_game_mode(void *capsule, int32_t enabled)
{
    if (enabled)
    {
        reach_dock *dock = static_cast<reach_dock *>(capsule);
        if (dock != nullptr)
        {
            reach_dock_resize_cancel(dock);
            (void)reach_dock_resize_edge_disarm(dock);
            reach_bar_trespass_cache_reset(&dock->trespass);
        }
        reach_dock_reset_reveal_state(static_cast<reach_dock *>(capsule));
        reach_dock_clear_item_x_animations(static_cast<reach_dock *>(capsule));
    }
}

static int32_t reach_dock_capsule_needs_frame(const void *capsule)
{
    const reach_dock *dock = static_cast<const reach_dock *>(capsule);
    if (dock == nullptr)
        return 0;
    return dock->gpu.mode == REACH_DOCK_GPU_CPU_FALLBACK &&
           (reach_dock_slots_animating(dock) || reach_dock_size_animating(dock));
}

static int32_t reach_dock_capsule_pointer_sequence_active(const void *capsule)
{
    const reach_dock *dock = static_cast<const reach_dock *>(capsule);
    return dock != nullptr &&
           (dock->resize_active || reach_pressable_tracking(&dock->state.pressable));
}

static int32_t reach_dock_capsule_wants_pointer_move(const void *capsule)
{
    return reach_dock_capsule_pointer_sequence_active(capsule);
}

static int32_t reach_dock_capsule_pointer_capture_active(const void *capsule)
{
    const reach_dock *dock = static_cast<const reach_dock *>(capsule);
    return dock != nullptr &&
           (dock->resize_active || reach_pressable_tracking(&dock->state.pressable));
}

static void reach_dock_capsule_surface_geometry(const void *capsule,
                                                reach_feature_surface_geometry *out)
{
    if (out == nullptr)
    {
        return;
    }
    *out = {};
    const reach_dock *dock = static_cast<const reach_dock *>(capsule);
    if (dock != nullptr && dock->pointer_layout_valid)
    {
        out->visible_bounds = dock->pointer_layout.bounds;
        out->envelope_bounds = dock->envelope_bounds;
        out->window_clip_bounds =
            dock->gpu.active_bounds.width > 0.0f && dock->gpu.active_bounds.height > 0.0f
                ? dock->gpu.active_bounds
                : dock->pointer_layout.bounds;
        if (dock->resize_edge_armed || dock->resize_active)
        {
            out->cursor_region = dock->pointer_layout.resize_edge;
            out->cursor_kind = reach_dock_position_is_vertical(dock->pointer_layout.position)
                                   ? REACH_CURSOR_RESIZE_HORIZONTAL
                                   : REACH_CURSOR_RESIZE_VERTICAL;
        }
    }
    if (dock == nullptr)
    {
        return;
    }
    out->deadline_seconds = dock->hover_deadline;
    reach_dock_add_deadline(&out->deadline_seconds, dock->resize_edge_dwell_deadline);
    reach_dock_add_deadline(&out->deadline_seconds, dock->attention.hold_deadline);
    if (dock->state.drag.pending_active)
    {
        reach_dock_add_deadline(&out->deadline_seconds, dock->state.drag.pending_deadline);
    }
    if (reach_pressable_feedback_index(&dock->state.pressable) != REACH_PRESSABLE_FEEDBACK_NONE &&
        reach_motion_active_at(&dock->press_feedback, dock->sampled_seconds))
    {
        reach_dock_add_deadline(&out->deadline_seconds,
                                reach_motion_deadline(&dock->press_feedback));
    }
    if (reach_motion_active_at(&dock->state.drag.item.snap, dock->sampled_seconds))
    {
        reach_dock_add_deadline(&out->deadline_seconds,
                                reach_motion_deadline(&dock->state.drag.item.snap));
    }
    for (const reach_dock_slot &slot : dock->slots)
    {
        reach_dock_add_deadline(&out->deadline_seconds,
                                reach_dock_attention_slot_deadline(&slot.attention));
    }
    out->manage_monitor_work_area = 1;
    out->reserve_monitor_work_area = !dock->auto_hide && dock->settled_bounds_valid;
    out->has_work_area_edge = 1;
    out->work_area_edge = reach_dock_bar_edge(dock->metrics.position);
    out->bar_reveal_policy =
        dock->auto_hide ? REACH_FEATURE_BAR_REVEAL_ALWAYS : REACH_FEATURE_BAR_REVEAL_FULLSCREEN;
    out->bar_hold_shown = dock->attention.hold_deadline > 0.0;
    if (out->reserve_monitor_work_area)
    {
        float gap = 0.0f;
        if (dock->metrics.position == REACH_CONFIG_DOCK_POSITION_LEFT)
        {
            gap = dock->settled_bounds.x - dock->arranged_monitor_bounds.x;
        }
        else if (dock->metrics.position == REACH_CONFIG_DOCK_POSITION_RIGHT)
        {
            gap = dock->arranged_monitor_bounds.x + dock->arranged_monitor_bounds.width -
                  (dock->settled_bounds.x + dock->settled_bounds.width);
        }
        else
        {
            gap = dock->arranged_monitor_bounds.y + dock->arranged_monitor_bounds.height -
                  (dock->settled_bounds.y + dock->settled_bounds.height);
        }
        out->work_area_bounds = dock->settled_bounds;
        out->work_area_clearance = gap > 0.0f ? gap : 0.0f;
    }
    const int32_t gpu_animating =
        dock->gpu.mode == REACH_DOCK_GPU_SLOTS || dock->gpu.mode == REACH_DOCK_GPU_SIZE_SCALE;
    if (gpu_animating && dock->pointer_layout_valid)
    {
        out->has_input_bounds = 1;
        out->input_bounds = dock->gpu.body_motion;
        reach_dock_add_deadline(&out->deadline_seconds, dock->gpu.deadline_seconds);
    }
    if (!dock->pointer_layout_valid)
    {
        return;
    }
    out->presentation.retained = 1;
    out->presentation.max_scale = 1.0f;
    const float reveal_travel = dock->max_reveal_travel > 0.0f ? dock->max_reveal_travel : 0.0f;
    if (dock->metrics.position == REACH_CONFIG_DOCK_POSITION_LEFT)
    {
        out->presentation.translation_bounds = {-reveal_travel, 0.0f, reveal_travel, 0.0f};
    }
    else if (dock->metrics.position == REACH_CONFIG_DOCK_POSITION_RIGHT)
    {
        out->presentation.translation_bounds = {0.0f, 0.0f, reveal_travel, 0.0f};
    }
    else
    {
        out->presentation.translation_bounds = {0.0f, 0.0f, 0.0f, reveal_travel};
    }
    reach_motion_set(&out->presentation.group.opacity, 1.0f);
    reach_motion_set(&out->presentation.group.scale, 1.0f);
    if (reach_dock_position_is_vertical(dock->metrics.position))
    {
        out->presentation.group.x = dock->presentation_y;
    }
    else
    {
        out->presentation.group.y = dock->presentation_y;
    }
    if (dock->state.visibility.animation_initialized &&
        reach_motion_active_at(&dock->y_motion, dock->sampled_seconds))
    {
        reach_dock_add_deadline(&out->deadline_seconds, reach_motion_deadline(&dock->y_motion));
    }
}

static reach_dock_interaction_context reach_dock_capsule_interaction_context(reach_dock *dock)
{
    reach_dock_interaction_context ctx = {};
    if (dock != nullptr)
    {
        ctx.layout = dock->pointer_layout_valid ? &dock->pointer_layout : nullptr;
    }
    return ctx;
}

static int32_t reach_dock_capsule_screen_x(const reach_dock *dock, int32_t local_x)
{
    return dock != nullptr && dock->pointer_layout_valid
               ? static_cast<int32_t>((float)local_x + dock->pointer_layout.bounds.x)
               : local_x;
}

static int32_t reach_dock_capsule_screen_y(const reach_dock *dock, int32_t local_y)
{
    return dock != nullptr && dock->pointer_layout_valid
               ? static_cast<int32_t>((float)local_y + dock->pointer_layout.bounds.y)
               : local_y;
}

static void reach_dock_notify_item_hovered(reach_dock *dock, size_t item_index)
{
    if (dock == nullptr || dock->routes.item_hovered == nullptr)
    {
        return;
    }
    if (!reach_dock_build_menu_request(dock, item_index, 0.0f, 0.0f, &dock->hover_request) ||
        (dock->hover_request.window_count == 0 && dock->hover_request.label[0] == 0))
    {
        dock->routes.item_hovered(dock->routes.user, nullptr);
        return;
    }
    dock->hover_owner_key = item_index == REACH_DOCK_RECYCLE_BIN_INDEX
                                ? REACH_DOCK_RECYCLE_BIN_KEY
                                : reach_dock_item_key_at(&dock->state.model, item_index);
    dock->hover_warm = 1;
    dock->routes.item_hovered(dock->routes.user, &dock->hover_request);
}

static void reach_dock_hover_item(reach_dock *dock, size_t item_index)
{
    if (item_index < dock->state.model.item_count && dock->last_prefetch_icon_size_px > 0)
    {
        const auto &item = dock->state.model.items[item_index];
        reach_icon_service_prefetch(dock->icons, item.application.icon_ref,
                                    dock->last_prefetch_icon_size_px);
        reach_icon_service_prefetch(dock->icons, item.window_icon_ref,
                                    dock->last_prefetch_icon_size_px);
    }
    dock->state.hovered_item = item_index;
    dock->hover_deadline = 0.0;
    dock->hover_yielding = 0;
    if (item_index == SIZE_MAX)
    {
        reach_dock_notify_item_hovered(dock, item_index);
        return;
    }
    const double takeover = dock->routes.hover_takeover_seconds != nullptr
                                ? dock->routes.hover_takeover_seconds(dock->routes.user)
                                : 0.0;
    const double now = reach_motion_now_seconds();
    if (takeover > now)
    {
        dock->hover_deadline = takeover;
        dock->hover_yielding = 1;
        return;
    }
    if (takeover > 0.0 || dock->hover_warm)
    {
        reach_dock_notify_item_hovered(dock, item_index);
        return;
    }
    dock->hover_deadline = now + reach_dock_metrics_values.hover_reveal_delay_seconds;
}

static void reach_dock_end_hover(reach_dock *dock)
{
    dock->hover_warm = 0;
    dock->hover_yielding = 0;
    if (dock->state.hovered_item != SIZE_MAX)
    {
        reach_dock_hover_item(dock, SIZE_MAX);
    }
    dock->hover_deadline = 0.0;
}

static void reach_dock_reveal_due_hover(reach_dock *dock, double now_seconds)
{
    if (dock->hover_deadline <= 0.0 || now_seconds < dock->hover_deadline)
    {
        return;
    }
    dock->hover_deadline = 0.0;
    if (reach_draggable_tracking(&dock->state.drag.item.gesture) ||
        dock->state.hovered_item == SIZE_MAX)
    {
        return;
    }
    if (dock->hover_yielding)
    {
        reach_dock_hover_item(dock, dock->state.hovered_item);
    }
    else
    {
        reach_dock_notify_item_hovered(dock, dock->state.hovered_item);
    }
}

static void
reach_dock_capsule_apply_interaction_result(reach_dock *dock,
                                            const reach_dock_interaction_result *interaction,
                                            reach_capsule_pointer_result *out)
{
    if (dock == nullptr || interaction == nullptr || out == nullptr)
    {
        return;
    }
    out->redraw = out->redraw || interaction->redraw;
    if (interaction->rebuild_items)
    {
        reach_dock_mark_items_changed(dock);
        out->relayout = 1;
    }
    if (interaction->move_pin)
    {
        out->action.kind = REACH_FEATURE_ACTION_MOVE_PIN;
        out->action.id = interaction->move_pin_id;
        out->action.index = interaction->move_pin_target;
    }
    else if (interaction->unpin && interaction->unpin_id != 0)
    {
        out->action.kind = REACH_FEATURE_ACTION_UNPIN_APP;
        out->action.id = interaction->unpin_id;
    }
    else if (interaction->pin && interaction->pin_item_index < dock->state.model.item_count)
    {
        const reach_dock_item_model *item = &dock->state.model.items[interaction->pin_item_index];
        out->action.kind = REACH_FEATURE_ACTION_PIN_APP;
        out->action.flags = REACH_FEATURE_ACTION_FLAG_PIN_AT_INDEX;
        out->action.index = interaction->pin_insert_index;
        out->action.window = item->window;
        out->action.target.kind = REACH_FEATURE_TARGET_APP;
        out->action.target.launch_kind = item->application.launch.kind;
        out->action.target.path = item->application.launch.path;
        out->action.target.arguments = item->application.launch.arguments;
        out->action.target.icon_ref = item->application.icon_ref;
        out->action.target.app_user_model_id = item->application.identity.app_user_model_id;
    }
}

static const uint64_t REACH_DOCK_PRESSABLE_TRIGGER = UINT64_MAX - 1;

static uint64_t reach_dock_pressable_target(const reach_dock *dock, reach_dock_hit_result hit,
                                            reach_pointer_button button)
{
    if (dock != nullptr && hit.type == REACH_DOCK_HIT_ITEM &&
        hit.index < dock->state.model.item_count)
    {
        return (uint64_t)reach_dock_item_key_at(&dock->state.model, hit.index);
    }
    if (hit.type == REACH_DOCK_HIT_RECYCLE_BIN && button != REACH_POINTER_BUTTON_MIDDLE)
    {
        return REACH_DOCK_RECYCLE_BIN_KEY;
    }
    if (button == REACH_POINTER_BUTTON_PRIMARY && hit.type == REACH_DOCK_HIT_TRIGGER)
    {
        return REACH_DOCK_PRESSABLE_TRIGGER;
    }
    return REACH_PRESSABLE_TARGET_NONE;
}

static void reach_dock_capsule_apply_pressable_result(const reach_pressable_result *pressable,
                                                      reach_capsule_pointer_result *out)
{
    if (pressable == nullptr || out == nullptr)
    {
        return;
    }
    out->redraw = out->redraw || pressable->redraw;
    if (pressable->capture != 0)
    {
        out->capture = pressable->capture;
    }
    out->sync_pointer_subscriptions =
        out->sync_pointer_subscriptions || pressable->sync_pointer_subscriptions;
}

static int32_t reach_dock_capsule_publish_open_item(reach_dock *dock, size_t item_index,
                                                    uint32_t flags,
                                                    reach_capsule_pointer_result *out)
{
    if (dock == nullptr || out == nullptr ||
        !reach_dock_build_menu_request(dock, item_index, 0.0f, 0.0f, &dock->action_request) ||
        dock->action_request.path[0] == 0)
    {
        return 0;
    }
    out->action.kind = REACH_FEATURE_ACTION_OPEN_TARGET;
    out->action.flags |= flags;
    out->action.id = dock->action_request.pin_id;
    out->action.target.kind = REACH_FEATURE_TARGET_APP;
    out->action.target.path = dock->action_request.path;
    out->action.target.arguments =
        dock->action_request.arguments[0] != 0 ? dock->action_request.arguments : nullptr;
    out->action.target.app_user_model_id = dock->action_request.app_user_model_id[0] != 0
                                               ? dock->action_request.app_user_model_id
                                               : nullptr;
    out->action.target.display_name = dock->action_request.label;
    out->action.target.launch_kind = dock->action_request.launch_kind;
    return 1;
}

static void reach_dock_capsule_handle_pointer(void *capsule, const reach_pointer_event *event,
                                              reach_capsule_pointer_result *out)
{
    if (out != nullptr)
    {
        *out = {};
    }
    reach_dock *dock = static_cast<reach_dock *>(capsule);
    if (dock == nullptr || event == nullptr || out == nullptr)
    {
        return;
    }

    if (dock->resize_active)
    {
        const int32_t screen_axis =
            reach_dock_position_is_vertical(dock->metrics.position) ? event->x : event->y;
        if (event->kind == REACH_POINTER_EVENT_MOVE)
        {
            out->handled = 1;
            if (reach_dock_resize_move(dock, screen_axis))
            {
                out->redraw = 1;
                out->relayout = 1;
            }
        }
        else if (event->kind == REACH_POINTER_EVENT_UP &&
                 event->button == REACH_POINTER_BUTTON_PRIMARY)
        {
            (void)reach_dock_resize_move(dock, screen_axis);
            reach_dock_resize_commit(dock);
            (void)reach_dock_resize_edge_disarm(dock);
            out->handled = out->redraw = out->relayout = 1;
            out->capture = -1;
            out->sync_pointer_subscriptions = 1;
        }
        else if (event->kind == REACH_POINTER_EVENT_CANCEL)
        {
            reach_dock_resize_cancel(dock);
            (void)reach_dock_resize_edge_disarm(dock);
            out->handled = out->redraw = out->relayout = 1;
            out->capture = -1;
            out->sync_pointer_subscriptions = 1;
        }
        return;
    }

    const int32_t raw_screen_axis =
        reach_dock_position_is_vertical(dock->metrics.position) ? event->x : event->y;
    reach_pointer_event local_event = *event;
    if (dock->pointer_layout_valid)
    {
        reach_point_i32 local = reach_dock_local_point(&dock->pointer_layout, event->x, event->y);
        local_event.x = local.x;
        local_event.y = local.y;
    }
    event = &local_event;
    reach_dock_state *state = &dock->state;
    reach_dock_interaction_context interaction_ctx = reach_dock_capsule_interaction_context(dock);
    reach_dock_hit_result hit = {};
    hit.type = REACH_DOCK_HIT_NONE;
    hit.index = SIZE_MAX;
    if (dock->pointer_layout_valid)
    {
        hit = reach_dock_hit_test(&dock->pointer_layout, event->x, event->y);
        reach_dock_gate_animating_hit(dock, &hit);
    }

    if (event->kind == REACH_POINTER_EVENT_DOWN)
    {
        if (hit.type == REACH_DOCK_HIT_RESIZE_EDGE && dock->resize_edge_armed &&
            event->button == REACH_POINTER_BUTTON_PRIMARY)
        {
            reach_dock_resize_begin(dock, raw_screen_axis);
            out->handled = 1;
            out->redraw = 1;
            out->relayout = 1;
            out->capture = 1;
            out->sync_pointer_subscriptions = 1;
            return;
        }
        uint64_t target = reach_dock_pressable_target(dock, hit, event->button);
        if (target == REACH_PRESSABLE_TARGET_NONE)
        {
            return;
        }
        reach_pressable_feedback_style feedback = reach_dock_pressable_feedback(dock);
        reach_pressable_result pressable = {};
        size_t feedback_index =
            hit.type == REACH_DOCK_HIT_TRIGGER ? REACH_DOCK_FEEDBACK_TRIGGER : hit.index;
        reach_pressable_press(&state->pressable, event->button, target, feedback_index, &feedback,
                              &pressable);
        reach_dock_capsule_apply_pressable_result(&pressable, out);
        if (hit.type == REACH_DOCK_HIT_TRIGGER)
        {
            out->handled = 1;
            out->control = {REACH_DOCK_CONTROL_TRIGGER, REACH_DOCK_TRIGGER_PRIMARY, 1};
            return;
        }
        if (hit.type == REACH_DOCK_HIT_RECYCLE_BIN)
        {
            out->handled = 1;
            out->control = {REACH_DOCK_CONTROL_ITEM, hit.index, 1,
                            event->button == REACH_POINTER_BUTTON_SECONDARY, target};
            return;
        }
        if (hit.type == REACH_DOCK_HIT_ITEM)
        {
            out->handled = 1;
            out->control = {REACH_DOCK_CONTROL_ITEM, hit.index, 1,
                            event->button == REACH_POINTER_BUTTON_SECONDARY, target};
            if (event->button == REACH_POINTER_BUTTON_PRIMARY)
            {
                reach_dock_interaction_result interaction = {};
                reach_dock_item_press(dock, hit.index, reach_dock_capsule_screen_x(dock, event->x),
                                      reach_dock_capsule_screen_y(dock, event->y), &interaction_ctx,
                                      &interaction);
                reach_dock_capsule_apply_interaction_result(dock, &interaction, out);
            }
            return;
        }
        return;
    }
    if (event->kind == REACH_POINTER_EVENT_UP)
    {
        int32_t moved = event->button == REACH_POINTER_BUTTON_PRIMARY &&
                        reach_draggable_tracking(&state->drag.item.gesture) &&
                        reach_draggable_moved(&state->drag.item.gesture);
        if (event->button == REACH_POINTER_BUTTON_PRIMARY &&
            reach_draggable_tracking(&state->drag.item.gesture))
        {
            reach_dock_interaction_result interaction = {};
            reach_dock_drag_end(dock, &interaction_ctx, &interaction);
            reach_dock_capsule_apply_interaction_result(dock, &interaction, out);
        }

        reach_pressable_feedback_style feedback = reach_dock_pressable_feedback(dock);
        reach_pressable_result pressable = {};
        reach_pressable_release(&state->pressable, event->button,
                                reach_dock_pressable_target(dock, hit, event->button), &feedback,
                                &pressable);
        reach_dock_capsule_apply_pressable_result(&pressable, out);
        if (event->button == REACH_POINTER_BUTTON_SECONDARY)
        {
            if (pressable.activated &&
                (hit.type == REACH_DOCK_HIT_RECYCLE_BIN ||
                 (hit.type == REACH_DOCK_HIT_ITEM && hit.index < state->model.item_count)))
            {
                out->handled = 1;
                if (dock->routes.item_context_menu != nullptr)
                {
                    reach_menu_request request = {};
                    if (reach_dock_build_menu_request(dock, hit.index, (float)event->x,
                                                      (float)event->y, &request))
                    {
                        dock->routes.item_context_menu(dock->routes.user, &request);
                    }
                }
            }
            return;
        }
        if (moved)
        {
            out->handled = 1;
            return;
        }
        if (pressable.activated_target == REACH_DOCK_PRESSABLE_TRIGGER)
        {
            out->handled = 1;
            if (dock->routes.trigger_activated != nullptr)
            {
                dock->routes.trigger_activated(dock->routes.user, REACH_DOCK_TRIGGER_PRIMARY);
            }
        }
        else if (pressable.activated_target == REACH_DOCK_RECYCLE_BIN_KEY)
        {
            out->handled = 1;
            out->action.kind = REACH_FEATURE_ACTION_OPEN_TARGET;
            out->action.target.kind = REACH_FEATURE_TARGET_RECYCLE_BIN;
        }
        else if (pressable.activated && hit.type == REACH_DOCK_HIT_ITEM &&
                 hit.index < state->model.item_count)
        {
            size_t item_index = hit.index;
            if (event->button == REACH_POINTER_BUTTON_MIDDLE)
            {
                out->handled = 1;
                (void)reach_dock_capsule_publish_open_item(
                    dock, item_index, REACH_FEATURE_ACTION_FLAG_NEW_INSTANCE, out);
                return;
            }
            reach_dock_item_action item_action =
                reach_dock_item_action_for_index(&state->model, item_index);
            out->handled = 1;
            if (item_action.type == REACH_DOCK_ITEM_ACTION_OPEN_APP)
            {
                (void)reach_dock_capsule_publish_open_item(dock, item_index, 0, out);
            }
            else if (item_action.type == REACH_DOCK_ITEM_ACTION_FOCUS_WINDOW)
            {
                out->action.kind = REACH_FEATURE_ACTION_TOGGLE_WINDOW_FOCUS;
                uintptr_t window = item_action.window;
                const reach_dock_item_model *item = &state->model.items[item_index];
                reach_workspace_id active = reach_window_tracking_active_workspace(dock->windows);
                const uintptr_t attention = reach_dock_attention_window(dock->windows, item);
                if (attention != 0)
                {
                    window = attention;
                }
                for (size_t index = 0; attention == 0 && index < item->instance_count; ++index)
                {
                    if (item->instances[index] != 0 &&
                        reach_window_tracking_window_workspace(dock->windows,
                                                               item->instances[index]) == active)
                    {
                        window = item->instances[index];
                        break;
                    }
                }
                out->action.window = window;
            }
        }
        return;
    }
    if (event->kind == REACH_POINTER_EVENT_MOVE)
    {
        reach_dock_resize_edge_hover(dock, hit.type == REACH_DOCK_HIT_RESIZE_EDGE, out);
        reach_pressable_feedback_style feedback = reach_dock_pressable_feedback(dock);
        reach_pressable_result pressable = {};
        reach_pressable_update(
            &state->pressable,
            reach_dock_pressable_target(dock, hit, reach_pressable_button(&state->pressable)),
            &pressable);
        reach_dock_capsule_apply_pressable_result(&pressable, out);
        if (!reach_draggable_tracking(&state->drag.item.gesture))
        {
            size_t hovered_item =
                hit.type == REACH_DOCK_HIT_RECYCLE_BIN ||
                        (hit.type == REACH_DOCK_HIT_ITEM && hit.index < state->model.item_count)
                    ? hit.index
                    : SIZE_MAX;
            if (hovered_item != state->hovered_item || dock->hover_yielding)
            {
                reach_dock_hover_item(dock, hovered_item);
            }
        }
        if (reach_draggable_tracking(&state->drag.item.gesture))
        {
            int32_t was_moved = reach_draggable_moved(&state->drag.item.gesture);
            reach_dock_interaction_result interaction = {};
            reach_dock_drag_update(dock, reach_dock_capsule_screen_x(dock, event->x),
                                   reach_dock_capsule_screen_y(dock, event->y), &interaction_ctx,
                                   &interaction);
            reach_dock_capsule_apply_interaction_result(dock, &interaction, out);
            if (!was_moved && reach_draggable_moved(&state->drag.item.gesture))
            {
                reach_pressable_disarm(&state->pressable, &feedback, &pressable);
                reach_dock_capsule_apply_pressable_result(&pressable, out);
            }
            out->handled = 1;
        }
        return;
    }
    if (event->kind == REACH_POINTER_EVENT_CANCEL)
    {
        if (reach_draggable_tracking(&state->drag.item.gesture))
        {
            reach_dock_interaction_result interaction = {};
            reach_dock_drag_cancel(dock, &interaction_ctx, &interaction);
            reach_dock_capsule_apply_interaction_result(dock, &interaction, out);
        }
        reach_pressable_feedback_style feedback = reach_dock_pressable_feedback(dock);
        reach_pressable_result pressable = {};
        reach_pressable_cancel(&state->pressable, &feedback, &pressable);
        reach_dock_capsule_apply_pressable_result(&pressable, out);
        reach_dock_end_hover(dock);
        reach_dock_resize_edge_hover(dock, 0, out);
        return;
    }
    if (event->kind == REACH_POINTER_EVENT_LEAVE)
    {
        reach_pressable_result pressable = {};
        reach_pressable_update(&state->pressable, REACH_PRESSABLE_TARGET_NONE, &pressable);
        reach_dock_capsule_apply_pressable_result(&pressable, out);
        reach_dock_end_hover(dock);
        reach_dock_resize_edge_hover(dock, 0, out);
    }
}

static int32_t reach_dock_capsule_control_at_point(const void *capsule, int32_t screen_x,
                                                   int32_t screen_y, reach_feature_control *out)
{
    const reach_dock *dock = static_cast<const reach_dock *>(capsule);
    if (dock == nullptr || out == nullptr || !dock->pointer_layout_valid)
    {
        return 0;
    }

    reach_point_i32 local = reach_dock_local_point(&dock->pointer_layout, screen_x, screen_y);
    reach_dock_hit_result hit = reach_dock_hit_test(&dock->pointer_layout, local.x, local.y);
    reach_dock_gate_animating_hit(dock, &hit);
    *out = {};
    switch (hit.type)
    {
    case REACH_DOCK_HIT_ITEM:
        out->slot = REACH_DOCK_CONTROL_ITEM;
        out->index = hit.index;
        out->identity = reach_dock_item_key_at(&dock->state.model, hit.index);
        out->valid = 1;
        return 1;
    case REACH_DOCK_HIT_RECYCLE_BIN:
        out->slot = REACH_DOCK_CONTROL_ITEM;
        out->index = hit.index;
        out->identity = REACH_DOCK_RECYCLE_BIN_KEY;
        out->valid = 1;
        return 1;
    case REACH_DOCK_HIT_TRIGGER:
        out->slot = REACH_DOCK_CONTROL_TRIGGER;
        out->valid = 1;
        return 1;
    default:
        return 0;
    }
}

void reach_dock_set_auto_hide(reach_dock *dock, int32_t auto_hide)
{
    if (dock != nullptr)
    {
        dock->auto_hide = auto_hide ? 1 : 0;
    }
}

reach_config_dock_position reach_dock_position(const reach_dock *dock)
{
    return dock != nullptr ? dock->metrics.position : REACH_CONFIG_DOCK_POSITION_BOTTOM;
}

void reach_dock_set_position(reach_dock *dock, reach_config_dock_position position)
{
    if (dock == nullptr || position < REACH_CONFIG_DOCK_POSITION_BOTTOM ||
        position > REACH_CONFIG_DOCK_POSITION_RIGHT || dock->metrics.position == position)
    {
        return;
    }
    dock->metrics.position = position;
    reach_dock_resize_cancel(dock);
    (void)reach_dock_resize_edge_disarm(dock);
    reach_reorder_drag_reset(&dock->state.drag.item);
    dock->state.drag.target_index = SIZE_MAX;
    dock->state.drag.preview_active = 0;
    dock->state.drag.preview_pinned = 0;
    dock->state.drag.started_pinned = 0;
    dock->state.drag.started_pin_id = 0;
    dock->state.drag.pending_active = 0;
    dock->state.drag.pending_key = 0;
    dock->state.drag.pending_pinned = 0;
    dock->state.drag.pending_deadline = 0.0;
    reach_dock_reset_reveal_state(dock);
    reach_motion_set(&dock->y_motion, 0.0f);
    reach_motion_set(&dock->presentation_y, 0.0f);
    dock->presentation_y_valid = 1;
    dock->reveal_shown_y = 0.0f;
    dock->reveal_travel = 0.0f;
    dock->max_reveal_travel = 0.0f;
    dock->settled_bounds_valid = 0;
    dock->pointer_layout_valid = 0;
    dock->envelope_bounds = {};
    reach_bar_trespass_cache_reset(&dock->trespass);
    reach_dock_reset_gpu(&dock->gpu);
    reach_dock_clear_item_x_animations(dock);
    reach_dock_mark_items_changed(dock);
}

void reach_dock_apply_config(reach_dock *dock, float height, int32_t size)
{
    if (dock == nullptr)
    {
        return;
    }
    if (height > 0.0f)
    {
        dock->metrics.height = height;
    }
    if (size >= REACH_CONFIG_DOCK_SIZE_MIN && size <= REACH_CONFIG_DOCK_SIZE_MAX)
    {
        float scale = (float)size / (float)REACH_CONFIG_DOCK_SIZE_MAX;
        dock->configured_size = size;
        if (dock->resize_active)
        {
            dock->resize_start_setting = size;
            dock->resize_start_scale = scale;
        }
        else if (!dock->size_configured)
            reach_motion_set(&dock->size_scale, scale);
        else if (dock->size_scale.to != scale)
            reach_motion_animate_spec_to_at(&dock->size_scale, scale,
                                            reach_motion_preset_spec(REACH_MOTION_PRESET_SMOOTH),
                                            reach_motion_now_seconds());
        dock->size_configured = 1;
    }
}

const reach_dock_layout *reach_dock_arranged_layout(const reach_dock *dock)
{
    return dock != nullptr && dock->pointer_layout_valid ? &dock->pointer_layout : nullptr;
}

static void reach_dock_observe_attention(reach_dock *dock);

int32_t reach_dock_arrange(reach_dock *dock, const reach_dock_arrange_context *ctx)
{
    if (dock == nullptr || ctx == nullptr)
    {
        return 0;
    }

    dock->metrics.icon_size = reach_dock_icon_box_size(dock->metrics.height);
    if (dock->settled_bounds_valid &&
        !reach_rect_equal(dock->arranged_monitor_bounds, ctx->monitor_bounds))
    {
        dock->settled_bounds_valid = 0;
    }
    dock->arranged_monitor_bounds = ctx->monitor_bounds;

    reach_ui_layout_input input = {};
    input.monitor_bounds = ctx->monitor_bounds;
    input.work_area = ctx->monitor_bounds;
    input.dpi_scale = ctx->dpi_scale;
    input.border_thickness = reach_border_thickness(ctx->dpi_scale);

    reach_dock_layout layout = {};
    if (reach_dock_layout_compute(&dock->metrics, &input, &layout) != REACH_OK)
    {
        return 0;
    }

    reach_dock_build_context build = {};
    build.dpi_scale = ctx->dpi_scale;
    build.icon_size = dock->metrics.icon_size;
    build.gap = dock->metrics.gap;
    build.size_scale = reach_motion_value_at(&dock->size_scale, dock->sampled_seconds);
    build.pinned_apps = dock->pinned_apps.data();
    build.pinned_app_count = dock->pinned_app_count;

    reach_rect_f32 before =
        dock->pointer_layout_valid ? dock->pointer_layout.bounds : reach_rect_f32{};
    int32_t items_changed = reach_dock_take_items_changed(dock);
    if (items_changed)
    {
        reach_dock_rebuild_items(
            dock, &build, dock->pointer_layout_valid ? &dock->pointer_layout : nullptr, &layout);
    }
    else
    {
        reach_dock_build_layout(dock, &build, &layout);
    }
    reach_dock_observe_attention(dock);

    if (items_changed && dock->hover_owner_key != 0 && dock->routes.item_windows_changed != nullptr)
    {
        size_t owner = reach_dock_index_for_key(dock, dock->hover_owner_key);
        if (reach_dock_build_menu_request(dock, owner, 0.0f, 0.0f, &dock->hover_request))
        {
            dock->routes.item_windows_changed(dock->routes.user, &dock->hover_request);
        }
        else
        {
            dock->routes.item_windows_changed(dock->routes.user, nullptr);
            dock->hover_owner_key = 0;
        }
    }
    if (dock->pointer_layout_valid && !dock->resize_active && !reach_dock_size_animating(dock) &&
        !reach_dock_slots_animating(dock))
    {
        dock->settled_bounds = dock->pointer_layout.bounds;
        dock->settled_bounds_valid = 1;
    }
    return !reach_rect_equal(before, dock->pointer_layout.bounds) ||
           dock->gpu.mode == REACH_DOCK_GPU_CPU_FALLBACK;
}

const reach_feature_capsule_ops *reach_dock_capsule_ops(void)
{
    static const reach_feature_capsule_ops ops = []
    {
        reach_feature_capsule_ops value = {};
        value.reset = reach_dock_capsule_reset;
        value.tick = reach_dock_capsule_tick;
        value.is_open = reach_dock_capsule_is_open;
        value.on_game_mode = reach_dock_capsule_on_game_mode;
        value.needs_frame = reach_dock_capsule_needs_frame;
        value.wants_pointer_move = reach_dock_capsule_wants_pointer_move;
        value.handle_pointer = reach_dock_capsule_handle_pointer;
        value.pointer_sequence_active = reach_dock_capsule_pointer_sequence_active;
        value.surface_geometry = reach_dock_capsule_surface_geometry;
        value.pointer_capture_active = reach_dock_capsule_pointer_capture_active;
        value.control_at_point = reach_dock_capsule_control_at_point;
        return value;
    }();
    return &ops;
}

int32_t reach_dock_retain_context_feedback(reach_dock *dock)
{
    if (dock == nullptr)
    {
        return 0;
    }
    reach_pressable_feedback_style feedback = reach_dock_pressable_feedback(dock);
    return reach_pressable_latch_feedback(&dock->state.pressable, &feedback);
}

int32_t reach_dock_clear_context_feedback(reach_dock *dock)
{
    if (dock == nullptr)
    {
        return 0;
    }
    reach_pressable_feedback_style feedback = reach_dock_pressable_feedback(dock);
    return reach_pressable_clear_latched_feedback(&dock->state.pressable, &feedback);
}

static reach_rect_f32 reach_dock_protected_band(reach_bar_edge edge, reach_rect_f32 shown_bounds,
                                                reach_rect_f32 monitor_bounds,
                                                float protected_clearance)
{
    reach_rect_f32 band =
        reach_bar_protected_band(edge, shown_bounds, monitor_bounds, protected_clearance);
    if (reach_bar_edge_is_vertical(edge))
    {
        band.y = shown_bounds.y;
        band.height = shown_bounds.height;
    }
    else
    {
        band.x = shown_bounds.x;
        band.width = shown_bounds.width;
    }
    return band;
}

static int32_t reach_dock_query_trespass(void *context, reach_rect_f32 shown_bounds,
                                         reach_rect_f32 monitor_bounds, float protected_clearance,
                                         uintptr_t excluded_window)
{
    const reach_dock *dock = static_cast<const reach_dock *>(context);
    reach_rect_f32 protected_band =
        reach_dock_protected_band(reach_dock_bar_edge(dock->metrics.position), shown_bounds,
                                  monitor_bounds, protected_clearance);
    return reach_window_tracking_any_trespassing(dock->windows, monitor_bounds, protected_band,
                                                 excluded_window);
}

static reach_bar_visibility_result
reach_dock_bar_update_visibility(void *capsule, const reach_bar_visibility_request *request)
{
    reach_dock *animations = static_cast<reach_dock *>(capsule);
    if (animations == nullptr || request == nullptr)
    {
        return reach_bar_visibility_result{};
    }

    reach_bar_visibility_request bar_request = *request;
    const reach_bar_edge edge = reach_dock_bar_edge(animations->metrics.position);
    const int32_t vertical = reach_bar_edge_is_vertical(edge);
    bar_request.edge = edge;
    bar_request.pointer_sequence_active =
        animations->resize_active || reach_pressable_tracking(&animations->state.pressable);
    bar_request.can_hide = request->auto_hide_active &&
                           reach_bar_trespass_cache_query(
                               &animations->trespass, request->shown_bounds,
                               request->monitor_bounds, request->protected_clearance,
                               request->excluded_window, reach_dock_query_trespass, animations);

    reach_bar_visibility_result result = reach_bar_update_visibility(
        &animations->state.visibility, &animations->y_motion, &bar_request);
    animations->reveal_shown_y = vertical ? request->shown_bounds.x : request->shown_bounds.y;
    const float hidden_pos = reach_bar_hidden_position(
        edge, request->shown_bounds, request->monitor_bounds, request->hidden_clearance);
    animations->reveal_travel = hidden_pos - animations->reveal_shown_y;
    if (edge == REACH_BAR_EDGE_LEFT || edge == REACH_BAR_EDGE_RIGHT)
    {
        const float env_x = animations->envelope_bounds.width > 0.0f ? animations->envelope_bounds.x
                                                                     : request->shown_bounds.x;
        animations->max_reveal_travel = edge == REACH_BAR_EDGE_LEFT
                                            ? (env_x > hidden_pos ? env_x - hidden_pos : 0.0f)
                                            : (hidden_pos > env_x ? hidden_pos - env_x : 0.0f);
    }
    else
    {
        const float env_y = animations->envelope_bounds.height > 0.0f
                                ? animations->envelope_bounds.y
                                : request->shown_bounds.y;
        animations->max_reveal_travel = hidden_pos > env_y ? hidden_pos - env_y : 0.0f;
    }
    reach_dock_sync_presentation_y(animations, reach_motion_now_seconds());
    if (!result.visible && reach_dock_clear_context_feedback(animations))
    {
        result.redraw = 1;
    }
    return result;
}

static reach_bar_reveal_animation reach_dock_bar_animation(const void *capsule)
{
    const reach_dock *dock = static_cast<const reach_dock *>(capsule);
    reach_bar_reveal_animation animation = {};
    if (dock == nullptr)
    {
        return animation;
    }

    animation.position_animating = reach_motion_active_at(&dock->y_motion, dock->sampled_seconds);
    const float value = reach_motion_value_at(&dock->y_motion, dock->sampled_seconds);
    const reach_bar_edge edge = reach_dock_bar_edge(dock->metrics.position);
    animation.edge = edge;
    if (reach_bar_edge_is_vertical(edge))
    {
        animation.animated_x = value;
        animation.animated_y = dock->pointer_layout.bounds.y;
    }
    else
    {
        animation.animated_x = dock->pointer_layout.bounds.x;
        animation.animated_y = value;
    }
    animation.content_animating =
        dock->gpu.mode == REACH_DOCK_GPU_CPU_FALLBACK &&
        (reach_dock_slots_animating(dock) || reach_dock_size_animating(dock));
    return animation;
}

static void reach_dock_invalidate_bar_coverage(void *capsule)
{
    reach_dock *dock = static_cast<reach_dock *>(capsule);
    if (dock != nullptr)
    {
        reach_bar_trespass_cache_reset(&dock->trespass);
    }
}

const reach_bar_reveal_ops *reach_dock_reveal_ops(void)
{
    static const reach_bar_reveal_ops ops = []
    {
        reach_bar_reveal_ops value = {};
        value.begin_session = reach_dock_bar_begin_session;
        value.update_visibility = reach_dock_bar_update_visibility;
        value.animation = reach_dock_bar_animation;
        value.invalidate_coverage = reach_dock_invalidate_bar_coverage;
        return value;
    }();
    return &ops;
}

static int reach_dock_pin_rank(const reach_pinned_app_model &pin,
                               const reach_window_snapshot &window)
{
    const auto &id = pin.application.identity;
    if (id.app_user_model_id[0] && window.identity.app_user_model_id[0])
        return reach_application_identity_matches(&id, &window.identity) ? 4 : 1;
    return !id.app_user_model_id[0] && !window.identity.app_user_model_id[0] ? 3 : 2;
}

size_t reach_dock_find_pinned_for_window(const reach_pinned_app_model *pinned_apps,
                                         size_t pinned_app_count,
                                         const reach_window_snapshot *window,
                                         reach_dock_window_matches_pinned_fn window_matches_pinned,
                                         void *match_user)
{
    if (pinned_apps == nullptr || window == nullptr || window_matches_pinned == nullptr)
    {
        return SIZE_MAX;
    }

    size_t best = SIZE_MAX;
    int rank = 0;
    for (size_t index = 0; index < pinned_app_count; ++index)
    {
        if (!window_matches_pinned(match_user, &pinned_apps[index], window))
            continue;
        int quality = reach_dock_pin_rank(pinned_apps[index], *window);
        if (quality > rank)
        {
            best = index;
            rank = quality;
        }
        else if (quality == rank)
            best = SIZE_MAX;
    }
    return best;
}

static void reach_dock_item_set_application(reach_dock_item_model *item,
                                            const reach_application *application)
{
    item->application = *application;
    if (item->application.icon_ref[0] == 0)
    {
        const uint16_t *runtime_path =
            reach_application_identity_primary_runtime_path(&item->application.identity);
        reach_copy_utf16(item->application.icon_ref, REACH_DOCK_TEXT_CAPACITY,
                         runtime_path != nullptr ? runtime_path : item->application.launch.path);
    }
}

static void reach_dock_item_add_instance(reach_dock_item_model *item, uintptr_t window)
{
    if (window == 0)
    {
        return;
    }
    for (size_t index = 0; index < item->instance_count; ++index)
    {
        if (item->instances[index] == window)
        {
            return;
        }
    }
    item->instances[item->instance_count++] = window;
}

struct reach_dock_candidate
{
    uint32_t group_id;
    size_t first_window;
    size_t window_count;
    const reach_application_identity *identity;
    size_t position;
    uint32_t key;
    int32_t pinned;
    uint32_t pin_id;
    size_t pin;
    int rank;
};

static int reach_dock_representative_rank(const reach_window_snapshot &window)
{
    int rank = window.owner_window || window.dialog ? 0 : 4;
    if (window.identity.app_user_model_id[0])
        rank += 2;
    if (window.relaunch.kind != REACH_APPLICATION_LAUNCH_NONE)
        ++rank;
    return rank;
}

static size_t reach_dock_group_windows(reach_dock_candidate *groups, uintptr_t *membership,
                                       const reach_pinned_app_model *pinned_apps, size_t pins,
                                       const reach_window_snapshot *open_windows,
                                       const uint32_t *window_group_ids, size_t open_window_count,
                                       reach_dock_window_matches_pinned_fn window_matches_pinned,
                                       void *match_user)
{
    size_t count = pins;
    for (size_t i = 0; i < open_window_count; ++i)
    {
        uint32_t id = window_group_ids ? window_group_ids[i] : 0;
        size_t g = pins;
        while (g < count && (!id || groups[g].group_id != id))
            ++g;
        auto &group = groups[g];
        if (g == count)
        {
            ++count;
            group.group_id = id;
            group.first_window = i;
            group.pin = SIZE_MAX;
            group.position = SIZE_MAX;
        }
        membership[i] = g;
        ++group.window_count;
        const auto &window = open_windows[i];
        if (reach_dock_representative_rank(window) >
            reach_dock_representative_rank(open_windows[group.first_window]))
            group.first_window = i;
        size_t pin = reach_dock_find_pinned_for_window(pinned_apps, pins, &window,
                                                       window_matches_pinned, match_user);
        if (pin == SIZE_MAX)
            continue;
        int rank = reach_dock_pin_rank(pinned_apps[pin], window);
        if (rank > group.rank)
        {
            group.rank = rank;
            group.pin = pin;
        }
        else if (rank == group.rank && pin != group.pin)
            group.pin = SIZE_MAX;
    }
    for (size_t p = 0; p < pins; ++p)
    {
        size_t best = SIZE_MAX;
        int rank = 0;
        for (size_t g = pins; g < count; ++g)
        {
            if (groups[g].pin != p)
                continue;
            if (groups[g].rank > rank)
            {
                rank = groups[g].rank;
                best = g;
            }
            else if (groups[g].rank == rank)
                best = SIZE_MAX;
        }
        if (best != SIZE_MAX)
        {
            groups[p] = groups[best];
            groups[best].position = p;
        }
    }
    size_t next = pins;
    for (size_t g = pins; g < count; ++g)
        if (groups[g].position == SIZE_MAX)
            groups[g].position = next++;
    for (size_t i = 0; i < open_window_count; ++i)
        membership[i] = groups[membership[i]].position;
    for (size_t g = pins; g < count; ++g)
        if (groups[g].position >= pins)
            groups[groups[g].position] = groups[g];
    return next;
}

static void reach_dock_feature_model_build_candidates(
    reach_dock_item_model *items, size_t count, const reach_dock_candidate *groups,
    const reach_pinned_app_model *pinned_apps, size_t pins,
    const reach_window_snapshot *open_windows, size_t open_window_count,
    const uintptr_t *membership, uintptr_t *instances)
{
    size_t offset = 0;
    for (size_t index = 0; index < count; ++index)
    {
        reach_dock_item_model *item = &items[groups[index].position];
        *item = {};
        item->key = groups[index].key;
        item->group_id = groups[index].group_id;
        if (groups[index].window_count)
        {
            const auto &window = open_windows[groups[index].first_window];
            reach_copy_utf16(item->window_icon_ref, 80, window.window_icon_ref);
            const auto *source =
                index < pins ? pinned_apps[index].application.icon_ref : window.icon_ref;
            item->prefer_window_icon =
                !source[0] ||
                reach_path_equals(
                    source, reach_application_identity_primary_runtime_path(&window.identity));
        }
        item->pinned = groups[index].pinned;
        if (groups[index].window_count != 0)
        {
            item->instances = instances + offset;
            item->window = open_windows[groups[index].first_window].id;
        }
        offset += groups[index].window_count;
        if (index < pins)
        {
            item->pin_id = pinned_apps[index].id;
            reach_dock_item_set_application(item, &pinned_apps[index].application);
            continue;
        }
        const reach_window_snapshot *window = &open_windows[groups[index].first_window];
        reach_application application = {};
        application.identity = window->identity;
        const uint16_t *runtime_path =
            reach_application_identity_primary_runtime_path(&application.identity);
        if (window->relaunch.kind != REACH_APPLICATION_LAUNCH_NONE && !window->system_prompt)
        {
            application.launch = window->relaunch;
            if (application.launch.kind == REACH_APPLICATION_LAUNCH_PACKAGED)
                reach_copy_utf16(application.display_name, 260, window->title);
        }
        else if (runtime_path != nullptr && !window->system_prompt)
        {
            application.launch.kind = REACH_APPLICATION_LAUNCH_EXECUTABLE;
            reach_copy_utf16(application.launch.path, REACH_DOCK_TEXT_CAPACITY, runtime_path);
        }
        else if (application.identity.app_user_model_id[0] != 0 && !window->system_prompt)
        {
            application.launch.kind = REACH_APPLICATION_LAUNCH_PACKAGED;
            reach_copy_utf16(application.launch.path, REACH_DOCK_TEXT_CAPACITY,
                             window->icon_ref[0] != 0 ? window->icon_ref
                                                      : application.identity.app_user_model_id);
            reach_copy_utf16(application.display_name, REACH_DOCK_TEXT_CAPACITY, window->title);
        }
        reach_copy_utf16(application.icon_ref, REACH_DOCK_TEXT_CAPACITY, window->icon_ref);
        reach_dock_item_set_application(item, &application);
    }
    for (size_t index = 0; index < open_window_count; ++index)
    {
        if (membership[index] < count)
            reach_dock_item_add_instance(&items[groups[membership[index]].position],
                                         open_windows[index].id);
    }
}

static size_t reach_dock_slot_find(const reach_dock *dock, int32_t kind, uint32_t key);

static void reach_dock_dying_identity_remove(reach_dock *dock, uint32_t key)
{
    if (dock == nullptr || key == 0)
    {
        return;
    }
    for (size_t index = 0; index < dock->dying_identity_count; ++index)
    {
        if (dock->dying_identities[index].key == key)
        {
            for (size_t rest = index + 1; rest < dock->dying_identity_count; ++rest)
            {
                dock->dying_identities[rest - 1] = dock->dying_identities[rest];
            }
            --dock->dying_identity_count;
            return;
        }
    }
}

static void reach_dock_dying_identity_record(reach_dock *dock, uint32_t key,
                                             const reach_application_identity *identity)
{
    if (dock == nullptr || key == 0 || identity == nullptr)
    {
        return;
    }
    for (size_t index = 0; index < dock->dying_identity_count; ++index)
    {
        if (dock->dying_identities[index].key == key)
        {
            dock->dying_identities[index].identity = *identity;
            return;
        }
    }
    if (dock->dying_identity_count >= REACH_DOCK_DYING_IDENTITY_CAPACITY)
    {
        for (size_t rest = 1; rest < REACH_DOCK_DYING_IDENTITY_CAPACITY; ++rest)
        {
            dock->dying_identities[rest - 1] = dock->dying_identities[rest];
        }
        dock->dying_identity_count = REACH_DOCK_DYING_IDENTITY_CAPACITY - 1;
    }
    dock->dying_identities[dock->dying_identity_count].key = key;
    dock->dying_identities[dock->dying_identity_count].identity = *identity;
    ++dock->dying_identity_count;
}

static void reach_dock_assign_keys(reach_dock *dock, reach_dock_feature_model *model,
                                   reach_dock_candidate *candidates, size_t candidate_count,
                                   uint32_t *next_key)
{
    std::vector<bool> claimed(model->item_count);
    for (int pass = 0; pass < 3; ++pass)
    {
        for (size_t i = 0; i < candidate_count; ++i)
        {
            auto &candidate = candidates[i];
            if (candidate.key)
                continue;
            for (size_t at = 0; at < model->item_count; ++at)
            {
                const auto &old = model->items[at];
                if (claimed[at])
                    continue;
                bool matches = pass == 0 ? candidate.pin_id && candidate.pin_id == old.pin_id
                               : pass == 1
                                   ? candidate.group_id && candidate.group_id == old.group_id
                                   : reach_dock_item_identity_matches(&old, candidate.identity);
                if (matches)
                {
                    candidate.key = old.key;
                    claimed[at] = true;
                    break;
                }
            }
        }
    }
    for (size_t index = 0; index < candidate_count; ++index)
    {
        auto *candidate = &candidates[index];
        if (candidate->key == 0 && dock != nullptr)
        {
            for (size_t at = 0; at < dock->dying_identity_count; ++at)
            {
                uint32_t dying_key = dock->dying_identities[at].key;
                size_t pool = reach_dock_slot_find(dock, REACH_DOCK_SLOT_KIND_APP, dying_key);
                if (pool >= dock->slots.size() ||
                    dock->slots[pool].lifecycle != REACH_DOCK_SLOT_DYING ||
                    !reach_application_identity_matches(&dock->dying_identities[at].identity,
                                                        candidate->identity))
                {
                    continue;
                }
                int32_t already_taken = 0;
                for (size_t prev = 0; prev < index; ++prev)
                {
                    if (candidates[prev].key == dying_key)
                    {
                        already_taken = 1;
                        break;
                    }
                }
                if (!already_taken)
                {
                    candidate->key = dying_key;
                    reach_dock_dying_identity_remove(dock, dying_key);
                    break;
                }
            }
        }
        if (candidate->key == 0)
        {
            candidate->key = (*next_key)++;
        }
    }
    if (dock != nullptr)
    {
        for (size_t at = 0; at < model->item_count; ++at)
        {
            uint32_t old_key = model->items[at].key;
            int32_t survived = 0;
            for (size_t index = 0; index < candidate_count; ++index)
            {
                if (candidates[index].key == old_key)
                {
                    survived = 1;
                    break;
                }
            }
            if (!survived && old_key != 0)
            {
                reach_dock_dying_identity_record(dock, old_key,
                                                 &model->items[at].application.identity);
            }
        }
    }
}

static void reach_dock_order_candidates(reach_dock_feature_model *model,
                                        reach_dock_candidate *candidates, size_t count)
{
    size_t position = 0;
    for (int pinned : {1, 0})
    {
        for (size_t at = 0; at < model->order_count; ++at)
        {
            for (size_t index = 0; index < count; ++index)
            {
                auto &item = candidates[index];
                if (item.position == SIZE_MAX && item.pinned == pinned &&
                    item.key == model->order[at])
                {
                    item.position = position++;
                    break;
                }
            }
        }
        for (size_t index = 0; index < count; ++index)
        {
            auto &item = candidates[index];
            if (item.position == SIZE_MAX && item.pinned == pinned)
                item.position = position++;
        }
    }
    model->order.resize(count);
    model->item_count = model->order_count = count;
    for (size_t index = 0; index < count; ++index)
        model->order[candidates[index].position] = candidates[index].key;
}

static void reach_dock_feature_model_build_items_override(
    reach_dock *dock, reach_dock_feature_model *model, uint32_t *next_key,
    const reach_pinned_app_model *pinned_apps, size_t pinned_app_count,
    const reach_window_snapshot *open_windows, const uint32_t *window_group_ids,
    size_t open_window_count, reach_dock_window_matches_pinned_fn window_matches_pinned,
    void *match_user, uint32_t override_key, int32_t override_pinned)
{
    if (model == nullptr || next_key == nullptr)
    {
        return;
    }
    if (*next_key == 0)
    {
        *next_key = 1;
    }

    const size_t pins = pinned_apps ? std::min<size_t>(pinned_app_count, REACH_MAX_PINNED_APPS) : 0;
    if (open_windows == nullptr)
        open_window_count = 0;
    if (open_window_count > SIZE_MAX / (2 * sizeof(uintptr_t)))
        return;
    size_t window_capacity = reach_buffer_capacity(model->window_capacity, open_window_count,
                                                   SIZE_MAX / (2 * sizeof(uintptr_t)));
    std::unique_ptr<uintptr_t[]> replacement_storage;
    if (window_capacity != model->window_capacity && window_capacity != 0)
    {
        replacement_storage.reset(new (std::nothrow) uintptr_t[window_capacity * 2]);
        if (!replacement_storage)
        {
            if (open_window_count > model->window_capacity)
                return;
            window_capacity = model->window_capacity;
        }
    }
    uintptr_t *storage = replacement_storage ? replacement_storage.get() : model->window_storage;
    uintptr_t *membership = window_capacity != 0 ? storage + window_capacity : nullptr;
    std::vector<reach_dock_candidate> groups(pins + open_window_count);
    const size_t required = reach_dock_group_windows(
        groups.data(), membership, pinned_apps, pins, open_windows, window_group_ids,
        open_window_count, window_matches_pinned, match_user);
    size_t capacity = model->item_capacity;
    reach_dock_item_model *items = model->items;
    const size_t target =
        reach_buffer_capacity(capacity, required, SIZE_MAX / sizeof(reach_dock_item_model));
    if (required == 0)
    {
        capacity = 0;
        items = nullptr;
    }
    else if (target != capacity)
    {
        auto *replacement = new (std::nothrow) reach_dock_item_model[target];
        if (replacement != nullptr)
        {
            items = replacement;
            capacity = target;
        }
        else if (required > capacity)
        {
            return;
        }
    }
    auto *candidates = groups.data();
    for (size_t index = 0; index < required; ++index)
    {
        auto &candidate = candidates[index];
        candidate.pinned = index < pins;
        candidate.pin_id = index < pins ? pinned_apps[index].id : 0;
        candidate.identity = index < pins ? &pinned_apps[index].application.identity
                                          : &open_windows[candidate.first_window].identity;
        candidate.position = SIZE_MAX;
    }
    reach_dock_assign_keys(dock, model, candidates, required, next_key);
    if (override_key != 0)
    {
        for (size_t index = 0; index < required; ++index)
        {
            if (candidates[index].key == override_key)
            {
                candidates[index].pinned = override_pinned ? 1 : 0;
                break;
            }
        }
    }
    if (items != model->items)
    {
        delete[] model->items;
        model->items = items;
        model->item_capacity = capacity;
    }
    if (window_capacity != model->window_capacity)
    {
        delete[] model->window_storage;
        model->window_storage = replacement_storage.release();
        model->window_capacity = window_capacity;
    }
    reach_dock_order_candidates(model, candidates, required);
    reach_dock_feature_model_build_candidates(model->items, required, candidates, pinned_apps, pins,
                                              open_windows, open_window_count, membership,
                                              model->window_storage);
}

void reach_dock_feature_model_build_items(
    reach_dock_feature_model *model, uint32_t *next_key, const reach_pinned_app_model *pinned_apps,
    size_t pinned_app_count, const reach_window_snapshot *open_windows,
    const uint32_t *window_group_ids, size_t open_window_count,
    reach_dock_window_matches_pinned_fn window_matches_pinned, void *match_user)
{
    reach_dock_feature_model_build_items_override(
        nullptr, model, next_key, pinned_apps, pinned_app_count, open_windows, window_group_ids,
        open_window_count, window_matches_pinned, match_user, 0, 0);
}

size_t reach_dock_item_count(reach_dock *dock)
{
    return dock != nullptr ? reach_dock_state_mut(dock)->model.item_count : 0;
}

const reach_dock_item_model *reach_dock_item_at(reach_dock *dock, size_t index)
{
    if (dock == nullptr || index >= reach_dock_state_mut(dock)->model.item_count)
    {
        return nullptr;
    }
    return &reach_dock_state_mut(dock)->model.items[index];
}

size_t reach_dock_build_item_context_commands(reach_dock *dock, size_t item_index,
                                              uint32_t *out_commands, size_t cap)
{
    if (dock == nullptr || out_commands == nullptr || item_index >= dock->state.model.item_count)
    {
        return 0;
    }
    const reach_dock_item_model *item = &dock->state.model.items[item_index];

    const int32_t has_path = item->application.launch.path[0] != 0;
    const int32_t has_window = item->window != 0;

    size_t count = 0;
    if (has_path && count < cap)
    {
        out_commands[count++] = REACH_CONTEXT_MENU_COMMAND_OPEN_NEW;
    }
    if (has_path && count < cap)
    {
        out_commands[count++] = REACH_CONTEXT_MENU_COMMAND_OPEN_AS_ADMIN;
    }
    if (item->pinned && count < cap)
    {
        out_commands[count++] = REACH_CONTEXT_MENU_COMMAND_UNPIN;
    }
    if (!item->pinned && has_path && count < cap)
    {
        out_commands[count++] = REACH_CONTEXT_MENU_COMMAND_PIN;
    }
    if (has_window && count < cap)
    {
        size_t item_window_count = dock->state.model.items[item_index].instance_count;
        out_commands[count++] = item_window_count > 1 ? REACH_CONTEXT_MENU_COMMAND_CLOSE_ALL
                                                      : REACH_CONTEXT_MENU_COMMAND_CLOSE;
    }
    return count;
}

void reach_dock_apply_pinned_apps(reach_dock *dock, const reach_pinned_app_model *apps,
                                  size_t count)
{
    if (dock == nullptr)
    {
        return;
    }
    if (apps == nullptr)
    {
        count = 0;
    }
    if (count > REACH_MAX_PINNED_APPS)
    {
        count = REACH_MAX_PINNED_APPS;
    }

    try
    {
        dock->pinned_apps.assign(apps, apps + count);
        if (count <= dock->pinned_apps.capacity() / 4)
        {
            dock->pinned_apps.shrink_to_fit();
        }
    }
    catch (...)
    {
        return;
    }
    reach_dock_mark_icons_dirty(dock);
    dock->pinned_app_count = count;
    dock->last_build_pinned_apps = nullptr;
    dock->state.drag.pending_active = 0;
    dock->state.drag.pending_key = 0;
    dock->state.drag.pending_pinned = 0;
    dock->state.drag.pending_deadline = 0.0;
    reach_dock_mark_items_changed(dock);
}

static int32_t reach_dock_build_recycle_bin_request(reach_dock *dock, float pointer_x,
                                                    float pointer_y,
                                                    reach_menu_request *out_request)
{
    reach_rect_f32 anchor = {};
    float bar_edge_x = 0.0f;
    float bar_edge_y = 0.0f;
    if (!reach_dock_item_anchor(dock, REACH_DOCK_RECYCLE_BIN_INDEX, &anchor, &bar_edge_x,
                                &bar_edge_y))
    {
        return 0;
    }
    *out_request = {};
    out_request->target_index = REACH_DOCK_RECYCLE_BIN_INDEX;
    out_request->owner_identity = REACH_DOCK_RECYCLE_BIN_KEY;
    out_request->pointer_x = pointer_x;
    out_request->pointer_y = pointer_y;
    out_request->drop_direction = reach_dock_popup_direction(dock->metrics.position);
    out_request->commands[0] = REACH_CONTEXT_MENU_COMMAND_EMPTY_RECYCLE_BIN;
    out_request->command_count = 1;
    reach_copy_utf16(out_request->label, REACH_MENU_TEXT_CAPACITY,
                     (const uint16_t *)u"Recycle Bin");
    out_request->anchored = 1;
    out_request->anchor_button = anchor;
    out_request->bar_edge_x = bar_edge_x;
    out_request->bar_edge_y = bar_edge_y;
    return 1;
}

int32_t reach_dock_build_menu_request(reach_dock *dock, size_t item_index, float pointer_x,
                                      float pointer_y, reach_menu_request *out_request)
{
    if (dock == nullptr || out_request == nullptr)
    {
        return 0;
    }
    if (item_index == REACH_DOCK_RECYCLE_BIN_INDEX)
    {
        return reach_dock_build_recycle_bin_request(dock, pointer_x, pointer_y, out_request);
    }
    if (item_index >= reach_dock_item_count(dock))
    {
        return 0;
    }

    *out_request = {};
    out_request->target_index = item_index;
    out_request->pointer_x = pointer_x;
    out_request->pointer_y = pointer_y;
    out_request->drop_direction = reach_dock_popup_direction(dock->metrics.position);

    const reach_dock_item_model *item = reach_dock_item_at(dock, item_index);
    out_request->owner_identity = item->key;
    out_request->window = item->window;
    out_request->pin_id = item->pin_id;
    reach_copy_utf16(out_request->path, REACH_MENU_TEXT_CAPACITY, item->application.launch.path);
    reach_copy_utf16(out_request->app_user_model_id, REACH_MENU_TEXT_CAPACITY,
                     item->application.identity.app_user_model_id);
    reach_copy_utf16(out_request->icon_ref, REACH_MENU_TEXT_CAPACITY, item->application.icon_ref);
    out_request->launch_kind = item->application.launch.kind;
    if (item->pinned)
    {
        for (size_t index = 0; index < dock->pinned_app_count; ++index)
        {
            if (dock->pinned_apps[index].id == item->pin_id)
            {
                const reach_application_launch_target *launch =
                    &dock->pinned_apps[index].application.launch;
                reach_copy_utf16(out_request->path, REACH_MENU_TEXT_CAPACITY, launch->path);
                reach_copy_utf16(out_request->arguments, REACH_MENU_TEXT_CAPACITY,
                                 launch->arguments);
                break;
            }
        }
    }

    out_request->command_count = reach_dock_build_item_context_commands(
        dock, item_index, out_request->commands, REACH_CONTEXT_MENU_MAX_ITEMS);

    if (item->instance_count <= dock->menu_windows.capacity() / 4)
        std::vector<reach_menu_window>().swap(dock->menu_windows);
    dock->menu_windows.resize(item->instance_count);
    out_request->windows = dock->menu_windows.data();
    out_request->window_count = reach_dock_collect_item_windows(
        dock, item_index, out_request->windows, item->instance_count);
    if (item->pinned && out_request->launch_kind == REACH_APPLICATION_LAUNCH_SHORTCUT &&
        out_request->path[0] != 0)
    {
        reach_copy_path_stem_utf16(out_request->label, REACH_MENU_TEXT_CAPACITY, out_request->path);
    }
    else if (item->application.display_name[0] != 0)
    {
        reach_copy_utf16(out_request->label, REACH_MENU_TEXT_CAPACITY,
                         item->application.display_name);
    }
    else
    {
        const uint16_t *fallback =
            out_request->path[0] != 0
                ? out_request->path
                : reach_application_identity_primary_runtime_path(&item->application.identity);
        reach_copy_path_stem_utf16(out_request->label, REACH_MENU_TEXT_CAPACITY,
                                   fallback != nullptr ? fallback : (const uint16_t *)u"");
    }

    reach_rect_f32 anchor = {};
    float bar_edge_x = 0.0f;
    float bar_edge_y = 0.0f;
    if (reach_dock_item_anchor(dock, item_index, &anchor, &bar_edge_x, &bar_edge_y))
    {
        out_request->anchored = 1;
        out_request->anchor_button = anchor;
        out_request->bar_edge_x = bar_edge_x;
        out_request->bar_edge_y = bar_edge_y;
    }
    return 1;
}

uint32_t reach_dock_order_key_at(reach_dock *dock, size_t index)
{
    if (dock == nullptr || index >= reach_dock_state_mut(dock)->model.order_count)
    {
        return 0;
    }
    return reach_dock_state_mut(dock)->model.order[index];
}

void reach_dock_restore_order(reach_dock *dock, const uint32_t *keys, size_t count)
{
    if (dock == nullptr || keys == nullptr || count > dock->state.model.order.max_size())
    {
        return;
    }
    reach_dock_state *state = reach_dock_state_mut(dock);
    state->model.order.resize(count);
    state->model.order_count = count;
    for (size_t index = 0; index < count; ++index)
    {
        state->model.order[index] = keys[index];
    }
}

static void reach_dock_slot_animate_at(reach_dock *dock, size_t pool, float target,
                                       double now_seconds)
{
    reach_motion_animate_spec_to_at(&dock->slot_motions[pool], target,
                                    reach_motion_preset_spec(REACH_MOTION_PRESET_SMOOTH),
                                    now_seconds);
}

static float reach_dock_slot_reveal(const reach_dock *dock, size_t pool_index)
{
    float reveal = reach_motion_value_at(&dock->slot_motions[pool_index], dock->sampled_seconds);
    if (reveal < 0.0f)
    {
        return 0.0f;
    }
    return reveal > 1.0f ? 1.0f : reveal;
}

static void reach_dock_gate_animating_hit(const reach_dock *dock, reach_dock_hit_result *hit)
{
    if (dock == nullptr || hit == nullptr || hit->type == REACH_DOCK_HIT_NONE)
    {
        return;
    }
    const int32_t pointer_active = dock->resize_active ||
                                   reach_pressable_tracking(&dock->state.pressable) ||
                                   reach_draggable_tracking(&dock->state.drag.item.gesture);
    if (!pointer_active && (reach_dock_slots_animating(dock) || reach_dock_size_animating(dock)))
    {
        hit->type = REACH_DOCK_HIT_NONE;
        hit->index = SIZE_MAX;
    }
}

int32_t reach_dock_slots_animating(const reach_dock *dock)
{
    if (dock == nullptr)
    {
        return 0;
    }
    for (size_t pool = 0; pool < dock->slots.size(); ++pool)
    {
        if (dock->slots[pool].lifecycle != REACH_DOCK_SLOT_EMPTY &&
            reach_motion_active_at(&dock->slot_motions[pool], dock->sampled_seconds))
        {
            return 1;
        }
    }
    return 0;
}

static void reach_dock_slot_order_remove(reach_dock *dock, size_t pool_index)
{
    for (size_t at = 0; at < dock->slot_order_count; ++at)
    {
        if (dock->slot_order[at] == pool_index)
        {
            for (size_t rest = at + 1; rest < dock->slot_order_count; ++rest)
            {
                dock->slot_order[rest - 1] = dock->slot_order[rest];
            }
            --dock->slot_order_count;
            return;
        }
    }
}

static void reach_dock_slot_free(reach_dock *dock, size_t pool_index)
{
    if (dock->slots[pool_index].kind == REACH_DOCK_SLOT_KIND_APP &&
        dock->slots[pool_index].key != 0)
    {
        reach_dock_dying_identity_remove(dock, dock->slots[pool_index].key);
    }
    dock->slots[pool_index] = {};
    reach_motion_set(&dock->slot_motions[pool_index], 0.0f);
    reach_dock_slot_order_remove(dock, pool_index);
}

static size_t reach_dock_slot_alloc(reach_dock *dock)
{
    for (size_t pool = 0; pool < dock->slots.size(); ++pool)
    {
        if (dock->slots[pool].lifecycle == REACH_DOCK_SLOT_EMPTY)
        {
            return pool;
        }
    }
    for (size_t at = 0; at < dock->slot_order_count; ++at)
    {
        size_t pool = dock->slot_order[at];
        if (dock->slots[pool].lifecycle == REACH_DOCK_SLOT_DYING)
        {
            reach_dock_slot_free(dock, pool);
            return pool;
        }
    }
    REACH_ASSERT(0 && "dock slot pool exhausted");
    return dock->slots.size();
}

static size_t reach_dock_slot_find(const reach_dock *dock, int32_t kind, uint32_t key)
{
    for (size_t pool = 0; pool < dock->slots.size(); ++pool)
    {
        if (dock->slots[pool].lifecycle != REACH_DOCK_SLOT_EMPTY &&
            dock->slots[pool].kind == kind && key != 0 && dock->slots[pool].key == key)
        {
            return pool;
        }
    }
    return dock->slots.size();
}

static void reach_dock_settle_slots(reach_dock *dock)
{
    for (size_t pool = 0; pool < dock->slots.size(); ++pool)
    {
        reach_dock_slot *slot = &dock->slots[pool];
        if (slot->lifecycle == REACH_DOCK_SLOT_EMPTY ||
            reach_motion_active_at(&dock->slot_motions[pool], dock->sampled_seconds))
        {
            continue;
        }
        if (slot->lifecycle == REACH_DOCK_SLOT_APPEARING)
        {
            slot->lifecycle = REACH_DOCK_SLOT_STEADY;
        }
        else if (slot->lifecycle == REACH_DOCK_SLOT_DYING)
        {
            reach_dock_slot_free(dock, pool);
        }
    }
}

static void reach_dock_append_dying_for_anchor(const reach_dock *dock, const size_t *dying_anchor,
                                               size_t anchor, size_t *new_order, size_t *new_count)
{
    for (size_t at = 0; at < dock->slot_order_count; ++at)
    {
        size_t pool = dock->slot_order[at];
        if (dock->slots[pool].lifecycle == REACH_DOCK_SLOT_DYING && dying_anchor[pool] == anchor &&
            pool != anchor && *new_count < dock->slots.size())
        {
            new_order[(*new_count)++] = pool;
        }
    }
}

static void reach_dock_sync_slots(reach_dock *dock, size_t pinned_count, size_t running_count)
{
    reach_dock_state *state = &dock->state;
    size_t item_count = state->model.item_count;

    struct desired_slot
    {
        int32_t kind;
        uint32_t key;
    };
    std::vector<desired_slot> desired(item_count + 1);
    size_t desired_count = 0;
    const int32_t has_running_separator = pinned_count > 0 && running_count > 0;
    for (size_t index = 0; index < item_count; ++index)
    {
        if (has_running_separator && index == pinned_count)
        {
            desired[desired_count++] = {REACH_DOCK_SLOT_KIND_RUNNING_SEPARATOR,
                                        REACH_DOCK_RUNNING_SEPARATOR_KEY};
        }
        desired[desired_count++] = {REACH_DOCK_SLOT_KIND_APP,
                                    reach_dock_item_key_at(&state->model, index)};
    }

    const size_t previous = dock->slots.size();
    size_t required = desired_count + (dock->slots_synced ? dock->slot_order_count : 0) + 2;
    if (dock->slots_synced)
        for (size_t at = 0; at < dock->slot_order_count; ++at)
            required = std::max(required, dock->slot_order[at] + 1);
    const size_t capacity = reach_buffer_capacity(previous, required, dock->slots.max_size());
    dock->slots.resize(capacity);
    dock->slot_order.resize(capacity);
    dock->slot_motions.resize(capacity);
    for (size_t i = previous; i < capacity; ++i)
        reach_motion_set(&dock->slot_motions[i], 0.0f);
    if (!dock->slots_synced)
    {
        for (size_t pool = 0; pool < dock->slots.size(); ++pool)
        {
            dock->slots[pool] = {};
            reach_motion_set(&dock->slot_motions[pool], 0.0f);
        }
        dock->slot_order_count = 0;
        for (size_t index = 0; index < desired_count; ++index)
        {
            size_t pool = index;
            dock->slots[pool].lifecycle = REACH_DOCK_SLOT_STEADY;
            dock->slots[pool].kind = desired[index].kind;
            dock->slots[pool].key = desired[index].key;
            reach_motion_set(&dock->slot_motions[pool], 1.0f);
            dock->slot_order[dock->slot_order_count++] = pool;
        }
        dock->slots_synced = 1;
        return;
    }

    const double sync_now = reach_motion_now_seconds();
    const int32_t drag_active = reach_reorder_drag_active(&state->drag.item);
    for (size_t pool = 0; pool < dock->slots.size(); ++pool)
    {
        reach_dock_slot *slot = &dock->slots[pool];
        if (slot->lifecycle != REACH_DOCK_SLOT_APPEARING &&
            slot->lifecycle != REACH_DOCK_SLOT_STEADY)
        {
            continue;
        }
        int32_t found = 0;
        for (size_t index = 0; index < desired_count; ++index)
        {
            if (slot->kind == desired[index].kind && slot->key != 0 &&
                slot->key == desired[index].key)
            {
                found = 1;
                break;
            }
        }
        if (!found)
        {
            if (drag_active && slot->kind == REACH_DOCK_SLOT_KIND_RUNNING_SEPARATOR)
            {
                reach_dock_slot_free(dock, pool);
            }
            else
            {
                slot->lifecycle = REACH_DOCK_SLOT_DYING;
                reach_dock_slot_animate_at(dock, pool, 0.0f, sync_now);
            }
        }
    }

    std::vector<size_t> dying_anchor(dock->slots.size());
    size_t last_live = dock->slots.size();
    for (size_t at = 0; at < dock->slot_order_count; ++at)
    {
        size_t pool = dock->slot_order[at];
        if (dock->slots[pool].lifecycle == REACH_DOCK_SLOT_DYING)
        {
            dying_anchor[pool] = last_live;
        }
        else if (dock->slots[pool].lifecycle != REACH_DOCK_SLOT_EMPTY)
        {
            last_live = pool;
        }
    }

    std::vector<size_t> new_order(dock->slots.size());
    size_t new_count = 0;
    reach_dock_append_dying_for_anchor(dock, dying_anchor.data(), dock->slots.size(),
                                       new_order.data(), &new_count);
    for (size_t index = 0; index < desired_count; ++index)
    {
        const int32_t kind = desired[index].kind;
        const uint32_t key = desired[index].key;
        const int32_t snap_separator =
            drag_active && kind == REACH_DOCK_SLOT_KIND_RUNNING_SEPARATOR;
        size_t pool = reach_dock_slot_find(dock, kind, key);
        if (pool < dock->slots.size())
        {
            reach_dock_slot *slot = &dock->slots[pool];
            slot->kind = kind;
            slot->key = key;
            if (snap_separator)
            {
                slot->lifecycle = REACH_DOCK_SLOT_STEADY;
                reach_motion_set(&dock->slot_motions[pool], 1.0f);
            }
            else
            {
                if (slot->lifecycle == REACH_DOCK_SLOT_DYING)
                {
                    slot->lifecycle = REACH_DOCK_SLOT_APPEARING;
                }
                if (slot->lifecycle != REACH_DOCK_SLOT_STEADY)
                {
                    if (dock->slot_motions[pool].to != 1.0f)
                    {
                        reach_dock_slot_animate_at(dock, pool, 1.0f, sync_now);
                    }
                }
            }
        }
        else
        {
            pool = reach_dock_slot_alloc(dock);
            if (pool >= dock->slots.size())
            {
                continue;
            }
            dock->slots[pool].kind = kind;
            dock->slots[pool].key = key;
            if (snap_separator)
            {
                dock->slots[pool].lifecycle = REACH_DOCK_SLOT_STEADY;
                reach_motion_set(&dock->slot_motions[pool], 1.0f);
            }
            else
            {
                dock->slots[pool].lifecycle = REACH_DOCK_SLOT_APPEARING;
                reach_motion_set(&dock->slot_motions[pool], 0.0f);
                reach_dock_slot_animate_at(dock, pool, 1.0f, sync_now);
            }
        }
        new_order[new_count++] = pool;
        reach_dock_append_dying_for_anchor(dock, dying_anchor.data(), pool, new_order.data(),
                                           &new_count);
    }

    for (size_t at = 0; at < dock->slot_order_count; ++at)
    {
        size_t pool = dock->slot_order[at];
        if (dock->slots[pool].lifecycle != REACH_DOCK_SLOT_DYING)
        {
            continue;
        }
        int32_t present = 0;
        for (size_t seen = 0; seen < new_count; ++seen)
        {
            if (new_order[seen] == pool)
            {
                present = 1;
                break;
            }
        }
        if (!present && new_count < dock->slots.size())
        {
            new_order[new_count++] = pool;
        }
    }
    for (size_t at = 0; at < new_count; ++at)
    {
        dock->slot_order[at] = new_order[at];
    }
    dock->slot_order_count = new_count;
}

static void reach_dock_snap_slots(reach_dock *dock)
{
    for (size_t pool = 0; pool < dock->slots.size(); ++pool)
    {
        reach_dock_slot *slot = &dock->slots[pool];
        if (slot->lifecycle == REACH_DOCK_SLOT_EMPTY)
        {
            continue;
        }
        if (slot->lifecycle == REACH_DOCK_SLOT_DYING)
        {
            reach_dock_slot_free(dock, pool);
            continue;
        }
        slot->lifecycle = REACH_DOCK_SLOT_STEADY;
        reach_motion_set(&dock->slot_motions[pool], 1.0f);
    }
}

static float reach_dock_slot_visual_reveal(const reach_dock *dock, size_t pool)
{
    if (pool >= dock->slots.size())
    {
        return 1.0f;
    }
    if (dock->slots[pool].lifecycle == REACH_DOCK_SLOT_STEADY)
    {
        return 1.0f;
    }
    if (dock->slots[pool].lifecycle == REACH_DOCK_SLOT_DYING)
    {
        return 0.0f;
    }
    reach_motion reveal = reach_reorder_open_reveal(&dock->slot_motions[pool]);
    return reach_motion_value_at(&reveal, dock->sampled_seconds);
}

float reach_dock_item_reveal(reach_dock *dock, size_t item_index)
{
    if (dock == nullptr || item_index >= dock->state.model.item_count)
    {
        return 0.0f;
    }
    uint32_t key = reach_dock_item_key_at(&dock->state.model, item_index);
    size_t pool = reach_dock_slot_find(dock, REACH_DOCK_SLOT_KIND_APP, key);
    return reach_dock_slot_visual_reveal(dock, pool);
}

int32_t reach_dock_item_attention(const reach_dock *dock, size_t item_index, reach_motion *out_hop)
{
    if (dock == nullptr || out_hop == nullptr)
    {
        return 0;
    }
    const size_t pool = reach_dock_slot_find(
        dock, REACH_DOCK_SLOT_KIND_APP, reach_dock_item_key_at(&dock->state.model, item_index));
    if (pool >= dock->slots.size())
    {
        return 0;
    }
    const reach_dock_slot *slot = &dock->slots[pool];
    *out_hop = reach_dock_attention_slot_hop(&slot->attention, reach_motion_now_seconds());
    return slot->attention.asking;
}

static void reach_dock_observe_attention(reach_dock *dock)
{
    const double now = reach_motion_now_seconds();
    int32_t asking = 0;
    int32_t started = 0;
    for (size_t index = 0; index < dock->state.model.item_count; ++index)
    {
        const reach_dock_item_model *item = &dock->state.model.items[index];
        const size_t pool = reach_dock_slot_find(dock, REACH_DOCK_SLOT_KIND_APP, item->key);
        if (pool >= dock->slots.size())
        {
            continue;
        }
        reach_dock_attention_slot *slot = &dock->slots[pool].attention;
        const int32_t bar_hidden =
            dock->state.visibility.target_hidden ||
            (!dock->state.visibility.animation_initialized && dock->auto_hide);
        started |= reach_dock_attention_slot_observe(
            slot, reach_dock_attention_newest_request(dock->windows, item), bar_hidden, now);
        asking |= slot->asking;
    }
    reach_dock_attention_update_hold(&dock->attention, asking, started, now);
}

float reach_dock_running_separator_reveal(reach_dock *dock)
{
    if (dock == nullptr)
    {
        return 0.0f;
    }
    size_t pool = reach_dock_slot_find(dock, REACH_DOCK_SLOT_KIND_RUNNING_SEPARATOR,
                                       REACH_DOCK_RUNNING_SEPARATOR_KEY);
    if (pool >= dock->slots.size())
    {
        return 0.0f;
    }
    return reach_dock_slot_visual_reveal(dock, pool);
}

reach_dock_fit_result reach_dock_fit_metrics(float native_height, float native_icon_size,
                                             float native_gap, float native_border_thickness,
                                             float available_width, float app_slot_units,
                                             float size_scale)
{
    reach_dock_fit_result result = {};
    if (native_height < 0.0f)
    {
        native_height = 0.0f;
    }
    if (native_icon_size < 0.0f)
    {
        native_icon_size = 0.0f;
    }
    if (native_gap < 0.0f)
    {
        native_gap = 0.0f;
    }
    if (native_border_thickness < 0.0f)
    {
        native_border_thickness = 0.0f;
    }
    if (native_border_thickness > native_height * 0.5f)
    {
        native_border_thickness = native_height * 0.5f;
    }
    float available_icon_height = native_height - native_border_thickness * 2.0f;
    if (native_icon_size > available_icon_height)
    {
        native_icon_size = available_icon_height;
    }
    if (app_slot_units < 0.0f)
    {
        app_slot_units = 0.0f;
    }

    const float native_outer_padding = native_gap * REACH_DOCK_OUTER_PADDING_SCALE;
    const float native_width = native_border_thickness * 2.0f + native_outer_padding * 2.0f +
                               native_icon_size + app_slot_units * (native_icon_size + native_gap);
    result.scale = size_scale > 0.0f && size_scale < 1.0f ? size_scale : 1.0f;
    if (available_width > 0.0f && native_width * result.scale > available_width)
    {
        result.scale = available_width / native_width;
    }
    const float scaled_width = native_width * result.scale;
    result.width = result.scale < 1.0f ? scaled_width : ceilf(scaled_width);
    result.height = native_height * result.scale;
    result.icon_size = native_icon_size * result.scale;
    result.gap = native_gap * result.scale;
    result.outer_padding =
        native_outer_padding * result.scale + (result.width - scaled_width) * 0.5f;
    return result;
}

static void reach_dock_populate_layout(const reach_dock *dock, const reach_dock_build_context *ctx,
                                       const reach_dock_layout *base_layout,
                                       const float *slot_reveals, float size_scale,
                                       reach_dock_layout *layout)
{
    *layout = *base_layout;
    layout->app_slots.resize(layout->app_slot_count);
    const float native_slot_width = ctx->icon_size + ctx->gap;
    const float separator_slot_units =
        native_slot_width > 0.0f ? ctx->gap / native_slot_width : 0.0f;
    float app_slot_units = 0.0f;
    for (size_t at = 0; at < dock->slot_order_count; ++at)
    {
        size_t pool = dock->slot_order[at];
        float weight = dock->slots[pool].kind == REACH_DOCK_SLOT_KIND_RUNNING_SEPARATOR
                           ? separator_slot_units
                           : 1.0f;
        app_slot_units += slot_reveals[pool] * weight;
    }

    if (dock->recycle_bin_shown && native_slot_width > 0.0f)
    {
        app_slot_units += 1.0f + separator_slot_units;
    }

    const float dpi_scale = ctx->dpi_scale > 0.0f ? ctx->dpi_scale : 1.0f;
    const float native_height =
        layout->native_height > 0.0f ? layout->native_height : layout->bounds.height;
    const float native_border_thickness = reach_border_thickness(dpi_scale);
    const reach_dock_fit_result fit = reach_dock_fit_metrics(
        native_height, ctx->icon_size * dpi_scale, ctx->gap * dpi_scale, native_border_thickness,
        layout->available_width, app_slot_units, size_scale);
    const reach_dock_fit_result full_fit = reach_dock_fit_metrics(
        native_height, ctx->icon_size * dpi_scale, ctx->gap * dpi_scale, native_border_thickness,
        layout->available_width, app_slot_units, 1.0f);
    layout->max_size_scale = full_fit.scale < 1.0f ? full_fit.scale : 1.0f;
    const int32_t vertical = reach_dock_position_is_vertical(layout->position);
    const float center_y = layout->bounds.y + layout->bounds.height * 0.5f;
    if (vertical)
    {
        if (dock->metrics.position == REACH_CONFIG_DOCK_POSITION_LEFT)
        {
            const float left = layout->bounds.x;
            layout->bounds = {left, center_y - fit.width * 0.5f, fit.height, fit.width};
        }
        else
        {
            const float right = layout->bounds.x + layout->bounds.width;
            layout->bounds = {right - fit.height, center_y - fit.width * 0.5f, fit.height,
                              fit.width};
        }
    }
    else
    {
        const float center_x = layout->bounds.x + layout->bounds.width * 0.5f;
        const float bottom = layout->bounds.y + layout->bounds.height;
        layout->bounds.x = center_x - fit.width * 0.5f;
        layout->bounds.y = bottom - fit.height;
        layout->bounds.width = fit.width;
        layout->bounds.height = fit.height;
    }
    layout->native_height = native_height;
    layout->content_scale = fit.scale;

    const float icon_size = fit.icon_size;
    const float gap = fit.gap;
    const float border_thickness = native_border_thickness * fit.scale;
    const float app_slot_width = icon_size + gap;

    if (vertical)
    {
        const float cross = (layout->bounds.width - icon_size) * 0.5f;
        float cursor = border_thickness + fit.outer_padding;
        layout->trigger_button = {cross, cursor, icon_size, icon_size};
        cursor += app_slot_width;

        layout->running_separator = {};
        size_t item_index = 0;
        for (size_t at = 0; at < dock->slot_order_count; ++at)
        {
            size_t pool = dock->slot_order[at];
            const reach_dock_slot *slot = &dock->slots[pool];
            const float slot_reveal = slot_reveals[pool];
            if (slot->kind == REACH_DOCK_SLOT_KIND_RUNNING_SEPARATOR)
            {
                if (slot->lifecycle == REACH_DOCK_SLOT_APPEARING ||
                    slot->lifecycle == REACH_DOCK_SLOT_STEADY)
                {
                    const float separator_length = reach_dock_icon_box_size(layout->bounds.width) *
                                                   reach_dock_metrics_values.separator_height_ratio;
                    const float sep_center_y = cursor - gap * (1.0f - slot_reveal) * 0.5f;
                    layout->running_separator = reach_ui_horizontal_separator_bounds(
                        (layout->bounds.width - separator_length) * 0.5f, sep_center_y,
                        separator_length);
                    layout->running_separator.y -= layout->running_separator.height * 0.5f;
                }
                cursor += slot_reveal * gap;
                continue;
            }
            if ((slot->lifecycle == REACH_DOCK_SLOT_APPEARING ||
                 slot->lifecycle == REACH_DOCK_SLOT_STEADY) &&
                item_index < layout->app_slot_count)
            {
                layout->app_slots[item_index] = {cross, cursor, icon_size, icon_size};
                ++item_index;
            }
            cursor += slot_reveal * app_slot_width;
        }

        for (; item_index < layout->app_slot_count; ++item_index)
        {
            layout->app_slots[item_index] = {cross, cursor, icon_size, icon_size};
            cursor += app_slot_width;
        }

        layout->recycle_bin = {};
        layout->recycle_bin_separator = {};
        if (dock->recycle_bin_shown)
        {
            const float separator_length = reach_dock_icon_box_size(layout->bounds.width) *
                                           reach_dock_metrics_values.separator_height_ratio;
            layout->recycle_bin_separator = reach_ui_horizontal_separator_bounds(
                (layout->bounds.width - separator_length) * 0.5f, cursor, separator_length);
            layout->recycle_bin_separator.y -= layout->recycle_bin_separator.height * 0.5f;
            layout->recycle_bin = {cross, cursor + gap, icon_size, icon_size};
        }
    }
    else
    {
        const float top = (layout->bounds.height - icon_size) * 0.5f;

        float x = border_thickness + fit.outer_padding;
        layout->trigger_button.width = icon_size;
        layout->trigger_button.height = icon_size;
        layout->trigger_button.x = x;
        layout->trigger_button.y = top;
        x += app_slot_width;

        layout->running_separator = {};
        size_t item_index = 0;
        for (size_t at = 0; at < dock->slot_order_count; ++at)
        {
            size_t pool = dock->slot_order[at];
            const reach_dock_slot *slot = &dock->slots[pool];
            const float slot_reveal = slot_reveals[pool];
            if (slot->kind == REACH_DOCK_SLOT_KIND_RUNNING_SEPARATOR)
            {
                if (slot->lifecycle == REACH_DOCK_SLOT_APPEARING ||
                    slot->lifecycle == REACH_DOCK_SLOT_STEADY)
                {
                    const float separator_height = reach_dock_icon_box_size(layout->bounds.height) *
                                                   reach_dock_metrics_values.separator_height_ratio;
                    const float sep_center_x = x - gap * (1.0f - slot_reveal) * 0.5f;
                    layout->running_separator = reach_ui_vertical_separator_bounds(
                        sep_center_x, (layout->bounds.height - separator_height) * 0.5f,
                        separator_height);
                    layout->running_separator.x -= layout->running_separator.width * 0.5f;
                }
                x += slot_reveal * gap;
                continue;
            }
            if ((slot->lifecycle == REACH_DOCK_SLOT_APPEARING ||
                 slot->lifecycle == REACH_DOCK_SLOT_STEADY) &&
                item_index < layout->app_slot_count)
            {
                layout->app_slots[item_index].x = x;
                layout->app_slots[item_index].y = top;
                layout->app_slots[item_index].width = icon_size;
                layout->app_slots[item_index].height = icon_size;
                ++item_index;
            }
            x += slot_reveal * app_slot_width;
        }

        for (; item_index < layout->app_slot_count; ++item_index)
        {
            layout->app_slots[item_index].x = x;
            layout->app_slots[item_index].y = top;
            layout->app_slots[item_index].width = icon_size;
            layout->app_slots[item_index].height = icon_size;
            x += app_slot_width;
        }

        layout->recycle_bin = {};
        layout->recycle_bin_separator = {};
        if (dock->recycle_bin_shown)
        {
            const float separator_height = reach_dock_icon_box_size(layout->bounds.height) *
                                           reach_dock_metrics_values.separator_height_ratio;
            layout->recycle_bin_separator = reach_ui_vertical_separator_bounds(
                x, (layout->bounds.height - separator_height) * 0.5f, separator_height);
            layout->recycle_bin_separator.x -= layout->recycle_bin_separator.width * 0.5f;
            layout->recycle_bin = {x + gap, top, icon_size, icon_size};
        }
    }

    layout->resize_edge = reach_dock_resize_edge_rect(layout);
}

static int32_t reach_dock_same_slot_epoch(const reach_motion &a, const reach_motion &b)
{
    const float span_a = a.to - a.from;
    const float span_b = b.to - b.from;
    if (fabsf(span_a) <= 0.0001f || fabsf(span_b) <= 0.0001f || a.repeating || b.repeating ||
        a.has_mapping || b.has_mapping || a.has_limits || b.has_limits)
    {
        return 0;
    }
    if (a.started_seconds != b.started_seconds || a.duration_seconds != b.duration_seconds ||
        a.easing != b.easing || a.spring_response != b.spring_response ||
        a.spring_damping != b.spring_damping || a.spring_brake_seconds != b.spring_brake_seconds)
    {
        return 0;
    }
    const float vel_a = a.spring_velocity / span_a;
    const float vel_b = b.spring_velocity / span_b;
    return fabsf(vel_a - vel_b) <= 0.0001f;
}

static int32_t reach_dock_item_slides_active(const reach_dock *dock)
{
    if (reach_motion_active_at(&dock->state.running_separator_x, dock->sampled_seconds))
    {
        return 1;
    }
    for (const reach_reorder_slide &slide : dock->state.item_slides)
    {
        if (slide.key != REACH_REORDER_KEY_NONE &&
            reach_motion_active_at(&slide.offset, dock->sampled_seconds))
        {
            return 1;
        }
    }
    return 0;
}

static void reach_dock_set_static_gpu(reach_dock *dock, const reach_dock_layout *layout)
{
    reach_dock_reset_gpu(&dock->gpu);
    dock->gpu.mode = REACH_DOCK_GPU_STATIC;
    dock->gpu.active_bounds = layout->bounds;
    reach_motion_set(&dock->gpu.body_motion.x, 0.0f);
    reach_motion_set(&dock->gpu.body_motion.y, 0.0f);
    reach_motion_set(&dock->gpu.body_motion.width, layout->bounds.width);
    reach_motion_set(&dock->gpu.body_motion.height, layout->bounds.height);
}

static int32_t reach_dock_try_build_gpu_size_scale(reach_dock *dock,
                                                   const reach_dock_build_context *ctx,
                                                   const reach_dock_layout *base_layout,
                                                   const float *sampled_reveals,
                                                   reach_dock_layout *out_layout)
{
    float s_min = 0.0f, s_max = 0.0f;
    if (reach_motion_range(&dock->size_scale, &s_min, &s_max) != REACH_OK || s_min <= 0.0f ||
        s_max > 1.0f || dock->size_scale.to <= 0.0f || dock->size_scale.to > 1.0f)
    {
        return 0;
    }
    const float desired_raster =
        dock->resize_active && dock->resize_raster_scale > 0.0f && dock->resize_raster_scale <= 1.0f
            ? fmaxf(dock->resize_raster_scale, fmaxf(s_min, s_max))
            : fmaxf(s_min, s_max);
    reach_dock_layout raster_layout = {};
    reach_dock_populate_layout(dock, ctx, base_layout, sampled_reveals, desired_raster,
                               &raster_layout);
    const float s_raster = raster_layout.content_scale;
    if (s_raster <= 0.0f || raster_layout.bounds.width <= 0.0f ||
        raster_layout.bounds.height <= 0.0f ||
        (!dock->resize_active && fabsf(s_raster - desired_raster) > 0.0001f))
    {
        return 0;
    }
    reach_dock_layout end_layout = {};
    reach_dock_populate_layout(dock, ctx, base_layout, sampled_reveals, dock->size_scale.to,
                               &end_layout);
    if (end_layout.content_scale <= 0.0f || end_layout.bounds.width <= 0.0f ||
        end_layout.bounds.height <= 0.0f ||
        (!dock->resize_active && fabsf(end_layout.content_scale - dock->size_scale.to) > 0.0001f))
    {
        return 0;
    }

    const float s1 = end_layout.content_scale;
    const float end_w = end_layout.bounds.width;
    const float end_h = end_layout.bounds.height;
    const int32_t vertical = reach_dock_position_is_vertical(end_layout.position);
    const float w_per_scale = vertical ? end_layout.native_height : end_w / s1;
    const float h_per_scale = vertical ? end_h / s1 : end_layout.native_height;
    const float env_w = fmaxf(w_per_scale * fmaxf(s_max, s_raster), raster_layout.bounds.width);
    const float env_h = fmaxf(h_per_scale * fmaxf(s_max, s_raster), raster_layout.bounds.height);
    const float center_y = end_layout.bounds.y + end_h * 0.5f;

    reach_dock_reset_gpu(&dock->gpu);
    dock->gpu.mode = REACH_DOCK_GPU_SIZE_SCALE;
    if (vertical)
    {
        if (dock->metrics.position == REACH_CONFIG_DOCK_POSITION_RIGHT)
        {
            const float right = end_layout.bounds.x + end_w;
            dock->gpu.active_bounds =
                dock->resize_active
                    ? raster_layout.bounds
                    : reach_rect_f32{right - env_w, center_y - env_h * 0.5f, env_w, env_h};
        }
        else
        {
            dock->gpu.active_bounds =
                dock->resize_active
                    ? raster_layout.bounds
                    : reach_rect_f32{end_layout.bounds.x, center_y - env_h * 0.5f, env_w, env_h};
        }
    }
    else
    {
        const float center_x = end_layout.bounds.x + end_w * 0.5f;
        const float bottom = end_layout.bounds.y + end_h;
        dock->gpu.active_bounds =
            dock->resize_active
                ? raster_layout.bounds
                : reach_rect_f32{center_x - env_w * 0.5f, bottom - env_h, env_w, env_h};
    }
    dock->gpu.raster_layout = raster_layout;
    if (dock->resize_active)
    {
        const float ratio = s1 / s_raster;
        reach_motion_set(&dock->gpu.body_motion.x, 0.0f);
        reach_motion_set(&dock->gpu.body_motion.y, 0.0f);
        reach_motion_set(&dock->gpu.body_motion.width, end_w);
        reach_motion_set(&dock->gpu.body_motion.height, end_h);
        dock->gpu.deadline_seconds = 0.0;
        reach_motion_set(&dock->gpu.content_scale, ratio);
        if (vertical)
        {
            if (dock->metrics.position == REACH_CONFIG_DOCK_POSITION_LEFT)
            {
                reach_motion_set(&dock->gpu.content_x, 0.0f);
            }
            else
            {
                reach_motion_set(&dock->gpu.content_x, end_w - raster_layout.bounds.width * ratio);
            }
            reach_motion_set(&dock->gpu.content_y,
                             end_h * 0.5f - raster_layout.bounds.height * 0.5f * ratio);
        }
        else
        {
            reach_motion_set(&dock->gpu.content_x,
                             end_w * 0.5f - raster_layout.bounds.width * 0.5f * ratio);
            reach_motion_set(&dock->gpu.content_y, end_h - raster_layout.bounds.height * ratio);
        }
    }
    else
    {
        dock->gpu.body_motion.width = reach_motion_affine(&dock->size_scale, w_per_scale, 0.0f);
        dock->gpu.body_motion.height = reach_motion_affine(&dock->size_scale, h_per_scale, 0.0f);
        dock->gpu.deadline_seconds = reach_motion_deadline(&dock->size_scale);
        dock->gpu.content_scale = reach_motion_affine(&dock->size_scale, 1.0f / s_raster, 0.0f);
        if (vertical)
        {
            if (dock->metrics.position == REACH_CONFIG_DOCK_POSITION_LEFT)
            {
                reach_motion_set(&dock->gpu.body_motion.x, 0.0f);
                reach_motion_set(&dock->gpu.content_x, 0.0f);
            }
            else
            {
                dock->gpu.body_motion.x =
                    reach_motion_affine(&dock->size_scale, -w_per_scale, end_w);
                dock->gpu.content_x = reach_motion_affine(&dock->gpu.content_scale,
                                                          -raster_layout.bounds.width, end_w);
            }
            dock->gpu.body_motion.y =
                reach_motion_affine(&dock->size_scale, -h_per_scale * 0.5f, end_h * 0.5f);
            dock->gpu.content_y = reach_motion_affine(
                &dock->gpu.content_scale, -raster_layout.bounds.height * 0.5f, end_h * 0.5f);
        }
        else
        {
            dock->gpu.body_motion.x =
                reach_motion_affine(&dock->size_scale, -w_per_scale * 0.5f, end_w * 0.5f);
            dock->gpu.body_motion.y = reach_motion_affine(&dock->size_scale, -h_per_scale, end_h);
            dock->gpu.content_x = reach_motion_affine(
                &dock->gpu.content_scale, -raster_layout.bounds.width * 0.5f, end_w * 0.5f);
            dock->gpu.content_y =
                reach_motion_affine(&dock->gpu.content_scale, -raster_layout.bounds.height, end_h);
        }
    }
    *out_layout = end_layout;
    return 1;
}

static int32_t reach_dock_try_build_gpu_slots(reach_dock *dock, const reach_dock_build_context *ctx,
                                              const reach_dock_layout *base_layout,
                                              reach_dock_layout *out_layout)
{
    if (reach_reorder_drag_active(&dock->state.drag.item) || reach_dock_item_slides_active(dock))
    {
        return 0;
    }

    size_t canonical_pool = dock->slots.size();
    for (size_t pool = 0; pool < dock->slots.size(); ++pool)
    {
        if (dock->slots[pool].lifecycle == REACH_DOCK_SLOT_EMPTY ||
            !reach_motion_active_at(&dock->slot_motions[pool], dock->sampled_seconds))
        {
            continue;
        }
        if (canonical_pool == dock->slots.size())
        {
            canonical_pool = pool;
        }
        if (!reach_dock_same_slot_epoch(dock->slot_motions[canonical_pool],
                                        dock->slot_motions[pool]))
        {
            return 0;
        }
    }
    if (canonical_pool == dock->slots.size())
    {
        return 0;
    }

    const reach_motion &canonical = dock->slot_motions[canonical_pool];
    const float span = canonical.to - canonical.from;
    const reach_motion p = reach_motion_affine(&canonical, 1.0f / span, -canonical.from / span);
    float p_min = 0.0f, p_max = 0.0f;
    if (reach_motion_range(&p, &p_min, &p_max) != REACH_OK || p_min < -0.0001f || p_max > 1.0001f)
    {
        return 0;
    }

    std::vector<float> start_reveals(dock->slots.size());
    std::vector<float> end_reveals(dock->slots.size());
    for (size_t pool = 0; pool < dock->slots.size(); ++pool)
    {
        if (dock->slots[pool].lifecycle == REACH_DOCK_SLOT_EMPTY)
        {
            continue;
        }
        if (reach_motion_active_at(&dock->slot_motions[pool], dock->sampled_seconds))
        {
            float f = dock->slot_motions[pool].from;
            float t = dock->slot_motions[pool].to;
            start_reveals[pool] = f < 0.0f ? 0.0f : (f > 1.0f ? 1.0f : f);
            end_reveals[pool] = t < 0.0f ? 0.0f : (t > 1.0f ? 1.0f : t);
        }
        else
        {
            float v = reach_dock_slot_reveal(dock, pool);
            start_reveals[pool] = v;
            end_reveals[pool] = v;
        }
    }

    reach_dock_layout start_layout = {};
    reach_dock_layout end_layout = {};
    reach_dock_populate_layout(dock, ctx, base_layout, start_reveals.data(), ctx->size_scale,
                               &start_layout);
    reach_dock_populate_layout(dock, ctx, base_layout, end_reveals.data(), ctx->size_scale,
                               &end_layout);
    const int32_t vertical = reach_dock_position_is_vertical(base_layout->position);
    if (fabsf(start_layout.content_scale - end_layout.content_scale) > 0.0001f ||
        start_layout.bounds.width <= 0.0f || end_layout.bounds.width <= 0.0f ||
        (vertical ? fabsf(start_layout.bounds.width - end_layout.bounds.width) > 0.0001f
                  : fabsf(start_layout.bounds.height - end_layout.bounds.height) > 0.0001f))
    {
        return 0;
    }

    float span0;
    float span1;
    float span_min;
    float span_max;
    if (vertical)
    {
        span0 = start_layout.bounds.height;
        span1 = end_layout.bounds.height;
        span_min = fminf(span0 + (span1 - span0) * p_min, span0 + (span1 - span0) * p_max);
        span_max = fmaxf(fmaxf(span0, span1),
                         fmaxf(span0 + (span1 - span0) * p_min, span0 + (span1 - span0) * p_max));
        if (span_min <= 0.0f ||
            (base_layout->available_width > 0.0f && span_max > base_layout->available_width + 0.5f))
        {
            return 0;
        }
    }
    else
    {
        span0 = start_layout.bounds.width;
        span1 = end_layout.bounds.width;
        span_min = fminf(span0 + (span1 - span0) * p_min, span0 + (span1 - span0) * p_max);
        span_max = fmaxf(fmaxf(span0, span1),
                         fmaxf(span0 + (span1 - span0) * p_min, span0 + (span1 - span0) * p_max));
        if (span_min <= 0.0f ||
            (base_layout->available_width > 0.0f && span_max > base_layout->available_width + 0.5f))
        {
            return 0;
        }
    }

    const float pill0 = vertical ? start_layout.bounds.y - end_layout.bounds.y
                                 : start_layout.bounds.x - end_layout.bounds.x;
    auto slot_delta = [&](float start_pos, float end_pos)
    {
        const float d0 = (pill0 + start_pos) - end_pos;
        return reach_motion_affine(&p, -d0, d0);
    };

    reach_dock_reset_gpu(&dock->gpu);
    dock->gpu.mode = REACH_DOCK_GPU_SLOTS;
    if (vertical)
    {
        dock->gpu.active_bounds = {end_layout.bounds.x,
                                   end_layout.bounds.y + span1 * 0.5f - span_max * 0.5f,
                                   end_layout.bounds.width, span_max};
        reach_motion_set(&dock->gpu.body_motion.x, 0.0f);
        reach_motion_set(&dock->gpu.body_motion.width, end_layout.bounds.width);
        dock->gpu.body_motion.height = reach_motion_affine(&p, span1 - span0, span0);
        dock->gpu.body_motion.y = reach_motion_affine(&p, -pill0, pill0);
    }
    else
    {
        dock->gpu.active_bounds = {end_layout.bounds.x + span1 * 0.5f - span_max * 0.5f,
                                   end_layout.bounds.y, span_max, end_layout.bounds.height};
        reach_motion_set(&dock->gpu.body_motion.y, 0.0f);
        reach_motion_set(&dock->gpu.body_motion.height, end_layout.bounds.height);
        dock->gpu.body_motion.width = reach_motion_affine(&p, span1 - span0, span0);
        dock->gpu.body_motion.x = reach_motion_affine(&p, -pill0, pill0);
    }
    dock->gpu.deadline_seconds = reach_motion_deadline(&canonical);
    dock->gpu.trigger_x =
        slot_delta(vertical ? start_layout.trigger_button.y : start_layout.trigger_button.x,
                   vertical ? end_layout.trigger_button.y : end_layout.trigger_button.x);
    dock->gpu.recycle_bin_x =
        slot_delta(vertical ? start_layout.recycle_bin.y : start_layout.recycle_bin.x,
                   vertical ? end_layout.recycle_bin.y : end_layout.recycle_bin.x);
    dock->gpu.recycle_sep_x = slot_delta(
        vertical ? start_layout.recycle_bin_separator.y : start_layout.recycle_bin_separator.x,
        vertical ? end_layout.recycle_bin_separator.y : end_layout.recycle_bin_separator.x);
    dock->gpu.running_sep_x =
        slot_delta(vertical ? start_layout.running_separator.y : start_layout.running_separator.x,
                   vertical ? end_layout.running_separator.y : end_layout.running_separator.x);

    size_t running_sep_pool = reach_dock_slot_find(dock, REACH_DOCK_SLOT_KIND_RUNNING_SEPARATOR,
                                                   REACH_DOCK_RUNNING_SEPARATOR_KEY);
    if (running_sep_pool < dock->slots.size() &&
        dock->slots[running_sep_pool].lifecycle == REACH_DOCK_SLOT_APPEARING)
    {
        dock->gpu.running_sep_reveal =
            reach_reorder_open_reveal(&dock->slot_motions[running_sep_pool]);
    }

    size_t count = end_layout.app_slot_count;
    dock->gpu.item_count = count;
    dock->gpu.item_x.resize(count);
    dock->gpu.item_reveal.resize(count);
    for (size_t index = 0; index < count; ++index)
    {
        dock->gpu.item_x[index] =
            slot_delta(vertical ? start_layout.app_slots[index].y : start_layout.app_slots[index].x,
                       vertical ? end_layout.app_slots[index].y : end_layout.app_slots[index].x);
        const uint32_t key = reach_dock_item_key_at(&dock->state.model, index);
        const size_t pool = reach_dock_slot_find(dock, REACH_DOCK_SLOT_KIND_APP, key);
        if (pool < dock->slots.size() && dock->slots[pool].lifecycle == REACH_DOCK_SLOT_APPEARING)
        {
            dock->gpu.item_reveal[index] = reach_reorder_open_reveal(&dock->slot_motions[pool]);
        }
    }

    *out_layout = end_layout;
    return 1;
}

void reach_dock_build_layout(reach_dock *dock, const reach_dock_build_context *ctx,
                             reach_dock_layout *layout)
{
    if (dock == nullptr || ctx == nullptr || layout == nullptr)
    {
        return;
    }

    const int32_t rebuild_model = dock->model_dirty || !dock->slots_synced ||
                                  ctx->pinned_apps != dock->last_build_pinned_apps ||
                                  ctx->pinned_app_count != dock->last_build_pinned_app_count;
    if (rebuild_model)
    {
        reach_dock_build_items(dock, ctx->pinned_apps, ctx->pinned_app_count);
        dock->model_dirty = 0;
        dock->last_build_pinned_apps = ctx->pinned_apps;
        dock->last_build_pinned_app_count = ctx->pinned_app_count;
    }

    layout->app_slot_count = dock->state.model.item_count;

    dock->state.item_slides.resize(layout->app_slot_count);
    size_t pinned_count = 0;
    size_t running_count = 0;
    for (size_t index = 0; index < dock->state.model.item_count; ++index)
    {
        if (dock->state.model.items[index].pinned)
        {
            ++pinned_count;
        }
        else
        {
            ++running_count;
        }
    }
    layout->pinned_slot_count = pinned_count;
    if (rebuild_model)
    {
        reach_dock_sync_slots(dock, pinned_count, running_count);
    }

    const reach_dock_layout base_layout = *layout;
    std::vector<float> sampled_reveals(dock->slots.size());
    for (size_t pool = 0; pool < dock->slots.size(); ++pool)
    {
        sampled_reveals[pool] = reach_dock_slot_reveal(dock, pool);
    }

    const int32_t slots_animating = reach_dock_slots_animating(dock);
    const int32_t size_animating = reach_dock_size_animating(dock);

    if (!slots_animating && !size_animating && !dock->resize_active)
    {
        reach_dock_populate_layout(dock, ctx, &base_layout, sampled_reveals.data(), ctx->size_scale,
                                   layout);
        reach_dock_set_static_gpu(dock, layout);
    }
    else if ((size_animating || dock->resize_active) && !slots_animating &&
             reach_dock_try_build_gpu_size_scale(dock, ctx, &base_layout, sampled_reveals.data(),
                                                 layout))
    {
    }
    else if (slots_animating && !size_animating && !dock->resize_active &&
             reach_dock_try_build_gpu_slots(dock, ctx, &base_layout, layout))
    {
    }
    else
    {
        reach_dock_populate_layout(dock, ctx, &base_layout, sampled_reveals.data(), ctx->size_scale,
                                   layout);
        reach_dock_set_static_gpu(dock, layout);
        dock->gpu.mode = REACH_DOCK_GPU_CPU_FALLBACK;
        std::vector<float> settled_reveals(dock->slots.size());
        for (size_t pool = 0; pool < dock->slots.size(); ++pool)
        {
            if (dock->slots[pool].lifecycle == REACH_DOCK_SLOT_APPEARING ||
                dock->slots[pool].lifecycle == REACH_DOCK_SLOT_STEADY)
            {
                settled_reveals[pool] = 1.0f;
            }
        }
        reach_dock_layout settled_layout = {};
        reach_dock_populate_layout(dock, ctx, &base_layout, settled_reveals.data(),
                                   dock->size_scale.to, &settled_layout);
        dock->gpu.active_bounds = reach_dock_rect_union(layout->bounds, settled_layout.bounds);
    }

    if (reach_dock_position_is_vertical(base_layout.position))
    {
        const float env_thickness =
            base_layout.native_height > 0.0f ? base_layout.native_height : base_layout.bounds.width;
        const float env_len = base_layout.available_width > 0.0f
                                  ? ceilf(base_layout.available_width)
                                  : ceilf(layout->bounds.height);
        const float env_center_y = base_layout.bounds.y + base_layout.bounds.height * 0.5f;
        const float env_top = floorf(env_center_y - env_len * 0.5f);
        const float env_bottom = ceilf(env_center_y + env_len * 0.5f);
        if (dock->metrics.position == REACH_CONFIG_DOCK_POSITION_RIGHT)
        {
            const float env_right = base_layout.bounds.x + base_layout.bounds.width;
            dock->envelope_bounds = {env_right - env_thickness, env_top, env_thickness,
                                     env_bottom - env_top};
        }
        else
        {
            dock->envelope_bounds = {base_layout.bounds.x, env_top, env_thickness,
                                     env_bottom - env_top};
        }
    }
    else
    {
        const float env_center_x = base_layout.bounds.x + base_layout.bounds.width * 0.5f;
        const float env_bottom = base_layout.bounds.y + base_layout.bounds.height;
        const float env_height = base_layout.native_height > 0.0f ? base_layout.native_height
                                                                  : base_layout.bounds.height;
        const float env_width = base_layout.available_width > 0.0f
                                    ? ceilf(base_layout.available_width)
                                    : ceilf(layout->bounds.width);
        const float env_left = floorf(env_center_x - env_width * 0.5f);
        const float env_right = ceilf(env_center_x + env_width * 0.5f);
        dock->envelope_bounds = {env_left, env_bottom - env_height, env_right - env_left,
                                 env_height};
    }

    dock->pointer_layout = *layout;
    dock->pointer_layout_valid = 1;
}

reach_result reach_dock_append_surface_render_commands(reach_dock *dock,
                                                       const reach_dock_surface_render_context *ctx,
                                                       reach_render_command_buffer *out_commands)
{
    if (dock == nullptr || ctx == nullptr || out_commands == nullptr || !dock->pointer_layout_valid)
    {
        return REACH_INVALID_ARGUMENT;
    }

    auto &layout = dock->render_scratch->layout;
    layout = dock->pointer_layout;
    layout.bounds = ctx->bounds;

    reach_dock_render_context render = {};
    render.theme = ctx->theme;
    render.layout = &layout;
    render.icon_size_px = ctx->icon_size_px;
    render.dpi_scale = ctx->dpi_scale;
    return reach_dock_append_render_commands(dock, &render, out_commands);
}

reach_point_i32 reach_dock_local_point(const reach_dock_layout *layout, int32_t x, int32_t y)
{
    reach_point_i32 point = {};
    if (layout == nullptr)
    {
        point.x = x;
        point.y = y;
        return point;
    }
    point.x = static_cast<int32_t>((float)x - layout->bounds.x);
    point.y = static_cast<int32_t>((float)y - layout->bounds.y);
    return point;
}

reach_rect_f32 reach_dock_rect_to_screen(const reach_dock_layout *layout, reach_rect_f32 rect)
{
    if (layout == nullptr)
    {
        return rect;
    }
    rect.x += layout->bounds.x;
    rect.y += layout->bounds.y;
    return rect;
}

int32_t reach_dock_item_anchor(const reach_dock *dock, size_t index, reach_rect_f32 *out_button,
                               float *out_bar_edge_x, float *out_bar_edge_y)
{
    if (dock == nullptr || !dock->pointer_layout_valid || out_button == nullptr ||
        out_bar_edge_x == nullptr || out_bar_edge_y == nullptr)
    {
        return 0;
    }
    const reach_dock_layout *layout = &dock->pointer_layout;
    const int32_t recycle_bin =
        index == REACH_DOCK_RECYCLE_BIN_INDEX && layout->recycle_bin.width > 0.0f;
    if (!recycle_bin && index >= layout->app_slot_count)
    {
        return 0;
    }
    *out_button = reach_dock_rect_to_screen(layout, recycle_bin ? layout->recycle_bin
                                                                : layout->app_slots[index]);
    if (dock->metrics.position == REACH_CONFIG_DOCK_POSITION_LEFT)
    {
        *out_bar_edge_x = layout->bounds.x + layout->bounds.width;
        *out_bar_edge_y = 0.0f;
    }
    else if (dock->metrics.position == REACH_CONFIG_DOCK_POSITION_RIGHT)
    {
        *out_bar_edge_x = layout->bounds.x;
        *out_bar_edge_y = 0.0f;
    }
    else
    {
        *out_bar_edge_x = 0.0f;
        *out_bar_edge_y = layout->bounds.y;
    }
    return 1;
}

void reach_dock_rebuild_items(reach_dock *dock, const reach_dock_build_context *ctx,
                              const reach_dock_layout *old_layout, reach_dock_layout *out_layout)
{
    if (dock == nullptr || ctx == nullptr || out_layout == nullptr)
    {
        return;
    }
    reach_dock_item_x_snapshot snapshot = {};
    reach_dock_item_x_snapshot_take(dock, old_layout != nullptr ? old_layout : out_layout,
                                    &snapshot);
    reach_dock_build_layout(dock, ctx, out_layout);
    if (dock->gpu.mode != REACH_DOCK_GPU_SLOTS && dock->gpu.mode != REACH_DOCK_GPU_SIZE_SCALE)
    {
        reach_dock_item_x_rebind(dock, out_layout, &snapshot);
    }
}

void reach_dock_clear_item_x_animations(reach_dock *dock)
{
    if (dock == nullptr)
    {
        return;
    }
    reach_dock_snap_slots(dock);
    reach_reorder_slides_reset(dock->state.item_slides.data(), dock->state.item_slides.size());
    reach_motion_set(&dock->state.running_separator_x, 0.0f);
}

void reach_dock_item_x_snapshot_take(reach_dock *dock, const reach_dock_layout *old_layout,
                                     reach_dock_item_x_snapshot *out_snapshot)
{
    if (out_snapshot != nullptr)
    {
        *out_snapshot = {};
    }
    if (dock == nullptr || out_snapshot == nullptr)
    {
        return;
    }
    reach_dock_state *state = &dock->state;
    size_t count = state->model.item_count;

    out_snapshot->items.resize(count);
    out_snapshot->count = count;
    for (size_t index = 0; index < count; ++index)
    {
        out_snapshot->items[index] = {
            reach_dock_reorder_key(reach_dock_item_key_at(&state->model, index)),
            reach_dock_item_current_x(dock, old_layout, index)};
    }
    if (old_layout != nullptr && reach_dock_position_is_vertical(old_layout->position) &&
        old_layout->running_separator.height > 0.0f)
    {
        out_snapshot->running_separator_present = 1;
        out_snapshot->running_separator_x =
            old_layout->running_separator.y + reach_motion_value(&state->running_separator_x);
    }
    else if (old_layout != nullptr && old_layout->running_separator.width > 0.0f)
    {
        out_snapshot->running_separator_present = 1;
        out_snapshot->running_separator_x =
            old_layout->running_separator.x + reach_motion_value(&state->running_separator_x);
    }
}

void reach_dock_item_x_rebind(reach_dock *dock, const reach_dock_layout *layout,
                              const reach_dock_item_x_snapshot *snapshot)
{
    if (dock == nullptr || layout == nullptr || snapshot == nullptr)
    {
        return;
    }
    reach_dock_state *state = &dock->state;

    std::vector<reach_reorder_position> rest(state->model.item_count);
    size_t count = state->model.item_count;
    for (size_t index = 0; index < count; ++index)
    {
        rest[index] = {reach_dock_reorder_key(reach_dock_item_key_at(&state->model, index)),
                       reach_dock_slot_box_x(layout, index)};
    }
    double now = reach_motion_now_seconds();
    reach_reorder_slides_rebind(state->item_slides.data(), state->item_slides.size(),
                                snapshot->items.data(), snapshot->count, rest.data(), count,
                                &state->drag.item, now);
    const int32_t vertical = reach_dock_position_is_vertical(layout->position);
    const float separator_offset =
        snapshot->running_separator_present && (vertical ? layout->running_separator.height
                                                         : layout->running_separator.width) > 0.0f
            ? snapshot->running_separator_x -
                  (vertical ? layout->running_separator.y : layout->running_separator.x)
            : 0.0f;
    reach_reorder_slide_start(&state->running_separator_x, separator_offset, now);
}
