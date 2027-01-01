#include "reach/services/notifications.h"

#include "reach/ports/port_contract.h"

#include <algorithm>
#include <chrono>
#include <mutex>
#include <new>
#include <stdio.h>
#include <vector>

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
    int32_t listener_started = 0;

    reach_config_notification_sound sound_choice = REACH_CONFIG_NOTIFICATION_SOUND_WINDOWS;
    uint16_t sound_path[260] = {};
    int32_t sound_played = 0;
    std::chrono::steady_clock::time_point last_sound;

    std::mutex mutex;
    int32_t turned_off = 0;
    int32_t enabled = 0;
    int32_t held = 0;
    std::vector<reach_notification_pending> pending;
    uint32_t dropped_count = 0;
    int32_t dropped_held = 0;
    reach_notification_id_set cards_removed = {};

    reach_notification_list_status list_status = REACH_NOTIFICATION_LIST_UNREAD;
    std::vector<reach_notification_record> list_records;
    uint64_t list_generation = 1;
    int32_t list_open = 0;
    int32_t initial_read_pending = 0;
    int32_t read_wanted = 0;
    int32_t read_running = 0;
    int32_t replenish_needed = 0;
    reach_notification_id_set added_during_read = {};
    reach_notification_id_set removed_during_read = {};

    int64_t started_unix_ms = 0;
    int64_t seen_until_unix_ms = 0;
    reach_notification_id_set missed = {};

    reach_notification_id_set removing = {};
    int32_t clearing = 0;
    reach_notification_id_set clearing_ids = {};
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

static void reach_notification_service_clear_list_locked(reach_notification_service *service)
{
    std::vector<reach_notification_record>().swap(service->list_records);
}

static void reach_notification_service_clear_pending_locked(reach_notification_service *service)
{
    std::vector<reach_notification_pending>().swap(service->pending);
}

static int32_t reach_notification_service_list_has_locked(const reach_notification_service *service,
                                                          uint32_t id)
{
    return std::any_of(service->list_records.begin(), service->list_records.end(),
                       [id](const reach_notification_record &record) { return record.id == id; });
}

template <typename Matches>
static int32_t reach_notification_service_list_drop_locked(reach_notification_service *service,
                                                           Matches matches)
{
    auto kept = std::remove_if(service->list_records.begin(), service->list_records.end(),
                               [&matches](const reach_notification_record &record)
                               { return matches(record.id); });
    const int32_t dropped = kept != service->list_records.end();
    service->list_records.erase(kept, service->list_records.end());
    if (service->list_records.size() <= service->list_records.capacity() / 4)
    {
        service->list_records.shrink_to_fit();
    }
    return dropped;
}

static int32_t
reach_notification_service_list_insert_locked(reach_notification_service *service,
                                              const reach_notification_record *record)
{
    std::vector<reach_notification_record> &records = service->list_records;
    size_t at = 0;
    while (at < records.size() && records[at].created_unix_ms > record->created_unix_ms)
    {
        ++at;
    }
    if (at == REACH_NOTIFICATION_LIST_CAPACITY)
    {
        return 1;
    }
    int32_t trimmed = 0;
    if (records.size() == REACH_NOTIFICATION_LIST_CAPACITY)
    {
        reach_notification_id_set_drop(&service->missed, records.back().id);
        records.pop_back();
        trimmed = 1;
    }
    records.insert(records.begin() + static_cast<ptrdiff_t>(at), *record);
    return trimmed;
}

static int32_t reach_notification_service_begin_read_locked(reach_notification_service *service)
{
    if (service->turned_off || service->read_running || service->initial_read_pending)
    {
        return 0;
    }
    const int32_t replenish = service->list_open && service->replenish_needed &&
                              service->list_records.size() < REACH_NOTIFICATION_LIST_CAPACITY;
    if (!service->read_wanted && !replenish)
    {
        return 0;
    }
    service->read_wanted = 0;
    service->replenish_needed = 0;
    service->read_running = 1;
    return 1;
}

