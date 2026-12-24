#include "reach/support/search_catalog.h"

#include "reach/support/util.h"

#define REACH_SEARCH_ALIAS_TERM_CAPACITY 96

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
    out_candidate->kind = entry->kind == REACH_SEARCH_NAME_SYSTEM_FILE
                              ? reach_search_classify_result(entry->path, 0)
                              : REACH_SEARCH_RESULT_APP;
    out_candidate->source =
        suggestable ? REACH_SEARCH_SOURCE_NAME : REACH_SEARCH_SOURCE_SYSTEM_FILE;
    out_candidate->match_tier = (int32_t)tier;
    out_candidate->matched_alias = matched_alias;
    out_candidate->can_elevate = entry->can_elevate;
    out_candidate->packaged = entry->packaged;
    out_candidate->system_app = entry->system_app;
    out_candidate->pinned = suggestable && tier == REACH_SEARCH_MATCH_EXACT ? 1 : 0;
    return 1;
}
