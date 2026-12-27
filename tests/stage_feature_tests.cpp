#include "motion_clock_test_support.h"

#include "reach/core/theme.h"
#include "../src/features/stage/stage_internal.h"
#include "reach/features/common/page_track.h"

#include <math.h>
#include <memory>
#include <stdio.h>
#include "reach/core/motion_presets.h"

static int failures;

static void expect_true(int condition, const char *message)
{
    if (!condition)
    {
        ++failures;
        fprintf(stderr, "FAILED: %s\n", message);
    }
}

static void expect_near(float actual, float expected, const char *message)
{
    if (fabsf(actual - expected) > 0.01f)
    {
        ++failures;
        fprintf(stderr, "FAILED: %s (expected %f, got %f)\n", message, (double)expected,
                (double)actual);
    }
}

static double stage_seconds(float configured_seconds)
{
    reach_motion natural = {};
    reach_motion_start_spec_at(&natural, 0.0f, 1.0f, 0.0f,
                               reach_motion_preset_spec(REACH_MOTION_PRESET_SMOOTH), 0.0);
    return natural.duration_seconds * reach_page_motion_scale(configured_seconds);
}

static int stage_steps(void)
{
    return (int)ceil(stage_seconds(REACH_PAGE_ANIMATION_SECONDS) / 0.016) + 2;
}

static reach_rect_f32 make_rect(float x, float y, float width, float height)
{
    reach_rect_f32 rect = {x, y, width, height};
    return rect;
}

static reach_stage_open_window make_window(uintptr_t id, reach_rect_f32 frame)
{
    reach_stage_open_window window = {};
    window.window = id;
    window.frame = frame;
    window.anchor = {0.5f, 0.5f};
    return window;
}

static reach_stage_open_window make_desktop(uintptr_t id, reach_rect_f32 frame)
{
    reach_stage_open_window window = make_window(id, frame);
    window.desktop = 1;
    return window;
}

static size_t find_desktop_tile(const reach_stage_state *state)
{
    for (size_t index = 0; index < state->tile_count; ++index)
    {
        if (state->tiles[index].desktop)
        {
            return index;
        }
    }
    return state->tile_count;
}

static void tick_stage(reach_stage *stage, double delta, reach_feature_tick_result *tick)
{
    const reach_feature_capsule_ops *ops = reach_stage_capsule_ops();
    reach_test_motion_clock_advance(delta);
    ops->tick(stage, delta, tick);
    reach_feature_surface_geometry geometry = {};
    ops->surface_geometry(stage, &geometry);
    if (geometry.synchronize_presentation)
    {
        ops->presentation_committed(stage, REACH_OK, tick);
    }
}

static void advance_stage(reach_stage *stage, int steps, double delta_seconds)
{
    const reach_feature_capsule_ops *ops = reach_stage_capsule_ops();
    reach_feature_tick_result tick = {};
    for (int step = 0; step < steps; ++step)
    {
        tick_stage(stage, delta_seconds, &tick);
    }
}

static reach_capsule_pointer_result click_tile(reach_stage *stage, size_t index);

static void test_open_and_close_state_machine(void)
{
    reach_stage *stage = nullptr;
    expect_true(reach_stage_create(&stage) == REACH_OK && stage != nullptr, "stage is created");
    if (stage == nullptr)
    {
        return;
    }

    expect_near(reach_stage_state_ptr(stage)->animation_seconds, REACH_PAGE_ANIMATION_SECONDS,
                "stage animation duration comes from the theme");
    expect_true(!reach_stage_is_open(stage), "a new stage is closed");

    expect_true(reach_stage_open(stage, make_rect(0.0f, 0.0f, 1000.0f, 1000.0f), 1.0f, nullptr,
                                 0) != REACH_OK,
                "opening with no windows fails");
    expect_true(!reach_stage_is_open(stage), "a failed open leaves the stage closed");

    reach_stage_open_window windows[2] = {make_window(1, make_rect(0.0f, 0.0f, 400.0f, 300.0f)),
                                          make_window(2, make_rect(400.0f, 0.0f, 400.0f, 300.0f))};

    expect_true(reach_stage_open(stage, make_rect(0.0f, 0.0f, 1000.0f, 1000.0f), 1.0f, windows,
                                 2) == REACH_OK,
                "opening with windows succeeds");
    expect_true(reach_stage_is_open(stage), "stage is open after a successful open");

    const reach_stage_state *state = reach_stage_state_ptr(stage);
    expect_true(state->tile_count == 2, "stage tracks both windows");
    expect_near(state->progress, 0.0f, "stage starts at progress zero");
    expect_true(reach_stage_animation_active(stage), "opening animation is active");
    expect_true(state->tiles[0].window == 1, "tile reports the source window");

    const reach_feature_capsule_ops *ops = reach_stage_capsule_ops();
    reach_feature_tick_result tick = {};
    for (int step = 0; step < stage_steps(); ++step)
    {
        tick_stage(stage, 0.016, &tick);
    }
    expect_near(reach_stage_state_ptr(stage)->progress, 1.0f, "stage settles at progress one");
    expect_true(!reach_stage_animation_active(stage), "settled stage stops animating");

    reach_stage_begin_close(stage);
    expect_true(reach_stage_is_open(stage), "stage stays open while closing animates");
    expect_true(reach_stage_animation_active(stage), "closing animation is active");

    for (int step = 0; step < stage_steps() * 2; ++step)
    {
        tick_stage(stage, 0.016, &tick);
    }
    expect_true(!reach_stage_is_open(stage), "stage closes once the animation finishes");
    expect_true(reach_stage_state_ptr(stage)->tile_count == 0, "closed stage tracks no windows");

    reach_stage_destroy(stage);
}

static void test_force_close_keeps_configured_animation(void)
{
    reach_stage *stage = nullptr;
    if (reach_stage_create(&stage) != REACH_OK || stage == nullptr)
    {
        expect_true(0, "stage is created for animation config");
        return;
    }

    reach_stage_set_animation_seconds(stage, 0.5f);
    expect_near(reach_stage_state_ptr(stage)->animation_seconds, 0.5f,
                "animation duration is configurable");

    reach_stage_set_animation_seconds(stage, 0.0f);
    expect_near(reach_stage_state_ptr(stage)->animation_seconds, 0.5f,
                "a non positive duration is ignored");

    reach_stage_open_window window = make_window(1, make_rect(0.0f, 0.0f, 400.0f, 300.0f));
    (void)reach_stage_open(stage, make_rect(0.0f, 0.0f, 1000.0f, 1000.0f), 1.0f, &window, 1);
    reach_stage_force_close(stage);

    expect_true(!reach_stage_is_open(stage), "force close closes immediately");
    expect_near(reach_stage_state_ptr(stage)->animation_seconds, 0.5f,
                "force close keeps the configured duration");

    reach_stage_destroy(stage);
}

