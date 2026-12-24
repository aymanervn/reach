#ifndef REACH_SEARCH_FILE_RULES_WIN32_H
#define REACH_SEARCH_FILE_RULES_WIN32_H

#include "reach/support/search_catalog.h"
#include "reach/support/search_types.h"

typedef enum reach_windows_launch_class
{
    REACH_WINDOWS_LAUNCH_NONE = 0,
    REACH_WINDOWS_LAUNCH_SCRIPT = 1,
    REACH_WINDOWS_LAUNCH_CPL = 2,
    REACH_WINDOWS_LAUNCH_MSI = 3,
    REACH_WINDOWS_LAUNCH_MSC = 4,
    REACH_WINDOWS_LAUNCH_EXE = REACH_SEARCH_LAUNCH_RANK_BEST
} reach_windows_launch_class;

reach_windows_launch_class reach_windows_path_launch_class(const uint16_t *path);
int32_t reach_windows_path_can_elevate(const uint16_t *path);
reach_search_result_kind reach_windows_search_file_kind(const uint16_t *path, int32_t is_directory);
void reach_windows_search_describe_file(reach_search_candidate *file);
void reach_windows_search_describe_name(reach_search_name_entry *entry);

#endif
