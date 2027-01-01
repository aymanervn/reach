#include "host_internal.h"

#include "reach/services/config.h"
#include "reach/features/widgets.h"
#include "reach/features/battery.h"
#include "reach/features/clipboard.h"
#include "reach/features/context_menu.h"
#include "reach/features/desktop_icons.h"
#include "reach/features/dock.h"
#include "reach/features/launcher.h"
#include "reach/features/notification_list.h"
#include "reach/features/notification_popups.h"
#include "reach/features/open_with.h"
#include "reach/features/quick_settings.h"
#include "reach/features/screenshot.h"
#include "reach/features/window_snap.h"
#include "reach/features/stage.h"
#include "reach/features/switcher.h"
#include "reach/features/system_hud.h"
#include "reach/features/top_bar.h"
#include "reach/features/workspace_slide.h"

static reach_result reach_feature_attach_launcher(void *capsule,
                                                  const reach_feature_dependencies *dependencies)
{
    reach_launcher *launcher = static_cast<reach_launcher *>(capsule);
    reach_launcher_attach_search(launcher,
                                 dependencies != nullptr ? dependencies->search : nullptr);
    reach_launcher_attach_layouts(launcher,
                                  dependencies != nullptr ? dependencies->window_layout : nullptr);
    reach_launcher_attach_icons(launcher, dependencies != nullptr ? dependencies->icons : nullptr);
    reach_launcher_set_terminal_icon_ref(
        launcher, dependencies != nullptr ? dependencies->terminal_icon_ref : nullptr);
    return REACH_OK;
}

static reach_result reach_feature_attach_dock(void *capsule,
                                              const reach_feature_dependencies *dependencies)
{
    auto *dock = static_cast<reach_dock *>(capsule);
    reach_dock_attach_services(dock, dependencies != nullptr ? dependencies->icons : nullptr,
                               dependencies != nullptr ? dependencies->windows : nullptr);

    reach_dock_size_writer writer = {};
    if (dependencies != nullptr && dependencies->config != nullptr)
    {
        writer = {dependencies->config, [](void *context, int32_t size_percent)
                  {
                      return reach_config_service_set_dock_size(
                          static_cast<reach_config_service *>(context), size_percent);
                  }};
    }
    reach_dock_bind_size_writer(dock, writer);
    reach_dock_attach_recycle_bin(dock,
                                  dependencies != nullptr ? dependencies->recycle_bin : nullptr);
    return REACH_OK;
}

static reach_result reach_feature_attach_top_bar(void *capsule,
                                                 const reach_feature_dependencies *dependencies)
{
    reach_top_bar *top_bar = static_cast<reach_top_bar *>(capsule);
    reach_top_bar_attach_services(top_bar,
                                  dependencies != nullptr ? dependencies->now_playing : nullptr,
                                  dependencies != nullptr ? dependencies->icons : nullptr,
                                  dependencies != nullptr ? dependencies->windows : nullptr,
                                  dependencies != nullptr ? dependencies->clock : nullptr,
                                  dependencies != nullptr ? dependencies->input_language : nullptr,
                                  dependencies != nullptr ? dependencies->tray : nullptr);
    reach_top_bar_attach_app_control(top_bar,
                                     dependencies != nullptr ? dependencies->app_control : nullptr);
    reach_top_bar_attach_status(top_bar,
                                dependencies != nullptr ? dependencies->system_status : nullptr);
    reach_top_bar_attach_notifications(
        top_bar, dependencies != nullptr ? dependencies->notifications : nullptr);
    reach_top_bar_attach_wallpaper_tone(
        top_bar, dependencies != nullptr ? dependencies->wallpaper_tone : nullptr);
    return REACH_OK;
}

static reach_result reach_feature_attach_stage(void *capsule,
                                               const reach_feature_dependencies *dependencies)
{
    reach_stage *stage = static_cast<reach_stage *>(capsule);
    reach_stage_attach_services(stage, dependencies != nullptr ? dependencies->windows : nullptr,
                                dependencies != nullptr ? dependencies->icons : nullptr,
                                dependencies != nullptr ? dependencies->wallpaper : nullptr);
    return REACH_OK;
}

static reach_result
reach_feature_attach_context_menu(void *capsule, const reach_feature_dependencies *dependencies)
{
    reach_context_menu_attach_services(static_cast<reach_context_menu *>(capsule),
                                       dependencies != nullptr ? dependencies->windows : nullptr,
                                       dependencies != nullptr ? dependencies->icons : nullptr);
    return REACH_OK;
}

static reach_result reach_feature_attach_switcher(void *capsule,
                                                  const reach_feature_dependencies *dependencies)
{
    reach_switcher_attach_services(static_cast<reach_switcher *>(capsule),
                                   dependencies != nullptr ? dependencies->icons : nullptr,
                                   dependencies != nullptr ? dependencies->windows : nullptr);
    return REACH_OK;
}

static reach_result
reach_feature_attach_quick_settings(void *capsule, const reach_feature_dependencies *dependencies)
{
    reach_quick_settings_attach_services(
        static_cast<reach_quick_settings *>(capsule),
        dependencies != nullptr ? dependencies->system_status : nullptr,
        dependencies != nullptr ? dependencies->wifi : nullptr,
        dependencies != nullptr ? dependencies->bluetooth : nullptr,
        dependencies != nullptr ? dependencies->profile : nullptr,
        dependencies != nullptr ? dependencies->night_light : nullptr,
        dependencies != nullptr ? dependencies->power : nullptr);
    return REACH_OK;
}

static reach_result reach_feature_attach_battery(void *capsule,
                                                 const reach_feature_dependencies *dependencies)
{
    reach_battery_attach_services(static_cast<reach_battery *>(capsule),
                                  dependencies != nullptr ? dependencies->system_status : nullptr);
    return REACH_OK;
}

static reach_result reach_feature_attach_widgets(void *capsule,
                                                 const reach_feature_dependencies *dependencies)
{
    auto *widgets = static_cast<reach_widgets *>(capsule);
    reach_widgets_attach_services(widgets,
                                  dependencies != nullptr ? dependencies->system_stats : nullptr,
                                  dependencies != nullptr ? dependencies->now_playing : nullptr,
                                  dependencies != nullptr ? dependencies->clock : nullptr,
                                  dependencies != nullptr ? dependencies->icons : nullptr);

    reach_widget_placement_writer writer = {};
    if (dependencies != nullptr && dependencies->config != nullptr)
    {
        writer = {
            dependencies->config, [](void *context, const reach_widget_placement_intent *intent)
            {
                return reach_config_service_set_widget_placement(
                    static_cast<reach_config_service *>(context), intent->index, intent->placement);
            }};
    }
    reach_widgets_bind_placement_writer(widgets, writer);
    return REACH_OK;
}

