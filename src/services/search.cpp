#include "reach/services/search.h"

#include "search_internal.h"

#include "reach/ports/port_contract.h"
#include "reach/support/util.h"

#include <condition_variable>
#include <memory>
#include <mutex>
#include <new>
#include <thread>
#include <vector>

typedef std::vector<reach_search_name_entry> reach_search_name_list;

struct reach_search_lane
{
    std::thread thread;
    std::condition_variable cv;
    int32_t started = 0;
    int32_t pending = 0;
    uint32_t pending_generation = 0;
    uint16_t pending_query[REACH_MAX_SEARCH_CHARS + 1] = {};
    reach_search_category pending_category = REACH_SEARCH_CATEGORY_ALL;
    int32_t completed = 0;
    uint32_t completed_generation = 0;
    std::vector<reach_search_candidate> completed_results;
    size_t completed_count = 0;
    int32_t completed_error = 0;
};

struct reach_search_service
{
    reach_search_provider_port provider;
    int32_t has_provider = 0;

    void (*notify)(void *user);
    void *notify_user;

    std::mutex mutex;
    int32_t stop = 0;
    reach_search_lane names;
    reach_search_lane files;

    std::thread list_thread;
    std::condition_variable list_cv;
    int32_t list_started = 0;
    int32_t list_pending = 0;
    std::shared_ptr<const reach_search_name_list> list;
};

static void reach_search_service_add_name(void *user, const reach_search_name_entry *entry)
{
    static_cast<reach_search_name_list *>(user)->push_back(*entry);
}

static void reach_search_service_list_main(reach_search_service *service)
{
    for (;;)
    {
        {
            std::unique_lock<std::mutex> lock(service->mutex);
            service->list_cv.wait(lock,
                                  [service]() { return service->stop || service->list_pending; });
            if (service->stop)
            {
                return;
            }
            service->list_pending = 0;
        }

        auto list = std::make_shared<reach_search_name_list>();
        if (service->has_provider)
        {
            (void)service->provider.ops.list_names(service->provider.provider,
                                                   reach_search_service_add_name, list.get());
        }

        std::lock_guard<std::mutex> lock(service->mutex);
        if (service->list == nullptr || !list->empty())
        {
            service->list = std::move(list);
        }
        service->names.cv.notify_one();
    }
}

static size_t reach_search_service_match(const reach_search_name_list &list, const uint16_t *query,
                                         reach_search_category category,
                                         reach_search_candidate *out_results, size_t capacity)
{
    std::vector<reach_search_candidate> matches;
    for (const reach_search_name_entry &entry : list)
    {
        reach_search_candidate candidate = {};
        if (reach_search_name_match(&entry, query, &candidate) &&
            reach_search_category_includes(category, &candidate))
        {
            matches.push_back(candidate);
        }
    }
    size_t count = reach_search_rank_candidates(query, matches.data(), matches.size(), capacity);
    for (size_t index = 0; index < count; ++index)
    {
        out_results[index] = matches[index];
    }
    return count;
}

static int32_t reach_search_service_add_file(void *user, const reach_search_candidate *file)
{
    auto *files = static_cast<std::vector<reach_search_candidate> *>(user);
    for (const reach_search_candidate &listed : *files)
    {
        if (reach_path_equals(listed.path, file->path))
        {
            return 1;
        }
    }
    files->push_back(*file);
    return files->size() < REACH_SEARCH_RANK_CANDIDATE_CAP;
}

static void reach_search_service_query_files(reach_search_service *service, const uint16_t *query,
                                             reach_search_category category,
                                             reach_search_candidate *out_results, size_t *out_count,
                                             int32_t *out_error)
{
    *out_count = 0;
    *out_error = 0;
    if (query[0] == 0 || category == REACH_SEARCH_CATEGORY_APPS || !service->has_provider)
    {
        return;
    }

    std::vector<reach_search_candidate> files;
    files.reserve(REACH_SEARCH_RANK_CANDIDATE_CAP / 2);
    if (service->provider.ops.query(service->provider.provider, query, category,
                                    reach_search_service_add_file, &files) != REACH_OK)
    {
        *out_error = 1;
        return;
    }

    size_t count =
        reach_search_rank_candidates(query, files.data(), files.size(), REACH_SEARCH_MAX_RESULTS);
    size_t write_index = 0;
    for (size_t index = 0; index < count; ++index)
    {
        reach_search_candidate *out = &out_results[write_index];
        *out = files[index];
        service->provider.ops.fill_details(service->provider.provider, out);
        reach_copy_utf16(out->icon_ref, REACH_SEARCH_RESULT_PATH_CAPACITY, out->path);
        if (reach_search_category_includes(category, out))
        {
            ++write_index;
        }
    }
    *out_count = write_index;
}

