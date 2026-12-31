#include "motion_clock_test_support.h"

#include "host_internal.h"

#include <algorithm>

#include "reach/services/bluetooth.h"
#include "reach/services/clock.h"
#include "reach/services/desktop_items.h"
#include "reach/services/file_open.h"
#include "reach/services/theme.h"
#include "reach/services/tray.h"
#include "reach/services/wifi.h"
#include "reach/services/window_tracking.h"

#include "../src/features/battery/battery_internal.h"
#include "../src/features/clipboard/clipboard_internal.h"
#include "../src/features/context_menu/context_menu_internal.h"
#include "../src/features/desktop_icons/desktop_icons_internal.h"
#include "../src/features/dock/dock_internal.h"
#include "../src/features/launcher/launcher_internal.h"
#include "../src/features/notification_list/notification_list_internal.h"
#include "../src/features/notification_popups/notification_popups_internal.h"
#include "../src/features/open_with/open_with_internal.h"
#include "../src/features/quick_settings/quick_settings_internal.h"
#include "../src/features/stage/stage_internal.h"
#include "../src/features/switcher/switcher_internal.h"
#include "../src/features/system_hud/system_hud_internal.h"
#include "../src/features/top_bar/top_bar_internal.h"
#include "../src/features/widgets/widgets_internal.h"
#include "reach/features/window_snap.h"

#include <stdint.h>
#include <stdio.h>
#include <atomic>
#include <chrono>
#include <future>
#include <memory>
#include <thread>
#include "reach/core/motion_presets.h"
#include "test_port_stubs.h"

enum fake_window_call_kind
{
    FAKE_WINDOW_CALL_SHOW = 1,
    FAKE_WINDOW_CALL_HIDE = 2,
    FAKE_WINDOW_CALL_STACK_COMMIT = 3,
    FAKE_WINDOW_CALL_SET_INPUT_PASSTHROUGH = 4
};

typedef struct fake_window_call
{
    fake_window_call_kind kind;
    reach_window_id window;
    reach_window_id target;
} fake_window_call;

static fake_window_call calls[32];
static size_t call_count;
static int failures;
static reach_host order_repair_host;
static reach_host app_band_host;
static reach_host manipulation_host;
static reach_host monitor_entry_host;
static reach_host transition_frame_host;
static reach_host registry_host;
static reach_host input_passthrough_host;
static reach_host generic_frame_host;
static reach_host closing_stage_host;
static reach_host focus_restore_host;
static reach_host foreground_reconciliation_host;
static reach_host closable_host;
static reach_host dismiss_guard_host;
static reach_host bar_conditions_host;
static reach_host bar_enter_host;
static reach_host pointer_release_host;
static reach_host popup_trigger_host;
static reach_host popup_owner_host;
static reach_host window_list_region_host;
static reach_host popup_render_host;
static reach_window_manipulation observed_manipulation;
static reach_point_i32 observed_pointer;
static reach_monitor_info primary_monitor = {1, {0, 0, 1000, 800}, {}, 96, 96, 1, 60};
static reach_rect_f32 observed_bounds;
static size_t observed_set_bounds_count;
static size_t render_count;
static float observed_last_command_alpha;
static float observed_presentation_opacity;
static size_t thumbnail_create_count;
static reach_window_id thumbnail_targets[256];
static int32_t thumbnail_released[256];
static size_t thumbnail_target_plane_create_count;
static size_t thumbnail_behind_plane_create_count;
static size_t thumbnail_place_count;
static size_t thumbnail_background_place_count;
static float thumbnail_background_alpha;
static size_t thumbnail_release_count;
static size_t thumbnail_bring_to_front_count;
static reach_window_id thumbnail_unavailable_source;
static reach_result thumbnail_placement_result = REACH_OK;
static int32_t captured_release_active;
static int32_t exclusive_release_open;
static size_t captured_release_count;
static size_t exclusive_release_count;
static int32_t fake_source_popup_trigger;
static size_t unrelated_popup_down_count;
static reach_window_id observed_foreground_window;
static int32_t foreground_window_available;

typedef struct fake_presentation_capsule
{
    int32_t open;
    int32_t needs_frame;
    int32_t presentation_visible;
} fake_presentation_capsule;

static int32_t fake_presentation_is_open(const void *capsule)
{
    const fake_presentation_capsule *state =
        static_cast<const fake_presentation_capsule *>(capsule);
    return state != nullptr && state->open;
}

static int32_t fake_presentation_needs_frame(const void *capsule)
{
    const fake_presentation_capsule *state =
        static_cast<const fake_presentation_capsule *>(capsule);
    return state != nullptr && state->needs_frame;
}

static int32_t fake_presentation_visible(const void *capsule)
{
    const fake_presentation_capsule *state =
        static_cast<const fake_presentation_capsule *>(capsule);
    return state != nullptr && state->presentation_visible;
}

static int32_t fake_captured_release_active(const void *capsule)
{
    return capsule != nullptr && captured_release_active;
}

static int32_t fake_exclusive_release_open(const void *capsule)
{
    return capsule != nullptr && exclusive_release_open;
}

static void fake_captured_release(void *capsule, const reach_pointer_event *event,
                                  reach_capsule_pointer_result *out)
{
    if (capsule != nullptr && event != nullptr && out != nullptr &&
        event->kind == REACH_POINTER_EVENT_UP)
    {
        ++captured_release_count;
        out->handled = 1;
    }
}

static void fake_exclusive_release(void *capsule, const reach_pointer_event *event,
                                   reach_capsule_pointer_result *out)
{
    if (capsule != nullptr && event != nullptr && out != nullptr &&
        event->kind == REACH_POINTER_EVENT_UP)
    {
        ++exclusive_release_count;
        out->handled = 1;
    }
}

static void fake_popup_trigger_source(void *capsule, const reach_pointer_event *event,
                                      reach_capsule_pointer_result *out)
{
    if (capsule != nullptr && event != nullptr && out != nullptr &&
        event->kind == REACH_POINTER_EVENT_DOWN)
    {
        out->handled = 1;
        out->control = {REACH_TOP_BAR_CONTROL_BATTERY, 0, 1, fake_source_popup_trigger};
    }
}

static void fake_unrelated_popup_down(void *capsule, const reach_pointer_event *event,
                                      reach_capsule_pointer_result *out)
{
    if (capsule != nullptr && event != nullptr && out != nullptr &&
        event->kind == REACH_POINTER_EVENT_DOWN)
    {
        ++unrelated_popup_down_count;
        out->handled = 1;
        out->cancel_source_sequence = 1;
    }
}

static reach_result fake_get_window_manipulation(reach_input_source *source,
                                                 reach_window_manipulation *out_manipulation)
{
    (void)source;
    if (out_manipulation == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }
    *out_manipulation = observed_manipulation;
    return REACH_OK;
}

static reach_result fake_get_pointer_position(reach_input_source *source,
                                              reach_point_i32 *out_position)
{
    (void)source;
    if (out_position == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }
    *out_position = observed_pointer;
    return REACH_OK;
}

static reach_window_id fake_current_foreground(const reach_foreground_watcher *watcher)
{
    (void)watcher;
    return observed_foreground_window;
}

static size_t fake_foreground_window_count(const reach_window_manager *manager)
{
    (void)manager;
    return foreground_window_available ? 1 : 0;
}

static reach_result fake_foreground_window_at(const reach_window_manager *manager, size_t index,
                                              reach_window_snapshot *out_window)
{
    (void)manager;
    if (!foreground_window_available || index != 0 || out_window == nullptr)
    {
        return REACH_ERROR;
    }
    *out_window = {};
    out_window->id = observed_foreground_window;
    out_window->visible = 1;
    out_window->title[0] = 'A';
    return REACH_OK;
}

static reach_result fake_preview_frame_bounds(const reach_window_manager *manager,
                                              reach_window_id window, reach_rect_f32 *out)
{
    (void)manager;
    (void)window;
    *out = {100.0f, 100.0f, 800.0f, 600.0f};
    return REACH_OK;
}

static size_t fake_monitor_count(const reach_monitor_list *list)
{
    (void)list;
    return 1;
}

static int32_t fake_primary_monitor(const reach_monitor_list *list, reach_monitor_info *out_monitor)
{
    (void)list;
    if (out_monitor == nullptr)
    {
        return 0;
    }
    *out_monitor = primary_monitor;
    return 1;
}

static reach_window_id fake_window_id(const reach_platform_window *window)
{
    return (reach_window_id)(uintptr_t)window;
}

static void record_call(fake_window_call_kind kind, const reach_platform_window *window,
                        reach_window_id target)
{
    if (call_count < sizeof(calls) / sizeof(calls[0]))
    {
        calls[call_count++] = {kind, fake_window_id(window), target};
    }
}

static reach_result fake_show(reach_platform_window *window)
{
    record_call(FAKE_WINDOW_CALL_SHOW, window, 0);
    return REACH_OK;
}

static reach_result fake_hide(reach_platform_window *window)
{
    record_call(FAKE_WINDOW_CALL_HIDE, window, 0);
    return REACH_OK;
}

static reach_result fake_set_bounds(reach_platform_window *window, reach_rect_f32 bounds)
{
    (void)window;
    observed_bounds = bounds;
    ++observed_set_bounds_count;
    return REACH_OK;
}

static reach_result fake_begin_frame(reach_render_backend *backend)
{
    (void)backend;
    return REACH_OK;
}

static reach_result fake_end_frame(reach_render_backend *backend)
{
    (void)backend;
    return REACH_OK;
}

static reach_result fake_execute(reach_render_backend *backend,
                                 const reach_render_command_buffer *commands)
{
    (void)backend;
    if (commands != nullptr && commands->count > 0)
    {
        ++render_count;
        observed_last_command_alpha = commands->commands[commands->count - 1].color.a;
        observed_presentation_opacity =
            commands->has_presentation ? commands->presentation.opacity.to : -1.0f;
    }
    return REACH_OK;
}

static reach_window_id committed_stack_windows[32];
static size_t committed_stack_count;

static reach_result fake_commit_surface_stack(reach_surface_stack *stack,
                                              const reach_surface_stack_entry *entries,
                                              size_t count, reach_window_id, reach_window_id,
                                              reach_window_id, int32_t)
{
    (void)stack;
    committed_stack_count = count < 32 ? count : 32;
    for (size_t index = 0; index < committed_stack_count; ++index)
    {
        committed_stack_windows[index] = entries[index].window;
    }
    record_call(FAKE_WINDOW_CALL_STACK_COMMIT, nullptr, (reach_window_id)count);
    return REACH_OK;
}

static reach_result fake_set_input_passthrough(reach_platform_window *window, int32_t enabled)
{
    record_call(FAKE_WINDOW_CALL_SET_INPUT_PASSTHROUGH, window, (reach_window_id)enabled);
    return REACH_OK;
}

static reach_window_id fake_native_id(const reach_platform_window *window)
{
    return fake_window_id(window);
}

static void expect_true(int condition, const char *message)
{
    if (!condition)
    {
        ++failures;
        fprintf(stderr, "FAILED: %s\n", message);
    }
}

static size_t count_calls(fake_window_call_kind kind)
{
    size_t count = 0;
    for (size_t index = 0; index < call_count; ++index)
    {
        if (calls[index].kind == kind)
        {
            ++count;
        }
    }
    return count;
}

static int32_t has_call(fake_window_call_kind kind, reach_window_id window, reach_window_id target)
{
    for (size_t index = 0; index < call_count; ++index)
    {
        if (calls[index].kind == kind && calls[index].window == window &&
            calls[index].target == target)
        {
            return 1;
        }
    }
    return 0;
}

static void attach_window(reach_host *host, reach_surface_id id, uint32_t window_flags,
                          reach_window_id window_id, reach_surface_plane plane, int32_t layer)
{
    reach_surface_runtime *surface = host->feature_runtimes[id].surface;
    surface->window = reach_test_stub_platform_window_port();
    surface->window.window = (reach_platform_window *)(uintptr_t)window_id;
    surface->window.ops.show = fake_show;
    surface->window.ops.hide = fake_hide;
    surface->window.ops.native_id = fake_native_id;

    reach_feature_runtime *runtime = &host->feature_runtimes[id];
    expect_true(runtime->definition->surface.window_flags == window_flags,
                "test window capabilities match its registered definition");
    expect_true(runtime->definition->surface.plane == plane,
                "test window plane matches its registered definition");
    expect_true(runtime->definition->surface.layer == layer,
                "test window layer matches its registered definition");

    reach_layout_participant participant = 0;
    expect_true(reach_layout_register(&host->layout_manager, plane, layer, &participant) ==
                    REACH_OK,
                "layout participant registers");
    runtime->layout_participant = participant;
    host->layout_targets[participant].runtime = runtime;
}

static void init_host_theme(reach_host *host)
{
    if (host->theme == nullptr)
    {
        expect_true(reach_theme_service_create(&host->theme) == REACH_OK, "host theme is created");
    }
}

static void init_host_registry(reach_host *host)
{
    init_host_theme(host);
    reach_host_init_feature_registry(host);
}

static void initialize_host(reach_host *host)
{
    init_host_registry(host);
    host->surface_stack = reach_test_stub_surface_stack_port();
    host->surface_stack.ops.commit = fake_commit_surface_stack;
    attach_window(host, reach_host_find_surface<reach_top_bar>(host),
                  REACH_WINDOW_COMPOSITION_BACKED, 101, REACH_SURFACE_PLANE_SHELL, 130);
    attach_window(host, reach_host_find_surface<reach_dock>(host), REACH_WINDOW_COMPOSITION_BACKED,
                  102, REACH_SURFACE_PLANE_SHELL, 110);
    attach_window(host, reach_host_find_surface<reach_stage>(host),
                  REACH_WINDOW_COMPOSITION_BACKED | REACH_WINDOW_HOSTS_WINDOW_THUMBNAILS, 103,
                  REACH_SURFACE_PLANE_SHELL, 50);
}

static void test_order_invalidation_rechains_without_replaying_visibility(void)
{
    reach_host *host = &order_repair_host;
    initialize_host(host);

    call_count = 0;
    committed_stack_count = 0;
    reach_host_apply_layout(host, 1);
    expect_true(count_calls(FAKE_WINDOW_CALL_SHOW) == 3,
                "the first apply shows every visible surface");
    expect_true(count_calls(FAKE_WINDOW_CALL_STACK_COMMIT) == 1,
                "the first apply commits the shell stack atomically once");
    expect_true(committed_stack_count == 3 && committed_stack_windows[0] == 101 &&
                    committed_stack_windows[1] == 102 && committed_stack_windows[2] == 103,
                "the committed shell stack matches descending layer order");

    call_count = 0;
    reach_host_apply_layout(host, 1);
    expect_true(call_count == 0, "an unchanged truthful plan emits no operations");

    reach_host_invalidate_surface_z_order(host, reach_host_find_surface<reach_stage>(host));
    expect_true(host->dirty.z_order, "a banded surface press invalidates native order");
    expect_true(host->dirty.update_requested, "order invalidation schedules reconciliation");

    call_count = 0;
    committed_stack_count = 0;
    reach_host_apply_layout(host, 1);
    expect_true(count_calls(FAKE_WINDOW_CALL_SHOW) == 0, "order repair does not replay visibility");
    expect_true(count_calls(FAKE_WINDOW_CALL_HIDE) == 0, "order repair does not hide surfaces");
    expect_true(count_calls(FAKE_WINDOW_CALL_STACK_COMMIT) == 1,
                "order repair commits the shell stack atomically once");
    expect_true(committed_stack_count == 3 && committed_stack_windows[0] == 101 &&
                    committed_stack_windows[1] == 102 && committed_stack_windows[2] == 103,
                "order repair preserves descending layer order");
    expect_true(!host->dirty.z_order, "a completed repair clears the dirty state");
}

static void test_app_band_surface_does_not_invalidate_topmost_order(void)
{
    reach_host *host = &app_band_host;
    initialize_host(host);
    const auto widgets_id = reach_host_find_surface<reach_widgets>(host);
    attach_window(host, widgets_id, REACH_WINDOW_COMPOSITION_BACKED, 104,
                  REACH_SURFACE_PLANE_DESKTOP, 10);
    reach_host_apply_layout(host, 1);

    host->dirty.update_requested = 0;
    host->dirty.z_order = 0;

    reach_host_invalidate_surface_z_order(host, widgets_id);
    expect_true(!host->dirty.z_order,
                "a desktop-plane surface leaves native shell order untouched");
    expect_true(!host->dirty.update_requested, "a desktop-plane press schedules no order repair");
}

static void test_window_manipulation_relevance_survives_unavailable_pointer(void)
{
    reach_host *host = &manipulation_host;
    init_host_registry(host);
    host->input_source = reach_test_stub_input_source_port();
    host->input_source.ops.get_window_manipulation = fake_get_window_manipulation;
    host->window_manipulation.manual = {501, 1};
    host->window_manipulation.manual_relevant = 1;
    host->window_manipulation.active_window = 501;
    host->window_manipulation.relevant = 1;

    observed_manipulation = {501, 1};
    reach_host_sync_window_manipulation(host);
    expect_true(host->window_manipulation.manual_relevant,
                "a failed pointer read retains the last known manipulation relevance");
    expect_true(host->window_manipulation.relevant &&
                    host->window_manipulation.active_window == 501,
                "an active manipulation retains its last known relevant state");

    observed_manipulation = {};
    reach_host_sync_window_manipulation(host);
    expect_true(!host->window_manipulation.manual_relevant && !host->window_manipulation.relevant &&
                    host->window_manipulation.active_window == 0,
                "manipulation end clears the retained relevance");
}

static void test_window_manipulation_tracks_pointer_monitor_membership(void)
{
    reach_host *host = &monitor_entry_host;
    init_host_registry(host);
    host->input_source = reach_test_stub_input_source_port();
    host->input_source.ops.get_pointer_position = fake_get_pointer_position;
    host->input_source.ops.get_window_manipulation = fake_get_window_manipulation;
    host->monitors = reach_test_stub_monitor_port();
    host->monitors.list = reinterpret_cast<reach_monitor_list *>(&primary_monitor);
    host->monitors.ops.count = fake_monitor_count;
    host->monitors.ops.primary = fake_primary_monitor;
    host->window_manipulation.manual = {502, 1};

    observed_manipulation = {502, 1};
    observed_pointer = {1500, 400};
    reach_host_sync_window_manipulation(host);
    expect_true(!host->window_manipulation.relevant,
                "an off-monitor drag remains irrelevant while its pointer stays away");

    observed_pointer = {0, 400};
    reach_host_sync_window_manipulation(host);
    expect_true(host->window_manipulation.manual_relevant && host->window_manipulation.relevant &&
                    host->window_manipulation.active_window == 502,
                "the primary monitor's left boundary makes the active drag relevant");

    observed_pointer = {-1, 400};
    reach_host_sync_window_manipulation(host);
    expect_true(!host->window_manipulation.relevant && host->window_manipulation.active_window == 0,
                "leaving the primary monitor releases manipulation suppression");

    observed_pointer = {500, 400};
    reach_host_sync_window_manipulation(host);
    expect_true(host->window_manipulation.relevant &&
                    host->window_manipulation.active_window == 502,
                "re-entering the primary monitor restores manipulation suppression");

    observed_manipulation = {};
    reach_host_sync_window_manipulation(host);
    expect_true(!host->window_manipulation.relevant,
                "ending a drag that entered the monitor releases suppression");
}

static void test_scaled_presentation_keeps_native_envelope_stationary(void)
{
    reach_rect_f32 translation = {0.0f, 0.0f, 0.0f, 10.0f};
    reach_host_surface_presentation_frame offset_frame =
        reach_host_surface_presentation_frame_compute({710.0f, 900.0f, 500.0f, 72.0f},
                                                      {710.0f, 900.0f, 500.0f, 300.0f}, {},
                                                      translation, 1.08f);
    reach_host_surface_presentation_frame settled_frame =
        reach_host_surface_presentation_frame_compute({710.0f, 900.0f, 500.0f, 72.0f},
                                                      {710.0f, 900.0f, 500.0f, 300.0f}, {},
                                                      translation, 1.08f);
    expect_true(
        reach_host_scalar_equal(offset_frame.window_bounds.y, settled_frame.window_bounds.y),
        "a scaled transition keeps its native window envelope stationary");
    expect_true(reach_host_scalar_equal(offset_frame.render_transform.offset_y,
                                        settled_frame.render_transform.offset_y),
                "the retained surface keeps a stable content origin during motion");
    expect_true(reach_host_scalar_equal(offset_frame.content_rect.y, settled_frame.content_rect.y),
                "the native input presentation keeps the same base content bounds");
}

static void test_presentation_extent_covers_spring_overshoot(void)
{
    const float dpis[] = {1.0f, 1.25f, 1.5f, 2.0f};
    reach_motion_spec spec = reach_motion_preset_spec(REACH_MOTION_PRESET_BOUNCY);
    bool covered = true, overshot = false;
    for (float dpi : dpis)
    {
        float origin = -40.0f * dpi;
        reach_render_group group = {};
        reach_motion_start_spec_at(&group.y, origin, 0.0f, -origin * 6.0f, spec, 10.0);
        reach_motion_start_spec_at(&group.scale, 0.9f, 1.0f, 0.6f, spec, 10.0);
        reach_rect_f32 translation = {0.0f, origin, 0.0f, -origin};
        float max_scale = 1.0f;
        reach_host_surface_presentation_extent(&group, &translation, &max_scale);
        double deadline =
            fmax(reach_motion_deadline(&group.y), reach_motion_deadline(&group.scale));
        for (double at = 10.0; at <= deadline; at += 0.0005)
        {
            float y = reach_motion_value_at(&group.y, at);
            float scale = reach_motion_value_at(&group.scale, at);
            overshot = overshot || y > 0.5f || scale > 1.001f;
            covered = covered && y >= translation.y - 0.001f &&
                      y <= translation.y + translation.height + 0.001f && scale <= max_scale;
        }
    }
    expect_true(overshot, "bouncy presentation springs overshoot their resting transform");
    expect_true(covered, "presentation envelopes cover every sampled overshoot extreme");

    reach_render_group monotone = {};
    reach_motion_start_at(&monotone.y, -40.0f, 0.0f, 0.2, REACH_EASING_EASE_OUT, 10.0);
    reach_motion_start_at(&monotone.scale, 0.96f, 1.0f, 0.2, REACH_EASING_EASE_OUT, 10.0);
    reach_rect_f32 translation = {0.0f, -40.0f, 0.0f, 40.0f};
    float max_scale = 1.08f;
    reach_host_surface_presentation_extent(&monotone, &translation, &max_scale);
    expect_true(translation.x == 0.0f && translation.y == -40.0f && translation.width == 0.0f &&
                    translation.height == 40.0f && max_scale == 1.08f,
                "monotone presentation envelopes stay exactly as declared");
}

