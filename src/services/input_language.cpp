#include "reach/services/input_language.h"

#include "reach/ports/port_contract.h"

#include <new>

struct reach_input_language_service
{
    reach_input_language_port source;
    int32_t has_source;
    reach_input_language_snapshot snapshot;
};

reach_result reach_input_language_service_create(reach_input_language_port source,
                                                 reach_input_language_service **out_service)
{
    REACH_ASSERT_UI_THREAD();
    if (out_service == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }

    reach_input_language_service *service = new (std::nothrow) reach_input_language_service();
    if (service == nullptr)
    {
        return REACH_ERROR;
    }

    service->source = source;
    service->has_source = REACH_PORT_PRESENT(service->source);
    *out_service = service;
    return REACH_OK;
}

void reach_input_language_service_destroy(reach_input_language_service *service)
{
    REACH_ASSERT_UI_THREAD();
    if (service != nullptr && service->has_source)
    {
        service->source.ops.destroy(service->source.language);
    }
    delete service;
}

reach_result
reach_input_language_service_start_watching(reach_input_language_service *service,
                                            reach_input_language_changed_callback callback,
                                            void *user)
{
    REACH_ASSERT_UI_THREAD();
    if (service == nullptr || !service->has_source)
    {
        return REACH_ERROR;
    }
    return service->source.ops.start_watching(service->source.language, callback, user);
}

void reach_input_language_service_stop_watching(reach_input_language_service *service)
{
    REACH_ASSERT_UI_THREAD();
    if (service != nullptr && service->has_source)
    {
        service->source.ops.stop_watching(service->source.language);
    }
}

int32_t reach_input_language_service_refresh(reach_input_language_service *service,
                                             reach_window_id foreground_window)
{
    REACH_ASSERT_UI_THREAD();
    if (service == nullptr || !service->has_source)
    {
        return 0;
    }

    reach_input_language_state state = {};
    if (service->source.ops.get_state(service->source.language, foreground_window, &state) !=
        REACH_OK)
    {
        return 0;
    }

    int32_t changed = !service->snapshot.valid;
    for (size_t index = 0; index < 8 && !changed; ++index)
    {
        changed = service->snapshot.code[index] != state.code[index];
    }
    if (!changed)
    {
        return 0;
    }

    reach_copy_utf16(service->snapshot.code, 8, state.code);
    service->snapshot.valid = 1;
    return 1;
}

reach_result reach_input_language_service_cycle_next(reach_input_language_service *service,
                                                     reach_window_id foreground_window)
{
    REACH_ASSERT_UI_THREAD();
    if (service == nullptr || !service->has_source)
    {
        return REACH_OK;
    }

    return service->source.ops.cycle_next(service->source.language, foreground_window);
}

void reach_input_language_service_snapshot_take(const reach_input_language_service *service,
                                                reach_input_language_snapshot *out_snapshot)
{
    REACH_ASSERT_UI_THREAD();
    if (out_snapshot == nullptr)
    {
        return;
    }
    *out_snapshot = service != nullptr ? service->snapshot : reach_input_language_snapshot{};
}
