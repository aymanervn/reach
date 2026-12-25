#include "reach/services/system_status.h"
#include "reach/support/util.h"

#include <condition_variable>
#include <mutex>
#include <new>
#include <thread>

typedef struct reach_system_status_worker
{
    std::thread thread;
    std::mutex mutex;
    std::condition_variable cv;
    int32_t thread_started = 0;
    int32_t stop = 0;
    int32_t pending = 0;
    int32_t in_flight = 0;
    uint32_t generation = 0;
    uint32_t pending_generation = 0;
    int32_t completed = 0;
    uint32_t completed_generation = 0;
} reach_system_status_worker;

typedef struct reach_system_status_session_target
{
    uint16_t session_instance_id[REACH_AUDIO_VOLUME_SESSION_KEY_CAPACITY];
    int32_t level_valid;
    float level;
    int32_t mute_valid;
    int32_t muted;
} reach_system_status_session_target;

typedef struct reach_system_status_audio_writes
{
    int32_t main_valid;
    float main_level;
    int32_t main_caller_muted;
    int32_t main_mute_valid;
    int32_t main_muted;
    int32_t key_pressed;
    float key_step;
    int32_t key_toggles_mute;
    int32_t input_valid;
    float input_level;
    int32_t input_mute_valid;
    int32_t input_muted;
    int32_t default_output_valid;
    uint16_t default_output_device_id[REACH_AUDIO_VOLUME_DEVICE_ID_CAPACITY];
    reach_system_status_session_target sessions[REACH_AUDIO_VOLUME_MAX_SESSIONS];
    size_t session_count;
} reach_system_status_audio_writes;

struct reach_system_status
{
    reach_audio_volume_port audio_volume;
    reach_system_controls_port system_controls;

    void (*notify)(void *user);
    void *notify_user;

    reach_system_status_worker audio;
    reach_system_status_audio_snapshot audio_snapshot = {};
    reach_system_status_audio_writes audio_writes = {};
    reach_audio_volume_state key_volume = {};
    int32_t key_volume_ready = 0;

    reach_system_status_worker system;
    uint32_t system_pending_change_flags = 0;
    int32_t brightness_target_valid = 0;
    float brightness_target = 0.0f;
    uint32_t brightness_target_generation = 0;
    reach_system_status_system_snapshot system_snapshot = {};
    int32_t power_changed = 0;
};

static int32_t
reach_system_status_audio_writes_pending(const reach_system_status_audio_writes *writes)
{
    return writes->main_valid || writes->main_mute_valid || writes->key_pressed ||
           writes->input_valid || writes->input_mute_valid || writes->default_output_valid ||
           writes->session_count != 0;
}

static void reach_system_status_supersede_audio_snapshot(reach_system_status *service)
{
    reach_system_status_worker *worker = &service->audio;
    ++worker->generation;
    if (worker->pending || worker->in_flight || worker->completed)
    {
        worker->pending_generation = worker->generation;
        worker->pending = 1;
    }
}

static void reach_system_status_apply_audio_writes(reach_system_status *service,
                                                   const reach_system_status_audio_writes *writes)
{
    const reach_audio_volume_port *port = &service->audio_volume;
    if (writes->main_valid)
    {
        int32_t muted = writes->main_caller_muted;
        if (port->get_state != nullptr)
        {
            reach_audio_volume_state state = {};
            if (port->get_state(port->userdata, &state) == REACH_OK)
            {
                muted = state.muted ? 1 : 0;
            }
        }
        if (muted && port->set_muted != nullptr)
        {
            (void)port->set_muted(port->userdata, 0);
        }
        if (port->set_level != nullptr)
        {
            (void)port->set_level(port->userdata, writes->main_level);
        }
    }
    if (writes->main_mute_valid && port->set_muted != nullptr)
    {
        (void)port->set_muted(port->userdata, writes->main_muted);
    }
    if (writes->input_valid && port->set_input_level != nullptr)
    {
        (void)port->set_input_level(port->userdata, writes->input_level);
    }
    if (writes->input_mute_valid && port->set_input_muted != nullptr)
    {
        (void)port->set_input_muted(port->userdata, writes->input_muted);
    }
    if (writes->default_output_valid && port->set_default_output_device != nullptr)
    {
        (void)port->set_default_output_device(port->userdata, writes->default_output_device_id);
    }
    for (size_t index = 0; index < writes->session_count; ++index)
    {
        if (writes->sessions[index].level_valid && port->set_session_level != nullptr)
        {
            (void)port->set_session_level(port->userdata,
                                          writes->sessions[index].session_instance_id,
                                          writes->sessions[index].level);
        }
        if (writes->sessions[index].mute_valid && port->set_session_muted != nullptr)
        {
            (void)port->set_session_muted(port->userdata,
                                          writes->sessions[index].session_instance_id,
                                          writes->sessions[index].muted);
        }
    }
}

