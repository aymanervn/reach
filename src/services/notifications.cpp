#include "reach/services/notifications.h"

#include "reach/ports/port_contract.h"

#include <algorithm>
#include <chrono>
#include <mutex>
#include <new>
#include <stdio.h>

static constexpr uint32_t REACH_NOTIFICATION_PENDING_CAPACITY = 32;
static constexpr std::chrono::milliseconds REACH_NOTIFICATION_SOUND_WINDOW(2000);

struct reach_notification_pending
{
    reach_notification_record record;
    int32_t held;
};

struct reach_notification_id_set
{
    uint32_t ids[REACH_NOTIFICATION_LIST_CAPACITY];
    uint32_t count;
};

struct reach_notification_service
{
    reach_notification_listener_port listener;
    reach_system_sound_port sound;
    const reach_application_resolver_port *resolver;
    void (*notify)(void *user);
    void *notify_user;
    int32_t has_listener = 0;
    int32_t has_sound = 0;
    int32_t available = 0;

    reach_config_notification_sound sound_choice = REACH_CONFIG_NOTIFICATION_SOUND_WINDOWS;
    uint16_t sound_path[260] = {};
    int32_t sound_played = 0;
    std::chrono::steady_clock::time_point last_sound;

    std::mutex mutex;
    int32_t turned_off = 0;
    int32_t enabled = 0;
    int32_t held = 0;
    reach_notification_pending pending[REACH_NOTIFICATION_PENDING_CAPACITY] = {};
    uint32_t pending_count = 0;
    uint32_t dropped_count = 0;
    int32_t dropped_held = 0;
    reach_notification_id_set cards_removed = {};

    reach_notification_list list = {};
    uint64_t list_generation = 1;
    int32_t list_open = 0;
    int32_t initial_read_pending = 0;
    int32_t read_wanted = 0;
    int32_t read_running = 0;
    int32_t read_dropped = 0;
    reach_notification_id_set added_during_read = {};
    reach_notification_id_set removed_during_read = {};

    int64_t started_unix_ms = 0;
    int64_t seen_until_unix_ms = 0;
    reach_notification_id_set missed = {};

    reach_notification_id_set removing = {};
    int32_t removed_quietly = 0;
};

static int64_t reach_notification_service_now_unix_ms(void)
{
    return std::chrono::duration_cast<std::chrono::milliseconds>(
               std::chrono::system_clock::now().time_since_epoch())
        .count();
}

static int32_t reach_notification_id_set_has(const reach_notification_id_set *set, uint32_t id)
{
    const uint32_t *end = set->ids + set->count;
    return std::find(set->ids, end, id) != end;
}

static void reach_notification_id_set_drop(reach_notification_id_set *set, uint32_t id)
{
    set->count = static_cast<uint32_t>(std::remove(set->ids, set->ids + set->count, id) - set->ids);
}

static void reach_notification_id_set_add(reach_notification_id_set *set, uint32_t id)
{
    if (reach_notification_id_set_has(set, id))
    {
        return;
    }
    if (set->count == REACH_NOTIFICATION_LIST_CAPACITY)
    {
        std::copy(set->ids + 1, set->ids + set->count, set->ids);
        --set->count;
    }
    set->ids[set->count++] = id;
}

static void reach_notification_service_notify(reach_notification_service *service)
{
    if (service->notify != nullptr)
    {
        service->notify(service->notify_user);
    }
}

static int32_t reach_notification_service_list_has_locked(const reach_notification_service *service,
                                                          uint32_t id)
{
    const reach_notification_record *end = service->list.records + service->list.count;
    return std::any_of(service->list.records, end,
                       [id](const reach_notification_record &record) { return record.id == id; });
}

template <typename Matches>
static int32_t reach_notification_service_list_drop_locked(reach_notification_service *service,
                                                           Matches matches)
{
    reach_notification_record *end = service->list.records + service->list.count;
    reach_notification_record *kept = std::remove_if(
        service->list.records, end,
        [&matches](const reach_notification_record &record) { return matches(record.id); });
    service->list.count = static_cast<uint32_t>(kept - service->list.records);
    return kept != end;
}