static int32_t
reach_notification_service_missed_visible_locked(const reach_notification_service *service)
{
    for (uint32_t index = 0; index < service->missed.count; ++index)
    {
        if (!reach_notification_id_set_has(&service->removing, service->missed.ids[index]))
        {
            return 1;
        }
    }
    return 0;
}

static void reach_notification_service_mark_missed_locked(reach_notification_service *service,
                                                          const reach_notification_record *record)
{
    if (service->turned_off || service->list_open ||
        (record->created_unix_ms != 0 && record->created_unix_ms <= service->seen_until_unix_ms) ||
        reach_notification_id_set_has(&service->removing, record->id) ||
        (service->list_status == REACH_NOTIFICATION_LIST_READY &&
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
    service->added_during_read.count = 0;
    service->removed_during_read.count = 0;
    ++service->list_generation;
}

static void reach_notification_service_fail_read_locked(reach_notification_service *service,
                                                        int32_t initial)
{
    reach_notification_service_clear_list_locked(service);
    service->list_status = service->turned_off ? REACH_NOTIFICATION_LIST_TURNED_OFF
                                               : REACH_NOTIFICATION_LIST_UNAVAILABLE;
    service->replenish_needed = 0;
    reach_notification_service_end_read_locked(service, initial);
}

static void reach_notification_service_remove_pending_id_locked(reach_notification_service *service,
                                                                uint32_t id)
{
    auto kept = std::remove_if(service->pending.begin(), service->pending.end(),
                               [id](const reach_notification_pending &entry)
                               { return entry.record.id == id; });
    service->pending.erase(kept, service->pending.end());
}

static void reach_notification_service_queue_card_record_locked(
    reach_notification_service *service, const reach_notification_record *record, int32_t held)
{
    reach_notification_service_remove_pending_id_locked(service, record->id);
    if (service->pending.size() == REACH_NOTIFICATION_PENDING_CAPACITY)
    {
        reach_notification_service_mark_missed_locked(service, &service->pending.front().record);
        service->dropped_held |= service->pending.front().held;
        ++service->dropped_count;
        service->pending.erase(service->pending.begin());
    }
    reach_notification_pending entry = {};
    entry.record = *record;
    entry.held = held;
    service->pending.push_back(entry);
}

static void reach_notification_service_queue_card_locked(reach_notification_service *service,
                                                         const reach_notification_record *record)
{
    reach_notification_service_queue_card_record_locked(service, record, service->held);
}

static int32_t reach_notification_service_drop_pending_locked(reach_notification_service *service,
                                                              uint32_t id)
{
    if (!service->enabled)
    {
        return 0;
    }
    const size_t before = service->pending.size();
    reach_notification_service_remove_pending_id_locked(service, id);
    const int32_t pending_removed = service->pending.size() != before;
    const int32_t card_present = reach_notification_id_set_has(&service->cards_removed, id);
    reach_notification_id_set_add(&service->cards_removed, id);
    return pending_removed || !card_present;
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
    const int32_t removing = reach_notification_id_set_has(&service->removing, id);
    reach_notification_id_set_drop(&service->missed, id);
    (void)reach_notification_service_list_drop_locked(service, [id](uint32_t listed)
                                                      { return listed == id; });
    service->replenish_needed |= reach_notification_service_list_insert_locked(service, record);
    ++service->list_generation;
    reach_notification_service_note_change_locked(service, id, 0);
    if (!removing)
    {
        if (service->enabled)
        {
            reach_notification_service_queue_card_locked(service, record);
        }
        else
        {
            reach_notification_service_mark_missed_locked(service, record);
        }
    }
    if (service->list_open)
    {
        service->read_wanted = 1;
    }
    return 1;
}

static int32_t reach_notification_service_lose(reach_notification_service *service, uint32_t id,
                                               int32_t *out_read_again)
{
    std::lock_guard<std::mutex> lock(service->mutex);
    const int32_t active_removing = reach_notification_id_set_has(&service->removing, id);
    const int32_t had_missed = reach_notification_service_missed_visible_locked(service);
    const int32_t cards_changed = reach_notification_service_drop_pending_locked(service, id);
    const int32_t list_changed = reach_notification_service_list_drop_locked(
        service, [id](uint32_t listed) { return listed == id; });
    reach_notification_id_set_drop(&service->missed, id);
    reach_notification_service_note_change_locked(service, id, 1);
    if (list_changed && !active_removing)
    {
        ++service->list_generation;
    }
    const int32_t read_again = reach_notification_service_begin_read_locked(service);
    if (out_read_again != nullptr)
    {
        *out_read_again = read_again;
    }
    return cards_changed || (list_changed && !active_removing) ||
           had_missed != reach_notification_service_missed_visible_locked(service);
}

static void reach_notification_service_send_read(reach_notification_service *service);
static void reach_notification_service_request_read(reach_notification_service *service);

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
        int32_t read_again = 0;
        const int32_t changed =
            reach_notification_service_lose(service, change->record.id, &read_again);
        if (changed)
        {
            reach_notification_service_notify(service);
        }
        if (read_again)
        {
            reach_notification_service_send_read(service);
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
    reach_notification_service_request_read(service);
}

static void reach_notification_service_merge_read_locked(reach_notification_service *service,
                                                         const reach_notification_list_read *read)
{
    const reach_notification_id_set &added = service->added_during_read;
    const reach_notification_id_set &removed = service->removed_during_read;
    int32_t trimmed = 0;
    (void)reach_notification_service_list_drop_locked(
        service,
        [service, &added](uint32_t id)
        {
            return !reach_notification_id_set_has(&added, id) &&
                   !reach_notification_id_set_has(&service->removing, id);
        });
    for (uint32_t index = 0; index < read->count; ++index)
    {
        const reach_notification_record *record = &read->records[index];
        if (reach_notification_id_set_has(&service->removing, record->id))
        {
            continue;
        }
        if (!reach_notification_id_set_has(&removed, record->id) &&
            !reach_notification_service_list_has_locked(service, record->id))
        {
            trimmed |= reach_notification_service_list_insert_locked(service, record);
        }
    }
    service->list_status = REACH_NOTIFICATION_LIST_READY;
    service->replenish_needed = read->dropped_count > 0 || trimmed;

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
    int32_t send_read = 0;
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
        send_read = reach_notification_service_begin_read_locked(service);
    }
    reach_notification_service_notify(service);
    if (send_read)
    {
        reach_notification_service_send_read(service);
    }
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
    int32_t send_read = 0;
    {
        std::lock_guard<std::mutex> lock(service->mutex);
        if (service->turned_off == !enabled)
        {
            return;
        }
        service->turned_off = !enabled;
        reach_notification_service_clear_list_locked(service);
        service->list_status = service->turned_off ? REACH_NOTIFICATION_LIST_TURNED_OFF
                                                   : REACH_NOTIFICATION_LIST_UNREAD;
        service->replenish_needed = 0;
        service->read_wanted = 0;
        ++service->list_generation;
        service->missed.count = 0;
        reach_notification_service_clear_pending_locked(service);
        service->dropped_count = 0;
        service->dropped_held = 0;
        if (!service->turned_off)
        {
            service->read_wanted = 1;
            send_read = reach_notification_service_begin_read_locked(service);
        }
    }
    reach_notification_service_notify(service);
    if (send_read)
    {
        reach_notification_service_send_read(service);
    }
}

static void reach_notification_service_finish_remove(reach_notification_service *service,
                                                     const uint32_t *ids,
                                                     const reach_result *results, uint32_t count)
{
    int32_t changed = 0;
    int32_t list_changed = 0;
    int32_t cards_changed = 0;
    int32_t send_read = 0;
    {
        std::lock_guard<std::mutex> lock(service->mutex);
        const int32_t had_missed = reach_notification_service_missed_visible_locked(service);
        for (uint32_t index = 0; index < count; ++index)
        {
            const uint32_t id = ids[index];
            if (!reach_notification_id_set_has(&service->removing, id))
            {
                continue;
            }
            reach_notification_id_set_drop(&service->removing, id);
            if (service->turned_off)
            {
                continue;
            }
            if (results != nullptr && results[index] == REACH_OK)
            {
                cards_changed |= reach_notification_service_drop_pending_locked(service, id);
                list_changed |= reach_notification_service_list_drop_locked(
                    service, [id](uint32_t listed) { return listed == id; });
                reach_notification_id_set_drop(&service->missed, id);
                reach_notification_service_note_change_locked(service, id, 1);
                continue;
            }
            if (reach_notification_service_list_has_locked(service, id))
            {
                list_changed = 1;
            }
        }
        if (list_changed)
        {
            ++service->list_generation;
        }
        changed = cards_changed || list_changed ||
                  had_missed != reach_notification_service_missed_visible_locked(service);
        send_read = reach_notification_service_begin_read_locked(service);
    }
    if (changed)
    {
        reach_notification_service_notify(service);
    }
    if (send_read)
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
    if (service == nullptr || ids == nullptr || results == nullptr || count == 0)
    {
        return;
    }
    reach_notification_service_finish_remove(service, ids, results, count);
}

static void reach_notification_service_finish_clear(reach_notification_service *service,
                                                    reach_result result)
{
    int32_t changed = 0;
    int32_t list_changed = 0;
    int32_t cards_changed = 0;
    int32_t send_read = 0;
    {
        std::lock_guard<std::mutex> lock(service->mutex);
        if (!service->clearing)
        {
            return;
        }
        service->clearing = 0;
        const int32_t had_missed = reach_notification_service_missed_visible_locked(service);
        const reach_notification_id_set cleared = service->clearing_ids;
        service->clearing_ids.count = 0;
        for (uint32_t index = 0; index < cleared.count; ++index)
        {
            const uint32_t id = cleared.ids[index];
            reach_notification_id_set_drop(&service->removing, id);
            if (service->turned_off)
            {
                continue;
            }
            if (result == REACH_OK)
            {
                cards_changed |= reach_notification_service_drop_pending_locked(service, id);
                list_changed |= reach_notification_service_list_drop_locked(
                    service, [id](uint32_t listed) { return listed == id; });
                reach_notification_id_set_drop(&service->missed, id);
                reach_notification_service_note_change_locked(service, id, 1);
                continue;
            }
            if (reach_notification_service_list_has_locked(service, id))
            {
                list_changed = 1;
            }
        }
        if (!service->turned_off && result == REACH_OK)
        {
            service->replenish_needed = 0;
            if (service->list_open)
            {
                service->read_wanted = 1;
            }
        }
        if (list_changed)
        {
            ++service->list_generation;
        }
        changed = cards_changed || list_changed ||
                  had_missed != reach_notification_service_missed_visible_locked(service);
        send_read = reach_notification_service_begin_read_locked(service);
    }
    if (changed)
    {
        reach_notification_service_notify(service);
    }
    if (send_read)
    {
        reach_notification_service_send_read(service);
    }
}

static void reach_notification_service_on_clear_finished_any_thread(void *user, reach_result result)
{
    reach_notification_service *service = static_cast<reach_notification_service *>(user);
    if (service == nullptr)
    {
        return;
    }
    reach_notification_service_finish_clear(service, result);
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
    if (!service->has_sound || service->sound_choice == REACH_CONFIG_NOTIFICATION_SOUND_NONE)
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
    service->has_listener = REACH_FLAT_PORT_PRESENT(service->listener, start);
    service->has_sound = REACH_FLAT_PORT_PRESENT(service->sound, play);
    *out_service = service;
    return REACH_OK;
}

reach_result reach_notification_service_start(reach_notification_service *service)
{
    REACH_ASSERT_UI_THREAD();
    if (service == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }
    if (service->listener_started)
    {
        return REACH_OK;
    }
    {
        std::lock_guard<std::mutex> lock(service->mutex);
        service->available = 0;
        reach_notification_service_clear_list_locked(service);
        service->list_status = service->turned_off ? REACH_NOTIFICATION_LIST_TURNED_OFF
                                                   : REACH_NOTIFICATION_LIST_UNREAD;
        ++service->list_generation;
        service->initial_read_pending = 1;
        service->read_running = 0;
        service->read_wanted = 0;
        service->replenish_needed = 0;
        service->added_during_read.count = 0;
        service->removed_during_read.count = 0;
    }
    if (!service->has_listener)
    {
        reach_log_info("notifications: unavailable");
        std::lock_guard<std::mutex> lock(service->mutex);
        reach_notification_service_fail_read_locked(service, 1);
        return REACH_OK;
    }

    reach_notification_listener_callbacks callbacks = {};
    callbacks.user = service;
    callbacks.changed_any_thread = reach_notification_service_on_change_any_thread;
    callbacks.list_read_any_thread = reach_notification_service_on_list_read_any_thread;
    callbacks.remove_finished_any_thread = reach_notification_service_on_remove_finished_any_thread;
    callbacks.clear_finished_any_thread = reach_notification_service_on_clear_finished_any_thread;
    callbacks.setting_changed_any_thread = reach_notification_service_on_setting_changed_any_thread;
    const reach_result result = service->listener.start(service->listener.userdata, &callbacks);
    if (result != REACH_OK)
    {
        reach_log_info("notifications: unavailable");
        std::lock_guard<std::mutex> lock(service->mutex);
        reach_notification_service_fail_read_locked(service, 1);
        return result;
    }
    service->listener_started = 1;
    service->available = 1;
    return REACH_OK;
}

void reach_notification_service_stop(reach_notification_service *service)
{
    REACH_ASSERT_UI_THREAD();
    if (service == nullptr)
    {
        return;
    }
    if (service->listener_started)
    {
        service->listener_started = 0;
        service->available = 0;
        service->listener.stop(service->listener.userdata);
    }
    service->available = 0;
    std::lock_guard<std::mutex> lock(service->mutex);
    service->removing.count = 0;
    service->clearing = 0;
    service->clearing_ids.count = 0;
    reach_notification_service_clear_pending_locked(service);
    service->dropped_count = 0;
    service->dropped_held = 0;
    service->cards_removed.count = 0;
    service->missed.count = 0;
    service->held = 0;
    service->turned_off = 0;
    service->initial_read_pending = 1;
    service->read_running = 0;
    service->read_wanted = 0;
    service->replenish_needed = 0;
    service->added_during_read.count = 0;
    service->removed_during_read.count = 0;
}

void reach_notification_service_destroy(reach_notification_service *service)
{
    REACH_ASSERT_UI_THREAD();
    if (service == nullptr)
    {
        return;
    }
    reach_notification_service_stop(service);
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
            const int32_t had_missed = reach_notification_service_missed_visible_locked(service);
            for (const reach_notification_pending &entry : service->pending)
            {
                reach_notification_service_mark_missed_locked(service, &entry.record);
            }
            missed_changed =
                had_missed != reach_notification_service_missed_visible_locked(service);
            reach_notification_service_clear_pending_locked(service);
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
        const int32_t had_missed = reach_notification_service_missed_visible_locked(service);
        out_batch->from_hold = service->dropped_held;
        const uint32_t pending_count = static_cast<uint32_t>(service->pending.size());
        for (uint32_t index = pending_count; index > 0; --index)
        {
            const reach_notification_pending &entry = service->pending[index - 1];
            out_batch->from_hold |= entry.held;
            if (out_batch->added_count < REACH_NOTIFICATION_BATCH_ADDED_CAPACITY)
            {
                out_batch->added[out_batch->added_count++] = entry.record;
                continue;
            }
            reach_notification_service_mark_missed_locked(service, &entry.record);
        }
        out_batch->folded_count = pending_count - out_batch->added_count + service->dropped_count;
        out_batch->removed_count = service->cards_removed.count;
        std::copy(service->cards_removed.ids,
                  service->cards_removed.ids + service->cards_removed.count,
                  out_batch->removed_ids);
        missed_changed = had_missed != reach_notification_service_missed_visible_locked(service);
        reach_notification_service_clear_pending_locked(service);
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
    int32_t send_read = 0;
    {
        std::lock_guard<std::mutex> lock(service->mutex);
        send_read = reach_notification_service_begin_read_locked(service);
    }
    if (send_read)
    {
        reach_notification_service_send_read(service);
    }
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
    out->status = service->list_status;
    out->count = 0;
    for (const reach_notification_record &record : service->list_records)
    {
        if (reach_notification_id_set_has(&service->removing, record.id))
        {
            continue;
        }
        out->records[out->count++] = record;
    }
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
        missed_changed = reach_notification_service_missed_visible_locked(service);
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
        const int32_t had_missed = reach_notification_service_missed_visible_locked(service);
        reach_notification_service_mark_missed_locked(service, record);
        missed_changed = had_missed != reach_notification_service_missed_visible_locked(service);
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
    return reach_notification_service_missed_visible_locked(service);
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
    int32_t changed = 0;
    {
        std::lock_guard<std::mutex> lock(service->mutex);
        const int32_t had_missed = reach_notification_service_missed_visible_locked(service);
        int32_t list_changed = 0;
        int32_t cards_changed = 0;
        for (uint32_t index = 0; index < count; ++index)
        {
            const uint32_t id = ids[index];
            if (reach_notification_id_set_has(&service->removing, id))
            {
                continue;
            }
            if (service->removing.count == REACH_NOTIFICATION_LIST_CAPACITY)
            {
                ++skipped_count;
                continue;
            }
            reach_notification_id_set_add(&service->removing, id);
            cards_changed |= reach_notification_service_drop_pending_locked(service, id);
            if (reach_notification_service_list_has_locked(service, id))
            {
                list_changed = 1;
            }
            requested[requested_count++] = id;
        }
        if (list_changed)
        {
            ++service->list_generation;
        }
        changed = list_changed || cards_changed ||
                  had_missed != reach_notification_service_missed_visible_locked(service);
    }
    if (changed)
    {
        reach_notification_service_notify(service);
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

void reach_notification_service_clear(reach_notification_service *service)
{
    REACH_ASSERT_UI_THREAD();
    if (service == nullptr || !service->available)
    {
        return;
    }
    int32_t changed = 0;
    int32_t start = 0;
    {
        std::lock_guard<std::mutex> lock(service->mutex);
        if (service->clearing || service->turned_off)
        {
            return;
        }
        service->clearing = 1;
        service->clearing_ids.count = 0;
        const int32_t had_missed = reach_notification_service_missed_visible_locked(service);
        int32_t list_changed = 0;
        int32_t cards_changed = 0;
        for (const reach_notification_record &record : service->list_records)
        {
            const uint32_t id = record.id;
            if (!reach_notification_id_set_has(&service->removing, id) &&
                service->removing.count < REACH_NOTIFICATION_LIST_CAPACITY)
            {
                reach_notification_id_set_add(&service->removing, id);
                reach_notification_id_set_add(&service->clearing_ids, id);
                list_changed = 1;
            }
            cards_changed |= reach_notification_service_drop_pending_locked(service, id);
        }
        uint32_t pending_ids[REACH_NOTIFICATION_PENDING_CAPACITY] = {};
        uint32_t pending_count = 0;
        for (const reach_notification_pending &entry : service->pending)
        {
            if (pending_count < REACH_NOTIFICATION_PENDING_CAPACITY)
            {
                pending_ids[pending_count++] = entry.record.id;
            }
        }
        for (uint32_t index = 0; index < pending_count; ++index)
        {
            const uint32_t id = pending_ids[index];
            if (!reach_notification_id_set_has(&service->removing, id) &&
                service->removing.count < REACH_NOTIFICATION_LIST_CAPACITY)
            {
                reach_notification_id_set_add(&service->removing, id);
                reach_notification_id_set_add(&service->clearing_ids, id);
            }
            cards_changed |= reach_notification_service_drop_pending_locked(service, id);
        }
        if (list_changed)
        {
            ++service->list_generation;
        }
        changed = list_changed || cards_changed ||
                  had_missed != reach_notification_service_missed_visible_locked(service);
        start = 1;
    }
    if (changed)
    {
        reach_notification_service_notify(service);
    }
    if (!start || service->listener.request_clear(service->listener.userdata) == REACH_OK)
    {
        return;
    }
    reach_log_error("notifications: clear request failed");
    reach_notification_service_finish_clear(service, REACH_ERROR);
}
