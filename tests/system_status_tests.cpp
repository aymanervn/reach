#include "reach/services/system_status.h"

#include <chrono>
#include <atomic>
#include <stdio.h>
#include <thread>

static int failures;

static void expect_true(int condition, const char *message)
{
    if (!condition)
    {
        ++failures;
        printf("FAIL: %s\n", message);
    }
}

typedef struct fake_audio
{
    reach_audio_volume_state state;
    int32_t get_state_supported;
    float last_level;
    int32_t set_level_calls;
    int32_t set_muted_calls;
    int32_t set_muted_fails;
} fake_audio;

static fake_audio audio;
static std::atomic<int32_t> audio_levels_applied;

static int32_t wait_for_audio_levels(int32_t count)
{
    for (int attempt = 0; attempt < 400; ++attempt)
    {
        if (audio_levels_applied.load() >= count)
        {
            return 1;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    return 0;
}

static reach_result fake_get_state(void *userdata, reach_audio_volume_state *out_state)
{
    (void)userdata;
    if (!audio.get_state_supported)
    {
        return REACH_NOT_IMPLEMENTED;
    }
    *out_state = audio.state;
    return REACH_OK;
}

static reach_result fake_set_level(void *userdata, float level)
{
    (void)userdata;
    audio.last_level = level;
    ++audio.set_level_calls;
    audio_levels_applied.fetch_add(1);
    return REACH_OK;
}

static reach_result fake_set_muted(void *userdata, int32_t muted)
{
    (void)userdata;
    ++audio.set_muted_calls;
    if (audio.set_muted_fails)
    {
        return REACH_ERROR;
    }
    audio.state.muted = muted ? 1 : 0;
    return REACH_OK;
}

typedef struct fake_controls
{
    int32_t request_calls;
    int32_t request_fails;
    int32_t set_calls;
    int32_t network_reads;
    int32_t bluetooth_reads;
    int32_t power_reads;
    int32_t brightness_reads;
    int32_t brightness_sets;
    int32_t bluetooth_fails;
    int32_t bluetooth_enabled;
    int32_t battery_percent;
    int32_t battery_saver_on;
    int32_t power_fails;
    float brightness_level;
    std::thread::id brightness_set_thread;
} fake_controls;

static fake_controls controls;
static std::atomic<int32_t> bluetooth_blocked;
static std::atomic<int32_t> bluetooth_entered;

static reach_result fake_request_bluetooth(void *userdata, int32_t enabled)
{
    (void)userdata;
    (void)enabled;
    ++controls.request_calls;
    return controls.request_fails ? REACH_ERROR : REACH_OK;
}

static reach_result fake_set_bluetooth(void *userdata, int32_t enabled)
{
    (void)userdata;
    (void)enabled;
    ++controls.set_calls;
    return REACH_OK;
}

static reach_result fake_get_network(void *userdata, reach_network_state *out_state)
{
    (void)userdata;
    ++controls.network_reads;
    *out_state = {};
    out_state->kind = REACH_NETWORK_KIND_WIFI;
    out_state->connected = 1;
    return REACH_OK;
}

static reach_result fake_get_bluetooth(void *userdata, reach_bluetooth_state *out_state)
{
    (void)userdata;
    ++controls.bluetooth_reads;
    bluetooth_entered.store(1);
    while (bluetooth_blocked.load())
    {
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    if (controls.bluetooth_fails)
    {
        return REACH_ERROR;
    }
    *out_state = {};
    out_state->available = 1;
    out_state->enabled = controls.bluetooth_enabled;
    return REACH_OK;
}

static reach_result fake_get_power(void *userdata, reach_power_state *out_state)
{
    (void)userdata;
    ++controls.power_reads;
    if (controls.power_fails)
    {
        return REACH_ERROR;
    }
    *out_state = {};
    out_state->has_battery = 1;
    out_state->battery_percent = controls.battery_percent;
    out_state->battery_saver_on = controls.battery_saver_on;
    return REACH_OK;
}

static reach_result fake_get_brightness(void *userdata, reach_brightness_state *out_state)
{
    (void)userdata;
    ++controls.brightness_reads;
    *out_state = {};
    out_state->available = 1;
    out_state->level = controls.brightness_level;
    return REACH_OK;
}

static reach_result fake_set_brightness(void *userdata, float level)
{
    (void)userdata;
    ++controls.brightness_sets;
    controls.brightness_level = level;
    controls.brightness_set_thread = std::this_thread::get_id();
    return REACH_OK;
}

static reach_system_controls_port readable_controls_port(void)
{
    reach_system_controls_port port = {};
    port.get_network_state = fake_get_network;
    port.get_bluetooth_state = fake_get_bluetooth;
    port.get_power_state = fake_get_power;
    port.get_brightness_state = fake_get_brightness;
    port.set_brightness_level = fake_set_brightness;
    return port;
}

static int32_t wait_for_system_snapshot(reach_system_status *service,
                                        reach_system_status_system_snapshot *out_snapshot)
{
    for (int attempt = 0; attempt < 400; ++attempt)
    {
        if (reach_system_status_take_system(service, out_snapshot) &&
            !reach_system_status_system_pending(service))
        {
            return 1;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    return 0;
}

static reach_system_status *make_service(reach_audio_volume_port audio_port,
                                         reach_system_controls_port controls_port)
{
    audio = {};
    audio_levels_applied.store(0);
    controls = {};
    controls.brightness_level = 0.5f;
    audio.get_state_supported = 1;
    reach_system_status *service = nullptr;
    if (reach_system_status_create(audio_port, controls_port, nullptr, nullptr, &service) !=
        REACH_OK)
    {
        return nullptr;
    }
    return service;
}

static reach_audio_volume_port full_audio_port(void)
{
    reach_audio_volume_port port = {};
    port.get_state = fake_get_state;
    port.set_level = fake_set_level;
    port.set_muted = fake_set_muted;
    return port;
}

static void test_set_main_volume_unmutes_first(void)
{
    reach_system_status *service = make_service(full_audio_port(), {});
    expect_true(service != nullptr, "service is created");
    audio.state.muted = 1;

    int32_t muted = 0;
    expect_true(reach_system_status_set_main_volume(service, 0.4f, &muted) == REACH_OK,
                "set_main_volume succeeds");
    expect_true(muted == 0, "the reported mute state predicts the unmute");
    expect_true(wait_for_audio_levels(1), "the level is applied on the audio worker");
    expect_true(audio.set_muted_calls == 1, "a muted output is unmuted before the level is set");
    expect_true(audio.set_level_calls == 1 && audio.last_level == 0.4f, "the level is applied");

    reach_system_status_destroy(service);
}

static void test_set_main_volume_leaves_output_muted_when_unmute_fails(void)
{
    reach_system_status *service = make_service(full_audio_port(), {});
    audio.state.muted = 1;
    audio.set_muted_fails = 1;

    int32_t muted = 0;
    (void)reach_system_status_set_main_volume(service, 0.5f, &muted);
    expect_true(wait_for_audio_levels(1), "the level is applied on the audio worker");
    expect_true(audio.set_muted_calls == 1 && audio.state.muted == 1,
                "a failed unmute leaves the output muted");

    reach_system_status_destroy(service);
}

static void test_set_main_volume_keeps_caller_state_without_live_read(void)
{
    reach_audio_volume_port port = full_audio_port();
    port.get_state = nullptr;
    reach_system_status *service = make_service(port, {});
    audio.state.muted = 0;

    int32_t muted = 0;
    (void)reach_system_status_set_main_volume(service, 0.25f, &muted);
    expect_true(wait_for_audio_levels(1), "the level is applied on the audio worker");
    expect_true(audio.set_muted_calls == 0, "an unmuted caller state does not trigger an unmute");
    expect_true(muted == 0, "the caller's mute state survives a missing live read");

    reach_system_status_destroy(service);
}

static void test_set_main_volume_clamps(void)
{
    reach_system_status *service = make_service(full_audio_port(), {});

    int32_t muted = 0;
    (void)reach_system_status_set_main_volume(service, 4.0f, &muted);
    expect_true(wait_for_audio_levels(1) && audio.last_level == 1.0f,
                "an out-of-range level is clamped to one");
    (void)reach_system_status_set_main_volume(service, -2.0f, &muted);
    expect_true(wait_for_audio_levels(2) && audio.last_level == 0.0f,
                "a negative level is clamped to zero");

    reach_system_status_destroy(service);
}

static void test_bluetooth_prefers_the_asynchronous_request(void)
{
    reach_system_controls_port port = {};
    port.request_bluetooth_enabled = fake_request_bluetooth;
    port.set_bluetooth_enabled = fake_set_bluetooth;
    reach_system_status *service = make_service({}, port);

    expect_true(reach_system_status_set_bluetooth_enabled(service, 1) ==
                    REACH_SYSTEM_STATUS_BLUETOOTH_PENDING,
                "an accepted asynchronous request reports pending");
    expect_true(controls.request_calls == 1 && controls.set_calls == 0,
                "the synchronous path is not used when a request is available");

    reach_system_status_destroy(service);
}

static void test_bluetooth_reports_a_rejected_request(void)
{
    reach_system_controls_port port = {};
    port.request_bluetooth_enabled = fake_request_bluetooth;
    reach_system_status *service = make_service({}, port);
    controls.request_fails = 1;

    expect_true(reach_system_status_set_bluetooth_enabled(service, 1) ==
                    REACH_SYSTEM_STATUS_BLUETOOTH_REJECTED,
                "a failed asynchronous request reports rejected");

    reach_system_status_destroy(service);
}

static void test_bluetooth_falls_back_to_the_synchronous_set(void)
{
    reach_system_controls_port port = {};
    port.set_bluetooth_enabled = fake_set_bluetooth;
    reach_system_status *service = make_service({}, port);

    expect_true(reach_system_status_set_bluetooth_enabled(service, 0) ==
                    REACH_SYSTEM_STATUS_BLUETOOTH_APPLIED,
                "the synchronous set reports applied");
    expect_true(controls.set_calls == 1, "the synchronous set is used");

    reach_system_status_destroy(service);
}

static void test_bluetooth_without_a_capable_port_is_unsupported(void)
{
    reach_system_status *service = make_service({}, {});

    expect_true(reach_system_status_set_bluetooth_enabled(service, 1) ==
                    REACH_SYSTEM_STATUS_BLUETOOTH_UNSUPPORTED,
                "a port with neither entry point reports unsupported");

    reach_system_status_destroy(service);
}

static void test_missing_entry_points_are_not_implemented(void)
{
    reach_system_status *service = make_service({}, {});

    expect_true(reach_system_status_set_brightness(service, 0.5f) == REACH_NOT_IMPLEMENTED,
                "brightness without a port entry point is not implemented");
    expect_true(reach_system_status_set_battery_saver_enabled(service, 1) == REACH_NOT_IMPLEMENTED,
                "battery saver without a port entry point is not implemented");
    expect_true(reach_system_status_open_project_menu(service) == REACH_NOT_IMPLEMENTED,
                "the project menu without a port entry point is not implemented");

    reach_system_status_destroy(service);
}

static void test_a_scoped_refresh_probes_only_what_it_names(void)
{
    reach_system_status *service = make_service(full_audio_port(), readable_controls_port());
    controls.battery_percent = 80;
    controls.bluetooth_enabled = 0;

    reach_system_status_system_snapshot snapshot = {};
    reach_system_status_refresh_system(service, 0);
    expect_true(wait_for_system_snapshot(service, &snapshot),
                "a full refresh publishes a snapshot");
    expect_true(controls.network_reads == 1 && controls.bluetooth_reads == 1 &&
                    controls.power_reads == 2 && controls.brightness_reads == 1,
                "a full refresh probes every capability");

    controls.bluetooth_enabled = 1;
    reach_system_status_refresh_system(service, REACH_SYSTEM_CONTROLS_CHANGE_BLUETOOTH);
    expect_true(wait_for_system_snapshot(service, &snapshot),
                "a scoped refresh publishes a snapshot");
    expect_true(controls.bluetooth_reads == 2, "a bluetooth refresh re-reads bluetooth");
    expect_true(controls.network_reads == 1 && controls.power_reads == 2 &&
                    controls.brightness_reads == 1,
                "a bluetooth refresh probes nothing else");
    expect_true(snapshot.bluetooth_valid && snapshot.bluetooth.enabled == 1,
                "a scoped refresh publishes the value it probed");
    expect_true(snapshot.network_valid && snapshot.network.connected && snapshot.power_valid &&
                    snapshot.power.battery_percent == 80 && snapshot.brightness_valid,
                "a scoped refresh carries the fields it skipped");

    reach_system_status_destroy(service);
}

static void test_a_failed_read_keeps_the_last_known_value(void)
{
    reach_system_status *service = make_service(full_audio_port(), readable_controls_port());
    controls.bluetooth_enabled = 1;

    reach_system_status_system_snapshot snapshot = {};
    reach_system_status_refresh_system(service, 0);
    expect_true(wait_for_system_snapshot(service, &snapshot),
                "a full refresh publishes a snapshot");

    controls.bluetooth_fails = 1;
    reach_system_status_refresh_system(service, REACH_SYSTEM_CONTROLS_CHANGE_BLUETOOTH);
    expect_true(wait_for_system_snapshot(service, &snapshot),
                "a failed read still publishes a snapshot");
    expect_true(snapshot.bluetooth_valid && snapshot.bluetooth.available &&
                    snapshot.bluetooth.enabled == 1,
                "a failed read leaves the last known bluetooth state intact");

    reach_system_status_destroy(service);
}

static void test_brightness_steps_run_on_the_system_worker(void)
{
    reach_system_status *service = make_service({}, readable_controls_port());
    reach_system_status_system_snapshot snapshot = {};
    reach_system_status_refresh_system(service, REACH_SYSTEM_CONTROLS_CHANGE_BRIGHTNESS);
    expect_true(wait_for_system_snapshot(service, &snapshot),
                "an initial brightness snapshot is published");

    std::thread::id caller_thread = std::this_thread::get_id();
    reach_brightness_state optimistic = {};
    expect_true(reach_system_status_step_brightness(service, 0.1f, &optimistic) == REACH_OK,
                "a relative brightness step is accepted");
    expect_true(optimistic.available && optimistic.level > 0.59f && optimistic.level < 0.61f,
                "a relative brightness step reports its cached target immediately");
    expect_true(reach_system_status_step_brightness(service, 0.1f, &optimistic) == REACH_OK,
                "a second relative brightness step is accepted");
    expect_true(optimistic.level > 0.69f && optimistic.level < 0.71f,
                "rapid relative steps accumulate against the pending target");

    expect_true(wait_for_system_snapshot(service, &snapshot),
                "the brightness worker publishes its completed command");
    expect_true(controls.brightness_sets >= 1 && controls.brightness_level > 0.69f &&
                    controls.brightness_level < 0.71f,
                "the worker applies the accumulated brightness target");
    expect_true(controls.brightness_set_thread != caller_thread,
                "the brightness port is never called on the requesting thread");
    expect_true(snapshot.brightness_valid && snapshot.brightness.level > 0.69f &&
                    snapshot.brightness.level < 0.71f,
                "the completed target is published through the system snapshot");

    expect_true(reach_system_status_set_brightness(service, 2.0f) == REACH_OK,
                "an absolute brightness request is queued");
    expect_true(wait_for_system_snapshot(service, &snapshot),
                "the absolute brightness command completes");
    expect_true(controls.brightness_level == 1.0f && snapshot.brightness.level == 1.0f,
                "an absolute brightness command is clamped and published");

    reach_system_status_destroy(service);
}

static void test_null_service_is_rejected(void)
{
    int32_t muted = 0;
    expect_true(reach_system_status_set_main_volume(nullptr, 0.5f, &muted) ==
                    REACH_INVALID_ARGUMENT,
                "a null service is rejected");
    expect_true(reach_system_status_set_bluetooth_enabled(nullptr, 1) ==
                    REACH_SYSTEM_STATUS_BLUETOOTH_UNSUPPORTED,
                "a null service reports unsupported bluetooth");
}

static void test_power_startup_and_changes(void)
{
    controls = {};
    controls.battery_percent = 73;
    controls.battery_saver_on = 1;
    reach_system_status *service = nullptr;
    expect_true(reach_system_status_create({}, readable_controls_port(), nullptr, nullptr,
                                           &service) == REACH_OK,
                "power-aware service starts");
    reach_system_status_system_snapshot snapshot = {};
    reach_system_status_read_system(service, &snapshot);
    expect_true(snapshot.power_valid && snapshot.power.battery_saver_on &&
                    snapshot.power.battery_percent == 73 && controls.power_reads == 1,
                "startup knows saver state before an asynchronous refresh");
    expect_true(controls.network_reads == 0 && controls.bluetooth_reads == 0 &&
                    controls.brightness_reads == 0,
                "startup power read does not probe slower capabilities");

    controls.battery_saver_on = 0;
    reach_system_status_refresh_system(service, REACH_SYSTEM_CONTROLS_CHANGE_POWER);
    expect_true(reach_system_status_system_pending(service),
                "a published power change requests a drain");
    expect_true(wait_for_system_snapshot(service, &snapshot) && snapshot.power_valid &&
                    !snapshot.power.battery_saver_on,
                "a power notification publishes leaving saver");
    expect_true(!reach_system_status_system_pending(service),
                "consuming a power change allows idle sleeping");
    reach_system_status_system_snapshot other_consumer = {};
    reach_system_status_read_system(service, &other_consumer);
    expect_true(other_consumer.power_valid && !other_consumer.power.battery_saver_on,
                "consuming a notification preserves the shared snapshot");

    controls.battery_saver_on = 1;
    reach_system_status_refresh_system(service, REACH_SYSTEM_CONTROLS_CHANGE_POWER);
    expect_true(wait_for_system_snapshot(service, &snapshot) && snapshot.power.battery_saver_on,
                "a power notification publishes entering saver");
    controls.power_fails = 1;
    reach_system_status_refresh_system(service, REACH_SYSTEM_CONTROLS_CHANGE_POWER);
    expect_true(wait_for_system_snapshot(service, &snapshot) && snapshot.power_valid &&
                    snapshot.power.battery_saver_on,
                "a failed power refresh preserves the last confirmed saver state");
    reach_system_status_destroy(service);
}

static void test_power_changes_do_not_wait_for_bluetooth(void)
{
    reach_system_status *service = make_service(full_audio_port(), readable_controls_port());
    bluetooth_entered.store(0);
    bluetooth_blocked.store(1);
    reach_system_status_refresh_system(service, REACH_SYSTEM_CONTROLS_CHANGE_BLUETOOTH);
    for (int attempt = 0; attempt < 400 && !bluetooth_entered.load(); ++attempt)
    {
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    expect_true(bluetooth_entered.load(), "a slow bluetooth read is in flight");
    controls.battery_saver_on = 1;
    reach_system_status_refresh_system(service, REACH_SYSTEM_CONTROLS_CHANGE_POWER);
    reach_system_status_system_snapshot snapshot = {};
    expect_true(reach_system_status_take_system(service, &snapshot) && snapshot.power_valid &&
                    snapshot.power.battery_saver_on && reach_system_status_system_pending(service),
                "power publishes immediately while bluetooth is still blocked");
    bluetooth_blocked.store(0);
    expect_true(wait_for_system_snapshot(service, &snapshot) && snapshot.power.battery_saver_on,
                "a delayed worker publication cannot overwrite newer power state");
    reach_system_status_destroy(service);
}

int main(void)
{
    test_power_changes_do_not_wait_for_bluetooth();
    test_power_startup_and_changes();
    test_set_main_volume_unmutes_first();
    test_set_main_volume_leaves_output_muted_when_unmute_fails();
    test_set_main_volume_keeps_caller_state_without_live_read();
    test_set_main_volume_clamps();
    test_bluetooth_prefers_the_asynchronous_request();
    test_bluetooth_reports_a_rejected_request();
    test_bluetooth_falls_back_to_the_synchronous_set();
    test_bluetooth_without_a_capable_port_is_unsupported();
    test_a_scoped_refresh_probes_only_what_it_names();
    test_a_failed_read_keeps_the_last_known_value();
    test_brightness_steps_run_on_the_system_worker();
    test_missing_entry_points_are_not_implemented();
    test_null_service_is_rejected();

    if (failures != 0)
    {
        printf("%d failure(s)\n", failures);
        return 1;
    }

    return 0;
}
