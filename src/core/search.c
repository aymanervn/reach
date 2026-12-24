#include "reach/core/search.h"

#include "reach/support/util.h"

const uint16_t *reach_search_file_name(const uint16_t *path)
{
    const uint16_t *name = path;
    if (path == NULL)
    {
        return NULL;
    }
    for (const uint16_t *scan = path; *scan != 0; ++scan)
    {
        if (*scan == '\\' || *scan == '/')
        {
            name = scan + 1;
        }
    }
    return name;
}

const uint16_t *reach_search_extension(const uint16_t *path)
{
    const uint16_t *name = reach_search_file_name(path);
    const uint16_t *extension = NULL;
    if (name == NULL)
    {
        return NULL;
    }
    for (const uint16_t *scan = name; *scan != 0; ++scan)
    {
        if (*scan == '.')
        {
            extension = scan;
        }
    }
    return extension;
}

int32_t reach_search_extension_is(const uint16_t *extension, const char *expected)
{
    if (extension == NULL || expected == NULL)
    {
        return 0;
    }
    size_t index = 0;
    while (extension[index] != 0 && expected[index] != 0)
    {
        if (reach_ascii_lower(extension[index]) != reach_ascii_lower((uint16_t)expected[index]))
        {
            return 0;
        }
        ++index;
    }
    return extension[index] == 0 && expected[index] == 0;
}

static int32_t reach_search_extension_in(const uint16_t *extension, const char *const *values,
                                         size_t count)
{
    for (size_t index = 0; index < count; ++index)
    {
        if (reach_search_extension_is(extension, values[index]))
        {
            return 1;
        }
    }
    return 0;
}

reach_search_result_kind reach_search_kind_from_extension(const uint16_t *path)
{
    static const char *const photo_extensions[] = {".png", ".jpg", ".jpeg", ".webp",
                                                   ".gif", ".bmp", ".tif",  ".tiff"};
    static const char *const video_extensions[] = {".mp4", ".mkv", ".mov", ".avi", ".webm", ".wmv"};
    static const char *const music_extensions[] = {".mp3", ".wav", ".flac", ".aac",
                                                   ".ogg", ".m4a", ".wma"};
    static const char *const document_extensions[] = {".pdf", ".doc",  ".docx", ".xls", ".xlsx",
                                                      ".ppt", ".pptx", ".txt",  ".rtf", ".md"};

    const uint16_t *extension = reach_search_extension(path);
    if (reach_search_extension_in(extension, photo_extensions,
                                  sizeof(photo_extensions) / sizeof(photo_extensions[0])))
    {
        return REACH_SEARCH_RESULT_PHOTO;
    }
    if (reach_search_extension_in(extension, video_extensions,
                                  sizeof(video_extensions) / sizeof(video_extensions[0])))
    {
        return REACH_SEARCH_RESULT_VIDEO;
    }
    if (reach_search_extension_in(extension, music_extensions,
                                  sizeof(music_extensions) / sizeof(music_extensions[0])))
    {
        return REACH_SEARCH_RESULT_MUSIC;
    }
    if (reach_search_extension_in(extension, document_extensions,
                                  sizeof(document_extensions) / sizeof(document_extensions[0])))
    {
        return REACH_SEARCH_RESULT_DOCUMENT;
    }
    return REACH_SEARCH_RESULT_FILE;
}

reach_search_category reach_search_candidate_category(const reach_search_candidate *candidate)
{
    REACH_ASSERT(candidate != NULL);
    if (candidate->source == REACH_SEARCH_SOURCE_NAME)
    {
        return REACH_SEARCH_CATEGORY_APPS;
    }
    switch (candidate->kind)
    {
    case REACH_SEARCH_RESULT_APP:
        return REACH_SEARCH_CATEGORY_EXECUTABLES;
    case REACH_SEARCH_RESULT_DOCUMENT:
        return REACH_SEARCH_CATEGORY_DOCUMENTS;
    case REACH_SEARCH_RESULT_PHOTO:
        return REACH_SEARCH_CATEGORY_IMAGES;
    case REACH_SEARCH_RESULT_VIDEO:
        return REACH_SEARCH_CATEGORY_VIDEOS;
    case REACH_SEARCH_RESULT_MUSIC:
        return REACH_SEARCH_CATEGORY_MUSIC;
    case REACH_SEARCH_RESULT_FOLDER:
    case REACH_SEARCH_RESULT_FILE:
    default:
        return REACH_SEARCH_CATEGORY_FILES;
    }
}

int32_t reach_search_category_includes(reach_search_category category,
                                       const reach_search_candidate *candidate)
{
    return category == REACH_SEARCH_CATEGORY_ALL ||
           reach_search_candidate_category(candidate) == category;
}

int32_t reach_search_candidate_suggestable(const reach_search_candidate *candidate)
{
    return candidate != NULL && candidate->source == REACH_SEARCH_SOURCE_NAME &&
           candidate->match_tier >= REACH_SEARCH_MATCH_WORD_PREFIX;
}