static void reach_notification_service_list_insert_locked(reach_notification_service *service,
                                                          const reach_notification_record *record)
{
    reach_notification_list &list = service->list;
    uint32_t at = 0;
    while (at < list.count && list.records[at].created_unix_ms > record->created_unix_ms)
    {
        ++at;
    }
    if (at == REACH_NOTIFICATION_LIST_CAPACITY)
    {
        return;
    }
    if (list.count == REACH_NOTIFICATION_LIST_CAPACITY)
    {
        --list.count;
        reach_notification_id_set_drop(&service->missed, list.records[list.count].id);
    }
    std::copy_backward(list.records + at, list.records + list.count, list.records + list.count + 1);
    list.records[at] = *record;
    ++list.count;
}

static void reach_notification_service_mark_missed_locked(reach_notification_service *service,
                                                          const reach_notification_record *record)
{
    if (service->turned_off || service->list_open ||
        (record->created_unix_ms != 0 && record->created_unix_ms <= service->seen_until_unix_ms) ||
        reach_notification_id_set_has(&service->removing, record->id) ||
        (service->list.status == REACH_NOTIFICATION_LIST_READY &&
         !reach_notification_service_list_has_locked(service, record->id)))
    {
        return;
    }
    reach_notification_id_set_add(&service->missed, record->id);
}

static void reach_notification_service_note_change_locked(reach_notification_service *service,
                                                          uint32_t id, int32_t removed)
{
    if (!service->initial_read_pending && !service->read_running)
    {
        return;
    }
    reach_notification_id_set_drop(
        removed ? &service->added_during_read : &service->removed_during_read, id);
    reach_notification_id_set_add(
        removed ? &service->removed_during_read : &service->added_during_read, id);
}

static void reach_notification_service_end_read_locked(reach_notification_service *service,
                                                       int32_t initial)
{
    (initial ? service->initial_read_pending : service->read_running) = 0;
    if (!service->initial_read_pending && !service->read_running)
    {
        service->added_during_read.count = 0;
        service->removed_during_read.count = 0;
    }
    ++service->list_generation;
}

static void reach_notification_service_fail_read_locked(reach_notification_service *service,
                                                        int32_t initial)
{
    service->list.count = 0;
    service->list.status = service->turned_off ? REACH_NOTIFICATION_LIST_TURNED_OFF
                                               : REACH_NOTIFICATION_LIST_UNAVAILABLE;
    reach_notification_service_end_read_locked(service, initial);
}

static void reach_notification_service_queue_card_locked(reach_notification_service *service,
                                                         const reach_notification_record *record)
{
    if (service->pending_count == REACH_NOTIFICATION_PENDING_CAPACITY)
    {
        reach_notification_pending *end = service->pending + service->pending_count;
        const uint32_t oldest_id = service->pending[0].record.id;
        if (oldest_id != record->id &&
            std::none_of(service->pending + 1, end,
                         [oldest_id](const reach_notification_pending &entry)
                         { return entry.record.id == oldest_id; }))
        {
            reach_notification_service_mark_missed_locked(service, &service->pending[0].record);
        }
        service->dropped_held |= service->pending[0].held;
        ++service->dropped_count;
        std::copy(service->pending + 1, service->pending + service->pending_count,
                  service->pending);
        --service->pending_count;
    }
    reach_notification_pending &entry = service->pending[service->pending_count++];
    entry.record = *record;
    entry.held = service->held;
}

static int32_t reach_notification_service_drop_pending(reach_notification_service *service,
                                                       uint32_t id)
{
    if (!service->enabled)
    {
        return 0;
    }
    reach_notification_pending *end = service->pending + service->pending_count;
    reach_notification_pending *kept =
        std::remove_if(service->pending, end, [id](const reach_notification_pending &entry)
                       { return entry.record.id == id; });
    if (kept != end)
    {
        service->pending_count = static_cast<uint32_t>(kept - service->pending);
        return 0;
    }
    reach_notification_id_set_add(&service->cards_removed, id);
    return 1;
}