static int32_t reach_system_status_apply_volume_keys(reach_system_status *service,
                                                     const reach_system_status_audio_writes *writes)
{
    const reach_audio_volume_port *port = &service->audio_volume;
    reach_audio_volume_state state = {};
    if (port->get_state == nullptr || port->get_state(port->userdata, &state) != REACH_OK)
    {
        return 0;
    }
    state.level = reach_clamp01(state.level + writes->key_step);
    if (writes->key_step != 0.0f && port->set_level(port->userdata, state.level) != REACH_OK)
    {
        return 0;
    }
    if (writes->key_toggles_mute)
    {
        state.muted = state.muted ? 0 : 1;
        if (port->set_muted(port->userdata, state.muted) != REACH_OK)
        {
            return 0;
        }
    }

    std::lock_guard<std::mutex> lock(service->audio.mutex);
    service->key_volume = state;
    service->key_volume_ready = 1;
    return 1;
}

static void reach_system_status_audio_thread_main(reach_system_status *service)
{
    reach_system_status_worker *worker = &service->audio;
    for (;;)
    {
        uint32_t generation = 0;
        int32_t refresh = 0;
        reach_system_status_audio_writes writes = {};
        {
            std::unique_lock<std::mutex> lock(worker->mutex);
            worker->cv.wait(lock,
                            [service, worker]()
                            {
                                return worker->stop || worker->pending ||
                                       reach_system_status_audio_writes_pending(
                                           &service->audio_writes);
                            });
            if (worker->stop)
            {
                return;
            }
            writes = service->audio_writes;
            service->audio_writes = {};
            refresh = worker->pending;
            if (refresh)
            {
                generation = worker->pending_generation;
                worker->pending = 0;
                worker->in_flight = 1;
            }
        }

        reach_system_status_apply_audio_writes(service, &writes);
        if (writes.key_pressed && reach_system_status_apply_volume_keys(service, &writes) &&
            service->notify != nullptr)
        {
            service->notify(service->notify_user);
        }
        if (!refresh)
        {
            continue;
        }

        reach_system_status_audio_snapshot snapshot = {};

        if (service->audio_volume.get_state != nullptr &&
            service->audio_volume.get_state(service->audio_volume.userdata, &snapshot.state) ==
                REACH_OK)
        {
            snapshot.state.level = reach_clamp01(snapshot.state.level);
            snapshot.state.muted = snapshot.state.muted ? 1 : 0;
            snapshot.state_valid = 1;
        }

        if (service->audio_volume.get_input_state != nullptr &&
            service->audio_volume.get_input_state(service->audio_volume.userdata,
                                                  &snapshot.input) == REACH_OK)
        {
            snapshot.input.level = reach_clamp01(snapshot.input.level);
            snapshot.input.muted = snapshot.input.muted ? 1 : 0;
            snapshot.input_valid = 1;
        }

        if (service->audio_volume.list_sessions != nullptr &&
            service->audio_volume.list_sessions(service->audio_volume.userdata,
                                                &snapshot.sessions) == REACH_OK)
        {
            snapshot.sessions_valid = 1;
        }

        if (service->audio_volume.list_output_devices != nullptr &&
            service->audio_volume.list_output_devices(service->audio_volume.userdata,
                                                      &snapshot.output_devices) == REACH_OK)
        {
            snapshot.output_devices_valid = 1;
        }

        {
            std::lock_guard<std::mutex> lock(worker->mutex);
            service->audio_snapshot = snapshot;
            worker->completed_generation = generation;
            worker->completed = 1;
            worker->in_flight = 0;
        }

        if (service->notify != nullptr)
        {
            service->notify(service->notify_user);
        }
    }
}