static void reach_search_service_lane_main(reach_search_service *service, reach_search_lane *lane)
{
    const bool names = lane == &service->names;
    std::unique_ptr<reach_search_candidate[]> results(
        new (std::nothrow) reach_search_candidate[REACH_SEARCH_MAX_RESULTS]);
    if (results == nullptr)
    {
        return;
    }
    for (;;)
    {
        uint32_t generation = 0;
        uint16_t query[REACH_MAX_SEARCH_CHARS + 1] = {};
        reach_search_category category = REACH_SEARCH_CATEGORY_ALL;
        std::shared_ptr<const reach_search_name_list> list;
        {
            std::unique_lock<std::mutex> lock(service->mutex);
            lane->cv.wait(lock,
                          [&]()
                          {
                              return service->stop ||
                                     (lane->pending && (!names || service->list != nullptr));
                          });
            if (service->stop)
            {
                return;
            }
            generation = lane->pending_generation;
            reach_copy_utf16(query, REACH_MAX_SEARCH_CHARS + 1, lane->pending_query);
            category = lane->pending_category;
            lane->pending = 0;
            list = service->list;
        }

        for (size_t index = 0; index < REACH_SEARCH_MAX_RESULTS; ++index)
        {
            results[index] = {};
        }
        size_t count = 0;
        int32_t error = 0;
        if (names)
        {
            count = reach_search_service_match(*list, query, category, results.get(),
                                               REACH_SEARCH_MAX_RESULTS);
        }
        else
        {
            reach_search_service_query_files(service, query, category, results.get(), &count,
                                             &error);
        }

        void (*notify)(void *user) = nullptr;
        void *notify_user = nullptr;
        {
            std::lock_guard<std::mutex> lock(service->mutex);
            if (!service->stop)
            {
                lane->completed_generation = generation;
                lane->completed_count = count;
                lane->completed_error = error;
                lane->completed_results.assign(results.get(), results.get() + count);
                lane->completed = 1;
                notify = service->notify;
                notify_user = service->notify_user;
            }
        }

        if (notify != nullptr)
        {
            notify(notify_user);
        }
    }
}

reach_result reach_search_service_create(reach_search_provider_port provider,
                                         void (*notify_any_thread)(void *user), void *notify_user,
                                         reach_search_service **out_service)
{
    REACH_ASSERT_UI_THREAD();
    if (out_service == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }
    reach_search_service *service = new (std::nothrow) reach_search_service();
    if (service == nullptr)
    {
        return REACH_ERROR;
    }
    service->provider = provider;
    service->has_provider = REACH_PORT_PRESENT(service->provider);
    service->notify = notify_any_thread;
    service->notify_user = notify_user;
    *out_service = service;
    return REACH_OK;
}

void reach_search_service_destroy(reach_search_service *service)
{
    REACH_ASSERT_UI_THREAD();
    if (service == nullptr)
    {
        return;
    }
    reach_search_service_stop(service);
    delete service;
}

static void reach_search_service_join_lane(reach_search_lane *lane)
{
    if (lane->thread.joinable())
    {
        lane->thread.join();
    }
    lane->started = 0;
    lane->pending = 0;
    lane->completed = 0;
    lane->completed_count = 0;
    std::vector<reach_search_candidate>().swap(lane->completed_results);
}

void reach_search_service_stop(reach_search_service *service)
{
    REACH_ASSERT_UI_THREAD();
    if (service == nullptr)
    {
        return;
    }

    {
        std::lock_guard<std::mutex> lock(service->mutex);
        service->stop = 1;
    }
    service->list_cv.notify_one();
    service->names.cv.notify_one();
    service->files.cv.notify_one();

    reach_search_service_join_lane(&service->names);
    reach_search_service_join_lane(&service->files);
    if (service->list_thread.joinable())
    {
        service->list_thread.join();
    }
    service->list_started = 0;
    service->list_pending = 0;
    service->stop = 0;
}

static reach_result reach_search_service_start_lane(reach_search_service *service,
                                                    reach_search_lane *lane)
{
    if (lane->started)
    {
        return REACH_OK;
    }
    try
    {
        lane->thread = std::thread(reach_search_service_lane_main, service, lane);
    }
    catch (...)
    {
        return REACH_ERROR;
    }
    lane->started = 1;
    return REACH_OK;
}

