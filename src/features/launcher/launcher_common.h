#ifndef REACH_FEATURES_LAUNCHER_COMMON_H
#define REACH_FEATURES_LAUNCHER_COMMON_H

#include "reach/features/launcher.h"

reach_launcher_state *reach_launcher_state_mut(reach_launcher *launcher);
void reach_launcher_set_pointer_context(reach_launcher *launcher,
                                        const reach_launcher_layout *layout);
void reach_launcher_set_search_error(reach_launcher *launcher, int32_t error);
void reach_launcher_reset_text_edit(reach_launcher *launcher);

typedef struct reach_launcher_text_event_result
{
    int32_t redraw;
    int32_t relayout;
} reach_launcher_text_event_result;

void reach_launcher_handle_text_event(reach_launcher *launcher, const reach_ui_event *event,
                                      reach_launcher_text_event_result *out_result);
reach_icon_service *reach_launcher_icons(reach_launcher *launcher);
const reach_search_candidate *reach_launcher_suggestion(const reach_launcher *launcher);
int32_t reach_launcher_completion_visible(const reach_launcher *launcher);
int32_t reach_launcher_completion_replaces_query(const reach_launcher *launcher);
int32_t reach_launcher_suggestion_elevates(const reach_launcher *launcher);
void reach_launcher_update_suggestion(reach_launcher *launcher);
uint32_t reach_launcher_search_generation(const reach_launcher *launcher);
void reach_launcher_set_retained_supported(reach_launcher *launcher, int32_t supported);
reach_motion reach_launcher_caret_opacity(const reach_launcher *launcher);
reach_motion reach_launcher_body_height_motion(const reach_launcher *launcher);
reach_motion reach_launcher_results_opacity_motion(const reach_launcher *launcher);
reach_pressable_feedback_style reach_launcher_pressable_feedback(reach_launcher *launcher);
void reach_launcher_fill_row_render_input(const reach_launcher *launcher,
                                          reach_launcher_render_input *input);

static inline reach_rect_motion reach_launcher_body_motion(const reach_launcher_layout *layout,
                                                           const reach_motion *height)
{
    reach_rect_motion bounds = {};
    reach_motion_set(&bounds.width, layout->bounds.width);
    bounds.height = *height;
    float minimum = 0.0f, maximum = 0.0f;
    if (layout->envelope_bounds.height > 0.0f &&
        reach_motion_range(height, &minimum, &maximum) == REACH_OK &&
        maximum > layout->envelope_bounds.height)
        bounds.height = reach_motion_clamp(height, 0.0f, layout->envelope_bounds.height);
    return bounds;
}

static inline const uint16_t *reach_launcher_category_label(size_t category)
{
    static const char16_t *const labels[REACH_SEARCH_CATEGORY_COUNT] = {
        u"All",   u"Apps",  u"Executables", u"Docs",   u"Images",
        u"Video", u"Music", u"Files",       u"Layouts"};
    REACH_ASSERT(category < REACH_SEARCH_CATEGORY_COUNT);
    return reinterpret_cast<const uint16_t *>(
        labels[category < REACH_SEARCH_CATEGORY_COUNT ? category : 0]);
}

static inline int32_t reach_launcher_message_row_visible(const reach_launcher_model *model)
{
    return model != nullptr && (model->search_error || model->category_empty) &&
           model->result_count == 0 && model->query_length > 0;
}

static inline size_t reach_launcher_visible_result_count(const reach_launcher_model *model)
{
    if (model == nullptr)
    {
        return 0;
    }
    size_t capacity = model->visible_result_capacity > 0 ? model->visible_result_capacity
                                                         : REACH_SEARCH_VISIBLE_RESULTS;
    return model->result_count < capacity ? model->result_count : capacity;
}

typedef enum reach_launcher_hit_type
{
    REACH_LAUNCHER_HIT_NONE = 0,
    REACH_LAUNCHER_HIT_SEARCH_RESULT = 2,
    REACH_LAUNCHER_HIT_SCROLLBAR = 3,
    REACH_LAUNCHER_HIT_CATEGORY = 4
} reach_launcher_hit_type;

typedef struct reach_launcher_hit_result
{
    reach_launcher_hit_type type;
    size_t index;
} reach_launcher_hit_result;

typedef enum reach_launcher_action_type
{
    REACH_LAUNCHER_ACTION_NONE = 0,
    REACH_LAUNCHER_ACTION_OPEN_RESULT = 2,
    REACH_LAUNCHER_ACTION_REVEAL_RESULT = 3,
    REACH_LAUNCHER_ACTION_SELECT_CATEGORY = 4
} reach_launcher_action_type;

typedef struct reach_launcher_action
{
    reach_launcher_action_type type;
    size_t result_index;
} reach_launcher_action;

typedef struct reach_launcher_event_context
{
    const reach_launcher_layout *layout;
} reach_launcher_event_context;

typedef struct reach_launcher_event_result
{
    int32_t handled;
    int32_t redraw;
    int32_t viewport_changed;
    int32_t capture_pointer;
    int32_t sync_pointer_subscriptions;
    reach_launcher_action action;
} reach_launcher_event_result;

reach_launcher_hit_result reach_launcher_hit_test(const reach_launcher_state *state,
                                                  const reach_launcher_layout *layout, int32_t x,
                                                  int32_t y);
reach_launcher_action reach_launcher_action_for_hit(const reach_launcher_model *model,
                                                    reach_launcher_hit_result hit);
void reach_launcher_pointer_down(reach_launcher *launcher, int32_t x, int32_t y,
                                 reach_pointer_button button,
                                 const reach_launcher_event_context *ctx,
                                 reach_launcher_event_result *out);
void reach_launcher_pointer_up(reach_launcher *launcher, int32_t x, int32_t y,
                               reach_pointer_button button, const reach_launcher_event_context *ctx,
                               reach_launcher_event_result *out);
void reach_launcher_pointer_move(reach_launcher *launcher, int32_t x, int32_t y,
                                 const reach_launcher_event_context *ctx,
                                 reach_launcher_event_result *out);
void reach_launcher_scrollbar_release(reach_launcher *launcher, reach_launcher_event_result *out);
void reach_launcher_pointer_leave(reach_launcher *launcher, reach_launcher_event_result *out);
void reach_launcher_pointer_cancel(reach_launcher *launcher, reach_launcher_event_result *out);
void reach_launcher_wheel(reach_launcher *launcher, int32_t x, int32_t y, int32_t wheel_delta,
                          const reach_launcher_event_context *ctx,
                          reach_launcher_event_result *out);

void reach_launcher_state_init(reach_launcher_state *state);
reach_result reach_launcher_open_state(reach_launcher_state *state);
reach_result reach_launcher_close_state(reach_launcher_state *state);
reach_result reach_launcher_set_query_state(reach_launcher_state *state, const uint16_t *query);
reach_result reach_launcher_set_results_state(reach_launcher_state *state,
                                              const reach_search_candidate *results, size_t count);
reach_result reach_launcher_set_terminal_command_result_state(reach_launcher_state *state,
                                                              const uint16_t *command,
                                                              const uint16_t *icon_ref);
reach_result reach_launcher_set_selected_result_state(reach_launcher_state *state, size_t index);
reach_result reach_launcher_select_next_result_state(reach_launcher_state *state);
reach_result reach_launcher_select_previous_result_state(reach_launcher_state *state);
size_t reach_launcher_result_scroll_offset_state(const reach_launcher_state *state);
reach_result reach_launcher_clear_results_state(reach_launcher_state *state);

#endif