static void test_window_state_commits_terminal_subpixel_position(void)
{
    reach_platform_window_port window = reach_test_stub_platform_window_port();
    window.window = reinterpret_cast<reach_platform_window *>(1);
    window.ops.set_bounds = fake_set_bounds;
    reach_rect_f32 last_bounds = {};
    int32_t bounds_valid = 0;
    int32_t changed = 0;
    observed_set_bounds_count = 0;

    expect_true(reach_host_apply_window_state(&window, {100.25f, 39.90f, 280.0f, 200.0f}, {},
                                              &last_bounds, &bounds_valid, &changed) == REACH_OK &&
                    changed,
                "the near-final presentation position reaches the platform window");
    expect_true(reach_host_apply_window_state(&window, {100.25f, 40.25f, 280.0f, 200.0f}, {},
                                              &last_bounds, &bounds_valid, &changed) == REACH_OK &&
                    changed,
                "the terminal presentation position reaches the platform window");
    expect_true(observed_set_bounds_count == 2 && observed_bounds.y == 40.25f,
                "subpixel logical movement that crosses a native pixel is not suppressed");
    expect_true(reach_host_apply_window_state(&window, {100.25f, 40.25f, 280.0f, 200.0f}, {},
                                              &last_bounds, &bounds_valid, &changed) == REACH_OK &&
                    !changed && observed_set_bounds_count == 2,
                "an identical platform window request remains cached");
}

static void test_popup_pointer_coordinates_are_surface_local(void)
{
    reach_surface_runtime surface = {};
    surface.bounds_valid = 1;
    surface.last_bounds = {120.0f, 45.0f, 300.0f, 200.0f};

    reach_feature_definition definition = {};
    definition.surface.cls = REACH_SURFACE_CLASS_POPUP;
    reach_feature_runtime popup = {};
    popup.definition = &definition;
    popup.surface = &surface;

    reach_ui_event event = {};
    event.x = 155;
    event.y = 81;
    event.wheel_delta = 120;
    event.button = REACH_POINTER_BUTTON_PRIMARY;

    reach_pointer_event pointer =
        reach_host_surface_pointer_event(&popup, &event, REACH_POINTER_EVENT_DOWN);
    expect_true(pointer.coordinate_space == REACH_POINTER_COORDINATE_SURFACE_LOCAL,
                "popup pointer events declare surface-local coordinates");
    expect_true(pointer.x == 35 && pointer.y == 36,
                "popup pointer events are translated from screen to surface coordinates");

    definition.surface.cls = REACH_SURFACE_CLASS_PERSISTENT;
    pointer = reach_host_surface_pointer_event(&popup, &event, REACH_POINTER_EVENT_DOWN);
    expect_true(pointer.coordinate_space == REACH_POINTER_COORDINATE_SCREEN,
                "non-popup pointer events retain screen coordinates");
    expect_true(pointer.x == event.x && pointer.y == event.y,
                "non-popup pointer positions remain unchanged");
}

static void test_popup_activation_uses_owner_identity(void)
{
    constexpr reach_surface_id first_surface = 0;
    constexpr reach_surface_id second_surface = 1;
    reach_feature_layout_anchor top_bar_power = {first_surface, REACH_TOP_BAR_CONTROL_POWER, 0};
    reach_feature_layout_anchor dock_item = {second_surface, REACH_DOCK_CONTROL_ITEM, 3};

    expect_true(reach_host_popup_activation_decide(0, nullptr, &top_bar_power,
                                                   REACH_POPUP_ACTIVATION_TOGGLE) ==
                    REACH_POPUP_ACTIVATION_PRESENT,
                "a closed popup presents for its requested owner");
    expect_true(reach_host_popup_activation_decide(1, &top_bar_power, &top_bar_power,
                                                   REACH_POPUP_ACTIVATION_TOGGLE) ==
                    REACH_POPUP_ACTIVATION_CLOSE,
                "a repeated owner activation toggles its popup closed");
    expect_true(reach_host_popup_activation_decide(1, &top_bar_power, &dock_item,
                                                   REACH_POPUP_ACTIVATION_TOGGLE) ==
                    REACH_POPUP_ACTIVATION_PRESENT,
                "a different owner replaces the open popup");
    expect_true(reach_host_popup_activation_decide(1, &dock_item, &dock_item,
                                                   REACH_POPUP_ACTIVATION_PASSIVE) ==
                    REACH_POPUP_ACTIVATION_NONE,
                "repeated passive presentation for one owner is unchanged");
    expect_true(reach_host_popup_activation_decide(1, &dock_item, &dock_item,
                                                   REACH_POPUP_ACTIVATION_REPLACE) ==
                    REACH_POPUP_ACTIVATION_PRESENT,
                "an explicit content replacement preserves the owner");
}

static void test_power_popup_resolves_its_exact_top_bar_owner(void)
{
    reach_host *host = &popup_owner_host;
    init_host_registry(host);
    const auto top_bar_id = reach_host_find_surface<reach_top_bar>(host);
    const auto menu_id = reach_host_find_surface<reach_context_menu>(host);
    const auto created = reach_host_create_registered_features(host);
    expect_true(created == REACH_OK, "feature capsules are available for the Power route");
    if (created != REACH_OK)
    {
        return;
    }
    reach_host_bind_interfeature_routes(host);
    host->has_layout = 1;
    auto *top_bar = reach_host_feature_capsule<reach_top_bar>(host, top_bar_id);
    reach_top_bar_build_context layout_context = {};
    layout_context.theme = reach_theme_for_mode(REACH_THEME_MODE_DARK);
    layout_context.monitor_bounds = {0.0f, 0.0f, 1920.0f, 1080.0f};
    layout_context.dpi_scale = 1.0f;
    reach_top_bar_build_layout(top_bar, &layout_context);

    reach_menu_request request = {};
    reach_top_bar_build_power_menu_request(top_bar, &request);
    reach_pointer_event pointer = {};
    pointer.kind = REACH_POINTER_EVENT_DOWN;
    pointer.button = REACH_POINTER_BUTTON_PRIMARY;
    pointer.x = static_cast<int32_t>(request.anchor_button.x + request.anchor_button.width / 2);
    pointer.y = static_cast<int32_t>(request.anchor_button.y + request.anchor_button.height / 2);
    reach_capsule_pointer_result result = {};
    const auto *ops = reach_top_bar_capsule_ops();
    ops->handle_pointer(top_bar, &pointer, &result);
    pointer.kind = REACH_POINTER_EVENT_UP;
    ops->handle_pointer(top_bar, &pointer, &result);

    reach_feature_layout_anchor owner = {};
    expect_true(reach_host_resolve_popup_owner(&host->feature_runtimes[menu_id], &owner) &&
                    owner.surface == top_bar_id && owner.slot == REACH_TOP_BAR_CONTROL_POWER &&
                    owner.index == 0,
                "the Power popup owner exactly matches the Top Bar Power control token");

    reach_host_clear_interfeature_routes(host);
    reach_host_destroy_registered_features(host);
}

static void test_window_list_region_crossing_uses_the_observed_point(void)
{
    reach_context_menu *menu = nullptr;
    expect_true(reach_context_menu_create(&menu) == REACH_OK,
                "a context menu is created for the region crossing");
    if (menu == nullptr)
    {
        return;
    }

    reach_menu_request request = {};
    request.window_count = 1;
    reach_menu_window entry = {};
    request.windows = &entry;
    request.windows[0].window = 11;
    reach_context_menu_open_context ctx = {};
    ctx.dpi_scale = 1.0f;
    ctx.anchored = 1;
    ctx.anchor_button = {380.0f, 1000.0f, 40.0f, 40.0f};
    ctx.bar_edge_y = 1000.0f;
    ctx.drop_direction = REACH_POPUP_DROP_UP;
    ctx.monitor = {0.0f, 0.0f, 1920.0f, 1080.0f};
    ctx.request = &request;
    reach_context_menu_open_window_list(menu, 0, &ctx);

    reach_rect_union shape = {};
    expect_true(reach_context_menu_window_list_hold_shape(menu, &shape) && shape.count > 0,
                "the open window list publishes a hold shape");
    reach_rect_f32 popup = shape.rects[0];
    reach_point_i32 inside = {(int32_t)(popup.x + popup.width * 0.5f),
                              (int32_t)(popup.y + popup.height * 0.5f)};
    reach_point_i32 above = {inside.x, (int32_t)(popup.y - 200.0f)};

    reach_host *host = &window_list_region_host;
    init_host_registry(host);
    const auto context_menu_id = reach_host_find_surface<reach_window_preview>(host);
    host->feature_runtimes[context_menu_id].capsule = menu;
    host->input_source = reach_test_stub_input_source_port();
    host->input_source.ops.get_pointer_position = fake_get_pointer_position;
    reach_host_bind_interfeature_routes(host);

    reach_ui_event crossing = {};
    crossing.type = REACH_UI_EVENT_POINTER_REGION_CHANGED;
    crossing.id = context_menu_id;
    crossing.x = inside.x;
    crossing.y = inside.y;
    observed_pointer = above;
    (void)reach_host_handle_event(host, &crossing);
    expect_true(reach_context_menu_window_list_is_open(menu),
                "a crossing observed inside the hold keeps the list open");

    crossing.x = above.x;
    crossing.y = above.y;
    observed_pointer = inside;
    (void)reach_host_handle_event(host, &crossing);
    expect_true(reach_context_menu_window_list_is_open(menu),
                "a crossing observed outside holds the list for a moment");
    observed_pointer = above;
    reach_test_motion_clock_advance(0.25);
    reach_feature_tick_result tick = {};
    reach_context_menu_capsule_ops()->tick(menu, 0.25, &tick);
    expect_true(!reach_context_menu_window_list_is_open(menu),
                "a crossing observed outside closes the list even when the cursor read lagged");

    reach_host_clear_interfeature_routes(host);
    host->feature_runtimes[context_menu_id].capsule = nullptr;
    reach_context_menu_destroy(menu);
}

static void test_captured_release_precedes_exclusive_popup(void)
{
    reach_host *host = &pointer_release_host;
    init_host_registry(host);
    const auto dock_id = reach_host_find_surface<reach_dock>(host);
    const auto context_menu_id = reach_host_find_surface<reach_context_menu>(host);
    host->has_layout = 1;

    reach_feature_capsule_ops capture_ops = {};
    capture_ops.handle_pointer = fake_captured_release;
    capture_ops.pointer_capture_active = fake_captured_release_active;
    host->feature_definitions[dock_id].capsule_ops = &capture_ops;
    host->feature_runtimes[dock_id].capsule = host;

    reach_feature_capsule_ops exclusive_ops = {};
    exclusive_ops.is_open = fake_exclusive_release_open;
    exclusive_ops.handle_pointer = fake_exclusive_release;
    host->feature_definitions[context_menu_id].capsule_ops = &exclusive_ops;
    host->feature_runtimes[context_menu_id].capsule = host;

    reach_host_surface_event_binding binding = {host, &host->feature_runtimes[dock_id]};
    reach_ui_event event = {};
    event.type = REACH_UI_EVENT_POINTER_UP;
    event.button = REACH_POINTER_BUTTON_PRIMARY;

    captured_release_active = 1;
    exclusive_release_open = 1;
    captured_release_count = 0;
    exclusive_release_count = 0;
    reach_host_on_registered_surface_event(&binding, &event);
    expect_true(captured_release_count == 1 && exclusive_release_count == 0,
                "a captured sequence receives release before an open exclusive popup");

    captured_release_active = 0;
    captured_release_count = 0;
    exclusive_release_count = 0;
    reach_host_on_registered_surface_event(&binding, &event);
    expect_true(captured_release_count == 0 && exclusive_release_count == 1,
                "an exclusive popup receives release when no captured sequence exists");
}

static void test_popup_trigger_press_bypasses_unrelated_open_popup(void)
{
    reach_host *host = &popup_trigger_host;
    init_host_registry(host);
    const auto top_bar_id = reach_host_find_surface<reach_top_bar>(host);
    const auto quick_settings_id = reach_host_find_surface<reach_quick_settings>(host);
    host->has_layout = 1;

    reach_feature_capsule_ops source_ops = {};
    source_ops.handle_pointer = fake_popup_trigger_source;
    host->feature_definitions[top_bar_id].capsule_ops = &source_ops;
    host->feature_runtimes[top_bar_id].capsule = host;

    reach_feature_capsule_ops popup_ops = {};
    popup_ops.is_open = fake_exclusive_release_open;
    popup_ops.handle_pointer = fake_unrelated_popup_down;
    host->feature_definitions[quick_settings_id].capsule_ops = &popup_ops;
    host->feature_runtimes[quick_settings_id].capsule = host;

    reach_host_surface_event_binding binding = {host, &host->feature_runtimes[top_bar_id]};
    reach_ui_event event = {};
    event.type = REACH_UI_EVENT_POINTER_DOWN;
    event.button = REACH_POINTER_BUTTON_PRIMARY;

    exclusive_release_open = 1;
    fake_source_popup_trigger = 1;
    unrelated_popup_down_count = 0;
    reach_host_on_registered_surface_event(&binding, &event);
    expect_true(unrelated_popup_down_count == 0,
                "an open popup cannot cancel a press on a different popup trigger");

    fake_source_popup_trigger = 0;
    reach_host_on_registered_surface_event(&binding, &event);
    expect_true(unrelated_popup_down_count == 1,
                "an ordinary outside press is still offered to the open popup");
}

static void test_focus_restore_follows_the_close_intent(void)
{
    reach_host *host = &focus_restore_host;
    init_host_registry(host);
    const auto launcher_id = reach_host_find_surface<reach_launcher>(host);
    const auto switcher_id = reach_host_find_surface<reach_switcher>(host);
    const auto dock_id = reach_host_find_surface<reach_dock>(host);

    expect_true(host->feature_runtimes[launcher_id].definition->surface.restores_focus_on_close,
                "the Launcher declares that closing restores the previous foreground window");
    expect_true(!host->feature_runtimes[switcher_id].definition->surface.restores_focus_on_close,
                "the Switcher never needs focus restoration because it does not activate");
    expect_true((host->feature_runtimes[switcher_id].definition->surface.window_flags &
                 REACH_WINDOW_ACTIVATE) == 0,
                "the Switcher remains non-activating while an app-switch gesture is active");

    host->feature_runtimes[launcher_id].focus_restore_window = 4242;
    reach_host_arm_focus_restore(host, launcher_id);
    expect_true(host->feature_runtimes[launcher_id].focus_restore_pending,
                "a dismissed surface arms its focus restore");

    reach_host_cancel_focus_restore(host, launcher_id);
    expect_true(!host->feature_runtimes[launcher_id].focus_restore_pending &&
                    host->feature_runtimes[launcher_id].focus_restore_window == 0,
                "a superseded close drops the remembered window instead of stealing focus back");

    host->feature_runtimes[launcher_id].focus_restore_window = 4242;
    reach_host_arm_focus_restore(host, launcher_id);
    reach_host_flush_focus_restore(host, launcher_id);
    expect_true(!host->feature_runtimes[launcher_id].focus_restore_pending &&
                    host->feature_runtimes[launcher_id].focus_restore_window == 0,
                "flushing a restore consumes it so a later hide cannot replay it");

    host->feature_runtimes[dock_id].focus_restore_window = 4242;
    reach_host_arm_focus_restore(host, dock_id);
    expect_true(!host->feature_runtimes[dock_id].focus_restore_pending,
                "a surface that does not declare focus restore never arms one");
}

static void test_foreground_reconciles_after_window_discovery(void)
{
    reach_host *host = &foreground_reconciliation_host;
    init_host_registry(host);

    reach_window_manager_port window_manager = reach_test_stub_window_manager_port();
    window_manager.ops.window_count = fake_foreground_window_count;
    window_manager.ops.window_at = fake_foreground_window_at;
    expect_true(reach_window_tracking_create(window_manager, &host->window_tracking) == REACH_OK,
                "foreground reconciliation creates window tracking");

    observed_foreground_window = 4242;
    foreground_window_available = 0;
    host->foreground_watcher = reach_test_stub_foreground_watcher_port();
    host->foreground_watcher.ops.foreground = fake_current_foreground;
    reach_host_apply_foreground_change(host);

    expect_true(reach_window_tracking_current_foreground(host->window_tracking) == 4242,
                "untracked native foreground is remembered");
    expect_true(reach_window_tracking_foreground(host->window_tracking) == 0,
                "untracked native foreground does not enter app history");

    foreground_window_available = 1;
    expect_true(reach_host_refresh_open_windows(host, nullptr) == REACH_OK,
                "newly discovered foreground window refreshes");
    reach_host_apply_foreground_change(host);

    expect_true(reach_window_tracking_current_foreground(host->window_tracking) == 4242,
                "native foreground remains unchanged after discovery");
    expect_true(reach_window_tracking_foreground(host->window_tracking) == 4242,
                "newly discovered foreground reconciles into app history");

    reach_window_tracking_destroy(host->window_tracking);
    host->window_tracking = nullptr;
}

static void test_every_dismissable_surface_reaches_the_shared_close_path(void)
{
    reach_host *host = &closable_host;
    init_host_registry(host);
    const auto launcher_id = reach_host_find_surface<reach_launcher>(host);
    expect_true(reach_host_create_registered_features(host) == REACH_OK,
                "registered feature factories create every capsule");

    for (size_t index = 0; index < host->surface_count; ++index)
    {
        const reach_feature_runtime *runtime = &host->feature_runtimes[index];
        reach_surface_class cls = runtime->definition->surface.cls;
        if (cls != REACH_SURFACE_CLASS_TRANSIENT && cls != REACH_SURFACE_CLASS_POPUP &&
            cls != REACH_SURFACE_CLASS_OVERLAY)
        {
            continue;
        }
        expect_true(reach_host_surface_closable(runtime),
                    "every dismissable surface can be closed through the shared close path");
    }

    reach_feature_runtime *launcher = &host->feature_runtimes[launcher_id];
    expect_true(reach_host_surface_closable(launcher),
                "the launcher declares its close through the capsule control");

    expect_true(launcher->definition->control_ops->set_open(launcher->capsule, 1, nullptr),
                "the launcher capsule opens through its control operation");
    reach_host_close_registered_surface(host, launcher_id, REACH_SURFACE_CLOSE_SUPERSEDED);
    expect_true(!reach_host_surface_is_open(launcher),
                "the shared close path invokes the launcher control");

    reach_host_destroy_registered_features(host);
}

static void test_every_popup_names_the_control_that_holds_it_open(void)
{
    reach_host *host = &dismiss_guard_host;
    init_host_registry(host);
    const auto dock_id = reach_host_find_surface<reach_dock>(host);
    const auto top_bar_id = reach_host_find_surface<reach_top_bar>(host);

    for (size_t index = 0; index < host->surface_count; ++index)
    {
        const auto &runtime = host->feature_runtimes[index];
        const reach_feature_definition *definition = runtime.definition;
        const reach_surface_spec *spec = &definition->surface;
        if (spec->cls != REACH_SURFACE_CLASS_POPUP && spec->cls != REACH_SURFACE_CLASS_TRANSIENT)
        {
            continue;
        }
        int32_t declares_guard = runtime.links->dismiss_guard_surface < host->surface_count;
        if (spec->opens_without_control)
        {
            continue;
        }
        int32_t anchored = runtime.links->layout_anchor < host->surface_count;
        expect_true(declares_guard || anchored,
                    "every dismissable surface names the control a press must not dismiss it from");
    }

    const auto &launcher = host->feature_runtimes[reach_host_find_surface<reach_launcher>(host)];
    expect_true(launcher.links->dismiss_guard_surface == dock_id &&
                    launcher.definition->surface.dismiss_guard_any_control,
                "a press anywhere on the dock is the dock's to handle while the launcher is open");

    const auto &stage = host->feature_runtimes[reach_host_find_surface<reach_stage>(host)];
    expect_true(stage.links->dismiss_guard_surface == dock_id &&
                    stage.definition->surface.dismiss_guard_slot == REACH_DOCK_CONTROL_TRIGGER &&
                    !stage.definition->surface.dismiss_guard_any_control,
                "the stage is held open only by the dock trigger that opens it");

    const auto &battery = host->feature_runtimes[reach_host_find_surface<reach_battery>(host)];
    expect_true(battery.links->dismiss_guard_surface >= host->surface_count &&
                    battery.links->layout_anchor == top_bar_id &&
                    battery.definition->layout.anchor_slot == REACH_TOP_BAR_CONTROL_BATTERY,
                "a top-bar popup is held open by the control it already anchors to");

    expect_true(
        host->feature_runtimes[dock_id].definition->capsule_ops->control_at_point != nullptr &&
            host->feature_runtimes[top_bar_id].definition->capsule_ops->control_at_point != nullptr,
        "both bars can name the control under a screen point");
    expect_true(
        host->feature_runtimes[dock_id].definition->capsule_ops->pointer_capture_active !=
                nullptr &&
            host->feature_runtimes[top_bar_id].definition->capsule_ops->pointer_capture_active !=
                nullptr,
        "both bars publish captured pressable sequences to generic release routing");
}

static void test_registered_feature_lifecycle(void)
{
    reach_host *host = &registry_host;
    init_host_registry(host);
    const auto launcher_id = reach_host_find_surface<reach_launcher>(host);
    const auto stage_id = reach_host_find_surface<reach_stage>(host);
    const auto tray_id = reach_host_find_surface<reach_top_bar_tray_popup>(host);
    const auto dock_id = reach_host_find_surface<reach_dock>(host);
    const auto top_bar_id = reach_host_find_surface<reach_top_bar>(host);

    for (size_t index = 0; index < host->surface_count; ++index)
    {
        const reach_feature_runtime *runtime = &host->feature_runtimes[index];
        const reach_feature_definition *definition = runtime->definition;
        expect_true(definition != nullptr, "every runtime references an immutable definition");
        expect_true(definition != nullptr && definition->id == index &&
                        definition->key != nullptr &&
                        reach_host_find_surface(host, *definition->key) == index,
                    "every surface key resolves to its assigned runtime slot");
        expect_true(definition != nullptr && definition->capsule_ops != nullptr,
                    "every definition owns the capsule operation contract");
        expect_true(definition != nullptr && definition->surface_ops != nullptr,
                    "every registered surface uses the generic frame contract");
        expect_true(definition != nullptr && runtime->definition == definition,
                    "every runtime references its sole immutable definition");
    }

    const reach_feature_definition *launcher = host->feature_runtimes[launcher_id].definition;
    expect_true(launcher->capsule_ops->surface_geometry != nullptr,
                "Launcher owns its presentation while composition applies its transform");
    const reach_surface_id presentation_owned_surfaces[] = {
        launcher_id,
        reach_host_find_surface<reach_clipboard_feature>(host),
        tray_id,
        reach_host_find_surface<reach_quick_settings>(host),
        reach_host_find_surface<reach_battery>(host),
        reach_host_find_surface<reach_context_menu>(host),
        reach_host_find_surface<reach_window_preview>(host),
        reach_host_find_surface<reach_switcher>(host),
        stage_id};
    for (size_t index = 0;
         index < sizeof(presentation_owned_surfaces) / sizeof(presentation_owned_surfaces[0]);
         ++index)
    {
        expect_true(host->feature_runtimes[presentation_owned_surfaces[index]]
                            .definition->capsule_ops->presentation_visible != nullptr,
                    "every capsule-owned presentation declares when its native surface is visible");
    }
    expect_true(host->feature_runtimes[dock_id].definition->resolve_anchor != nullptr &&
                    host->feature_runtimes[top_bar_id].definition->resolve_anchor != nullptr,
                "dynamic anchor owners publish generic anchor resolvers");
    expect_true(host->feature_runtimes[dock_id].definition->layout.reservation_edge ==
                        REACH_LAYOUT_RESERVATION_BOTTOM &&
                    host->feature_runtimes[top_bar_id].definition->layout.reservation_edge ==
                        REACH_LAYOUT_RESERVATION_TOP &&
                    host->feature_runtimes[stage_id].definition->layout.uses_reserved_bounds,
                "Stage consumes the generic bounds reserved by the bars");
    expect_true((host->feature_runtimes[reach_host_find_surface<reach_system_hud>(host)]
                     .definition->surface.behavior_flags &
                 REACH_SURFACE_BEHAVIOR_INPUT_PASSTHROUGH) != 0,
                "System HUD declares native input passthrough");

    expect_true(reach_host_create_registered_features(host) == REACH_OK,
                "registered feature factories create every capsule");
    for (size_t index = 0; index < host->surface_count; ++index)
    {
        expect_true(host->feature_runtimes[index].capsule != nullptr,
                    "every registered surface receives its capsule");
    }
    expect_true(host->feature_runtimes[tray_id].capsule ==
                    host->feature_runtimes[top_bar_id].capsule,
                "the tray surface reuses its registered top-bar owner");

    reach_host_destroy_registered_features(host);
    for (size_t index = 0; index < host->surface_count; ++index)
    {
        expect_true(host->feature_runtimes[index].capsule == nullptr,
                    "destroying registered features clears every surface capsule");
    }

    reach_feature_definition without_tray[REACH_HOST_SURFACE_CAPACITY] = {};
    size_t count = 0;
    for (size_t index = 0; index < host->surface_count; ++index)
    {
        if (index != tray_id)
        {
            without_tray[count++] = host->feature_definitions[index];
        }
    }
    expect_true(reach_host_set_feature_registry(host, without_tray, count) == REACH_OK &&
                    reach_host_find_surface<reach_top_bar_tray_popup>(host) ==
                        REACH_SURFACE_ID_INVALID &&
                    reach_host_find_surface<reach_stage>(host) == stage_id - 1,
                "removing the middle tray entry compacts the runtime slots");
}