static reach_result
reach_feature_attach_desktop_icons(void *capsule, const reach_feature_dependencies *dependencies)
{
    reach_desktop_icon_size_writer writer = {};
    if (dependencies != nullptr && dependencies->config != nullptr)
    {
        writer = {dependencies->config, [](void *context, int32_t size)
                  {
                      return reach_config_service_set_desktop_icon_size(
                          static_cast<reach_config_service *>(context), size);
                  }};
    }
    reach_desktop_icons_bind_size_writer(static_cast<reach_desktop_icons *>(capsule), writer);
    reach_desktop_icon_side_writer side_writer = {};
    if (dependencies != nullptr && dependencies->config != nullptr)
    {
        side_writer = {dependencies->config, [](void *context, reach_config_desktop_icons_side side)
                       {
                           return reach_config_service_set_desktop_icons_side(
                               static_cast<reach_config_service *>(context), side);
                       }};
    }
    reach_desktop_icons_bind_side_writer(static_cast<reach_desktop_icons *>(capsule), side_writer);
    reach_desktop_icons_attach_item_drag(static_cast<reach_desktop_icons *>(capsule),
                                         dependencies != nullptr ? dependencies->item_drag
                                                                 : nullptr);
    reach_desktop_icons_attach_services(
        static_cast<reach_desktop_icons *>(capsule),
        dependencies != nullptr ? dependencies->desktop_items : nullptr,
        dependencies != nullptr ? dependencies->item_menu : nullptr,
        dependencies != nullptr ? dependencies->recycle_bin : nullptr,
        dependencies != nullptr ? dependencies->icons : nullptr);
    return REACH_OK;
}

static reach_result reach_feature_attach_system_hud(void *capsule,
                                                    const reach_feature_dependencies *dependencies)
{
    reach_system_hud_attach_now_playing(static_cast<reach_system_hud *>(capsule),
                                        dependencies != nullptr ? dependencies->now_playing
                                                                : nullptr);
    return REACH_OK;
}

static reach_result
reach_feature_attach_notification_popups(void *capsule,
                                         const reach_feature_dependencies *dependencies)
{
    reach_notification_popups_attach_services(
        static_cast<reach_notification_popups *>(capsule),
        dependencies != nullptr ? dependencies->notifications : nullptr,
        dependencies != nullptr ? dependencies->icons : nullptr,
        dependencies != nullptr ? dependencies->windows : nullptr);
    return REACH_OK;
}

static reach_result
reach_feature_attach_notification_list(void *capsule,
                                       const reach_feature_dependencies *dependencies)
{
    reach_notification_list_panel_attach_services(
        static_cast<reach_notification_list_panel *>(capsule),
        dependencies != nullptr ? dependencies->notifications : nullptr,
        dependencies != nullptr ? dependencies->icons : nullptr,
        dependencies != nullptr ? dependencies->windows : nullptr);
    return REACH_OK;
}

static reach_result reach_feature_attach_clipboard(void *capsule,
                                                   const reach_feature_dependencies *dependencies)
{
    if (dependencies != nullptr && dependencies->clipboard == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }
    reach_clipboard_feature_attach_service(static_cast<reach_clipboard_feature *>(capsule),
                                           dependencies != nullptr ? dependencies->clipboard
                                                                   : nullptr);
    return REACH_OK;
}

static reach_result reach_feature_attach_open_with(void *capsule,
                                                   const reach_feature_dependencies *dependencies)
{
    reach_open_with_attach(static_cast<reach_open_with *>(capsule),
                           dependencies != nullptr ? dependencies->file_open : nullptr,
                           dependencies != nullptr ? dependencies->icons : nullptr);
    return REACH_OK;
}

static reach_result reach_feature_attach_screenshot(void *capsule,
                                                    const reach_feature_dependencies *dependencies)
{
    reach_screenshot_attach_services(static_cast<reach_screenshot *>(capsule),
                                     dependencies != nullptr ? dependencies->screen_capture
                                                             : nullptr,
                                     dependencies != nullptr ? dependencies->clipboard : nullptr);
    return REACH_OK;
}

template <reach_result (*Attach)(void *, const reach_feature_dependencies *)>
static void reach_feature_detach(void *capsule)
{
    (void)Attach(capsule, nullptr);
}

template <typename Feature, void (*Stop)(Feature *)> static void reach_feature_stop(void *capsule)
{
    Stop(static_cast<Feature *>(capsule));
}

static reach_result reach_feature_start_context_menu(void *capsule)
{
    reach_context_menu_force_close(static_cast<reach_context_menu *>(capsule));
    return REACH_OK;
}

static reach_result reach_feature_start_quick_settings(void *capsule)
{
    reach_quick_settings_force_close(static_cast<reach_quick_settings *>(capsule));
    return REACH_OK;
}

static reach_result reach_feature_start_launcher(void *capsule)
{
    return reach_launcher_start(static_cast<reach_launcher *>(capsule));
}

static void reach_feature_stop_tray(void *capsule)
{
    reach_top_bar_set_tray_popup_open(static_cast<reach_top_bar *>(capsule), 0);
}

static void reach_feature_desktop_icons_on_app_foreground(void *capsule, int32_t *out_redraw)
{
    if (out_redraw != nullptr &&
        reach_desktop_icons_leave(static_cast<reach_desktop_icons *>(capsule)))
    {
        *out_redraw = 1;
    }
}

static reach_result
reach_feature_attach_workspace_slide(void *capsule, const reach_feature_dependencies *dependencies)
{
    reach_workspace_slide_attach_services(static_cast<reach_workspace_slide *>(capsule),
                                          dependencies != nullptr ? dependencies->windows : nullptr,
                                          dependencies != nullptr ? dependencies->icons : nullptr);
    return REACH_OK;
}

static reach_result reach_feature_attach_window_snap(void *capsule,
                                                     const reach_feature_dependencies *dependencies)
{
    reach_window_snap_attach_services(static_cast<reach_window_snap *>(capsule),
                                      dependencies != nullptr ? dependencies->window_layout
                                                              : nullptr,
                                      dependencies != nullptr ? dependencies->windows : nullptr,
                                      dependencies != nullptr ? dependencies->app_control : nullptr,
                                      dependencies != nullptr ? dependencies->icons : nullptr);
    return REACH_OK;
}

enum reach_host_surface_layer : int32_t
{
    REACH_HOST_LAYER_SYSTEM_HUD = 220,
    REACH_HOST_LAYER_SCREENSHOT = 210,
    REACH_HOST_LAYER_SWITCHER = 200,
    REACH_HOST_LAYER_OPEN_WITH = 195,
    REACH_HOST_LAYER_CLIPBOARD = 190,
    REACH_HOST_LAYER_TRAY_POPUP = 180,
    REACH_HOST_LAYER_BATTERY = 175,
    REACH_HOST_LAYER_NOTIFICATION_LIST = 172,
    REACH_HOST_LAYER_QUICK_SETTINGS = 170,
    REACH_HOST_LAYER_CONTEXT_MENU = 165,
    REACH_HOST_LAYER_WINDOW_PREVIEW = 160,
    REACH_HOST_LAYER_STAGE_EDGE_REVEAL = 150,
    REACH_HOST_LAYER_NOTIFICATION_POPUPS = 145,
    REACH_HOST_LAYER_TOP_BAR_EDGE_REVEAL = 140,
    REACH_HOST_LAYER_TOP_BAR = 130,
    REACH_HOST_LAYER_DOCK_EDGE_REVEAL = 120,
    REACH_HOST_LAYER_DOCK = 110,
    REACH_HOST_LAYER_LAUNCHER = 100,
    REACH_HOST_LAYER_WINDOW_SNAP_PICKER = 90,
    REACH_HOST_LAYER_WINDOW_SNAP_LANDING = 60,
    REACH_HOST_LAYER_WINDOW_SNAP_FILL = 58,
    REACH_HOST_LAYER_WORKSPACE_SLIDE = 55,
    REACH_HOST_LAYER_STAGE = 50,
    REACH_HOST_LAYER_WIDGETS = 10,
    REACH_HOST_LAYER_TOP_BAR_SHADE = 8,
    REACH_HOST_LAYER_DESKTOP_ICONS = 6,
    REACH_HOST_LAYER_WINDOW_SNAP_GLASS = 5,
    REACH_HOST_LAYER_WINDOW_SNAP_BACKING = 4,
};