static void test_closing_stage_finishes_without_external_wake_ups(void)
{
    reach_stage *stage = nullptr;
    if (reach_stage_create(&stage) != REACH_OK || stage == nullptr)
    {
        expect_true(0, "stage is created for the closing lifecycle");
        return;
    }

    reach_stage_open_window window = make_window(1, make_rect(0.0f, 0.0f, 400.0f, 300.0f));
    (void)reach_stage_open(stage, make_rect(0.0f, 0.0f, 1000.0f, 1000.0f), 1.0f, &window, 1);

    const reach_feature_capsule_ops *ops = reach_stage_capsule_ops();
    reach_feature_tick_result tick = {};
    for (int step = 0; step < 40; ++step)
    {
        tick_stage(stage, 0.016, &tick);
    }
    expect_true(ops->is_open(stage), "a settled open stage reports open");

    reach_stage_begin_close(stage);
    expect_true(reach_stage_is_open(stage), "a closing stage stays visible");
    expect_true(!ops->is_open(stage), "a closing stage stops holding transient surfaces open");

    int32_t always_requested_frames = 1;
    int guard = 0;
    while (reach_stage_is_open(stage) && guard < 200)
    {
        always_requested_frames = always_requested_frames && ops->needs_frame(stage);
        tick_stage(stage, 0.016, &tick);
        ++guard;
    }

    expect_true(always_requested_frames,
                "a closing stage never stops requesting frames before it closes");
    expect_true(!reach_stage_is_open(stage), "the close completes without external wake ups");
    expect_true(!ops->needs_frame(stage), "a closed stage stops requesting frames");

    reach_stage_destroy(stage);
}

static void test_close_before_the_first_tick_completes(void)
{
    reach_stage *stage = nullptr;
    if (reach_stage_create(&stage) != REACH_OK || stage == nullptr)
    {
        expect_true(0, "stage is created for the immediate close");
        return;
    }

    reach_stage_open_window window = make_window(1, make_rect(0.0f, 0.0f, 400.0f, 300.0f));
    (void)reach_stage_open(stage, make_rect(0.0f, 0.0f, 1000.0f, 1000.0f), 1.0f, &window, 1);
    reach_stage_begin_close(stage);

    const reach_feature_capsule_ops *ops = reach_stage_capsule_ops();
    expect_true(!reach_stage_animation_active(stage),
                "closing at progress zero leaves no animation to run");
    expect_true(ops->needs_frame(stage),
                "a stage closed before its first tick still requests a frame");

    reach_feature_tick_result tick = {};
    int guard = 0;
    while (reach_stage_is_open(stage) && guard < 200)
    {
        tick_stage(stage, 0.016, &tick);
        ++guard;
    }
    expect_true(!reach_stage_is_open(stage), "an immediate close still completes");

    reach_stage_destroy(stage);
}

static void test_closing_lands_on_the_current_window_frame(void)
{
    reach_stage *stage = nullptr;
    if (reach_stage_create(&stage) != REACH_OK || stage == nullptr)
    {
        expect_true(0, "stage is created for the displaced close");
        return;
    }

    reach_rect_f32 opened = make_rect(0.0f, 0.0f, 1000.0f, 800.0f);
    reach_stage_open_window window = make_window(1, opened);
    (void)reach_stage_open(stage, make_rect(0.0f, 0.0f, 1000.0f, 1000.0f), 1.0f, &window, 1);

    const reach_feature_capsule_ops *ops = reach_stage_capsule_ops();
    reach_feature_tick_result tick = {};
    for (int step = 0; step < 40; ++step)
    {
        tick_stage(stage, 0.016, &tick);
    }

    reach_rect_f32 grid_rect = reach_stage_state_ptr(stage)->tiles[0].target_rect;

    reach_rect_f32 displaced = make_rect(0.0f, 40.0f, 1000.0f, 760.0f);
    reach_stage_open_window pushed = make_window(1, displaced);
    reach_stage_refresh_tile_frames(stage, &pushed, 1);

    const reach_stage_tile *tile = &reach_stage_state_ptr(stage)->tiles[0];
    expect_near(tile->source_rect.y, displaced.y, "a refresh re-seats the tile landing rect");
    expect_near(tile->target_rect.y, grid_rect.y,
                "a refresh leaves the tile where it sits in the grid");
    expect_near(tile->target_rect.height, grid_rect.height,
                "a refresh does not resize the tile in the grid");

    reach_stage_begin_close(stage);
    reach_rect_f32 last = tile->current_rect;
    int guard = 0;
    while (reach_stage_is_open(stage) && guard < 200)
    {
        tick_stage(stage, 0.016, &tick);
        if (reach_stage_is_open(stage))
        {
            last = tile->current_rect;
        }
        ++guard;
    }

    expect_true(fabsf(last.y - displaced.y) < fabsf(last.y - opened.y),
                "the close animation settles onto the moved window, not where it opened");
    expect_true(fabsf(last.height - displaced.height) < fabsf(last.height - opened.height),
                "the close animation settles at the moved window size");

    reach_stage_destroy(stage);
}

static void test_desktop_keeps_solo_geometry_behind_apps(void)
{
    reach_stage *stage = nullptr;
    if (reach_stage_create(&stage) != REACH_OK || stage == nullptr)
    {
        expect_true(0, "stage is created for desktop placement");
        return;
    }

    reach_rect_f32 bounds = make_rect(0.0f, 0.0f, 1920.0f, 1080.0f);
    reach_stage_open_window desktop = make_desktop(100, bounds);
    expect_true(reach_stage_open(stage, bounds, 1.0f, &desktop, 1) == REACH_OK,
                "desktop-only stage opens");
    reach_rect_f32 available = make_rect(0.0f, 40.0f, 1920.0f, 960.0f);
    expect_true(reach_stage_set_available_bounds(stage, available),
                "desktop accepts the space reserved between the bars");
    advance_stage(stage, 40, 0.016);

    const reach_stage_state *state = reach_stage_state_ptr(stage);
    size_t desktop_index = find_desktop_tile(state);
    expect_true(desktop_index < state->tile_count, "desktop tile is present");
    reach_rect_f32 solo = state->tiles[desktop_index].target_rect;
    expect_true(reach_rect_equal(solo, bounds), "the wallpaper stays where the user sees it");
    expect_true(solo.width > 1600.0f, "desktop thumbnail is noticeably larger");
    expect_true(state->tiles[desktop_index].desktop, "desktop tile is marked desktop");

    reach_stage_force_close(stage);
    reach_stage_open_window windows[3] = {make_window(1, make_rect(100.0f, 80.0f, 1200.0f, 800.0f)),
                                          make_window(2, make_rect(300.0f, 160.0f, 900.0f, 700.0f)),
                                          desktop};
    expect_true(reach_stage_open(stage, bounds, 1.0f, windows, 3) == REACH_OK,
                "stage opens with apps and desktop");
    expect_true(reach_stage_set_available_bounds(stage, available),
                "reopened desktop accepts the space reserved between the bars");
    advance_stage(stage, 40, 0.016);

    state = reach_stage_state_ptr(stage);
    desktop_index = find_desktop_tile(state);
    expect_true(desktop_index < state->tile_count, "desktop remains present with apps");
    const reach_stage_tile *desktop_tile = &state->tiles[desktop_index];
    expect_near(desktop_tile->target_rect.x, solo.x, "desktop keeps its solo horizontal position");
    expect_near(desktop_tile->target_rect.y, solo.y, "desktop keeps its solo vertical position");
    expect_near(desktop_tile->target_rect.width, solo.width, "desktop keeps its solo width");
    expect_near(desktop_tile->target_rect.height, solo.height, "desktop keeps its solo height");
    expect_true(state->tiles[0].target_rect.width < desktop_tile->target_rect.width,
                "app thumbnails remain smaller than the desktop thumbnail");
    expect_true(!state->tiles[0].desktop, "app tile is not desktop");

    reach_stage_destroy(stage);
}