static int32_t reach_notification_service_add(reach_notification_service *service,
                                              const reach_notification_record *record)
{
    std::lock_guard<std::mutex> lock(service->mutex);
    if (service->turned_off)
    {
        return 0;
    }
    const uint32_t id = record->id;
    (void)reach_notification_service_list_drop_locked(service, [id](uint32_t listed)
                                                      { return listed == id; });
    reach_notification_service_list_insert_locked(service, record);
    ++service->list_generation;
    reach_notification_service_note_change_locked(service, id, 0);
    if (service->enabled)
    {
        reach_notification_service_queue_card_locked(service, record);
    }
    else
    {
        reach_notification_service_mark_missed_locked(service, record);
    }
    return 1;
}

static int32_t reach_notification_service_lose(reach_notification_service *service, uint32_t id)
{
    std::lock_guard<std::mutex> lock(service->mutex);
    const int32_t had_missed = service->missed.count > 0;
    const int32_t cards_changed = reach_notification_service_drop_pending(service, id);
    const int32_t list_changed = reach_notification_service_list_drop_locked(
        service, [id](uint32_t listed) { return listed == id; });
    reach_notification_id_set_drop(&service->missed, id);
    reach_notification_service_note_change_locked(service, id, 1);
    if (reach_notification_id_set_has(&service->removing, id))
    {
        service->removed_quietly = 1;
        return 0;
    }
    if (list_changed)
    {
        ++service->list_generation;
    }
    return cards_changed || list_changed || had_missed != (service->missed.count > 0);
}

static void reach_notification_service_on_change_any_thread(void *user,
                                                            const reach_notification_change *change)
{
    reach_notification_service *service = static_cast<reach_notification_service *>(user);
    if (service == nullptr || change == nullptr)
    {
        return;
    }
    if (change->kind == REACH_NOTIFICATION_REMOVED)
    {
        if (reach_notification_service_lose(service, change->record.id))
        {
            reach_notification_service_notify(service);
        }
        return;
    }
    if (!reach_notification_service_add(service, &change->record))
    {
        return;
    }
    char line[64] = {};
    snprintf(line, sizeof(line), "notifications: added id=%u", change->record.id);
    reach_log_info(line);
    reach_notification_service_notify(service);
}

static void reach_notification_service_merge_read_locked(reach_notification_service *service,
                                                         const reach_notification_list_read *read)
{
    const reach_notification_id_set &added = service->added_during_read;
    const reach_notification_id_set &removed = service->removed_during_read;
    (void)reach_notification_service_list_drop_locked(
        service, [&added](uint32_t id) { return !reach_notification_id_set_has(&added, id); });
    for (uint32_t index = 0; index < read->count; ++index)
    {
        const reach_notification_record *record = &read->records[index];
        if (!reach_notification_id_set_has(&removed, record->id) &&
            !reach_notification_service_list_has_locked(service, record->id))
        {
            reach_notification_service_list_insert_locked(service, record);
        }
    }
    service->list.status = REACH_NOTIFICATION_LIST_READY;
    service->read_dropped = read->dropped_count > 0;

    uint32_t *missed_end = service->missed.ids + service->missed.count;
    service->missed.count = static_cast<uint32_t>(
        std::remove_if(service->missed.ids, missed_end, [service](uint32_t id)
                       { return !reach_notification_service_list_has_locked(service, id); }) -
        service->missed.ids);

    for (uint32_t index = 0; read->initial && index < read->count; ++index)
    {
        const reach_notification_record *record = &read->records[index];
        if (record->created_unix_ms >= service->started_unix_ms &&
            (read->live_since_unix_ms == 0 || record->created_unix_ms < read->live_since_unix_ms) &&
            !reach_notification_id_set_has(&added, record->id))
        {
            reach_notification_service_mark_missed_locked(service, record);
        }
    }
    reach_notification_service_end_read_locked(service, read->initial);
}

static void
reach_notification_service_on_list_read_any_thread(void *user,
                                                   const reach_notification_list_read *read)
{
    reach_notification_service *service = static_cast<reach_notification_service *>(user);
    if (service == nullptr || read == nullptr)
    {
        return;
    }
    {
        std::lock_guard<std::mutex> lock(service->mutex);
        if (service->turned_off)
        {
            reach_notification_service_end_read_locked(service, read->initial);
        }
        else if (read->result == REACH_OK)
        {
            reach_notification_service_merge_read_locked(service, read);
        }
        else
        {
            reach_notification_service_fail_read_locked(service, read->initial);
        }
    }
    reach_notification_service_notify(service);
}

