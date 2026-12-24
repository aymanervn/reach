#include "notification_list_common.h"

#include <math.h>

static uint64_t reach_notification_list_app_key(const reach_notification_record *record)
{
    const int32_t has_aumid = record->aumid[0] != 0;
    uint64_t hash = (UINT64_C(1469598103934665603) ^ (uint64_t)has_aumid) * UINT64_C(1099511628211);
    for (const uint16_t *cursor = has_aumid ? record->aumid : record->app_name; *cursor != 0;
         ++cursor)
    {
        hash = (hash ^ *cursor) * UINT64_C(1099511628211);
    }
    return hash & (REACH_NOTIFICATION_LIST_MORE_ROW_BIT - 1);
}

static int32_t reach_notification_list_same_app(const reach_notification_record *left,
                                                const reach_notification_record *right)
{
    if ((left->aumid[0] != 0) != (right->aumid[0] != 0))
    {
        return 0;
    }
    const uint16_t *a = left->aumid[0] != 0 ? left->aumid : left->app_name;
    const uint16_t *b = right->aumid[0] != 0 ? right->aumid : right->app_name;
    while (*a != 0 && *a == *b)
    {
        ++a;
        ++b;
    }
    return *a == *b;
}

uint32_t reach_notification_list_collect_app(const reach_notification_list_panel *panel,
                                             uint32_t record_index,
                                             uint32_t ids[REACH_NOTIFICATION_LIST_CAPACITY])
{
    const reach_notification_list &list = panel->data->list;
    uint32_t count = 0;
    for (uint32_t index = 0; index < list.count; ++index)
    {
        if (reach_notification_list_same_app(&list.records[index], &list.records[record_index]))
        {
            ids[count++] = list.records[index].id;
        }
    }
    return count;
}

static int32_t reach_notification_list_expanded(const reach_notification_list_panel *panel,
                                                uint64_t app_key)
{
    for (uint32_t index = 0; index < panel->expanded_count; ++index)
    {
        if (panel->expanded[index] == app_key)
        {
            return 1;
        }
    }
    return 0;
}

static reach_notification_list_row *
reach_notification_list_push_row(reach_notification_list_panel *panel,
                                 reach_notification_list_row_kind kind, uint64_t app_key,
                                 uint32_t record_index, uint32_t hidden_count)
{
    if (panel->state.row_count >= REACH_NOTIFICATION_LIST_ROW_CAPACITY)
    {
        return nullptr;
    }
    reach_notification_list_row *row = &panel->data->rows[panel->state.row_count++];
    *row = {};
    row->kind = kind;
    row->app_key = app_key;
    row->record_index = record_index;
    row->hidden_count = hidden_count;
    if (kind == REACH_NOTIFICATION_LIST_ROW_ITEM)
    {
        row->key = panel->data->list.records[record_index].id;
    }
    else
    {
        row->key = app_key |
                   (kind == REACH_NOTIFICATION_LIST_ROW_APP ? REACH_NOTIFICATION_LIST_APP_ROW_BIT
                                                            : REACH_NOTIFICATION_LIST_MORE_ROW_BIT);
    }
    return row;
}

void reach_notification_list_rebuild(reach_notification_list_panel *panel)
{
    const reach_notification_list &list = panel->data->list;
    uint64_t keys[REACH_NOTIFICATION_LIST_CAPACITY] = {};
    for (uint32_t index = 0; index < list.count; ++index)
    {
        keys[index] = reach_notification_list_app_key(&list.records[index]);
    }

    panel->state.row_count = 0;
    panel->state.status = list.status;
    panel->state.record_count = list.count;
    for (uint32_t first = 0; first < list.count; ++first)
    {
        const uint64_t key = keys[first];
        int32_t seen = 0;
        for (uint32_t earlier = 0; earlier < first && !seen; ++earlier)
        {
            seen = keys[earlier] == key &&
                   reach_notification_list_same_app(&list.records[earlier], &list.records[first]);
        }
        if (seen)
        {
            continue;
        }
        reach_notification_list_row *header =
            reach_notification_list_push_row(panel, REACH_NOTIFICATION_LIST_ROW_APP, key, first, 0);
        const uint32_t limit = reach_notification_list_expanded(panel, key)
                                   ? REACH_NOTIFICATION_LIST_CAPACITY
                                   : REACH_NOTIFICATION_LIST_GROUP_PREVIEW;
        uint32_t shown = 0;
        uint32_t hidden = 0;
        for (uint32_t index = first; index < list.count; ++index)
        {
            if (keys[index] != key ||
                !reach_notification_list_same_app(&list.records[index], &list.records[first]))
            {
                continue;
            }
            if (shown == limit)
            {
                ++hidden;
                continue;
            }
            (void)reach_notification_list_push_row(panel, REACH_NOTIFICATION_LIST_ROW_ITEM, key,
                                                   index, 0);
            ++shown;
        }
        if (header != nullptr)
        {
            header->app_count = shown + hidden;
        }
        if (hidden > 0)
        {
            (void)reach_notification_list_push_row(panel, REACH_NOTIFICATION_LIST_ROW_MORE, key,
                                                   first, hidden);
        }
    }
}

