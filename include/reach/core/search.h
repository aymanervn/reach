#ifndef REACH_CORE_SEARCH_H
#define REACH_CORE_SEARCH_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

#define REACH_MAX_SEARCH_CHARS 255
#define REACH_SEARCH_RESULT_NAME_CAPACITY 128
#define REACH_SEARCH_RESULT_PATH_CAPACITY 260
#define REACH_SEARCH_RESULT_ARGUMENTS_CAPACITY 128
#define REACH_SEARCH_MAX_RESULTS 50
#define REACH_SEARCH_LAUNCH_RANK_BEST 5

    typedef enum reach_search_result_kind
    {
        REACH_SEARCH_RESULT_APP = 0,
        REACH_SEARCH_RESULT_FOLDER = 1,
        REACH_SEARCH_RESULT_PHOTO = 2,
        REACH_SEARCH_RESULT_VIDEO = 3,
        REACH_SEARCH_RESULT_MUSIC = 4,
        REACH_SEARCH_RESULT_DOCUMENT = 5,
        REACH_SEARCH_RESULT_FILE = 6
    } reach_search_result_kind;

    typedef enum reach_search_source
    {
        REACH_SEARCH_SOURCE_INDEX = 0,
        REACH_SEARCH_SOURCE_SYSTEM_FILE = 1,
        REACH_SEARCH_SOURCE_NAME = 2
    } reach_search_source;

    typedef enum reach_search_match_tier
    {
        REACH_SEARCH_MATCH_NONE = 0,
        REACH_SEARCH_MATCH_PATH = 1,
        REACH_SEARCH_MATCH_SUBSTRING = 2,
        REACH_SEARCH_MATCH_WORD_PREFIX = 3,
        REACH_SEARCH_MATCH_PREFIX = 4,
        REACH_SEARCH_MATCH_EXACT = 5
    } reach_search_match_tier;

    typedef enum reach_search_category
    {
        REACH_SEARCH_CATEGORY_ALL = 0,
        REACH_SEARCH_CATEGORY_APPS = 1,
        REACH_SEARCH_CATEGORY_EXECUTABLES = 2,
        REACH_SEARCH_CATEGORY_DOCUMENTS = 3,
        REACH_SEARCH_CATEGORY_IMAGES = 4,
        REACH_SEARCH_CATEGORY_VIDEOS = 5,
        REACH_SEARCH_CATEGORY_MUSIC = 6,
        REACH_SEARCH_CATEGORY_FILES = 7,
        REACH_SEARCH_CATEGORY_LAYOUTS = 8,
        REACH_SEARCH_CATEGORY_COUNT = 9
    } reach_search_category;

    typedef enum reach_search_location_rank
    {
        REACH_SEARCH_LOCATION_TRANSIENT = 0,
        REACH_SEARCH_LOCATION_OTHER = 1,
        REACH_SEARCH_LOCATION_PROGRAMS = 2,
        REACH_SEARCH_LOCATION_SYSTEM = 3
    } reach_search_location_rank;

    typedef struct reach_search_candidate
    {
        uint16_t name[REACH_SEARCH_RESULT_NAME_CAPACITY];
        uint16_t path[REACH_SEARCH_RESULT_PATH_CAPACITY];
        uint16_t arguments[REACH_SEARCH_RESULT_ARGUMENTS_CAPACITY];
        uint16_t app_user_model_id[REACH_SEARCH_RESULT_PATH_CAPACITY];
        uint16_t icon_ref[REACH_SEARCH_RESULT_PATH_CAPACITY];
        uint16_t publisher[REACH_SEARCH_RESULT_NAME_CAPACITY];
        uint16_t type_name[REACH_SEARCH_RESULT_NAME_CAPACITY];
        reach_search_result_kind kind;
        int32_t source;
        int32_t match_tier;
        int32_t matched_alias;
        int32_t pinned;
        int32_t is_directory;
        int32_t can_elevate;
        int32_t packaged;
        int32_t system_app;
        int32_t launch_rank;
        int32_t location;
        int32_t score;
    } reach_search_candidate;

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
        reach_search_result_kind result_kind;
        const reach_search_alias_entry *alias;
        int32_t can_elevate;
        int32_t packaged;
        int32_t system_app;
        int32_t launch_rank;
        int32_t location;
    } reach_search_name_entry;

    const uint16_t *reach_search_file_name(const uint16_t *path);
    const uint16_t *reach_search_extension(const uint16_t *path);
    int32_t reach_search_extension_is(const uint16_t *extension, const char *expected);
    reach_search_result_kind reach_search_kind_from_extension(const uint16_t *path);
    reach_search_category reach_search_candidate_category(const reach_search_candidate *candidate);
    int32_t reach_search_category_includes(reach_search_category category,
                                           const reach_search_candidate *candidate);
    int32_t reach_search_candidate_suggestable(const reach_search_candidate *candidate);

#ifdef __cplusplus
}
#endif

#endif
