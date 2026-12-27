#ifndef REACH_FEATURES_NOTIFICATION_LIST_COMMON_H
#define REACH_FEATURES_NOTIFICATION_LIST_COMMON_H

#include "reach/features/common/presentation.h"
#include "reach/features/common/pressable.h"
#include "notification_list_internal.h"

static const float REACH_NOTIFICATION_LIST_WIDTH = 340.0f;
static const float REACH_NOTIFICATION_LIST_MAX_HEIGHT = 480.0f;
static const float REACH_NOTIFICATION_LIST_SCREEN_MARGIN = 8.0f;
static const float REACH_NOTIFICATION_LIST_PADDING = 12.0f;
static const float REACH_NOTIFICATION_LIST_HEADER_HEIGHT = 24.0f;
static const float REACH_NOTIFICATION_LIST_HEADER_GAP = 8.0f;
static const float REACH_NOTIFICATION_LIST_CLEAR_WIDTH = 80.0f;
static const float REACH_NOTIFICATION_LIST_MESSAGE_HEIGHT = 48.0f;
static const float REACH_NOTIFICATION_LIST_APP_ROW_HEIGHT = 28.0f;
static const float REACH_NOTIFICATION_LIST_ITEM_HEIGHT = 66.0f;
static const float REACH_NOTIFICATION_LIST_MORE_ROW_HEIGHT = 28.0f;
static const float REACH_NOTIFICATION_LIST_ITEM_GAP = 4.0f;
static const float REACH_NOTIFICATION_LIST_GROUP_GAP = 8.0f;
static const float REACH_NOTIFICATION_LIST_ITEM_PADDING_X = 10.0f;
static const float REACH_NOTIFICATION_LIST_ITEM_PADDING_Y = 6.0f;
static const float REACH_NOTIFICATION_LIST_TEXT_HEIGHT = 18.0f;
static const float REACH_NOTIFICATION_LIST_TEXT_GAP = 8.0f;
static const float REACH_NOTIFICATION_LIST_ICON_SIZE = 16.0f;
static const float REACH_NOTIFICATION_LIST_TRACK_WIDTH = 4.0f;
static const float REACH_NOTIFICATION_LIST_TRACK_GAP = 8.0f;
static const float REACH_NOTIFICATION_LIST_MINIMUM_THUMB = 24.0f;
static const float REACH_NOTIFICATION_LIST_WHEEL_STEP = 72.0f;
static const float REACH_NOTIFICATION_LIST_GLYPH_ADVANCE = 0.55f;
static const float REACH_NOTIFICATION_LIST_CLOSE_SIZE = 20.0f;
static const float REACH_NOTIFICATION_LIST_CLOSE_GLYPH_SIZE = 9.0f;
static const float REACH_NOTIFICATION_LIST_APP_CLEAR_PADDING_X = 8.0f;
static const float REACH_NOTIFICATION_LIST_APP_CLEAR_GLYPH_ADVANCE = 0.6f;
static const double REACH_NOTIFICATION_LIST_CONFIRM_GUARD_SECONDS = 0.5;
static const double REACH_NOTIFICATION_LIST_MOVED_GUARD_SECONDS = 0.5;
static const double REACH_NOTIFICATION_LIST_APP_CLEAR_SEEN_SECONDS = 0.25;
static const uint32_t REACH_NOTIFICATION_LIST_GROUP_PREVIEW = 3;
static const double REACH_NOTIFICATION_LIST_CLOSE_UP_DELAY_SECONDS = 0.12;
static const size_t REACH_NOTIFICATION_LIST_ANCHOR_CANDIDATES = 16;
static const size_t REACH_NOTIFICATION_LIST_WINDOW_CAPACITY = 48;
static const uint32_t REACH_NOTIFICATION_LIST_EXIT_CAPACITY = 16;
static const uint64_t REACH_NOTIFICATION_LIST_NO_KEY = UINT64_MAX;
static const uint64_t REACH_NOTIFICATION_LIST_CLOSE_TARGET_BIT = UINT64_C(1) << 32;
static const uint64_t REACH_NOTIFICATION_LIST_CLEAR_TARGET = UINT64_C(1) << 33;
static const uint64_t REACH_NOTIFICATION_LIST_MORE_ROW_BIT = UINT64_C(1) << 62;
static const uint64_t REACH_NOTIFICATION_LIST_APP_ROW_BIT = UINT64_C(1) << 63;
static const uint32_t REACH_NOTIFICATION_LIST_APP_CLEAR_MINIMUM = 2;

enum reach_notification_list_move
{
    REACH_NOTIFICATION_LIST_MOVE_NONE = 0,
    REACH_NOTIFICATION_LIST_MOVE_HELD,
    REACH_NOTIFICATION_LIST_MOVE_CLOSING
};

struct reach_notification_list_shown_row
{
    uint32_t index;
    reach_notification_record record;
};

struct reach_notification_list_snapshot
{
    reach_notification_list_row rows[REACH_NOTIFICATION_LIST_ROW_CAPACITY];
    float tops[REACH_NOTIFICATION_LIST_ROW_CAPACITY];
    float opacities[REACH_NOTIFICATION_LIST_ROW_CAPACITY];
    uint32_t row_count;
    reach_notification_list_shown_row shown[REACH_NOTIFICATION_LIST_EXIT_CAPACITY];
    uint32_t shown_count;
    uint32_t current_count;
    float row_width;
    float viewport_height;
    float scroll;
};