void reach_notification_list_layout_rows(reach_notification_list_panel *panel)
{
    const float scale = panel->state.scale > 0.0f ? panel->state.scale : 1.0f;
    float y = 0.0f;
    float bottom = 0.0f;
    for (uint32_t index = 0; index < panel->state.row_count; ++index)
    {
        reach_notification_list_row *row = &panel->data->rows[index];
        float height = REACH_NOTIFICATION_LIST_MORE_ROW_HEIGHT;
        float gap = 0.0f;
        if (row->kind == REACH_NOTIFICATION_LIST_ROW_APP)
        {
            height = REACH_NOTIFICATION_LIST_APP_ROW_HEIGHT;
            y += index > 0 ? roundf(REACH_NOTIFICATION_LIST_GROUP_GAP * scale) : 0.0f;
        }
        else if (row->kind == REACH_NOTIFICATION_LIST_ROW_ITEM)
        {
            height = REACH_NOTIFICATION_LIST_ITEM_HEIGHT;
            gap = REACH_NOTIFICATION_LIST_ITEM_GAP;
        }
        row->y = y;
        row->height = roundf(height * scale);
        bottom = y + row->height;
        y = bottom + roundf(gap * scale);
    }
    panel->state.content_height = bottom;
}

void reach_notification_list_apply_extents(reach_notification_list_panel *panel)
{
    const float scale = panel->state.scale > 0.0f ? panel->state.scale : 1.0f;
    const float content = panel->state.row_count > 0
                              ? panel->state.content_height
                              : roundf(REACH_NOTIFICATION_LIST_MESSAGE_HEIGHT * scale);
    panel->resting_height = fminf(content, panel->viewport_limit);
    reach_notification_list_sync_height(panel);
    reach_scroll_view_set_extents(&panel->state.scroll, panel->state.content_height,
                                  panel->resting_height);
    const double now = reach_motion_now_seconds();
    const float end = fmaxf(0.0f, panel->state.content_height - panel->resting_height);
    if (reach_scroll_view_value_at(&panel->state.scroll, now) > end)
    {
        (void)reach_scroll_view_sync(&panel->state.scroll, REACH_SCROLL_VIEW_SET, now);
    }
}

reach_notification_list_anchor
reach_notification_list_capture_anchor(const reach_notification_list_panel *panel)
{
    reach_notification_list_anchor anchor = {};
    const float position = reach_scroll_view_position(&panel->state.scroll);
    if (position <= 0.0f)
    {
        return anchor;
    }
    for (uint32_t index = 0;
         index < panel->state.row_count && anchor.count < REACH_NOTIFICATION_LIST_ANCHOR_CANDIDATES;
         ++index)
    {
        const reach_notification_list_row *row = &panel->data->rows[index];
        if (row->y + row->height <= position)
        {
            continue;
        }
        anchor.keys[anchor.count] = row->key;
        anchor.offsets[anchor.count] = row->y - position;
        ++anchor.count;
    }
    return anchor;
}

void reach_notification_list_restore_anchor(reach_notification_list_panel *panel,
                                            const reach_notification_list_anchor *anchor)
{
    for (size_t candidate = 0; candidate < anchor->count; ++candidate)
    {
        for (uint32_t index = 0; index < panel->state.row_count; ++index)
        {
            const reach_notification_list_row *row = &panel->data->rows[index];
            if (row->key != anchor->keys[candidate])
            {
                continue;
            }
            const float target = row->y - anchor->offsets[candidate];
            if (target != reach_scroll_view_position(&panel->state.scroll))
            {
                (void)reach_scroll_view_set_position(&panel->state.scroll, target);
                (void)reach_scroll_view_sync(&panel->state.scroll, REACH_SCROLL_VIEW_SET,
                                             reach_motion_now_seconds());
            }
            return;
        }
    }
    if (anchor->count > 0)
    {
        (void)reach_scroll_view_sync(&panel->state.scroll, REACH_SCROLL_VIEW_SET,
                                     reach_motion_now_seconds());
    }
}

int32_t reach_notification_list_panel_expand(reach_notification_list_panel *panel, uint64_t app_key)
{
    if (panel == nullptr || !panel->state.open ||
        reach_notification_list_expanded(panel, app_key) ||
        panel->expanded_count >= REACH_NOTIFICATION_LIST_CAPACITY)
    {
        return 0;
    }
    panel->expanded[panel->expanded_count++] = app_key;
    panel->rows_moved_seconds = reach_motion_now_seconds();
    reach_notification_list_capture_shown(panel);
    reach_notification_list_capture_rows(panel);
    reach_notification_list_rebuild(panel);
    reach_notification_list_layout_rows(panel);
    reach_notification_list_apply_extents(panel);
    reach_notification_list_start_move(panel, 0);
    reach_notification_list_refresh_deadlines(panel);
    (void)reach_notification_list_refresh_hover(panel);
    return 1;
}