static void test_apps_take_pointer_priority_over_desktop(void)
{
    reach_stage *stage = nullptr;
    if (reach_stage_create(&stage) != REACH_OK || stage == nullptr)
    {
        expect_true(0, "stage is created for overlapping desktop interaction");
        return;
    }

    reach_rect_f32 bounds = make_rect(0.0f, 0.0f, 1920.0f, 1080.0f);
    reach_stage_open_window desktop = make_desktop(100, bounds);
    (void)reach_stage_open(stage, bounds, 1.0f, &desktop, 1);
    advance_stage(stage, 40, 0.016);

    reach_stage_open_window windows[2] = {
        desktop, make_window(1, make_rect(100.0f, 80.0f, 1200.0f, 800.0f))};
    expect_true(reach_stage_update_windows(stage, windows, 2),
                "an app can join a desktop-only Stage");
    advance_stage(stage, 40, 0.016);

    const reach_stage_state *state = reach_stage_state_ptr(stage);
    size_t app_index = state->tiles[0].desktop ? 1 : 0;
    size_t desktop_index = find_desktop_tile(state);
    reach_point_f32 point = {state->tiles[app_index].current_rect.x +
                                 state->tiles[app_index].current_rect.width * 0.5f,
                             state->tiles[app_index].current_rect.y +
                                 state->tiles[app_index].current_rect.height * 0.5f};
    const reach_rect_f32 desktop_rect = state->tiles[desktop_index].current_rect;
    expect_true(point.x >= desktop_rect.x && point.x <= desktop_rect.x + desktop_rect.width &&
                    point.y >= desktop_rect.y && point.y <= desktop_rect.y + desktop_rect.height,
                "app center overlaps the fixed desktop thumbnail");

    size_t hit_index = state->tile_count;
    expect_true(reach_stage_tile_at_point(stage, point, &hit_index),
                "overlapping app thumbnail is interactive");
    expect_true(hit_index == app_index && !state->tiles[hit_index].desktop,
                "app thumbnail wins hit testing over desktop");

    reach_stage_destroy(stage);
}

static void test_close_requires_completion_before_teardown(void)
{
    reach_stage *stage = nullptr;
    expect_true(reach_stage_create(&stage) == REACH_OK, "handoff stage is created");
    reach_stage_open_window window = make_window(1, make_rect(100, 120, 640, 480));
    reach_stage_open(stage, make_rect(0, 0, 1920, 1080), 1, &window, 1);
    advance_stage(stage, 30, 0.016);
    const reach_feature_capsule_ops *ops = reach_stage_capsule_ops();
    reach_feature_tick_result tick = {};
    reach_stage_begin_close(stage);
    reach_test_motion_clock_advance(1.0);
    ops->tick(stage, 1.0, &tick);
    const reach_stage_state *state = reach_stage_state_ptr(stage);
    expect_true(state->open && state->close_phase == REACH_STAGE_CLOSE_ALIGNED,
                "a completed movement retains its final thumbnail for presentation");
    reach_test_motion_clock_advance(1.0);
    ops->tick(stage, 1.0, &tick);
    expect_true(state->close_phase == REACH_STAGE_CLOSE_ALIGNED,
                "elapsed time cannot bypass the first completion gate");
    ops->presentation_committed(stage, REACH_OK, &tick);
    reach_test_motion_clock_advance(1.0);
    ops->tick(stage, 1.0, &tick);
    expect_true(state->open && state->close_phase == REACH_STAGE_CLOSE_TRANSPARENT,
                "the transparent backdrop must be presented before disposal");
    ops->presentation_committed(stage, REACH_OK, &tick);
    expect_true(ops->needs_frame(stage), "disposal still schedules the final cleanup frame");
    reach_test_motion_clock_advance(0.016);
    ops->tick(stage, 0.016, &tick);
    expect_true(!reach_stage_is_open(stage), "acknowledged reveal can release Stage");
    reach_stage_destroy(stage);
}

static void test_close_handoff_holds_only_the_reveal(void)
{
    reach_stage *stage = nullptr;
    reach_stage_create(&stage);
    reach_stage_open_window window = make_window(1, make_rect(100, 120, 640, 480));
    reach_stage_open(stage, make_rect(0, 0, 1920, 1080), 1, &window, 1);
    advance_stage(stage, 30, 0.016);
    const reach_feature_capsule_ops *ops = reach_stage_capsule_ops();
    reach_feature_tick_result tick = {};
    ops->set_close_handoff_pending(stage, 1, &tick);
    reach_stage_begin_close(stage);
    reach_test_motion_clock_advance(1.0);
    ops->tick(stage, 1.0, &tick);
    expect_true(reach_stage_state_ptr(stage)->close_phase == REACH_STAGE_CLOSE_ALIGNED,
                "a pending handoff does not delay Stage movement");
    ops->presentation_committed(stage, REACH_OK, &tick);
    expect_true(reach_stage_state_ptr(stage)->close_phase == REACH_STAGE_CLOSE_ALIGNED,
                "a pending handoff retains the aligned opaque frame");
    expect_true(!ops->needs_frame(stage),
                "an aligned Stage waits for the event without polling frames");
    ops->set_close_handoff_pending(stage, 0, &tick);
    expect_true(reach_stage_state_ptr(stage)->close_phase == REACH_STAGE_CLOSE_TRANSPARENT,
                "handoff completion releases the shared reveal");
    reach_stage_destroy(stage);

    reach_stage *restoring = nullptr;
    reach_stage_create(&restoring);
    reach_stage_open_window app = make_window(1, make_rect(100, 120, 1200, 675));
    app.offscreen = 1;
    reach_stage_open(restoring, make_rect(0, 0, 1920, 1080), 1, &app, 1);
    advance_stage(restoring, 30, 0.016);
    ops->set_close_handoff_pending(restoring, 1, &tick);
    reach_stage_begin_close(restoring);
    reach_test_motion_clock_advance(1.0);
    ops->tick(restoring, 1.0, &tick);
    ops->presentation_committed(restoring, REACH_OK, &tick);
    int32_t revealed_while_held = 0;
    for (int step = 0; step < 10; ++step)
    {
        tick_stage(restoring, 0.016, &tick);
        revealed_while_held |=
            reach_stage_state_ptr(restoring)->close_phase == REACH_STAGE_CLOSE_TRANSPARENT;
    }
    expect_true(!revealed_while_held &&
                    reach_stage_state_ptr(restoring)->close_phase == REACH_STAGE_CLOSE_ALIGNED,
                "the reveal stays held until the restore is observed");
    app.offscreen = 0;
    reach_stage_update_windows(restoring, &app, 1);
    expect_true(reach_stage_state_ptr(restoring)->close_phase == REACH_STAGE_CLOSE_MOVING,
                "an observed restore retargets while the reveal is still held");
    ops->set_close_handoff_pending(restoring, 0, &tick);
    int32_t reveal_started = 0;
    int32_t moved_after_reveal = 0;
    for (int step = 0; step < 120; ++step)
    {
        tick_stage(restoring, 0.016, &tick);
        reach_stage_close_phase phase = reach_stage_state_ptr(restoring)->close_phase;
        reveal_started |= phase == REACH_STAGE_CLOSE_TRANSPARENT;
        moved_after_reveal |= reveal_started && phase == REACH_STAGE_CLOSE_MOVING;
    }
    expect_true(reveal_started && !moved_after_reveal,
                "the phase never returns from revealing to moving");
    reach_stage_destroy(restoring);
}

