#include "reach/services/screen_time.h"

#include "reach/ports/port_contract.h"
#include "reach/services/clock.h"
#include "reach/support/lazy_worker.h"

#include <chrono>
#include <condition_variable>
#include <memory>
#include <mutex>
#include <new>

static const uint64_t REACH_SCREEN_TIME_SAVE_MILLISECONDS = 60000;
static const uint64_t REACH_SCREEN_TIME_DATE_SETTLES_MILLISECONDS = 3600000;
static const std::chrono::seconds REACH_SCREEN_TIME_LONGEST_SAVE(3);

struct reach_screen_time
{
    std::mutex mutex;
    std::condition_variable save_finished;
    reach_screen_time_store_port store = {};
    reach_power_session_port power_session = {};
    reach_clock_port clock = {};
    reach_lazy_worker *saver = nullptr;
    std::unique_ptr<reach_screen_time_history> history;
    uint16_t current_key[260] = {};
    uint16_t current_icon_ref[260] = {};
    uint64_t counted_until = 0;
    uint64_t save_requested_at = 0;
    int32_t running = 0;
    int32_t enabled = 0;
    int32_t locked = 0;
    int32_t display_on = 1;
    int32_t unsaved = 0;
    int32_t loaded = 0;
    int32_t load_failed = 0;
    int32_t date_day = 0;
    uint64_t date_since = 0;
    int32_t expired_day = 0;
    uint64_t saves_requested = 0;
    uint64_t saves_finished = 0;
};

static uint64_t reach_screen_time_now(const reach_screen_time *service)
{
    return service->power_session.ops.awake_milliseconds(service->power_session.session);
}

static int32_t reach_screen_time_date_settled_locked(reach_screen_time *service, int32_t day)
{
    if (service->date_day == 0 || day < service->date_day || day > service->date_day + 1)
    {
        service->date_since = service->counted_until;
    }
    service->date_day = day;
    return service->counted_until - service->date_since >=
           REACH_SCREEN_TIME_DATE_SETTLES_MILLISECONDS;
}

static int32_t reach_screen_time_load_locked(reach_screen_time *service, int32_t date_settled)
{
    if (service->loaded)
    {
        return 1;
    }
    std::unique_ptr<reach_screen_time_history> history(new (std::nothrow)
                                                           reach_screen_time_history());
    if (history == nullptr ||
        service->store.ops.load(service->store.store, history.get()) != REACH_OK)
    {
        if (!service->load_failed)
        {
            reach_log_error(
                "Could not read the screen time file; time is not saved until it opens.");
        }
        service->load_failed = 1;
        if (service->history == nullptr)
        {
            service->history.reset(new (std::nothrow) reach_screen_time_history());
        }
        return 0;
    }
    if (service->history != nullptr)
    {
        reach_screen_time_merge(history.get(), service->history.get(), date_settled);
    }
    service->loaded = 1;
    service->load_failed = 0;
    service->history = std::move(history);
    return 1;
}

static void reach_screen_time_expire_locked(reach_screen_time *service, int32_t day,
                                            int32_t date_settled)
{
    if (!date_settled || service->expired_day == day ||
        !reach_screen_time_load_locked(service, date_settled))
    {
        return;
    }
    service->expired_day = day;
    if (reach_screen_time_forget_before(service->history.get(),
                                        day - REACH_SCREEN_TIME_DAY_CAPACITY + 1))
    {
        service->unsaved = 1;
    }
}

static void reach_screen_time_count_locked(reach_screen_time *service)
{
    const uint64_t now = reach_screen_time_now(service);
    const uint64_t elapsed = now > service->counted_until ? now - service->counted_until : 0;
    service->counted_until = now;
    reach_clock_sample sample = {};
    if (!service->running ||
        service->clock.ops.sample_local(service->clock.source, &sample) != REACH_OK)
    {
        return;
    }
    const int32_t day = reach_clock_sample_day_number(&sample);
    const int32_t date_settled = reach_screen_time_date_settled_locked(service, day);
    reach_screen_time_expire_locked(service, day, date_settled);
    if (!service->enabled || service->locked || !service->display_on ||
        service->current_key[0] == 0 || elapsed == 0)
    {
        return;
    }
    (void)reach_screen_time_load_locked(service, date_settled);
    if (service->history == nullptr)
    {
        return;
    }
    const uint32_t into_day =
        (uint32_t)(((sample.hour * 60 + sample.minute) * 60 + sample.second) * 1000 +
                   sample.millisecond);
    const size_t app = reach_screen_time_find_or_add_app(
        service->history.get(), service->current_key, service->current_icon_ref);
    reach_screen_time_add(service->history.get(), app, day, into_day, elapsed, date_settled);
    service->unsaved = 1;
}

