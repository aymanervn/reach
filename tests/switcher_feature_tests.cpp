#include "../src/features/switcher/switcher_internal.h"

#include <stdio.h>
#include <chrono>
#include <memory>
#include <thread>
#include "test_port_stubs.h"

static int failures;

typedef struct reach_switcher_thumbnail_placement
{
    reach_window_id window;
    reach_rect_f32 destination;
    int32_t visible;
} reach_switcher_thumbnail_placement;

static reach_rect_f32 test_resolve_group_rect(const reach_render_command_buffer *buf,
                                              uint64_t group_id, reach_rect_f32 local, double now)
{
    reach_rect_f32 rect = local;
    uint64_t id = group_id;
    size_t depth = 0;
    while (id != 0 && depth++ < buf->group_count)
    {
        const reach_render_group *group = reach_render_command_buffer_group(buf, id);
        if (group == nullptr)
            break;
        float sx = group->scale.generation != 0 ? reach_motion_value_at(&group->scale, now) : 1.0f;
        float sy =
            group->scale_y.generation != 0 ? reach_motion_value_at(&group->scale_y, now) : sx;
        float gx = group->x.generation != 0 ? reach_motion_value_at(&group->x, now) : 0.0f;
        float gy = group->y.generation != 0 ? reach_motion_value_at(&group->y, now) : 0.0f;
        rect.x = rect.x * sx + gx;
        rect.y = rect.y * sy + gy;
        rect.width *= sx;
        rect.height *= sy;
        id = group->parent_id;
    }
    return rect;
}

static size_t reach_switcher_thumbnail_count(const reach_switcher *switcher)
{
    if (switcher == nullptr || !reach_switcher_state_ptr(switcher)->open)
        return 0;
    reach_render_command_buffer_storage buf;
    reach_switcher_render_context ctx = {};
    ctx.theme = reach_theme_for_mode(REACH_THEME_MODE_DARK);
    ctx.icon_size_px = 48;
    if (reach_switcher_append_render_commands(const_cast<reach_switcher *>(switcher), &ctx,
                                              buf.get()) != REACH_OK)
        return 0;
    size_t count = 0;
    for (size_t i = 0; i < buf->count; ++i)
        if (buf->commands[i].type == REACH_RENDER_COMMAND_WINDOW_THUMBNAIL)
            ++count;
    return count;
}

static reach_result reach_switcher_thumbnail_at(const reach_switcher *switcher, size_t index,
                                                reach_switcher_thumbnail_placement *out)
{
    if (switcher == nullptr || out == nullptr)
        return REACH_INVALID_ARGUMENT;
    *out = {};
    reach_render_command_buffer_storage buf;
    reach_switcher_render_context ctx = {};
    ctx.theme = reach_theme_for_mode(REACH_THEME_MODE_DARK);
    ctx.icon_size_px = 48;
    if (reach_switcher_append_render_commands(const_cast<reach_switcher *>(switcher), &ctx,
                                              buf.get()) != REACH_OK)
        return REACH_ERROR;
    const reach_switcher_state *state = reach_switcher_state_ptr(switcher);
    double now = reach_motion_now_seconds();
    size_t found = 0;
    for (size_t i = 0; i < buf->count; ++i)
    {
        const reach_render_command &cmd = buf->commands[i];
        if (cmd.type != REACH_RENDER_COMMAND_WINDOW_THUMBNAIL)
            continue;
        if (found++ == index)
        {
            out->window = cmd.window_id;
            out->visible = cmd.window_id != 0 ? 1 : 0;
            out->destination = test_resolve_group_rect(buf.get(), cmd.group_id, cmd.rect, now);
            out->destination.x += state->bounds.x;
            out->destination.y += state->bounds.y;
            return REACH_OK;
        }
    }
    return REACH_INVALID_ARGUMENT;
}
static reach_window_snapshot fake_windows[REACH_MAX_OPEN_WINDOWS];
static reach_rect_f32 fake_frames[REACH_MAX_OPEN_WINDOWS];
static size_t fake_count = 2;

static size_t fake_window_count(const reach_window_manager *manager)
{
    (void)manager;
    return fake_count;
}