static void reach_system_status_system_thread_main(reach_system_status *service)
{
    reach_system_status_worker *worker = &service->system;
    for (;;)
    {
        uint32_t generation = 0;
        uint32_t change_flags = 0;
        int32_t brightness_target_valid = 0;
        float brightness_target = 0.0f;
        uint32_t brightness_target_generation = 0;
        reach_system_status_system_snapshot snapshot = {};
        {
            std::unique_lock<std::mutex> lock(worker->mutex);
            worker->cv.wait(lock, [worker]() { return worker->stop || worker->pending; });
            if (worker->stop)
            {
                return;
            }
            generation = worker->pending_generation;
            change_flags = service->system_pending_change_flags;
            worker->pending = 0;
            service->system_pending_change_flags = 0;
            worker->in_flight = 1;
            brightness_target_valid = service->brightness_target_valid;
            brightness_target = service->brightness_target;
            brightness_target_generation = service->brightness_target_generation;
            snapshot = service->system_snapshot;
        }

        snapshot.change_flags |= change_flags;

        if ((change_flags & REACH_SYSTEM_CONTROLS_CHANGE_NETWORK) != 0 &&
            service->system_controls.get_network_state != nullptr)
        {
            reach_network_state network = {};
            if (service->system_controls.get_network_state(service->system_controls.userdata,
                                                           &network) == REACH_OK)
            {
                snapshot.network = network;
                snapshot.network_valid = 1;
            }
        }

        if ((change_flags & REACH_SYSTEM_CONTROLS_CHANGE_BLUETOOTH) != 0 &&
            service->system_controls.get_bluetooth_state != nullptr)
        {
            reach_bluetooth_state bluetooth = {};
            if (service->system_controls.get_bluetooth_state(service->system_controls.userdata,
                                                             &bluetooth) == REACH_OK)
            {
                snapshot.bluetooth = bluetooth;
                snapshot.bluetooth_valid = 1;
            }
        }

        if (brightness_target_valid)
        {
            if (service->system_controls.set_brightness_level != nullptr &&
                service->system_controls.set_brightness_level(service->system_controls.userdata,
                                                              brightness_target) == REACH_OK)
            {
                snapshot.brightness.available = 1;
                snapshot.brightness.level = brightness_target;
                snapshot.brightness_valid = 1;
            }
        }
        else if ((change_flags & REACH_SYSTEM_CONTROLS_CHANGE_BRIGHTNESS) != 0 &&
                 service->system_controls.get_brightness_state != nullptr)
        {
            reach_brightness_state brightness = {};
            if (service->system_controls.get_brightness_state(service->system_controls.userdata,
                                                              &brightness) == REACH_OK)
            {
                snapshot.brightness = brightness;
                snapshot.brightness_valid = 1;
            }
        }

        {
            std::lock_guard<std::mutex> lock(worker->mutex);
            snapshot.power = service->system_snapshot.power;
            snapshot.power_valid = service->system_snapshot.power_valid;
            snapshot.change_flags |= service->system_snapshot.change_flags;
            service->system_snapshot = snapshot;
            if (service->brightness_target_valid &&
                service->brightness_target_generation == brightness_target_generation)
            {
                service->brightness_target_valid = 0;
            }
            worker->completed_generation = generation;
            worker->completed = 1;
            worker->in_flight = 0;
        }

        if (service->notify != nullptr)
        {
            service->notify(service->notify_user);
        }
    }
}

static void reach_system_status_refresh_power(reach_system_status *service, int32_t publish)
{
    reach_power_state power = {};
    int32_t valid = service->system_controls.get_power_state != nullptr &&
                    service->system_controls.get_power_state(service->system_controls.userdata,
                                                             &power) == REACH_OK;
    {
        std::lock_guard<std::mutex> lock(service->system.mutex);
        if (valid)
        {
            service->system_snapshot.power = power;
            service->system_snapshot.power_valid = 1;
        }
        if (publish)
        {
            service->system_snapshot.change_flags |= REACH_SYSTEM_CONTROLS_CHANGE_POWER;
            service->power_changed = 1;
        }
    }
    if (publish && service->notify != nullptr)
    {
        service->notify(service->notify_user);
    }
}

