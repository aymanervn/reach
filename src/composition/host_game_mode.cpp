#include "host_internal.h"

#include "reach/services/system_stats.h"
#include "reach/services/wallpaper_tone.h"
#include "reach/services/window_tracking.h"

static int32_t reach_host_detect_game_mode(const reach_host *host)
{
    if (host == nullptr || !REACH_PORT_PRESENT(host->window_manager))
    {
        return 0;
    }
    int32_t active = host->window_manager.ops.game_mode_active(host->window_manager.manager);
    if (active && host->window_tracking != nullptr)
    {
        uintptr_t foreground = reach_window_tracking_foreground(host->window_tracking);
        const reach_window_snapshot *snapshot =
            foreground != 0 ? reach_window_tracking_window_by_id(host->window_tracking, foreground)
                            : nullptr;
        if (snapshot != nullptr && snapshot->behind_desktop != 0)
        {
            return 0;
        }
    }
    return active;
}

static void reach_host_close_transient_ui_for_game_mode(reach_host *host)
{
    if (host == nullptr)
    {
        return;
    }

    reach_ui_event cancel = {};
    cancel.type = REACH_UI_EVENT_POINTER_CANCEL;
    (void)reach_host_handle_event(host, &cancel);
    reach_host_close_transient_surfaces(host, 1);

    reach_host_mark_all_surfaces_dirty(host);
    host->dirty.render = 1;
}

static void reach_host_disable_bar_pointer_observations(reach_host *host)
{
    if (host == nullptr || !REACH_PORT_PRESENT(host->input_source))
    {
        return;
    }
    for (size_t index = 0; index < host->surface_count; ++index)
    {
        if (host->feature_runtimes[index].definition->surface.bar_reveal.ops != nullptr)
        {
            (void)host->input_source.ops.set_pointer_region(host->input_source.source,
                                                            static_cast<uint32_t>(index), nullptr);
        }
    }
}

reach_result reach_host_update_game_mode(reach_host *host)
{
    if (host == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }

    int32_t next_active = reach_host_detect_game_mode(host);
    int32_t current_active = host->game_mode_enabled;

    if (next_active == current_active)
    {
        return REACH_OK;
    }
    host->game_mode_enabled = next_active ? 1 : 0;
    reach_layout_set_condition(&host->layout_manager, REACH_LAYOUT_CONDITION_GAME_MODE,
                               next_active);
    reach_system_stats_set_enabled(host->system_stats, !next_active);
    reach_wallpaper_tone_service_set_suspended(host->wallpaper_tone_service,
                                               REACH_WALLPAPER_TONE_SUSPEND_GAME_MODE, next_active);

    for (size_t index = 0; index < host->surface_count; ++index)
    {
        reach_feature_runtime *desc = &host->feature_runtimes[index];
        if (next_active && (desc->definition->surface.behavior_flags &
                            REACH_SURFACE_BEHAVIOR_GAME_MODE_VISIBLE) == 0)
        {
            desc->preferred_front_source = 0;
        }
        if (desc->definition->capsule_ops != nullptr &&
            desc->definition->capsule_ops->on_game_mode != nullptr)
        {
            desc->definition->capsule_ops->on_game_mode(desc->capsule, next_active);
        }
    }

    if (next_active)
    {
        reach_host_close_transient_ui_for_game_mode(host);
    }
    else
    {
        host->dirty.layout = 1;
        host->dirty.render = 1;
        reach_host_mark_all_surfaces_dirty(host);
    }
    if (next_active)
    {
        host->render_commands.release();
        host->popup_render_commands.release();
        reach_host_disable_bar_pointer_observations(host);
        reach_host_suspend_pointer_move_subscriptions(host);
    }
    else
    {
        reach_host_sync_pointer_move_subscriptions(host);
    }

    return REACH_OK;
}