static reach_result fake_window_at(const reach_window_manager *manager, size_t index,
                                   reach_window_snapshot *out_window)
{
    (void)manager;
    if (index >= fake_count || out_window == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }
    *out_window = fake_windows[index];
    return REACH_OK;
}

static reach_result fake_frame_bounds(const reach_window_manager *manager, reach_window_id window,
                                      reach_rect_f32 *out)
{
    (void)manager;
    for (size_t index = 0; index < fake_count; ++index)
    {
        if (fake_windows[index].id == window)
        {
            *out = fake_frames[index];
            return REACH_OK;
        }
    }
    return REACH_ERROR;
}

static void expect_true(int condition, const char *message)
{
    if (!condition)
    {
        ++failures;
        fprintf(stderr, "FAILED: %s\n", message);
    }
}

static void test_switcher_presents_immediately_and_closes_before_activation(void)
{
    fake_windows[0] = {};
    fake_windows[0].id = 11;
    fake_windows[0].title[0] = 'A';
    fake_windows[1] = {};
    fake_windows[1].id = 42;
    fake_windows[1].title[0] = 'B';

    reach_window_manager_port window_manager = reach_test_stub_window_manager_port();
    window_manager.ops.window_count = fake_window_count;
    window_manager.ops.window_at = fake_window_at;
    reach_window_tracking *windows = nullptr;
    expect_true(reach_window_tracking_create(window_manager, &windows) == REACH_OK,
                "window tracking is created");
    expect_true(reach_window_tracking_refresh(windows, nullptr) == REACH_OK,
                "window tracking is refreshed");
    reach_window_tracking_note_foreground(windows, 11);

    reach_switcher *switcher = nullptr;
    expect_true(reach_switcher_create(&switcher) == REACH_OK, "switcher is created");
    if (switcher == nullptr)
    {
        reach_window_tracking_destroy(windows);
        return;
    }
    reach_switcher_attach_services(switcher, nullptr, windows);

    reach_ui_event event = {};
    event.type = REACH_UI_EVENT_APP_SWITCH_BEGIN;
    reach_capsule_event_result result = {};
    reach_switcher_capsule_ops()->handle_event(switcher, &event, &result);

    expect_true(result.handled, "switcher handles begin");
    expect_true(reach_switcher_is_open(switcher), "switcher interaction opens immediately");
    expect_true(reach_switcher_capsule_ops()->presentation_visible(switcher),
                "switcher presentation begins immediately");

    event.type = REACH_UI_EVENT_APP_SWITCH_COMMIT;
    result = {};
    reach_switcher_capsule_ops()->handle_event(switcher, &event, &result);

    expect_true(result.handled, "switcher handles commit");
    expect_true(result.action.kind == REACH_FEATURE_ACTION_ACTIVATE_WINDOW,
                "switcher commit requests ordinary activation");
    expect_true(result.action.window == 42, "switcher commit preserves the selected window");
    expect_true(!reach_switcher_is_open(switcher), "switcher interaction closes before activation");
    expect_true(reach_switcher_capsule_ops()->presentation_visible(switcher),
                "switcher keeps presenting through its normal close transition");

    reach_feature_surface_geometry geometry = {};
    reach_switcher_capsule_ops()->surface_geometry(switcher, &geometry);
    std::this_thread::sleep_for(
        std::chrono::milliseconds(reach_motion_wait_ms(geometry.deadline_seconds) + 1));
    reach_feature_tick_result tick = {};
    reach_switcher_capsule_ops()->tick(switcher, 0.13, &tick);
    expect_true(!reach_switcher_capsule_ops()->presentation_visible(switcher),
                "switcher presentation ends after the shared close duration");

    reach_switcher_destroy(switcher);
    reach_window_tracking_destroy(windows);
}

