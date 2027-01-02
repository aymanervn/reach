#ifndef REACH_FEATURES_NOTIFICATION_POPUPS_COMMON_H
#define REACH_FEATURES_NOTIFICATION_POPUPS_COMMON_H

#include "reach/features/common/pressable.h"
#include "notification_popups_internal.h"

static const float REACH_NOTIFICATION_POPUPS_SLIDE_DISTANCE = 24.0f;
static const float REACH_NOTIFICATION_POPUPS_CLOSE_SIZE = 20.0f;
static const float REACH_NOTIFICATION_POPUPS_CLOSE_GLYPH_SIZE = 9.0f;
static const double REACH_NOTIFICATION_POPUPS_MOVED_GUARD_SECONDS = 0.5;
static const uint64_t REACH_NOTIFICATION_TARGET_CLOSE = 1;

struct reach_notification_popups
{
    reach_notification_popups_state state;
    reach_notification_batch batch;
    reach_notification_service *notifications;
    reach_icon_service *icons;
    reach_window_tracking *windows;
    uint64_t next_render_id;
    reach_pressable pressable;
    double pressed_seconds;
    reach_point_i32 press_origin;
    reach_point_i32 pointer;
    int32_t swiping;
    int32_t pointer_inside;
    double settle_seconds;
    reach_rect_f32 monitor_bounds;
    int32_t game_mode;
    int32_t held;
};

static inline int32_t reach_notification_card_exiting(const reach_notification_card *card)
{
    return card->exit_progress.to > 0.0f;
}

static inline uint64_t reach_notification_card_target(const reach_notification_card *card,
                                                      uint64_t part)
{
    return card->render_id * 2 + part;
}

static inline reach_motion reach_notification_card_x(const reach_notification_card *card,
                                                     float scale)
{
    const float slide = REACH_NOTIFICATION_POPUPS_SLIDE_DISTANCE * scale;
    const reach_motion entry = reach_motion_affine(&card->enter_progress, -slide, slide);
    reach_motion x = {};
    (void)reach_motion_combine(&entry, 1.0f, &card->swipe_offset, 1.0f, 0.0f, &x);
    return x;
}

int32_t reach_notification_popups_close_active(const reach_notification_popups *popups,
                                               const reach_notification_card *card);
void reach_notification_popups_dismiss(reach_notification_card *card, double now);
void reach_notification_popups_mark_showing_missed(reach_notification_popups *popups);
int32_t reach_notification_popups_refresh_hover(reach_notification_popups *popups, double now);

void reach_notification_popups_capsule_on_game_mode(void *capsule, int32_t enabled);
int32_t reach_notification_popups_capsule_wants_pointer_move(const void *capsule);
int32_t reach_notification_popups_capsule_pointer_sequence_active(const void *capsule);
void reach_notification_popups_capsule_handle_pointer(void *capsule,
                                                      const reach_pointer_event *event,
                                                      reach_capsule_pointer_result *out);
size_t reach_notification_popups_capsule_input_regions_at(const void *capsule, double now_seconds,
                                                          reach_rect_f32 *out_regions,
                                                          size_t max_regions);

#endif