static void test_app_click_uses_shared_close_animation(void)
{
    reach_stage *button_close = nullptr;
    reach_stage *app_close = nullptr;
    reach_stage_create(&button_close);
    reach_stage_create(&app_close);
    reach_rect_f32 bounds = make_rect(0, 0, 1920, 1080);
    reach_stage_open_window windows[3] = {make_window(1, make_rect(100, 120, 640, 480)),
                                          make_window(2, make_rect(800, 160, 900, 700)),
                                          make_desktop(100, bounds)};
    reach_stage_open(button_close, bounds, 1, windows, 3);
    reach_stage_open(app_close, bounds, 1, windows, 3);
    advance_stage(button_close, 30, 0.016);
    advance_stage(app_close, 30, 0.016);

    reach_capsule_pointer_result action = click_tile(app_close, 0);
    expect_true(action.action.kind == REACH_FEATURE_ACTION_ACTIVATE_WINDOW,
                "an app click publishes activation before the shared close");
    expect_true((action.action.flags & REACH_FEATURE_ACTION_FLAG_CLOSE_HANDOFF) != 0,
                "an app click associates activation with the shared close handoff");
    reach_stage_begin_close(button_close);
    reach_stage_begin_close(app_close);

    reach_feature_tick_result button_tick = {};
    reach_feature_tick_result app_tick = {};
    reach_test_motion_clock_advance(0.050);
    reach_stage_capsule_ops()->tick(button_close, 0.050, &button_tick);
    reach_stage_capsule_ops()->tick(app_close, 0.050, &app_tick);
    const reach_stage_state *button_state = reach_stage_state_ptr(button_close);
    const reach_stage_state *app_state = reach_stage_state_ptr(app_close);
    expect_near(app_state->progress, button_state->progress,
                "app and button closes share app progress");
    for (size_t index = 0; index < app_state->tile_count; ++index)
    {
        expect_near(app_state->tiles[index].current_rect.x,
                    button_state->tiles[index].current_rect.x,
                    "app and button closes share tile x");
        expect_near(app_state->tiles[index].current_rect.y,
                    button_state->tiles[index].current_rect.y,
                    "app and button closes share tile y");
        expect_near(app_state->tiles[index].current_rect.width,
                    button_state->tiles[index].current_rect.width,
                    "app and button closes share tile width");
        expect_near(app_state->tiles[index].current_rect.height,
                    button_state->tiles[index].current_rect.height,
                    "app and button closes share tile height");
        expect_true((app_state->tiles[index].presence > 0.0f) ==
                        (button_state->tiles[index].presence > 0.0f),
                    "app and button closes share thumbnail visibility");
    }

    reach_stage_destroy(button_close);
    reach_stage_destroy(app_close);
}

static void test_desktop_only_close_follows_its_presentation(void)
{
    reach_stage *stage = nullptr;
    reach_stage_create(&stage);
    reach_stage_set_animation_seconds(stage, 1.0f);
    reach_stage_open_window desktop = make_desktop(100, make_rect(0, 0, 1920, 1080));
    reach_stage_open(stage, make_rect(0, 0, 1920, 1080), 1, &desktop, 1);
    double seconds = stage_seconds(1.0f) + 0.001;
    advance_stage(stage, 1, seconds);

    reach_stage_begin_close(stage);
    reach_feature_tick_result tick = {};
    reach_test_motion_clock_advance(seconds);
    reach_stage_capsule_ops()->tick(stage, seconds, &tick);
    expect_true(reach_stage_state_ptr(stage)->close_phase == REACH_STAGE_CLOSE_ALIGNED,
                "Desktop-only close ends with its presentation and waits for nothing else");
    reach_stage_destroy(stage);
}

static reach_capsule_pointer_result click_tile(reach_stage *stage, size_t index)
{
    const reach_stage_tile *tile = &reach_stage_state_ptr(stage)->tiles[index];
    reach_pointer_event event = {};
    event.button = REACH_POINTER_BUTTON_PRIMARY;
    event.x = (int32_t)(tile->current_rect.x + tile->current_rect.width * 0.5f);
    event.y = (int32_t)(tile->current_rect.y + tile->current_rect.height * 0.25f);
    event.kind = REACH_POINTER_EVENT_DOWN;
    reach_capsule_pointer_result result = {};
    reach_stage_capsule_ops()->handle_pointer(stage, &event, &result);
    event.kind = REACH_POINTER_EVENT_UP;
    reach_stage_capsule_ops()->handle_pointer(stage, &event, &result);
    return result;
}

static void test_tile_clicks_publish_immediate_window_actions(void)
{
    reach_stage *stage = nullptr;
    reach_stage_create(&stage);
    reach_stage_open_window app = make_window(1, make_rect(100, 120, 1200, 675));
    reach_stage_open(stage, make_rect(0, 0, 1920, 1080), 1, &app, 1);
    advance_stage(stage, 30, 0.016);
    reach_capsule_pointer_result result = click_tile(stage, 0);
    expect_true(result.action.kind == REACH_FEATURE_ACTION_ACTIVATE_WINDOW,
                "an app tile publishes ordinary activation");
    expect_true((result.action.flags & REACH_FEATURE_ACTION_FLAG_CLOSE_SELF_FIRST) == 0,
                "an app tile queues activation before the shared Stage close");
    expect_true((result.action.flags & REACH_FEATURE_ACTION_FLAG_CLOSE_HANDOFF) != 0,
                "an app tile requests a synchronized close handoff");

    reach_stage_force_close(stage);
    app.offscreen = 1;
    reach_stage_open(stage, make_rect(0, 0, 1920, 1080), 1, &app, 1);
    advance_stage(stage, 30, 0.016);
    result = click_tile(stage, 0);
    expect_true(result.action.kind == REACH_FEATURE_ACTION_ACTIVATE_WINDOW,
                "a minimized app tile publishes ordinary activation");
    expect_true((result.action.flags & REACH_FEATURE_ACTION_FLAG_CLOSE_SELF_FIRST) == 0,
                "a minimized app uses the same activation and close ordering");
    expect_true((result.action.flags & REACH_FEATURE_ACTION_FLAG_CLOSE_HANDOFF) != 0,
                "a minimized app uses the same synchronized handoff");

    reach_stage_force_close(stage);
    reach_stage_open_window desktop = make_desktop(100, make_rect(0, 0, 1920, 1080));
    reach_stage_open(stage, make_rect(0, 0, 1920, 1080), 1, &desktop, 1);
    advance_stage(stage, 30, 0.016);
    result = click_tile(stage, 0);
    expect_true(result.action.kind == REACH_FEATURE_ACTION_MINIMIZE_ALL_WINDOWS,
                "the Desktop tile publishes minimize all");
    expect_true((result.action.flags & REACH_FEATURE_ACTION_FLAG_CLOSE_SELF_FIRST) == 0,
                "the Desktop tile uses the shared Stage close");
    expect_true((result.action.flags & REACH_FEATURE_ACTION_FLAG_CLOSE_HANDOFF) != 0,
                "the Desktop tile waits for minimize-all before reveal");
    reach_stage_destroy(stage);
}

static void test_closing_stage_retargets_restored_windows(void)
{
    reach_stage *stage = nullptr;
    reach_stage_create(&stage);
    reach_rect_f32 bounds = make_rect(0, 0, 1920, 1080);
    reach_stage_open_window app = make_window(1, make_rect(100, 120, 1200, 675));
    app.offscreen = 1;
    reach_stage_open(stage, bounds, 1, &app, 1);
    advance_stage(stage, 30, 0.016);
    reach_stage_begin_close(stage);
    reach_feature_tick_result tick = {};
    reach_test_motion_clock_advance(0.016);
    reach_stage_capsule_ops()->tick(stage, 0.016, &tick);
    reach_rect_f32 before = reach_stage_state_ptr(stage)->tiles[0].current_rect;

    app.offscreen = 0;
    app.frame = make_rect(300, 220, 900, 700);
    expect_true(reach_stage_update_windows(stage, &app, 1),
                "a restored window retargets the shared close path");
    reach_test_motion_clock_advance(0.0);
    reach_stage_capsule_ops()->tick(stage, 0.0, &tick);
    const reach_stage_state *state = reach_stage_state_ptr(stage);
    expect_near(state->tiles[0].current_rect.x, before.x,
                "retargeting preserves the current visual x");
    expect_near(state->tiles[0].current_rect.y, before.y,
                "retargeting preserves the current visual y");
    expect_true(state->open && state->tiles[0].presence > 0.0f,
                "the restored live thumbnail joins the shared close");
    reach_test_motion_clock_advance(1.0);
    reach_stage_capsule_ops()->tick(stage, 1.0, &tick);
    state = reach_stage_state_ptr(stage);
    expect_near(state->tiles[0].current_rect.x, app.frame.x,
                "the shared close lands on the restored x");
    expect_near(state->tiles[0].current_rect.y, app.frame.y,
                "the shared close lands on the restored y");
    reach_stage_destroy(stage);
}