static void reach_screen_time_request_save_locked(reach_screen_time *service)
{
    if (service->unsaved)
    {
        service->save_requested_at = service->counted_until;
        if (reach_lazy_worker_wake_any_thread(service->saver) == REACH_OK)
        {
            ++service->saves_requested;
        }
    }
}

static void reach_screen_time_save_on_worker(void *user)
{
    auto *service = static_cast<reach_screen_time *>(user);
    std::unique_ptr<reach_screen_time_history> copy(new (std::nothrow) reach_screen_time_history);
    if (copy == nullptr)
    {
        return;
    }
    {
        std::lock_guard<std::mutex> lock(service->mutex);
        if (!service->unsaved || !service->loaded)
        {
            return;
        }
        *copy = *service->history;
        service->unsaved = 0;
    }

    for (size_t index = 0; index < copy->app_count; ++index)
    {
        reach_screen_time_app *app = &copy->apps[index];
        if (app->name[0] != 0)
        {
            continue;
        }
        service->store.ops.app_name_on_worker(service->store.store, app->key, app->name,
                                              REACH_SCREEN_TIME_NAME_CAPACITY);
        std::lock_guard<std::mutex> lock(service->mutex);
        if (reach_utf16_equal(service->history->apps[index].key, app->key))
        {
            (void)reach_copy_utf16(service->history->apps[index].name,
                                   REACH_SCREEN_TIME_NAME_CAPACITY, app->name);
        }
    }

    if (service->store.ops.save_on_worker(service->store.store, copy.get()) != REACH_OK)
    {
        std::lock_guard<std::mutex> lock(service->mutex);
        service->unsaved = 1;
    }
}

static void reach_screen_time_run_on_worker(void *user)
{
    auto *service = static_cast<reach_screen_time *>(user);
    uint64_t requested = 0;
    {
        std::lock_guard<std::mutex> lock(service->mutex);
        requested = service->saves_requested;
    }
    reach_screen_time_save_on_worker(service);
    {
        std::lock_guard<std::mutex> lock(service->mutex);
        service->saves_finished = requested;
    }
    service->save_finished.notify_all();
}

static void reach_screen_time_display_changed_on_worker(void *user, int32_t on)
{
    auto *service = static_cast<reach_screen_time *>(user);
    std::lock_guard<std::mutex> lock(service->mutex);
    if (service->display_on == on)
    {
        return;
    }
    reach_screen_time_count_locked(service);
    service->display_on = on;
    reach_screen_time_request_save_locked(service);
}

reach_result reach_screen_time_create(reach_screen_time_store_port store,
                                      reach_power_session_port power_session,
                                      reach_clock_port clock, reach_screen_time **out_service)
{
    REACH_ASSERT_UI_THREAD();
    if (out_service == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }
    *out_service = nullptr;
    std::unique_ptr<reach_screen_time> service(new (std::nothrow) reach_screen_time());
    if (service == nullptr)
    {
        return REACH_ERROR;
    }
    service->store = store;
    service->power_session = power_session;
    service->clock = clock;
    reach_lazy_worker_ops ops = {};
    ops.run_on_worker = reach_screen_time_run_on_worker;
    if (reach_lazy_worker_create(ops, service.get(), &service->saver) != REACH_OK)
    {
        return REACH_ERROR;
    }
    *out_service = service.release();
    return REACH_OK;
}

void reach_screen_time_start(reach_screen_time *service)
{
    REACH_ASSERT_UI_THREAD();
    if (service == nullptr || !REACH_PORT_PRESENT(service->store) ||
        !REACH_PORT_PRESENT(service->power_session) || !REACH_PORT_PRESENT(service->clock))
    {
        return;
    }
    reach_lazy_worker_allow_start(service->saver);
    {
        std::lock_guard<std::mutex> lock(service->mutex);
        service->display_on = 1;
        service->counted_until = reach_screen_time_now(service);
        service->running = 1;
    }
    (void)service->power_session.ops.start_watching_display(
        service->power_session.session, reach_screen_time_display_changed_on_worker, service);
}

