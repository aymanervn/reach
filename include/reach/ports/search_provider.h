#ifndef REACH_PORTS_SEARCH_PROVIDER_H
#define REACH_PORTS_SEARCH_PROVIDER_H

#include <stddef.h>
#include <stdint.h>

#include "reach/support/search_catalog.h"
#include "reach/support/search_types.h"
#include "reach/support/util.h"

#ifdef __cplusplus
extern "C"
{
#endif

    typedef struct reach_search_provider reach_search_provider;

    typedef void (*reach_search_name_visit)(void *user, const reach_search_name_entry *entry);

    typedef int32_t (*reach_search_file_visit)(void *user, const reach_search_candidate *file);

    typedef struct reach_search_provider_ops
    {
        reach_result (*list_names)(reach_search_provider *provider, reach_search_name_visit visit,
                                   void *user);
        reach_result (*query)(reach_search_provider *provider, const uint16_t *query,
                              reach_search_category category, reach_search_file_visit visit,
                              void *user);
        void (*fill_details)(reach_search_provider *provider, reach_search_candidate *file);
        void (*destroy)(reach_search_provider *provider);
    } reach_search_provider_ops;

    typedef struct reach_search_provider_port
    {
        reach_search_provider *provider;
        reach_search_provider_ops ops;
    } reach_search_provider_port;

#ifdef __cplusplus
}
#endif

#endif
