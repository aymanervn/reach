#include "search_file_rules_win32.h"

#include "reach/support/util.h"

static int32_t reach_windows_path_contains(const uint16_t *path, const char *fragment)
{
    if (path == nullptr || fragment == nullptr)
    {
        return 0;
    }
    for (size_t start = 0; path[start] != 0; ++start)
    {
        size_t index = 0;
        while (fragment[index] != 0 && path[start + index] != 0 &&
               reach_ascii_lower(path[start + index]) ==
                   reach_ascii_lower((uint16_t)fragment[index]))
        {
            ++index;
        }
        if (fragment[index] == 0)
        {
            return 1;
        }
    }
    return 0;
}

reach_windows_launch_class reach_windows_path_launch_class(const uint16_t *path)
{
    const uint16_t *extension = reach_search_extension(path);
    if (reach_search_extension_is(extension, ".exe"))
    {
        return REACH_WINDOWS_LAUNCH_EXE;
    }
    if (reach_search_extension_is(extension, ".msc"))
    {
        return REACH_WINDOWS_LAUNCH_MSC;
    }
    if (reach_search_extension_is(extension, ".msi"))
    {
        return REACH_WINDOWS_LAUNCH_MSI;
    }
    if (reach_search_extension_is(extension, ".cpl"))
    {
        return REACH_WINDOWS_LAUNCH_CPL;
    }
    if (reach_search_extension_is(extension, ".bat") ||
        reach_search_extension_is(extension, ".cmd"))
    {
        return REACH_WINDOWS_LAUNCH_SCRIPT;
    }
    return REACH_WINDOWS_LAUNCH_NONE;
}

static reach_search_location_rank reach_windows_path_location(const uint16_t *path)
{
    static const char *const transient_fragments[] = {
        "\\temp\\",   "\\$recycle.bin\\", "\\node_modules\\", "\\.cache\\",
        "\\winsxs\\", "\\packagecache\\", "\\installer\\",    "\\package cache\\",
        "\\.git\\",   "\\obj\\",          "\\.nuget\\"};
    static const char *const system_fragments[] = {"\\windows\\system32\\",
                                                   "\\windows\\syswow64\\"};
    static const char *const program_fragments[] = {"\\program files\\", "\\program files (x86)\\"};

    if (path == nullptr)
    {
        return REACH_SEARCH_LOCATION_OTHER;
    }

    for (size_t index = 0; index < sizeof(transient_fragments) / sizeof(transient_fragments[0]);
         ++index)
    {
        if (reach_windows_path_contains(path, transient_fragments[index]))
        {
            return REACH_SEARCH_LOCATION_TRANSIENT;
        }
    }
    for (size_t index = 0; index < sizeof(system_fragments) / sizeof(system_fragments[0]); ++index)
    {
        if (reach_windows_path_contains(path, system_fragments[index]))
        {
            return REACH_SEARCH_LOCATION_SYSTEM;
        }
    }
    for (size_t index = 0; index < sizeof(program_fragments) / sizeof(program_fragments[0]);
         ++index)
    {
        if (reach_windows_path_contains(path, program_fragments[index]))
        {
            return REACH_SEARCH_LOCATION_PROGRAMS;
        }
    }
    return REACH_SEARCH_LOCATION_OTHER;
}

int32_t reach_windows_path_can_elevate(const uint16_t *path)
{
    if (path == nullptr)
    {
        return 0;
    }
    switch (reach_windows_path_launch_class(path))
    {
    case REACH_WINDOWS_LAUNCH_EXE:
    case REACH_WINDOWS_LAUNCH_MSC:
    case REACH_WINDOWS_LAUNCH_SCRIPT:
        return !reach_windows_path_contains(path, "\\control.exe") &&
               !reach_windows_path_contains(path, "\\explorer.exe");
    default:
        return 0;
    }
}

reach_search_result_kind reach_windows_search_file_kind(const uint16_t *path, int32_t is_directory)
{
    if (is_directory)
    {
        return REACH_SEARCH_RESULT_FOLDER;
    }
    return reach_windows_path_launch_class(path) != REACH_WINDOWS_LAUNCH_NONE
               ? REACH_SEARCH_RESULT_APP
               : reach_search_kind_from_extension(path);
}

void reach_windows_search_describe_file(reach_search_candidate *file)
{
    file->kind = reach_windows_search_file_kind(file->path, file->is_directory);
    file->launch_rank = file->is_directory ? REACH_WINDOWS_LAUNCH_NONE
                                           : reach_windows_path_launch_class(file->path);
    file->location = reach_windows_path_location(file->path);
    file->can_elevate = !file->is_directory && reach_windows_path_can_elevate(file->path);
}

void reach_windows_search_describe_name(reach_search_name_entry *entry)
{
    entry->result_kind = entry->kind == REACH_SEARCH_NAME_SYSTEM_FILE
                             ? reach_windows_search_file_kind(entry->path, 0)
                             : REACH_SEARCH_RESULT_APP;
    entry->launch_rank = reach_windows_path_launch_class(entry->path);
    entry->location = reach_windows_path_location(entry->path);
    entry->can_elevate = entry->can_elevate || reach_windows_path_can_elevate(entry->path);
}