reach_result reach_system_status_create(reach_audio_volume_port audio_volume,
                                        reach_system_controls_port system_controls,
                                        void (*notify_any_thread)(void *user), void *notify_user,
                                        reach_system_status **out_service)
{
    REACH_ASSERT_UI_THREAD();
    if (out_service == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }
    reach_system_status *service = new (std::nothrow) reach_system_status();
    if (service == nullptr)
    {
        return REACH_ERROR;
    }
    service->audio_volume = audio_volume;
    service->system_controls = system_controls;
    service->notify = notify_any_thread;
    service->notify_user = notify_user;
    reach_system_status_refresh_power(service, 0);
    *out_service = service;
    return REACH_OK;
}

static void reach_system_status_stop_worker(reach_system_status_worker *worker)
{
    if (!worker->thread_started)
    {
        return;
    }

    {
        std::lock_guard<std::mutex> lock(worker->mutex);
        worker->stop = 1;
        worker->pending = 0;
    }
    worker->cv.notify_one();

    if (worker->thread.joinable())
    {
        worker->thread.join();
    }

    worker->thread_started = 0;
    worker->stop = 0;
    worker->pending = 0;
    worker->in_flight = 0;
    worker->completed = 0;
}

void reach_system_status_stop(reach_system_status *service)
{
    REACH_ASSERT_UI_THREAD();
    if (service == nullptr)
    {
        return;
    }
    reach_system_status_stop_worker(&service->audio);
    reach_system_status_stop_worker(&service->system);
    service->audio_writes = {};
    service->key_volume_ready = 0;
    service->system_pending_change_flags = 0;
    service->brightness_target_valid = 0;
    service->brightness_target = 0.0f;
    service->brightness_target_generation = 0;
}

void reach_system_status_destroy(reach_system_status *service)
{
    REACH_ASSERT_UI_THREAD();
    if (service == nullptr)
    {
        return;
    }
    reach_system_status_stop(service);
    delete service;
}

static reach_result reach_system_status_start_worker(reach_system_status *service,
                                                     reach_system_status_worker *worker,
                                                     void (*thread_main)(reach_system_status *))
{
    if (worker->thread_started)
    {
        return REACH_OK;
    }
    worker->stop = 0;
    try
    {
        worker->thread = std::thread(thread_main, service);
    }
    catch (...)
    {
        return REACH_ERROR;
    }
    worker->thread_started = 1;
    return REACH_OK;
}

void reach_system_status_refresh_audio(reach_system_status *service)
{
    REACH_ASSERT_UI_THREAD();
    if (service == nullptr ||
        reach_system_status_start_worker(service, &service->audio,
                                         reach_system_status_audio_thread_main) != REACH_OK)
    {
        return;
    }

    {
        std::lock_guard<std::mutex> lock(service->audio.mutex);
        ++service->audio.generation;
        service->audio.pending_generation = service->audio.generation;
        service->audio.pending = 1;
    }
    service->audio.cv.notify_one();
}

void reach_system_status_refresh_system(reach_system_status *service, uint32_t change_flags)
{
    REACH_ASSERT_UI_THREAD();
    if (service == nullptr)
    {
        return;
    }
    change_flags = change_flags != 0 ? change_flags : (uint32_t)REACH_SYSTEM_CONTROLS_CHANGE_ALL;
    if ((change_flags & REACH_SYSTEM_CONTROLS_CHANGE_POWER) != 0)
    {
        reach_system_status_refresh_power(service, 1);
        change_flags &= ~REACH_SYSTEM_CONTROLS_CHANGE_POWER;
    }
    if (change_flags == 0 ||
        reach_system_status_start_worker(service, &service->system,
                                         reach_system_status_system_thread_main) != REACH_OK)
    {
        return;
    }

    {
        std::lock_guard<std::mutex> lock(service->system.mutex);
        ++service->system.generation;
        service->system.pending_generation = service->system.generation;
        service->system_pending_change_flags |= change_flags;
        service->system.pending = 1;
    }
    service->system.cv.notify_one();
}

