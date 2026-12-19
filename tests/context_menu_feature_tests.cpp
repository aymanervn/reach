#include "motion_clock_test_support.h"

#include "reach/features/context_menu.h"
#include "reach/features/common/window_preview_layout.h"
#include "test_utf16.h"

#include <math.h>
#include <memory>
#include <stdio.h>
#include <string.h>

static int failures;

static reach_rect_f32 test_menu_resolve_group_rect(const reach_render_command_buffer *buf,
                                                   uint64_t group_id, reach_rect_f32 local,
                                                   double now)
{
    reach_rect_f32 rect = local;
    uint64_t id = group_id;
    size_t depth = 0;
    while (id != 0 && id != 1 && depth++ < buf->group_count)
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

static size_t reach_context_menu_thumbnail_count(const reach_context_menu *menu)
{
    const reach_context_menu_state *state = reach_context_menu_state_ptr(menu);
    if (menu == nullptr || !state->open || !state->window_list_open)
        return 0;
    auto buf = std::make_unique<reach_render_command_buffer>();
    reach_context_menu_render_context ctx = {};
    ctx.theme = reach_theme_default();
    ctx.icon_size_px = 48;
    if (reach_context_menu_append_render_commands(const_cast<reach_context_menu *>(menu), &ctx,
                                                  buf.get()) != REACH_OK)
        return 0;
    size_t count = 0;
    for (size_t i = 0; i < buf->count; ++i)
        if (buf->commands[i].type == REACH_RENDER_COMMAND_WINDOW_THUMBNAIL)
            ++count;
    return count;
}

static reach_result reach_context_menu_thumbnail_at(const reach_context_menu *menu, size_t index,
                                                    reach_window_id *out_window,
                                                    reach_rect_f32 *out_destination)
{
    if (menu == nullptr || out_window == nullptr || out_destination == nullptr)
        return REACH_INVALID_ARGUMENT;
    *out_window = 0;
    *out_destination = {};
    auto buf = std::make_unique<reach_render_command_buffer>();
    reach_context_menu_render_context ctx = {};
    ctx.theme = reach_theme_default();
    ctx.icon_size_px = 48;
    if (reach_context_menu_append_render_commands(const_cast<reach_context_menu *>(menu), &ctx,
                                                  buf.get()) != REACH_OK)
        return REACH_ERROR;
    const reach_context_menu_state *state = reach_context_menu_state_ptr(menu);
    double now = reach_motion_now_seconds();
    size_t found = 0;
    for (size_t i = 0; i < buf->count; ++i)
    {
        const reach_render_command &cmd = buf->commands[i];
        if (cmd.type != REACH_RENDER_COMMAND_WINDOW_THUMBNAIL)
            continue;
        if (found++ == index)
        {
            *out_window = cmd.window_id;
            *out_destination = test_menu_resolve_group_rect(buf.get(), cmd.group_id, cmd.rect, now);
            out_destination->x += state->bounds.x;
            out_destination->y += state->bounds.y;
            return REACH_OK;
        }
    }
    return REACH_INVALID_ARGUMENT;
}

static void expect_true(int condition, const char *message)
{
    if (!condition)
    {
        ++failures;
        fprintf(stderr, "FAILED: %s\n", message);
    }
}

static void expect_near(float actual, float expected, float tolerance, const char *message)
{
    if (fabsf(actual - expected) > tolerance)
    {
        ++failures;
        fprintf(stderr, "FAILED: %s (expected %.3f, got %.3f)\n", message, expected, actual);
    }
}

static void test_power_commands_and_text(void)
{
    uint32_t commands[REACH_CONTEXT_MENU_MAX_ITEMS] = {};
    uint32_t icons[REACH_CONTEXT_MENU_MAX_ITEMS] = {};
    size_t count = 0;
    reach_context_menu_build_power_commands(commands, icons, &count);

    expect_true(count == 13, "power menu exposes thirteen commands");
    expect_true(commands[0] == REACH_CONTEXT_MENU_COMMAND_SYSTEM_INFORMATION,
                "system information is first command");
    expect_true(commands[9] == REACH_CONTEXT_MENU_COMMAND_POWER_SHUTDOWN,
                "shutdown command is tenth");
    expect_true(commands[11] == REACH_CONTEXT_MENU_COMMAND_POWER_SIGN_OUT,
                "sign out command is twelfth");
    expect_true(commands[12] == REACH_CONTEXT_MENU_COMMAND_RESET_TO_EXPLORER,
                "reset to Explorer is the last command");
    expect_true(icons[0] == REACH_VECTOR_ICON_INFO, "system information has info icon");
    expect_true(icons[11] == REACH_VECTOR_ICON_SIGN_OUT, "sign out command has sign out icon");
    expect_true(reach_test_utf16_equals_ascii(reach_context_menu_command_text(commands[0]),
                                              "System Information"),
                "system information text is stable");
    expect_true(
        reach_test_utf16_equals_ascii(reach_context_menu_command_text(commands[11]), "Sign out"),
        "sign out command text is stable");
    expect_true(reach_test_utf16_equals_ascii(reach_context_menu_command_text(0), ""),
                "unknown command text is empty");
}

static reach_capsule_pointer_result click_command(reach_context_menu *menu, uint32_t command,
                                                  double hold_seconds = 0.0)
{
    const reach_context_menu_state *state = reach_context_menu_state_ptr(menu);
    size_t index = 0;
    while (index < state->item_count && state->item_commands[index] != command)
        ++index;
    expect_true(index < state->item_count, "the clicked command is in the menu");

    reach_pointer_event pointer = {};
    pointer.coordinate_space = REACH_POINTER_COORDINATE_SURFACE_LOCAL;
    pointer.surface_relation = REACH_POINTER_SURFACE_INSIDE;
    pointer.button = REACH_POINTER_BUTTON_PRIMARY;
    pointer.x = (int32_t)(state->item_slots[index].x + state->item_slots[index].width * 0.5f);
    pointer.y = (int32_t)(state->item_slots[index].y + state->item_slots[index].height * 0.5f);
    reach_capsule_pointer_result result = {};
    pointer.kind = REACH_POINTER_EVENT_DOWN;
    reach_context_menu_capsule_ops()->handle_pointer(menu, &pointer, &result);
    reach_test_motion_clock_advance(hold_seconds);
    pointer.kind = REACH_POINTER_EVENT_UP;
    reach_context_menu_capsule_ops()->handle_pointer(menu, &pointer, &result);
    return result;
}

static int32_t menu_shows_text(reach_context_menu *menu, const char *text)
{
    auto buffer = std::make_unique<reach_render_command_buffer>();
    reach_context_menu_render_context ctx = {};
    ctx.theme = reach_theme_default();
    ctx.dpi_scale = 1.0f;
    (void)reach_context_menu_append_render_commands(menu, &ctx, buffer.get());
    for (size_t index = 0; index < buffer->count; ++index)
        if (buffer->commands[index].type == REACH_RENDER_COMMAND_TEXT &&
            reach_test_utf16_equals_ascii(buffer->commands[index].text, text))
            return 1;
    return 0;
}

static void test_reset_to_explorer_needs_two_separate_clicks(void)
{
    const uint32_t reset = REACH_CONTEXT_MENU_COMMAND_RESET_TO_EXPLORER;
    reach_context_menu *menu = nullptr;
    expect_true(reach_context_menu_create(&menu) == REACH_OK, "context menu is created for reset");
    reach_context_menu_open_context ctx = {};
    ctx.theme = reach_theme_default();
    ctx.dpi_scale = 1.0f;
    ctx.anchored = 1;
    ctx.anchor_button = {8.0f, 8.0f, 32.0f, 24.0f};
    ctx.bar_edge_y = 40.0f;
    ctx.drop_direction = REACH_POPUP_DROP_DOWN;
    ctx.monitor = {0.0f, 0.0f, 1920.0f, 1080.0f};
    reach_context_menu_open_power(menu, &ctx);

    reach_capsule_pointer_result result = click_command(menu, reset);
    expect_true(result.action.kind == REACH_FEATURE_ACTION_NONE && result.action.flags == 0,
                "one click never runs the reset or closes the menu");
    expect_true(result.redraw && menu_shows_text(menu, "Click again to reset"),
                "the first click asks for a second one");

    result = click_command(menu, reset);
    expect_true(result.action.kind == REACH_FEATURE_ACTION_NONE,
                "a fast double click never runs the reset");

    reach_test_motion_clock_advance(0.4);
    result = click_command(menu, reset, 0.2);
    expect_true(result.action.kind == REACH_FEATURE_ACTION_NONE,
                "a second press that starts too early never runs the reset");

    reach_test_motion_clock_advance(0.6);
    result = click_command(menu, reset);
    expect_true(result.action.kind == REACH_FEATURE_ACTION_EXECUTE_MENU_COMMAND &&
                    result.action.id == reset,
                "a separate second click runs the reset");

    (void)reach_context_menu_set_open(menu, 0);
    reach_context_menu_open_power(menu, &ctx);
    reach_test_motion_clock_advance(0.6);
    expect_true(!menu_shows_text(menu, "Click again to reset"),
                "reopening the menu shows the unarmed row");
    result = click_command(menu, reset);
    expect_true(result.action.kind == REACH_FEATURE_ACTION_NONE,
                "reopening the menu disarms the reset");

    reach_test_motion_clock_advance(0.6);
    result = click_command(menu, REACH_CONTEXT_MENU_COMMAND_POWER_LOCK);
    expect_true(result.action.kind == REACH_FEATURE_ACTION_EXECUTE_MENU_COMMAND &&
                    result.action.id == REACH_CONTEXT_MENU_COMMAND_POWER_LOCK,
                "an armed reset leaves the other rows alone");
    reach_context_menu_destroy(menu);
}

static void test_window_list_remove(void)
{
    reach_context_menu *menu = nullptr;
    if (reach_context_menu_create(&menu) != REACH_OK || menu == nullptr)
    {
        ++failures;
        fprintf(stderr, "FAILED: context menu creation\n");
        return;
    }

    reach_menu_request request = {};
    request.window_count = 3;
    request.windows[0].window = 11;
    request.windows[1].window = 22;
    request.windows[2].window = 33;
    reach_copy_utf16(request.windows[0].title, 260, (const uint16_t *)L"one");
    reach_copy_utf16(request.windows[1].title, 260, (const uint16_t *)L"two");
    reach_copy_utf16(request.windows[2].title, 260, (const uint16_t *)L"three");

    reach_context_menu_open_context ctx = {};
    ctx.theme = reach_theme_default();
    ctx.dpi_scale = 1.0f;
    ctx.anchored = 1;
    ctx.anchor_button = {380.0f, 960.0f, 40.0f, 40.0f};
    ctx.bar_edge_y = 1000.0f;
    ctx.drop_direction = REACH_POPUP_DROP_UP;
    ctx.monitor = {0.0f, 0.0f, 1920.0f, 1080.0f};
    ctx.request = &request;
    reach_context_menu_open_window_list(menu, 0, &ctx);

    const reach_context_menu_state *state = reach_context_menu_state_ptr(menu);
    expect_true(state->item_count == 3, "window list opens with every entry");
    expect_true(state->item_slots[0].x >= 0.0f && state->item_slots[0].y >= 0.0f &&
                    state->item_slots[0].x + state->item_slots[0].width <= state->bounds.width &&
                    state->item_slots[0].y + state->item_slots[0].height <= state->bounds.height,
                "window-list items use surface-local coordinates");

    size_t remaining = reach_context_menu_window_list_remove(menu, 22);
    expect_true(remaining == 2, "removing an entry drops the item count");
    expect_true(state->item_windows[0] == 11 && state->item_windows[1] == 33,
                "remaining entries keep their order");
    expect_true(reach_test_utf16_equals_ascii(state->item_titles[1], "three"),
                "titles shift with their windows");
    expect_true(state->item_windows[2] == 0, "trailing entry is cleared");

    expect_true(reach_context_menu_window_list_remove(menu, 99) == 2,
                "removing an unknown window changes nothing");

    reach_context_menu_destroy(menu);
}

static void test_capsule_owns_popup_pointer_policy(void)
{
    reach_context_menu *menu = nullptr;
    expect_true(reach_context_menu_create(&menu) == REACH_OK,
                "context menu is created for popup policy");
    if (menu == nullptr)
    {
        return;
    }

    reach_context_menu_open_context ctx = {};
    ctx.theme = reach_theme_default();
    ctx.dpi_scale = 1.0f;
    ctx.anchored = 1;
    ctx.anchor_button = {1200.0f, 8.0f, 32.0f, 24.0f};
    ctx.bar_edge_y = 40.0f;
    ctx.drop_direction = REACH_POPUP_DROP_DOWN;
    ctx.monitor = {0.0f, 0.0f, 1920.0f, 1080.0f};
    reach_context_menu_open_power(menu, &ctx);

    reach_pointer_event pointer = {};
    pointer.kind = REACH_POINTER_EVENT_DOWN;
    pointer.coordinate_space = REACH_POINTER_COORDINATE_SURFACE_LOCAL;
    pointer.surface_relation = REACH_POINTER_SURFACE_OUTSIDE;
    pointer.button = REACH_POINTER_BUTTON_PRIMARY;
    pointer.owner_trigger = 1;
    reach_capsule_pointer_result result = {};
    reach_context_menu_capsule_ops()->handle_pointer(menu, &pointer, &result);
    expect_true(result.handled && result.continue_source_sequence &&
                    !result.cancel_source_sequence &&
                    result.action.kind == REACH_FEATURE_ACTION_NONE,
                "the power menu preserves its primary owner sequence until toggle release");

    pointer.owner_trigger = 0;
    reach_context_menu_capsule_ops()->handle_pointer(menu, &pointer, &result);
    expect_true(result.handled && result.cancel_source_sequence &&
                    !result.continue_source_sequence &&
                    result.action.kind == REACH_FEATURE_ACTION_CLOSE_SELF,
                "the context menu closes and cancels an arbitrary outside primary press");

    pointer.button = REACH_POINTER_BUTTON_SECONDARY;
    reach_context_menu_capsule_ops()->handle_pointer(menu, &pointer, &result);
    expect_true(result.handled && result.continue_source_sequence &&
                    !result.cancel_source_sequence &&
                    result.action.kind == REACH_FEATURE_ACTION_CLOSE_SELF,
                "the context menu closes before continuing an outside secondary press");

    reach_menu_request request = {};
    request.window_count = 1;
    request.windows[0].window = 11;
    reach_copy_utf16(request.windows[0].title, 260, (const uint16_t *)L"one");
    ctx.anchor_button = {700.0f, 1000.0f, 40.0f, 40.0f};
    ctx.bar_edge_y = 1000.0f;
    ctx.drop_direction = REACH_POPUP_DROP_UP;
    ctx.request = &request;
    reach_context_menu_open_window_list(menu, 3, &ctx);
    pointer.button = REACH_POINTER_BUTTON_PRIMARY;
    pointer.owner_trigger = 1;
    reach_context_menu_capsule_ops()->handle_pointer(menu, &pointer, &result);
    expect_true(result.handled && result.continue_source_sequence &&
                    !result.cancel_source_sequence &&
                    result.action.kind == REACH_FEATURE_ACTION_CLOSE_SELF,
                "the passive window list closes without cancelling its Dock owner sequence");

    reach_context_menu_destroy(menu);
}

static reach_menu_request make_request(void)
{
    reach_menu_request request = {};
    request.pin_id = 0;
    request.window = 4242;
    request.commands[0] = REACH_CONTEXT_MENU_COMMAND_OPEN_NEW;
    request.commands[1] = REACH_CONTEXT_MENU_COMMAND_CLOSE_ALL;
    request.command_count = 2;
    request.path[0] = 'a';
    request.path[1] = 0;
    request.window_count = 2;
    request.windows[0].window = 11;
    request.windows[1].window = 22;
    return request;
}

static void test_menu_commands_execute_only_from_the_published_snapshot(void)
{
    reach_menu_request request = make_request();
    uintptr_t windows[REACH_MENU_MAX_WINDOWS] = {11, 22};

    reach_capsule_action allowed = {};
    reach_context_menu_command_action(&request, windows, REACH_CONTEXT_MENU_COMMAND_OPEN_NEW,
                                      &allowed);
    expect_true(allowed.kind == REACH_FEATURE_ACTION_OPEN_TARGET,
                "a published command resolves to a complete target");
    expect_true(allowed.target.path == request.path &&
                    (allowed.flags & REACH_FEATURE_ACTION_FLAG_NEW_INSTANCE) != 0,
                "open-new carries the request path and asks for a new instance");
    expect_true((allowed.flags & REACH_FEATURE_ACTION_FLAG_CLOSE_SELF_FIRST) != 0,
                "acting on a menu command dismisses the menu first");

    reach_capsule_action withheld = {};
    reach_context_menu_command_action(&request, windows, REACH_CONTEXT_MENU_COMMAND_UNPIN,
                                      &withheld);
    expect_true(withheld.kind == REACH_FEATURE_ACTION_NONE,
                "a command the owner never published is refused");

    reach_capsule_action close_all = {};
    reach_context_menu_command_action(&request, windows, REACH_CONTEXT_MENU_COMMAND_CLOSE_ALL,
                                      &close_all);
    expect_true(close_all.kind == REACH_FEATURE_ACTION_CLOSE_WINDOWS &&
                    close_all.window_count == 2 && close_all.windows == windows,
                "close-all carries the window set captured when the menu opened");

    request.window_count = 0;
    reach_capsule_action close_one = {};
    reach_context_menu_command_action(&request, windows, REACH_CONTEXT_MENU_COMMAND_CLOSE_ALL,
                                      &close_one);
    expect_true(close_one.kind == REACH_FEATURE_ACTION_CLOSE_WINDOW && close_one.window == 4242,
                "close-all falls back to the item's own window when the set is empty");

    reach_capsule_action power = {};
    reach_context_menu_command_action(&request, windows, REACH_CONTEXT_MENU_COMMAND_POWER_SLEEP,
                                      &power);
    expect_true(power.kind == REACH_FEATURE_ACTION_EXECUTE_MENU_COMMAND &&
                    power.id == REACH_CONTEXT_MENU_COMMAND_POWER_SLEEP,
                "power commands stay system actions and skip the item snapshot");
}

static void expect_hold_matches_shape(const reach_context_menu *menu, const reach_rect_union *shape,
                                      reach_rect_f32 slot, float bar_edge_y, reach_rect_f32 area)
{
    reach_rect_f32 popup = reach_context_menu_state_ptr(menu)->bounds;
    const float margin = 12.0f;
    int32_t mismatch = 0;
    int32_t beside_slot_held = 0;
    for (float y = area.y; y < area.y + area.height; y += 1.0f)
    {
        for (float x = area.x; x < area.x + area.width; x += 1.0f)
        {
            int32_t in_popup = x >= popup.x - margin && x < popup.x + popup.width + margin &&
                               y >= popup.y - margin && y < popup.y + popup.height + margin &&
                               y < bar_edge_y;
            int32_t in_slot = x >= slot.x - margin && x < slot.x + slot.width + margin &&
                              y >= fminf(slot.y - margin, bar_edge_y) &&
                              y < slot.y + slot.height + margin;
            float left = fminf(popup.x, slot.x);
            float right = fmaxf(popup.x + popup.width, slot.x + slot.width);
            int32_t in_corridor = x >= left - margin && x < right + margin &&
                                  y >= popup.y + popup.height && y < bar_edge_y;
            int32_t expected = in_popup || in_slot || in_corridor;
            int32_t published = reach_rect_union_contains(shape, x, y);
            int32_t held = reach_context_menu_window_list_holds_pointer(menu, x, y);
            mismatch |= expected != published || published != held;
            int32_t beside =
                y >= bar_edge_y && (x < slot.x - margin || x >= slot.x + slot.width + margin);
            beside_slot_held |= beside && held;
        }
    }
    expect_true(!mismatch, "every watched point holds the list and every other point releases it");
    expect_true(!beside_slot_held, "the bar beside the item does not hold the list open");
}

static void test_window_list_holds_the_pointer_across_the_gap(void)
{
    reach_context_menu *menu = nullptr;
    if (reach_context_menu_create(&menu) != REACH_OK || menu == nullptr)
    {
        ++failures;
        fprintf(stderr, "FAILED: context menu creation\n");
        return;
    }

    expect_true(reach_context_menu_window_list_target(menu) == REACH_CONTEXT_MENU_NO_TARGET,
                "a closed menu reports no window-list target");
    expect_true(!reach_context_menu_window_list_holds_pointer(menu, 400.0f, 900.0f),
                "a closed menu never holds the pointer");

    reach_menu_request request = {};
    request.target_index = 3;
    request.anchored = 1;
    request.anchor_button = {380.0f, 1012.8f, 38.4f, 38.4f};
    request.bar_edge_y = 1000.0f;
    request.drop_direction = REACH_POPUP_DROP_UP;

    request.window_count = 2;
    request.windows[0].window = 11;
    request.windows[1].window = 22;
    reach_copy_utf16(request.windows[0].title, 260, (const uint16_t *)L"one");
    reach_copy_utf16(request.windows[1].title, 260, (const uint16_t *)L"two");

    reach_context_menu_open_context ctx = {};
    ctx.theme = reach_theme_default();
    ctx.dpi_scale = 1.0f;
    ctx.anchored = request.anchored;
    ctx.anchor_button = request.anchor_button;
    ctx.bar_edge_y = request.bar_edge_y;
    ctx.drop_direction = request.drop_direction;
    ctx.monitor = {0.0f, 0.0f, 1920.0f, 1080.0f};
    ctx.request = &request;
    reach_context_menu_open_window_list(menu, request.target_index, &ctx);

    const reach_context_menu_state *state = reach_context_menu_state_ptr(menu);
    expect_true(reach_context_menu_window_list_target(menu) == 3,
                "an open window list reports the item it belongs to");

    float inside_x = state->bounds.x + state->bounds.width * 0.5f;
    float inside_y = state->bounds.y + state->bounds.height * 0.5f;
    expect_true(reach_context_menu_window_list_holds_pointer(menu, inside_x, inside_y),
                "the pointer inside the list holds it open");

    float gap_y = state->bounds.y + state->bounds.height + 4.0f;
    expect_true(reach_context_menu_window_list_holds_pointer(menu, 400.0f, gap_y),
                "the pointer in the gap between the item and the list holds it open");

    expect_true(!reach_context_menu_window_list_holds_pointer(menu, 40.0f, 200.0f),
                "the pointer well away from both dismisses the list");

    reach_rect_union shape = {};
    expect_true(reach_context_menu_window_list_hold_shape(menu, &shape),
                "an open window list publishes the shape for the platform to watch");
    expect_hold_matches_shape(menu, &shape, request.anchor_button, request.bar_edge_y,
                              {200.0f, 600.0f, 500.0f, 480.0f});

    reach_context_menu_destroy(menu);
}

static void test_window_list_holds_the_pointer_from_the_icon_to_the_preview(void)
{
    const float scales[] = {1.0f, 1.25f, 1.5f};
    for (float scale : scales)
    {
        const float dock_top = 1000.0f;
        const float dock_height = 64.0f * scale;
        const float margin = 12.0f * scale;
        reach_menu_request request = {};
        request.anchored = 1;
        request.anchor_button = {400.0f, dock_top + dock_height * 0.2f, 40.0f * scale,
                                 dock_height * 0.6f};
        request.bar_edge_y = dock_top;
        request.drop_direction = REACH_POPUP_DROP_UP;
        request.window_count = 1;
        request.windows[0].window = 11;
        reach_copy_utf16(request.windows[0].title, 260, (const uint16_t *)L"one");
        reach_context_menu_open_context ctx = {};
        ctx.theme = reach_theme_default();
        ctx.dpi_scale = scale;
        ctx.anchored = 1;
        ctx.anchor_button = request.anchor_button;
        ctx.bar_edge_y = request.bar_edge_y;
        ctx.drop_direction = request.drop_direction;
        ctx.monitor = {0.0f, 0.0f, 1920.0f, 1400.0f};
        ctx.request = &request;
        reach_context_menu *menu = nullptr;
        reach_context_menu_create(&menu);
        reach_context_menu_open_window_list(menu, 0, &ctx);

        const reach_rect_f32 slot = request.anchor_button;
        const reach_rect_f32 popup = reach_context_menu_state_ptr(menu)->bounds;
        const float center_x = slot.x + slot.width * 0.5f;
        int32_t path_dropped = 0;
        for (float y = slot.y + slot.height * 0.5f; y > popup.y + popup.height * 0.5f; y -= 1.0f)
        {
            path_dropped |= !reach_context_menu_window_list_holds_pointer(menu, center_x, y);
        }
        expect_true(!path_dropped, "the icon to preview path never drops the list");

        int32_t beside_held = 0;
        for (float y = dock_top; y < dock_top + dock_height; y += 1.0f)
        {
            beside_held |=
                reach_context_menu_window_list_holds_pointer(menu, slot.x - margin - 1.0f, y);
            beside_held |= reach_context_menu_window_list_holds_pointer(
                menu, slot.x + slot.width + margin + 1.0f, y);
        }
        expect_true(!beside_held, "the dock beside the icon does not hold the list open");
        reach_context_menu_destroy(menu);
    }
}

static reach_window_snapshot preview_windows[REACH_MENU_MAX_WINDOWS];
static reach_rect_f32 preview_frames[REACH_MENU_MAX_WINDOWS];
static size_t preview_window_count;

static void reset_preview_windows(size_t count)
{
    preview_window_count = count;
    for (size_t index = 0; index < count; ++index)
    {
        preview_windows[index] = {};
        preview_windows[index].id = index + 1;
        preview_windows[index].title[0] = 'A';
        preview_frames[index] = {0, 0, 1600, 900};
    }
}

static size_t preview_count(const reach_window_manager *)
{
    return preview_window_count;
}

static reach_result preview_at(const reach_window_manager *, size_t index,
                               reach_window_snapshot *out)
{
    if (index >= preview_window_count)
    {
        return REACH_INVALID_ARGUMENT;
    }
    *out = preview_windows[index];
    return REACH_OK;
}

static reach_result preview_frame(const reach_window_manager *, reach_window_id window,
                                  reach_rect_f32 *out)
{
    if (window == 0 || window > REACH_MENU_MAX_WINDOWS)
    {
        return REACH_ERROR;
    }
    *out = preview_frames[window - 1];
    return REACH_OK;
}

static void advance_preview_layout(reach_context_menu *menu,
                                   const reach_context_menu_open_context *ctx, double seconds)
{
    reach_feature_tick_result tick = {};
    reach_test_motion_clock_advance(seconds);
    reach_context_menu_capsule_ops()->tick(menu, seconds, &tick);
    reach_context_menu_reanchor(menu, ctx);
}

static void expect_window_list_renders(reach_context_menu *menu, const char *message);

static void test_preview_row_fits_every_window_across_dpi(void)
{
    expect_near(reach_window_preview_aspect({0, 0, 600, 1200}), 0.5f, 0.001f,
                "portrait geometry keeps its aspect");
    expect_near(reach_window_preview_aspect({0, 0, NAN, 1200}), 1.0f, 0.001f,
                "invalid geometry uses a finite fallback");
    const float square_aspects[] = {1.0f, 1.0f};
    expect_near(reach_window_preview_row_fit(square_aspects, 2, 100.0f, 10.0f, 105.0f), 0.5f,
                0.001f, "an overflowing row shrinks height and gaps together to fit");
    expect_near(reach_window_preview_row_fit(square_aspects, 2, 100.0f, 10.0f, 500.0f), 1.0f,
                0.001f, "a row that fits keeps its natural size");
    reach_menu_request request = {};
    request.window_count = REACH_MENU_MAX_WINDOWS;
    reset_preview_windows(request.window_count);
    for (size_t index = 0; index < request.window_count; ++index)
    {
        request.windows[index].window = index + 1;
    }
    preview_frames[1] = {0, 0, 600, 1200};
    preview_frames[2] = {0, 0, 2400, 900};
    reach_window_manager_port port = {};
    port.ops.window_count = preview_count;
    port.ops.window_at = preview_at;
    port.ops.frame_bounds = preview_frame;
    reach_window_tracking *windows = nullptr;
    expect_true(reach_window_tracking_create(port, &windows) == REACH_OK, "preview cache exists");
    reach_window_tracking_refresh(windows, nullptr);
    reach_context_menu *menu = nullptr;
    reach_context_menu_create(&menu);
    reach_context_menu_attach_services(menu, windows, nullptr);
    reach_context_menu_open_context ctx = {};
    ctx.theme = reach_theme_default();
    ctx.anchored = 1;
    ctx.drop_direction = REACH_POPUP_DROP_UP;
    ctx.request = &request;
    const float scales[] = {1.0f, 1.25f, 1.5f, 2.0f};
    const reach_rect_f32 monitors[] = {{-100, 50, 1920, 1080},
                                       {100, 50, 2560, 1440},
                                       {100, -200, 3840, 2160},
                                       {10, 20, 640, 360},
                                       {10, 20, 320, 180}};
    for (reach_rect_f32 monitor : monitors)
    {
        for (float scale : scales)
        {
            ctx.monitor = monitor;
            ctx.dpi_scale = scale;
            ctx.anchor_button = {monitor.x + monitor.width * 0.5f, monitor.y + monitor.height - 40,
                                 40, 40};
            ctx.bar_edge_y = ctx.anchor_button.y;
            reach_context_menu_open_window_list(menu, 0, &ctx);
            advance_preview_layout(menu, &ctx, 0.8);
            expect_true(reach_context_menu_state_ptr(menu)->item_count == REACH_MENU_MAX_WINDOWS,
                        "preview capacity is independent of command capacity");
            size_t visible = reach_context_menu_thumbnail_count(menu);
            expect_true(visible >= 1 && visible <= 20,
                        "paginated previews cap each page to at most twenty windows");
            expect_window_list_renders(menu, "every page fits the render budget");
            const reach_context_menu_state *state = reach_context_menu_state_ptr(menu);
            expect_true(state->paginated == 1, "many windows paginate instead of shrinking");
            expect_true(
                state->bounds.x >= monitor.x && state->bounds.y >= monitor.y &&
                    state->bounds.x + state->bounds.width <= monitor.x + monitor.width + 0.01f &&
                    state->bounds.y + state->bounds.height <= monitor.y + monitor.height + 0.01f,
                "preview popup fits its monitor");
            float common_height = 0.0f;
            float previous_right = -INFINITY;
            for (size_t index = 0; index < visible; ++index)
            {
                reach_window_id window = 0;
                reach_rect_f32 rect = {};
                reach_context_menu_thumbnail_at(menu, index, &window, &rect);
                expect_true(window == index + 1, "previews keep their source order");
                if (window == 0 || window > REACH_MENU_MAX_WINDOWS)
                {
                    continue;
                }
                if (index == 0)
                {
                    common_height = rect.height;
                }
                expect_near(rect.height, common_height, 0.01f,
                            "every preview shares one row height");
                expect_near(rect.width / rect.height,
                            reach_window_preview_aspect(preview_frames[window - 1]), 0.001f,
                            "each preview retains its source ratio");
                expect_true(rect.x >= previous_right - 0.01f, "previews do not overlap");
                previous_right = rect.x + rect.width;
                expect_true(
                    rect.x >= state->bounds.x && rect.y >= state->bounds.y &&
                        rect.x + rect.width <= state->bounds.x + state->bounds.width + 0.01f &&
                        rect.y + rect.height <= state->bounds.y + state->bounds.height + 0.01f,
                    "complete previews fit inside the popup");
            }
            if (monitor.width >= 1920.0f && monitor.height >= 1080.0f)
            {
                expect_near(common_height, 80.0f * scale, 0.01f,
                            "paginated previews keep their full nominal height");
            }
        }
    }

    request.window_count = 3;
    ctx.monitor = {0, 0, 1920, 1080};
    for (float scale : scales)
    {
        ctx.dpi_scale = scale;
        ctx.anchor_button = {940, 1040, 40, 40};
        ctx.bar_edge_y = ctx.anchor_button.y;
        reach_context_menu_set_open(menu, 0);
        reach_context_menu_open_window_list(menu, 0, &ctx);
        advance_preview_layout(menu, &ctx, 0.2);
        reach_window_id window = 0;
        reach_rect_f32 rect = {};
        reach_context_menu_thumbnail_at(menu, 0, &window, &rect);
        expect_true(reach_context_menu_thumbnail_count(menu) == 3, "few windows all show");
        expect_near(rect.height, 80.0f * scale, 0.01f,
                    "unconstrained preview height is DPI-scaled DP");
    }
    reach_context_menu_destroy(menu);
    reach_window_tracking_destroy(windows);
}

static void test_preview_membership_refresh_and_reanchor(void)
{
    reset_preview_windows(3);
    reach_window_manager_port port = {};
    port.ops.window_count = preview_count;
    port.ops.window_at = preview_at;
    port.ops.frame_bounds = preview_frame;
    reach_window_tracking *windows = nullptr;
    reach_window_tracking_create(port, &windows);
    reach_window_tracking_refresh(windows, nullptr);
    reach_context_menu *menu = nullptr;
    reach_context_menu_create(&menu);
    reach_context_menu_attach_services(menu, windows, nullptr);
    reach_menu_request request = {};
    request.window_count = 3;
    request.anchored = 1;
    request.drop_direction = REACH_POPUP_DROP_UP;
    request.anchor_button = {400, 1000, 40, 40};
    request.bar_edge_y = 1000;
    for (size_t index = 0; index < request.window_count; ++index)
    {
        request.windows[index].window = index + 1;
    }
    reach_context_menu_open_context ctx = {};
    ctx.theme = reach_theme_default();
    ctx.monitor = {0, 0, 1920, 1080};
    ctx.dpi_scale = 1.0f;
    ctx.anchored = request.anchored;
    ctx.drop_direction = request.drop_direction;
    ctx.anchor_button = request.anchor_button;
    ctx.bar_edge_y = request.bar_edge_y;
    ctx.request = &request;
    reach_context_menu_open_window_list(menu, 0, &ctx);
    size_t generation = reach_context_menu_preview_generation(menu);
    ctx.dpi_scale = 1.5f;
    ctx.anchor_button = {1500, 900, 40, 40};
    ctx.bar_edge_y = 900;
    reach_context_menu_reanchor(menu, &ctx);
    expect_true(reach_context_menu_preview_generation(menu) == generation,
                "DPI and anchor changes reuse source membership");
    expect_true(reach_context_menu_window_list_holds_pointer(menu, 1510, 920),
                "hold region follows the current anchor");
    expect_true(!reach_context_menu_window_list_holds_pointer(menu, 410, 1020),
                "hold region retires the old anchor");
    reach_feature_tick_result tick = {};
    preview_windows[1].minimized = 1;
    reach_window_tracking_refresh(windows, nullptr);
    reach_context_menu_notify_windows_changed(menu, &tick);
    reach_window_id window = 0;
    reach_rect_f32 rect = {};
    reach_context_menu_thumbnail_at(menu, 1, &window, &rect);
    expect_true(window != 0, "a minimized window keeps its live preview");
    preview_windows[1].minimized = 0;
    preview_frames[1] = {0, 0, 1200, 600};
    reach_window_tracking_refresh(windows, nullptr);
    reach_context_menu_notify_windows_changed(menu, &tick);
    reach_context_menu_thumbnail_at(menu, 1, &window, &rect);
    expect_true(window == 2, "restoration republishes the live source");
    expect_near(rect.width / rect.height, 2.0f, 0.001f, "resize uses refreshed source geometry");
    preview_window_count = 2;
    reach_window_tracking_refresh(windows, nullptr);
    reach_context_menu_notify_windows_changed(menu, &tick);
    expect_true(reach_context_menu_state_ptr(menu)->item_count == 2,
                "departed windows disappear without a new hover");
    preview_window_count = 3;
    reach_window_tracking_refresh(windows, nullptr);
    request.target_index = 4;
    request.anchor_button = ctx.anchor_button;
    request.bar_edge_y = ctx.bar_edge_y;
    reach_context_menu_refresh_window_list(menu, &request);
    expect_true(reach_context_menu_is_open(menu) &&
                    reach_context_menu_window_list_target(menu) == 4 &&
                    reach_context_menu_state_ptr(menu)->item_count == 3,
                "same-owner refresh updates its index and added sources without closing");
    ctx.monitor = {0, 0, 640, 360};
    ctx.anchor_button = {300, 320, 40, 40};
    ctx.bar_edge_y = 320;
    reach_context_menu_reanchor(menu, &ctx);
    expect_true(reach_context_menu_thumbnail_count(menu) >= 1 &&
                    reach_context_menu_state_ptr(menu)->item_count == 3,
                "constrained sources paginate while keeping all items tracked");
    preview_window_count = 2;
    reach_window_tracking_refresh(windows, nullptr);
    reach_context_menu_notify_windows_changed(menu, &tick);
    expect_true(reach_context_menu_thumbnail_count(menu) >= 1 &&
                    reach_context_menu_state_ptr(menu)->item_count == 2,
                "departure leaves the surviving sources visible");
    preview_window_count = 0;
    reach_window_tracking_refresh(windows, nullptr);
    reach_context_menu_notify_windows_changed(menu, &tick);
    expect_true(!reach_context_menu_is_open(menu), "the last departure closes the popup");
    reach_context_menu_destroy(menu);
    reach_window_tracking_destroy(windows);
}

static float first_thumbnail_height(const reach_context_menu *menu)
{
    reach_window_id window = 0;
    reach_rect_f32 rect = {};
    reach_context_menu_thumbnail_at(menu, 0, &window, &rect);
    return rect.height;
}

static void expect_window_list_renders(reach_context_menu *menu, const char *message)
{
    static reach_render_command_buffer buffer;
    reach_context_menu_render_context render = {};
    render.theme = reach_theme_default();
    render.dpi_scale = 1.0f;
    render.icon_size_px = 32;
    reach_result result = reach_context_menu_append_render_commands(menu, &render, &buffer);
    if (result != REACH_OK)
    {
        printf("render result=%d\n", (int)result);
    }
    expect_true(result == REACH_OK, message);
}

static int32_t find_title(const reach_render_command_buffer *buffer, uint64_t card_group,
                          reach_render_command *out)
{
    for (size_t index = 0; index < buffer->count; ++index)
        if (buffer->commands[index].type == REACH_RENDER_COMMAND_TEXT &&
            buffer->commands[index].group_id == card_group)
        {
            *out = buffer->commands[index];
            return 1;
        }
    return 0;
}

static void test_hovered_card_keeps_its_title_in_place(void)
{
    reset_preview_windows(2);
    reach_window_manager_port port = {};
    port.ops.window_count = preview_count;
    port.ops.window_at = preview_at;
    port.ops.frame_bounds = preview_frame;
    reach_window_tracking *windows = nullptr;
    reach_window_tracking_create(port, &windows);
    reach_window_tracking_refresh(windows, nullptr);
    reach_context_menu *menu = nullptr;
    reach_context_menu_create(&menu);
    reach_context_menu_attach_services(menu, windows, nullptr);
    reach_menu_request request = {};
    request.window_count = 2;
    request.windows[0].window = 1;
    request.windows[1].window = 2;
    reach_context_menu_open_context ctx = {};
    ctx.theme = reach_theme_default();
    ctx.monitor = {0, 0, 1920, 1080};
    ctx.anchored = 1;
    ctx.drop_direction = REACH_POPUP_DROP_UP;
    ctx.anchor_button = {940, 1040, 40, 40};
    ctx.bar_edge_y = 1040;
    ctx.request = &request;
    static reach_render_command_buffer buffer;
    reach_context_menu_render_context render = {};
    render.theme = reach_theme_default();
    render.dpi_scale = 1.0f;
    render.icon_size_px = 32;
    const float scales[] = {1.0f, 1.5f};
    for (float scale : scales)
    {
        ctx.dpi_scale = scale;
        reach_context_menu_set_open(menu, 0);
        reach_context_menu_open_window_list(menu, 0, &ctx);
        advance_preview_layout(menu, &ctx, 0.5);
        expect_true(reach_context_menu_append_render_commands(menu, &render, &buffer) == REACH_OK,
                    "a resting window list renders");
        reach_render_command resting = {};
        uint64_t card_group = 0;
        for (size_t index = 0; index < buffer.count && card_group == 0; ++index)
            if (buffer.commands[index].type == REACH_RENDER_COMMAND_TEXT)
                card_group = buffer.commands[index].group_id;
        expect_true(find_title(&buffer, card_group, &resting), "a resting card has its title");
        reach_rect_f32 slot = reach_context_menu_state_ptr(menu)->item_slots[0];
        reach_pointer_event pointer = {};
        pointer.kind = REACH_POINTER_EVENT_MOVE;
        pointer.coordinate_space = REACH_POINTER_COORDINATE_SURFACE_LOCAL;
        pointer.surface_relation = REACH_POINTER_SURFACE_INSIDE;
        const float targets[][2] = {
            {slot.x + slot.width * .5f, slot.y + slot.height * .5f},
            {slot.x + slot.width * .5f + 16.0f * scale, slot.y + slot.height * .5f}};
        for (const auto &target : targets)
        {
            pointer.x = (int32_t)target[0];
            pointer.y = (int32_t)target[1];
            reach_capsule_pointer_result moved = {};
            reach_context_menu_capsule_ops()->handle_pointer(menu, &pointer, &moved);
            advance_preview_layout(menu, &ctx, 0.05);
            expect_true(reach_context_menu_append_render_commands(menu, &render, &buffer) ==
                            REACH_OK,
                        "a hovered card with its stage-style pill renders");
            reach_render_command hovered = {};
            expect_true(find_title(&buffer, card_group, &hovered) &&
                            hovered.rect.x == resting.rect.x && hovered.rect.y == resting.rect.y &&
                            hovered.rect.width == resting.rect.width &&
                            hovered.rect.height == resting.rect.height &&
                            hovered.text_size == resting.text_size &&
                            hovered.text_fit_to_clip == resting.text_fit_to_clip,
                        "hovering a card keeps its centered pill title fixed");
        }
    }
    reach_context_menu_destroy(menu);
    reach_window_tracking_destroy(windows);
}

static void test_preview_pagination_and_arrows(void)
{
    const size_t count = 25;
    reset_preview_windows(count);
    for (size_t index = 0; index < count; ++index)
        preview_frames[index] = {0, 0, 900, 900};
    reach_window_manager_port port = {};
    port.ops.window_count = preview_count;
    port.ops.window_at = preview_at;
    port.ops.frame_bounds = preview_frame;
    reach_window_tracking *windows = nullptr;
    reach_window_tracking_create(port, &windows);
    reach_window_tracking_refresh(windows, nullptr);
    reach_context_menu *menu = nullptr;
    reach_context_menu_create(&menu);
    reach_context_menu_attach_services(menu, windows, nullptr);
    reach_menu_request request = {};
    request.window_count = count;
    for (size_t index = 0; index < count; ++index)
        request.windows[index].window = index + 1;
    reach_context_menu_open_context ctx = {};
    ctx.theme = reach_theme_default();
    ctx.monitor = {0, 0, 3840, 2160};
    ctx.dpi_scale = 1.0f;
    ctx.anchored = 1;
    ctx.drop_direction = REACH_POPUP_DROP_UP;
    ctx.anchor_button = {1900, 2120, 40, 40};
    ctx.bar_edge_y = 2120;
    ctx.request = &request;
    reach_context_menu_open_window_list(menu, 0, &ctx);
    advance_preview_layout(menu, &ctx, 0.5);
    expect_window_list_renders(menu, "a paginated window list renders");
    const reach_context_menu_state *state = reach_context_menu_state_ptr(menu);
    expect_true(state->paginated == 1 && state->page_start == 0,
                "twenty-five items paginate from the first window");
    expect_true(reach_context_menu_thumbnail_count(menu) == 20,
                "the first page caps at twenty items");
    expect_near(first_thumbnail_height(menu), 80.0f, 0.01f,
                "paginated thumbnails stay at full height");
    reach_rect_f32 first_page_bounds = state->bounds;

    reach_pointer_event pointer = {};
    pointer.coordinate_space = REACH_POINTER_COORDINATE_SURFACE_LOCAL;
    pointer.surface_relation = REACH_POINTER_SURFACE_INSIDE;
    pointer.button = REACH_POINTER_BUTTON_PRIMARY;
    pointer.x = (int32_t)(state->bounds.width - 10.0f);
    pointer.y = (int32_t)(state->bounds.height * 0.5f);
    reach_capsule_pointer_result result = {};
    pointer.kind = REACH_POINTER_EVENT_DOWN;
    reach_context_menu_capsule_ops()->handle_pointer(menu, &pointer, &result);
    pointer.kind = REACH_POINTER_EVENT_UP;
    reach_context_menu_capsule_ops()->handle_pointer(menu, &pointer, &result);
    expect_true(result.redraw == 1 && result.relayout == 1 &&
                    result.action.kind == REACH_FEATURE_ACTION_NONE,
                "clicking the right arrow advances pages without closing");
    state = reach_context_menu_state_ptr(menu);
    expect_true(state->page_start == 5 && reach_context_menu_thumbnail_count(menu) == 20,
                "sliding pagination keeps a full twenty-item page by shifting by remaining items");
    expect_near(state->bounds.x, first_page_bounds.x, 0.01f,
                "pagination never shifts the popup horizontally");
    expect_near(state->bounds.width, first_page_bounds.width, 0.01f,
                "pagination never shrinks the popup width");
    reach_window_id first_on_page_two = 0;
    reach_rect_f32 rect = {};
    reach_context_menu_thumbnail_at(menu, 0, &first_on_page_two, &rect);
    expect_true(first_on_page_two == 6,
                "the final page starts at window six to end at twenty-five");

    pointer.x = 10;
    pointer.y = (int32_t)(state->bounds.height * 0.5f);
    pointer.kind = REACH_POINTER_EVENT_DOWN;
    reach_context_menu_capsule_ops()->handle_pointer(menu, &pointer, &result);
    pointer.kind = REACH_POINTER_EVENT_UP;
    reach_context_menu_capsule_ops()->handle_pointer(menu, &pointer, &result);
    state = reach_context_menu_state_ptr(menu);
    expect_true(state->page_start == 0 && reach_context_menu_thumbnail_count(menu) == 20,
                "clicking the left arrow slides back to the first window");

    pointer.kind = REACH_POINTER_EVENT_WHEEL;
    pointer.wheel_delta = -120;
    reach_context_menu_capsule_ops()->handle_pointer(menu, &pointer, &result);
    expect_true(reach_context_menu_state_ptr(menu)->page_start == 5,
                "scrolling wheel down slides forward");

    reach_feature_tick_result tick = {};
    preview_window_count = 20;
    reach_window_tracking_refresh(windows, nullptr);
    reach_context_menu_notify_windows_changed(menu, &tick);
    state = reach_context_menu_state_ptr(menu);
    expect_true(state->page_start == 0 && state->paginated == 0 &&
                    reach_context_menu_thumbnail_count(menu) == 20,
                "dropping to twenty windows collapses back to one unpaginated page");

    reach_context_menu_destroy(menu);
    reach_window_tracking_destroy(windows);
}

static void expect_preview_animation_geometry(const reach_context_menu *menu)
{
    const reach_context_menu_state *state = reach_context_menu_state_ptr(menu);
    float height = 0.0f;
    for (size_t index = 0; index < reach_context_menu_thumbnail_count(menu); ++index)
    {
        reach_window_id window = 0;
        reach_rect_f32 rect = {};
        reach_context_menu_thumbnail_at(menu, index, &window, &rect);
        if (index == 0)
        {
            height = rect.height;
        }
        expect_near(rect.height, height, 0.01f, "animated previews have a common height");
        expect_true(rect.width > 0.0f && rect.height > 0.0f && rect.x >= state->bounds.x &&
                        rect.y >= state->bounds.y &&
                        rect.x + rect.width <= state->bounds.x + state->bounds.width + 0.01f &&
                        rect.y + rect.height <= state->bounds.y + state->bounds.height + 0.01f,
                    "animated previews fit completely inside current popup bounds");
        if (window > 0 && window <= REACH_MENU_MAX_WINDOWS && rect.height > 0.0f)
        {
            expect_near(rect.width / rect.height,
                        reach_window_preview_aspect(preview_frames[window - 1]), 0.001f,
                        "animated previews preserve source proportions");
        }
    }
}

static void test_preview_width_animation_retarget_and_reset(void)
{
    reset_preview_windows(3);
    preview_frames[0] = {0, 0, 600, 1200};
    preview_frames[2] = {0, 0, 2400, 900};
    reach_window_manager_port port = {};
    port.ops.window_count = preview_count;
    port.ops.window_at = preview_at;
    port.ops.frame_bounds = preview_frame;
    reach_window_tracking *windows = nullptr;
    reach_window_tracking_create(port, &windows);
    reach_window_tracking_refresh(windows, nullptr);
    reach_context_menu *menu = nullptr;
    reach_context_menu_create(&menu);
    reach_context_menu_attach_services(menu, windows, nullptr);
    reach_menu_request request = {};
    for (size_t index = 0; index < 3; ++index)
    {
        request.windows[index].window = index + 1;
    }
    reach_context_menu_open_context ctx = {};
    ctx.theme = reach_theme_default();
    ctx.monitor = {-100, 50, 1920, 1080};
    ctx.dpi_scale = 1.0f;
    ctx.anchored = 1;
    ctx.drop_direction = REACH_POPUP_DROP_UP;
    ctx.anchor_button = {-80, 1050, 40, 40};
    ctx.bar_edge_y = 1050;
    ctx.request = &request;
    request.window_count = 1;
    reach_context_menu_open_window_list(menu, 0, &ctx);
    float narrow = reach_context_menu_state_ptr(menu)->bounds.width;
    request.window_count = 3;
    reach_context_menu_open_window_list(menu, 1, &ctx);
    expect_near(reach_context_menu_state_ptr(menu)->bounds.width, narrow, 0.01f,
                "owner replacement starts from the displayed width");
    size_t generation = reach_context_menu_preview_generation(menu);
    expect_preview_animation_geometry(menu);
    advance_preview_layout(menu, &ctx, 0.06);
    float expanding = reach_context_menu_state_ptr(menu)->bounds.width;
    expect_true(expanding > narrow, "manager ticks advance popup expansion");
    expect_true(reach_context_menu_preview_generation(menu) == generation,
                "width frames preserve visible native membership");
    expect_preview_animation_geometry(menu);
    request.window_count = 1;
    reach_context_menu_open_window_list(menu, 2, &ctx);
    expect_near(reach_context_menu_state_ptr(menu)->bounds.width, expanding, 0.01f,
                "rapid retargeting preserves the current width");
    advance_preview_layout(menu, &ctx, 0.03);
    float shrinking = reach_context_menu_state_ptr(menu)->bounds.width;
    expect_true(shrinking > narrow && shrinking < expanding,
                "interrupted expansion smoothly reverses toward the narrow target");
    expect_preview_animation_geometry(menu);
    request.window_count = 3;
    reach_context_menu_open_window_list(menu, 3, &ctx);
    expect_near(reach_context_menu_state_ptr(menu)->bounds.width, shrinking, 0.01f,
                "a second interruption preserves continuity");
    advance_preview_layout(menu, &ctx, 0.8);
    float wide = reach_context_menu_state_ptr(menu)->bounds.width;
    expect_true(wide > expanding, "animation reaches the full row width");
    expect_preview_animation_geometry(menu);
    reach_window_id window = 0;
    reach_rect_f32 rect = {};
    reach_context_menu_thumbnail_at(menu, 0, &window, &rect);
    expect_near(rect.height, 80.0f, 0.01f, "settled previews return to nominal height");
    request.window_count = 1;
    reach_context_menu_open_window_list(menu, 4, &ctx);
    advance_preview_layout(menu, &ctx, 0.03);
    float closing = reach_context_menu_state_ptr(menu)->bounds.width;
    reach_context_menu_set_open(menu, 0);
    advance_preview_layout(
        menu, &ctx,
        reach_theme_motion_preset(ctx.theme, REACH_MOTION_PRESET_CARD_FADE_OUT).duration_seconds *
            0.5);
    expect_near(reach_context_menu_state_ptr(menu)->bounds.width, closing, 0.01f,
                "close presentation freezes the current width");
    reach_context_menu_force_close(menu);
    reach_context_menu_open_window_list(menu, 0, &ctx);
    expect_near(reach_context_menu_state_ptr(menu)->bounds.width, narrow, 0.01f,
                "a fresh presentation does not inherit an old width track");
    request.window_count = 3;
    reach_context_menu_open_window_list(menu, 1, &ctx);
    advance_preview_layout(menu, &ctx, 0.03);
    ctx.dpi_scale = 1.5f;
    ctx.monitor = {100, -100, 640, 360};
    ctx.anchor_button = {680, 220, 40, 40};
    ctx.bar_edge_y = 220;
    reach_context_menu_reanchor(menu, &ctx);
    const reach_context_menu_state *state = reach_context_menu_state_ptr(menu);
    expect_true(state->bounds.x >= ctx.monitor.x && state->bounds.y >= ctx.monitor.y &&
                    state->bounds.x + state->bounds.width <=
                        ctx.monitor.x + ctx.monitor.width + 0.01f,
                "display and DPI changes cut to a monitor-safe layout");
    expect_preview_animation_geometry(menu);
    reach_context_menu_destroy(menu);
    reach_window_tracking_destroy(windows);
}

static void test_rect_union_containment(void)
{
    reach_rect_union shape = {};
    expect_true(!reach_rect_union_contains(&shape, 0.0f, 0.0f), "an empty union contains nothing");
    expect_true(!reach_rect_union_contains(nullptr, 0.0f, 0.0f),
                "a missing union contains nothing");
    shape.rects[0] = {10.0f, 20.0f, 30.0f, 40.0f};
    shape.rects[1] = {0.0f, 0.0f, 0.0f, 50.0f};
    shape.rects[2] = {100.0f, 100.0f, 10.0f, 10.0f};
    shape.count = 2;
    expect_true(reach_rect_union_contains(&shape, 10.0f, 20.0f), "the near corner is inside");
    expect_true(!reach_rect_union_contains(&shape, 40.0f, 30.0f), "the far x edge is outside");
    expect_true(!reach_rect_union_contains(&shape, 20.0f, 60.0f), "the far y edge is outside");
    expect_true(reach_rect_union_contains(&shape, 39.0f, 59.0f),
                "the last interior point is inside");
    expect_true(!reach_rect_union_contains(&shape, 0.0f, 10.0f), "a zero-width rect is empty");
    expect_true(!reach_rect_union_contains(&shape, 105.0f, 105.0f),
                "rects past the count are ignored");
    shape.count = 3;
    expect_true(reach_rect_union_contains(&shape, 105.0f, 105.0f), "counted rects are included");
}

static void test_window_list_shape_shrinks_when_reflow_settles(void)
{
    reset_preview_windows(3);
    preview_frames[0] = {0, 0, 600, 1200};
    preview_frames[2] = {0, 0, 2400, 900};
    reach_window_manager_port port = {};
    port.ops.window_count = preview_count;
    port.ops.window_at = preview_at;
    port.ops.frame_bounds = preview_frame;
    reach_window_tracking *windows = nullptr;
    reach_window_tracking_create(port, &windows);
    reach_window_tracking_refresh(windows, nullptr);
    reach_context_menu *menu = nullptr;
    reach_context_menu_create(&menu);
    reach_context_menu_attach_services(menu, windows, nullptr);
    reach_menu_request request = {};
    for (size_t index = 0; index < 3; ++index)
    {
        request.windows[index].window = index + 1;
    }
    reach_context_menu_open_context ctx = {};
    ctx.theme = reach_theme_default();
    ctx.monitor = {0, 0, 1920, 1080};
    ctx.dpi_scale = 1.0f;
    ctx.anchored = 1;
    ctx.drop_direction = REACH_POPUP_DROP_UP;
    ctx.anchor_button = {400, 1012.8f, 38.4f, 38.4f};
    ctx.bar_edge_y = 1000;
    ctx.request = &request;
    request.anchored = 1;
    request.anchor_button = ctx.anchor_button;
    request.bar_edge_y = ctx.bar_edge_y;
    request.drop_direction = ctx.drop_direction;
    request.window_count = 3;
    reach_context_menu_open_window_list(menu, 0, &ctx);
    float wide = reach_context_menu_state_ptr(menu)->bounds.width;
    request.window_count = 1;
    reach_context_menu_open_window_list(menu, 0, &ctx);
    advance_preview_layout(menu, &ctx, 0.03);

    reach_rect_union moving = {};
    reach_context_menu_window_list_hold_shape(menu, &moving);
    reach_feature_surface_geometry geometry = {};
    reach_context_menu_capsule_ops()->surface_geometry(menu, &geometry);
    expect_true(geometry.visible_bounds.width > wide * 0.5f,
                "the wide envelope is kept while the reflow animates");

    advance_preview_layout(menu, &ctx, 1.0);
    reach_rect_f32 popup = reach_context_menu_state_ptr(menu)->bounds;
    reach_context_menu_capsule_ops()->surface_geometry(menu, &geometry);
    expect_near(geometry.visible_bounds.x, popup.x, 0.5f,
                "the settled surface starts at the popup");
    expect_near(geometry.visible_bounds.width, popup.width, 0.5f,
                "the settled surface is as wide as the popup");
    expect_true(popup.width < wide, "the settled popup is narrower than the wide one");

    reach_rect_union settled = {};
    reach_context_menu_window_list_hold_shape(menu, &settled);
    expect_near(settled.rects[0].x, popup.x - 12.0f, 0.5f,
                "the watched popup rect is the settled popup");
    expect_near(settled.rects[0].width, popup.width + 24.0f, 0.5f,
                "the watched popup rect no longer carries the wide envelope");
    expect_true(settled.rects[0].width < moving.rects[0].width,
                "the watched shape shrank after the reflow settled");

    expect_hold_matches_shape(
        menu, &settled, request.anchor_button, request.bar_edge_y,
        {popup.x - 100.0f, popup.y - 60.0f, popup.width + 200.0f, popup.height + 200.0f});
    reach_context_menu_destroy(menu);
    reach_window_tracking_destroy(windows);
}

static float preview_screen_x(const reach_context_menu *menu, reach_window_id source)
{
    for (size_t index = 0; index < reach_context_menu_thumbnail_count(menu); ++index)
    {
        reach_window_id window = 0;
        reach_rect_f32 rect = {};
        reach_context_menu_thumbnail_at(menu, index, &window, &rect);
        if (window == source)
        {
            return rect.x;
        }
    }
    expect_true(0, "the requested preview source is published");
    return 0.0f;
}

static void test_preview_reflow_preserves_surviving_sources(void)
{
    reset_preview_windows(3);
    preview_frames[0] = {0, 0, 600, 1200};
    preview_frames[2] = {0, 0, 2400, 900};
    reach_window_manager_port port = {};
    port.ops.window_count = preview_count;
    port.ops.window_at = preview_at;
    port.ops.frame_bounds = preview_frame;
    reach_window_tracking *windows = nullptr;
    reach_window_tracking_create(port, &windows);
    reach_window_tracking_refresh(windows, nullptr);
    reach_context_menu *menu = nullptr;
    reach_context_menu_create(&menu);
    reach_context_menu_attach_services(menu, windows, nullptr);
    reach_menu_request request = {};
    request.window_count = 3;
    for (size_t index = 0; index < request.window_count; ++index)
    {
        request.windows[index].window = index + 1;
    }
    reach_context_menu_open_context ctx = {};
    ctx.theme = reach_theme_default();
    ctx.monitor = {0, 0, 1920, 1080};
    ctx.dpi_scale = 1.0f;
    ctx.anchored = 1;
    ctx.drop_direction = REACH_POPUP_DROP_UP;
    ctx.anchor_button = {940, 1000, 40, 40};
    ctx.bar_edge_y = 1000;
    ctx.request = &request;
    reach_context_menu_open_window_list(menu, 0, &ctx);
    advance_preview_layout(menu, &ctx, 0.8);
    float initial = preview_screen_x(menu, 3);
    reach_context_menu_window_list_remove(menu, 2);
    expect_near(preview_screen_x(menu, 3), initial, 0.01f,
                "removing a middle source preserves the survivor's displayed position");
    size_t generation = reach_context_menu_preview_generation(menu);
    advance_preview_layout(menu, &ctx, 0.06);
    float moving = preview_screen_x(menu, 3);
    expect_true(moving < initial, "a survivor moves into the removed source's space over time");
    expect_true(reach_context_menu_preview_generation(menu) == generation,
                "reflow frames preserve native source membership");
    expect_preview_animation_geometry(menu);
    request.anchored = ctx.anchored;
    request.anchor_button = ctx.anchor_button;
    request.bar_edge_y = ctx.bar_edge_y;
    request.drop_direction = ctx.drop_direction;
    reach_context_menu_refresh_window_list(menu, &request);
    expect_near(preview_screen_x(menu, 3), moving, 0.01f,
                "an addition during reflow retargets from the survivor's current position");
    reach_context_menu_reanchor(menu, &ctx);
    expect_near(preview_screen_x(menu, 3), moving, 0.01f,
                "arranging twice without ticking does not advance or restart reflow");
    for (size_t frame = 0; frame < 48; ++frame)
    {
        advance_preview_layout(menu, &ctx, 0.016);
        expect_preview_animation_geometry(menu);
    }
    expect_near(preview_screen_x(menu, 3), initial, 0.01f,
                "interrupted reflow settles back to the original packed row");
    reach_context_menu_window_list_remove(menu, 2);
    advance_preview_layout(menu, &ctx, 0.04);
    reach_context_menu_set_open(menu, 0);
    expect_true(reach_context_menu_thumbnail_count(menu) == 0,
                "closing hides the live previews at once");
    reach_context_menu_force_close(menu);
    reach_context_menu_open_window_list(menu, 0, &ctx);
    expect_near(preview_screen_x(menu, 3), initial, 0.01f,
                "fresh presentation retires previous reflow origins");
    reach_context_menu_window_list_remove(menu, 2);
    advance_preview_layout(menu, &ctx, 0.04);
    ctx.dpi_scale = 1.5f;
    reach_context_menu_reanchor(menu, &ctx);
    float constrained = preview_screen_x(menu, 3);
    advance_preview_layout(menu, &ctx, 0.8);
    expect_near(preview_screen_x(menu, 3), constrained, 0.01f,
                "a DPI cut clears stale reflow origins and width motion");
    expect_preview_animation_geometry(menu);
    reach_context_menu_destroy(menu);
    reach_window_tracking_destroy(windows);
}

int main(void)
{
    test_window_list_holds_the_pointer_across_the_gap();
    test_menu_commands_execute_only_from_the_published_snapshot();
    test_power_commands_and_text();
    test_reset_to_explorer_needs_two_separate_clicks();
    test_window_list_remove();
    test_preview_row_fits_every_window_across_dpi();
    test_preview_membership_refresh_and_reanchor();
    test_preview_pagination_and_arrows();
    test_hovered_card_keeps_its_title_in_place();
    test_preview_width_animation_retarget_and_reset();
    test_preview_reflow_preserves_surviving_sources();
    test_capsule_owns_popup_pointer_policy();
    test_rect_union_containment();
    test_window_list_holds_the_pointer_from_the_icon_to_the_preview();
    test_window_list_shape_shrinks_when_reflow_settles();
    return failures == 0 ? 0 : 1;
}