static void test_switcher_fits_variable_width_previews_and_keeps_selection_visible(void)
{
    fake_count = 16;
    for (size_t index = 0; index < fake_count; ++index)
    {
        fake_windows[index] = {};
        fake_windows[index].id = index + 1;
        fake_windows[index].title[0] = 'A';
        fake_frames[index] = {0.0f, 0.0f, 800.0f, 600.0f};
    }
    fake_frames[1] = {0.0f, 0.0f, 600.0f, 1200.0f};
    fake_frames[2] = {0.0f, 0.0f, 2400.0f, 900.0f};
    reach_window_manager_port port = reach_test_stub_window_manager_port();
    port.ops.window_count = fake_window_count;
    port.ops.window_at = fake_window_at;
    port.ops.frame_bounds = fake_frame_bounds;
    reach_window_tracking *windows = nullptr;
    expect_true(reach_window_tracking_create(port, &windows) == REACH_OK,
                "preview tracking is created");
    (void)reach_window_tracking_refresh(windows, nullptr);
    reach_window_tracking_note_foreground(windows, 1);
    reach_switcher *switcher = nullptr;
    expect_true(reach_switcher_create(&switcher) == REACH_OK, "preview Switcher is created");
    reach_switcher_attach_services(switcher, nullptr, windows);
    reach_ui_event event = {};
    event.type = REACH_UI_EVENT_APP_SWITCH_BEGIN;
    reach_capsule_event_result result = {};
    reach_switcher_capsule_ops()->handle_event(switcher, &event, &result);
    reach_switcher_arrange_context arrange = {};
    arrange.monitor_bounds = {100.0f, 50.0f, 1920.0f, 1080.0f};
    arrange.dpi_scale = 1.0f;
    arrange.transition_visible = 1;
    (void)reach_switcher_arrange(switcher, &arrange);
    reach_switcher_thumbnail_placement first = {}, portrait = {}, wide = {};
    (void)reach_switcher_thumbnail_at(switcher, 0, &first);
    (void)reach_switcher_thumbnail_at(switcher, 1, &portrait);
    (void)reach_switcher_thumbnail_at(switcher, 2, &wide);
    expect_true(fabsf(first.destination.height - portrait.destination.height) < 0.01f &&
                    fabsf(portrait.destination.height - wide.destination.height) < 0.01f,
                "portrait and wide previews share one height");
    expect_true(fabsf(portrait.destination.width / portrait.destination.height - 0.5f) < 0.01f &&
                    fabsf(wide.destination.width / wide.destination.height - 2400.0f / 900.0f) <
                        0.01f,
                "preview widths preserve each source aspect ratio");
    size_t generation = reach_switcher_preview_generation(switcher);
    event.type = REACH_UI_EVENT_APP_SWITCH_NEXT;
    reach_switcher_capsule_ops()->handle_event(switcher, &event, &result);
    (void)reach_switcher_arrange(switcher, &arrange);
    expect_true(reach_switcher_preview_generation(switcher) == generation,
                "selection within a visible set preserves preview membership");

    arrange.bounds_valid = 1;
    arrange.monitor_bounds = {100.0f, 50.0f, 600.0f, 360.0f};
    arrange.dpi_scale = 2.0f;
    for (size_t step = 0; step < fake_count * 3; ++step)
    {
        event.type = step < fake_count * 2 ? REACH_UI_EVENT_APP_SWITCH_NEXT
                                           : REACH_UI_EVENT_APP_SWITCH_PREVIOUS;
        reach_switcher_capsule_ops()->handle_event(switcher, &event, &result);
        (void)reach_switcher_arrange(switcher, &arrange);
        const reach_switcher_state *state = reach_switcher_state_ptr(switcher);
        expect_true(state->visible_count == state->window_count &&
                        reach_switcher_thumbnail_count(switcher) == state->window_count,
                    "cycling and wrapping keep every window visible");
        float common_height = 0.0f;
        for (size_t index = 0; index < reach_switcher_thumbnail_count(switcher); ++index)
        {
            reach_switcher_thumbnail_placement item = {};
            (void)reach_switcher_thumbnail_at(switcher, index, &item);
            if (index == 0)
            {
                common_height = item.destination.height;
            }
            expect_true(fabsf(common_height - item.destination.height) < 0.01f,
                        "constrained previews retain a common height");
            expect_true(item.destination.x >= state->bounds.x &&
                            item.destination.x + item.destination.width <=
                                state->bounds.x + state->bounds.width + 0.01f,
                        "every preview stays inside the arranged surface");
        }
        expect_true(state->bounds.x >= arrange.monitor_bounds.x &&
                        state->bounds.x + state->bounds.width <=
                            arrange.monitor_bounds.x + arrange.monitor_bounds.width + 0.01f,
                    "constrained Switcher stays inside the monitor");
    }

    event.type = REACH_UI_EVENT_APP_SWITCH_BEGIN;
    reach_switcher_capsule_ops()->handle_event(switcher, &event, &result);
    arrange.monitor_bounds = {100.0f, 50.0f, 1920.0f, 1080.0f};
    arrange.dpi_scale = 1.0f;
    (void)reach_switcher_arrange(switcher, &arrange);
    generation = reach_switcher_preview_generation(switcher);
    fake_windows[1].minimized = 1;
    (void)reach_window_tracking_refresh(windows, nullptr);
    reach_feature_tick_result tick = {};
    reach_switcher_notify_windows_changed(switcher, &tick);
    (void)reach_switcher_arrange(switcher, &arrange);
    (void)reach_switcher_thumbnail_at(switcher, 1, &portrait);
    expect_true(portrait.visible && portrait.window != 0,
                "a minimized window keeps its live preview");
    fake_windows[1].minimized = 0;
    fake_frames[1] = {0.0f, 0.0f, 1200.0f, 600.0f};
    (void)reach_window_tracking_refresh(windows, nullptr);
    reach_switcher_notify_windows_changed(switcher, &tick);
    (void)reach_switcher_arrange(switcher, &arrange);
    (void)reach_switcher_thumbnail_at(switcher, 1, &portrait);
    expect_true(portrait.visible && portrait.window == 2 &&
                    fabsf(portrait.destination.width / portrait.destination.height - 2.0f) < 0.01f,
                "restored and resized sources publish their current aspect ratio");
    fake_count = 3;
    (void)reach_window_tracking_refresh(windows, nullptr);
    const float scales[] = {1.25f, 1.5f, 2.0f};
    for (float scale : scales)
    {
        event.type = REACH_UI_EVENT_APP_SWITCH_BEGIN;
        reach_switcher_capsule_ops()->handle_event(switcher, &event, &result);
        arrange.dpi_scale = scale;
        (void)reach_switcher_arrange(switcher, &arrange);
        (void)reach_switcher_thumbnail_at(switcher, 0, &first);
        expect_true(fabsf(first.destination.height - 125.0f * 0.95f * scale) < 0.01f,
                    "Switcher retains its nominal DP height at fractional and high DPI");
    }
    reach_switcher_destroy(switcher);
    reach_window_tracking_destroy(windows);
    fake_count = 2;
}