int32_t reach_system_status_take_audio(reach_system_status *service,
                                       reach_system_status_audio_snapshot *out_snapshot)
{
    REACH_ASSERT_UI_THREAD();
    if (service == nullptr || out_snapshot == nullptr)
    {
        return 0;
    }

    std::lock_guard<std::mutex> lock(service->audio.mutex);
    if (!service->audio.completed)
    {
        return 0;
    }
    service->audio.completed = 0;
    if (service->audio.completed_generation != service->audio.generation)
    {
        return 0;
    }
    *out_snapshot = service->audio_snapshot;
    return 1;
}

int32_t reach_system_status_take_system(reach_system_status *service,
                                        reach_system_status_system_snapshot *out_snapshot)
{
    REACH_ASSERT_UI_THREAD();
    if (service == nullptr || out_snapshot == nullptr)
    {
        return 0;
    }

    std::lock_guard<std::mutex> lock(service->system.mutex);
    if (service->power_changed)
    {
        service->power_changed = 0;
        if (service->system.completed_generation == service->system.generation)
        {
            service->system.completed = 0;
        }
        *out_snapshot = service->system_snapshot;
        service->system_snapshot.change_flags = 0;
        return 1;
    }
    if (!service->system.completed)
    {
        return 0;
    }
    service->system.completed = 0;
    if (service->system.completed_generation != service->system.generation)
    {
        return 0;
    }
    *out_snapshot = service->system_snapshot;
    service->system_snapshot.change_flags = 0;
    return 1;
}

void reach_system_status_read_audio(const reach_system_status *service,
                                    reach_system_status_audio_snapshot *out_snapshot)
{
    REACH_ASSERT_UI_THREAD();
    if (out_snapshot == nullptr)
    {
        return;
    }
    *out_snapshot = {};
    if (service == nullptr)
    {
        return;
    }

    reach_system_status *mutable_service = const_cast<reach_system_status *>(service);
    std::lock_guard<std::mutex> lock(mutable_service->audio.mutex);
    *out_snapshot = mutable_service->audio_snapshot;
}

void reach_system_status_read_system(const reach_system_status *service,
                                     reach_system_status_system_snapshot *out_snapshot)
{
    REACH_ASSERT_UI_THREAD();
    if (out_snapshot == nullptr)
    {
        return;
    }
    *out_snapshot = {};
    if (service == nullptr)
    {
        return;
    }

    reach_system_status *mutable_service = const_cast<reach_system_status *>(service);
    std::lock_guard<std::mutex> lock(mutable_service->system.mutex);
    *out_snapshot = mutable_service->system_snapshot;
}

static int32_t reach_system_status_worker_pending(const reach_system_status_worker *worker)
{
    reach_system_status_worker *mutable_worker = const_cast<reach_system_status_worker *>(worker);
    std::lock_guard<std::mutex> lock(mutable_worker->mutex);
    return mutable_worker->pending || mutable_worker->in_flight || mutable_worker->completed;
}

int32_t reach_system_status_audio_pending(const reach_system_status *service)
{
    REACH_ASSERT_UI_THREAD();
    return service != nullptr && reach_system_status_worker_pending(&service->audio);
}

int32_t reach_system_status_system_pending(const reach_system_status *service)
{
    REACH_ASSERT_UI_THREAD();
    if (service == nullptr)
    {
        return 0;
    }
    auto *mutable_service = const_cast<reach_system_status *>(service);
    std::lock_guard<std::mutex> lock(mutable_service->system.mutex);
    return service->system.pending || service->system.in_flight || service->system.completed ||
           service->power_changed;
}

reach_result reach_system_status_set_main_volume(reach_system_status *service, float level,
                                                 int32_t *in_out_muted)
{
    REACH_ASSERT_UI_THREAD();
    if (service == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }

    if (service->audio_volume.set_level == nullptr && service->audio_volume.set_muted == nullptr)
    {
        return REACH_NOT_IMPLEMENTED;
    }
    if (reach_system_status_start_worker(service, &service->audio,
                                         reach_system_status_audio_thread_main) != REACH_OK)
    {
        return REACH_ERROR;
    }

    {
        std::lock_guard<std::mutex> lock(service->audio.mutex);
        service->audio_writes.main_valid = 1;
        service->audio_writes.main_level = reach_clamp01(level);
        service->audio_writes.main_caller_muted = in_out_muted != nullptr && *in_out_muted ? 1 : 0;
        service->audio_writes.main_mute_valid = 0;
        reach_system_status_supersede_audio_snapshot(service);
    }
    service->audio.cv.notify_one();

    if (in_out_muted != nullptr && service->audio_volume.set_muted != nullptr)
    {
        *in_out_muted = 0;
    }
    return service->audio_volume.set_level != nullptr ? REACH_OK : REACH_NOT_IMPLEMENTED;
}