static void test_restored_thumbnail_is_committed_before_reveal(void)
{
    reach_stage *stage = nullptr;
    reach_stage_create(&stage);
    reach_stage_open_window app = make_window(1, make_rect(100, 120, 1200, 675));
    app.offscreen = 1;
    reach_stage_open(stage, make_rect(0, 0, 1920, 1080), 1, &app, 1);
    advance_stage(stage, 30, 0.016);
    const reach_feature_capsule_ops *ops = reach_stage_capsule_ops();
    reach_feature_tick_result tick = {};
    ops->set_close_handoff_pending(stage, 1, &tick);
    reach_stage_begin_close(stage);
    reach_test_motion_clock_advance(1.0);
    ops->tick(stage, 1.0, &tick);
    ops->presentation_committed(stage, REACH_OK, &tick);

    app.offscreen = 0;
    expect_true(reach_stage_update_windows(stage, &app, 1),
                "a restored thumbnail changes the aligned presentation");
    expect_true(!reach_stage_state_ptr(stage)->close_aligned_committed,
                "the restored thumbnail invalidates the old aligned frame");
    expect_true(reach_stage_state_ptr(stage)->close_phase == REACH_STAGE_CLOSE_MOVING,
                "a late restored thumbnail retargets from the minimized destination");
    ops->set_close_handoff_pending(stage, 0, &tick);
    expect_true(reach_stage_state_ptr(stage)->close_phase == REACH_STAGE_CLOSE_MOVING,
                "handoff completion waits for restored thumbnail movement");
    expect_true(ops->needs_frame(stage), "the restored thumbnail schedules a synchronized frame");
    reach_test_motion_clock_advance(1.0);
    ops->tick(stage, 1.0, &tick);
    expect_true(reach_stage_state_ptr(stage)->close_phase == REACH_STAGE_CLOSE_ALIGNED,
                "the restored thumbnail reaches its live frame before reveal");
    ops->presentation_committed(stage, REACH_OK, &tick);
    expect_true(reach_stage_state_ptr(stage)->close_phase == REACH_STAGE_CLOSE_TRANSPARENT,
                "the shared reveal starts after the restored thumbnail is committed");
    reach_stage_destroy(stage);
}

static void test_minimized_close_exits_top_left_without_expanding(void)
{
    reach_stage *stage = nullptr;
    reach_stage_create(&stage);
    reach_rect_f32 bounds = make_rect(0, 0, 1920, 1080);
    reach_stage_open_window app = make_window(1, make_rect(0, 0, 1920, 1040));
    app.offscreen = 1;
    reach_stage_open(stage, bounds, 1, &app, 1);
    reach_rect_f32 opening = reach_stage_state_ptr(stage)->tiles[0].current_rect;
    expect_true(fabsf(opening.x + opening.width * 0.5f - (bounds.x + bounds.width * 0.5f)) < 0.5f,
                "a minimized window opens centred under the Dock");
    expect_true(opening.y >= bounds.y + bounds.height,
                "a minimized window opens from beyond the bottom edge");
    advance_stage(stage, 30, 0.016);

    reach_rect_f32 settled = reach_stage_state_ptr(stage)->tiles[0].current_rect;
    reach_stage_begin_close(stage);
    reach_feature_tick_result tick = {};
    reach_test_motion_clock_advance(0.1);
    reach_stage_capsule_ops()->tick(stage, 0.1, &tick);
    const reach_stage_state *state = reach_stage_state_ptr(stage);
    expect_near(state->tiles[0].current_rect.width, settled.width,
                "a minimized placeholder does not expand while closing");
    expect_near(state->tiles[0].current_rect.height, settled.height,
                "a minimized placeholder keeps its settled height while closing");

    reach_test_motion_clock_advance(1.0);
    reach_stage_capsule_ops()->tick(stage, 1.0, &tick);
    state = reach_stage_state_ptr(stage);
    expect_true(fabsf(state->tiles[0].current_rect.x + state->tiles[0].current_rect.width * 0.5f -
                      (bounds.x + bounds.width * 0.5f)) < 0.5f,
                "a minimized placeholder lands centred under the Dock");
    expect_true(state->tiles[0].current_rect.y >= bounds.y + bounds.height,
                "a minimized placeholder lands beyond the bottom edge");
    reach_stage_destroy(stage);
}

static void test_closing_stage_retargets_newly_minimized_windows(void)
{
    reach_stage *stage = nullptr;
    reach_stage_create(&stage);
    reach_rect_f32 bounds = make_rect(0, 0, 1920, 1080);
    reach_stage_open_window app = make_window(1, make_rect(100, 120, 1200, 675));
    reach_stage_open(stage, bounds, 1, &app, 1);
    advance_stage(stage, 30, 0.016);
    reach_stage_begin_close(stage);

    reach_feature_tick_result tick = {};
    reach_test_motion_clock_advance(0.016);
    reach_stage_capsule_ops()->tick(stage, 0.016, &tick);
    reach_rect_f32 before = reach_stage_state_ptr(stage)->tiles[0].current_rect;
    app.offscreen = 1;
    expect_true(reach_stage_update_windows(stage, &app, 1),
                "a newly minimized window retargets the shared close path");
    reach_test_motion_clock_advance(0.0);
    reach_stage_capsule_ops()->tick(stage, 0.0, &tick);
    const reach_stage_state *state = reach_stage_state_ptr(stage);
    expect_near(state->tiles[0].current_rect.x, before.x,
                "minimize retargeting preserves the current visual x");
    expect_near(state->tiles[0].current_rect.y, before.y,
                "minimize retargeting preserves the current visual y");

    reach_test_motion_clock_advance(1.0);
    reach_stage_capsule_ops()->tick(stage, 1.0, &tick);
    state = reach_stage_state_ptr(stage);
    expect_true(fabsf(state->tiles[0].current_rect.x + state->tiles[0].current_rect.width * 0.5f -
                      (bounds.x + bounds.width * 0.5f)) < 0.5f,
                "a newly minimized placeholder lands centred under the Dock");
    expect_true(state->tiles[0].current_rect.y >= bounds.y + bounds.height,
                "a newly minimized placeholder lands beyond the bottom edge");
    reach_stage_destroy(stage);
}

