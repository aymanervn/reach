#ifndef REACH_SUPPORT_SEARCH_CATALOG_H
#define REACH_SUPPORT_SEARCH_CATALOG_H

#include <stddef.h>
#include <stdint.h>

#include "reach/support/search_types.h"

#ifdef __cplusplus
extern "C"
{
#endif

    typedef struct reach_search_alias_entry
    {
        const char *display;
        const char *target;
        const char *arguments;
        const char *aliases;
    } reach_search_alias_entry;

    typedef enum reach_search_name_kind
    {
        REACH_SEARCH_NAME_TOOL = 0,
        REACH_SEARCH_NAME_PAGE = 1,
        REACH_SEARCH_NAME_APP = 2,
        REACH_SEARCH_NAME_SYSTEM_FILE = 3
    } reach_search_name_kind;

    typedef struct reach_search_name_entry
    {
        uint16_t name[REACH_SEARCH_RESULT_NAME_CAPACITY];
        uint16_t path[REACH_SEARCH_RESULT_PATH_CAPACITY];
        uint16_t arguments[REACH_SEARCH_RESULT_ARGUMENTS_CAPACITY];
        uint16_t app_user_model_id[REACH_SEARCH_RESULT_PATH_CAPACITY];
        uint16_t icon_ref[REACH_SEARCH_RESULT_PATH_CAPACITY];
        uint16_t publisher[REACH_SEARCH_RESULT_NAME_CAPACITY];
        reach_search_name_kind kind;
        size_t alias_index;
        int32_t has_alias;
        int32_t can_elevate;
        int32_t packaged;
        int32_t system_app;
    } reach_search_name_entry;

    int32_t reach_search_name_match(const reach_search_name_entry *entry, const uint16_t *query,
                                    reach_search_candidate *out_candidate);

    size_t reach_search_alias_count(void);
    const reach_search_alias_entry *reach_search_alias_at(size_t index);
    reach_search_match_tier reach_search_alias_match(const reach_search_alias_entry *entry,
                                                     const uint16_t *query);

#ifdef __cplusplus
}
#endif

#endif