static void test_registered_surface_input_passthrough(void)
{
    reach_host *host = &input_passthrough_host;
    init_host_registry(host);

    reach_host_dependencies dependencies = {};
    uintptr_t next_window = 1;
    dependencies.surface_factory_user = &next_window;
    dependencies.create_surface_ports = [](void *user, uint32_t, reach_window_id,
                                           reach_platform_window_port *window,
                                           reach_render_backend_port *renderer)
    {
        const auto id = (*static_cast<uintptr_t *>(user))++;
        *window = reach_test_stub_platform_window_port();
        window->window = reinterpret_cast<reach_platform_window *>(id);
        window->ops.set_input_passthrough = fake_set_input_passthrough;
        *renderer = reach_test_stub_render_backend_port();
        renderer->backend = reinterpret_cast<reach_render_backend *>(id);
        return REACH_OK;
    };

    call_count = 0;
    expect_true(reach_host_create_registered_surface_ports(host, &dependencies) == REACH_OK &&
                    next_window == host->surface_count + 1,
                "the surface factory creates one window and renderer per registry entry");

    expect_true(has_call(FAKE_WINDOW_CALL_SET_INPUT_PASSTHROUGH,
                         reach_host_find_surface<reach_launcher>(host) + 1, 0),
                "ordinary surfaces keep native input enabled");
    expect_true(has_call(FAKE_WINDOW_CALL_SET_INPUT_PASSTHROUGH,
                         reach_host_find_surface<reach_system_hud>(host) + 1, 1),
                "System HUD enables native input passthrough");
}

static void test_frame_scheduling_does_not_present_a_closed_surface(void)
{
    fake_presentation_capsule capsule = {};
    capsule.needs_frame = 1;

    reach_feature_capsule_ops capsule_ops = {};
    capsule_ops.is_open = fake_presentation_is_open;
    capsule_ops.needs_frame = fake_presentation_needs_frame;
    capsule_ops.presentation_visible = fake_presentation_visible;

    reach_feature_definition definition = {};
    definition.capsule_ops = &capsule_ops;

    reach_feature_runtime runtime = {};
    runtime.definition = &definition;
    runtime.capsule = &capsule;

    expect_true(reach_host_surface_needs_frame(&runtime),
                "background work can keep scheduling a closed surface");
    expect_true(!reach_host_surface_presented(&runtime),
                "background frame scheduling does not present a closed native surface");

    capsule.presentation_visible = 1;
    expect_true(reach_host_surface_presented(&runtime),
                "capsule-owned close presentation remains visible when declared explicitly");
}

static void test_popup_surface_retains_presentation(void)
{
    reach_host *host = &popup_render_host;
    init_host_theme(host);
    host->layout_dpi_scale = 1.0f;

    reach_surface_runtime surface = {};
    surface.renderer = reach_test_stub_render_backend_port();
    surface.renderer.backend = reinterpret_cast<reach_render_backend *>(1);
    surface.renderer.ops.begin_frame = fake_begin_frame;
    surface.renderer.ops.end_frame = fake_end_frame;
    surface.renderer.ops.execute = fake_execute;

    reach_render_command_buffer_storage content_storage;
    reach_render_command_buffer &content = *content_storage;
    reach_render_command command = {};
    command.type = REACH_RENDER_COMMAND_RECT;
    command.color = {0.1f, 0.2f, 0.3f, 0.8f};
    content.has_presentation = 1;
    reach_motion_set(&content.presentation.opacity, 0.25f);
    expect_true(reach_render_command_buffer_push(&content, &command) == REACH_OK,
                "popup presentation test records its content command");

    observed_last_command_alpha = -1.0f;
    expect_true(reach_host_render_popup_surface(
                    host, reach_host_find_surface<reach_quick_settings>(host), &surface,
                    {0.0f, 0.0f, 320.0f, 240.0f}, 160.0f, 0, &content) == REACH_OK,
                "popup rendering succeeds with retained presentation");
    expect_true(reach_host_scalar_equal(observed_last_command_alpha, 0.8f) &&
                    reach_host_scalar_equal(observed_presentation_opacity, 0.25f),
                "popup opacity belongs to retained presentation instead of raster content");
}

static void test_registered_surface_frame_uses_declared_anchor(void)
{
    reach_host *host = &generic_frame_host;
    init_host_registry(host);
    const auto system_hud_id = reach_host_find_surface<reach_system_hud>(host);
    expect_true(reach_host_create_registered_features(host) == REACH_OK,
                "registered features are available to the generic frame");
    reach_host_init_layout(host);
    host->layout_dpi_scale = 1.0f;

    reach_feature_runtime *dock =
        &host->feature_runtimes[reach_host_find_surface<reach_dock>(host)];
    dock->resolved_bounds = {710.0f, 1000.0f, 500.0f, 64.0f};
    dock->resolved_bounds_valid = 1;

    reach_brightness_state brightness = {};
    brightness.available = 1;
    brightness.level = 0.75f;
    reach_system_hud_show_brightness(
        reach_host_feature_capsule<reach_system_hud>(host, system_hud_id), &brightness);

    reach_feature_runtime *hud = &host->feature_runtimes[system_hud_id];
    hud->surface->window = reach_test_stub_platform_window_port();
    hud->surface->window.window = reinterpret_cast<reach_platform_window *>(1);
    hud->surface->window.ops.set_bounds = fake_set_bounds;
    hud->surface->renderer = reach_test_stub_render_backend_port();
    hud->surface->renderer.backend = reinterpret_cast<reach_render_backend *>(1);
    hud->surface->renderer.ops.begin_frame = fake_begin_frame;
    hud->surface->renderer.ops.end_frame = fake_end_frame;
    hud->surface->renderer.ops.execute = fake_execute;
    hud->surface->dirty_flags = 1;

    observed_bounds = {};
    render_count = 0;
    reach_host_frame_context frame = {};
    frame.monitor_bounds = {0.0f, 0.0f, 1920.0f, 1080.0f};
    expect_true(reach_host_frame_registered_surface(host, hud, &frame) == REACH_OK,
                "the generic registered surface frame succeeds");

    const reach_system_hud_state *state = reach_system_hud_state_ptr(
        reach_host_feature_capsule<reach_system_hud>(host, system_hud_id));
    expect_true(
        reach_host_scalar_equal(state->layout.bounds.y + state->layout.bounds.height, 988.0f),
        "the generic frame arranges from the declared Dock anchor");
    expect_true(hud->resolved_bounds_valid &&
                    reach_rect_equal(hud->resolved_bounds, state->layout.bounds),
                "the generic frame publishes the resolved HUD bounds");
    expect_true(observed_bounds.width >= state->layout.bounds.width,
                "the generic frame applies native bounds with surface padding");
    expect_true(render_count == 1, "the generic frame executes the feature command buffer");

    reach_host_destroy_registered_features(host);
}

static void test_forced_bars_hold_through_a_closing_stage(void)
{
    reach_host *host = &closing_stage_host;
    init_host_registry(host);
    const auto stage_id = reach_host_find_surface<reach_stage>(host);
    expect_true(reach_host_create_registered_features(host) == REACH_OK,
                "registered Stage feature is available");
    reach_host_init_layout(host);
    host->layout_dpi_scale = 1.0f;

    reach_feature_runtime *stage = &host->feature_runtimes[stage_id];
    expect_true(stage->definition->surface.bar_shown_while_open,
                "Stage is the surface that forces the bars shown");

    static const uint16_t label[] = {'W', 'i', 'n', 'd', 'o', 'w', 0};
    reach_stage_open_window window = {};
    window.window = 42;
    window.label = label;
    window.frame = {100.0f, 100.0f, 800.0f, 600.0f};
    reach_rect_f32 monitor = {0.0f, 0.0f, 1920.0f, 1080.0f};
    reach_stage *capsule = reach_host_feature_capsule<reach_stage>(host, stage_id);
    expect_true(reach_stage_open(capsule, monitor, 1.0f, &window, 1) == REACH_OK,
                "Stage opens for close-animation testing");
    expect_true(reach_host_surface_presented(stage), "an open Stage is presented");

    reach_stage_begin_close(capsule);
    expect_true(!stage->definition->capsule_ops->is_open(stage->capsule),
                "the Stage capsule reports closed as soon as it begins closing");
    expect_true(reach_host_surface_presented(stage),
                "a Stage animating closed is still presented, so the bars stay forced shown");

    reach_feature_tick_result tick = {};
    reach_test_motion_clock_advance(5.0);
    stage->definition->capsule_ops->tick(stage->capsule, 5.0, &tick);
    expect_true(reach_host_surface_presented(stage),
                "bars remain forced through the aligned frame");
    stage->definition->capsule_ops->presentation_committed(stage->capsule, REACH_OK, &tick);
    reach_test_motion_clock_advance(5.0);
    stage->definition->capsule_ops->tick(stage->capsule, 5.0, &tick);
    expect_true(reach_host_surface_presented(stage),
                "bars remain forced through the transparent frame");
    stage->definition->capsule_ops->presentation_committed(stage->capsule, REACH_OK, &tick);
    reach_test_motion_clock_advance(0.016);
    stage->definition->capsule_ops->tick(stage->capsule, 0.016, &tick);
    expect_true(!reach_host_surface_presented(stage),
                "a fully closed Stage stops forcing the bars shown");

    reach_host_destroy_registered_features(host);
}

static reach_screen_hotspot_callback bar_hotspot_callback;
static void *bar_hotspot_user;
static int bar_hotspot_tokens[REACH_HOST_SURFACE_CAPACITY];
static size_t bar_hotspot_created;

static reach_result fake_hotspot_noop(reach_screen_hotspot *hotspot)
{
    (void)hotspot;
    return REACH_OK;
}

static reach_result fake_hotspot_set_bounds(reach_screen_hotspot *hotspot, reach_rect_f32 bounds)
{
    (void)hotspot;
    (void)bounds;
    return REACH_OK;
}

static reach_result fake_hotspot_set_callback(reach_screen_hotspot *hotspot,
                                              reach_screen_hotspot_callback callback, void *user)
{
    if (callback == nullptr)
    {
        bar_hotspot_callback = nullptr;
        bar_hotspot_user = nullptr;
        return REACH_OK;
    }
    reach_host_edge_reveal_runtime *runtime = static_cast<reach_host_edge_reveal_runtime *>(user);
    if (runtime->owner->definition->key == &reach_surface_key_for<reach_top_bar>())
    {
        bar_hotspot_callback = callback;
        bar_hotspot_user = user;
    }
    (void)hotspot;
    return REACH_OK;
}

static reach_result fake_hotspot_create(void *factory, reach_screen_hotspot_port *out_port)
{
    (void)factory;
    *out_port = reach_test_stub_screen_hotspot_port();
    out_port->hotspot =
        reinterpret_cast<reach_screen_hotspot *>(&bar_hotspot_tokens[bar_hotspot_created++]);
    out_port->ops.set_bounds = fake_hotspot_set_bounds;
    out_port->ops.show = fake_hotspot_noop;
    out_port->ops.hide = fake_hotspot_noop;
    out_port->ops.set_callback = fake_hotspot_set_callback;
    return REACH_OK;
}

static reach_result fake_trespassing_outer_bounds(const reach_window_manager *manager,
                                                  reach_window_id window, reach_rect_f32 *out)
{
    (void)manager;
    (void)window;
    *out = {100.0f, 0.0f, 800.0f, 600.0f};
    return REACH_OK;
}

typedef struct bar_enter_fixture
{
    reach_host *host;
    reach_window_tracking *windows;
    reach_app_control *apps;
    reach_top_bar *top_bar;
} bar_enter_fixture;

static void bar_enter_reconcile(bar_enter_fixture *fixture)
{
    reach_feature_surface_geometry geometry = {};
    (void)reach_host_reconcile_bar_visibility(
        fixture->host, reach_host_find_surface<reach_top_bar>(fixture->host),
        {100.0f, 0.0f, 800.0f, 40.0f}, {0.0f, 0.0f, 1000.0f, 800.0f}, &geometry);
}

static int32_t bar_enter_hidden(const bar_enter_fixture *fixture)
{
    return reach_top_bar_state_ptr(fixture->top_bar)->visibility.target_hidden;
}

static void bar_enter_setup_with_port(bar_enter_fixture *fixture, reach_window_manager_port port)
{
    reach_host *host = fixture->host;
    bar_hotspot_created = 0;
    bar_hotspot_callback = nullptr;
    bar_hotspot_user = nullptr;
    init_host_registry(host);
    const auto top_bar_id = reach_host_find_surface<reach_top_bar>(host);
    host->screen_hotspots = reach_test_stub_screen_hotspot_factory_port();
    host->screen_hotspots.ops.create = fake_hotspot_create;
    expect_true(reach_host_create_registered_features(host) == REACH_OK,
                "registered top bar is available for the dropped-enter scenario");
    expect_true(reach_host_create_edge_reveals(host) == REACH_OK,
                "edge reveal hotspots are created for the dropped-enter scenario");
    reach_host_init_layout(host);
    expect_true(reach_host_start_edge_reveals(host) == REACH_OK,
                "edge reveal callbacks are installed for the dropped-enter scenario");
    host->layout_dpi_scale = 1.0f;
    host->input_source = reach_test_stub_input_source_port();
    host->input_source.ops.get_pointer_position = fake_get_pointer_position;

    observed_foreground_window = 126;
    foreground_window_available = 1;
    expect_true(reach_window_tracking_create(port, &fixture->windows) == REACH_OK,
                "window tracking is available for the dropped-enter scenario");
    (void)reach_window_tracking_refresh(fixture->windows, nullptr);
    expect_true(reach_app_control_create({}, {}, {}, port, nullptr, nullptr, &fixture->apps) ==
                    REACH_OK,
                "app control is available for the dropped-enter scenario");

    fixture->top_bar = reach_host_feature_capsule<reach_top_bar>(host, top_bar_id);
    reach_top_bar_attach_services(fixture->top_bar, nullptr, nullptr, fixture->windows, nullptr,
                                  nullptr, nullptr);
    reach_top_bar_attach_app_control(fixture->top_bar, fixture->apps);
    host->feature_runtimes[top_bar_id].bar_auto_hide_active = 1;

    observed_pointer = {500, 400};
    bar_enter_reconcile(fixture);
    expect_true(bar_enter_hidden(fixture), "the bar settles hidden while the pointer is away");
    expect_true(bar_hotspot_callback != nullptr, "the top bar hotspot callback was captured");
}

static void bar_enter_setup(bar_enter_fixture *fixture)
{
    reach_window_manager_port port = reach_test_stub_window_manager_port();
    port.ops.window_count = fake_foreground_window_count;
    port.ops.window_at = fake_foreground_window_at;
    port.ops.outer_bounds = fake_trespassing_outer_bounds;
    bar_enter_setup_with_port(fixture, port);
}

static void bar_enter_teardown(bar_enter_fixture *fixture)
{
    reach_host_destroy_edge_reveals(fixture->host);
    reach_host_destroy_registered_features(fixture->host);
    reach_app_control_destroy(fixture->apps);
    reach_window_tracking_destroy(fixture->windows);
    foreground_window_available = 0;
}

static void bar_enter_fire(reach_screen_hotspot_event event)
{
    bar_hotspot_callback(bar_hotspot_user, event);
}

static void test_dropped_bar_enter_reveals_after_manipulation_clears(void)
{
    bar_enter_fixture fixture = {&bar_enter_host};
    bar_enter_setup(&fixture);
    reach_host *host = fixture.host;

    observed_pointer = {500, 0};
    host->window_manipulation.relevant = 1;
    bar_enter_fire(REACH_SCREEN_HOTSPOT_ENTER);
    host->window_manipulation.relevant = 0;
    bar_enter_reconcile(&fixture);
    expect_true(!bar_enter_hidden(&fixture),
                "an enter dropped during manipulation reveals the bar once it clears");

    bar_enter_teardown(&fixture);
}

static void test_dropped_bar_enter_is_discarded_by_leave_or_committed_hide(void)
{
    bar_enter_fixture fixture = {&bar_enter_host};
    bar_enter_setup(&fixture);
    reach_host *host = fixture.host;

    observed_pointer = {500, 0};
    host->window_manipulation.relevant = 1;
    bar_enter_fire(REACH_SCREEN_HOTSPOT_ENTER);
    bar_enter_fire(REACH_SCREEN_HOTSPOT_LEAVE);
    host->window_manipulation.relevant = 0;
    bar_enter_reconcile(&fixture);
    expect_true(bar_enter_hidden(&fixture), "a leave discards a dropped enter");

    host->window_manipulation.relevant = 1;
    bar_enter_fire(REACH_SCREEN_HOTSPOT_ENTER);
    bar_enter_reconcile(&fixture);
    host->window_manipulation.relevant = 0;
    bar_enter_reconcile(&fixture);
    expect_true(bar_enter_hidden(&fixture), "a committed hide discards a dropped enter");

    bar_enter_teardown(&fixture);
}

static void bar_enter_frame_surface(bar_enter_fixture *fixture)
{
    reach_host_frame_context frame = {};
    frame.monitor_bounds = {0.0f, 0.0f, 1000.0f, 800.0f};
    expect_true(
        reach_host_frame_registered_surface(
            fixture->host,
            &fixture->host->feature_runtimes[reach_host_find_surface<reach_top_bar>(fixture->host)],
            &frame) == REACH_OK,
        "the top bar frames");
}

static void bar_enter_settle(bar_enter_fixture *fixture)
{
    for (int32_t step = 0; step < 8; ++step)
    {
        reach_test_motion_clock_advance(0.5);
        bar_enter_frame_surface(fixture);
    }
    fixture->host->dirty = {};
    fixture->host->feature_runtimes[reach_host_find_surface<reach_top_bar>(fixture->host)]
        .surface->dirty_flags = 0;
}

static void test_bar_visibility_request_reconciles_idle_top_bar(void)
{
    bar_enter_fixture fixture = {&bar_enter_host};
    bar_enter_setup(&fixture);
    reach_host *host = fixture.host;
    reach_feature_runtime *top_bar =
        &host->feature_runtimes[reach_host_find_surface<reach_top_bar>(host)];
    top_bar->surface->window = reach_test_stub_platform_window_port();
    top_bar->surface->window.window = reinterpret_cast<reach_platform_window *>(9);
    top_bar->surface->window.ops.set_bounds = fake_set_bounds;
    top_bar->surface->window.ops.native_id = fake_window_id;
    top_bar->surface->renderer = reach_test_stub_render_backend_port();
    top_bar->surface->renderer.backend = reinterpret_cast<reach_render_backend *>(1);
    top_bar->surface->renderer.ops.begin_frame = fake_begin_frame;
    top_bar->surface->renderer.ops.end_frame = fake_end_frame;
    top_bar->surface->renderer.ops.execute = fake_execute;
    host->has_layout = 1;

    observed_pointer = {500, 400};
    top_bar->surface->dirty_flags = 1;
    bar_enter_settle(&fixture);
    expect_true(top_bar->bar_auto_hide_active, "the dynamic top bar keeps auto hide active");
    expect_true(bar_enter_hidden(&fixture), "the bar settles hidden while the pointer is away");

    observed_pointer = {500, 0};
    bar_enter_fire(REACH_SCREEN_HOTSPOT_ENTER);
    expect_true(top_bar->surface->dirty_flags == 0, "the idle top bar has no pending redraw");
    bar_enter_frame_surface(&fixture);
    expect_true(!bar_enter_hidden(&fixture), "an enter reveals the idle top bar on the next frame");

    bar_enter_reconcile(&fixture);
    bar_enter_settle(&fixture);
    expect_true(!bar_enter_hidden(&fixture), "the bar rests revealed while the pointer is on it");
    observed_pointer = {500, 400};
    reach_host_request_bar_visibility_update(host);
    bar_enter_frame_surface(&fixture);
    expect_true(bar_enter_hidden(&fixture), "a leave hides the idle top bar on the next frame");

    bar_enter_teardown(&fixture);
}

static reach_window_placement bar_push_moves[64];
static size_t bar_push_move_count;

static reach_result fake_maximized_window_at(const reach_window_manager *manager, size_t index,
                                             reach_window_snapshot *out_window)
{
    reach_result result = fake_foreground_window_at(manager, index, out_window);
    if (result == REACH_OK)
    {
        out_window->maximized = 1;
    }
    return result;
}

static reach_result fake_maximized_frame_bounds(const reach_window_manager *manager,
                                                reach_window_id window, reach_rect_f32 *out)
{
    (void)manager;
    (void)window;
    *out = {0.0f, 0.0f, 1000.0f, 800.0f};
    return REACH_OK;
}

static reach_result fake_record_stream_windows(reach_window_manager *manager,
                                               const reach_window_placement *windows, size_t count)
{
    (void)manager;
    for (size_t index = 0; index < count; ++index)
    {
        if (bar_push_move_count < sizeof(bar_push_moves) / sizeof(bar_push_moves[0]))
        {
            bar_push_moves[bar_push_move_count++] = windows[index];
        }
    }
    return REACH_OK;
}

