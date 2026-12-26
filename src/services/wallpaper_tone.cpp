#include "reach/services/wallpaper_tone.h"

#include "reach/ports/port_contract.h"

#include <mutex>
#include <new>
#include <vector>

struct reach_wallpaper_tone_target_state
{
    uint32_t id;
    reach_wallpaper_strip strip;
    int32_t hidden;
    reach_wallpaper_tone measured_tone;
};

struct reach_wallpaper_tone_service
{
    reach_wallpaper_luminance_port port;
    int32_t has_port;
    reach_wallpaper_tone_notify_any_thread notify;
    void *notify_user;
    mutable std::mutex mutex;
    reach_wallpaper_tone_mode mode;
    uint32_t suspend_mask;
    int32_t measure_enabled;
    uint32_t next_target_id;
    std::vector<reach_wallpaper_tone_target_state> targets;
    std::vector<reach_wallpaper_target> pushed_targets;
};

static int32_t reach_wallpaper_strip_valid(reach_wallpaper_strip strip)
{
    return strip.right > strip.left && strip.bottom > strip.top;
}

static int32_t reach_wallpaper_strip_equal(reach_wallpaper_strip a, reach_wallpaper_strip b)
{
    return a.left == b.left && a.top == b.top && a.right == b.right && a.bottom == b.bottom;
}

static reach_wallpaper_tone
reach_wallpaper_tone_resolve_target_locked(const reach_wallpaper_tone_service *service,
                                           reach_wallpaper_tone measured)
{
    if (service->mode == REACH_WALLPAPER_TONE_MODE_LIGHT_TEXT)
    {
        return REACH_WALLPAPER_TONE_LIGHT_TEXT;
    }
    if (service->mode == REACH_WALLPAPER_TONE_MODE_DARK_TEXT)
    {
        return REACH_WALLPAPER_TONE_DARK_TEXT;
    }
    if (service->mode == REACH_WALLPAPER_TONE_MODE_AUTO)
    {
        return measured;
    }
    return REACH_WALLPAPER_TONE_UNSET;
}

static reach_wallpaper_tone_target_state *
reach_wallpaper_tone_find_target_locked(reach_wallpaper_tone_service *service, uint32_t target_id)
{
    for (reach_wallpaper_tone_target_state &entry : service->targets)
    {
        if (entry.id == target_id)
        {
            return &entry;
        }
    }
    return nullptr;
}

static const reach_wallpaper_tone_target_state *
reach_wallpaper_tone_find_target_const_locked(const reach_wallpaper_tone_service *service,
                                              uint32_t target_id)
{
    for (const reach_wallpaper_tone_target_state &entry : service->targets)
    {
        if (entry.id == target_id)
        {
            return &entry;
        }
    }
    return nullptr;
}

struct reach_wallpaper_tone_sync_plan
{
    int32_t targets_changed;
    int32_t enabled_changed;
    int32_t enabled;
    int32_t request_measure;
    reach_wallpaper_target active_targets[REACH_WALLPAPER_MAX_TARGETS];
    size_t active_count;
};

static reach_wallpaper_tone_sync_plan
reach_wallpaper_tone_prepare_sync_locked(reach_wallpaper_tone_service *service,
                                         int32_t request_if_active)
{
    reach_wallpaper_tone_sync_plan plan = {};
    for (const reach_wallpaper_tone_target_state &entry : service->targets)
    {
        if (!entry.hidden && reach_wallpaper_strip_valid(entry.strip) &&
            plan.active_count < REACH_WALLPAPER_MAX_TARGETS)
        {
            plan.active_targets[plan.active_count++] = {entry.id, entry.strip};
        }
    }

    int32_t targets_same = plan.active_count == service->pushed_targets.size();
    for (size_t i = 0; targets_same && i < plan.active_count; ++i)
    {
        if (service->pushed_targets[i].id != plan.active_targets[i].id ||
            !reach_wallpaper_strip_equal(service->pushed_targets[i].strip,
                                         plan.active_targets[i].strip))
        {
            targets_same = 0;
        }
    }
    if (!targets_same)
    {
        service->pushed_targets.assign(plan.active_targets,
                                       plan.active_targets + plan.active_count);
        plan.targets_changed = 1;
    }

    plan.enabled = service->mode == REACH_WALLPAPER_TONE_MODE_AUTO && service->suspend_mask == 0 &&
                           plan.active_count > 0
                       ? 1
                       : 0;
    plan.enabled_changed = service->measure_enabled != plan.enabled;
    service->measure_enabled = plan.enabled;
    if (plan.enabled && (plan.enabled_changed || (request_if_active && plan.targets_changed)))
    {
        plan.request_measure = 1;
    }
    return plan;
}