static size_t worst_case_count = REACH_MAX_OPEN_WINDOWS;

static size_t worst_case_window_count(const reach_window_manager *manager)
{
    (void)manager;
    return worst_case_count;
}

static reach_result worst_case_window_at(const reach_window_manager *manager, size_t index,
                                         reach_window_snapshot *out_window)
{
    (void)manager;
    if (index >= worst_case_count || out_window == nullptr)
        return REACH_INVALID_ARGUMENT;
    *out_window = {};
    out_window->id = 7000 + index;
    out_window->visible = 1;
    out_window->minimized = index % 3 == 1;
    for (size_t at = 0; at < 200; ++at)
        out_window->title[at] = (uint16_t)('a' + (index + at) % 26);
    return REACH_OK;
}

static reach_result worst_case_frame_bounds(const reach_window_manager *manager,
                                            reach_window_id window, reach_rect_f32 *out)
{
    (void)manager;
    float aspect = 0.4f + (float)((window - 7000) % 7) * 0.5f;
    *out = {0.0f, 0.0f, 900.0f * aspect, 900.0f};
    return REACH_OK;
}

static void test_switcher_worst_case_navigation_and_overshoot_render_within_budget(void)
{
    reach_window_manager_port port = reach_test_stub_window_manager_port();
    port.ops.window_count = worst_case_window_count;
    port.ops.window_at = worst_case_window_at;
    port.ops.frame_bounds = worst_case_frame_bounds;
    reach_window_tracking *windows = nullptr;
    expect_true(reach_window_tracking_create(port, &windows) == REACH_OK,
                "worst-case tracking is created");
    reach_switcher *switcher = nullptr;
    expect_true(reach_switcher_create(&switcher) == REACH_OK, "worst-case Switcher is created");
    if (windows == nullptr || switcher == nullptr)
    {
        reach_switcher_destroy(switcher);
        reach_window_tracking_destroy(windows);
        return;
    }
    reach_switcher_attach_services(switcher, nullptr, windows);
    reach_render_command_buffer_storage storage;
    reach_switcher_render_context render = {};
    render.theme = reach_theme_for_mode(REACH_THEME_MODE_DARK);
    render.icon_size_px = 64;
    int32_t all_ok = 1;
    auto send = [&](reach_ui_event_type type)
    {
        reach_ui_event event = {};
        event.type = type;
        reach_capsule_event_result result = {};
        reach_switcher_capsule_ops()->handle_event(switcher, &event, &result);
    };
    const float dpis[] = {1.0f, 1.25f, 1.5f, 2.0f};
    const reach_rect_f32 monitors[] = {{0.0f, 0.0f, 3840.0f, 2160.0f},
                                       {0.0f, 0.0f, 360.0f, 280.0f}};
    for (float dpi : dpis)
    {
        for (reach_rect_f32 monitor : monitors)
        {
            reach_switcher_arrange_context arrange = {};
            arrange.monitor_bounds = monitor;
            arrange.dpi_scale = dpi;
            arrange.transition_visible = 1;
            arrange.bounds_valid = 1;
            auto frame = [&]
            {
                (void)reach_switcher_arrange(switcher, &arrange);
                reach_result result =
                    reach_switcher_append_render_commands(switcher, &render, storage.get());
                if (result != REACH_OK || storage->group_count > REACH_MAX_RENDER_GROUPS ||
                    storage->count > REACH_MAX_RENDER_COMMANDS ||
                    reach_render_command_buffer_validate_groups(storage.get()) != REACH_OK)
                    all_ok = 0;
            };
            auto overshoot = [&]
            {
                auto start = std::chrono::steady_clock::now();
                while (std::chrono::steady_clock::now() - start < std::chrono::milliseconds(420))
                {
                    std::this_thread::sleep_for(std::chrono::milliseconds(15));
                    frame();
                }
            };
            worst_case_count = REACH_MAX_OPEN_WINDOWS;
            (void)reach_window_tracking_refresh(windows, nullptr);
            send(REACH_UI_EVENT_APP_SWITCH_BEGIN);
            frame();
            send(REACH_UI_EVENT_APP_SWITCH_PREVIOUS);
            frame();
            overshoot();
            for (size_t step = 0; step < REACH_MAX_OPEN_WINDOWS + 4; ++step)
            {
                send(REACH_UI_EVENT_APP_SWITCH_NEXT);
                frame();
            }
            for (size_t step = 0; step < 6; ++step)
            {
                send(REACH_UI_EVENT_APP_SWITCH_PREVIOUS);
                frame();
            }
            for (size_t step = 0; step < 3; ++step)
                send(REACH_UI_EVENT_APP_SWITCH_NEXT);
            frame();
            overshoot();
            worst_case_count = 5;
            (void)reach_window_tracking_refresh(windows, nullptr);
            reach_feature_tick_result tick = {};
            reach_switcher_notify_windows_changed(switcher, &tick);
            frame();
            send(REACH_UI_EVENT_APP_SWITCH_NEXT);
            frame();
            send(REACH_UI_EVENT_APP_SWITCH_CANCEL);
            frame();
        }
    }
    expect_true(all_ok, "worst-case Switcher navigation renders within the render budget");
    reach_switcher_destroy(switcher);
    reach_window_tracking_destroy(windows);
    worst_case_count = REACH_MAX_OPEN_WINDOWS;
}