static void bar_push_setup(bar_enter_fixture *fixture)
{
    reach_window_manager_port port = reach_test_stub_window_manager_port();
    port.ops.window_count = fake_foreground_window_count;
    port.ops.window_at = fake_maximized_window_at;
    port.ops.outer_bounds = fake_trespassing_outer_bounds;
    port.ops.frame_bounds = fake_maximized_frame_bounds;
    port.ops.stream_windows = fake_record_stream_windows;
    bar_push_move_count = 0;
    bar_enter_setup_with_port(fixture, port);
}

static void bar_push_step(bar_enter_fixture *fixture)
{
    for (int32_t step = 0; step < 8; ++step)
    {
        reach_test_motion_clock_advance(0.5);
        bar_enter_reconcile(fixture);
    }
}

static void bar_push_reveal(bar_enter_fixture *fixture)
{
    observed_pointer = {500, 0};
    bar_enter_fire(REACH_SCREEN_HOTSPOT_ENTER);
    bar_push_step(fixture);
}

static void bar_push_hide(bar_enter_fixture *fixture)
{
    observed_pointer = {500, 400};
    bar_enter_fire(REACH_SCREEN_HOTSPOT_LEAVE);
    bar_push_step(fixture);
}

static void test_top_bar_push_moves_windows_without_overlay(void)
{
    bar_enter_fixture fixture = {&bar_enter_host};
    bar_push_setup(&fixture);
    expect_true(bar_push_move_count == 0, "a hidden pushing bar has not moved any window");

    bar_push_reveal(&fixture);
    expect_true(!bar_enter_hidden(&fixture), "the pushing bar reveals on hover");
    expect_true(bar_push_move_count > 0, "a hover reveal moves the window under the bar");
    expect_true(bar_push_move_count > 0 && bar_push_moves[bar_push_move_count - 1].window == 126 &&
                    bar_push_moves[bar_push_move_count - 1].bounds.y > 0.0f,
                "the pushed window ends below the top edge");

    bar_enter_teardown(&fixture);
}

static void test_top_bar_overlay_never_moves_windows(void)
{
    bar_enter_fixture fixture = {&bar_enter_host};
    bar_push_setup(&fixture);
    expect_true(reach_top_bar_set_overlay(fixture.top_bar, 1) == 1, "overlay is switched on");

    bar_push_reveal(&fixture);
    expect_true(!bar_enter_hidden(&fixture), "the overlay bar reveals on hover");
    expect_true(bar_push_move_count == 0, "an overlay reveal moves no window");

    bar_push_hide(&fixture);
    expect_true(bar_enter_hidden(&fixture), "the overlay bar hides when the pointer leaves");
    expect_true(bar_push_move_count == 0, "an overlay hide moves no window");

    bar_enter_teardown(&fixture);
}

static void test_top_bar_overlay_releases_an_active_push(void)
{
    bar_enter_fixture fixture = {&bar_enter_host};
    bar_push_setup(&fixture);

    bar_push_reveal(&fixture);
    expect_true(bar_push_move_count > 0, "the window is pushed before overlay is switched on");

    bar_push_move_count = 0;
    expect_true(reach_top_bar_set_overlay(fixture.top_bar, 1) == 1, "overlay is switched on");
    expect_true(bar_push_move_count == 1 && bar_push_moves[0].window == 126 &&
                    bar_push_moves[0].bounds.x == 100.0f && bar_push_moves[0].bounds.y == 0.0f,
                "switching overlay on moves the pushed window back to its origin");

    bar_push_move_count = 0;
    bar_push_step(&fixture);
    expect_true(bar_push_move_count == 0, "the revealed overlay bar does not push again");

    bar_enter_teardown(&fixture);
}

static void test_bar_conditions_sync_once_from_host_state(void)
{
    reach_host *host = &bar_conditions_host;
    init_host_registry(host);
    const auto battery_id = reach_host_find_surface<reach_battery>(host);
    expect_true(reach_host_create_registered_features(host) == REACH_OK,
                "registered popup and Stage features are available");
    reach_host_init_layout(host);

    reach_host_sync_bar_layout_conditions(host);
    expect_true(!host->bars_forced_shown && !host->bars_held_open,
                "closed surfaces leave both global bar conditions clear");

    static const uint16_t label[] = {'W', 'i', 'n', 'd', 'o', 'w', 0};
    reach_stage_open_window window = {};
    window.window = 42;
    window.label = label;
    window.frame = {100.0f, 100.0f, 800.0f, 600.0f};
    reach_stage *stage =
        reach_host_feature_capsule<reach_stage>(host, reach_host_find_surface<reach_stage>(host));
    expect_true(reach_stage_open(stage, {0.0f, 0.0f, 1920.0f, 1080.0f}, 1.0f, &window, 1) ==
                    REACH_OK,
                "Stage opens for the forced-bar condition");
    host->dirty = {};
    reach_host_sync_bar_layout_conditions(host);
    expect_true(host->dirty.bar_visibility, "Stage becoming presented requests a bar update");
    host->dirty = {};
    reach_host_sync_bar_layout_conditions(host);
    expect_true(!host->dirty.bar_visibility, "an unchanged condition requests no bar update");
    expect_true(host->bars_forced_shown, "the host-level sync tracks the forced-bar condition");

    reach_battery_open_context battery_context = {};
    battery_context.monitor = {0.0f, 0.0f, 1920.0f, 1080.0f};
    battery_context.dpi_scale = 1.0f;
    reach_battery_open(reach_host_feature_capsule<reach_battery>(host, battery_id),
                       &battery_context);
    reach_host_sync_bar_layout_conditions(host);
    expect_true(host->bars_held_open, "the host-level sync tracks the popup-held condition");

    reach_stage_force_close(stage);
    reach_battery_force_close(reach_host_feature_capsule<reach_battery>(host, battery_id));
    host->dirty = {};
    reach_host_sync_bar_layout_conditions(host);
    expect_true(host->dirty.bar_visibility, "Stage no longer presented requests a bar update");
    expect_true(!host->bars_forced_shown && !host->bars_held_open,
                "one host-level sync clears both global conditions after closure");

    reach_host_destroy_registered_features(host);
}

static void test_switcher_publishes_arranged_surface_geometry(void)
{
    reach_switcher *switcher = nullptr;
    expect_true(reach_switcher_create(&switcher) == REACH_OK, "switcher is created");

    reach_switcher_arrange_context arrange = {};
    arrange.monitor_bounds = {100.0f, 50.0f, 1200.0f, 800.0f};
    arrange.dpi_scale = 1.0f;
    arrange.transition_visible = 1;
    expect_true(reach_switcher_arrange(switcher, &arrange),
                "initial switcher arrangement publishes a layout change");

    reach_feature_surface_geometry geometry = {};
    reach_switcher_capsule_ops()->surface_geometry(switcher, &geometry);
    expect_true(geometry.visible_bounds.width > 0.0f && geometry.visible_bounds.height > 0.0f,
                "switcher publishes non-empty surface geometry");
    expect_true(reach_host_scalar_equal(
                    geometry.visible_bounds.x + geometry.visible_bounds.width * 0.5f, 700.0f),
                "switcher surface geometry is centered on the monitor");

    reach_switcher_destroy(switcher);
}

static reach_host stats_host;

static reach_result fake_stats_measure_text(void *context, const uint16_t *text, float text_size,
                                            int32_t text_weight, float *out_width)
{
    (void)context;
    (void)text_size;
    (void)text_weight;
    float width = 0.0f;
    for (; *text != 0; ++text)
        width += *text == 'M' ? 8.0f : 4.0f;
    *out_width = width;
    return REACH_OK;
}

static void stats_notify(reach_host *host, float cpu, uint64_t received, int32_t valid)
{
    reach_feature_notification notification = {};
    notification.kind = REACH_FEATURE_NOTIFICATION_SYSTEM_STATS_CHANGED;
    notification.system_stats.valid = valid;
    notification.system_stats.cpu_percent = cpu;
    notification.system_stats.memory_percent = 40.0f;
    notification.system_stats.network_received_bytes_per_second = received;
    reach_host_notify_registered_features(host, &notification);
}

static void stats_settle(reach_host *host, reach_top_bar *top_bar)
{
    reach_top_bar_build_context build = {};
    build.theme = reach_theme_for_mode(REACH_THEME_MODE_DARK);
    build.monitor_bounds = {0.0f, 0.0f, 1920.0f, 1080.0f};
    build.dpi_scale = 1.0f;
    build.text_measure = {reinterpret_cast<void *>(1), fake_stats_measure_text};
    reach_top_bar_build_layout(top_bar, &build);
    host->dirty = {};
    host->feature_runtimes[reach_host_find_surface<reach_top_bar>(host)].surface->dirty_flags = 0;
}

static void test_system_stats_change_repaints_without_relayout(void)
{
    reach_host *host = &stats_host;
    init_host_registry(host);
    const auto top_bar_id = reach_host_find_surface<reach_top_bar>(host);
    expect_true(reach_host_create_registered_features(host) == REACH_OK,
                "registered top bar is available for the stats scenario");
    reach_host_init_layout(host);
    reach_feature_runtime *runtime = &host->feature_runtimes[top_bar_id];
    runtime->surface->renderer = reach_test_stub_render_backend_port();
    runtime->surface->renderer.backend = reinterpret_cast<reach_render_backend *>(1);
    runtime->surface->renderer.ops.measure_text = fake_stats_measure_text;
    reach_top_bar *top_bar = reach_host_feature_capsule<reach_top_bar>(host, top_bar_id);
    stats_settle(host, top_bar);

    stats_notify(host, 0.0f, 0, 0);
    expect_true(runtime->surface->dirty_flags == 0 && !host->dirty.layout && !host->dirty.render,
                "an invalid sample leaves the top bar clean");

    stats_notify(host, 50.0f, 0, 1);
    expect_true(runtime->surface->dirty_flags == 1 && host->dirty.layout,
                "the first valid sample relayouts because the stats appear");
    stats_settle(host, top_bar);

    stats_notify(host, 50.0f, 1200, 1);
    expect_true(runtime->surface->dirty_flags == 1 && !host->dirty.layout && !host->dirty.render,
                "a text change inside its slot repaints only the top bar");
    stats_settle(host, top_bar);

    stats_notify(host, 50.0f, 1300, 1);
    expect_true(runtime->surface->dirty_flags == 0 && !host->dirty.layout && !host->dirty.render &&
                    !host->dirty.update_requested,
                "an unchanged formatted text causes no repaint");

    stats_notify(host, 60.0f, 1300, 1);
    expect_true(runtime->surface->dirty_flags == 1 && !host->dirty.layout && !host->dirty.render,
                "another text change inside its slot repaints only the top bar");
    stats_settle(host, top_bar);

    stats_notify(host, 60.0f, UINT64_C(500) * 1024 * 1024, 1);
    expect_true(runtime->surface->dirty_flags == 1 && host->dirty.layout,
                "a text wider than its slot relayouts");
    stats_settle(host, top_bar);

    stats_notify(host, 60.0f, UINT64_C(400) * 1024 * 1024, 1);
    expect_true(runtime->surface->dirty_flags == 1 && !host->dirty.layout && !host->dirty.render,
                "a text of the same width repaints without relayout");
    stats_settle(host, top_bar);

    stats_notify(host, 0.0f, 0, 0);
    expect_true(runtime->surface->dirty_flags == 1 && host->dirty.layout,
                "losing the sample relayouts because the stats disappear");

    reach_host_destroy_registered_features(host);
}

static reach_host tick_scope_host;

static void test_feature_tick_redraw_marks_only_its_own_surface(void)
{
    reach_host *host = &tick_scope_host;
    init_host_registry(host);
    const auto top_bar_id = reach_host_find_surface<reach_top_bar>(host);
    expect_true(reach_host_create_registered_features(host) == REACH_OK,
                "registered features are available to the tick scenario");
    reach_host_init_layout(host);
    reach_feature_runtime *dock =
        &host->feature_runtimes[reach_host_find_surface<reach_dock>(host)];
    reach_feature_runtime *quick_settings =
        &host->feature_runtimes[reach_host_find_surface<reach_quick_settings>(host)];
    host->dirty = {};
    for (size_t index = 0; index < host->surface_count; ++index)
        host->feature_runtimes[index].surface->dirty_flags = 0;

    reach_feature_tick_result tick = {};
    tick.redraw = 1;
    reach_host_apply_feature_tick_result(host, quick_settings, &tick);
    expect_true(quick_settings->surface->dirty_flags == 1 && dock->surface->dirty_flags == 0 &&
                    host->feature_runtimes[top_bar_id].surface->dirty_flags == 0,
                "a ticking capsule redraws only its own surface");
    expect_true(!host->dirty.render && !host->dirty.layout,
                "a tick redraw sets no host-wide dirty state");

    for (size_t index = 0; index < host->surface_count; ++index)
        host->feature_runtimes[index].surface->dirty_flags = 0;
    reach_feature_runtime *tray =
        &host->feature_runtimes[reach_host_find_surface<reach_top_bar_tray_popup>(host)];
    reach_host_apply_feature_tick_result(host, tray, &tick);
    expect_true(tray->surface->dirty_flags == 1 &&
                    host->feature_runtimes[top_bar_id].surface->dirty_flags == 1 &&
                    dock->surface->dirty_flags == 0,
                "a Tray redraw also redraws the Top Bar that shares its capsule");

    tick.relayout = 1;
    reach_host_apply_feature_tick_result(host, quick_settings, &tick);
    expect_true(host->dirty.layout && !host->dirty.render,
                "a tick relayout still relayouts every surface");

    reach_host_destroy_registered_features(host);
}

static void test_close_handoff_readiness_waits_for_observed_restore(void)
{
    expect_true(!reach_close_handoff_ready(0, REACH_OK, 0),
                "a handoff is pending until its activation completes");
    expect_true(!reach_close_handoff_ready(0, REACH_ERROR, 0),
                "a failure result is only meaningful once completed");
    expect_true(reach_close_handoff_ready(1, REACH_ERROR, 1),
                "a failed activation releases the handoff at once");
    expect_true(!reach_close_handoff_ready(1, REACH_OK, 1),
                "a completed activation with a stale minimized snapshot stays held");
    expect_true(reach_close_handoff_ready(1, REACH_OK, 0),
                "a later snapshot with the target restored releases the handoff");
}

static reach_host presentation_render_host;
static int presentation_render_failures;
static size_t presentation_render_count;
static size_t presentation_max_groups;

static int32_t presentation_root_compiles(const reach_render_command_buffer *commands,
                                          double now_seconds)
{
    const reach_motion *motions[] = {&commands->presentation.opacity, &commands->presentation.scale,
                                     &commands->presentation.y, &commands->presentation_center_x,
                                     &commands->presentation_center_y};
    reach_motion_segment segments[REACH_MOTION_MAX_SEGMENTS];
    for (const reach_motion *motion : motions)
    {
        if (motion->generation != 0 && reach_motion_active_at(motion, now_seconds) &&
            reach_motion_compile_at(motion, now_seconds, segments) == 0)
            return 0;
    }
    return 1;
}

static reach_result validating_execute(reach_render_backend *backend,
                                       const reach_render_command_buffer *commands)
{
    (void)backend;
    ++presentation_render_count;
    if (commands != nullptr && commands->group_count > presentation_max_groups)
        presentation_max_groups = commands->group_count;
    if (commands == nullptr || commands->group_count > REACH_MAX_RENDER_GROUPS ||
        commands->count > REACH_MAX_RENDER_COMMANDS ||
        reach_render_command_buffer_validate_groups(commands) != REACH_OK ||
        !commands->has_presentation || commands->presentation_center_x.generation == 0 ||
        commands->presentation_center_y.generation == 0 ||
        !presentation_root_compiles(commands, reach_motion_now_seconds()))
        ++presentation_render_failures;
    return REACH_OK;
}

static void render_presented_surface(reach_host *host, reach_surface_id id,
                                     reach_feature_surface_context ctx, const char *label)
{
    reach_feature_runtime *runtime = &host->feature_runtimes[id];
    const reach_feature_definition *definition = runtime->definition;
    (void)definition->surface_ops->arrange(runtime->capsule, &ctx);
    reach_feature_surface_geometry geometry = {};
    definition->capsule_ops->surface_geometry(runtime->capsule, &geometry);
    expect_true(geometry.presentation.retained && geometry.visible_bounds.width > 0.0f &&
                    geometry.visible_bounds.height > 0.0f,
                label);
    reach_rect_f32 translation = geometry.presentation.translation_bounds;
    float max_scale = geometry.presentation.max_scale;
    reach_host_surface_presentation_extent(&geometry.presentation.group, &translation, &max_scale);
    reach_host_surface_presentation_frame frame = reach_host_surface_presentation_frame_compute(
        geometry.visible_bounds, geometry.envelope_bounds, reach_host_surface_shadow_pad(host, id),
        translation, max_scale);
    ctx.visible_bounds = geometry.visible_bounds;
    ctx.content_rect = frame.content_rect;
    ctx.render_transform = frame.render_transform;
    ctx.content_transform_active = 1;
    ctx.retained_supported = 1;

    reach_render_command_buffer_storage storage;
    reach_render_command_buffer *commands = storage.get();
    reach_render_command_buffer_clear(commands);
    reach_result result =
        definition->surface_ops->append_render_commands(runtime->capsule, &ctx, commands);
    expect_true(result == REACH_OK, label);
    commands->has_presentation = 1;
    commands->presentation = geometry.presentation.group;
    reach_render_command_buffer_set_content_transform(commands, ctx.content_rect,
                                                      ctx.render_transform);
    commands->presentation.bounds = commands->content_rect;
    commands->presentation_center_x =
        reach_motion_affine(&geometry.presentation.center_x, ctx.render_transform.scale_x,
                            ctx.render_transform.offset_x);
    commands->presentation_center_y =
        reach_motion_affine(&geometry.presentation.center_y, ctx.render_transform.scale_y,
                            ctx.render_transform.offset_y);

    int before = presentation_render_failures;
    if (definition->surface.popup_chrome)
    {
        reach_surface_runtime surface = {};
        surface.renderer = reach_test_stub_render_backend_port();
        surface.renderer.backend = reinterpret_cast<reach_render_backend *>(1);
        surface.renderer.ops.begin_frame = fake_begin_frame;
        surface.renderer.ops.end_frame = fake_end_frame;
        surface.renderer.ops.execute = validating_execute;
        result =
            reach_host_render_popup_surface(host, id, &surface, geometry.visible_bounds,
                                            geometry.notch_anchor_x, geometry.notch_side, commands);
    }
    else
    {
        result = validating_execute(nullptr, commands);
    }
    expect_true(result == REACH_OK && presentation_render_failures == before, label);
}

static void tick_presented_surface(reach_host *host, reach_surface_id id, double seconds)
{
    reach_test_motion_clock_advance(seconds);
    reach_feature_runtime *runtime = &host->feature_runtimes[id];
    reach_feature_tick_result tick = {};
    runtime->definition->capsule_ops->tick(runtime->capsule, seconds, &tick);
}

template <typename Open, typename Close>
static void render_presentation_phases(reach_host *host, reach_surface_id id,
                                       const reach_feature_surface_context &ctx, Open open,
                                       Close close, const char *label)
{
    open();
    render_presented_surface(host, id, ctx, label);
    tick_presented_surface(host, id, 0.05);
    render_presented_surface(host, id, ctx, label);
    close();
    tick_presented_surface(host, id, 0.04);
    render_presented_surface(host, id, ctx, label);
    open();
    render_presented_surface(host, id, ctx, label);
    tick_presented_surface(host, id, 0.6);
    render_presented_surface(host, id, ctx, label);
    close();
    render_presented_surface(host, id, ctx, label);
    tick_presented_surface(host, id, 0.6);
    tick_presented_surface(host, id, 0.6);
}

static size_t fake_switcher_window_count(const reach_window_manager *manager)
{
    (void)manager;
    return REACH_MAX_OPEN_WINDOWS;
}

static reach_result fake_switcher_window_at(const reach_window_manager *manager, size_t index,
                                            reach_window_snapshot *out_window)
{
    (void)manager;
    if (index >= REACH_MAX_OPEN_WINDOWS || out_window == nullptr)
        return REACH_ERROR;
    *out_window = {};
    out_window->id = 5000 + index;
    out_window->visible = 1;
    for (size_t at = 0; at < 48; ++at)
        out_window->title[at] = (uint16_t)('a' + (index + at) % 26);
    return REACH_OK;
}

struct presentation_contexts
{
    reach_feature_surface_context base;
    reach_feature_surface_context top;
    reach_feature_surface_context dock;
};

static presentation_contexts make_presentation_contexts(float dpi, reach_rect_f32 monitor)
{
    presentation_contexts contexts = {};
    reach_feature_surface_context &base = contexts.base;
    base.theme = reach_theme_for_mode(REACH_THEME_MODE_DARK);
    base.monitor_bounds = monitor;
    base.available_bounds = monitor;
    base.dpi_scale = dpi;
    base.icon_size_px = (int32_t)(32.0f * dpi);
    base.text_measure = {reinterpret_cast<void *>(1), fake_stats_measure_text};
    base.transition_visible = 1;
    base.bounds_valid = 1;

    reach_feature_surface_context &top = contexts.top;
    top = base;
    top.anchor_valid = 1;
    top.anchor_button = {monitor.x + monitor.width - 48.0f * dpi, monitor.y + 4.0f * dpi,
                         32.0f * dpi, 24.0f * dpi};
    top.anchor_bar_edge_y = monitor.y + 32.0f * dpi;
    top.anchor_bar_height = 32.0f * dpi;
    top.anchor_direction = REACH_POPUP_DROP_DOWN;

    reach_feature_surface_context &dock = contexts.dock;
    dock = base;
    dock.anchor_valid = 1;
    dock.anchor_bounds = {monitor.x + monitor.width * 0.25f,
                          monitor.y + monitor.height - 64.0f * dpi, monitor.width * 0.5f,
                          56.0f * dpi};
    dock.anchor_button = {monitor.x + 8.0f * dpi, dock.anchor_bounds.y + 8.0f * dpi, 40.0f * dpi,
                          40.0f * dpi};
    dock.anchor_bar_edge_y = dock.anchor_bounds.y;
    dock.anchor_bar_height = 56.0f * dpi;
    dock.anchor_direction = REACH_POPUP_DROP_UP;
    return contexts;
}