static void reach_notification_service_send_read(reach_notification_service *service)
{
    if (service->listener.request_list(service->listener.userdata) == REACH_OK)
    {
        return;
    }
    reach_log_error("notifications: list request failed");
    {
        std::lock_guard<std::mutex> lock(service->mutex);
        reach_notification_service_fail_read_locked(service, 0);
    }
    reach_notification_service_notify(service);
}

static void reach_notification_service_on_setting_changed_any_thread(void *user, int32_t enabled)
{
    reach_notification_service *service = static_cast<reach_notification_service *>(user);
    if (service == nullptr)
    {
        return;
    }
    int32_t read_again = 0;
    {
        std::lock_guard<std::mutex> lock(service->mutex);
        if (service->turned_off == !enabled)
        {
            return;
        }
        service->turned_off = !enabled;
        service->list.count = 0;
        service->list.status = service->turned_off ? REACH_NOTIFICATION_LIST_TURNED_OFF
                                                   : REACH_NOTIFICATION_LIST_UNREAD;
        ++service->list_generation;
        service->missed.count = 0;
        service->pending_count = 0;
        service->dropped_count = 0;
        service->dropped_held = 0;
        read_again = !service->turned_off && !service->read_running;
        service->read_running |= read_again;
    }
    reach_notification_service_notify(service);
    if (read_again)
    {
        reach_notification_service_send_read(service);
    }
}

static void reach_notification_service_finish_remove(reach_notification_service *service,
                                                     const uint32_t *ids,
                                                     const reach_result *results, uint32_t count)
{
    int32_t changed = 0;
    int32_t read_again = 0;
    {
        std::lock_guard<std::mutex> lock(service->mutex);
        read_again = service->read_dropped && service->list_open && !service->read_running &&
                     results != nullptr &&
                     std::any_of(results, results + count,
                                 [](reach_result result) { return result == REACH_OK; });
        if (read_again)
        {
            service->read_running = 1;
        }
        int32_t list_changed = service->removed_quietly;
        changed = service->removed_quietly;
        service->removed_quietly = 0;
        for (uint32_t index = 0; index < count; ++index)
        {
            const uint32_t id = ids[index];
            reach_notification_id_set_drop(&service->removing, id);
            if (results == nullptr || results[index] != REACH_OK)
            {
                continue;
            }
            changed = 1;
            (void)reach_notification_service_drop_pending(service, id);
            reach_notification_id_set_drop(&service->missed, id);
            reach_notification_service_note_change_locked(service, id, 1);
        }
        list_changed |= reach_notification_service_list_drop_locked(
            service,
            [ids, results, count](uint32_t id)
            {
                for (uint32_t index = 0; results != nullptr && index < count; ++index)
                {
                    if (ids[index] == id && results[index] == REACH_OK)
                    {
                        return true;
                    }
                }
                return false;
            });
        if (list_changed)
        {
            ++service->list_generation;
        }
    }
    if (changed)
    {
        reach_notification_service_notify(service);
    }
    if (read_again)
    {
        reach_notification_service_send_read(service);
    }
}

static void reach_notification_service_on_remove_finished_any_thread(void *user,
                                                                     const uint32_t *ids,
                                                                     const reach_result *results,
                                                                     uint32_t count)
{
    reach_notification_service *service = static_cast<reach_notification_service *>(user);
    if (service == nullptr || ids == nullptr || results == nullptr)
    {
        return;
    }
    reach_notification_service_finish_remove(service, ids, results, count);
}

static int32_t reach_notification_service_packaged_aumid(const uint16_t *aumid)
{
    for (const uint16_t *cursor = aumid; *cursor != 0; ++cursor)
    {
        if (*cursor == '!')
        {
            return 1;
        }
    }
    return 0;
}