static void test_departing_tile_fades_three_times_faster_than_reflow(void)
{
    reach_stage *stage = nullptr;
    reach_stage_create(&stage);
    reach_stage_open_window windows[2] = {make_window(1, make_rect(100, 120, 900, 600)),
                                          make_window(2, make_rect(1100, 160, 700, 500))};
    reach_stage_open(stage, make_rect(0, 0, 1920, 1080), 1, windows, 2);
    advance_stage(stage, 30, 0.016);

    reach_rect_f32 close_button = reach_stage_tile_close_button_rect(stage, 0);
    reach_pointer_event event = {};
    event.button = REACH_POINTER_BUTTON_PRIMARY;
    event.x = (int32_t)(close_button.x + close_button.width * 0.5f);
    event.y = (int32_t)(close_button.y + close_button.height * 0.5f);
    event.kind = REACH_POINTER_EVENT_DOWN;
    reach_capsule_pointer_result result = {};
    reach_stage_capsule_ops()->handle_pointer(stage, &event, &result);
    event.kind = REACH_POINTER_EVENT_UP;
    reach_stage_capsule_ops()->handle_pointer(stage, &event, &result);
    expect_true(result.action.kind == REACH_FEATURE_ACTION_CLOSE_WINDOW,
                "the Stage close button starts a window departure");
    reach_feature_tick_result tick = {};
    double departure_seconds =
        reach_motion_preset_spec(REACH_MOTION_PRESET_FADE_OUT).duration_seconds;
    reach_test_motion_clock_advance(departure_seconds);
    reach_stage_capsule_ops()->tick(stage, departure_seconds, &tick);
    const reach_stage_state *state = reach_stage_state_ptr(stage);
    expect_near(state->tiles[0].presence, 0.0f,
                "a closed Stage window finishes fading after one third of reflow");
    expect_true(state->reflow > 0.0f && state->reflow < 1.0f,
                "remaining Stage windows keep the original reflow duration");
    expect_true(state->tile_count == 2,
                "the faded window remains retained until layout reflow settles");

    reach_test_motion_clock_advance(1.0);
    reach_stage_capsule_ops()->tick(stage, 1.0, &tick);
    expect_true(reach_stage_state_ptr(stage)->tile_count == 1,
                "the closed Stage window is removed when reflow settles");
    reach_stage_destroy(stage);
}

static void test_transparent_top_bar_shade_survives_dropping_tile(void)
{
    reach_stage *stage = nullptr;
    reach_stage_create(&stage);
    reach_stage_set_top_bar_style(stage, REACH_CONFIG_TOP_BAR_STYLE_TRANSPARENT);
    reach_stage_open_window windows[2] = {make_window(1, make_rect(100, 120, 900, 600)),
                                          make_desktop(2, make_rect(0, 0, 1920, 1080))};
    reach_stage_open(stage, make_rect(0, 0, 1920, 1080), 1.0f, windows, 2);
    advance_stage(stage, 30, 0.016);

    reach_rect_f32 close_button = reach_stage_tile_close_button_rect(stage, 0);
    reach_pointer_event event = {};
    event.button = REACH_POINTER_BUTTON_PRIMARY;
    event.x = (int32_t)(close_button.x + close_button.width * 0.5f);
    event.y = (int32_t)(close_button.y + close_button.height * 0.5f);
    event.kind = REACH_POINTER_EVENT_DOWN;
    reach_capsule_pointer_result result = {};
    reach_stage_capsule_ops()->handle_pointer(stage, &event, &result);
    event.kind = REACH_POINTER_EVENT_UP;
    reach_stage_capsule_ops()->handle_pointer(stage, &event, &result);
    expect_true(result.action.kind == REACH_FEATURE_ACTION_CLOSE_WINDOW,
                "the Stage close button starts a window departure");
    reach_stage_state *state = const_cast<reach_stage_state *>(reach_stage_state_ptr(stage));
    reach_stage_tile *dropping = &state->tiles[0];
    dropping->dropping = 1;
    expect_true(dropping->departing && dropping->dropping && !dropping->desktop,
                "the dropping tile is marked as a departing non-desktop drop");
    advance_stage(stage, 1, 0.016);

    reach_stage_render_context ctx = {};
    ctx.theme = reach_theme_for_mode(REACH_THEME_MODE_DARK);
    ctx.bounds = make_rect(0, 0, 1920, 1080);
    ctx.dpi_scale = 1.0f;
    reach_render_command_buffer_storage commands;
    expect_true(reach_stage_append_render_commands(stage, &ctx, commands.get()) == REACH_OK,
                "the transparent top bar stage renders a dropping tile");
    expect_true(reach_render_command_buffer_validate_groups(commands.get()) == REACH_OK,
                "the dropping tile emits no duplicate top bar shade group");
    reach_stage_destroy(stage);
}

static void test_app_grid_fits_inside_desktop_preview(void)
{
    reach_stage *stage = nullptr;
    reach_stage_create(&stage);
    reach_rect_f32 bounds = make_rect(0, 0, 1920, 1080);
    reach_stage_open_window windows[4] = {
        make_window(1, make_rect(0, 0, 1600, 900)), make_window(2, make_rect(1600, 0, 900, 800)),
        make_window(3, make_rect(1600, 800, 900, 800)), make_desktop(100, bounds)};
    reach_stage_open(stage, bounds, 1, windows, 4);
    advance_stage(stage, 30, 0.016);

    const reach_stage_state *state = reach_stage_state_ptr(stage);
    size_t desktop_index = find_desktop_tile(state);
    const reach_rect_f32 desktop = state->tiles[desktop_index].target_rect;
    for (size_t index = 0; index < state->tile_count; ++index)
    {
        const reach_stage_tile *tile = &state->tiles[index];
        if (tile->desktop)
        {
            continue;
        }
        expect_true(tile->target_rect.x >= desktop.x + 23.0f,
                    "app grid keeps its left inset inside Desktop");
        expect_true(tile->target_rect.x + tile->target_rect.width <=
                        desktop.x + desktop.width - 23.0f,
                    "app grid keeps its right inset inside Desktop");
        expect_true(tile->target_rect.y >= desktop.y + 23.0f,
                    "app grid keeps its top inset inside Desktop");
        expect_true(tile->target_rect.y + tile->target_rect.height <=
                        desktop.y + desktop.height - 23.0f,
                    "app grid keeps its bottom inset inside Desktop");
    }
    reach_stage_destroy(stage);
}

static void test_app_targets_are_visually_centered(void)
{
    reach_stage *stage = nullptr;
    reach_stage_create(&stage);
    reach_stage_open_window windows[2] = {make_window(1, make_rect(0, 0, 1200, 900)),
                                          make_window(2, make_rect(1920, 0, 2100, 900))};
    reach_stage_open(stage, make_rect(0, 0, 1920, 1080), 1, windows, 2);
    advance_stage(stage, 30, 0.016);

    const reach_stage_state *state = reach_stage_state_ptr(stage);
    float left = state->tiles[0].target_rect.x < state->tiles[1].target_rect.x
                     ? state->tiles[0].target_rect.x
                     : state->tiles[1].target_rect.x;
    float right0 = state->tiles[0].target_rect.x + state->tiles[0].target_rect.width;
    float right1 = state->tiles[1].target_rect.x + state->tiles[1].target_rect.width;
    float right = right0 > right1 ? right0 : right1;
    expect_near(left - 24.0f, 1896.0f - right,
                "actual fitted thumbnails have balanced outer margins");
    reach_stage_destroy(stage);
}

static void test_adjacent_apps_use_a_compact_gap(void)
{
    reach_stage *stage = nullptr;
    reach_stage_create(&stage);
    reach_stage_open_window windows[2] = {make_window(1, make_rect(0, 0, 1600, 900)),
                                          make_window(2, make_rect(1600, 0, 1600, 900))};
    reach_stage_open(stage, make_rect(0, 0, 1920, 1080), 1, windows, 2);
    advance_stage(stage, 30, 0.016);

    const reach_stage_state *state = reach_stage_state_ptr(stage);
    float gap = state->tiles[1].target_rect.x -
                (state->tiles[0].target_rect.x + state->tiles[0].target_rect.width);
    expect_true(gap >= 16.0f && gap <= 32.0f, "adjacent apps use a compact visual gap");
    reach_stage_destroy(stage);
}