static void test_shared_presentations_render_worst_case(void)
{
    reach_host *host = &presentation_render_host;
    presentation_render_count = 0;
    init_host_registry(host);
    const auto quick_settings_id = reach_host_find_surface<reach_quick_settings>(host);
    const auto battery_id = reach_host_find_surface<reach_battery>(host);
    const auto tray_id = reach_host_find_surface<reach_top_bar_tray_popup>(host);
    const auto context_menu_id = reach_host_find_surface<reach_context_menu>(host);
    const auto launcher_id = reach_host_find_surface<reach_launcher>(host);
    const auto clipboard_id = reach_host_find_surface<reach_clipboard_feature>(host);
    const auto system_hud_id = reach_host_find_surface<reach_system_hud>(host);
    const auto switcher_id = reach_host_find_surface<reach_switcher>(host);
    expect_true(reach_host_create_registered_features(host) == REACH_OK,
                "registered presentation consumers are available");
    reach_host_init_layout(host);

    reach_quick_settings *quick_settings =
        reach_host_feature_capsule<reach_quick_settings>(host, quick_settings_id);
    reach_audio_volume_session_list sessions = {};
    sessions.count = REACH_AUDIO_VOLUME_MAX_SESSIONS;
    for (size_t index = 0; index < sessions.count; ++index)
    {
        sessions.sessions[index].level = 0.5f;
        sessions.sessions[index].process_id = (uint32_t)(1000 + index);
        sessions.sessions[index].icon_id = (uint64_t)(9000 + index);
        for (size_t at = 0; at < 40; ++at)
            sessions.sessions[index].label[at] = (uint16_t)('A' + (index + at) % 26);
        sessions.sessions[index].session_instance_id[0] = (uint16_t)('a' + index % 26);
        sessions.sessions[index].session_instance_id[1] = (uint16_t)('a' + index / 26);
    }
    reach_quick_settings_apply_sessions(quick_settings, &sessions);

    reach_battery *battery = reach_host_feature_capsule<reach_battery>(host, battery_id);
    reach_top_bar *top_bar = reach_host_feature_capsule<reach_top_bar>(host, tray_id);
    reach_context_menu *menu =
        reach_host_feature_capsule<reach_context_menu>(host, context_menu_id);
    reach_launcher *launcher = reach_host_feature_capsule<reach_launcher>(host, launcher_id);
    reach_clipboard_feature *clipboard =
        reach_host_feature_capsule<reach_clipboard_feature>(host, clipboard_id);
    reach_system_hud *hud = reach_host_feature_capsule<reach_system_hud>(host, system_hud_id);

    reach_window_manager_port switcher_port = reach_test_stub_window_manager_port();
    switcher_port.ops.window_count = fake_switcher_window_count;
    switcher_port.ops.window_at = fake_switcher_window_at;
    switcher_port.ops.frame_bounds = fake_preview_frame_bounds;
    reach_window_tracking *switcher_windows = nullptr;
    expect_true(reach_window_tracking_create(switcher_port, &switcher_windows) == REACH_OK,
                "Switcher has the maximum window count");
    (void)reach_window_tracking_refresh(switcher_windows, nullptr);
    reach_switcher *switcher = reach_host_feature_capsule<reach_switcher>(host, switcher_id);
    reach_switcher_attach_services(switcher, nullptr, switcher_windows);
    const reach_feature_capsule_ops *switcher_ops =
        host->feature_runtimes[switcher_id].definition->capsule_ops;
    auto switch_event = [&](reach_ui_event_type type)
    {
        reach_ui_event event = {};
        event.type = type;
        reach_capsule_event_result result = {};
        switcher_ops->handle_event(switcher, &event, &result);
    };

    uint32_t power_commands[REACH_CONTEXT_MENU_MAX_ITEMS] = {};
    uint32_t power_icons[REACH_CONTEXT_MENU_MAX_ITEMS] = {};
    size_t power_count = 0;
    reach_context_menu_build_power_commands(power_commands, power_icons, &power_count);
    uint32_t item_commands[REACH_CONTEXT_MENU_MAX_ITEMS] = {};
    for (size_t index = 0; index < REACH_CONTEXT_MENU_MAX_ITEMS; ++index)
        item_commands[index] = power_commands[index % (power_count > 0 ? power_count : 1)];
    reach_menu_request request = {};
    request.command_count = REACH_CONTEXT_MENU_MAX_ITEMS;
    static const uint16_t app_name[] = {'A', 'n', ' ', 'e', 'x', 't', 'r', 'e', 'm', 'e', 'l',
                                        'y', ' ', 'l', 'o', 'n', 'g', ' ', 'a', 'p', 'p', 0};

    const float dpis[] = {1.0f, 1.25f, 1.5f, 2.0f};
    const reach_rect_f32 monitors[] = {{0.0f, 0.0f, 3840.0f, 2160.0f},
                                       {-1920.0f, 0.0f, 1920.0f, 1080.0f},
                                       {0.0f, 0.0f, 360.0f, 280.0f}};
    for (float dpi : dpis)
    {
        for (reach_rect_f32 monitor : monitors)
        {
            host->layout_dpi_scale = dpi;
            presentation_contexts contexts = make_presentation_contexts(dpi, monitor);
            const reach_feature_surface_context &base = contexts.base;
            const reach_feature_surface_context &top = contexts.top;
            const reach_feature_surface_context &dock = contexts.dock;

            for (const reach_feature_surface_context *anchor : {&top, &dock})
            {
                render_presentation_phases(
                    host, quick_settings_id, *anchor,
                    [&] { (void)reach_quick_settings_set_open(quick_settings, 1); },
                    [&] { (void)reach_quick_settings_set_open(quick_settings, 0); },
                    "Quick Settings renders every presentation phase");
                render_presentation_phases(
                    host, battery_id, *anchor, [&] { (void)reach_battery_set_open(battery, 1); },
                    [&] { (void)reach_battery_set_open(battery, 0); },
                    "Battery renders every presentation phase");
                render_presentation_phases(
                    host, tray_id, *anchor,
                    [&] { (void)reach_top_bar_set_tray_popup_open(top_bar, 1); },
                    [&] { (void)reach_top_bar_set_tray_popup_open(top_bar, 0); },
                    "the tray popup renders every presentation phase");
                reach_context_menu_open_context open = {};
                open.monitor = monitor;
                open.dpi_scale = dpi;
                open.anchor_button = anchor->anchor_button;
                open.bar_edge_y = anchor->anchor_bar_edge_y;
                open.drop_direction = anchor->anchor_direction;
                open.anchored = 1;
                open.item_commands = item_commands;
                open.item_count = REACH_CONTEXT_MENU_MAX_ITEMS;
                open.request = &request;
                render_presentation_phases(
                    host, context_menu_id, *anchor,
                    [&] { reach_context_menu_open_for_item(menu, 0, &open); },
                    [&] { (void)reach_context_menu_set_open(menu, 0); },
                    "the context menu renders every presentation phase");
            }
            render_presentation_phases(
                host, launcher_id, base, [&] { (void)reach_launcher_set_open(launcher, 1); },
                [&] { (void)reach_launcher_set_open(launcher, 0); },
                "Launcher renders every presentation phase");
            render_presentation_phases(
                host, clipboard_id, base, [&] { (void)reach_clipboard_set_open(clipboard, 1); },
                [&] { (void)reach_clipboard_set_open(clipboard, 0); },
                "Clipboard renders every presentation phase");
            render_presentation_phases(
                host, system_hud_id, dock,
                [&] { reach_system_hud_show_app_removed(hud, app_name); },
                [&] { tick_presented_surface(host, system_hud_id, 2.9); },
                "System HUD renders every presentation phase");
            render_presentation_phases(
                host, switcher_id, base, [&] { switch_event(REACH_UI_EVENT_APP_SWITCH_BEGIN); },
                [&] { switch_event(REACH_UI_EVENT_APP_SWITCH_CANCEL); },
                "Switcher renders every presentation phase");
        }
    }
    expect_true(presentation_render_count == 4 * 3 * 12 * 6,
                "every consumer renders every phase at every DPI and monitor width");
    reach_host_destroy_registered_features(host);
    reach_window_tracking_destroy(switcher_windows);
}

static reach_result fake_tray_refresh(reach_tray_provider *provider)
{
    (void)provider;
    return REACH_OK;
}

static int32_t fake_tray_needs_refresh(const reach_tray_provider *provider)
{
    (void)provider;
    return 0;
}

static const size_t TEST_FULL_TRAY_ITEM_COUNT = 64;

static size_t fake_tray_item_count(const reach_tray_provider *provider)
{
    (void)provider;
    return TEST_FULL_TRAY_ITEM_COUNT;
}

static reach_result fake_tray_item_at(const reach_tray_provider *provider, size_t index,
                                      reach_tray_item *out_item)
{
    (void)provider;
    if (index >= TEST_FULL_TRAY_ITEM_COUNT || out_item == nullptr)
        return REACH_ERROR;
    *out_item = {};
    out_item->id = (uint32_t)(100 + index);
    out_item->icon_id = index % 3 == 0 ? 0 : (uint64_t)(7000 + index);
    for (size_t at = 0; at < 100; ++at)
        out_item->title[at] = (uint16_t)('A' + (index + at) % 26);
    return REACH_OK;
}

static reach_result fake_tray_activate(reach_tray_provider *provider, uint32_t item_id,
                                       reach_tray_action action)
{
    (void)provider;
    (void)item_id;
    (void)action;
    return REACH_OK;
}

static int32_t fake_tray_take_retired(reach_tray_provider *provider, uint64_t *out_icon_id)
{
    (void)provider;
    (void)out_icon_id;
    return 0;
}

static void fake_tray_release_retired(reach_tray_provider *provider, uint64_t icon_id)
{
    (void)provider;
    (void)icon_id;
}

static void fake_tray_destroy(reach_tray_provider *provider)
{
    (void)provider;
}

static reach_tray_provider_port fake_full_tray_port(void)
{
    reach_tray_provider_port port = reach_test_stub_tray_provider_port();
    port.provider = reinterpret_cast<reach_tray_provider *>(1);
    port.ops.refresh = fake_tray_refresh;
    port.ops.needs_refresh = fake_tray_needs_refresh;
    port.ops.item_count = fake_tray_item_count;
    port.ops.item_at = fake_tray_item_at;
    port.ops.activate = fake_tray_activate;
    port.ops.take_retired_icon = fake_tray_take_retired;
    port.ops.release_retired_icon = fake_tray_release_retired;
    port.ops.destroy = fake_tray_destroy;
    return port;
}

static size_t fake_dock_window_count(const reach_window_manager *manager)
{
    (void)manager;
    return REACH_MAX_DOCK_RUNNING_APPS;
}

static reach_result fake_dock_window_at(const reach_window_manager *manager, size_t index,
                                        reach_window_snapshot *out_window)
{
    (void)manager;
    if (index >= REACH_MAX_DOCK_RUNNING_APPS || out_window == nullptr)
        return REACH_ERROR;
    *out_window = {};
    out_window->id = 9000 + index;
    out_window->visible = 1;
    char path[64] = {};
    snprintf(path, sizeof(path), "C:\\running\\app_%zu.exe", index);
    uint16_t runtime_path[260] = {};
    reach_copy_ascii_to_utf16(runtime_path, 260, path);
    reach_application_identity_add_runtime_path(&out_window->identity, runtime_path);
    reach_copy_ascii_to_utf16(out_window->title, 260, "window");
    return REACH_OK;
}

static void render_flat_surface(reach_host *host, reach_surface_id id,
                                reach_feature_surface_context ctx, const char *label)
{
    reach_feature_runtime *runtime = &host->feature_runtimes[id];
    const reach_feature_definition *definition = runtime->definition;
    (void)definition->surface_ops->arrange(runtime->capsule, &ctx);
    reach_feature_surface_geometry geometry = {};
    definition->capsule_ops->surface_geometry(runtime->capsule, &geometry);
    ctx.visible_bounds = geometry.visible_bounds;
    ctx.render_bounds = {0.0f, 0.0f, geometry.visible_bounds.width, geometry.visible_bounds.height};
    ctx.retained_supported = 1;

    reach_render_command_buffer_storage storage;
    reach_render_command_buffer *commands = storage.get();
    reach_render_command_buffer_clear(commands);
    reach_result result =
        definition->surface_ops->append_render_commands(runtime->capsule, &ctx, commands);
    expect_true(result == REACH_OK, label);
    expect_true(commands->group_count <= REACH_MAX_RENDER_GROUPS &&
                    commands->count <= REACH_MAX_RENDER_COMMANDS &&
                    reach_render_command_buffer_validate_groups(commands) == REACH_OK,
                label);
}

static reach_pointer_event make_pointer_event(reach_pointer_event_kind kind,
                                              reach_pointer_coordinate_space space, float x,
                                              float y)
{
    reach_pointer_event event = {};
    event.kind = kind;
    event.coordinate_space = space;
    event.x = (int32_t)x;
    event.y = (int32_t)y;
    event.button = REACH_POINTER_BUTTON_PRIMARY;
    event.surface_relation = REACH_POINTER_SURFACE_INSIDE;
    return event;
}

static void send_pointer(const reach_feature_capsule_ops *ops, void *capsule,
                         const reach_pointer_event &event)
{
    reach_capsule_pointer_result result = {};
    ops->handle_pointer(capsule, &event, &result);
}

static size_t find_press_targets(const reach_feature_capsule_ops *ops, void *capsule,
                                 reach_rect_f32 area, reach_pointer_coordinate_space space,
                                 float step, reach_pointer_event *out, size_t max)
{
    size_t found = 0;
    for (float y = ceilf(area.y); y <= area.y + area.height; y += step)
    {
        for (float x = ceilf(area.x); x <= area.x + area.width; x += step)
        {
            reach_pointer_event down = make_pointer_event(REACH_POINTER_EVENT_DOWN, space, x, y);
            send_pointer(ops, capsule, down);
            if (!ops->pointer_sequence_active(capsule))
                continue;
            send_pointer(ops, capsule, make_pointer_event(REACH_POINTER_EVENT_CANCEL, space, x, y));
            int32_t distinct = 1;
            for (size_t index = 0; index < found; ++index)
            {
                if (fabsf((float)out[index].x - x) < step * 4.0f &&
                    fabsf((float)out[index].y - y) < step * 4.0f)
                    distinct = 0;
            }
            if (distinct)
            {
                out[found++] = down;
                if (found == max)
                    return found;
            }
        }
    }
    return found;
}

template <typename Render, typename Tick>
static void render_press_cycles(const reach_feature_capsule_ops *ops, void *capsule,
                                reach_pointer_coordinate_space space,
                                const reach_pointer_event &down, Render render, Tick tick)
{
    reach_pointer_event away =
        make_pointer_event(REACH_POINTER_EVENT_MOVE, space, -100000.0f, -100000.0f);
    reach_pointer_event release = away;
    release.kind = REACH_POINTER_EVENT_UP;

    send_pointer(ops, capsule, down);
    render();
    tick(0.03);
    render();
    send_pointer(ops, capsule, away);
    render();
    for (double seconds : {0.02, 0.03, 0.05, 0.08, 0.15, 0.5})
    {
        tick(seconds);
        render();
    }
    send_pointer(ops, capsule, release);
    tick(0.6);

    send_pointer(ops, capsule, down);
    tick(0.05);
    render();
    send_pointer(ops, capsule, release);
    render();
    tick(0.04);
    render();
    send_pointer(ops, capsule, down);
    render();
    tick(0.02);
    render();
    send_pointer(ops, capsule, release);
    render();
    for (double seconds : {0.03, 0.06, 0.12, 0.5})
    {
        tick(seconds);
        render();
    }
}

template <typename Open, typename Render>
static void render_pressed_surface(reach_host *host, reach_surface_id id, Open open, Render render,
                                   float step, const char *label, int32_t require_targets = 1)
{
    reach_feature_runtime *runtime = &host->feature_runtimes[id];
    const reach_feature_capsule_ops *ops = runtime->definition->capsule_ops;
    open();
    tick_presented_surface(host, id, 0.6);
    render();
    reach_feature_surface_geometry geometry = {};
    ops->surface_geometry(runtime->capsule, &geometry);
    int32_t local = runtime->definition->surface.cls == REACH_SURFACE_CLASS_POPUP;
    reach_pointer_coordinate_space space =
        local ? REACH_POINTER_COORDINATE_SURFACE_LOCAL : REACH_POINTER_COORDINATE_SCREEN;
    reach_rect_f32 area = local ? reach_rect_f32{0.0f, 0.0f, geometry.visible_bounds.width,
                                                 geometry.visible_bounds.height}
                                : geometry.visible_bounds;
    reach_pointer_event targets[3] = {};
    size_t count = find_press_targets(ops, runtime->capsule, area, space, step, targets, 3);
    expect_true(count > 0 || !require_targets, label);
    for (size_t index = 0; index < count; ++index)
    {
        render_press_cycles(ops, runtime->capsule, space, targets[index], render,
                            [&](double seconds) { tick_presented_surface(host, id, seconds); });
    }
}

static void test_max_items_and_pressed_states_render_worst_case(void)
{
    reach_host *host = &presentation_render_host;
    presentation_render_count = 0;
    presentation_render_failures = 0;
    init_host_registry(host);
    const auto tray_id = reach_host_find_surface<reach_top_bar_tray_popup>(host);
    const auto clipboard_id = reach_host_find_surface<reach_clipboard_feature>(host);
    const auto launcher_id = reach_host_find_surface<reach_launcher>(host);
    const auto dock_id = reach_host_find_surface<reach_dock>(host);
    const auto quick_settings_id = reach_host_find_surface<reach_quick_settings>(host);
    const auto battery_id = reach_host_find_surface<reach_battery>(host);
    const auto top_bar_id = reach_host_find_surface<reach_top_bar>(host);
    expect_true(reach_host_create_registered_features(host) == REACH_OK,
                "registered presentation consumers are available for the maximum-item scenario");
    reach_host_init_layout(host);

    reach_tray_service *tray_service = nullptr;
    expect_true(reach_tray_service_create(fake_full_tray_port(), &tray_service) == REACH_OK,
                "the maximum tray is available");
    reach_top_bar *top_bar = reach_host_feature_capsule<reach_top_bar>(host, tray_id);
    reach_top_bar_attach_services(top_bar, nullptr, nullptr, nullptr, nullptr, nullptr,
                                  tray_service);
    expect_true(reach_top_bar_refresh_tray(top_bar) == REACH_OK &&
                    reach_top_bar_tray_item_count(top_bar) == TEST_FULL_TRAY_ITEM_COUNT,
                "the tray holds its maximum item count");

    reach_clipboard_feature *clipboard =
        reach_host_feature_capsule<reach_clipboard_feature>(host, clipboard_id);
    for (size_t index = 0; index < REACH_CLIPBOARD_MAX_ITEMS; ++index)
    {
        reach_clipboard_item item = {};
        item.id = (uint64_t)(index + 1);
        item.content_hash = (uint64_t)(index + 1) * 2654435761u;
        item.kind = index % 4 == 0 ? REACH_CLIPBOARD_ITEM_IMAGE : REACH_CLIPBOARD_ITEM_TEXT;
        item.thumbnail_id = item.kind == REACH_CLIPBOARD_ITEM_IMAGE ? 8000 + index : 0;
        item.image_width = 640;
        item.image_height = 480;
        for (size_t at = 0; at < 120; ++at)
            item.preview[at] = (uint16_t)('a' + (index + at) % 26);
        reach_clipboard_insert_outcome outcome = {};
        reach_clipboard_insert_captured(clipboard, item, &outcome);
    }
    expect_true(reach_clipboard_item_count(clipboard) == REACH_CLIPBOARD_MAX_ITEMS,
                "Clipboard holds its maximum item count");

    reach_launcher *launcher = reach_host_feature_capsule<reach_launcher>(host, launcher_id);
    static reach_search_candidate candidates[REACH_SEARCH_MAX_RESULTS];
    for (size_t index = 0; index < REACH_SEARCH_MAX_RESULTS; ++index)
    {
        candidates[index] = {};
        for (size_t at = 0; at < REACH_SEARCH_RESULT_NAME_CAPACITY - 1; ++at)
            candidates[index].name[at] = (uint16_t)('a' + (index + at) % 26);
        for (size_t at = 0; at < REACH_SEARCH_RESULT_PATH_CAPACITY - 1; ++at)
            candidates[index].path[at] = (uint16_t)('a' + (index * 3 + at) % 26);
        candidates[index].kind = (reach_search_result_kind)(index % 7);
    }
    static const uint16_t query[] = {'a', 0};
    auto open_launcher = [&]
    {
        (void)reach_launcher_set_open(launcher, 1);
        (void)reach_launcher_set_query(launcher, query);
        (void)reach_launcher_set_results(launcher, candidates, REACH_SEARCH_MAX_RESULTS);
    };

    reach_dock *dock = reach_host_feature_capsule<reach_dock>(host, dock_id);
    static reach_pinned_app_model pins[REACH_MAX_PINNED_APPS];
    for (size_t index = 0; index < REACH_MAX_PINNED_APPS; ++index)
    {
        char path[64] = {};
        snprintf(path, sizeof(path), "C:\\pins\\pin_%zu.exe", index);
        pins[index].id = (uint32_t)(index + 1);
        pins[index].application.launch.kind = REACH_APPLICATION_LAUNCH_EXECUTABLE;
        reach_copy_ascii_to_utf16(pins[index].application.launch.path, 260, path);
        uint16_t runtime_path[260] = {};
        reach_copy_ascii_to_utf16(runtime_path, 260, path);
        reach_application_identity_add_runtime_path(&pins[index].application.identity,
                                                    runtime_path);
    }
    reach_window_manager_port dock_port = reach_test_stub_window_manager_port();
    dock_port.ops.window_count = fake_dock_window_count;
    dock_port.ops.window_at = fake_dock_window_at;
    dock_port.ops.frame_bounds = fake_preview_frame_bounds;
    reach_window_tracking *dock_windows = nullptr;
    expect_true(reach_window_tracking_create(dock_port, &dock_windows) == REACH_OK,
                "the Dock has the maximum running window count");
    (void)reach_window_tracking_refresh(dock_windows, nullptr);
    size_t dock_attention_count = 0;
    for (size_t index = 0; index < REACH_MAX_DOCK_RUNNING_APPS; ++index)
        dock_attention_count += reach_window_tracking_note_attention(dock_windows, 9000 + index, 0);
    expect_true(dock_attention_count == REACH_MAX_DOCK_RUNNING_APPS,
                "every running Dock window asks for attention");
    reach_dock_attach_services(dock, nullptr, dock_windows);
    reach_dock_apply_pinned_apps(dock, pins, REACH_MAX_PINNED_APPS);
    reach_dock_set_recycle_bin_shown(dock, 1);

    reach_quick_settings *quick_settings =
        reach_host_feature_capsule<reach_quick_settings>(host, quick_settings_id);
    reach_audio_volume_session_list sessions = {};
    sessions.count = REACH_AUDIO_VOLUME_MAX_SESSIONS;
    for (size_t index = 0; index < sessions.count; ++index)
    {
        sessions.sessions[index].level = 0.5f;
        sessions.sessions[index].process_id = (uint32_t)(1000 + index);
        sessions.sessions[index].icon_id = (uint64_t)(9000 + index);
        for (size_t at = 0; at < 40; ++at)
            sessions.sessions[index].label[at] = (uint16_t)('A' + (index + at) % 26);
        sessions.sessions[index].session_instance_id[0] = (uint16_t)('a' + index % 26);
        sessions.sessions[index].session_instance_id[1] = (uint16_t)('a' + index / 26);
    }
    reach_quick_settings_apply_sessions(quick_settings, &sessions);
    reach_battery *battery = reach_host_feature_capsule<reach_battery>(host, battery_id);
    (void)reach_battery_set_power(battery, 50, 0);

    reach_feature_runtime *top_bar_runtime = &host->feature_runtimes[top_bar_id];
    const float dpis[] = {1.0f, 1.25f, 1.5f, 2.0f};
    const reach_rect_f32 monitors[] = {{0.0f, 0.0f, 3840.0f, 2160.0f},
                                       {-1920.0f, 0.0f, 1920.0f, 1080.0f},
                                       {0.0f, 0.0f, 360.0f, 280.0f}};
    for (float dpi : dpis)
    {
        for (reach_rect_f32 monitor : monitors)
        {
            host->layout_dpi_scale = dpi;
            presentation_contexts contexts = make_presentation_contexts(dpi, monitor);
            const reach_feature_surface_context &base = contexts.base;
            (void)top_bar_runtime->definition->surface_ops->arrange(top_bar_runtime->capsule,
                                                                    &base);
            expect_true(monitor.width < 1000.0f || reach_top_bar_tray_overflow_start(top_bar) ==
                                                       REACH_TOP_BAR_TRAY_INLINE_ICONS,
                        "the maximum tray overflows into the dropdown");

            for (const reach_feature_surface_context *anchor : {&contexts.top, &contexts.dock})
            {
                render_presentation_phases(
                    host, tray_id, *anchor,
                    [&] { (void)reach_top_bar_set_tray_popup_open(top_bar, 1); },
                    [&] { (void)reach_top_bar_set_tray_popup_open(top_bar, 0); },
                    "the maximum tray renders every presentation phase");
                render_pressed_surface(
                    host, tray_id, [&] { (void)reach_top_bar_set_tray_popup_open(top_bar, 1); },
                    [&]
                    {
                        render_presented_surface(host, tray_id, *anchor,
                                                 "the maximum tray renders while pressed");
                    },
                    6.0f, "the tray popup has pressable items");
                (void)reach_top_bar_set_tray_popup_open(top_bar, 0);
                tick_presented_surface(host, tray_id, 0.6);

                render_pressed_surface(
                    host, quick_settings_id,
                    [&] { (void)reach_quick_settings_set_open(quick_settings, 1); },
                    [&]
                    {
                        render_presented_surface(host, quick_settings_id, *anchor,
                                                 "Quick Settings renders while pressed");
                    },
                    6.0f, "Quick Settings has pressable controls", monitor.height / dpi >= 200.0f);
                (void)reach_quick_settings_set_open(quick_settings, 0);
                tick_presented_surface(host, quick_settings_id, 0.6);

                render_pressed_surface(
                    host, battery_id, [&] { (void)reach_battery_set_open(battery, 1); },
                    [&]
                    {
                        render_presented_surface(host, battery_id, *anchor,
                                                 "Battery renders while pressed");
                    },
                    6.0f, "Battery has a pressable saver row");
                (void)reach_battery_set_open(battery, 0);
                tick_presented_surface(host, battery_id, 0.6);
            }

            render_presentation_phases(
                host, clipboard_id, base, [&] { (void)reach_clipboard_set_open(clipboard, 1); },
                [&] { (void)reach_clipboard_set_open(clipboard, 0); },
                "the full Clipboard renders every presentation phase");
            render_presentation_phases(
                host, launcher_id, base, open_launcher,
                [&] { (void)reach_launcher_set_open(launcher, 0); },
                "the full Launcher renders every presentation phase");

            render_pressed_surface(
                host, top_bar_id, [] {},
                [&]
                {
                    render_flat_surface(host, top_bar_id, base,
                                        "the Top Bar renders while pressed");
                },
                6.0f, "the Top Bar has pressable controls");
            render_pressed_surface(
                host, dock_id, [] {},
                [&]
                {
                    render_flat_surface(host, dock_id, base, "the full Dock renders while pressed");
                },
                1.0f, "the Dock has pressable items");
        }
    }
    expect_true(presentation_render_failures == 0, "every worst-case render stays valid");
    expect_true(presentation_render_count > 0, "the maximum-item scenario rendered");
    reach_host_destroy_registered_features(host);
    reach_window_tracking_destroy(dock_windows);
    reach_tray_service_destroy(tray_service);
}

