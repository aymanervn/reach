#include "search_internal.h"

#include "reach/services/search.h"
#include "reach/support/util.h"

#define REACH_SEARCH_ALIAS_TERM_CAPACITY 96

typedef struct reach_search_rank_key
{
    int32_t named;
    int32_t pinned;
    int32_t launchable;
    int32_t match_tier;
    int32_t display_match;
    int32_t stem_length;
    int32_t launch_rank;
    int32_t location;
} reach_search_rank_key;

static int32_t reach_search_char_equal_ci(uint16_t a, uint16_t b)
{
    return reach_ascii_lower(a) == reach_ascii_lower(b);
}

size_t reach_search_match_stem_length(const uint16_t *name)
{
    size_t length = 0;
    if (name == nullptr)
    {
        return 0;
    }
    while (name[length] != 0 && name[length] != '.')
    {
        ++length;
    }
    return length;
}

static int32_t reach_search_equals_ci(const uint16_t *text, const uint16_t *query)
{
    if (text == nullptr || query == nullptr)
    {
        return 0;
    }
    size_t index = 0;
    while (text[index] != 0 && query[index] != 0)
    {
        if (!reach_search_char_equal_ci(text[index], query[index]))
        {
            return 0;
        }
        ++index;
    }
    return text[index] == 0 && query[index] == 0;
}

static int32_t reach_search_stem_equals_ci(const uint16_t *name, const uint16_t *query)
{
    if (name == nullptr || query == nullptr)
    {
        return 0;
    }
    size_t index = 0;
    while (name[index] != 0 && name[index] != '.' && query[index] != 0)
    {
        if (!reach_search_char_equal_ci(name[index], query[index]))
        {
            return 0;
        }
        ++index;
    }
    return (name[index] == 0 || name[index] == '.') && query[index] == 0;
}

static int32_t reach_search_starts_with_ci(const uint16_t *text, const uint16_t *query)
{
    if (text == nullptr || query == nullptr || query[0] == 0)
    {
        return 0;
    }
    for (size_t index = 0; query[index] != 0; ++index)
    {
        if (text[index] == 0 || !reach_search_char_equal_ci(text[index], query[index]))
        {
            return 0;
        }
    }
    return 1;
}

static int32_t reach_search_is_word_break(uint16_t ch)
{
    return ch == ' ' || ch == '-' || ch == '_' || ch == '.' || ch == '+';
}

static int32_t reach_search_word_prefix_ci(const uint16_t *text, const uint16_t *query)
{
    if (text == nullptr || query == nullptr || query[0] == 0)
    {
        return 0;
    }
    for (size_t index = 0; text[index] != 0; ++index)
    {
        if (reach_search_is_word_break(text[index]) &&
            reach_search_starts_with_ci(text + index + 1, query))
        {
            return 1;
        }
    }
    return 0;
}

static int32_t reach_search_contains_ci(const uint16_t *text, const uint16_t *query)
{
    if (text == nullptr || query == nullptr || query[0] == 0)
    {
        return 0;
    }
    for (size_t start = 0; text[start] != 0; ++start)
    {
        size_t index = 0;
        while (query[index] != 0 && text[start + index] != 0 &&
               reach_search_char_equal_ci(text[start + index], query[index]))
        {
            ++index;
        }
        if (query[index] == 0)
        {
            return 1;
        }
    }
    return 0;
}

reach_search_match_tier reach_search_match_name(const uint16_t *name, const uint16_t *query)
{
    if (name == nullptr || query == nullptr || query[0] == 0)
    {
        return REACH_SEARCH_MATCH_NONE;
    }
    if (reach_search_equals_ci(name, query) || reach_search_stem_equals_ci(name, query))
    {
        return REACH_SEARCH_MATCH_EXACT;
    }
    if (reach_search_starts_with_ci(name, query))
    {
        return REACH_SEARCH_MATCH_PREFIX;
    }
    if (reach_search_word_prefix_ci(name, query))
    {
        return REACH_SEARCH_MATCH_WORD_PREFIX;
    }
    if (reach_search_contains_ci(name, query))
    {
        return REACH_SEARCH_MATCH_SUBSTRING;
    }
    return REACH_SEARCH_MATCH_NONE;
}