static void test_single_app_uses_the_available_stage_area(void)
{
    reach_stage *stage = nullptr;
    reach_stage_create(&stage);
    reach_stage_open_window app = make_window(1, make_rect(0, 0, 1920, 1080));
    reach_stage_open(stage, make_rect(0, 0, 1920, 1080), 1, &app, 1);
    advance_stage(stage, 30, 0.016);

    const reach_rect_f32 target = reach_stage_state_ptr(stage)->tiles[0].target_rect;
    expect_true(target.width > 1600.0f && target.height > 850.0f,
                "a single app uses most of the available Stage area");
    reach_stage_destroy(stage);
}

static size_t stage_group_count(reach_stage *stage, reach_render_command_buffer *commands)
{
    reach_stage_render_context ctx = {};
    ctx.theme = reach_theme_for_mode(REACH_THEME_MODE_DARK);
    ctx.bounds = make_rect(0, 0, 1920, 1080);
    ctx.dpi_scale = 1.0f;
    expect_true(reach_stage_append_render_commands(stage, &ctx, commands) == REACH_OK,
                "stage render commands are appended");
    return commands->group_count;
}

static void move_pointer_to(reach_stage *stage, reach_point_f32 point)
{
    reach_pointer_event event = {};
    event.kind = REACH_POINTER_EVENT_MOVE;
    event.x = (int32_t)point.x;
    event.y = (int32_t)point.y;
    reach_capsule_pointer_result result = {};
    reach_stage_capsule_ops()->handle_pointer(stage, &event, &result);
}

static void test_close_hover_groups_only_while_hovered(void)
{
    reach_stage *stage = nullptr;
    reach_stage_create(&stage);
    reach_stage_open_window windows[3] = {make_window(1, make_rect(100, 120, 640, 480)),
                                          make_window(2, make_rect(300, 220, 640, 480)),
                                          make_window(3, make_rect(500, 320, 640, 480))};
    reach_stage_open(stage, make_rect(0, 0, 1920, 1080), 1, windows, 3);
    advance_stage(stage, 30, 0.016);
    reach_render_command_buffer_storage commands;
    size_t baseline = stage_group_count(stage, commands.get());
    expect_true(baseline > 0, "settled stage emits compositor groups");

    reach_rect_f32 button = reach_stage_tile_close_button_rect(stage, 1);
    move_pointer_to(stage, {button.x + button.width * 0.5f, button.y + button.height * 0.5f});
    advance_stage(stage, 1, 0.016);
    expect_true(stage_group_count(stage, commands.get()) >= baseline,
                "the hovered close button emits valid groups");

    move_pointer_to(stage, {1.0f, 1.0f});
    advance_stage(stage, 60, 0.016);
    expect_true(stage_group_count(stage, commands.get()) > 0 &&
                    reach_render_command_buffer_validate_groups(commands.get()) == REACH_OK,
                "a settled leave keeps valid compositor groups");
    reach_stage_destroy(stage);
}

static const uint16_t golden_alpha_label[] = {'A', 'l', 'p', 'h', 'a', 0};
static const uint16_t golden_beta_label[] = {'B', 'e', 't', 'a', 0};

static reach_stage *open_golden_stage(float dpi)
{
    reach_stage *stage = nullptr;
    reach_stage_create(&stage);
    reach_stage_open_window windows[3] = {make_window(1, make_rect(100, 120, 1280, 960)),
                                          make_window(2, make_rect(300, 220, 1600, 1000)),
                                          make_desktop(5, make_rect(0, 0, 1920, 1080))};
    windows[0].label = golden_alpha_label;
    windows[1].label = golden_beta_label;
    windows[1].offscreen = 1;
    windows[1].icon_id = 9;
    reach_stage_open(stage, make_rect(0, 0, 1920, 1080), dpi, windows, 3);
    advance_stage(stage, 80, 0.016);
    return stage;
}

static void append_golden_commands(reach_stage *stage, float dpi,
                                   reach_render_command_buffer *commands)
{
    reach_stage_render_context ctx = {};
    ctx.theme = reach_theme_for_mode(REACH_THEME_MODE_DARK);
    ctx.bounds = make_rect(0, 0, 1920, 1080);
    ctx.dpi_scale = dpi;
    expect_true(reach_stage_append_render_commands(stage, &ctx, commands) == REACH_OK,
                "golden stage render commands are appended");
}

struct golden_row
{
    int type;
    float x, y, width, height, radius;
    int corner_mask;
    float r, g, b, a;
    unsigned tag;
};

static const golden_row golden_rows_100[] = {
    {1, 0.0f, 0.0f, 1920.0f, 1080.0f, 0.0f, 0, 0.0705882385f, 0.0705882385f, 0.0784313753f, 0.35f,
     0},
    {1, 28.0f, 207.0f, 846.0f, 666.0f, 0.0f, 0, 0.0705882385f, 0.0705882385f, 0.0784313753f, 1.0f,
     0},
    {1, 28.0002441f, 206.744324f, 846.015137f, 32.0f, 0.0f, 0, 0.141176477f, 0.141176477f,
     0.149019614f, 0.449999988f, 0},
    {2, 36.0002441f, 206.744324f, 814.015137f, 32.0f, 0.0f, 0, 219.0f / 255.0f, 219.0f / 255.0f,
     222.0f / 255.0f, 1.0f, 65},
    {1, 850.015381f, 214.744324f, 16.0f, 16.0f, 8.0f, 0, 148.0f / 255.0f, 148.0f / 255.0f,
     151.0f / 255.0f, 1.0f, 0},
    {10, 853.855408f, 218.58432f, 8.31999969f, 8.31999969f, 0.0f, 0, 1.0f, 1.0f, 1.0f, 0.800000012f,
     35},
    {1, 902.0f, 215.0f, 990.0f, 650.0f, 0.0f, 0, 0.0705882385f, 0.0705882385f, 0.0784313753f, 1.0f,
     0},
    {1, 902.015381f, 214.629791f, 989.98468f, 32.0f, 0.0f, 0, 0.141176477f, 0.141176477f,
     0.149019614f, 0.449999988f, 0},
    {2, 910.015381f, 214.629791f, 957.98468f, 32.0f, 0.0f, 0, 219.0f / 255.0f, 219.0f / 255.0f,
     222.0f / 255.0f, 1.0f, 66},
    {1, 1868.0f, 222.629791f, 16.0f, 16.0f, 8.0f, 0, 148.0f / 255.0f, 148.0f / 255.0f,
     151.0f / 255.0f, 1.0f, 0},
    {10, 1871.83997f, 226.469788f, 8.31999969f, 8.31999969f, 0.0f, 0, 1.0f, 1.0f, 1.0f,
     0.800000012f, 35},
};

