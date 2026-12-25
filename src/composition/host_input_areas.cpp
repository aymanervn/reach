#include "host_internal.h"

static const uint32_t REACH_HOST_INPUT_AREA_FLAGS =
    REACH_WINDOW_COMPOSITION_BACKED | REACH_WINDOW_AMONG_APPS;

static size_t reach_host_input_area_count(const reach_feature_runtime *runtime)
{
    const reach_feature_capsule_ops *ops = runtime->definition->capsule_ops;
    return runtime->capsule != nullptr && ops != nullptr && ops->input_areas != nullptr
               ? ops->input_areas(runtime->capsule, nullptr, 0)
               : 0;
}

int32_t reach_host_surface_takes_pointer(const reach_feature_runtime *runtime)
{
    return reach_host_surface_presented(runtime) || reach_host_input_area_count(runtime) > 0;
}

uint64_t reach_host_event_area_id(const reach_host *host, const reach_feature_runtime *runtime)
{
    return host->event_area != nullptr && host->event_area->runtime == runtime
               ? host->event_area->placed.id
               : 0;
}

void reach_host_set_pointer_capture(reach_host *host, reach_feature_runtime *runtime,
                                    int32_t enabled)
{
    reach_host_input_area *area = enabled ? host->event_area : host->captured_area;
    if (area != nullptr && area->runtime == runtime)
    {
        host->captured_area = enabled ? area : nullptr;
        (void)area->window.ops.set_pointer_capture(area->window.window, enabled);
        return;
    }
    if (runtime->surface != nullptr && runtime->surface->window.ops.set_pointer_capture != nullptr)
    {
        (void)runtime->surface->window.ops.set_pointer_capture(runtime->surface->window.window,
                                                               enabled);
    }
}

static void reach_host_on_input_area_event(void *user, const reach_ui_event *event)
{
    REACH_ASSERT_UI_THREAD();
    auto *area = static_cast<reach_host_input_area *>(user);
    if (area == nullptr || event == nullptr)
    {
        return;
    }
    if (event->type == REACH_UI_EVENT_POINTER_DOWN)
    {
        area->pressed = 1;
    }
    reach_host *host = area->host;
    reach_host_input_area *previous_area = host->event_area;
    host->event_area = area;
    reach_host_surface_event_binding binding = {host, area->runtime};
    reach_host_on_registered_surface_event(&binding, event);
    host->event_area = previous_area;
    if (event->type == REACH_UI_EVENT_POINTER_UP || event->type == REACH_UI_EVENT_POINTER_CANCEL)
    {
        area->pressed = 0;
    }
}

static void reach_host_destroy_input_window(reach_host_input_area *area)
{
    reach_platform_window_port *window = &area->window;
    if (window->window != nullptr)
    {
        (void)window->ops.set_event_callback(window->window, nullptr, nullptr);
        window->ops.destroy(window->window);
        *window = {};
    }
}

static reach_host_input_area *reach_host_create_input_area(reach_host *host,
                                                           reach_feature_runtime *runtime)
{
    std::unique_ptr<reach_host_input_area> area(new (std::nothrow) reach_host_input_area{});
    if (area == nullptr || host->input_window_factory.create == nullptr)
    {
        return nullptr;
    }
    area->host = host;
    area->runtime = runtime;
    if (host->input_window_factory.create(host->input_window_factory.user,
                                          REACH_HOST_INPUT_AREA_FLAGS, &area->window) != REACH_OK ||
        area->window.ops.set_event_callback(area->window.window, reach_host_on_input_area_event,
                                            area.get()) != REACH_OK)
    {
        reach_host_destroy_input_window(area.get());
        if (!host->input_area_failed)
        {
            host->input_area_failed = 1;
            reach_log_error("input area window could not be created");
        }
        return nullptr;
    }
    host->input_areas.push_back(std::move(area));
    return host->input_areas.back().get();
}

static reach_host_input_area *
reach_host_find_input_area(reach_host *host, const reach_feature_runtime *runtime, uint64_t id)
{
    for (const auto &area : host->input_areas)
    {
        if (area->runtime == runtime && area->placed.id == id)
        {
            return area.get();
        }
    }
    return nullptr;
}