static void reach_wallpaper_tone_commit_sync(reach_wallpaper_tone_service *service,
                                             const reach_wallpaper_tone_sync_plan &plan)
{
    if (!service->has_port)
    {
        return;
    }
    if (plan.targets_changed)
    {
        service->port.ops.set_targets(service->port.impl, plan.active_targets, plan.active_count);
    }
    if (plan.enabled_changed)
    {
        service->port.ops.set_enabled(service->port.impl, plan.enabled);
    }
    if (plan.request_measure)
    {
        service->port.ops.request_measure(service->port.impl, 0);
    }
}

static void reach_wallpaper_tone_luminance_on_worker(
    void *user, const reach_wallpaper_luminance_sample *samples, size_t count)
{
    reach_wallpaper_tone_service *service = static_cast<reach_wallpaper_tone_service *>(user);
    if (service == nullptr || samples == nullptr || count == 0)
    {
        return;
    }
    int32_t any_changed = 0;
    {
        std::lock_guard<std::mutex> lock(service->mutex);
        for (size_t index = 0; index < count; ++index)
        {
            reach_wallpaper_tone_target_state *target =
                reach_wallpaper_tone_find_target_locked(service, samples[index].target_id);
            if (target == nullptr)
            {
                continue;
            }
            reach_wallpaper_tone previous =
                reach_wallpaper_tone_resolve_target_locked(service, target->measured_tone);
            target->measured_tone = reach_wallpaper_tone_from_luminance(samples[index].luminance,
                                                                        target->measured_tone);
            reach_wallpaper_tone next =
                reach_wallpaper_tone_resolve_target_locked(service, target->measured_tone);
            if (previous != next)
            {
                any_changed = 1;
            }
        }
    }
    if (any_changed && service->notify != nullptr)
    {
        service->notify(service->notify_user);
    }
}

reach_result
reach_wallpaper_tone_service_create(reach_wallpaper_luminance_port port,
                                    reach_wallpaper_tone_notify_any_thread notify_any_thread,
                                    void *notify_user, reach_wallpaper_tone_service **out_service)
{
    REACH_ASSERT_UI_THREAD();
    if (out_service == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }
    *out_service = nullptr;
    reach_wallpaper_tone_service *service = new (std::nothrow) reach_wallpaper_tone_service();
    if (service == nullptr)
    {
        return REACH_ERROR;
    }
    service->port = port;
    service->has_port = REACH_PORT_PRESENT(service->port);
    service->notify = notify_any_thread;
    service->notify_user = notify_user;
    service->mode = REACH_WALLPAPER_TONE_MODE_DISABLED;
    service->suspend_mask = 0;
    service->measure_enabled = 0;
    service->next_target_id = 1;
    if (service->has_port)
    {
        service->port.ops.set_callback(service->port.impl, reach_wallpaper_tone_luminance_on_worker,
                                       service);
    }
    *out_service = service;
    return REACH_OK;
}