static void reach_notification_service_play_sound(reach_notification_service *service)
{
    if (service->sound_choice == REACH_CONFIG_NOTIFICATION_SOUND_NONE)
    {
        return;
    }
    const auto now = std::chrono::steady_clock::now();
    if (service->sound_played && now - service->last_sound <= REACH_NOTIFICATION_SOUND_WINDOW)
    {
        return;
    }
    service->sound_played = 1;
    service->last_sound = now;
    service->sound.play(service->sound.userdata, REACH_SYSTEM_SOUND_NOTIFICATION,
                        service->sound_choice == REACH_CONFIG_NOTIFICATION_SOUND_CUSTOM
                            ? service->sound_path
                            : nullptr);
}

reach_result reach_notification_service_create(reach_notification_listener_port listener,
                                               reach_system_sound_port sound,
                                               const reach_application_resolver_port *resolver,
                                               void (*notify_any_thread)(void *user), void *user,
                                               reach_notification_service **out_service)
{
    REACH_ASSERT_UI_THREAD();
    if (out_service == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }
    *out_service = nullptr;

    reach_notification_service *service = new (std::nothrow) reach_notification_service();
    if (service == nullptr)
    {
        return REACH_ERROR;
    }
    service->listener = listener;
    service->sound = sound;
    service->resolver = resolver;
    service->notify = notify_any_thread;
    service->notify_user = user;
    service->started_unix_ms = reach_notification_service_now_unix_ms();
    service->initial_read_pending = 1;

    reach_notification_listener_callbacks callbacks = {};
    callbacks.user = service;
    callbacks.changed_any_thread = reach_notification_service_on_change_any_thread;
    callbacks.list_read_any_thread = reach_notification_service_on_list_read_any_thread;
    callbacks.remove_finished_any_thread = reach_notification_service_on_remove_finished_any_thread;
    callbacks.setting_changed_any_thread = reach_notification_service_on_setting_changed_any_thread;
    service->has_listener = REACH_FLAT_PORT_PRESENT(service->listener, start);
    service->has_sound = REACH_FLAT_PORT_PRESENT(service->sound, play);
    service->available = service->has_listener && service->has_sound &&
                         listener.start(listener.userdata, &callbacks) == REACH_OK;
    if (!service->available)
    {
        reach_log_info("notifications: unavailable");
        std::lock_guard<std::mutex> lock(service->mutex);
        reach_notification_service_fail_read_locked(service, 1);
    }

    *out_service = service;
    return REACH_OK;
}

void reach_notification_service_stop(reach_notification_service *service)
{
    REACH_ASSERT_UI_THREAD();
    if (service == nullptr || !service->available)
    {
        return;
    }
    service->available = 0;
    service->listener.stop(service->listener.userdata);
}

void reach_notification_service_destroy(reach_notification_service *service)
{
    REACH_ASSERT_UI_THREAD();
    if (service == nullptr)
    {
        return;
    }
    reach_notification_service_stop(service);
    if (service->has_listener)
    {
        service->listener.destroy(service->listener.userdata);
    }
    if (service->has_sound)
    {
        service->sound.destroy(service->sound.userdata);
    }
    delete service;
}

void reach_notification_service_set_sound(reach_notification_service *service,
                                          reach_config_notification_sound sound,
                                          const uint16_t *custom_path)
{
    REACH_ASSERT_UI_THREAD();
    if (service == nullptr)
    {
        return;
    }
    service->sound_choice = sound;
    reach_copy_utf16(service->sound_path, 260, custom_path);
}

void reach_notification_service_set_enabled(reach_notification_service *service, int32_t enabled)
{
    REACH_ASSERT_UI_THREAD();
    if (service == nullptr)
    {
        return;
    }
    int32_t missed_changed = 0;
    {
        std::lock_guard<std::mutex> lock(service->mutex);
        service->enabled = enabled != 0;
        if (!service->enabled)
        {
            const int32_t had_missed = service->missed.count > 0;
            for (uint32_t index = 0; index < service->pending_count; ++index)
            {
                reach_notification_service_mark_missed_locked(service,
                                                              &service->pending[index].record);
            }
            missed_changed = had_missed != (service->missed.count > 0);
            service->pending_count = 0;
            service->dropped_count = 0;
            service->dropped_held = 0;
            service->cards_removed.count = 0;
        }
    }
    if (missed_changed && service->available)
    {
        reach_notification_service_notify(service);
    }
}