static void test_switcher_shows_every_window_in_one_fitted_row(void)
{
    fake_count = REACH_MAX_OPEN_WINDOWS;
    for (size_t index = 0; index < fake_count; ++index)
    {
        fake_windows[index] = {};
        fake_windows[index].id = index + 1;
        fake_windows[index].title[0] = 'A';
        fake_frames[index] = {0.0f, 0.0f, 1600.0f, 900.0f};
    }
    fake_frames[1] = {0.0f, 0.0f, 600.0f, 1200.0f};
    reach_window_manager_port port = reach_test_stub_window_manager_port();
    port.ops.window_count = fake_window_count;
    port.ops.window_at = fake_window_at;
    port.ops.frame_bounds = fake_frame_bounds;
    reach_window_tracking *windows = nullptr;
    (void)reach_window_tracking_create(port, &windows);
    (void)reach_window_tracking_refresh(windows, nullptr);
    reach_switcher *switcher = nullptr;
    (void)reach_switcher_create(&switcher);
    reach_switcher_attach_services(switcher, nullptr, windows);
    reach_render_command_buffer_storage buffer_storage;
    reach_render_command_buffer &buffer = *buffer_storage;
    const reach_rect_f32 monitors[] = {
        {0, 0, 1920, 1080}, {100, -200, 3840, 2160}, {10, 20, 640, 360}};
    const float scales[] = {1.0f, 1.25f, 1.5f, 2.0f};
    for (reach_rect_f32 monitor : monitors)
    {
        for (float scale : scales)
        {
            reach_ui_event event = {};
            event.type = REACH_UI_EVENT_APP_SWITCH_BEGIN;
            reach_capsule_event_result result = {};
            reach_switcher_capsule_ops()->handle_event(switcher, &event, &result);
            event.type = REACH_UI_EVENT_APP_SWITCH_PREVIOUS;
            reach_switcher_capsule_ops()->handle_event(switcher, &event, &result);
            reach_switcher_arrange_context arrange = {};
            arrange.monitor_bounds = monitor;
            arrange.dpi_scale = scale;
            arrange.transition_visible = 1;
            (void)reach_switcher_arrange(switcher, &arrange);
            const reach_switcher_state *state = reach_switcher_state_ptr(switcher);
            expect_true(reach_switcher_thumbnail_count(switcher) == REACH_MAX_OPEN_WINDOWS,
                        "every open window is shown without paging");
            float common_height = 0.0f;
            float previous_right = -1.0e9f;
            for (size_t index = 0; index < reach_switcher_thumbnail_count(switcher); ++index)
            {
                reach_switcher_thumbnail_placement item = {};
                (void)reach_switcher_thumbnail_at(switcher, index, &item);
                if (index == 0)
                    common_height = item.destination.height;
                expect_true(fabsf(common_height - item.destination.height) < 0.01f,
                            "every preview shares one row height");
                expect_true(item.destination.x >= previous_right - 0.01f,
                            "previews do not overlap");
                previous_right = item.destination.x + item.destination.width;
                expect_true(item.destination.x >= state->bounds.x &&
                                previous_right <= state->bounds.x + state->bounds.width + 0.01f,
                            "every preview fits inside the Switcher");
            }
            expect_true(common_height > 0.0f && common_height < 125.0f * scale,
                        "many windows shrink the row height to fit");
            expect_true(state->bounds.x >= monitor.x && state->bounds.x + state->bounds.width <=
                                                            monitor.x + monitor.width + 0.01f,
                        "the Switcher stays inside the monitor");
            reach_switcher_render_context render = {};
            render.theme = reach_theme_for_mode(REACH_THEME_MODE_DARK);
            render.icon_size_px = 32;
            expect_true(reach_switcher_append_render_commands(switcher, &render, &buffer) ==
                            REACH_OK,
                        "every window fits the render budget");
            size_t titles = 0;
            for (size_t command = 0; command < buffer.count; ++command)
                titles += buffer.commands[command].type == REACH_RENDER_COMMAND_TEXT &&
                          buffer.commands[command].text_fit_to_clip != 0;
            expect_true(titles == 1, "the selected window keeps its clipped title label");
        }
    }
    reach_switcher_destroy(switcher);
    reach_window_tracking_destroy(windows);
}