enum reach_host_layout_priority : int32_t
{
    REACH_HOST_LAYOUT_PRIORITY_LAUNCHER = 10,
    REACH_HOST_LAYOUT_PRIORITY_OPEN_WITH = 15,
    REACH_HOST_LAYOUT_PRIORITY_CLIPBOARD = 20,
    REACH_HOST_LAYOUT_PRIORITY_DOCK = 30,
    REACH_HOST_LAYOUT_PRIORITY_TOP_BAR = 35,
    REACH_HOST_LAYOUT_PRIORITY_TOP_BAR_SHADE = 36,
    REACH_HOST_LAYOUT_PRIORITY_WIDGETS = 37,
    REACH_HOST_LAYOUT_PRIORITY_DESKTOP_ICONS = 38,
    REACH_HOST_LAYOUT_PRIORITY_TRAY_POPUP = 40,
    REACH_HOST_LAYOUT_PRIORITY_QUICK_SETTINGS = 50,
    REACH_HOST_LAYOUT_PRIORITY_BATTERY = 55,
    REACH_HOST_LAYOUT_PRIORITY_NOTIFICATION_LIST = 57,
    REACH_HOST_LAYOUT_PRIORITY_SWITCHER = 60,
    REACH_HOST_LAYOUT_PRIORITY_WINDOW_SNAP_BACKING = 64,
    REACH_HOST_LAYOUT_PRIORITY_STAGE = 65,
    REACH_HOST_LAYOUT_PRIORITY_WORKSPACE_SLIDE = 66,
    REACH_HOST_LAYOUT_PRIORITY_WINDOW_SNAP_GLASS = 67,
    REACH_HOST_LAYOUT_PRIORITY_WINDOW_SNAP_LANDING = 68,
    REACH_HOST_LAYOUT_PRIORITY_WINDOW_SNAP_PICKER = 69,
    REACH_HOST_LAYOUT_PRIORITY_CONTEXT_MENU = 70,
    REACH_HOST_LAYOUT_PRIORITY_WINDOW_PREVIEW = 72,
    REACH_HOST_LAYOUT_PRIORITY_WINDOW_SNAP_FILL = 75,
    REACH_HOST_LAYOUT_PRIORITY_NOTIFICATION_POPUPS = 77,
    REACH_HOST_LAYOUT_PRIORITY_SYSTEM_HUD = 80,
    REACH_HOST_LAYOUT_PRIORITY_SCREENSHOT = 85,
};

template <typename Feature, reach_result (*Create)(Feature **)>
static reach_result reach_feature_create(void **out_capsule)
{
    if (out_capsule == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }
    Feature *capsule = nullptr;
    reach_result result = Create(&capsule);
    *out_capsule = capsule;
    return result;
}

template <typename Feature, void (*Destroy)(Feature *)>
static void reach_feature_destroy(void *capsule)
{
    Destroy(static_cast<Feature *>(capsule));
}

static reach_surface_id reach_find_registered_surface(const reach_feature_definition *definitions,
                                                      size_t count, const reach_surface_key *key)
{
    if (key != nullptr)
    {
        for (size_t index = 0; index < count; ++index)
        {
            if (definitions[index].key == key)
            {
                return static_cast<reach_surface_id>(index);
            }
        }
    }
    return REACH_SURFACE_ID_INVALID;
}

reach_surface_id reach_host_find_surface(const reach_host *host, const reach_surface_key &key)
{
    return host == nullptr ? REACH_SURFACE_ID_INVALID
                           : reach_find_registered_surface(host->feature_definitions,
                                                           host->surface_count, &key);
}

static bool reach_compile_surface_order(const reach_feature_runtime *runtimes, size_t count,
                                        bool layout, reach_surface_id *order)
{
    bool placed[REACH_HOST_SURFACE_CAPACITY] = {};
    for (size_t position = 0; position < count; ++position)
    {
        reach_surface_id next = REACH_SURFACE_ID_INVALID;
        for (reach_surface_id id = 0; id < count; ++id)
        {
            const auto &runtime = runtimes[id];
            const reach_surface_id dependency =
                layout ? runtime.links->layout_anchor : runtime.links->capsule_owner;
            if (placed[id] || (dependency != REACH_SURFACE_ID_INVALID && !placed[dependency]))
            {
                continue;
            }
            if (next == REACH_SURFACE_ID_INVALID ||
                (layout &&
                 runtime.definition->layout.priority < runtimes[next].definition->layout.priority))
            {
                next = id;
            }
        }
        if (next == REACH_SURFACE_ID_INVALID)
        {
            return false;
        }
        order[position] = next;
        placed[next] = true;
    }
    return true;
}

static bool reach_feature_event_is_shared(reach_ui_event_type event)
{
    return event == REACH_UI_EVENT_ESCAPE;
}

static bool reach_feature_definition_owns_event(const reach_feature_definition &entry,
                                                reach_ui_event_type event)
{
    const auto has = [&](const reach_ui_event_type *events, size_t count)
    {
        for (size_t index = 0; index < count; ++index)
        {
            if (events[index] == event)
            {
                return true;
            }
        }
        return false;
    };
    return has(entry.toggle_events, entry.toggle_event_count) ||
           has(entry.open_events, entry.open_event_count) ||
           has(entry.close_events, entry.close_event_count) ||
           has(entry.routed_events, entry.routed_event_count);
}

static bool reach_feature_event_conflicts(const reach_feature_definition &left,
                                          const reach_feature_definition &right)
{
    const auto check_list = [&](const reach_ui_event_type *events, size_t count)
    {
        for (size_t index = 0; index < count; ++index)
        {
            if (!reach_feature_event_is_shared(events[index]) &&
                reach_feature_definition_owns_event(right, events[index]))
            {
                return true;
            }
        }
        return false;
    };
    return check_list(left.toggle_events, left.toggle_event_count) ||
           check_list(left.open_events, left.open_event_count) ||
           check_list(left.close_events, left.close_event_count) ||
           check_list(left.routed_events, left.routed_event_count);
}