void reach_wallpaper_tone_service_destroy(reach_wallpaper_tone_service *service)
{
    REACH_ASSERT_UI_THREAD();
    if (service == nullptr)
    {
        return;
    }
    if (service->has_port)
    {
        service->port.ops.set_callback(service->port.impl, nullptr, nullptr);
        service->port.ops.destroy(service->port.impl);
    }
    delete service;
}

uint32_t reach_wallpaper_tone_service_register_target(reach_wallpaper_tone_service *service)
{
    REACH_ASSERT_UI_THREAD();
    if (service == nullptr)
    {
        return 0;
    }
    std::lock_guard<std::mutex> lock(service->mutex);
    if (service->targets.size() >= REACH_WALLPAPER_MAX_TARGETS)
    {
        return 0;
    }
    uint32_t id = service->next_target_id++;
    if (id == 0)
    {
        id = service->next_target_id++;
    }
    reach_wallpaper_tone_target_state state = {};
    state.id = id;
    state.measured_tone = REACH_WALLPAPER_TONE_UNSET;
    service->targets.push_back(state);
    return id;
}

void reach_wallpaper_tone_service_unregister_target(reach_wallpaper_tone_service *service,
                                                    uint32_t target_id)
{
    REACH_ASSERT_UI_THREAD();
    if (service == nullptr || target_id == 0)
    {
        return;
    }
    reach_wallpaper_tone_sync_plan plan = {};
    {
        std::lock_guard<std::mutex> lock(service->mutex);
        for (size_t index = service->targets.size(); index > 0; --index)
        {
            if (service->targets[index - 1].id == target_id)
            {
                service->targets.erase(service->targets.begin() +
                                       static_cast<ptrdiff_t>(index - 1));
                break;
            }
        }
        plan = reach_wallpaper_tone_prepare_sync_locked(service, 0);
    }
    reach_wallpaper_tone_commit_sync(service, plan);
}

void reach_wallpaper_tone_service_set_target_strip(reach_wallpaper_tone_service *service,
                                                   uint32_t target_id,
                                                   reach_wallpaper_strip strip_bounds)
{
    REACH_ASSERT_UI_THREAD();
    if (service == nullptr || target_id == 0)
    {
        return;
    }
    reach_wallpaper_tone_sync_plan plan = {};
    {
        std::lock_guard<std::mutex> lock(service->mutex);
        reach_wallpaper_tone_target_state *target =
            reach_wallpaper_tone_find_target_locked(service, target_id);
        if (target == nullptr || reach_wallpaper_strip_equal(target->strip, strip_bounds))
        {
            return;
        }
        target->strip = strip_bounds;
        plan = reach_wallpaper_tone_prepare_sync_locked(service, 1);
    }
    reach_wallpaper_tone_commit_sync(service, plan);
}

void reach_wallpaper_tone_service_set_target_hidden(reach_wallpaper_tone_service *service,
                                                    uint32_t target_id, int32_t hidden)
{
    REACH_ASSERT_UI_THREAD();
    if (service == nullptr || target_id == 0)
    {
        return;
    }
    int32_t resolved = hidden ? 1 : 0;
    reach_wallpaper_tone_sync_plan plan = {};
    {
        std::lock_guard<std::mutex> lock(service->mutex);
        reach_wallpaper_tone_target_state *target =
            reach_wallpaper_tone_find_target_locked(service, target_id);
        if (target == nullptr || target->hidden == resolved)
        {
            return;
        }
        target->hidden = resolved;
        plan = reach_wallpaper_tone_prepare_sync_locked(service, !resolved);
    }
    reach_wallpaper_tone_commit_sync(service, plan);
}