static reach_result reach_system_status_press_volume_key(reach_system_status *service, float step,
                                                         int32_t toggles_mute)
{
    if (reach_system_status_start_worker(service, &service->audio,
                                         reach_system_status_audio_thread_main) != REACH_OK)
    {
        return REACH_ERROR;
    }

    {
        std::lock_guard<std::mutex> lock(service->audio.mutex);
        service->audio_writes.key_pressed = 1;
        service->audio_writes.key_step += step;
        service->audio_writes.key_toggles_mute ^= toggles_mute;
        reach_system_status_supersede_audio_snapshot(service);
    }
    service->audio.cv.notify_one();
    return REACH_OK;
}

reach_result reach_system_status_step_main_volume(reach_system_status *service, float step)
{
    REACH_ASSERT_UI_THREAD();
    if (service == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }
    return service->audio_volume.set_level != nullptr
               ? reach_system_status_press_volume_key(service, step, 0)
               : REACH_NOT_IMPLEMENTED;
}

reach_result reach_system_status_toggle_main_muted(reach_system_status *service)
{
    REACH_ASSERT_UI_THREAD();
    if (service == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }
    return service->audio_volume.set_muted != nullptr
               ? reach_system_status_press_volume_key(service, 0.0f, 1)
               : REACH_NOT_IMPLEMENTED;
}

int32_t reach_system_status_take_key_volume(reach_system_status *service,
                                            reach_audio_volume_state *out_state)
{
    REACH_ASSERT_UI_THREAD();
    if (service == nullptr || out_state == nullptr)
    {
        return 0;
    }
    std::lock_guard<std::mutex> lock(service->audio.mutex);
    if (!service->key_volume_ready)
    {
        return 0;
    }
    *out_state = service->key_volume;
    service->key_volume_ready = 0;
    return 1;
}

reach_result reach_system_status_set_session_volume(reach_system_status *service,
                                                    const uint16_t *session_instance_id,
                                                    float level)
{
    REACH_ASSERT_UI_THREAD();
    if (service == nullptr || session_instance_id == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }
    if (service->audio_volume.set_session_level == nullptr)
    {
        return REACH_NOT_IMPLEMENTED;
    }
    if (reach_system_status_start_worker(service, &service->audio,
                                         reach_system_status_audio_thread_main) != REACH_OK)
    {
        return REACH_ERROR;
    }

    {
        std::lock_guard<std::mutex> lock(service->audio.mutex);
        reach_system_status_audio_writes *writes = &service->audio_writes;
        size_t slot = 0;
        while (slot < writes->session_count &&
               !reach_utf16_equal(writes->sessions[slot].session_instance_id, session_instance_id))
        {
            ++slot;
        }
        if (slot == writes->session_count)
        {
            if (writes->session_count < REACH_AUDIO_VOLUME_MAX_SESSIONS)
            {
                ++writes->session_count;
            }
            else
            {
                slot = REACH_AUDIO_VOLUME_MAX_SESSIONS - 1;
            }
            (void)reach_copy_utf16(writes->sessions[slot].session_instance_id,
                                   REACH_AUDIO_VOLUME_SESSION_KEY_CAPACITY, session_instance_id);
        }
        writes->sessions[slot].level_valid = 1;
        writes->sessions[slot].level = reach_clamp01(level);
        reach_system_status_supersede_audio_snapshot(service);
    }
    service->audio.cv.notify_one();
    return REACH_OK;
}