void reach_screen_time_stop(reach_screen_time *service)
{
    REACH_ASSERT_UI_THREAD();
    if (service == nullptr || !service->running)
    {
        return;
    }
    service->power_session.ops.stop_watching_display(service->power_session.session);
    {
        std::lock_guard<std::mutex> lock(service->mutex);
        reach_screen_time_count_locked(service);
        service->running = 0;
    }
    reach_lazy_worker_stop(service->saver);
    reach_screen_time_save_on_worker(service);
}

void reach_screen_time_destroy(reach_screen_time *service)
{
    REACH_ASSERT_UI_THREAD();
    if (service == nullptr)
    {
        return;
    }
    reach_screen_time_stop(service);
    reach_lazy_worker_destroy(service->saver);
    delete service;
}

void reach_screen_time_set_enabled(reach_screen_time *service, int32_t enabled)
{
    REACH_ASSERT_UI_THREAD();
    if (service == nullptr)
    {
        return;
    }
    std::lock_guard<std::mutex> lock(service->mutex);
    if (service->enabled == enabled || !REACH_PORT_PRESENT(service->power_session))
    {
        return;
    }
    reach_screen_time_count_locked(service);
    service->enabled = enabled;
    reach_screen_time_request_save_locked(service);
}

void reach_screen_time_set_locked(reach_screen_time *service, int32_t locked)
{
    REACH_ASSERT_UI_THREAD();
    if (service == nullptr || !service->running)
    {
        return;
    }
    std::lock_guard<std::mutex> lock(service->mutex);
    reach_screen_time_count_locked(service);
    service->locked = locked;
    reach_screen_time_request_save_locked(service);
}

void reach_screen_time_save_and_wait(reach_screen_time *service)
{
    REACH_ASSERT_UI_THREAD();
    if (service == nullptr || !service->running)
    {
        return;
    }
    std::unique_lock<std::mutex> lock(service->mutex);
    reach_screen_time_count_locked(service);
    reach_screen_time_request_save_locked(service);
    const uint64_t requested = service->saves_requested;
    (void)service->save_finished.wait_for(lock, REACH_SCREEN_TIME_LONGEST_SAVE,
                                          [service, requested]()
                                          { return service->saves_finished >= requested; });
}

static const uint16_t *reach_screen_time_app_key(const reach_application_identity *identity)
{
    static const uint16_t none[1] = {};
    if (identity == nullptr)
    {
        return none;
    }
    for (const uint16_t *cursor = identity->app_user_model_id; *cursor != 0; ++cursor)
    {
        if (*cursor == '!')
        {
            return identity->app_user_model_id;
        }
    }
    const uint16_t *path = reach_application_identity_primary_runtime_path(identity);
    return path != nullptr ? path : none;
}

void reach_screen_time_note_foreground(reach_screen_time *service,
                                       const reach_application_identity *identity,
                                       const uint16_t *icon_ref, int32_t save_now)
{
    REACH_ASSERT_UI_THREAD();
    if (service == nullptr || !service->running)
    {
        return;
    }
    const uint16_t *key = reach_screen_time_app_key(identity);
    std::lock_guard<std::mutex> lock(service->mutex);
    const int32_t save_due = reach_screen_time_now(service) - service->save_requested_at >=
                             REACH_SCREEN_TIME_SAVE_MILLISECONDS;
    const int32_t same_app = reach_utf16_equal(service->current_key, key);
    if (same_app && !save_due)
    {
        return;
    }
    reach_screen_time_count_locked(service);
    if (!same_app)
    {
        (void)reach_copy_utf16(service->current_key, 260, key);
        static const uint16_t none[1] = {};
        (void)reach_copy_utf16(service->current_icon_ref, 260,
                               icon_ref != nullptr && icon_ref[0] != 0 ? icon_ref
                               : identity != nullptr                   ? key
                                                                       : none);
    }
    if (save_due || save_now)
    {
        reach_screen_time_request_save_locked(service);
    }
}