void reach_notification_service_set_held(reach_notification_service *service, int32_t held)
{
    REACH_ASSERT_UI_THREAD();
    if (service == nullptr)
    {
        return;
    }
    int32_t released = 0;
    {
        std::lock_guard<std::mutex> lock(service->mutex);
        released = service->held && !held;
        service->held = held != 0;
    }
    if (released && service->available)
    {
        reach_notification_service_notify(service);
    }
}

int32_t reach_notification_service_take(reach_notification_service *service,
                                        reach_notification_batch *out_batch)
{
    REACH_ASSERT_UI_THREAD();
    if (out_batch == nullptr)
    {
        return 0;
    }
    out_batch->added_count = 0;
    out_batch->folded_count = 0;
    out_batch->removed_count = 0;
    out_batch->from_hold = 0;
    if (service == nullptr || !service->available)
    {
        return 0;
    }

    int32_t missed_changed = 0;
    {
        std::lock_guard<std::mutex> lock(service->mutex);
        if (service->held)
        {
            return 0;
        }
        const int32_t had_missed = service->missed.count > 0;
        out_batch->from_hold = service->dropped_held;
        for (uint32_t index = service->pending_count; index > 0; --index)
        {
            const reach_notification_pending &entry = service->pending[index - 1];
            out_batch->from_hold |= entry.held;
            if (out_batch->added_count < REACH_NOTIFICATION_BATCH_ADDED_CAPACITY)
            {
                out_batch->added[out_batch->added_count++] = entry.record;
                continue;
            }
            const uint32_t id = entry.record.id;
            if (std::none_of(out_batch->added, out_batch->added + out_batch->added_count,
                             [id](const reach_notification_record &record)
                             { return record.id == id; }))
            {
                reach_notification_service_mark_missed_locked(service, &entry.record);
            }
        }
        out_batch->folded_count =
            service->pending_count - out_batch->added_count + service->dropped_count;
        out_batch->removed_count = service->cards_removed.count;
        std::copy(service->cards_removed.ids,
                  service->cards_removed.ids + service->cards_removed.count,
                  out_batch->removed_ids);
        missed_changed = had_missed != (service->missed.count > 0);
        service->pending_count = 0;
        service->dropped_count = 0;
        service->dropped_held = 0;
        service->cards_removed.count = 0;
    }
    if (missed_changed)
    {
        reach_notification_service_notify(service);
    }

    if (out_batch->added_count == 0 && out_batch->folded_count == 0)
    {
        return out_batch->removed_count > 0;
    }
    if (out_batch->added_count > 0)
    {
        reach_notification_service_play_sound(service);
    }
    char line[96] = {};
    snprintf(line, sizeof(line), "notifications: shown added=%u folded=%u", out_batch->added_count,
             out_batch->folded_count);
    reach_log_info(line);
    return 1;
}

void reach_notification_service_resolve_identity(reach_notification_service *service,
                                                 const uint16_t *aumid,
                                                 reach_application_identity *out_identity)
{
    REACH_ASSERT_UI_THREAD();
    if (out_identity == nullptr)
    {
        return;
    }
    *out_identity = {};
    if (aumid == nullptr || aumid[0] == 0)
    {
        return;
    }
    if (service != nullptr && service->available && REACH_PORT_PTR_PRESENT(service->resolver) &&
        !reach_notification_service_packaged_aumid(aumid))
    {
        reach_application_observation observation = {};
        reach_application application = {};
        (void)reach_copy_utf16(observation.app_user_model_id, REACH_APPLICATION_TEXT_CAPACITY,
                               aumid);
        if (service->resolver->ops.resolve(service->resolver->resolver, &observation,
                                           &application) == REACH_OK)
        {
            *out_identity = application.identity;
        }
    }
    (void)reach_copy_utf16(out_identity->app_user_model_id, REACH_APPLICATION_TEXT_CAPACITY, aumid);
}

