#ifndef REACH_FEATURES_LAUNCHER_H
#define REACH_FEATURES_LAUNCHER_H

#include <stddef.h>
#include <stdint.h>

#include "reach/core/render_commands.h"
#include "reach/core/theme.h"
#include "reach/core/ui_events.h"
#include "reach/features/common/keyed_rows.h"
#include "reach/features/common/layout_input.h"
#include "reach/features/common/scroll_view.h"
#include "reach/features/common/selection_pill.h"
#include "reach/features/common/text_edit.h"
#include "reach/features/common/pressable.h"
#include "reach/features/feature_capsule.h"
#include "reach/features/feature_contract.h"
#include "reach/ports/text_measure.h"
#include "reach/services/icon_service.h"
#include "reach/services/search.h"
#include "reach/services/window_layout.h"
#include "reach/support/layout.h"
#include "reach/support/search_types.h"

#ifdef __cplusplus
extern "C"
{
#endif

    typedef enum reach_launcher_result_action_kind
    {
        REACH_LAUNCHER_RESULT_OPEN_SEARCH = 0,
        REACH_LAUNCHER_RESULT_RUN_TERMINAL_COMMAND = 1,
        REACH_LAUNCHER_RESULT_OPEN_LAYOUT = 2
    } reach_launcher_result_action_kind;

    typedef struct reach_launcher_layout_result
    {
        uint32_t id;
        reach_snap_layout shape;
        uint16_t icons[REACH_SNAP_LAYOUT_MAX_SPOTS][REACH_SEARCH_RESULT_PATH_CAPACITY];
    } reach_launcher_layout_result;

    typedef union reach_launcher_result_payload
    {
        reach_search_candidate search;
        uint16_t terminal_command[REACH_MAX_SEARCH_CHARS + 1];
        reach_launcher_layout_result layout;
    } reach_launcher_result_payload;

    typedef enum reach_launcher_group_kind
    {
        REACH_LAUNCHER_GROUP_BEST_MATCH = 0,
        REACH_LAUNCHER_GROUP_APPS = 1,
        REACH_LAUNCHER_GROUP_FILES = 2,
        REACH_LAUNCHER_GROUP_COUNT = 3
    } reach_launcher_group_kind;

    typedef struct reach_launcher_group_info
    {
        int32_t present;
        size_t first_row;
        size_t row_count;
        size_t match_count;
        int32_t match_count_open;
        float header_y_dp;
    } reach_launcher_group_info;

    typedef struct reach_launcher_result
    {
        uint16_t title[REACH_SEARCH_RESULT_NAME_CAPACITY];
        uint16_t subtitle[REACH_SEARCH_RESULT_PATH_CAPACITY];
        uint16_t full_path[REACH_SEARCH_RESULT_PATH_CAPACITY];
        uint16_t icon_path[REACH_SEARCH_RESULT_PATH_CAPACITY];
        reach_search_result_kind visual_kind;
        reach_launcher_result_action_kind action;
        reach_launcher_result_payload payload;
        uint8_t group;
        float y_dp;
    } reach_launcher_result;

    typedef struct reach_launcher_model
    {
        int32_t open;
        uint16_t query[REACH_MAX_SEARCH_CHARS + 1];
        size_t query_length;
        reach_launcher_result results[REACH_SEARCH_MAX_RESULTS];
        size_t result_count;
        reach_launcher_group_info groups[REACH_LAUNCHER_GROUP_COUNT];
        reach_search_category category;
        int32_t categories_visible;
        int32_t category_empty;
        float content_height_dp;
        size_t selected_result_index;
        int32_t selection_moved;
        int32_t selection_none;
        size_t visible_result_capacity;
        int32_t search_error;
    } reach_launcher_model;

#define REACH_LAUNCHER_BOUNCE_HEADROOM_DP 48.0f
#define REACH_LAUNCHER_SCREEN_MARGIN_DP 24.0f
#define REACH_LAUNCHER_WIDTH_DP 640.0f
#define REACH_LAUNCHER_SEARCH_HEIGHT_DP 48.0f
#define REACH_LAUNCHER_ROW_HEIGHT_DP 50.0f
#define REACH_LAUNCHER_GROUP_HEADER_HEIGHT_DP 26.0f
#define REACH_LAUNCHER_GROUP_ROW_LIMIT 10
#define REACH_LAUNCHER_CATEGORY_HEIGHT_DP 22.0f
#define REACH_LAUNCHER_CATEGORY_GAP_DP 6.0f
#define REACH_LAUNCHER_CATEGORY_PADDING_DP 12.0f
#define REACH_LAUNCHER_CATEGORY_INSET_DP 16.0f
#define REACH_LAUNCHER_RESULTS_PADDING_DP 8.0f
#define REACH_LAUNCHER_FOOTER_HEIGHT_DP 40.0f

    typedef struct reach_launcher_layout
    {
        reach_rect_f32 bounds;
        reach_rect_f32 envelope_bounds;
        reach_rect_f32 search_box;
        reach_rect_f32 search_text_input;
        reach_rect_f32 search_icon;
        reach_rect_f32 search_suggestion_icon;
        reach_rect_f32 search_results;
        reach_rect_f32 category_bar;
        reach_rect_f32 category_pills[REACH_SEARCH_CATEGORY_COUNT];
        reach_rect_f32 search_result_items;
        reach_rect_f32 search_result_scrollbar_track;
        reach_rect_f32 footer;
    } reach_launcher_layout;

    reach_result reach_launcher_layout_compute(const reach_launcher_model *launcher,
                                               const reach_ui_layout_input *input,
                                               reach_launcher_layout *out_layout);
    void
    reach_launcher_layout_place_categories(reach_launcher_layout *layout,
                                           const float label_widths[REACH_SEARCH_CATEGORY_COUNT],
                                           float dpi_scale);

#define REACH_LAUNCHER_ROW_CAPACITY 32

    typedef struct reach_launcher_state reach_launcher_state;

    typedef struct reach_launcher reach_launcher;

    reach_result reach_launcher_create(reach_launcher **out_launcher);
    void reach_launcher_destroy(reach_launcher *launcher);

    const reach_launcher_state *reach_launcher_state_ptr(reach_launcher *launcher);

    const reach_feature_capsule_ops *reach_launcher_capsule_ops(void);

    typedef struct reach_launcher_arrange_context
    {
        const reach_theme *theme;
        reach_rect_f32 monitor_bounds;
        float dpi_scale;
        reach_text_measure_port text_measure;
    } reach_launcher_arrange_context;

    int32_t reach_launcher_arrange(reach_launcher *launcher,
                                   const reach_launcher_arrange_context *ctx);

    int32_t reach_launcher_set_open(reach_launcher *launcher, int32_t open);
    void reach_launcher_surface_hidden(reach_launcher *launcher);
    reach_result reach_launcher_set_query(reach_launcher *launcher, const uint16_t *query);
    reach_result reach_launcher_set_results(reach_launcher *launcher,
                                            const reach_search_candidate *results, size_t count);
    reach_result reach_launcher_clear_results(reach_launcher *launcher);

    void reach_launcher_attach_search(reach_launcher *launcher, reach_search_service *search);

    void reach_launcher_attach_layouts(reach_launcher *launcher, reach_window_layout *layouts);

    void reach_launcher_attach_icons(reach_launcher *launcher, reach_icon_service *icons);
    void reach_launcher_set_terminal_icon_ref(reach_launcher *launcher, const uint16_t *icon_ref);
    reach_result reach_launcher_start(reach_launcher *launcher);
    void reach_launcher_cancel_search(reach_launcher *launcher);

    const reach_ui_event_type *reach_launcher_activation_events(size_t *out_count);
    const reach_ui_event_type *reach_launcher_window_events(size_t *out_count);

    int32_t reach_launcher_is_open(reach_launcher *launcher);

    typedef struct reach_launcher_render_input
    {
        const reach_theme *theme;
        const reach_launcher_model *model;
        const reach_launcher_layout *layout;

        const reach_keyed_row *rows;
        const reach_launcher_result *row_results;
        const uint64_t *row_icon_ids;
        const uint64_t (*row_spot_icon_ids)[REACH_SNAP_LAYOUT_MAX_SPOTS];
        size_t row_start;
        float row_pitch;
        const reach_scroll_view *scroll;
        reach_rect_motion selection;
        int32_t has_selection;
        reach_motion selection_accent;
        const reach_motion *row_selected;
        reach_motion press_feedback;
        size_t press_index;
        int32_t has_press;
        size_t press_category;
        int32_t has_category_press;
        reach_motion hover_opacity;
        size_t hover_index;
        int32_t has_hover;
        float dpi_scale;
        int32_t text_alignment_leading;

        reach_motion caret_opacity;
        int32_t caret_retained;
        int32_t caret_index;
        int32_t caret_visible;
        int32_t selection_start;
        int32_t selection_end;
        reach_motion body_height;
        reach_motion results_opacity;
        const reach_search_candidate *suggestion;
        uint64_t suggestion_icon_id;
        int32_t completion_visible;
        int32_t completion_replaces_query;
        int32_t suggestion_elevates;
        int32_t show_full_paths;
        reach_text_measure_port text_measure;
    } reach_launcher_render_input;

    struct reach_launcher_state
    {
        reach_launcher_model model;
        reach_pressable pressable;
        reach_scroll_view scroll;

        reach_text_edit launcher_text_edit;
        int32_t launcher_caret_visible;
    };

    reach_result reach_launcher_build_render_commands(const reach_launcher_render_input *input,
                                                      reach_render_command_buffer *out_commands);

    typedef struct reach_launcher_render_context
    {
        const reach_theme *theme;
        const reach_launcher_layout *layout;
        float dpi_scale;
        int32_t retained_supported;
        reach_text_measure_port text_measure;
    } reach_launcher_render_context;

    reach_result reach_launcher_append_render_commands(reach_launcher *launcher,
                                                       const reach_launcher_render_context *ctx,
                                                       reach_render_command_buffer *out_commands);
    reach_result reach_launcher_append_surface_render_commands(
        reach_launcher *launcher, const reach_theme *theme, float dpi_scale,
        int32_t retained_supported, const reach_text_measure_port *text_measure,
        reach_render_command_buffer *out_commands);

    const reach_feature_control_ops *reach_launcher_control_ops(void);
    const reach_feature_surface_ops *reach_launcher_surface_ops(void);

#ifdef __cplusplus
}
#endif

#endif