reach_result reach_search_service_refresh_names(reach_search_service *service)
{
    REACH_ASSERT_UI_THREAD();
    if (service == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }
    if (!service->list_started)
    {
        try
        {
            service->list_thread = std::thread(reach_search_service_list_main, service);
        }
        catch (...)
        {
            return REACH_ERROR;
        }
        service->list_started = 1;
    }
    {
        std::lock_guard<std::mutex> lock(service->mutex);
        service->list_pending = 1;
    }
    service->list_cv.notify_one();
    return REACH_OK;
}

reach_result reach_search_service_submit(reach_search_service *service, const uint16_t *query,
                                         reach_search_category category, uint32_t generation)
{
    REACH_ASSERT_UI_THREAD();
    if (service == nullptr || query == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }

    reach_result result =
        service->list_started ? REACH_OK : reach_search_service_refresh_names(service);
    if (result == REACH_OK)
    {
        result = reach_search_service_start_lane(service, &service->names);
    }
    if (result == REACH_OK)
    {
        result = reach_search_service_start_lane(service, &service->files);
    }
    if (result != REACH_OK)
    {
        return result;
    }

    {
        std::lock_guard<std::mutex> lock(service->mutex);
        for (reach_search_lane *lane : {&service->names, &service->files})
        {
            lane->pending_generation = generation;
            reach_copy_utf16(lane->pending_query, REACH_MAX_SEARCH_CHARS + 1, query);
            lane->pending_category = category;
            lane->pending = 1;
        }
    }
    service->names.cv.notify_one();
    service->files.cv.notify_one();
    return REACH_OK;
}

void reach_search_service_cancel(reach_search_service *service)
{
    REACH_ASSERT_UI_THREAD();
    if (service == nullptr)
    {
        return;
    }
    std::lock_guard<std::mutex> lock(service->mutex);
    for (reach_search_lane *lane : {&service->names, &service->files})
    {
        lane->pending = 0;
        lane->pending_query[0] = 0;
        lane->completed = 0;
        lane->completed_count = 0;
        std::vector<reach_search_candidate>().swap(lane->completed_results);
    }
}

static size_t reach_search_service_match_names_at(reach_search_service *service,
                                                  const uint16_t *query,
                                                  reach_search_category category,
                                                  reach_search_candidate *out_results,
                                                  size_t capacity)
{
    REACH_ASSERT_UI_THREAD();
    if (service == nullptr || query == nullptr || query[0] == 0 || out_results == nullptr)
    {
        return 0;
    }
    std::shared_ptr<const reach_search_name_list> list;
    {
        std::lock_guard<std::mutex> lock(service->mutex);
        list = service->list;
    }
    return list != nullptr
               ? reach_search_service_match(*list, query, category, out_results, capacity)
               : 0;
}

size_t reach_search_service_match_names_category(reach_search_service *service,
                                                 const uint16_t *query,
                                                 reach_search_category category,
                                                 reach_search_candidate *out_results,
                                                 size_t capacity)
{
    return reach_search_service_match_names_at(service, query, category, out_results, capacity);
}

static int32_t reach_search_service_take(reach_search_service *service, reach_search_lane *lane,
                                         uint32_t *out_generation,
                                         reach_search_candidate *out_results, size_t *out_count,
                                         int32_t *out_error)
{
    if (out_generation == nullptr || out_results == nullptr || out_count == nullptr)
    {
        return 0;
    }

    std::lock_guard<std::mutex> lock(service->mutex);
    if (!lane->completed)
    {
        return 0;
    }
    *out_generation = lane->completed_generation;
    *out_count = lane->completed_count;
    if (out_error != nullptr)
    {
        *out_error = lane->completed_error;
    }
    for (size_t index = 0; index < lane->completed_count; ++index)
    {
        out_results[index] = lane->completed_results[index];
    }
    lane->completed = 0;
    lane->completed_count = 0;
    std::vector<reach_search_candidate>().swap(lane->completed_results);
    return 1;
}

int32_t reach_search_service_take_names(reach_search_service *service, uint32_t *out_generation,
                                        reach_search_candidate *out_results, size_t *out_count)
{
    REACH_ASSERT_UI_THREAD();
    return service != nullptr ? reach_search_service_take(service, &service->names, out_generation,
                                                          out_results, out_count, nullptr)
                              : 0;
}

int32_t reach_search_service_take_files(reach_search_service *service, uint32_t *out_generation,
                                        reach_search_candidate *out_results, size_t *out_count,
                                        int32_t *out_error)
{
    REACH_ASSERT_UI_THREAD();
    return service != nullptr ? reach_search_service_take(service, &service->files, out_generation,
                                                          out_results, out_count, out_error)
                              : 0;
}
