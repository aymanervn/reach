#include "reach/core/screen_time.h"

#include "reach/support/util.h"

#include <string.h>

static reach_screen_time_day *reach_screen_time_day_slot(reach_screen_time_history *history,
                                                         int32_t day)
{
    return &history->days[day % REACH_SCREEN_TIME_DAY_CAPACITY];
}

static size_t reach_screen_time_least_used_app(const reach_screen_time_history *history)
{
    size_t least = 0;
    uint64_t least_total = UINT64_MAX;
    for (size_t app = 0; app < history->app_count; ++app)
    {
        uint64_t total = 0;
        for (size_t index = 0; index < REACH_SCREEN_TIME_DAY_CAPACITY; ++index)
        {
            total += history->days[index].milliseconds[app];
        }
        if (total < least_total)
        {
            least = app;
            least_total = total;
        }
    }
    return least;
}

size_t reach_screen_time_find_or_add_app(reach_screen_time_history *history, const uint16_t *key,
                                         const uint16_t *icon_ref)
{
    for (size_t app = 0; app < history->app_count; ++app)
    {
        if (reach_utf16_equal_ascii_case_insensitive(history->apps[app].key, key))
        {
            return app;
        }
    }

    size_t app = history->app_count;
    if (app < REACH_SCREEN_TIME_APP_CAPACITY)
    {
        ++history->app_count;
    }
    else
    {
        app = reach_screen_time_least_used_app(history);
        for (size_t index = 0; index < REACH_SCREEN_TIME_DAY_CAPACITY; ++index)
        {
            history->days[index].milliseconds[app] = 0;
        }
    }
    memset(&history->apps[app], 0, sizeof(history->apps[app]));
    (void)reach_copy_utf16(history->apps[app].key, 260, key);
    (void)reach_copy_utf16(history->apps[app].icon_ref, 260, icon_ref);
    return app;
}

static size_t reach_screen_time_version_length(const uint16_t *text)
{
    size_t length = 0;
    int32_t dotted = 0;
    while ((text[length] >= '0' && text[length] <= '9') || text[length] == '.')
    {
        dotted = dotted || text[length] == '.';
        ++length;
    }
    size_t folder = length;
    while (text[folder] != 0 && text[folder] != '\\')
    {
        ++folder;
    }
    return dotted && text[folder] == '\\' ? length : 0;
}

static void reach_screen_time_path_without_versions(uint16_t *out, const uint16_t *path)
{
    size_t length = 0;
    while (*path != 0 && length < 259)
    {
        const size_t version =
            *path >= '0' && *path <= '9' ? reach_screen_time_version_length(path) : 0;
        if (version > 0)
        {
            path += version;
            continue;
        }
        out[length++] = *path++;
    }
    out[length] = 0;
}

int32_t reach_screen_time_same_app(const uint16_t *a, const uint16_t *b)
{
    if (reach_utf16_equal_ascii_case_insensitive(a, b))
    {
        return 1;
    }
    if (a[0] == '\\' || b[0] == '\\')
    {
        return 0;
    }
    uint16_t first[260];
    uint16_t second[260];
    reach_screen_time_path_without_versions(first, a);
    reach_screen_time_path_without_versions(second, b);
    return reach_utf16_equal_ascii_case_insensitive(first, second);
}

void reach_screen_time_add(reach_screen_time_history *history, size_t app, int32_t day,
                           uint32_t milliseconds_into_day, uint64_t elapsed_milliseconds,
                           int32_t date_settled)
{
    uint64_t available = milliseconds_into_day;
    for (size_t step = 0; step < REACH_SCREEN_TIME_DAY_CAPACITY && elapsed_milliseconds > 0 &&
                          day > 0 && app < history->app_count;
         ++step, --day)
    {
        const uint64_t part = elapsed_milliseconds < available ? elapsed_milliseconds : available;
        if (part > 0)
        {
            reach_screen_time_day *slot = reach_screen_time_day_slot(history, day);
            if (slot->day != day)
            {
                if (!date_settled && slot->day != 0 &&
                    slot->day != day - REACH_SCREEN_TIME_DAY_CAPACITY)
                {
                    return;
                }
                memset(slot, 0, sizeof(*slot));
                slot->day = day;
            }
            const uint64_t total = slot->milliseconds[app] + part;
            slot->milliseconds[app] = total < REACH_SCREEN_TIME_MILLISECONDS_PER_DAY
                                          ? (uint32_t)total
                                          : REACH_SCREEN_TIME_MILLISECONDS_PER_DAY;
        }
        elapsed_milliseconds -= part;
        available = REACH_SCREEN_TIME_MILLISECONDS_PER_DAY;
    }
}

void reach_screen_time_merge(reach_screen_time_history *history,
                             const reach_screen_time_history *added, int32_t date_settled)
{
    for (size_t index = 0; index < REACH_SCREEN_TIME_DAY_CAPACITY; ++index)
    {
        const reach_screen_time_day *day = &added->days[index];
        for (size_t app = 0; app < added->app_count; ++app)
        {
            if (day->milliseconds[app] == 0)
            {
                continue;
            }
            const size_t target = reach_screen_time_find_or_add_app(history, added->apps[app].key,
                                                                    added->apps[app].icon_ref);
            reach_screen_time_add(history, target, day->day, REACH_SCREEN_TIME_MILLISECONDS_PER_DAY,
                                  day->milliseconds[app], date_settled);
        }
    }
}

int32_t reach_screen_time_forget_before(reach_screen_time_history *history, int32_t first_day)
{
    int32_t forgotten = 0;
    for (size_t index = 0; index < REACH_SCREEN_TIME_DAY_CAPACITY; ++index)
    {
        if (history->days[index].day != 0 && history->days[index].day < first_day)
        {
            memset(&history->days[index], 0, sizeof(history->days[index]));
            forgotten = 1;
        }
    }
    return forgotten;
}

size_t reach_screen_time_day_usage(const reach_screen_time_history *history, int32_t day,
                                   reach_screen_time_usage *out_usage, size_t capacity,
                                   uint32_t *out_total)
{
    size_t count = 0;
    uint64_t total = 0;
    *out_total = 0;
    if (day <= 0)
    {
        return 0;
    }
    const reach_screen_time_day *slot = &history->days[day % REACH_SCREEN_TIME_DAY_CAPACITY];
    if (slot->day != day)
    {
        return 0;
    }

    for (size_t app = 0; app < history->app_count; ++app)
    {
        const uint32_t milliseconds = slot->milliseconds[app];
        if (milliseconds == 0)
        {
            continue;
        }
        total += milliseconds;
        size_t match = 0;
        while (match < count && !reach_screen_time_same_app(history->apps[out_usage[match].app].key,
                                                            history->apps[app].key))
        {
            ++match;
        }
        if (match == count)
        {
            if (count == capacity)
            {
                continue;
            }
            out_usage[count].app = app;
            out_usage[count].milliseconds = 0;
            ++count;
        }
        out_usage[match].milliseconds += milliseconds;
    }

    for (size_t index = 1; index < count; ++index)
    {
        const reach_screen_time_usage usage = out_usage[index];
        size_t target = index;
        while (target > 0 && out_usage[target - 1].milliseconds < usage.milliseconds)
        {
            out_usage[target] = out_usage[target - 1];
            --target;
        }
        out_usage[target] = usage;
    }
    *out_total = total < REACH_SCREEN_TIME_MILLISECONDS_PER_DAY
                     ? (uint32_t)total
                     : REACH_SCREEN_TIME_MILLISECONDS_PER_DAY;
    return count;
}