static void reach_host_place_input_area(reach_host *host, reach_feature_runtime *runtime,
                                        const reach_feature_input_area *wanted)
{
    reach_host_input_area *area = reach_host_find_input_area(host, runtime, wanted->id);
    const int32_t created = area == nullptr;
    area = created ? reach_host_create_input_area(host, runtime) : area;
    if (area == nullptr)
    {
        return;
    }
    const int32_t moved = created || !reach_rect_equal(area->placed.bounds, wanted->bounds);
    if (moved)
    {
        (void)area->window.ops.set_bounds(area->window.window, wanted->bounds);
    }
    if (moved || area->placed.cursor_kind != wanted->cursor_kind)
    {
        const reach_rect_f32 region = {0.0f, 0.0f, wanted->bounds.width, wanted->bounds.height};
        (void)area->window.ops.set_cursor_region(area->window.window, &region, wanted->cursor_kind);
    }
    area->placed = *wanted;
    area->wanted = 1;
}

static void reach_host_remove_input_area(reach_host *host, size_t index)
{
    reach_host_input_area *area = host->input_areas[index].get();
    if (area->pressed || host->captured_area == area)
    {
        reach_host_cancel_pointer_sequence(host, area->runtime->definition->id);
    }
    host->captured_area = host->captured_area == area ? nullptr : host->captured_area;
    reach_host_destroy_input_window(area);
    host->input_areas.erase(host->input_areas.begin() + (std::ptrdiff_t)index);
}

void reach_host_sync_input_areas(reach_host *host)
{
    for (const auto &area : host->input_areas)
    {
        area->wanted = 0;
    }
    const int32_t game_mode = reach_host_game_mode_enabled(host);
    for (size_t index = 0; index < host->surface_count; ++index)
    {
        reach_feature_runtime *runtime = &host->feature_runtimes[index];
        const size_t count = reach_host_input_area_count(runtime);
        if (count == 0 || (game_mode && (runtime->definition->surface.behavior_flags &
                                         REACH_SURFACE_BEHAVIOR_GAME_MODE_VISIBLE) == 0))
        {
            continue;
        }
        host->wanted_input_areas.resize(count);
        (void)runtime->definition->capsule_ops->input_areas(runtime->capsule,
                                                            host->wanted_input_areas.data(), count);
        for (const reach_feature_input_area &wanted : host->wanted_input_areas)
        {
            reach_host_place_input_area(host, runtime, &wanted);
        }
    }
    for (size_t index = host->input_areas.size(); index > 0; --index)
    {
        if (!host->input_areas[index - 1]->wanted)
        {
            reach_host_remove_input_area(host, index - 1);
        }
    }
}

void reach_host_stack_input_areas(reach_host *host, int32_t restack,
                                  std::vector<reach_window_placement> *placements)
{
    for (const auto &area : host->input_areas)
    {
        if (!restack && area->stacked_on == area->placed.stack_window)
        {
            continue;
        }
        area->stacked_on = area->placed.stack_window;
        reach_window_placement placement = {};
        placement.window = area->window.ops.native_id(area->window.window);
        placement.reference = area->placed.stack_window;
        placement.flags = REACH_WINDOW_PLACE_STACK_FRONT;
        placements->push_back(placement);
    }
}

void reach_host_show_input_areas(reach_host *host)
{
    for (const auto &area : host->input_areas)
    {
        if (!area->visible)
        {
            area->visible = area->window.ops.show(area->window.window) == REACH_OK;
        }
    }
}

void reach_host_destroy_input_areas(reach_host *host)
{
    host->event_area = nullptr;
    host->captured_area = nullptr;
    for (const auto &area : host->input_areas)
    {
        reach_host_destroy_input_window(area.get());
    }
    host->input_areas.clear();
}

int32_t reach_host_input_areas_have_pending_events(const reach_host *host)
{
    for (const auto &area : host->input_areas)
    {
        if (area->window.ops.has_pending_events(area->window.window))
        {
            return 1;
        }
    }
    return 0;
}

void reach_host_dispatch_input_area_events(reach_host *host)
{
    for (size_t index = 0; index < host->input_areas.size(); ++index)
    {
        const reach_platform_window_port *window = &host->input_areas[index]->window;
        (void)window->ops.dispatch_events(window->window);
    }
}