static void test_quick_settings_section_motion_renders_worst_case(void)
{
    reach_host *host = &presentation_render_host;
    presentation_render_count = 0;
    presentation_render_failures = 0;
    presentation_max_groups = 0;
    init_host_registry(host);
    const auto quick_settings_id = reach_host_find_surface<reach_quick_settings>(host);
    expect_true(reach_host_create_registered_features(host) == REACH_OK,
                "registered features are available for Quick Settings section motion");
    reach_host_init_layout(host);

    reach_quick_settings *quick_settings =
        reach_host_feature_capsule<reach_quick_settings>(host, quick_settings_id);
    reach_audio_volume_session_list sessions = {};
    sessions.count = REACH_AUDIO_VOLUME_MAX_SESSIONS;
    for (size_t index = 0; index < sessions.count; ++index)
    {
        sessions.sessions[index].level = (float)(index + 1) / (float)sessions.count;
        sessions.sessions[index].muted = (int32_t)(index % 2);
        sessions.sessions[index].process_id = (uint32_t)(1000 + index);
        sessions.sessions[index].icon_id = index % 3 == 0 ? 0 : (uint64_t)(9000 + index);
        for (size_t at = 0; at < 40; ++at)
            sessions.sessions[index].label[at] = (uint16_t)('A' + (index + at) % 26);
        sessions.sessions[index].session_instance_id[0] = (uint16_t)('a' + index % 26);
        sessions.sessions[index].session_instance_id[1] = (uint16_t)('a' + index / 26);
    }
    reach_audio_output_device_list devices = {};
    devices.count = REACH_AUDIO_VOLUME_MAX_OUTPUT_DEVICES;
    for (size_t index = 0; index < devices.count; ++index)
    {
        reach_audio_output_device &device = devices.devices[index];
        device.is_default = index == 0;
        device.icon_id = index % 2 == 0 ? 0 : (uint64_t)(8000 + index);
        device.device_id[0] = (uint16_t)('a' + index);
        size_t at = 0;
        for (; at < 30; ++at)
            device.label[at] = (uint16_t)('A' + (index + at) % 26);
        device.label[at++] = ' ';
        device.label[at++] = '(';
        for (size_t tail = 0; tail < 30; ++tail)
            device.label[at++] = (uint16_t)('a' + (index + tail) % 26);
        device.label[at++] = ')';
    }
    reach_audio_volume_session_list shifted_sessions = sessions;
    reach_audio_output_device_list shifted_devices = devices;
    for (size_t index = 0; index < REACH_AUDIO_VOLUME_MAX_SESSIONS; ++index)
    {
        shifted_sessions.sessions[index] = sessions.sessions[(index + 5) % sessions.count];
        shifted_sessions.sessions[index].session_instance_id[0] =
            index % 2 == 0 ? (uint16_t)('A' + index)
                           : sessions.sessions[index].session_instance_id[0];
        shifted_devices.devices[index] = devices.devices[(index + 7) % devices.count];
        shifted_devices.devices[index].device_id[0] =
            index % 3 == 0 ? (uint16_t)('A' + index) : devices.devices[index].device_id[0];
    }
    reach_network_state network = {};
    network.kind = REACH_NETWORK_KIND_WIFI;
    network.signal_strength = 3;
    for (size_t at = 0; at < 40; ++at)
        network.label[at] = (uint16_t)('a' + at % 26);
    reach_bluetooth_state bluetooth = {};
    bluetooth.available = 1;
    reach_brightness_state brightness = {};
    brightness.available = 1;
    brightness.level = 0.4f;
    auto set_system = [&](int32_t active)
    {
        network.connected = active;
        bluetooth.enabled = active;
        reach_quick_settings_system_apply_result applied = {};
        reach_quick_settings_apply_system_states(quick_settings, &network, &bluetooth, &brightness,
                                                 1, 0, &applied);
    };

    const float dpis[] = {1.0f, 1.25f, 1.5f, 2.0f};
    const reach_rect_f32 monitors[] = {{0.0f, 0.0f, 3840.0f, 2160.0f},
                                       {-1920.0f, 0.0f, 1920.0f, 1080.0f},
                                       {0.0f, 0.0f, 360.0f, 280.0f}};
    const reach_surface_id id = quick_settings_id;
    const reach_feature_capsule_ops *ops = host->feature_runtimes[id].definition->capsule_ops;
    void *capsule = host->feature_runtimes[id].capsule;
    const char *label = "Quick Settings renders section motion within budget";
    const reach_audio_volume_session_list empty_sessions = {};
    const reach_audio_output_device_list empty_devices = {};
    reach_audio_volume_state microphone = {};
    microphone.level = 0.5f;
    int32_t apps_full = 1;
    int32_t outputs_full = 1;
    auto toggle_apps = [&]
    {
        apps_full = !apps_full;
        reach_quick_settings_apply_sessions(quick_settings,
                                            apps_full ? &sessions : &empty_sessions);
    };
    auto toggle_outputs = [&]
    {
        outputs_full = !outputs_full;
        reach_quick_settings_apply_output_devices(quick_settings,
                                                  outputs_full ? &devices : &empty_devices);
    };
    auto fill_lists = [&]
    {
        apps_full = outputs_full = 1;
        reach_quick_settings_apply_sessions(quick_settings, &sessions);
        reach_quick_settings_apply_output_devices(quick_settings, &devices);
    };
    for (float dpi : dpis)
    {
        for (reach_rect_f32 monitor : monitors)
        {
            host->layout_dpi_scale = dpi;
            presentation_contexts contexts = make_presentation_contexts(dpi, monitor);
            for (const reach_feature_surface_context *anchor : {&contexts.top, &contexts.dock})
            {
                auto render = [&] { render_presented_surface(host, id, *anchor, label); };
                auto step = [&](double seconds)
                {
                    tick_presented_surface(host, id, seconds);
                    uint64_t retired[2 * (REACH_AUDIO_VOLUME_MAX_SESSIONS +
                                          REACH_AUDIO_VOLUME_MAX_OUTPUT_DEVICES)];
                    (void)reach_quick_settings_take_retired_render_icons(
                        quick_settings, retired, sizeof(retired) / sizeof(retired[0]));
                    render();
                };
                fill_lists();
                reach_quick_settings_apply_input(quick_settings, &microphone);
                set_system(0);
                (void)reach_quick_settings_set_open(quick_settings, 1);
                render();
                step(0.6);
                reach_rect_f32 arrow =
                    reach_quick_settings_state_ptr(quick_settings)->layout.sound_page_button;
                float arrow_x = arrow.x + arrow.width * 0.5f;
                float arrow_y = arrow.y + arrow.height * 0.5f;
                send_pointer(ops, capsule,
                             make_pointer_event(REACH_POINTER_EVENT_DOWN,
                                                REACH_POINTER_COORDINATE_SURFACE_LOCAL, arrow_x,
                                                arrow_y));
                step(0.016);
                send_pointer(ops, capsule,
                             make_pointer_event(REACH_POINTER_EVENT_UP,
                                                REACH_POINTER_COORDINATE_SURFACE_LOCAL, arrow_x,
                                                arrow_y));
                for (size_t frame = 0; frame < 40; ++frame)
                    step(0.016);
                expect_true(reach_quick_settings_state_ptr(quick_settings)->model.page ==
                                    REACH_QUICK_SETTINGS_PAGE_SOUND ||
                                monitor.height / dpi < 200.0f,
                            "the Sound arrow opens the Sound page");
                (void)reach_quick_settings_select_page(quick_settings,
                                                       REACH_QUICK_SETTINGS_PAGE_SOUND);
                step(0.6);
                {
                    const reach_quick_settings_layout &sound =
                        reach_quick_settings_state_ptr(quick_settings)->layout;
                    const reach_rect_f32 controls[] = {
                        sound.sound_volume.icon, sound.app_volume_rows[0].icon,
                        sound.input_volume.icon, sound.output_device_rows[1].bounds};
                    for (reach_rect_f32 control : controls)
                    {
                        float x = control.x + control.width * 0.5f;
                        float y = control.y + control.height * 0.5f;
                        send_pointer(ops, capsule,
                                     make_pointer_event(REACH_POINTER_EVENT_DOWN,
                                                        REACH_POINTER_COORDINATE_SURFACE_LOCAL, x,
                                                        y));
                        step(0.016);
                        send_pointer(ops, capsule,
                                     make_pointer_event(REACH_POINTER_EVENT_UP,
                                                        REACH_POINTER_COORDINATE_SURFACE_LOCAL, x,
                                                        y));
                        for (size_t frame = 0; frame < 4; ++frame)
                            step(0.016);
                    }
                    fill_lists();
                    step(0.6);
                    for (size_t round = 0; round < 6; ++round)
                    {
                        reach_pointer_event wheel = make_pointer_event(
                            REACH_POINTER_EVENT_WHEEL, REACH_POINTER_COORDINATE_SURFACE_LOCAL,
                            arrow_x, arrow_y);
                        wheel.wheel_delta = -120;
                        send_pointer(ops, capsule, wheel);
                        step(0.016);
                    }
                    toggle_apps();
                    for (size_t frame = 0; frame < 8; ++frame)
                        step(0.016);
                    toggle_apps();
                    step(0.6);
                }
                {
                    auto click = [&](reach_rect_f32 control)
                    {
                        float x = control.x + control.width * 0.5f;
                        float y = control.y + control.height * 0.5f;
                        send_pointer(ops, capsule,
                                     make_pointer_event(REACH_POINTER_EVENT_DOWN,
                                                        REACH_POINTER_COORDINATE_SURFACE_LOCAL, x,
                                                        y));
                        step(0.016);
                        send_pointer(ops, capsule,
                                     make_pointer_event(REACH_POINTER_EVENT_UP,
                                                        REACH_POINTER_COORDINATE_SURFACE_LOCAL, x,
                                                        y));
                        for (size_t frame = 0; frame < 4; ++frame)
                            step(0.016);
                    };
                    auto wifi = std::make_unique<reach_wifi_snapshot>();
                    wifi->radio = REACH_WIFI_RADIO_ON;
                    wifi->networks.count = REACH_WIFI_MAX_NETWORKS;
                    for (size_t index = 0; index < REACH_WIFI_MAX_NETWORKS; ++index)
                    {
                        reach_wifi_network &network = wifi->networks.networks[index];
                        for (size_t at = 0; at + 1 < REACH_WIFI_SSID_CAPACITY; ++at)
                            network.ssid[at] = (uint16_t)('a' + (index + at) % 26);
                        network.ssid[0] = (uint16_t)('A' + index % 26);
                        network.ssid[1] = (uint16_t)('0' + index / 26);
                        network.in_range = 1;
                        network.connected = index == 3;
                        network.saved = index != 27;
                        network.signal_strength = (int32_t)((index * 37) % 100);
                        network.security = index % 2 == 0 ? REACH_WIFI_SECURITY_OPEN
                                                          : REACH_WIFI_SECURITY_WPA2_PERSONAL;
                    }
                    (void)reach_quick_settings_apply_wifi_snapshot(quick_settings, wifi.get());
                    click(reach_quick_settings_state_ptr(quick_settings)
                              ->layout.rail_items[REACH_QUICK_SETTINGS_PAGE_WIFI]);
                    for (size_t frame = 0; frame < 30; ++frame)
                        step(0.016);
                    const reach_quick_settings_layout &page =
                        reach_quick_settings_state_ptr(quick_settings)->layout;
                    click(page.wifi_rows[2].bounds);
                    const reach_quick_settings_model &wifi_model =
                        reach_quick_settings_state_ptr(quick_settings)->model;
                    for (size_t row = 0; row < wifi_model.wifi_row_count; ++row)
                    {
                        if (wifi_model.wifi_rows[row].saved ||
                            wifi_model.wifi_rows[row].security == REACH_WIFI_SECURITY_OPEN ||
                            wifi_model.wifi_rows[row].connected)
                            continue;
                        click(page.wifi_rows[row].bounds);
                        for (size_t frame = 0; frame < 6; ++frame)
                            step(0.016);
                        for (uint16_t ch = 'a'; ch < 'a' + 12; ++ch)
                        {
                            reach_ui_event typed = {};
                            typed.type = REACH_UI_EVENT_TEXT_CHAR;
                            typed.id = ch;
                            reach_capsule_event_result handled = {};
                            ops->handle_event(capsule, &typed, &handled);
                        }
                        step(0.016);
                        click(reach_quick_settings_state_ptr(quick_settings)
                                  ->layout.wifi_key_connect);
                        reach_ui_event key = {};
                        key.type = REACH_UI_EVENT_ENTER;
                        reach_capsule_event_result handled = {};
                        ops->handle_event(capsule, &key, &handled);
                        step(0.016);
                        key.type = REACH_UI_EVENT_ESCAPE;
                        ops->handle_event(capsule, &key, &handled);
                        for (size_t frame = 0; frame < 6; ++frame)
                            step(0.016);
                        break;
                    }
                    click(page.wifi_switch);
                    for (size_t index = 0; index < REACH_WIFI_MAX_NETWORKS; ++index)
                        wifi->networks.networks[index].signal_strength =
                            (int32_t)((index * 53 + 11) % 100);
                    (void)reach_quick_settings_apply_wifi_snapshot(quick_settings, wifi.get());
                    for (size_t frame = 0; frame < 10; ++frame)
                        step(0.016);
                    wifi->radio = REACH_WIFI_RADIO_OFF;
                    (void)reach_quick_settings_apply_wifi_snapshot(quick_settings, wifi.get());
                    for (size_t frame = 0; frame < 10; ++frame)
                        step(0.016);
                    wifi->radio = REACH_WIFI_RADIO_ON;
                    (void)reach_quick_settings_apply_wifi_snapshot(quick_settings, wifi.get());

                    set_system(1);
                    auto bluetooth = std::make_unique<reach_bluetooth_snapshot>();
                    bluetooth->devices.count = REACH_BLUETOOTH_MAX_DEVICES;
                    for (size_t index = 0; index < REACH_BLUETOOTH_MAX_DEVICES; ++index)
                    {
                        reach_bluetooth_device &device = bluetooth->devices.devices[index];
                        device.id[0] = (uint16_t)('A' + index % 26);
                        device.id[1] = (uint16_t)('0' + index / 26);
                        for (size_t at = 0; at + 1 < 60; ++at)
                            device.name[at] = (uint16_t)('a' + (index + at) % 26);
                        device.kind = (reach_bluetooth_device_kind)(index % 8);
                        device.paired = index < 3;
                        device.connected = index == 1;
                        device.can_pair = index >= 3;
                    }
                    (void)reach_quick_settings_apply_bluetooth_snapshot(quick_settings,
                                                                        bluetooth.get());
                    click(reach_quick_settings_state_ptr(quick_settings)
                              ->layout.rail_items[REACH_QUICK_SETTINGS_PAGE_BLUETOOTH]);
                    for (size_t frame = 0; frame < 20; ++frame)
                        step(0.016);
                    click(reach_quick_settings_state_ptr(quick_settings)
                              ->layout.bluetooth_rows[1]
                              .bounds);
                    for (size_t frame = 0; frame < 6; ++frame)
                        step(0.016);
                    click(reach_quick_settings_state_ptr(quick_settings)
                              ->layout.bluetooth_action_buttons[0]);
                    bluetooth->pairing.active = 1;
                    bluetooth->pairing.needs_confirmation = 1;
                    reach_copy_utf16(bluetooth->pairing.device_id,
                                     REACH_BLUETOOTH_DEVICE_ID_CAPACITY,
                                     bluetooth->devices.devices[5].id);
                    for (size_t at = 0; at < 6; ++at)
                        bluetooth->pairing.pin[at] = (uint16_t)('1' + at);
                    (void)reach_quick_settings_apply_bluetooth_snapshot(quick_settings,
                                                                        bluetooth.get());
                    for (size_t frame = 0; frame < 6; ++frame)
                        step(0.016);
                    click(reach_quick_settings_state_ptr(quick_settings)
                              ->layout.bluetooth_action_buttons[0]);
                    bluetooth->pairing = {};
                    for (size_t index = 0; index < REACH_BLUETOOTH_MAX_DEVICES; ++index)
                        bluetooth->devices.devices[index].paired = index % 7 == 0;
                    (void)reach_quick_settings_apply_bluetooth_snapshot(quick_settings,
                                                                        bluetooth.get());
                    for (size_t frame = 0; frame < 10; ++frame)
                        step(0.016);
                    set_system(0);
                    for (size_t frame = 0; frame < 10; ++frame)
                        step(0.016);
                    (void)reach_quick_settings_select_page(quick_settings,
                                                           REACH_QUICK_SETTINGS_PAGE_SOUND);
                    step(0.6);
                }
                toggle_apps();
                set_system(1);
                render();
                step(0.06);
                toggle_outputs();
                render();
                step(0.03);
                reach_quick_settings_apply_sessions(quick_settings, &shifted_sessions);
                reach_quick_settings_apply_output_devices(quick_settings, &shifted_devices);
                render();
                step(0.03);
                reach_quick_settings_apply_sessions(quick_settings, &sessions);
                reach_quick_settings_apply_output_devices(quick_settings, &devices);
                render();
                step(0.03);
                toggle_outputs();
                set_system(0);
                render();
                step(0.02);
                toggle_apps();
                render();
                for (size_t frame = 0; frame < 15; ++frame)
                    step(0.016);
                step(0.6);
                toggle_outputs();
                for (size_t frame = 0; frame < 10; ++frame)
                    step(0.016);
                toggle_apps();
                set_system(1);
                for (size_t frame = 0; frame < 10; ++frame)
                    step(0.016);
                (void)reach_quick_settings_set_open(quick_settings, 0);
                render();
                tick_presented_surface(host, id, 0.6);
                tick_presented_surface(host, id, 0.6);
                fill_lists();

                (void)reach_quick_settings_set_open(quick_settings, 1);
                (void)reach_quick_settings_select_page(quick_settings,
                                                       REACH_QUICK_SETTINGS_PAGE_SOUND);
                toggle_apps();
                render();
                step(0.6);
                reach_feature_surface_geometry geometry = {};
                ops->surface_geometry(capsule, &geometry);
                reach_pointer_event press = {};
                size_t press_count = find_press_targets(
                    ops, capsule,
                    {0.0f, 0.0f, geometry.visible_bounds.width, geometry.visible_bounds.height},
                    REACH_POINTER_COORDINATE_SURFACE_LOCAL, 6.0f, &press, 1);
                expect_true(press_count == 1 || monitor.height / dpi < 200.0f,
                            "Quick Settings has a control to hold pressed during list churn");
                send_pointer(ops, capsule, press);
                reach_audio_volume_session_list replaced_sessions = sessions;
                for (size_t index = 0; index + 1 < sessions.count; ++index)
                    replaced_sessions.sessions[index] = sessions.sessions[index + 1];
                replaced_sessions.sessions[sessions.count - 1].session_instance_id[0] = 'Z';
                reach_quick_settings_apply_sessions(quick_settings, &replaced_sessions);
                toggle_outputs();
                step(0.004);
                reach_audio_volume_session_list no_sessions = {};
                reach_quick_settings_apply_sessions(quick_settings, &no_sessions);
                step(0.004);
                for (size_t removed = 1; removed < devices.count; ++removed)
                {
                    reach_audio_output_device_list churned = devices;
                    for (size_t index = 0; index < churned.count; ++index)
                    {
                        size_t source = index + removed;
                        reach_audio_output_device &device = churned.devices[index];
                        device = devices.devices[source % devices.count];
                        if (source >= devices.count)
                            device.device_id[0] = (uint16_t)('A' + source - devices.count);
                        device.is_default = index == 0;
                    }
                    reach_quick_settings_apply_output_devices(quick_settings, &churned);
                    step(0.004);
                }
                for (size_t frame = 0; frame < 6; ++frame)
                    step(0.016);
                send_pointer(ops, capsule,
                             make_pointer_event(REACH_POINTER_EVENT_UP,
                                                REACH_POINTER_COORDINATE_SURFACE_LOCAL, -100000.0f,
                                                -100000.0f));
                step(0.6);
                (void)reach_quick_settings_set_open(quick_settings, 0);
                render();
                tick_presented_surface(host, id, 0.6);
                tick_presented_surface(host, id, 0.6);
                fill_lists();
            }
        }
    }
    expect_true(presentation_render_failures == 0,
                "every Quick Settings section-motion render stays valid");
    expect_true(presentation_render_count == 4 * 3 * 2 * 317,
                "Quick Settings renders every section-motion step at every DPI and monitor");
    const size_t largest_rows = (size_t)REACH_AUDIO_VOLUME_MAX_OUTPUT_DEVICES * 5 +
                                (size_t)REACH_AUDIO_VOLUME_MAX_SESSIONS * 5;
    expect_true(presentation_max_groups >= largest_rows + 16,
                "Quick Settings rendered every row at its largest in both sections while pressed");
    reach_host_destroy_registered_features(host);
}