static reach_rect_f32 rendered_label(const reach_switcher *switcher,
                                     const reach_render_command_buffer *buffer)
{
    double now = reach_motion_now_seconds();
    const reach_switcher_state *state = reach_switcher_state_ptr(switcher);
    for (size_t index = 0; index < buffer->count; ++index)
    {
        const reach_render_command *command = &buffer->commands[index];
        if (command->type != REACH_RENDER_COMMAND_TEXT || command->text_fit_to_clip == 0)
            continue;
        const reach_render_group *viewport =
            reach_render_command_buffer_group(buffer, command->group_id);
        const reach_render_group *position =
            viewport != nullptr ? reach_render_command_buffer_group(buffer, viewport->parent_id)
                                : nullptr;
        if (position == nullptr)
            break;
        return {state->bounds.x + reach_motion_value_at(&position->x, now), 0,
                position->bounds.width, position->bounds.height};
    }
    return {};
}

static void test_switcher_label_centers_and_pins_to_the_edge(void)
{
    fake_count = 5;
    for (size_t index = 0; index < fake_count; ++index)
    {
        fake_windows[index] = {};
        fake_windows[index].id = index + 1;
        fake_frames[index] = {0.0f, 0.0f, 1600.0f, 900.0f};
    }
    reach_window_manager_port port = reach_test_stub_window_manager_port();
    port.ops.window_count = fake_window_count;
    port.ops.window_at = fake_window_at;
    port.ops.frame_bounds = fake_frame_bounds;
    reach_window_tracking *windows = nullptr;
    (void)reach_window_tracking_create(port, &windows);
    reach_switcher *switcher = nullptr;
    (void)reach_switcher_create(&switcher);
    reach_switcher_attach_services(switcher, nullptr, windows);
    reach_render_command_buffer_storage buffer_storage;
    reach_render_command_buffer &buffer = *buffer_storage;
    reach_switcher_render_context render = {};
    render.theme = reach_theme_for_mode(REACH_THEME_MODE_DARK);
    render.icon_size_px = 32;
    reach_switcher_arrange_context arrange = {};
    arrange.monitor_bounds = {0, 0, 1920, 1080};
    arrange.dpi_scale = 1.0f;
    arrange.transition_visible = 1;
    const size_t lengths[] = {2, 30, 200};
    for (size_t length : lengths)
    {
        for (size_t index = 0; index < fake_count; ++index)
        {
            for (size_t at = 0; at < length; ++at)
                fake_windows[index].title[at] = 'W';
            fake_windows[index].title[length] = 0;
        }
        (void)reach_window_tracking_refresh(windows, nullptr);
        for (size_t selected = 0; selected < fake_count; ++selected)
        {
            reach_ui_event event = {};
            event.type = REACH_UI_EVENT_APP_SWITCH_BEGIN;
            reach_capsule_event_result result = {};
            reach_switcher_capsule_ops()->handle_event(switcher, &event, &result);
            event.type = REACH_UI_EVENT_APP_SWITCH_PREVIOUS;
            reach_switcher_capsule_ops()->handle_event(switcher, &event, &result);
            event.type = REACH_UI_EVENT_APP_SWITCH_NEXT;
            for (size_t step = 0; step < selected; ++step)
                reach_switcher_capsule_ops()->handle_event(switcher, &event, &result);
            (void)reach_switcher_arrange(switcher, &arrange);
            (void)reach_switcher_append_render_commands(switcher, &render, &buffer);
            const reach_switcher_state *state = reach_switcher_state_ptr(switcher);
            reach_switcher_thumbnail_placement card = {};
            (void)reach_switcher_thumbnail_at(switcher, state->selected_index, &card);
            reach_rect_f32 label = rendered_label(switcher, &buffer);
            float card_center = card.destination.x + card.destination.width * .5f;
            float inner_left = state->bounds.x + 24.0f;
            float inner_right = state->bounds.x + state->bounds.width - 24.0f;
            expect_true(label.width > 0 && label.x >= inner_left - 2.0f &&
                            label.x + label.width <= inner_right + 2.0f,
                        "the title stays inside the Switcher content area");
            bool fits_centered = card_center - label.width * .5f >= inner_left - 2.0f &&
                                 card_center + label.width * .5f <= inner_right + 2.0f;
            if (fits_centered)
                expect_true(fabsf(label.x + label.width * .5f - card_center) < 0.5f,
                            "a title that fits is centered under its card");
            else
                expect_true(fabsf(label.x - inner_left) < 2.0f ||
                                fabsf(label.x + label.width - inner_right) < 2.0f,
                            "a title that cannot be centered sits against the nearest edge");
        }
    }
    reach_switcher_destroy(switcher);
    reach_window_tracking_destroy(windows);
}

int main(void)
{
    test_switcher_presents_immediately_and_closes_before_activation();
    test_switcher_fits_variable_width_previews_and_keeps_selection_visible();
    test_switcher_worst_case_navigation_and_overshoot_render_within_budget();
    test_switcher_shows_every_window_in_one_fitted_row();
    test_switcher_label_centers_and_pins_to_the_edge();
    return failures == 0 ? 0 : 1;
}