reach_result reach_system_status_set_main_muted(reach_system_status *service, int32_t muted)
{
    REACH_ASSERT_UI_THREAD();
    if (service == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }
    if (service->audio_volume.set_muted == nullptr)
    {
        return REACH_NOT_IMPLEMENTED;
    }
    if (reach_system_status_start_worker(service, &service->audio,
                                         reach_system_status_audio_thread_main) != REACH_OK)
    {
        return REACH_ERROR;
    }

    {
        std::lock_guard<std::mutex> lock(service->audio.mutex);
        service->audio_writes.main_mute_valid = 1;
        service->audio_writes.main_muted = muted ? 1 : 0;
        reach_system_status_supersede_audio_snapshot(service);
    }
    service->audio.cv.notify_one();
    return REACH_OK;
}

reach_result reach_system_status_set_session_muted(reach_system_status *service,
                                                   const uint16_t *session_instance_id,
                                                   int32_t muted)
{
    REACH_ASSERT_UI_THREAD();
    if (service == nullptr || session_instance_id == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }
    if (service->audio_volume.set_session_muted == nullptr)
    {
        return REACH_NOT_IMPLEMENTED;
    }
    if (reach_system_status_start_worker(service, &service->audio,
                                         reach_system_status_audio_thread_main) != REACH_OK)
    {
        return REACH_ERROR;
    }

    {
        std::lock_guard<std::mutex> lock(service->audio.mutex);
        reach_system_status_audio_writes *writes = &service->audio_writes;
        size_t slot = 0;
        while (slot < writes->session_count &&
               !reach_utf16_equal(writes->sessions[slot].session_instance_id, session_instance_id))
        {
            ++slot;
        }
        if (slot == writes->session_count)
        {
            if (writes->session_count < REACH_AUDIO_VOLUME_MAX_SESSIONS)
            {
                ++writes->session_count;
            }
            else
            {
                slot = REACH_AUDIO_VOLUME_MAX_SESSIONS - 1;
            }
            writes->sessions[slot] = {};
            (void)reach_copy_utf16(writes->sessions[slot].session_instance_id,
                                   REACH_AUDIO_VOLUME_SESSION_KEY_CAPACITY, session_instance_id);
        }
        writes->sessions[slot].mute_valid = 1;
        writes->sessions[slot].muted = muted ? 1 : 0;
        reach_system_status_supersede_audio_snapshot(service);
    }
    service->audio.cv.notify_one();
    return REACH_OK;
}

reach_result reach_system_status_set_input_volume(reach_system_status *service, float level)
{
    REACH_ASSERT_UI_THREAD();
    if (service == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }
    if (service->audio_volume.set_input_level == nullptr)
    {
        return REACH_NOT_IMPLEMENTED;
    }
    if (reach_system_status_start_worker(service, &service->audio,
                                         reach_system_status_audio_thread_main) != REACH_OK)
    {
        return REACH_ERROR;
    }

    {
        std::lock_guard<std::mutex> lock(service->audio.mutex);
        service->audio_writes.input_valid = 1;
        service->audio_writes.input_level = reach_clamp01(level);
        reach_system_status_supersede_audio_snapshot(service);
    }
    service->audio.cv.notify_one();
    return REACH_OK;
}

reach_result reach_system_status_set_input_muted(reach_system_status *service, int32_t muted)
{
    REACH_ASSERT_UI_THREAD();
    if (service == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }
    if (service->audio_volume.set_input_muted == nullptr)
    {
        return REACH_NOT_IMPLEMENTED;
    }
    if (reach_system_status_start_worker(service, &service->audio,
                                         reach_system_status_audio_thread_main) != REACH_OK)
    {
        return REACH_ERROR;
    }

    {
        std::lock_guard<std::mutex> lock(service->audio.mutex);
        service->audio_writes.input_mute_valid = 1;
        service->audio_writes.input_muted = muted ? 1 : 0;
        reach_system_status_supersede_audio_snapshot(service);
    }
    service->audio.cv.notify_one();
    return REACH_OK;
}