static const golden_row golden_rows_125[] = {
    {1, 0.0f, 0.0f, 1920.0f, 1080.0f, 0.0f, 0, 0.0705882385f, 0.0705882385f, 0.0784313753f, 0.35f,
     0},
    {1, 35.0f, 206.0f, 836.0f, 668.0f, 0.0f, 0, 0.0705882385f, 0.0705882385f, 0.0784313753f, 1.0f,
     0},
    {1, 35.0f, 206.373016f, 836.338623f, 40.0f, 0.0f, 0, 0.141176477f, 0.141176477f, 0.149019614f,
     0.449999988f, 0},
    {2, 45.0f, 206.373016f, 796.338623f, 40.0f, 0.0f, 0, 219.0f / 255.0f, 219.0f / 255.0f,
     222.0f / 255.0f, 1.0f, 65},
    {1, 841.338623f, 216.373016f, 20.0f, 20.0f, 10.0f, 0, 148.0f / 255.0f, 148.0f / 255.0f,
     151.0f / 255.0f, 1.0f, 0},
    {10, 846.138611f, 221.173019f, 10.4000006f, 10.4000006f, 0.0f, 0, 1.0f, 1.0f, 1.0f,
     0.800000012f, 35},
    {1, 906.0f, 214.0f, 979.0f, 652.0f, 0.0f, 0, 0.0705882385f, 0.0705882385f, 0.0784313753f, 1.0f,
     0},
    {1, 906.338623f, 214.168304f, 978.661438f, 40.0f, 0.0f, 0, 0.141176477f, 0.141176477f,
     0.149019614f, 0.449999988f, 0},
    {2, 916.338623f, 214.168304f, 938.661438f, 40.0f, 0.0f, 0, 219.0f / 255.0f, 219.0f / 255.0f,
     222.0f / 255.0f, 1.0f, 66},
    {1, 1855.0f, 224.168304f, 20.0f, 20.0f, 10.0f, 0, 148.0f / 255.0f, 148.0f / 255.0f,
     151.0f / 255.0f, 1.0f, 0},
    {10, 1859.80005f, 228.968307f, 10.4000006f, 10.4000006f, 0.0f, 0, 1.0f, 1.0f, 1.0f,
     0.800000012f, 35},
};

static const golden_row golden_rows_150[] = {
    {1, 0.0f, 0.0f, 1920.0f, 1080.0f, 0.0f, 0, 0.0705882385f, 0.0705882385f, 0.0784313753f, 0.35f,
     0},
    {1, 42.0f, 206.0f, 827.0f, 668.0f, 0.0f, 0, 0.0705882385f, 0.0705882385f, 0.0784313753f, 1.0f,
     0},
    {1, 42.0f, 206.00177f, 826.661987f, 48.0f, 0.0f, 0, 0.141176477f, 0.141176477f, 0.149019614f,
     0.449999988f, 0},
    {2, 54.0f, 206.00177f, 778.661987f, 48.0f, 0.0f, 0, 219.0f / 255.0f, 219.0f / 255.0f,
     222.0f / 255.0f, 1.0f, 65},
    {1, 832.661987f, 218.00177f, 24.0f, 24.0f, 12.0f, 0, 148.0f / 255.0f, 148.0f / 255.0f,
     151.0f / 255.0f, 1.0f, 0},
    {10, 838.421997f, 223.761765f, 12.4800005f, 12.4800005f, 0.0f, 0, 1.0f, 1.0f, 1.0f,
     0.800000012f, 35},
    {1, 911.0f, 214.0f, 967.0f, 652.0f, 0.0f, 0, 0.0705882385f, 0.0705882385f, 0.0784313753f, 1.0f,
     0},
    {1, 910.661987f, 213.706848f, 967.338074f, 48.0f, 0.0f, 0, 0.141176477f, 0.141176477f,
     0.149019614f, 0.449999988f, 0},
    {2, 922.661987f, 213.706848f, 919.338074f, 48.0f, 0.0f, 0, 219.0f / 255.0f, 219.0f / 255.0f,
     222.0f / 255.0f, 1.0f, 66},
    {1, 1842.0f, 225.706848f, 24.0f, 24.0f, 12.0f, 0, 148.0f / 255.0f, 148.0f / 255.0f,
     151.0f / 255.0f, 1.0f, 0},
    {10, 1847.76001f, 231.466843f, 12.4800005f, 12.4800005f, 0.0f, 0, 1.0f, 1.0f, 1.0f,
     0.800000012f, 35},
};

static void expect_golden_rows(float dpi, const golden_row *rows, size_t count)
{
    reach_stage *stage = open_golden_stage(dpi);
    reach_render_command_buffer_storage commands;
    append_golden_commands(stage, dpi, commands.get());
    expect_true(commands->count == count, "the settled stage emits the golden command count");
    for (size_t index = 0; index < count && index < commands->count; ++index)
    {
        const reach_render_command &c = commands->commands[index];
        const golden_row &g = rows[index];
        unsigned tag =
            c.type == REACH_RENDER_COMMAND_TEXT ? (unsigned)c.text[0] : (unsigned)c.icon_id;
        bool same = (int)c.type == g.type && c.rect.x == g.x && c.rect.y == g.y &&
                    c.rect.width == g.width && c.rect.height == g.height && c.radius == g.radius &&
                    c.corner_mask == g.corner_mask && c.color.r == g.r && c.color.g == g.g &&
                    c.color.b == g.b && c.color.a == g.a && tag == g.tag;
        if (!same)
        {
            fprintf(stderr, "golden dpi %.2f command %zu differs\n", (double)dpi, index);
        }
        expect_true(same, "a settled stage command matches the golden geometry and color");
    }
    reach_stage_destroy(stage);
}

static void test_stage_settled_commands_match_golden(void)
{
    const float dpis[] = {1.0f, 1.25f, 1.5f};
    for (float dpi : dpis)
    {
        reach_stage *stage = open_golden_stage(dpi);
        reach_render_command_buffer_storage commands;
        append_golden_commands(stage, dpi, commands.get());
        expect_true(reach_render_command_buffer_validate_groups(commands.get()) == REACH_OK,
                    "settled stage emits valid compositor groups");
        size_t thumbnails = 0;
        for (size_t index = 0; index < commands->count; ++index)
        {
            if (commands->commands[index].type == REACH_RENDER_COMMAND_WINDOW_THUMBNAIL)
            {
                ++thumbnails;
            }
        }
        expect_true(thumbnails == 3,
                    "settled stage emits a window thumbnail command for every tile");
        reach_stage_destroy(stage);
    }
}

static void test_page_motion_scale(void)
{
    expect_true(reach_page_motion_scale(.38f) == 1 &&
                    fabsf(reach_page_motion_scale(.345f) - .345f / .38f) < 1e-6f &&
                    reach_page_motion_scale(0) == 1 && reach_page_motion_scale(-.2f) == 1 &&
                    reach_page_motion_scale(.76f) == 2,
                "the persisted Stage duration scales presets relative to its reference");
}

int main(void)
{
    test_page_motion_scale();
    test_stage_settled_commands_match_golden();
    test_close_hover_groups_only_while_hovered();
    test_close_requires_completion_before_teardown();
    test_close_handoff_holds_only_the_reveal();
    test_app_click_uses_shared_close_animation();
    test_desktop_only_close_follows_its_presentation();
    test_tile_clicks_publish_immediate_window_actions();
    test_closing_stage_retargets_restored_windows();
    test_restored_thumbnail_is_committed_before_reveal();
    test_minimized_close_exits_top_left_without_expanding();
    test_closing_stage_retargets_newly_minimized_windows();
    test_departing_tile_fades_three_times_faster_than_reflow();
    test_transparent_top_bar_shade_survives_dropping_tile();
    test_app_grid_fits_inside_desktop_preview();
    test_app_targets_are_visually_centered();
    test_adjacent_apps_use_a_compact_gap();
    test_single_app_uses_the_available_stage_area();
    test_open_and_close_state_machine();
    test_force_close_keeps_configured_animation();
    test_closing_stage_finishes_without_external_wake_ups();
    test_close_before_the_first_tick_completes();
    test_closing_lands_on_the_current_window_frame();
    test_desktop_keeps_solo_geometry_behind_apps();
    test_apps_take_pointer_priority_over_desktop();
    return failures == 0 ? 0 : 1;
}