static bool reach_feature_registry_contracts_valid(const reach_feature_definition *definitions,
                                                   size_t count)
{
    for (size_t index = 0; index < count; ++index)
    {
        const auto &entry = definitions[index];
        if (entry.surface.plane != REACH_SURFACE_PLANE_DESKTOP &&
            entry.surface.plane != REACH_SURFACE_PLANE_APPS &&
            entry.surface.plane != REACH_SURFACE_PLANE_SHELL)
        {
            return false;
        }
        if (entry.surface.edge_reveal.enabled && entry.surface.plane == REACH_SURFACE_PLANE_SHELL &&
            entry.surface.edge_reveal.layer == entry.surface.layer)
        {
            return false;
        }
        const bool dismissable = entry.surface.cls == REACH_SURFACE_CLASS_POPUP ||
                                 entry.surface.cls == REACH_SURFACE_CLASS_TRANSIENT;
        const bool names_control =
            entry.surface.dismiss_guard_surface != nullptr || entry.layout.anchor != nullptr;
        if (dismissable && names_control == (entry.surface.opens_without_control != 0))
        {
            return false;
        }
        for (size_t other_index = 0; other_index < index; ++other_index)
        {
            const auto &other = definitions[other_index];
            if (entry.surface.plane == other.surface.plane &&
                entry.surface.layer == other.surface.layer)
            {
                return false;
            }
            if (entry.layout.priority == other.layout.priority)
            {
                return false;
            }
            if (entry.surface.edge_reveal.enabled)
            {
                if (other.surface.plane == REACH_SURFACE_PLANE_SHELL &&
                    other.surface.layer == entry.surface.edge_reveal.layer)
                {
                    return false;
                }
                if (other.surface.edge_reveal.enabled &&
                    other.surface.edge_reveal.layer == entry.surface.edge_reveal.layer)
                {
                    return false;
                }
            }
            if (other.surface.edge_reveal.enabled &&
                entry.surface.plane == REACH_SURFACE_PLANE_SHELL &&
                entry.surface.layer == other.surface.edge_reveal.layer)
            {
                return false;
            }
            if (reach_feature_event_conflicts(entry, other))
            {
                return false;
            }
        }
    }
    return true;
}

reach_result reach_host_set_feature_registry(reach_host *host,
                                             const reach_feature_definition *definitions,
                                             size_t count)
{
    if (host == nullptr || definitions == nullptr || count > REACH_HOST_SURFACE_CAPACITY)
    {
        return REACH_INVALID_ARGUMENT;
    }
    host->surface_count = 0;
    bool has_key_target = false;

    for (reach_surface_id id = 0; id < count; ++id)
    {
        const auto &entry = definitions[id];
        const bool owns_capsule = entry.capsule_owner == nullptr;
        const auto &lifecycle = entry.lifecycle;
        if (entry.key == nullptr || (entry.surface.forwards_desktop_keys && has_key_target) ||
            reach_find_registered_surface(host->feature_definitions, id, entry.key) !=
                REACH_SURFACE_ID_INVALID ||
            entry.capsule_ops == nullptr || entry.capsule_ops->surface_geometry == nullptr ||
            entry.surface_ops == nullptr || entry.surface_ops->arrange == nullptr ||
            entry.surface_ops->append_render_commands == nullptr ||
            (owns_capsule &&
             (entry.factory.create == nullptr || entry.factory.destroy == nullptr)) ||
            (!owns_capsule &&
             (entry.factory.create != nullptr || entry.factory.destroy != nullptr)) ||
            ((lifecycle.attach == nullptr) != (lifecycle.detach == nullptr)) ||
            (lifecycle.start != nullptr && lifecycle.stop == nullptr) ||
            (entry.toggle_event_count != 0 && entry.toggle_events == nullptr) ||
            (entry.open_event_count != 0 && entry.open_events == nullptr) ||
            (entry.close_event_count != 0 && entry.close_events == nullptr) ||
            (entry.routed_event_count != 0 && entry.routed_events == nullptr) ||
            (entry.window_event_count != 0 && entry.window_events == nullptr))
        {
            return REACH_INVALID_ARGUMENT;
        }
        has_key_target |= entry.surface.forwards_desktop_keys != 0;
        host->feature_definitions[id] = entry;
        host->feature_definitions[id].id = id;
    }
    for (reach_surface_id id = 0; id < count; ++id)
    {
        const auto &entry = host->feature_definitions[id];
        auto &links = host->feature_links[id];
        auto &runtime = host->feature_runtimes[id];
        runtime = {};
        runtime.surface = &host->surfaces[id];
        reach_surface_runtime_init(runtime.surface);
        runtime.definition = &entry;
        runtime.links = &links;
        const auto resolve = [&](const reach_surface_key *key, reach_surface_id *target)
        {
            *target = reach_find_registered_surface(host->feature_definitions, count, key);
            return key == nullptr || (*target < count && *target != id);
        };
        if (!resolve(entry.capsule_owner, &links.capsule_owner) ||
            !resolve(entry.layout.anchor, &links.layout_anchor) ||
            !resolve(entry.surface.dismiss_guard_surface, &links.dismiss_guard_surface) ||
            !resolve(entry.surface.opening_origin, &links.opening_origin) ||
            (links.capsule_owner < count &&
             host->feature_definitions[links.capsule_owner].capsule_owner != nullptr))
        {
            return REACH_INVALID_ARGUMENT;
        }
    }
    if (!reach_feature_registry_contracts_valid(host->feature_definitions, count) ||
        !reach_compile_surface_order(host->feature_runtimes, count, false,
                                     host->feature_lifecycle_order) ||
        !reach_compile_surface_order(host->feature_runtimes, count, true,
                                     host->feature_layout_order))
    {
        return REACH_INVALID_ARGUMENT;
    }
    host->surface_count = count;
    return REACH_OK;
}

static void reach_feature_set_traits(reach_feature_definition *definition,
                                     reach_surface_traits traits)
{
    static_cast<reach_surface_traits &>(definition->surface) = traits;
    definition->surface.window_flags |= REACH_WINDOW_COMPOSITION_BACKED;
}