reach_result reach_system_status_set_default_output_device(reach_system_status *service,
                                                           const uint16_t *device_id)
{
    REACH_ASSERT_UI_THREAD();
    if (service == nullptr || device_id == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }
    if (service->audio_volume.set_default_output_device == nullptr)
    {
        return REACH_NOT_IMPLEMENTED;
    }
    if (reach_system_status_start_worker(service, &service->audio,
                                         reach_system_status_audio_thread_main) != REACH_OK)
    {
        return REACH_ERROR;
    }

    {
        std::lock_guard<std::mutex> lock(service->audio.mutex);
        service->audio_writes.default_output_valid = 1;
        (void)reach_copy_utf16(service->audio_writes.default_output_device_id,
                               REACH_AUDIO_VOLUME_DEVICE_ID_CAPACITY, device_id);
        reach_system_status_supersede_audio_snapshot(service);
    }
    service->audio.cv.notify_one();
    return REACH_OK;
}

reach_result reach_system_status_observed_brightness_any_thread(const reach_system_status *service,
                                                                reach_brightness_state *out_state)
{
    if (out_state != nullptr)
    {
        *out_state = {};
    }
    if (service == nullptr || out_state == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }
    if (service->system_controls.get_observed_brightness_any_thread == nullptr)
    {
        return REACH_NOT_IMPLEMENTED;
    }
    return service->system_controls.get_observed_brightness_any_thread(
        service->system_controls.userdata, out_state);
}

reach_result reach_system_status_set_brightness(reach_system_status *service, float level)
{
    REACH_ASSERT_UI_THREAD();
    if (service == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }
    if (service->system_controls.set_brightness_level == nullptr)
    {
        return REACH_NOT_IMPLEMENTED;
    }
    if (reach_system_status_start_worker(service, &service->system,
                                         reach_system_status_system_thread_main) != REACH_OK)
    {
        return REACH_ERROR;
    }

    {
        std::lock_guard<std::mutex> lock(service->system.mutex);
        ++service->system.generation;
        service->system.pending_generation = service->system.generation;
        service->brightness_target_valid = 1;
        service->brightness_target = reach_clamp01(level);
        service->brightness_target_generation = service->system.generation;
        service->system_pending_change_flags |= REACH_SYSTEM_CONTROLS_CHANGE_BRIGHTNESS;
        service->system.pending = 1;
    }
    service->system.cv.notify_one();
    return REACH_OK;
}

reach_system_status_bluetooth_outcome
reach_system_status_set_bluetooth_enabled(reach_system_status *service, int32_t enabled)
{
    REACH_ASSERT_UI_THREAD();
    if (service == nullptr)
    {
        return REACH_SYSTEM_STATUS_BLUETOOTH_UNSUPPORTED;
    }

    enabled = enabled ? 1 : 0;

    if (service->system_controls.request_bluetooth_enabled != nullptr)
    {
        return service->system_controls.request_bluetooth_enabled(service->system_controls.userdata,
                                                                  enabled) == REACH_OK
                   ? REACH_SYSTEM_STATUS_BLUETOOTH_PENDING
                   : REACH_SYSTEM_STATUS_BLUETOOTH_REJECTED;
    }

    if (service->system_controls.set_bluetooth_enabled != nullptr)
    {
        (void)service->system_controls.set_bluetooth_enabled(service->system_controls.userdata,
                                                             enabled);
        return REACH_SYSTEM_STATUS_BLUETOOTH_APPLIED;
    }

    return REACH_SYSTEM_STATUS_BLUETOOTH_UNSUPPORTED;
}

reach_result reach_system_status_set_battery_saver_enabled(reach_system_status *service,
                                                           int32_t enabled)
{
    REACH_ASSERT_UI_THREAD();
    if (service == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }
    if (service->system_controls.set_battery_saver_enabled == nullptr)
    {
        return REACH_NOT_IMPLEMENTED;
    }
    reach_result result = service->system_controls.set_battery_saver_enabled(
        service->system_controls.userdata, enabled ? 1 : 0);
    if (result == REACH_OK)
    {
        reach_system_status_refresh_system(service, REACH_SYSTEM_CONTROLS_CHANGE_POWER);
    }
    return result;
}

reach_result reach_system_status_open_project_menu(reach_system_status *service)
{
    REACH_ASSERT_UI_THREAD();
    if (service == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }
    if (service->system_controls.open_project_menu == nullptr)
    {
        return REACH_NOT_IMPLEMENTED;
    }
    return service->system_controls.open_project_menu(service->system_controls.userdata);
}