struct reach_notification_list_exit
{
    reach_notification_list_row row;
    reach_notification_record record;
    float width;
    float opacity;
    int32_t slides;
    reach_motion progress;
};

struct reach_notification_list_data
{
    reach_notification_list list;
    reach_notification_list_row rows[REACH_NOTIFICATION_LIST_ROW_CAPACITY];
    reach_notification_list_snapshot before;
    reach_notification_list_exit exits[REACH_NOTIFICATION_LIST_EXIT_CAPACITY];
    uint32_t exit_count;
    float offsets[REACH_NOTIFICATION_LIST_ROW_CAPACITY];
    float fades[REACH_NOTIFICATION_LIST_ROW_CAPACITY];
    float shrink;
    int32_t move;
    reach_motion remaining;
    double exits_end_seconds;
    double close_seconds;
    double settle_seconds;
    double sample_seconds;
};

struct reach_notification_list_anchor
{
    uint64_t keys[REACH_NOTIFICATION_LIST_ANCHOR_CANDIDATES];
    float offsets[REACH_NOTIFICATION_LIST_ANCHOR_CANDIDATES];
    size_t count;
};

struct reach_notification_list_panel
{
    reach_notification_list_state state;
    reach_notification_list_data *data;
    reach_notification_service *notifications;
    reach_icon_service *icons;
    reach_window_tracking *windows;
    uint64_t generation;
    uint64_t expanded[REACH_NOTIFICATION_LIST_CAPACITY];
    uint32_t expanded_count;
    reach_feature_transition transition;
    float viewport_limit;
    float resting_height;
    reach_rect_f32 envelope;
    double age_deadline;
    double scroll_deadline;
    reach_pressable pressable;
    uint32_t clear_ids[REACH_NOTIFICATION_LIST_CAPACITY];
    uint32_t clear_count;
    double clear_released_seconds;
    int32_t clear_press_ignored;
    int32_t clear_hovered;
    uint32_t app_clear_ids[REACH_NOTIFICATION_LIST_CAPACITY];
    uint32_t app_clear_count;
    uint64_t app_clear_shown_key;
    uint32_t app_clear_shown_count;
    double app_clear_shown_seconds;
    double app_clear_ignored_seconds;
    int32_t app_clear_press_ignored;
    double rows_moved_seconds;
    int32_t pointer_inside;
    float pointer_x;
    float pointer_y;
};

int32_t reach_notification_list_refresh(reach_notification_list_panel *panel);
void reach_notification_list_rebuild(reach_notification_list_panel *panel);
void reach_notification_list_layout_rows(reach_notification_list_panel *panel);
void reach_notification_list_apply_extents(reach_notification_list_panel *panel);
reach_notification_list_anchor
reach_notification_list_capture_anchor(const reach_notification_list_panel *panel);
void reach_notification_list_restore_anchor(reach_notification_list_panel *panel,
                                            const reach_notification_list_anchor *anchor);
void reach_notification_list_refresh_deadlines(reach_notification_list_panel *panel);
int32_t reach_notification_list_refresh_hover(reach_notification_list_panel *panel);
void reach_notification_list_drop_item_press(reach_notification_list_panel *panel);
reach_rect_f32 reach_notification_list_row_rect(const reach_notification_list_panel *panel,
                                                const reach_notification_list_row *row,
                                                float scroll);
reach_rect_f32 reach_notification_list_close_rect(const reach_notification_list_panel *panel,
                                                  reach_rect_f32 row);
uint32_t reach_notification_list_app_clear_label(const reach_notification_list_panel *panel,
                                                 const reach_notification_list_row *row);
reach_rect_f32 reach_notification_list_app_clear_rect(const reach_notification_list_panel *panel,
                                                      reach_rect_f32 row, uint32_t label_count);
uint32_t reach_notification_list_collect_app(const reach_notification_list_panel *panel,
                                             uint32_t record_index,
                                             uint32_t ids[REACH_NOTIFICATION_LIST_CAPACITY]);
void reach_notification_list_note_app_clear_shown(reach_notification_list_panel *panel);
int32_t reach_notification_list_moving(const reach_notification_list_panel *panel);
reach_motion reach_notification_list_remaining(const reach_notification_list_panel *panel);
reach_motion reach_notification_list_fade_in(const reach_motion *remaining, float fade);
void reach_notification_list_sync_height(reach_notification_list_panel *panel);
void reach_notification_list_capture_shown(reach_notification_list_panel *panel);
void reach_notification_list_capture_rows(reach_notification_list_panel *panel);
void reach_notification_list_start_move(reach_notification_list_panel *panel, int32_t list_changed);
void reach_notification_list_settle_move(reach_notification_list_panel *panel);
int32_t reach_notification_list_advance_move(reach_notification_list_panel *panel, double now);
double reach_notification_list_move_deadline(const reach_notification_list_panel *panel);
size_t
reach_notification_list_drawn_rows(const reach_notification_list_panel *panel,
                                   uint32_t out_rows[REACH_NOTIFICATION_LIST_WINDOW_CAPACITY]);
int32_t reach_notification_list_close_shown(const reach_notification_list_panel *panel,
                                            const reach_notification_list_row *row);

void reach_notification_list_capsule_handle_pointer(void *capsule, const reach_pointer_event *event,
                                                    reach_capsule_pointer_result *out);
void reach_notification_list_capsule_handle_event(void *capsule, const reach_ui_event *event,
                                                  reach_capsule_event_result *out);

#endif