reach_result reach_host_init_feature_registry(reach_host *host)
{
    static constexpr reach_ui_event_type escape_events[] = {REACH_UI_EVENT_ESCAPE};
    static const reach_feature_definition definitions[] = {
        []
        {
            reach_feature_definition definition = {};
            definition.key = &reach_surface_key_for<reach_dock>();
            definition.factory = {reach_feature_create<reach_dock, reach_dock_create>,
                                  reach_feature_destroy<reach_dock, reach_dock_destroy>};
            definition.lifecycle.attach = reach_feature_attach_dock;
            definition.lifecycle.detach = reach_feature_detach<reach_feature_attach_dock>;
            definition.capsule_ops = reach_dock_capsule_ops();
            definition.surface_ops = reach_dock_surface_ops();
            reach_feature_set_traits(&definition, reach_dock_surface_traits());
            definition.control_ops = reach_dock_control_ops();
            definition.resolve_anchor = reach_dock_resolve_anchor;
            definition.surface.plane = REACH_SURFACE_PLANE_SHELL;
            definition.surface.layer = REACH_HOST_LAYER_DOCK;
            definition.surface.accepts_item_drop = 1;
            definition.surface.edge_reveal = {1, REACH_HOST_LAYER_DOCK_EDGE_REVEAL, {}, 0};
            definition.surface.bar_reveal = {reach_dock_reveal_ops(), 0.0f};
            definition.layout.priority = REACH_HOST_LAYOUT_PRIORITY_DOCK;
            definition.layout.reservation_edge = REACH_LAYOUT_RESERVATION_BOTTOM;
            return definition;
        }(),
        []
        {
            reach_feature_definition definition = {};
            definition.key = &reach_surface_key_for<reach_top_bar>();
            definition.factory = {reach_feature_create<reach_top_bar, reach_top_bar_create>,
                                  reach_feature_destroy<reach_top_bar, reach_top_bar_destroy>};
            definition.lifecycle.attach = reach_feature_attach_top_bar;
            definition.lifecycle.detach = reach_feature_detach<reach_feature_attach_top_bar>;
            definition.capsule_ops = reach_top_bar_capsule_ops();
            definition.surface_ops = reach_top_bar_surface_ops();
            reach_feature_set_traits(&definition, reach_top_bar_surface_traits());
            definition.control_ops = reach_top_bar_control_ops();
            definition.resolve_anchor = reach_top_bar_resolve_anchor;
            definition.surface.plane = REACH_SURFACE_PLANE_SHELL;
            definition.surface.layer = REACH_HOST_LAYER_TOP_BAR;
            definition.surface.edge_reveal = {1, REACH_HOST_LAYER_TOP_BAR_EDGE_REVEAL, {}, 0};
            definition.surface.bar_reveal = {reach_top_bar_reveal_ops(), 4.0f};
            definition.layout.priority = REACH_HOST_LAYOUT_PRIORITY_TOP_BAR;
            definition.layout.reservation_edge = REACH_LAYOUT_RESERVATION_TOP;
            return definition;
        }(),
        []
        {
            reach_feature_definition definition = {};
            definition.key = &reach_surface_key_for<reach_desktop_icons>();
            definition.factory = {
                reach_feature_create<reach_desktop_icons, reach_desktop_icons_create>,
                reach_feature_destroy<reach_desktop_icons, reach_desktop_icons_destroy>};
            definition.lifecycle.attach = reach_feature_attach_desktop_icons;
            definition.lifecycle.detach = reach_feature_detach<reach_feature_attach_desktop_icons>;
            definition.capsule_ops = reach_desktop_icons_capsule_ops();
            definition.surface_ops = reach_desktop_icons_surface_ops();
            reach_feature_set_traits(&definition, reach_desktop_icons_surface_traits());
            definition.control_ops = reach_desktop_icons_control_ops();
            definition.routed_events = reach_desktop_icons_events(&definition.routed_event_count);
            definition.on_app_foreground = reach_feature_desktop_icons_on_app_foreground;
            definition.surface.plane = REACH_SURFACE_PLANE_DESKTOP;
            definition.surface.layer = REACH_HOST_LAYER_DESKTOP_ICONS;
            definition.surface.accepts_item_drop = 1;
            definition.surface.forwards_desktop_keys = 1;
            definition.layout.priority = REACH_HOST_LAYOUT_PRIORITY_DESKTOP_ICONS;
            return definition;
        }(),
        []
        {
            reach_feature_definition definition = {};
            definition.key = &reach_surface_key_for<reach_top_bar_shade>();
            definition.capsule_owner = &reach_surface_key_for<reach_top_bar>();
            definition.capsule_ops = reach_top_bar_shade_capsule_ops();
            definition.surface_ops = reach_top_bar_shade_surface_ops();
            reach_feature_set_traits(&definition, reach_top_bar_shade_surface_traits());
            definition.surface.plane = REACH_SURFACE_PLANE_DESKTOP;
            definition.surface.layer = REACH_HOST_LAYER_TOP_BAR_SHADE;
            definition.layout.priority = REACH_HOST_LAYOUT_PRIORITY_TOP_BAR_SHADE;
            return definition;
        }(),
        []
        {
            reach_feature_definition definition = {};
            definition.key = &reach_surface_key_for<reach_launcher>();
            definition.factory = {reach_feature_create<reach_launcher, reach_launcher_create>,
                                  reach_feature_destroy<reach_launcher, reach_launcher_destroy>};
            definition.lifecycle.attach = reach_feature_attach_launcher;
            definition.lifecycle.detach = reach_feature_detach<reach_feature_attach_launcher>;
            definition.lifecycle.start = reach_feature_start_launcher;
            definition.lifecycle.stop =
                reach_feature_stop<reach_launcher, reach_launcher_cancel_search>;
            definition.capsule_ops = reach_launcher_capsule_ops();
            definition.surface_ops = reach_launcher_surface_ops();
            reach_feature_set_traits(&definition, reach_launcher_surface_traits());
            definition.control_ops = reach_launcher_control_ops();
            definition.surface.plane = REACH_SURFACE_PLANE_SHELL;
            definition.surface.layer = REACH_HOST_LAYER_LAUNCHER;
            definition.surface.dismiss_guard_surface = &reach_surface_key_for<reach_dock>();
            definition.surface.dismiss_guard_any_control = 1;
            definition.layout.priority = REACH_HOST_LAYOUT_PRIORITY_LAUNCHER;
            definition.toggle_events =
                reach_launcher_activation_events(&definition.toggle_event_count);
            definition.routed_events = escape_events;
            definition.routed_event_count = std::size(escape_events);
            definition.window_events = reach_launcher_window_events(&definition.window_event_count);
            return definition;
        }(),
        []
        {
            reach_feature_definition definition = {};
            definition.key = &reach_surface_key_for<reach_clipboard_feature>();
            definition.factory = {
                reach_feature_create<reach_clipboard_feature, reach_clipboard_feature_create>,
                reach_feature_destroy<reach_clipboard_feature, reach_clipboard_feature_destroy>};
            definition.lifecycle.attach = reach_feature_attach_clipboard;
            definition.lifecycle.detach = reach_feature_detach<reach_feature_attach_clipboard>;
            definition.capsule_ops = reach_clipboard_feature_capsule_ops();
            definition.surface_ops = reach_clipboard_surface_ops();
            reach_feature_set_traits(&definition, reach_clipboard_surface_traits());
            definition.control_ops = reach_clipboard_control_ops();
            definition.surface.plane = REACH_SURFACE_PLANE_SHELL;
            definition.surface.layer = REACH_HOST_LAYER_CLIPBOARD;
            definition.layout.priority = REACH_HOST_LAYOUT_PRIORITY_CLIPBOARD;
            definition.layout.anchor = &reach_surface_key_for<reach_launcher>();
            definition.toggle_events =
                reach_clipboard_activation_events(&definition.toggle_event_count);
            return definition;
        }(),
        []
        {
            reach_feature_definition definition = {};
            definition.key = &reach_surface_key_for<reach_open_with>();
            definition.factory = {reach_feature_create<reach_open_with, reach_open_with_create>,
                                  reach_feature_destroy<reach_open_with, reach_open_with_destroy>};
            definition.lifecycle.attach = reach_feature_attach_open_with;
            definition.lifecycle.detach = reach_feature_detach<reach_feature_attach_open_with>;
            definition.capsule_ops = reach_open_with_capsule_ops();
            definition.surface_ops = reach_open_with_surface_ops();
            reach_feature_set_traits(&definition, reach_open_with_surface_traits());
            definition.control_ops = reach_open_with_control_ops();
            definition.surface.plane = REACH_SURFACE_PLANE_SHELL;
            definition.surface.layer = REACH_HOST_LAYER_OPEN_WITH;
            definition.layout.priority = REACH_HOST_LAYOUT_PRIORITY_OPEN_WITH;
            definition.window_events =
                reach_open_with_window_events(&definition.window_event_count);
            definition.routed_events =
                reach_open_with_request_events(&definition.routed_event_count);
            return definition;
        }(),
        []
        {
            reach_feature_definition definition = {};
            definition.key = &reach_surface_key_for<reach_top_bar_tray_popup>();
            definition.capsule_owner = &reach_surface_key_for<reach_top_bar>();
            definition.lifecycle.stop = reach_feature_stop_tray;
            definition.capsule_ops = reach_top_bar_tray_capsule_ops();
            definition.surface_ops = reach_top_bar_tray_surface_ops();
            reach_feature_set_traits(&definition, reach_top_bar_tray_surface_traits());
            definition.control_ops = reach_top_bar_tray_control_ops();
            definition.surface.plane = REACH_SURFACE_PLANE_SHELL;
            definition.surface.layer = REACH_HOST_LAYER_TRAY_POPUP;
            definition.surface.opening_origin = &reach_surface_key_for<reach_top_bar>();
            definition.layout.anchor = &reach_surface_key_for<reach_top_bar>();
            definition.layout.anchor_slot = REACH_TOP_BAR_CONTROL_TRAY;
            definition.layout.priority = REACH_HOST_LAYOUT_PRIORITY_TRAY_POPUP;
            return definition;
        }(),
        []
        {
            reach_feature_definition definition = {};
            definition.key = &reach_surface_key_for<reach_quick_settings>();
            definition.factory = {
                reach_feature_create<reach_quick_settings, reach_quick_settings_create>,
                reach_feature_destroy<reach_quick_settings, reach_quick_settings_destroy>};
            definition.lifecycle.attach = reach_feature_attach_quick_settings;
            definition.lifecycle.detach = reach_feature_detach<reach_feature_attach_quick_settings>;
            definition.lifecycle.start = reach_feature_start_quick_settings;
            definition.lifecycle.stop =
                reach_feature_stop<reach_quick_settings, reach_quick_settings_force_close>;
            definition.capsule_ops = reach_quick_settings_capsule_ops();
            definition.surface_ops = reach_quick_settings_surface_ops();
            reach_feature_set_traits(&definition, reach_quick_settings_surface_traits());
            definition.control_ops = reach_quick_settings_control_ops();
            definition.surface.plane = REACH_SURFACE_PLANE_SHELL;
            definition.surface.layer = REACH_HOST_LAYER_QUICK_SETTINGS;
            definition.surface.opening_origin = &reach_surface_key_for<reach_top_bar>();
            definition.layout.anchor = &reach_surface_key_for<reach_top_bar>();
            definition.layout.anchor_slot = REACH_TOP_BAR_CONTROL_QUICK_SETTINGS;
            definition.layout.priority = REACH_HOST_LAYOUT_PRIORITY_QUICK_SETTINGS;
            definition.routed_events = escape_events;
            definition.routed_event_count = std::size(escape_events);
            definition.window_events =
                reach_quick_settings_window_events(&definition.window_event_count);
            return definition;
        }(),
        []
        {
            reach_feature_definition definition = {};
            definition.key = &reach_surface_key_for<reach_context_menu>();
            definition.factory = {
                reach_feature_create<reach_context_menu, reach_context_menu_create>,
                reach_feature_destroy<reach_context_menu, reach_context_menu_destroy>};
            definition.lifecycle.attach = reach_feature_attach_context_menu;
            definition.lifecycle.detach = reach_feature_detach<reach_feature_attach_context_menu>;
            definition.lifecycle.start = reach_feature_start_context_menu;
            definition.lifecycle.stop =
                reach_feature_stop<reach_context_menu, reach_context_menu_force_close>;
            definition.capsule_ops = reach_context_menu_capsule_ops();
            definition.surface_ops = reach_context_menu_surface_ops();
            reach_feature_set_traits(&definition, reach_context_menu_surface_traits());
            definition.control_ops = reach_context_menu_control_ops();
            definition.surface.plane = REACH_SURFACE_PLANE_SHELL;
            definition.surface.layer = REACH_HOST_LAYER_CONTEXT_MENU;
            definition.layout.priority = REACH_HOST_LAYOUT_PRIORITY_CONTEXT_MENU;
            return definition;
        }(),
        []
        {
            reach_feature_definition definition = {};
            definition.key = &reach_surface_key_for<reach_window_preview>();
            definition.factory = {
                reach_feature_create<reach_context_menu, reach_context_menu_create>,
                reach_feature_destroy<reach_context_menu, reach_context_menu_destroy>};
            definition.lifecycle.attach = reach_feature_attach_context_menu;
            definition.lifecycle.detach = reach_feature_detach<reach_feature_attach_context_menu>;
            definition.lifecycle.start = reach_feature_start_context_menu;
            definition.lifecycle.stop =
                reach_feature_stop<reach_context_menu, reach_context_menu_force_close>;
            definition.capsule_ops = reach_context_menu_capsule_ops();
            definition.surface_ops = reach_window_preview_surface_ops();
            reach_feature_set_traits(&definition, reach_window_preview_surface_traits());
            definition.control_ops = reach_window_preview_control_ops();
            definition.surface.plane = REACH_SURFACE_PLANE_SHELL;
            definition.surface.layer = REACH_HOST_LAYER_WINDOW_PREVIEW;
            definition.layout.priority = REACH_HOST_LAYOUT_PRIORITY_WINDOW_PREVIEW;
            return definition;
        }(),
        []
        {
            reach_feature_definition definition = {};
            definition.key = &reach_surface_key_for<reach_switcher>();
            definition.factory = {reach_feature_create<reach_switcher, reach_switcher_create>,
                                  reach_feature_destroy<reach_switcher, reach_switcher_destroy>};
            definition.lifecycle.attach = reach_feature_attach_switcher;
            definition.lifecycle.detach = reach_feature_detach<reach_feature_attach_switcher>;
            definition.lifecycle.stop =
                reach_feature_stop<reach_switcher, reach_switcher_force_close>;
            definition.capsule_ops = reach_switcher_capsule_ops();
            definition.surface_ops = reach_switcher_surface_ops();
            reach_feature_set_traits(&definition, reach_switcher_surface_traits());
            definition.control_ops = reach_switcher_control_ops();
            definition.surface.plane = REACH_SURFACE_PLANE_SHELL;
            definition.surface.layer = REACH_HOST_LAYER_SWITCHER;
            definition.layout.priority = REACH_HOST_LAYOUT_PRIORITY_SWITCHER;
            definition.routed_events = reach_switcher_routed_events(&definition.routed_event_count);
            definition.refresh_world_before_event = REACH_UI_EVENT_APP_SWITCH_BEGIN;
            return definition;
        }(),
        []
        {
            reach_feature_definition definition = {};
            definition.key = &reach_surface_key_for<reach_stage>();
            definition.factory = {reach_feature_create<reach_stage, reach_stage_create>,
                                  reach_feature_destroy<reach_stage, reach_stage_destroy>};
            definition.lifecycle.attach = reach_feature_attach_stage;
            definition.lifecycle.detach = reach_feature_detach<reach_feature_attach_stage>;
            definition.lifecycle.stop = reach_feature_stop<reach_stage, reach_stage_force_close>;
            definition.capsule_ops = reach_stage_capsule_ops();
            definition.surface_ops = reach_stage_surface_ops();
            reach_feature_set_traits(&definition, reach_stage_surface_traits());
            definition.control_ops = reach_stage_control_ops();
            definition.open_events = reach_stage_open_events(&definition.open_event_count);
            definition.routed_events = reach_stage_routed_events(&definition.routed_event_count);
            definition.surface.dismiss_guard_surface = &reach_surface_key_for<reach_dock>();
            definition.surface.dismiss_guard_slot = REACH_DOCK_CONTROL_TRIGGER;
            definition.surface.plane = REACH_SURFACE_PLANE_SHELL;
            definition.surface.layer = REACH_HOST_LAYER_STAGE;
            definition.surface.edge_reveal = {1,
                                              REACH_HOST_LAYER_STAGE_EDGE_REVEAL,
                                              {REACH_EDGE_REVEAL_ANCHOR_TOP_LEFT, 4.0f, 4.0f, 1},
                                              1};
            definition.layout.priority = REACH_HOST_LAYOUT_PRIORITY_STAGE;
            definition.layout.uses_reserved_bounds = 1;
            return definition;
        }(),
        []
        {
            reach_feature_definition definition = {};
            definition.key = &reach_surface_key_for<reach_workspace_slide>();
            definition.factory = {
                reach_feature_create<reach_workspace_slide, reach_workspace_slide_create>,
                reach_feature_destroy<reach_workspace_slide, reach_workspace_slide_destroy>};
            definition.lifecycle.attach = reach_feature_attach_workspace_slide;
            definition.lifecycle.detach =
                reach_feature_detach<reach_feature_attach_workspace_slide>;
            definition.lifecycle.stop =
                reach_feature_stop<reach_workspace_slide, reach_workspace_slide_force_close>;
            definition.capsule_ops = reach_workspace_slide_capsule_ops();
            definition.surface_ops = reach_workspace_slide_surface_ops();
            reach_feature_set_traits(&definition, reach_workspace_slide_surface_traits());
            definition.control_ops = reach_workspace_slide_control_ops();
            definition.surface.plane = REACH_SURFACE_PLANE_SHELL;
            definition.surface.layer = REACH_HOST_LAYER_WORKSPACE_SLIDE;
            definition.layout.priority = REACH_HOST_LAYOUT_PRIORITY_WORKSPACE_SLIDE;
            return definition;
        }(),
        []
        {
            reach_feature_definition definition = {};
            definition.key = &reach_surface_key_for<reach_window_snap>();
            definition.factory = {
                reach_feature_create<reach_window_snap, reach_window_snap_create>,
                reach_feature_destroy<reach_window_snap, reach_window_snap_destroy>};
            definition.lifecycle.attach = reach_feature_attach_window_snap;
            definition.lifecycle.detach = reach_feature_detach<reach_feature_attach_window_snap>;
            definition.lifecycle.stop =
                reach_feature_stop<reach_window_snap, reach_window_snap_force_close>;
            definition.capsule_ops = reach_window_snap_picker_capsule_ops();
            definition.surface_ops = reach_window_snap_picker_surface_ops();
            reach_feature_set_traits(&definition, reach_window_snap_picker_surface_traits());
            definition.control_ops = reach_window_snap_control_ops();
            definition.surface.plane = REACH_SURFACE_PLANE_SHELL;
            definition.surface.layer = REACH_HOST_LAYER_WINDOW_SNAP_PICKER;
            definition.layout.priority = REACH_HOST_LAYOUT_PRIORITY_WINDOW_SNAP_PICKER;
            return definition;
        }(),
        []
        {
            reach_feature_definition definition = {};
            definition.key = &reach_surface_key_for<reach_window_snap_backing>();
            definition.capsule_owner = &reach_surface_key_for<reach_window_snap>();
            definition.capsule_ops = reach_window_snap_backing_capsule_ops();
            definition.surface_ops = reach_window_snap_backing_surface_ops();
            reach_feature_set_traits(&definition, reach_window_snap_backing_surface_traits());
            definition.control_ops = reach_window_snap_backing_control_ops();
            definition.surface.plane = REACH_SURFACE_PLANE_DESKTOP;
            definition.surface.layer = REACH_HOST_LAYER_WINDOW_SNAP_BACKING;
            definition.layout.priority = REACH_HOST_LAYOUT_PRIORITY_WINDOW_SNAP_BACKING;
            return definition;
        }(),
        []
        {
            reach_feature_definition definition = {};
            definition.key = &reach_surface_key_for<reach_window_snap_glass>();
            definition.capsule_owner = &reach_surface_key_for<reach_window_snap>();
            definition.capsule_ops = reach_window_snap_glass_capsule_ops();
            definition.surface_ops = reach_window_snap_glass_surface_ops();
            reach_feature_set_traits(&definition, reach_window_snap_glass_surface_traits());
            definition.surface.plane = REACH_SURFACE_PLANE_APPS;
            definition.surface.layer = REACH_HOST_LAYER_WINDOW_SNAP_GLASS;
            definition.layout.priority = REACH_HOST_LAYOUT_PRIORITY_WINDOW_SNAP_GLASS;
            definition.routed_events =
                reach_window_snap_glass_events(&definition.routed_event_count);
            return definition;
        }(),
        []
        {
            reach_feature_definition definition = {};
            definition.key = &reach_surface_key_for<reach_window_snap_landing>();
            definition.capsule_owner = &reach_surface_key_for<reach_window_snap>();
            definition.capsule_ops = reach_window_snap_landing_capsule_ops();
            definition.surface_ops = reach_window_snap_landing_surface_ops();
            reach_feature_set_traits(&definition, reach_window_snap_landing_surface_traits());
            definition.surface.plane = REACH_SURFACE_PLANE_SHELL;
            definition.surface.layer = REACH_HOST_LAYER_WINDOW_SNAP_LANDING;
            definition.layout.priority = REACH_HOST_LAYOUT_PRIORITY_WINDOW_SNAP_LANDING;
            definition.routed_events =
                reach_window_snap_landing_events(&definition.routed_event_count);
            return definition;
        }(),
        []
        {
            reach_feature_definition definition = {};
            definition.key = &reach_surface_key_for<reach_window_snap_fill>();
            definition.capsule_owner = &reach_surface_key_for<reach_window_snap>();
            definition.capsule_ops = reach_window_snap_fill_capsule_ops();
            definition.surface_ops = reach_window_snap_fill_surface_ops();
            reach_feature_set_traits(&definition, reach_window_snap_fill_surface_traits());
            definition.control_ops = reach_window_snap_fill_control_ops();
            definition.surface.plane = REACH_SURFACE_PLANE_SHELL;
            definition.surface.layer = REACH_HOST_LAYER_WINDOW_SNAP_FILL;
            definition.layout.priority = REACH_HOST_LAYOUT_PRIORITY_WINDOW_SNAP_FILL;
            definition.window_events =
                reach_window_snap_fill_events(&definition.window_event_count);
            return definition;
        }(),
        []
        {
            reach_feature_definition definition = {};
            definition.key = &reach_surface_key_for<reach_battery>();
            definition.factory = {reach_feature_create<reach_battery, reach_battery_create>,
                                  reach_feature_destroy<reach_battery, reach_battery_destroy>};
            definition.lifecycle.attach = reach_feature_attach_battery;
            definition.lifecycle.detach = reach_feature_detach<reach_feature_attach_battery>;
            definition.lifecycle.stop =
                reach_feature_stop<reach_battery, reach_battery_force_close>;
            definition.capsule_ops = reach_battery_capsule_ops();
            definition.surface_ops = reach_battery_surface_ops();
            reach_feature_set_traits(&definition, reach_battery_surface_traits());
            definition.control_ops = reach_battery_control_ops();
            definition.surface.plane = REACH_SURFACE_PLANE_SHELL;
            definition.surface.layer = REACH_HOST_LAYER_BATTERY;
            definition.surface.opening_origin = &reach_surface_key_for<reach_top_bar>();
            definition.layout.anchor = &reach_surface_key_for<reach_top_bar>();
            definition.layout.anchor_slot = REACH_TOP_BAR_CONTROL_BATTERY;
            definition.layout.priority = REACH_HOST_LAYOUT_PRIORITY_BATTERY;
            return definition;
        }(),
        []
        {
            reach_feature_definition definition = {};
            definition.key = &reach_surface_key_for<reach_notification_list_panel>();
            definition.factory = {reach_feature_create<reach_notification_list_panel,
                                                       reach_notification_list_panel_create>,
                                  reach_feature_destroy<reach_notification_list_panel,
                                                        reach_notification_list_panel_destroy>};
            definition.lifecycle.attach = reach_feature_attach_notification_list;
            definition.lifecycle.detach =
                reach_feature_detach<reach_feature_attach_notification_list>;
            definition.lifecycle.stop =
                reach_feature_stop<reach_notification_list_panel,
                                   reach_notification_list_panel_force_close>;
            definition.capsule_ops = reach_notification_list_panel_capsule_ops();
            definition.surface_ops = reach_notification_list_panel_surface_ops();
            reach_feature_set_traits(&definition, reach_notification_list_panel_surface_traits());
            definition.control_ops = reach_notification_list_panel_control_ops();
            definition.surface.plane = REACH_SURFACE_PLANE_SHELL;
            definition.surface.layer = REACH_HOST_LAYER_NOTIFICATION_LIST;
            definition.surface.opening_origin = &reach_surface_key_for<reach_top_bar>();
            definition.layout.anchor = &reach_surface_key_for<reach_top_bar>();
            definition.layout.anchor_slot = REACH_TOP_BAR_CONTROL_NOTIFICATIONS;
            definition.layout.priority = REACH_HOST_LAYOUT_PRIORITY_NOTIFICATION_LIST;
            definition.routed_events = escape_events;
            definition.routed_event_count = std::size(escape_events);
            return definition;
        }(),
        []
        {
            reach_feature_definition definition = {};
            definition.key = &reach_surface_key_for<reach_system_hud>();
            definition.factory = {
                reach_feature_create<reach_system_hud, reach_system_hud_create>,
                reach_feature_destroy<reach_system_hud, reach_system_hud_destroy>};
            definition.lifecycle.attach = reach_feature_attach_system_hud;
            definition.lifecycle.detach = reach_feature_detach<reach_feature_attach_system_hud>;
            definition.lifecycle.stop =
                reach_feature_stop<reach_system_hud, reach_system_hud_force_close>;
            definition.capsule_ops = reach_system_hud_capsule_ops();
            definition.surface_ops = reach_system_hud_surface_ops();
            reach_feature_set_traits(&definition, reach_system_hud_surface_traits());
            definition.control_ops = reach_system_hud_control_ops();
            definition.surface.plane = REACH_SURFACE_PLANE_SHELL;
            definition.surface.layer = REACH_HOST_LAYER_SYSTEM_HUD;
            definition.layout.priority = REACH_HOST_LAYOUT_PRIORITY_SYSTEM_HUD;
            definition.layout.anchor = &reach_surface_key_for<reach_dock>();
            return definition;
        }(),
        []
        {
            reach_feature_definition definition = {};
            definition.key = &reach_surface_key_for<reach_notification_popups>();
            definition.factory = {
                reach_feature_create<reach_notification_popups, reach_notification_popups_create>,
                reach_feature_destroy<reach_notification_popups,
                                      reach_notification_popups_destroy>};
            definition.lifecycle.attach = reach_feature_attach_notification_popups;
            definition.lifecycle.detach =
                reach_feature_detach<reach_feature_attach_notification_popups>;
            definition.lifecycle.stop =
                reach_feature_stop<reach_notification_popups, reach_notification_popups_reset>;
            definition.capsule_ops = reach_notification_popups_capsule_ops();
            definition.surface_ops = reach_notification_popups_surface_ops();
            reach_feature_set_traits(&definition, reach_notification_popups_surface_traits());
            definition.control_ops = reach_notification_popups_control_ops();
            definition.surface.plane = REACH_SURFACE_PLANE_SHELL;
            definition.surface.layer = REACH_HOST_LAYER_NOTIFICATION_POPUPS;
            definition.layout.anchor = &reach_surface_key_for<reach_top_bar>();
            definition.layout.anchor_slot = REACH_TOP_BAR_CONTROL_QUICK_SETTINGS;
            definition.layout.priority = REACH_HOST_LAYOUT_PRIORITY_NOTIFICATION_POPUPS;
            return definition;
        }(),
        []
        {
            reach_feature_definition definition = {};
            definition.key = &reach_surface_key_for<reach_screenshot>();
            definition.factory = {
                reach_feature_create<reach_screenshot, reach_screenshot_create>,
                reach_feature_destroy<reach_screenshot, reach_screenshot_destroy>};
            definition.lifecycle.attach = reach_feature_attach_screenshot;
            definition.lifecycle.detach = reach_feature_detach<reach_feature_attach_screenshot>;
            definition.capsule_ops = reach_screenshot_capsule_ops();
            definition.surface_ops = reach_screenshot_surface_ops();
            reach_feature_set_traits(&definition, reach_screenshot_surface_traits());
            definition.control_ops = reach_screenshot_control_ops();
            definition.surface.plane = REACH_SURFACE_PLANE_SHELL;
            definition.surface.layer = REACH_HOST_LAYER_SCREENSHOT;
            definition.layout.priority = REACH_HOST_LAYOUT_PRIORITY_SCREENSHOT;
            definition.toggle_events =
                reach_screenshot_activation_events(&definition.toggle_event_count);
            definition.routed_events =
                reach_screenshot_routed_events(&definition.routed_event_count);
            return definition;
        }(),
        []
        {
            reach_feature_definition definition = {};
            definition.key = &reach_surface_key_for<reach_widgets>();
            definition.factory = {reach_feature_create<reach_widgets, reach_widgets_create>,
                                  reach_feature_destroy<reach_widgets, reach_widgets_destroy>};
            definition.lifecycle.attach = reach_feature_attach_widgets;
            definition.lifecycle.detach = reach_feature_detach<reach_feature_attach_widgets>;
            definition.capsule_ops = reach_widgets_desktop_capsule_ops();
            definition.surface_ops = reach_widgets_desktop_surface_ops();
            reach_feature_set_traits(&definition, reach_widgets_desktop_surface_traits());
            definition.control_ops = reach_widgets_control_ops();
            definition.commit_config = [](void *capsule)
            { return reach_widgets_commit_placement(static_cast<reach_widgets *>(capsule)); };
            definition.surface.plane = REACH_SURFACE_PLANE_DESKTOP;
            definition.surface.layer = REACH_HOST_LAYER_WIDGETS;
            definition.surface.accepts_item_drop = 1;
            definition.layout.priority = REACH_HOST_LAYOUT_PRIORITY_WIDGETS;
            return definition;
        }(),
    };
    static_assert(std::size(definitions) <= REACH_HOST_SURFACE_CAPACITY);
    return reach_host_set_feature_registry(host, definitions, std::size(definitions));
}