static void test_launcher_result_motion_renders_worst_case(void)
{
    reach_host *host = &presentation_render_host;
    presentation_render_count = 0;
    presentation_render_failures = 0;
    presentation_max_groups = 0;
    init_host_registry(host);
    const auto launcher_id = reach_host_find_surface<reach_launcher>(host);
    expect_true(reach_host_create_registered_features(host) == REACH_OK,
                "registered features are available for Launcher result motion");
    reach_host_init_layout(host);

    reach_launcher *launcher = reach_host_feature_capsule<reach_launcher>(host, launcher_id);
    static reach_search_candidate full[REACH_SEARCH_MAX_RESULTS];
    static reach_search_candidate shifted[REACH_SEARCH_MAX_RESULTS];
    static reach_search_candidate disjoint[4][REACH_SEARCH_MAX_RESULTS];
    for (size_t index = 0; index < REACH_SEARCH_MAX_RESULTS; ++index)
    {
        full[index] = {};
        for (size_t at = 0; at < REACH_SEARCH_RESULT_NAME_CAPACITY - 1; ++at)
            full[index].name[at] = (uint16_t)('a' + (index + at) % 26);
        full[index].path[0] = (uint16_t)('a' + index % 26);
        full[index].path[1] = (uint16_t)('a' + index / 26);
        for (size_t at = 2; at < REACH_SEARCH_RESULT_PATH_CAPACITY - 1; ++at)
            full[index].path[at] = (uint16_t)('a' + (index * 3 + at) % 26);
        full[index].kind = (reach_search_result_kind)(index % 7);
    }
    for (size_t index = 0; index < REACH_SEARCH_MAX_RESULTS; ++index)
    {
        shifted[index] = full[(index + 3) % REACH_SEARCH_MAX_RESULTS];
        if (index % 3 == 0)
            shifted[index].path[0] = (uint16_t)('A' + index % 26);
        for (size_t set = 0; set < 4; ++set)
        {
            disjoint[set][index] = full[index];
            disjoint[set][index].path[0] = (uint16_t)('0' + set);
        }
    }
    static const uint16_t query[] = {'a', 0};

    const float dpis[] = {1.0f, 1.25f, 1.5f, 2.0f};
    const reach_rect_f32 monitors[] = {{0.0f, 0.0f, 3840.0f, 2160.0f},
                                       {-1920.0f, 0.0f, 1920.0f, 1080.0f},
                                       {0.0f, 0.0f, 360.0f, 280.0f}};
    const size_t counts[] = {REACH_SEARCH_MAX_RESULTS, 3, REACH_SEARCH_MAX_RESULTS, 1, 0, 5};
    const reach_surface_id id = launcher_id;
    const reach_feature_capsule_ops *ops = host->feature_runtimes[id].definition->capsule_ops;
    void *capsule = host->feature_runtimes[id].capsule;
    const char *label = "the Launcher renders result motion within budget";
    for (float dpi : dpis)
    {
        for (reach_rect_f32 monitor : monitors)
        {
            host->layout_dpi_scale = dpi;
            presentation_contexts contexts = make_presentation_contexts(dpi, monitor);
            auto render = [&] { render_presented_surface(host, id, contexts.base, label); };
            auto step = [&](double seconds)
            {
                tick_presented_surface(host, id, seconds);
                render();
            };
            (void)reach_launcher_set_open(launcher, 1);
            (void)reach_launcher_set_query(launcher, query);
            render();
            step(0.3);
            (void)reach_launcher_set_results(launcher, full, REACH_SEARCH_MAX_RESULTS);
            render();
            step(0.03);
            for (size_t round = 0; round < 12; ++round)
            {
                (void)reach_launcher_set_results(launcher, round % 2 == 0 ? shifted : full,
                                                 counts[round % 6]);
                step(0.03);
            }
            (void)reach_launcher_set_results(launcher, full, REACH_SEARCH_MAX_RESULTS);
            step(0.02);
            for (size_t press_count = 0; press_count < 8; ++press_count)
            {
                reach_ui_event key = {};
                key.type = REACH_UI_EVENT_ARROW_DOWN;
                reach_capsule_event_result handled = {};
                ops->handle_event(capsule, &key, &handled);
                step(0.02);
            }
            reach_feature_surface_geometry geometry = {};
            ops->surface_geometry(capsule, &geometry);
            reach_pointer_event press = {};
            expect_true(find_press_targets(ops, capsule,
                                           {0.0f, 0.0f, geometry.visible_bounds.width,
                                            geometry.visible_bounds.height},
                                           REACH_POINTER_COORDINATE_SURFACE_LOCAL, 6.0f, &press,
                                           1) == 1,
                        "the Launcher has a row to hold pressed during result churn");
            send_pointer(ops, capsule, press);
            render();
            for (size_t set = 0; set < 4; ++set)
            {
                (void)reach_launcher_set_results(launcher, disjoint[set], REACH_SEARCH_MAX_RESULTS);
                step(0.004);
            }
            (void)reach_launcher_set_results(launcher, full, REACH_SEARCH_MAX_RESULTS);
            step(0.004);
            for (size_t frame = 0; frame < 6; ++frame)
                step(0.016);
            send_pointer(ops, capsule,
                         make_pointer_event(REACH_POINTER_EVENT_UP,
                                            REACH_POINTER_COORDINATE_SURFACE_LOCAL, -100000.0f,
                                            -100000.0f));
            step(0.6);
            (void)reach_launcher_set_open(launcher, 0);
            render();
            tick_presented_surface(host, id, 0.6);
            tick_presented_surface(host, id, 0.6);
            reach_launcher_surface_hidden(launcher);
        }
    }
    expect_true(presentation_render_failures == 0,
                "every Launcher result-motion render stays valid");
    expect_true(presentation_render_count == 4 * 3 * 39,
                "the Launcher renders every result-motion step at every DPI and monitor");
    expect_true(presentation_max_groups >= REACH_LAUNCHER_ROW_CAPACITY * 4 + 15,
                "the Launcher rendered a full row pool with its highlight, hover and press");
    reach_host_destroy_registered_features(host);
}

static void test_clipboard_card_motion_renders_worst_case(void)
{
    reach_host *host = &presentation_render_host;
    presentation_render_count = 0;
    presentation_render_failures = 0;
    presentation_max_groups = 0;
    init_host_registry(host);
    expect_true(reach_host_create_registered_features(host) == REACH_OK,
                "registered features are available for Clipboard card motion");
    reach_host_init_layout(host);

    const reach_surface_id id = reach_host_find_surface<reach_clipboard_feature>(host);
    reach_clipboard_feature *clipboard =
        reach_host_feature_capsule<reach_clipboard_feature>(host, id);
    const reach_feature_capsule_ops *ops = host->feature_runtimes[id].definition->capsule_ops;
    void *capsule = host->feature_runtimes[id].capsule;
    uint64_t next_id = 1;
    auto insert = [&]
    {
        reach_clipboard_item item = {};
        item.id = next_id;
        item.content_hash = next_id * 2654435761u;
        item.kind = next_id % 3 == 0 ? REACH_CLIPBOARD_ITEM_IMAGE : REACH_CLIPBOARD_ITEM_TEXT;
        item.thumbnail_id = item.kind == REACH_CLIPBOARD_ITEM_IMAGE ? 9000 + next_id : 0;
        item.image_width = next_id % 2 == 0 ? 1920 : 300;
        item.image_height = next_id % 2 == 0 ? 200 : 900;
        for (size_t at = 0; at + 1 < REACH_CLIPBOARD_PREVIEW_CAPACITY; ++at)
            item.preview[at] = at % 37 == 36 ? '\n' : (uint16_t)('a' + (next_id + at) % 26);
        ++next_id;
        reach_clipboard_insert_outcome outcome = {};
        reach_clipboard_insert_captured(clipboard, item, &outcome);
    };
    auto press_at = [&](reach_rect_f32 rect)
    {
        float x = rect.x + rect.width * 0.5f, y = rect.y + rect.height * 0.5f;
        send_pointer(
            ops, capsule,
            make_pointer_event(REACH_POINTER_EVENT_DOWN, REACH_POINTER_COORDINATE_SCREEN, x, y));
        send_pointer(
            ops, capsule,
            make_pointer_event(REACH_POINTER_EVENT_UP, REACH_POINTER_COORDINATE_SCREEN, x, y));
    };
    auto wheel = [&](int32_t delta)
    {
        reach_rect_f32 viewport = reach_clipboard_feature_state_ptr(clipboard)->layout.viewport;
        reach_pointer_event event = make_pointer_event(
            REACH_POINTER_EVENT_WHEEL, REACH_POINTER_COORDINATE_SCREEN,
            viewport.x + viewport.width * 0.25f, viewport.y + viewport.height * 0.5f);
        event.wheel_delta = delta;
        send_pointer(ops, capsule, event);
    };

    const float dpis[] = {1.0f, 1.25f, 1.5f, 2.0f};
    const reach_rect_f32 monitors[] = {{0.0f, 0.0f, 3840.0f, 2160.0f},
                                       {-1920.0f, 0.0f, 1920.0f, 1080.0f},
                                       {0.0f, 0.0f, 360.0f, 280.0f}};
    const char *label = "the Clipboard renders card motion within budget";
    for (float dpi : dpis)
    {
        for (reach_rect_f32 monitor : monitors)
        {
            host->layout_dpi_scale = dpi;
            presentation_contexts contexts = make_presentation_contexts(dpi, monitor);
            auto render = [&] { render_presented_surface(host, id, contexts.base, label); };
            auto step = [&](double seconds)
            {
                tick_presented_surface(host, id, seconds);
                render();
            };
            while (reach_clipboard_item_count(clipboard) < REACH_CLIPBOARD_MAX_ITEMS)
                insert();
            (void)reach_clipboard_set_open(clipboard, 1);
            render();
            step(0.05);
            step(0.6);
            for (size_t round = 0; round < 6; ++round)
            {
                press_at(reach_clipboard_feature_state_ptr(clipboard)->layout.close_buttons[0]);
                step(0.03);
            }
            for (size_t round = 0; round < 4; ++round)
            {
                insert();
                step(0.02);
            }
            for (size_t round = 0; round < 8; ++round)
            {
                wheel(-120);
                step(0.01);
            }
            for (size_t round = 0; round < 3; ++round)
            {
                press_at(reach_clipboard_feature_state_ptr(clipboard)->layout.close_buttons[0]);
                step(0.016);
            }
            for (size_t round = 0; round < 8; ++round)
            {
                wheel(120);
                step(0.01);
            }
            while (reach_clipboard_item_count(clipboard) > 2)
            {
                press_at(reach_clipboard_feature_state_ptr(clipboard)->layout.close_buttons[0]);
                step(0.03);
            }
            for (size_t round = 0; round < 4; ++round)
            {
                insert();
                step(0.02);
            }
            press_at(reach_clipboard_feature_state_ptr(clipboard)->layout.clear_button);
            step(0.02);
            insert();
            step(0.02);
            step(0.6);
            (void)reach_clipboard_set_open(clipboard, 0);
            render();
            tick_presented_surface(host, id, 0.6);
            tick_presented_surface(host, id, 0.6);
        }
    }
    expect_true(presentation_render_failures == 0,
                "every Clipboard card-motion render stays valid");
    expect_true(presentation_max_groups >= REACH_CLIPBOARD_ROW_CAPACITY * 6,
                "the Clipboard rendered a full card row pool");
    reach_host_destroy_registered_features(host);
}

static reach_file_open_request_callback_any_thread open_with_request_callback;
static void *open_with_request_user;

static reach_result fake_open_with_start(reach_file_handler_provider *provider,
                                         reach_file_open_request_callback_any_thread callback,
                                         void *user)
{
    (void)provider;
    open_with_request_callback = callback;
    open_with_request_user = user;
    return REACH_OK;
}

static void fake_open_with_stop(reach_file_handler_provider *provider)
{
    (void)provider;
    open_with_request_callback = nullptr;
    open_with_request_user = nullptr;
}

static reach_result fake_open_with_list(reach_file_handler_provider *provider, const uint16_t *path,
                                        reach_file_handler_list *out_list)
{
    (void)provider;
    (void)path;
    out_list->count = REACH_FILE_HANDLER_LIST_CAPACITY;
    for (size_t index = 0; index < out_list->count; ++index)
    {
        reach_file_handler &handler = out_list->handlers[index];
        handler = {};
        handler.id = index + 1;
        for (size_t at = 0; at + 1 < REACH_FILE_HANDLER_NAME_CAPACITY; ++at)
            handler.name[at] = (uint16_t)('A' + (index + at) % 26);
        handler.recommended = index % 2 == 0;
    }
    return REACH_OK;
}

static void test_open_with_renders_worst_case(void)
{
    reach_host *host = &presentation_render_host;
    presentation_render_count = 0;
    presentation_render_failures = 0;
    presentation_max_groups = 0;
    init_host_registry(host);
    expect_true(reach_host_create_registered_features(host) == REACH_OK,
                "registered features are available for Open With");
    reach_host_init_layout(host);

    reach_file_handlers_port port = reach_test_stub_file_handlers_port();
    port.ops.start_watching = fake_open_with_start;
    port.ops.stop_watching = fake_open_with_stop;
    port.ops.list_handlers = fake_open_with_list;
    reach_file_open_service *service = nullptr;
    expect_true(reach_file_open_service_create(port, nullptr, nullptr, &service) == REACH_OK &&
                    reach_file_open_service_start(service) == REACH_OK &&
                    open_with_request_callback != nullptr,
                "the file open service starts over a fake port");
    static const wchar_t path[] =
        L"C:\\Users\\reach\\Documents\\a file without a default app.unknown";
    open_with_request_callback(open_with_request_user, reinterpret_cast<const uint16_t *>(path), 1);
    reach_file_open_snapshot snapshot = {};
    for (int attempt = 0; attempt < 5000 && snapshot.generation == 0; ++attempt)
    {
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
        reach_file_open_service_snapshot(service, &snapshot);
    }
    expect_true(snapshot.handler_count == REACH_FILE_HANDLER_CAPACITY,
                "the service publishes a full handler list");

    const reach_surface_id id = reach_host_find_surface<reach_open_with>(host);
    reach_open_with *open_with = reach_host_feature_capsule<reach_open_with>(host, id);
    const reach_feature_capsule_ops *ops = host->feature_runtimes[id].definition->capsule_ops;
    void *capsule = host->feature_runtimes[id].capsule;
    reach_open_with_attach(open_with, service, nullptr);
    reach_ui_event request = {};
    request.type = REACH_UI_EVENT_FILE_OPEN_REQUESTED;
    reach_capsule_event_result handled = {};
    ops->handle_event(capsule, &request, &handled);
    expect_true(handled.handled, "Open With takes the published request");

    const float dpis[] = {1.0f, 1.25f, 1.5f, 2.0f};
    const reach_rect_f32 monitors[] = {{0.0f, 0.0f, 3840.0f, 2160.0f},
                                       {-1920.0f, 0.0f, 1920.0f, 1080.0f},
                                       {0.0f, 0.0f, 360.0f, 280.0f}};
    const char *label = "Open With renders a full handler list within budget";
    for (float dpi : dpis)
    {
        for (reach_rect_f32 monitor : monitors)
        {
            host->layout_dpi_scale = dpi;
            presentation_contexts contexts = make_presentation_contexts(dpi, monitor);
            auto render = [&] { render_presented_surface(host, id, contexts.base, label); };
            auto step = [&](double seconds)
            {
                tick_presented_surface(host, id, seconds);
                render();
            };
            (void)reach_open_with_set_open(open_with, 1);
            render();
            step(0.05);
            reach_feature_surface_geometry geometry = {};
            ops->surface_geometry(capsule, &geometry);
            const float x = geometry.visible_bounds.x + geometry.visible_bounds.width * 0.5f;
            const float y = geometry.visible_bounds.y + geometry.visible_bounds.height * 0.5f;
            send_pointer(ops, capsule,
                         make_pointer_event(REACH_POINTER_EVENT_MOVE,
                                            REACH_POINTER_COORDINATE_SCREEN, x, y));
            for (size_t round = 0; round < 12; ++round)
            {
                reach_pointer_event wheel = make_pointer_event(
                    REACH_POINTER_EVENT_WHEEL, REACH_POINTER_COORDINATE_SCREEN, x, y);
                wheel.wheel_delta = -120;
                send_pointer(ops, capsule, wheel);
                step(0.01);
            }
            step(0.6);
            (void)reach_open_with_set_open(open_with, 0);
            render();
            tick_presented_surface(host, id, 0.6);
        }
    }
    expect_true(presentation_render_failures == 0, "every Open With render stays valid");
    expect_true(presentation_max_groups >= REACH_FILE_HANDLER_CAPACITY,
                "Open With rendered every handler row");
    reach_open_with_attach(open_with, nullptr, nullptr);
    reach_file_open_service_destroy(service);
    reach_host_destroy_registered_features(host);
}

static reach_result fake_widgets_clock_sample(reach_clock_source *source,
                                              reach_clock_sample *out_sample)
{
    (void)source;
    *out_sample = {};
    out_sample->year = 2026;
    out_sample->month = 8;
    out_sample->day = 31;
    out_sample->weekday = 1;
    out_sample->hour = 23;
    out_sample->minute = 59;
    return REACH_OK;
}

static reach_host widgets_render_host;

static void test_desktop_widgets_render_worst_case(void)
{
    reach_host *host = &widgets_render_host;
    expect_true(reach_host_init_feature_registry(host) == REACH_OK &&
                    reach_host_create_registered_features(host) == REACH_OK,
                "registered features are available for desktop widgets");

    reach_clock_port clock_port = reach_test_stub_clock_port();
    clock_port.source = reinterpret_cast<reach_clock_source *>(1);
    clock_port.ops.sample_local = fake_widgets_clock_sample;
    reach_clock *clock = nullptr;
    expect_true(reach_clock_create(clock_port, &clock) == REACH_OK,
                "a fixed clock is available for desktop widgets");
    (void)reach_clock_tick(clock);

    const reach_surface_id id =
        reach_host_find_surface(host, reach_surface_key_for<reach_widgets>());
    reach_feature_runtime *runtime = &host->feature_runtimes[id];
    const reach_feature_definition *definition = runtime->definition;
    reach_widgets *widgets = reach_host_feature_capsule<reach_widgets>(host, id);
    reach_feature_dependencies dependencies = {};
    dependencies.clock = clock;
    (void)definition->lifecycle.attach(runtime->capsule, &dependencies);

    const int32_t columns[] = {0, 460, 920};
    const int32_t rows[] = {0, 420, 840};
    (void)reach_widgets_set_enabled(widgets, REACH_DESKTOP_WIDGET_MASK);
    reach_feature_tick_result tick = {};
    definition->capsule_ops->tick(runtime->capsule, 0.0, &tick);

    const char *label = "desktop widgets render within budget";
    reach_render_command_buffer_storage storage;
    reach_render_command_buffer *commands = storage.get();
    size_t max_commands = 0;
    size_t max_groups = 0;
    auto render = [&](const reach_feature_surface_context &ctx)
    {
        reach_render_command_buffer_clear(commands);
        reach_result result =
            definition->surface_ops->append_render_commands(runtime->capsule, &ctx, commands);
        expect_true(result == REACH_OK && commands->count < REACH_MAX_RENDER_COMMANDS &&
                        commands->group_count <= REACH_MAX_RENDER_GROUPS &&
                        reach_render_command_buffer_validate_groups(commands) == REACH_OK,
                    label);
        if (commands->count > max_commands)
            max_commands = commands->count;
        if (commands->group_count > max_groups)
            max_groups = commands->group_count;
    };

    const float dpis[] = {1.0f, 1.25f, 1.5f, 2.0f};
    const reach_rect_f32 monitors[] = {{0.0f, 0.0f, 3840.0f, 2160.0f},
                                       {-1920.0f, 0.0f, 1920.0f, 1080.0f},
                                       {0.0f, 0.0f, 360.0f, 280.0f}};
    for (int32_t pass = 0; pass <= REACH_WIDGET_SIZE_COUNT; ++pass)
    {
        const bool free_size = pass == REACH_WIDGET_SIZE_COUNT;
        (void)reach_widgets_set_free_size(widgets, free_size);
        for (size_t index = 0; index < REACH_MAX_DESKTOP_WIDGETS; ++index)
        {
            const auto *widget = reach_widget_definition_at(index);
            const auto size = static_cast<reach_widget_size>(pass);
            const reach_widget_dimensions dimensions =
                free_size
                    ? widget->free.maximum
                    : reach_widget_size_dimensions(
                          reach_widget_offers_size(widget, size) ? size : widget->default_size);
            (void)reach_widgets_set_placement(
                widgets, index,
                {columns[index % 3], rows[index / 3], dimensions.width, dimensions.height});
        }
        for (float dpi : dpis)
        {
            for (reach_rect_f32 monitor : monitors)
            {
                host->layout_dpi_scale = dpi;
                presentation_contexts contexts = make_presentation_contexts(dpi, monitor);
                (void)definition->surface_ops->arrange(runtime->capsule, &contexts.base);
                render(contexts.base);

                reach_rect_f32 regions[REACH_MAX_DESKTOP_WIDGETS] = {};
                if (definition->capsule_ops->input_regions(runtime->capsule, regions,
                                                           REACH_MAX_DESKTOP_WIDGETS) == 0)
                    continue;
                const reach_rect_f32 card = regions[0];
                float x = monitor.x + card.x + card.width * 0.5f;
                float y = monitor.y + card.y + card.height * 0.5f;
                const reach_feature_capsule_ops *ops = definition->capsule_ops;
                send_pointer(ops, runtime->capsule,
                             make_pointer_event(REACH_POINTER_EVENT_DOWN,
                                                REACH_POINTER_COORDINATE_SCREEN, x, y));
                send_pointer(ops, runtime->capsule,
                             make_pointer_event(REACH_POINTER_EVENT_MOVE,
                                                REACH_POINTER_COORDINATE_SCREEN, x + 460.0f * dpi,
                                                y));
                reach_test_motion_clock_advance(0.1);
                definition->capsule_ops->tick(runtime->capsule, 0.1, &tick);
                render(contexts.base);
                send_pointer(ops, runtime->capsule,
                             make_pointer_event(REACH_POINTER_EVENT_UP,
                                                REACH_POINTER_COORDINATE_SCREEN, x + 460.0f * dpi,
                                                y));
                render(contexts.base);
                if (const auto commit = definition->commit_config; commit != nullptr)
                {
                    (void)commit(runtime->capsule);
                }
            }
        }
    }
    expect_true(max_commands > 0 && max_groups == REACH_MAX_DESKTOP_WIDGETS + 7,
                "the worst case includes every card and the drop preview");
    definition->lifecycle.detach(runtime->capsule);
    reach_host_destroy_registered_features(host);
    reach_clock_destroy(clock);
}