static void reach_search_build_rank_key(const uint16_t *query,
                                        const reach_search_candidate *candidate,
                                        reach_search_rank_key *out_key)
{
    if (out_key == nullptr)
    {
        return;
    }

    *out_key = {};
    if (query == nullptr || candidate == nullptr)
    {
        return;
    }

    const uint16_t *name =
        candidate->name[0] != 0 ? candidate->name : reach_search_file_name(candidate->path);

    reach_search_match_tier tier = reach_search_match_name(name, query);
    if (tier == REACH_SEARCH_MATCH_NONE && reach_search_contains_ci(candidate->path, query))
    {
        tier = REACH_SEARCH_MATCH_PATH;
    }
    if (candidate->match_tier > (int32_t)tier)
    {
        tier = (reach_search_match_tier)candidate->match_tier;
    }

    out_key->named =
        candidate->source == REACH_SEARCH_SOURCE_NAME && tier >= REACH_SEARCH_MATCH_WORD_PREFIX ? 1
                                                                                                : 0;
    out_key->pinned = candidate->pinned != 0 && tier != REACH_SEARCH_MATCH_NONE ? 1 : 0;
    out_key->launchable =
        candidate->launch_rank != 0 && tier >= REACH_SEARCH_MATCH_WORD_PREFIX ? 1 : 0;
    out_key->match_tier = (int32_t)tier;
    out_key->display_match = candidate->matched_alias ? 0 : 1;
    out_key->stem_length = (int32_t)reach_search_match_stem_length(name);
    out_key->launch_rank = candidate->launch_rank;
    out_key->location = candidate->location;
    if (out_key->named)
    {
        out_key->launchable = 1;
        out_key->launch_rank = REACH_SEARCH_LAUNCH_RANK_BEST;
        out_key->location = (int32_t)REACH_SEARCH_LOCATION_SYSTEM;
    }
}

static int32_t reach_search_compare_rank_keys(const reach_search_rank_key *a,
                                              const reach_search_rank_key *b)
{
    if (a == nullptr || b == nullptr)
    {
        return 0;
    }
    if (a->named != b->named)
    {
        return a->named > b->named ? -1 : 1;
    }
    if (a->pinned != b->pinned)
    {
        return a->pinned > b->pinned ? -1 : 1;
    }
    if (a->launchable != b->launchable)
    {
        return a->launchable > b->launchable ? -1 : 1;
    }
    if (a->match_tier != b->match_tier)
    {
        return a->match_tier > b->match_tier ? -1 : 1;
    }
    if (a->display_match != b->display_match)
    {
        return a->display_match > b->display_match ? -1 : 1;
    }
    if (a->stem_length != b->stem_length)
    {
        return a->stem_length < b->stem_length ? -1 : 1;
    }
    if (a->launch_rank != b->launch_rank)
    {
        return a->launch_rank > b->launch_rank ? -1 : 1;
    }
    if (a->location != b->location)
    {
        return a->location > b->location ? -1 : 1;
    }
    return 0;
}

static int32_t reach_search_compare_paths_ci(const uint16_t *a, const uint16_t *b)
{
    if (a == nullptr || b == nullptr)
    {
        return 0;
    }
    size_t index = 0;
    while (a[index] != 0 && b[index] != 0)
    {
        uint16_t left = reach_ascii_lower(a[index]);
        uint16_t right = reach_ascii_lower(b[index]);
        if (left != right)
        {
            return left < right ? -1 : 1;
        }
        ++index;
    }
    if (a[index] == b[index])
    {
        return 0;
    }
    return a[index] == 0 ? -1 : 1;
}