void reach_wallpaper_tone_service_set_mode(reach_wallpaper_tone_service *service,
                                           reach_wallpaper_tone_mode mode)
{
    REACH_ASSERT_UI_THREAD();
    if (service == nullptr)
    {
        return;
    }
    reach_wallpaper_tone_sync_plan plan = {};
    int32_t any_tone_changed = 0;
    {
        std::lock_guard<std::mutex> lock(service->mutex);
        if (service->mode == mode)
        {
            return;
        }
        std::vector<reach_wallpaper_tone> previous_tones;
        previous_tones.reserve(service->targets.size());
        for (const reach_wallpaper_tone_target_state &entry : service->targets)
        {
            previous_tones.push_back(
                reach_wallpaper_tone_resolve_target_locked(service, entry.measured_tone));
        }
        service->mode = mode;
        for (size_t index = 0; index < service->targets.size(); ++index)
        {
            reach_wallpaper_tone next = reach_wallpaper_tone_resolve_target_locked(
                service, service->targets[index].measured_tone);
            if (previous_tones[index] != next)
            {
                any_tone_changed = 1;
            }
        }
        plan = reach_wallpaper_tone_prepare_sync_locked(service, 0);
    }
    reach_wallpaper_tone_commit_sync(service, plan);
    if (any_tone_changed && service->notify != nullptr)
    {
        service->notify(service->notify_user);
    }
}

void reach_wallpaper_tone_service_set_suspended(reach_wallpaper_tone_service *service,
                                                uint32_t reason_mask, int32_t suspended)
{
    REACH_ASSERT_UI_THREAD();
    if (service == nullptr || reason_mask == 0)
    {
        return;
    }
    reach_wallpaper_tone_sync_plan plan = {};
    {
        std::lock_guard<std::mutex> lock(service->mutex);
        uint32_t next_mask = suspended ? (service->suspend_mask | reason_mask)
                                       : (service->suspend_mask & ~reason_mask);
        if (next_mask == service->suspend_mask)
        {
            return;
        }
        service->suspend_mask = next_mask;
        plan = reach_wallpaper_tone_prepare_sync_locked(service, 0);
    }
    reach_wallpaper_tone_commit_sync(service, plan);
}

void reach_wallpaper_tone_service_request_measure(reach_wallpaper_tone_service *service)
{
    REACH_ASSERT_UI_THREAD();
    if (service == nullptr)
    {
        return;
    }
    int32_t enabled = 0;
    {
        std::lock_guard<std::mutex> lock(service->mutex);
        enabled = service->measure_enabled;
    }
    if (enabled && service->has_port)
    {
        service->port.ops.request_measure(service->port.impl, 0);
    }
}

void reach_wallpaper_tone_service_notify_wallpaper_frame_any_thread(
    reach_wallpaper_tone_service *service, const reach_wallpaper_frame *frame)
{
    if (service == nullptr || frame == nullptr || !service->has_port)
    {
        return;
    }
    service->port.ops.on_wallpaper_frame_any_thread(service->port.impl, frame);
}

reach_wallpaper_tone reach_wallpaper_tone_service_tone(const reach_wallpaper_tone_service *service,
                                                       uint32_t target_id)
{
    REACH_ASSERT_UI_THREAD();
    if (service == nullptr)
    {
        return REACH_WALLPAPER_TONE_UNSET;
    }
    std::lock_guard<std::mutex> lock(service->mutex);
    const reach_wallpaper_tone_target_state *target =
        reach_wallpaper_tone_find_target_const_locked(service, target_id);
    reach_wallpaper_tone measured =
        target != nullptr ? target->measured_tone : REACH_WALLPAPER_TONE_UNSET;
    return reach_wallpaper_tone_resolve_target_locked(service, measured);
}

reach_wallpaper_tone
reach_wallpaper_tone_service_primary_tone(const reach_wallpaper_tone_service *service)
{
    REACH_ASSERT_UI_THREAD();
    if (service == nullptr)
    {
        return REACH_WALLPAPER_TONE_UNSET;
    }
    std::lock_guard<std::mutex> lock(service->mutex);
    reach_wallpaper_tone measured =
        !service->targets.empty() ? service->targets[0].measured_tone : REACH_WALLPAPER_TONE_UNSET;
    return reach_wallpaper_tone_resolve_target_locked(service, measured);
}
