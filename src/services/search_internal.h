#ifndef REACH_SEARCH_INTERNAL_H
#define REACH_SEARCH_INTERNAL_H

#include "reach/core/search.h"

#ifdef __cplusplus
extern "C"
{
#endif

#define REACH_SEARCH_RANK_CANDIDATE_CAP 1024

    size_t reach_search_match_stem_length(const uint16_t *name);
    size_t reach_search_rank_candidates(const uint16_t *query, reach_search_candidate *candidates,
                                        size_t candidate_count, size_t max_results);
    int32_t reach_search_name_match(const reach_search_name_entry *entry, const uint16_t *query,
                                    reach_search_candidate *out_candidate);
    reach_search_match_tier reach_search_alias_match(const reach_search_alias_entry *entry,
                                                     const uint16_t *query);

#ifdef __cplusplus
}
#endif

#endif