size_t reach_search_rank_candidates(const uint16_t *query, reach_search_candidate *candidates,
                                    size_t candidate_count, size_t max_results)
{
    if (query == nullptr || candidates == nullptr || max_results == 0)
    {
        return 0;
    }
    if (candidate_count > REACH_SEARCH_RANK_CANDIDATE_CAP)
    {
        candidate_count = REACH_SEARCH_RANK_CANDIDATE_CAP;
    }

    reach_search_rank_key keys[REACH_SEARCH_RANK_CANDIDATE_CAP];
    for (size_t index = 0; index < candidate_count; ++index)
    {
        reach_search_build_rank_key(query, &candidates[index], &keys[index]);
        candidates[index].score = keys[index].match_tier;
    }

    size_t selected = candidate_count < max_results ? candidate_count : max_results;
    for (size_t index = 0; index < selected; ++index)
    {
        size_t best = index;
        for (size_t scan = index + 1; scan < candidate_count; ++scan)
        {
            int32_t order = reach_search_compare_rank_keys(&keys[scan], &keys[best]);
            if (order == 0)
            {
                order = reach_search_compare_paths_ci(candidates[scan].path, candidates[best].path);
            }
            if (order < 0)
            {
                best = scan;
            }
        }
        if (best != index)
        {
            reach_search_candidate temp_candidate = candidates[index];
            candidates[index] = candidates[best];
            candidates[best] = temp_candidate;
            reach_search_rank_key temp_key = keys[index];
            keys[index] = keys[best];
            keys[best] = temp_key;
        }
    }

    size_t matched_count = 0;
    while (matched_count < selected && keys[matched_count].match_tier != REACH_SEARCH_MATCH_NONE)
    {
        ++matched_count;
    }
    return matched_count;
}

size_t reach_search_merge_candidates(const uint16_t *query, const reach_search_candidate *names,
                                     size_t name_count, const reach_search_candidate *files,
                                     size_t file_count,
                                     reach_search_candidate out[REACH_SEARCH_MERGE_CAPACITY])
{
    if (query == nullptr || out == nullptr || (names == nullptr && name_count > 0) ||
        (files == nullptr && file_count > 0))
    {
        return 0;
    }
    if (name_count > REACH_SEARCH_MAX_RESULTS)
    {
        name_count = REACH_SEARCH_MAX_RESULTS;
    }
    if (file_count > REACH_SEARCH_MAX_RESULTS)
    {
        file_count = REACH_SEARCH_MAX_RESULTS;
    }

    size_t count = 0;
    for (size_t index = 0; index < name_count; ++index)
    {
        out[count++] = names[index];
    }
    for (size_t index = 0; index < file_count; ++index)
    {
        int32_t listed = 0;
        for (size_t scan = 0; scan < name_count && !listed; ++scan)
        {
            listed = names[scan].arguments[0] == 0 &&
                     reach_path_equals(names[scan].path, files[index].path);
        }
        if (!listed)
        {
            out[count++] = files[index];
        }
    }
    return reach_search_rank_candidates(query, out, count, REACH_SEARCH_MERGE_CAPACITY);
}

static size_t reach_search_alias_copy_term(const char *term, size_t length, uint16_t *out_term,
                                           size_t capacity)
{
    size_t index = 0;
    while (index < length && index + 1 < capacity)
    {
        out_term[index] = (uint16_t)(unsigned char)term[index];
        ++index;
    }
    out_term[index] = 0;
    return index;
}