static void reach_notification_service_request_read(reach_notification_service *service)
{
    {
        std::lock_guard<std::mutex> lock(service->mutex);
        if (!service->read_wanted || service->read_running)
        {
            return;
        }
        service->read_wanted = 0;
        service->read_running = 1;
    }
    reach_notification_service_send_read(service);
}

int32_t reach_notification_service_copy_list(reach_notification_service *service,
                                             reach_notification_list *out,
                                             uint64_t *inout_generation)
{
    REACH_ASSERT_UI_THREAD();
    if (service == nullptr || out == nullptr || inout_generation == nullptr)
    {
        return 0;
    }
    if (service->available)
    {
        reach_notification_service_request_read(service);
    }
    std::lock_guard<std::mutex> lock(service->mutex);
    if (*inout_generation == service->list_generation)
    {
        return 0;
    }
    *inout_generation = service->list_generation;
    out->status = service->list.status;
    out->count = service->list.count;
    std::copy(service->list.records, service->list.records + service->list.count, out->records);
    return 1;
}

void reach_notification_service_set_list_open(reach_notification_service *service, int32_t open)
{
    REACH_ASSERT_UI_THREAD();
    if (service == nullptr || !service->available)
    {
        return;
    }
    int32_t missed_changed = 0;
    {
        std::lock_guard<std::mutex> lock(service->mutex);
        if (!open && !service->list_open)
        {
            return;
        }
        service->list_open = open != 0;
        service->read_wanted = service->list_open;
        service->seen_until_unix_ms = reach_notification_service_now_unix_ms();
        missed_changed = service->missed.count > 0;
        service->missed.count = 0;
    }
    if (missed_changed)
    {
        reach_notification_service_notify(service);
    }
    reach_notification_service_request_read(service);
}

void reach_notification_service_mark_missed(reach_notification_service *service,
                                            const reach_notification_record *record)
{
    REACH_ASSERT_UI_THREAD();
    if (service == nullptr || record == nullptr || !service->available)
    {
        return;
    }
    int32_t missed_changed = 0;
    {
        std::lock_guard<std::mutex> lock(service->mutex);
        const int32_t had_missed = service->missed.count > 0;
        reach_notification_service_mark_missed_locked(service, record);
        missed_changed = had_missed != (service->missed.count > 0);
    }
    if (missed_changed)
    {
        reach_notification_service_notify(service);
    }
}

int32_t reach_notification_service_has_missed(reach_notification_service *service)
{
    REACH_ASSERT_UI_THREAD();
    if (service == nullptr)
    {
        return 0;
    }
    std::lock_guard<std::mutex> lock(service->mutex);
    return service->missed.count > 0;
}

void reach_notification_service_remove(reach_notification_service *service, const uint32_t *ids,
                                       uint32_t count)
{
    REACH_ASSERT_UI_THREAD();
    if (service == nullptr || ids == nullptr || !service->available)
    {
        return;
    }
    uint32_t requested[REACH_NOTIFICATION_LIST_CAPACITY] = {};
    uint32_t requested_count = 0;
    uint32_t skipped_count = 0;
    {
        std::lock_guard<std::mutex> lock(service->mutex);
        for (uint32_t index = 0; index < count; ++index)
        {
            if (reach_notification_id_set_has(&service->removing, ids[index]))
            {
                continue;
            }
            if (service->removing.count == REACH_NOTIFICATION_LIST_CAPACITY)
            {
                ++skipped_count;
                continue;
            }
            reach_notification_id_set_add(&service->removing, ids[index]);
            requested[requested_count++] = ids[index];
        }
    }
    char line[96] = {};
    if (skipped_count > 0)
    {
        snprintf(line, sizeof(line), "notifications: remove skipped count=%u", skipped_count);
        reach_log_error(line);
    }
    if (requested_count == 0 ||
        service->listener.request_remove(service->listener.userdata, requested, requested_count) ==
            REACH_OK)
    {
        return;
    }
    snprintf(line, sizeof(line), "notifications: remove request failed count=%u", requested_count);
    reach_log_error(line);
    reach_notification_service_finish_remove(service, requested, nullptr, requested_count);
}
