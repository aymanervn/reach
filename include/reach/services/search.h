#ifndef REACH_SERVICES_SEARCH_H
#define REACH_SERVICES_SEARCH_H

#include <stdint.h>

#include "reach/core/search.h"
#include "reach/ports/search_provider.h"

#ifdef __cplusplus
extern "C"
{
#endif

#define REACH_SEARCH_MERGE_CAPACITY (REACH_SEARCH_MAX_RESULTS * 2)

    typedef struct reach_search_service reach_search_service;

    reach_search_match_tier reach_search_match_name(const uint16_t *name, const uint16_t *query);
    size_t reach_search_merge_candidates(const uint16_t *query, const reach_search_candidate *names,
                                         size_t name_count, const reach_search_candidate *files,
                                         size_t file_count,
                                         reach_search_candidate out[REACH_SEARCH_MERGE_CAPACITY]);

    reach_result reach_search_service_create(reach_search_provider_port provider,
                                             void (*notify_any_thread)(void *user),
                                             void *notify_user, reach_search_service **out_service);
    void reach_search_service_destroy(reach_search_service *service);

    void reach_search_service_stop(reach_search_service *service);

    reach_result reach_search_service_refresh_names(reach_search_service *service);

    reach_result reach_search_service_submit(reach_search_service *service, const uint16_t *query,
                                             reach_search_category category, uint32_t generation);

    void reach_search_service_cancel(reach_search_service *service);

    size_t reach_search_service_match_names_category(reach_search_service *service,
                                                     const uint16_t *query,
                                                     reach_search_category category,
                                                     reach_search_candidate *out_results,
                                                     size_t capacity);

    int32_t reach_search_service_take_names(reach_search_service *service, uint32_t *out_generation,
                                            reach_search_candidate *out_results, size_t *out_count);

    int32_t reach_search_service_take_files(reach_search_service *service, uint32_t *out_generation,
                                            reach_search_candidate *out_results, size_t *out_count,
                                            int32_t *out_error);

#ifdef __cplusplus
}
#endif

#endif