reach_search_match_tier reach_search_alias_match(const reach_search_alias_entry *entry,
                                                 const uint16_t *query)
{
    if (entry == nullptr || query == nullptr || query[0] == 0)
    {
        return REACH_SEARCH_MATCH_NONE;
    }

    reach_search_match_tier best = REACH_SEARCH_MATCH_NONE;
    uint16_t term[REACH_SEARCH_ALIAS_TERM_CAPACITY] = {};

    if (entry->display != nullptr)
    {
        size_t length = 0;
        while (entry->display[length] != 0)
        {
            ++length;
        }
        reach_search_alias_copy_term(entry->display, length, term,
                                     REACH_SEARCH_ALIAS_TERM_CAPACITY);
        best = reach_search_match_name(term, query);
    }

    if (entry->aliases == nullptr)
    {
        return best;
    }

    const char *cursor = entry->aliases;
    while (*cursor != 0)
    {
        const char *start = cursor;
        while (*cursor != 0 && *cursor != '|')
        {
            ++cursor;
        }
        reach_search_alias_copy_term(start, (size_t)(cursor - start), term,
                                     REACH_SEARCH_ALIAS_TERM_CAPACITY);
        reach_search_match_tier tier = reach_search_match_name(term, query);
        if (tier > best)
        {
            best = tier;
        }
        if (*cursor == '|')
        {
            ++cursor;
        }
    }

    return best;
}

static int32_t reach_search_name_removes_app(const uint16_t *name)
{
    static const uint16_t uninstall[] = {'u', 'n', 'i', 'n', 's', 't', 'a', 'l', 'l', 0};
    reach_search_match_tier tier = reach_search_match_name(name, uninstall);
    return tier == REACH_SEARCH_MATCH_EXACT || tier == REACH_SEARCH_MATCH_PREFIX;
}

int32_t reach_search_name_match(const reach_search_name_entry *entry, const uint16_t *query,
                                reach_search_candidate *out_candidate)
{
    if (entry == nullptr || query == nullptr || out_candidate == nullptr)
    {
        return 0;
    }

    reach_search_match_tier tier = reach_search_match_name(entry->name, query);
    int32_t matched_alias = 0;
    if (entry->alias != nullptr)
    {
        reach_search_match_tier alias_tier = reach_search_alias_match(entry->alias, query);
        if (alias_tier > tier)
        {
            tier = alias_tier;
            matched_alias = 1;
        }
    }
    if (tier == REACH_SEARCH_MATCH_NONE)
    {
        return 0;
    }

    int32_t suggestable =
        entry->kind != REACH_SEARCH_NAME_SYSTEM_FILE && !reach_search_name_removes_app(entry->name);
    *out_candidate = {};
    reach_copy_utf16(out_candidate->name, REACH_SEARCH_RESULT_NAME_CAPACITY, entry->name);
    reach_copy_utf16(out_candidate->path, REACH_SEARCH_RESULT_PATH_CAPACITY, entry->path);
    reach_copy_utf16(out_candidate->arguments, REACH_SEARCH_RESULT_ARGUMENTS_CAPACITY,
                     entry->arguments);
    reach_copy_utf16(out_candidate->app_user_model_id, REACH_SEARCH_RESULT_PATH_CAPACITY,
                     entry->app_user_model_id);
    reach_copy_utf16(out_candidate->icon_ref, REACH_SEARCH_RESULT_PATH_CAPACITY,
                     entry->icon_ref[0] != 0 ? entry->icon_ref : entry->path);
    reach_copy_utf16(out_candidate->publisher, REACH_SEARCH_RESULT_NAME_CAPACITY, entry->publisher);
    out_candidate->kind = entry->result_kind;
    out_candidate->source =
        suggestable ? REACH_SEARCH_SOURCE_NAME : REACH_SEARCH_SOURCE_SYSTEM_FILE;
    out_candidate->match_tier = (int32_t)tier;
    out_candidate->matched_alias = matched_alias;
    out_candidate->can_elevate = entry->can_elevate;
    out_candidate->packaged = entry->packaged;
    out_candidate->system_app = entry->system_app;
    out_candidate->launch_rank = entry->launch_rank;
    out_candidate->location = entry->location;
    out_candidate->pinned = suggestable && tier == REACH_SEARCH_MATCH_EXACT ? 1 : 0;
    return 1;
}