static constexpr size_t fake_desktop_items_total = 2 * REACH_MAX_DESKTOP_ITEMS;

static reach_result fake_desktop_items_list(reach_desktop_items_source *,
                                            reach_desktop_item *out_items, size_t capacity,
                                            size_t *out_count)
{
    *out_count = fake_desktop_items_total;
    for (size_t index = 0; index < std::min(capacity, fake_desktop_items_total); ++index)
    {
        reach_desktop_item &item = out_items[index];
        item.kind = REACH_DESKTOP_ITEM_FILE;
        for (size_t at = 0; at + 1 < REACH_DESKTOP_ITEM_TEXT_CAPACITY; ++at)
        {
            item.name[at] = at % 12 == 11 ? ' ' : 'W';
            item.path[at] = (uint16_t)('a' + (index >> (at % 8)) % 26);
        }
    }
    return REACH_OK;
}

static reach_result fake_desktop_items_start_watch(reach_desktop_items_source *,
                                                   void (*changed_on_worker)(void *user),
                                                   void *user)
{
    changed_on_worker(user);
    return REACH_OK;
}

static reach_result fake_desktop_items_load(reach_desktop_items_source *, reach_desktop_placement *,
                                            size_t, size_t *out_count)
{
    *out_count = 0;
    return REACH_OK;
}

static reach_result fake_desktop_items_save(reach_desktop_items_source *,
                                            const reach_desktop_placement *, size_t)
{
    return REACH_OK;
}

static void fake_desktop_items_release(reach_desktop_items_source *)
{
}

struct fake_desktop_items_notice
{
    std::promise<void> listed;
    std::atomic<bool> notified{false};
};

static void fake_desktop_items_notify(void *user)
{
    auto *notice = static_cast<fake_desktop_items_notice *>(user);
    if (!notice->notified.exchange(true))
    {
        notice->listed.set_value();
    }
}

static void test_desktop_icons_render_worst_case(void)
{
    reach_desktop_items_port port = reach_test_stub_desktop_items_port();
    port.ops.list_on_worker = fake_desktop_items_list;
    port.ops.start_watch = fake_desktop_items_start_watch;
    port.ops.stop_watch = fake_desktop_items_release;
    port.ops.load_placements_on_worker = fake_desktop_items_load;
    port.ops.save_placements_on_worker = fake_desktop_items_save;
    fake_desktop_items_notice notice = {};
    reach_desktop_items *items = nullptr;
    expect_true(reach_desktop_items_create(port, fake_desktop_items_notify, &notice, &items) ==
                    REACH_OK,
                "a full desktop is available for desktop icons");
    reach_desktop_items_start(items);

    reach_desktop_icons *icons = nullptr;
    (void)reach_desktop_icons_create(&icons);
    reach_desktop_icons_attach_services(icons, items, nullptr, nullptr, nullptr);
    (void)reach_desktop_icons_set_enabled(icons, 1);
    notice.listed.get_future().wait();

    const reach_feature_capsule_ops *ops = reach_desktop_icons_capsule_ops();
    const reach_feature_surface_ops *surface = reach_desktop_icons_surface_ops();
    reach_feature_tick_result tick = {};
    ops->tick(icons, 0.0, &tick);

    reach_render_command_buffer_storage storage;
    reach_render_command_buffer *commands = storage.get();
    size_t max_groups = 0;
    size_t max_expected_groups = 0;
    for (float dpi : {1.0f, 1.25f, 1.5f, 2.0f})
    {
        for (reach_rect_f32 monitor : {reach_rect_f32{0.0f, 0.0f, 3840.0f, 2160.0f},
                                       reach_rect_f32{-1920.0f, 0.0f, 1920.0f, 1080.0f},
                                       reach_rect_f32{0.0f, 0.0f, 160.0f, 120.0f}})
        {
            presentation_contexts contexts = make_presentation_contexts(dpi, monitor);
            (void)surface->arrange(icons, &contexts.base);
            for (reach_desktop_icon &icon : icons->list)
            {
                icon.selected = true;
            }
            icons->gesture = REACH_DESKTOP_ICONS_DRAG;
            reach_desktop_icons_aim(icons);
            icons->aim_shown = true;
            reach_motion_set(&icons->aim_opacity, 1.0f);
            size_t placed = 0;
            size_t outlined = 0;
            for (const reach_desktop_icon &icon : icons->list)
            {
                placed += icon.cell.placed != 0;
                outlined += icon.target.placed != 0;
            }
            const size_t expected_groups =
                2 * placed + outlined + (icons->more.cell.placed != 0 ? 1 : 0);
            max_expected_groups =
                expected_groups > max_expected_groups ? expected_groups : max_expected_groups;
            reach_render_command_buffer_clear(commands);
            const reach_result result =
                surface->append_render_commands(icons, &contexts.base, commands);
            expect_true(result == REACH_OK && commands->count < REACH_MAX_RENDER_COMMANDS &&
                            commands->group_count == expected_groups &&
                            commands->group_count <= REACH_MAX_RENDER_GROUPS &&
                            reach_render_command_buffer_validate_groups(commands) == REACH_OK,
                        "a full desktop of icons renders within budget");
            reach_desktop_icons_stop_gesture(icons);
            max_groups = commands->group_count > max_groups ? commands->group_count : max_groups;
            reach_rect_f32 regions[REACH_PLATFORM_WINDOW_MAX_INPUT_REGIONS] = {};
            (void)ops->input_regions(icons, regions, REACH_PLATFORM_WINDOW_MAX_INPUT_REGIONS);
        }
    }
    expect_true(max_groups == max_expected_groups && max_expected_groups > 0,
                "the worst case includes every placed icon, drop outline and overflow cell");
    reach_desktop_icons_destroy(icons);
    reach_desktop_items_destroy(items);
}

static int32_t rect_i32_is(reach_rect_i32 rect, int32_t left, int32_t top, int32_t right,
                           int32_t bottom)
{
    return rect.left == left && rect.top == top && rect.right == right && rect.bottom == bottom;
}

static void test_work_area_claims_merge_per_monitor(void)
{
    const reach_rect_i32 monitor = {0, 0, 1920, 1080};
    reach_host_work_area_claim claims[3] = {};
    claims[0] = {1, REACH_LAYOUT_RESERVATION_TOP, 47.2f, monitor};
    claims[1] = {1, REACH_LAYOUT_RESERVATION_BOTTOM, 1010.6f, monitor};
    expect_true(rect_i32_is(reach_host_merge_work_area(monitor, claims, 2), 0, 48, 1920, 1010),
                "merge keeps top and bottom claims");

    claims[0].active = 0;
    claims[1].edge_value = 1000.0f;
    expect_true(rect_i32_is(reach_host_merge_work_area(monitor, claims, 2), 0, 0, 1920, 1000),
                "inactive claim does not reset other claims");

    claims[1].active = 0;
    expect_true(rect_i32_is(reach_host_merge_work_area(monitor, claims, 2), 0, 0, 1920, 1080),
                "inactive claim releases edge");

    claims[2] = {1, REACH_LAYOUT_RESERVATION_BOTTOM, 900.0f, {1920, 0, 3840, 1080}};
    expect_true(rect_i32_is(reach_host_merge_work_area(monitor, claims, 3), 0, 0, 1920, 1080),
                "claim for another monitor is ignored");

    expect_true(rect_i32_is(reach_host_merge_work_area(monitor, nullptr, 0), 0, 0, 1920, 1080),
                "no claims leave the whole monitor");
}

static reach_host stage_render_host;

static void test_stage_compositor_tiles_render_worst_case(void)
{
    reach_host *host = &stage_render_host;
    init_host_registry(host);
    expect_true(reach_host_create_registered_features(host) == REACH_OK,
                "registered features are available for Stage tiles");
    reach_host_init_layout(host);
    const reach_surface_id id = reach_host_find_surface<reach_stage>(host);
    reach_feature_runtime *runtime = &host->feature_runtimes[id];
    const reach_feature_definition *definition = runtime->definition;
    reach_stage *stage = reach_host_feature_capsule<reach_stage>(host, id);

    static uint16_t title[260];
    for (size_t at = 0; at + 1 < 260; ++at)
        title[at] = (uint16_t)('a' + at % 26);
    static reach_stage_open_window windows[REACH_STAGE_MAX_TILES];
    const size_t count = REACH_STAGE_MAX_TILES;
    const char *label = "Stage renders every tracked window on the compositor within budget";
    const float dpis[] = {1.0f, 2.0f};
    const reach_rect_f32 monitors[] = {{0.0f, 0.0f, 3840.0f, 2160.0f},
                                       {0.0f, 0.0f, 1280.0f, 720.0f}};
    for (float dpi : dpis)
    {
        for (reach_rect_f32 monitor : monitors)
        {
            for (size_t index = 0; index < count; ++index)
            {
                reach_stage_open_window *window = &windows[index];
                *window = {};
                window->window = 0x1000 + index * 4;
                window->label = title;
                window->icon_id = 7000 + index;
                window->offscreen = index % 3 == 0;
                window->frame = reach_rect_f32{monitor.x + (float)(index % 7) * 40.0f,
                                               monitor.y + (float)(index % 5) * 30.0f,
                                               monitor.width * 0.6f, monitor.height * 0.6f};
            }
            reach_feature_surface_context ctx = make_presentation_contexts(dpi, monitor).base;
            ctx.visible_bounds = monitor;
            ctx.retained_supported = 1;
            ctx.window_thumbnails_supported = 1;
            size_t thumbnails = 0;
            auto render = [&]
            {
                (void)definition->surface_ops->arrange(runtime->capsule, &ctx);
                reach_render_command_buffer_storage storage;
                reach_render_command_buffer *commands = storage.get();
                reach_render_command_buffer_clear(commands);
                expect_true(definition->surface_ops->append_render_commands(runtime->capsule, &ctx,
                                                                            commands) == REACH_OK,
                            label);
                expect_true(commands->group_count <= REACH_MAX_RENDER_GROUPS &&
                                commands->count <= REACH_MAX_RENDER_COMMANDS &&
                                reach_render_command_buffer_validate_groups(commands) == REACH_OK,
                            label);
                for (size_t index = 0; index < commands->count; ++index)
                    thumbnails +=
                        commands->commands[index].type == REACH_RENDER_COMMAND_WINDOW_THUMBNAIL;
            };
            auto step = [&](double seconds)
            {
                tick_presented_surface(host, id, seconds);
                render();
            };

            expect_true(reach_stage_open(stage, monitor, dpi, windows, count) == REACH_OK, label);
            render();
            step(0.05);
            step(0.6);
            reach_rect_f32 close = reach_stage_tile_close_button_rect(stage, 1);
            send_pointer(
                definition->capsule_ops, runtime->capsule,
                make_pointer_event(REACH_POINTER_EVENT_MOVE, REACH_POINTER_COORDINATE_SCREEN,
                                   close.x + close.width * 0.5f, close.y + close.height * 0.5f));
            step(0.02);
            expect_true(reach_stage_update_windows(stage, &windows[count - 1], 1), label);
            render();
            step(0.05);
            reach_stage_begin_close(stage);
            render();
            step(0.05);
            reach_stage_force_close(stage);
            expect_true(thumbnails > 0, label);
        }
    }
}

static reach_result fake_notification_start(void *userdata,
                                            const reach_notification_listener_callbacks *callbacks)
{
    *static_cast<reach_notification_listener_callbacks *>(userdata) = *callbacks;
    return REACH_OK;
}

static reach_notification_listener_port
fake_notification_listener(reach_notification_listener_callbacks *callbacks)
{
    reach_notification_listener_port port = reach_test_stub_notification_listener_port();
    port.userdata = callbacks;
    port.start = fake_notification_start;
    return port;
}

static void fill_wide_text(uint16_t *text, size_t capacity)
{
    for (size_t at = 0; at + 1 < capacity; ++at)
        text[at] = 'W';
    text[capacity - 1] = 0;
}

static void test_notification_popups_render_worst_case(void)
{
    reach_host *host = &presentation_render_host;
    reach_host_init_feature_registry(host);
    const auto id = reach_host_find_surface<reach_notification_popups>(host);

    auto change = std::make_unique<reach_notification_change>();
    change->kind = REACH_NOTIFICATION_ADDED;
    fill_wide_text(change->record.app_name, REACH_NOTIFICATION_APP_NAME_CAPACITY);
    for (auto &line : change->record.lines)
        fill_wide_text(line, REACH_NOTIFICATION_LINE_CAPACITY);
    change->record.line_count = REACH_NOTIFICATION_LINE_COUNT;

    for (float dpi : {1.0f, 1.25f, 1.5f, 2.0f})
    {
        char label[96] = {};
        snprintf(label, sizeof(label), "worst-case notification cards render at %.2fx", dpi);
        expect_true(reach_host_create_registered_features(host) == REACH_OK, label);
        reach_host_init_layout(host);
        host->layout_dpi_scale = dpi;
        reach_notification_popups *popups =
            reach_host_feature_capsule<reach_notification_popups>(host, id);

        reach_notification_listener_callbacks callbacks = {};
        reach_notification_service *service = nullptr;
        expect_true(reach_notification_service_create(fake_notification_listener(&callbacks),
                                                      reach_test_stub_system_sound_port(), nullptr,
                                                      nullptr, nullptr, &service) == REACH_OK &&
                        reach_notification_service_start(service) == REACH_OK,
                    label);
        reach_notification_service_set_enabled(service, 1);
        for (uint32_t added = 1; added <= REACH_NOTIFICATION_POPUPS_CARD_CAPACITY + 999; ++added)
        {
            change->record.id = added;
            callbacks.changed_any_thread(callbacks.user, change.get());
        }
        reach_notification_popups_attach_services(popups, service, nullptr, nullptr);

        tick_presented_surface(host, id, 0.05);
        const reach_notification_popups_state *state = reach_notification_popups_state_ptr(popups);
        expect_true(state->card_count == REACH_NOTIFICATION_POPUPS_CARD_CAPACITY &&
                        state->folded_count == 999,
                    label);
        (void)reach_notification_popups_set_hovered(popups, 0, 1);

        const auto contexts =
            make_presentation_contexts(dpi, {0.0f, 0.0f, 1920.0f * dpi, 1080.0f * dpi});
        render_flat_surface(host, id, contexts.top, label);
        for (double seconds : {0.05, 0.6, 4.5, 0.05})
        {
            render_presented_surface(host, id, contexts.top, label);
            tick_presented_surface(host, id, seconds);
        }
        render_presented_surface(host, id, contexts.base, label);

        reach_notification_popups_attach_services(popups, nullptr, nullptr, nullptr);
        reach_notification_service_destroy(service);
        reach_host_destroy_registered_features(host);
    }
}

static void scroll_notification_list_to(reach_host *host, reach_surface_id id, float target)
{
    reach_feature_runtime *runtime = &host->feature_runtimes[id];
    const auto *panel = static_cast<const reach_notification_list_panel *>(runtime->capsule);
    const reach_notification_list_state *state = reach_notification_list_panel_state_ptr(panel);
    for (int step = 0; step < 2000 && reach_scroll_view_position(&state->scroll) < target; ++step)
    {
        reach_pointer_event wheel = {};
        wheel.kind = REACH_POINTER_EVENT_WHEEL;
        wheel.coordinate_space = REACH_POINTER_COORDINATE_SURFACE_LOCAL;
        wheel.surface_relation = REACH_POINTER_SURFACE_INSIDE;
        wheel.wheel_delta = -120;
        wheel.x = (int32_t)(state->viewport.x + state->viewport.width * 0.5f);
        wheel.y = (int32_t)(state->viewport.y + state->viewport.height * 0.5f);
        reach_capsule_pointer_result result = {};
        runtime->definition->capsule_ops->handle_pointer(runtime->capsule, &wheel, &result);
    }
    expect_true(reach_scroll_view_position(&state->scroll) >= target,
                "the notification list scrolls through all of its rows");
}

static void test_notification_list_render_worst_case(void)
{
    reach_host *host = &presentation_render_host;
    reach_host_init_feature_registry(host);
    const auto id = reach_host_find_surface<reach_notification_list_panel>(host);

    auto change = std::make_unique<reach_notification_change>();
    change->kind = REACH_NOTIFICATION_ADDED;
    fill_wide_text(change->record.aumid, REACH_NOTIFICATION_AUMID_CAPACITY);
    fill_wide_text(change->record.app_name, REACH_NOTIFICATION_APP_NAME_CAPACITY);
    for (auto &line : change->record.lines)
        fill_wide_text(line, REACH_NOTIFICATION_LINE_CAPACITY);
    change->record.line_count = REACH_NOTIFICATION_LINE_COUNT;

    for (float dpi : {1.0f, 1.25f, 1.5f, 2.0f})
    {
        for (int32_t one_app : {0, 1})
        {
            char label[96] = {};
            snprintf(label, sizeof(label), "worst-case notification list (%s) renders at %.2fx",
                     one_app ? "one app" : "200 apps", dpi);
            expect_true(reach_host_create_registered_features(host) == REACH_OK, label);
            reach_host_init_layout(host);
            host->layout_dpi_scale = dpi;
            auto *panel = reach_host_feature_capsule<reach_notification_list_panel>(host, id);

            reach_notification_listener_callbacks callbacks = {};
            reach_notification_service *service = nullptr;
            expect_true(reach_notification_service_create(fake_notification_listener(&callbacks),
                                                          reach_test_stub_system_sound_port(),
                                                          nullptr, nullptr, nullptr,
                                                          &service) == REACH_OK &&
                            reach_notification_service_start(service) == REACH_OK,
                        label);
            for (uint32_t added = 1; added <= REACH_NOTIFICATION_LIST_CAPACITY; ++added)
            {
                change->record.id = added;
                change->record.aumid[0] = one_app ? 'W' : (uint16_t)(0x4E00 + added);
                callbacks.changed_any_thread(callbacks.user, change.get());
            }
            reach_notification_list_panel_attach_services(panel, service, nullptr, nullptr);
            (void)reach_notification_list_panel_set_open(panel, 1);

            const auto contexts =
                make_presentation_contexts(dpi, {0.0f, 0.0f, 1920.0f * dpi, 1080.0f * dpi});
            const reach_notification_list_state *state =
                reach_notification_list_panel_state_ptr(panel);
            render_presented_surface(host, id, contexts.top, label);
            if (one_app)
            {
                expect_true(state->row_count == 5 &&
                                reach_notification_list_panel_expand(panel, state->rows[0].app_key),
                            label);
                render_presented_surface(host, id, contexts.top, label);
                expect_true(state->row_count == REACH_NOTIFICATION_LIST_CAPACITY + 1, label);
            }
            else
            {
                expect_true(state->row_count == REACH_NOTIFICATION_LIST_CAPACITY * 2, label);
            }

            const float end = state->content_height - state->viewport.height;
            expect_true(state->viewport.height > 0.0f && end > 0.0f, label);
            scroll_notification_list_to(host, id, end * 0.5f);
            render_presented_surface(host, id, contexts.top, label);
            tick_presented_surface(host, id, 0.6);
            render_flat_surface(host, id, contexts.top, label);
            scroll_notification_list_to(host, id, end - 1.0f);
            render_presented_surface(host, id, contexts.top, label);
            tick_presented_surface(host, id, 0.6);
            render_flat_surface(host, id, contexts.top, label);

            (void)reach_notification_list_panel_set_open(panel, 0);
            tick_presented_surface(host, id, 0.01);
            render_presented_surface(host, id, contexts.top, label);
            tick_presented_surface(host, id, 0.6);
            expect_true(state->rows == nullptr && state->row_count == 0, label);

            reach_notification_list_panel_attach_services(panel, nullptr, nullptr, nullptr);
            reach_notification_service_destroy(service);
            reach_host_destroy_registered_features(host);
        }
    }
}

int main(void)
{
    test_work_area_claims_merge_per_monitor();
    test_close_handoff_readiness_waits_for_observed_restore();
    test_order_invalidation_rechains_without_replaying_visibility();
    test_app_band_surface_does_not_invalidate_topmost_order();
    test_window_manipulation_relevance_survives_unavailable_pointer();
    test_window_manipulation_tracks_pointer_monitor_membership();
    test_scaled_presentation_keeps_native_envelope_stationary();
    test_presentation_extent_covers_spring_overshoot();
    test_window_state_commits_terminal_subpixel_position();
    test_popup_pointer_coordinates_are_surface_local();
    test_popup_activation_uses_owner_identity();
    test_power_popup_resolves_its_exact_top_bar_owner();
    test_window_list_region_crossing_uses_the_observed_point();
    test_captured_release_precedes_exclusive_popup();
    test_popup_trigger_press_bypasses_unrelated_open_popup();
    test_foreground_reconciles_after_window_discovery();
    test_focus_restore_follows_the_close_intent();
    test_every_dismissable_surface_reaches_the_shared_close_path();
    test_every_popup_names_the_control_that_holds_it_open();
    test_registered_feature_lifecycle();
    test_registered_surface_input_passthrough();
    test_frame_scheduling_does_not_present_a_closed_surface();
    test_popup_surface_retains_presentation();
    test_registered_surface_frame_uses_declared_anchor();
    test_forced_bars_hold_through_a_closing_stage();
    test_bar_conditions_sync_once_from_host_state();
    test_dropped_bar_enter_reveals_after_manipulation_clears();
    test_dropped_bar_enter_is_discarded_by_leave_or_committed_hide();
    test_bar_visibility_request_reconciles_idle_top_bar();
    test_top_bar_push_moves_windows_without_overlay();
    test_top_bar_overlay_never_moves_windows();
    test_top_bar_overlay_releases_an_active_push();
    test_switcher_publishes_arranged_surface_geometry();
    test_system_stats_change_repaints_without_relayout();
    test_feature_tick_redraw_marks_only_its_own_surface();
    test_shared_presentations_render_worst_case();
    test_max_items_and_pressed_states_render_worst_case();
    test_quick_settings_section_motion_renders_worst_case();
    test_launcher_result_motion_renders_worst_case();
    test_clipboard_card_motion_renders_worst_case();
    test_open_with_renders_worst_case();
    test_desktop_widgets_render_worst_case();
    test_notification_popups_render_worst_case();
    test_notification_list_render_worst_case();
    test_desktop_icons_render_worst_case();
    test_stage_compositor_tiles_render_worst_case();

    if (failures != 0)
    {
        fprintf(stderr, "%d host layout test failure(s)\n", failures);
        return 1;
    }
    printf("host layout tests passed\n");
    return 0;
}
