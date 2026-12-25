#ifndef REACH_SEARCH_CATALOG_INTERNAL_H
#define REACH_SEARCH_CATALOG_INTERNAL_H

#include "reach/ports/search_provider.h"
#include "reach/support/util.h"

#ifdef __cplusplus
extern "C"
{
#endif

    reach_result reach_windows_list_search_names(reach_search_name_visit visit, void *user);

#ifdef __cplusplus
}
#endif

#endif
