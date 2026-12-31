#ifndef REACH_FEATURES_DESKTOP_ICONS_INTERNAL_H
#define REACH_FEATURES_DESKTOP_ICONS_INTERNAL_H

#include "reach/core/config.h"
#include "reach/features/common/draggable.h"
#include "reach/features/common/text_edit.h"
#include "reach/features/desktop_icons.h"

#include "reach/support/motion.h"

#include <vector>

inline constexpr size_t reach_desktop_icons_none = SIZE_MAX;

struct reach_desktop_icon_label
{
    size_t first_length;
    size_t second_start;
    std::vector<uint16_t> second_line;
    float width;
    bool measured;
};

struct reach_desktop_icon
{
    reach_desktop_item item;
    std::vector<uint16_t> previous_path;
    bool rename_pending;
    reach_desktop_icon_label label;
    reach_desktop_cell home;
    reach_desktop_cell cell;
    reach_desktop_cell target;
    bool saved;
    bool arriving;
    bool leaving;
    bool selected;
    bool selected_before_box;
    bool selected_before_press;
};

enum reach_desktop_icons_gesture
{
    REACH_DESKTOP_ICONS_IDLE = 0,
    REACH_DESKTOP_ICONS_PRESS,
    REACH_DESKTOP_ICONS_DRAG,
    REACH_DESKTOP_ICONS_BOX,
    REACH_DESKTOP_ICONS_MORE,
    REACH_DESKTOP_ICONS_INTERRUPTED
};

enum reach_desktop_undo_kind
{
    REACH_DESKTOP_UNDO_RENAME = 0,
    REACH_DESKTOP_UNDO_DELETE,
    REACH_DESKTOP_UNDO_PLACES
};

struct reach_desktop_undo
{
    reach_desktop_undo_kind kind;
    std::vector<reach_desktop_item> items;
    std::vector<reach_desktop_placement> places;
    int32_t icon_size;
    int64_t time;
};

struct reach_desktop_saving_target
{
    bool refused;
    reach_desktop_item item;
};

struct reach_desktop_icons
{
    reach_desktop_items *service;
    reach_item_menu_service *item_menu;
    reach_item_drag_service *item_drag;
    reach_desktop_icons_routes routes;
    reach_recycle_bin *recycle_bin;
    reach_icon_service *icon_service;
    std::vector<reach_desktop_icon> list;
    std::vector<reach_desktop_icon> departed;
    size_t total;
    reach_desktop_icon more;
    std::vector<reach_rect_f32> obstacles;
    reach_motion presence;
    bool hidden;
    reach_recycle_bin_snapshot recycle_bin_snapshot;
    uint32_t items_generation;
    int32_t enabled;
    int32_t bundled_font;
    bool layout_dirty;
    bool metrics_dirty;
    reach_rect_f32 bounds;
    float scale;
    reach_point_f32 grid_origin;
    float cell_width;
    float cell_height;
    int32_t rows;
    int32_t columns;
    double icons_retained_at;

    reach_desktop_icons_gesture gesture;
    reach_draggable drag;
    reach_point_f32 drag_offset;
    reach_rect_f32 box;
    size_t pressed;
    size_t last_clicked;
    bool open_armed;
    bool more_pressed;
    bool more_armed;
    bool menu_armed;
    bool press_ctrl;
    bool press_shift;
    bool press_was_selected;

    int32_t icon_size;
    bool align_left;
    reach_desktop_icon_size_writer size_writer;
    reach_desktop_icon_side_writer side_writer;
    bool refill_due;
    bool save_due;
    size_t current;
    size_t anchor;
    std::vector<uint16_t> search;
    double searched_at;
    std::vector<reach_desktop_undo> undo;
    bool pending_size_restore;
    int32_t pending_size_target;
    std::vector<reach_desktop_placement> pending_size_places;

    size_t editing;
    reach_text_edit edit;
    std::vector<uint16_t> edit_extension;
    reach_rect_f32 edit_rect;
    double paste_due;
    double paste_until;

    std::vector<reach_desktop_item> menu_items;
    reach_point_i32 menu_point;

    std::vector<reach_desktop_icon> known;
    double created_until;
    const char16_t *created_name;
    bool undo_due;
    reach_desktop_cell arrival;
    double arrival_until;
    double leaving_until;

    size_t drop_target;
    bool external_drop_told;
    reach_desktop_drop_spot external_drop_spot;
    bool aim_has_delta;
    int32_t aim_dx;
    int32_t aim_dy;
    double aim_due;
    bool aim_shown;
    reach_motion aim_opacity;
    int32_t hide_recycle_bin;
    std::vector<reach_desktop_saving_target> saving_targets;
    size_t hovered;
    double hover_due;
    bool tip_shown;
    reach_rect_f32 tip_rect;
};

struct reach_desktop_icon_metrics
{
    float cell_width;
    float cell_height;
    float label_top;
};

reach_desktop_icon_metrics reach_desktop_icons_metrics(const reach_desktop_icons *icons);

int32_t reach_desktop_icons_set_enabled(reach_desktop_icons *icons, int32_t enabled);
int32_t reach_desktop_icons_set_icon_size(reach_desktop_icons *icons, int32_t size);
int32_t reach_desktop_icons_set_side(reach_desktop_icons *icons,
                                     reach_config_desktop_icons_side side);
int32_t reach_desktop_icons_set_bundled_font(reach_desktop_icons *icons, int32_t bundled_font);
void reach_desktop_icons_retain(reach_desktop_icons *icons);
int32_t reach_desktop_icons_arrange(reach_desktop_icons *icons, reach_rect_f32 monitor,
                                    float dpi_scale, const reach_text_measure_port *text_measure);
reach_result reach_desktop_icons_render(const reach_desktop_icons *icons, const reach_theme *theme,
                                        reach_render_command_buffer *commands);

const uint16_t *reach_desktop_icons_icon_ref(const reach_desktop_icons *icons, size_t index);
uint64_t reach_desktop_icons_icon_id(const reach_desktop_icons *icons, size_t index);
void reach_desktop_icons_remember_path(reach_desktop_icon *icon);
int32_t reach_desktop_icons_icon_px(const reach_desktop_icons *icons);
reach_desktop_icon_label reach_desktop_icons_wrap(const reach_desktop_icons *icons,
                                                  const reach_text_measure_port *text_measure,
                                                  const uint16_t *name, bool extension_aware);

reach_rect_f32 reach_desktop_icons_cell_rect(const reach_desktop_icons *icons,
                                             reach_desktop_cell cell);
reach_rect_f32 reach_desktop_icons_highlight_rect(const reach_desktop_icons *icons,
                                                  reach_rect_f32 cell);
static inline bool reach_desktop_icons_overlap(reach_rect_f32 a, reach_rect_f32 b)
{
    return a.x < b.x + b.width && b.x < a.x + a.width && a.y < b.y + b.height &&
           b.y < a.y + a.height;
}

void reach_desktop_icons_place(reach_desktop_icons *icons);
void reach_desktop_icons_aim(reach_desktop_icons *icons);
void reach_desktop_icons_line_up(reach_desktop_icons *icons, const std::vector<size_t> &order);
reach_desktop_cell reach_desktop_icons_cell_at(const reach_desktop_icons *icons, float x, float y);

size_t reach_desktop_icons_find(const std::vector<reach_desktop_icon> &list,
                                const reach_desktop_item &item);
void reach_desktop_icons_select_only(reach_desktop_icons *icons, size_t index);
void reach_desktop_icons_select_range(reach_desktop_icons *icons, size_t from, size_t to);
int32_t reach_desktop_icons_clear_selection(reach_desktop_icons *icons);
void reach_desktop_icons_open(const reach_desktop_item &item, reach_capsule_action *out);
int32_t reach_desktop_icons_forget_hover(reach_desktop_icons *icons);
void reach_desktop_icons_hover(reach_desktop_icons *icons, size_t index);

void reach_desktop_icons_run(reach_desktop_icons *icons, reach_item_menu_action action,
                             const std::vector<reach_desktop_item> &items, bool can_undo = false,
                             int64_t deleted_after = 0);
void reach_desktop_icons_save_places(reach_desktop_icons *icons);
void reach_desktop_icons_remember_places(reach_desktop_icons *icons);
void reach_desktop_icons_delete(reach_desktop_icons *icons,
                                const std::vector<reach_desktop_item> &items, bool permanently);
void reach_desktop_icons_hide(reach_desktop_icons *icons,
                              const std::vector<reach_desktop_item> &items);
void reach_desktop_icons_restore_places(reach_desktop_icons *icons,
                                        const std::vector<reach_desktop_placement> &places);
void reach_desktop_icons_undo_last(reach_desktop_icons *icons);
void reach_desktop_icons_adopt_created(reach_desktop_icons *icons);
void reach_desktop_icons_expect_created(reach_desktop_icons *icons, const char16_t *name);
void reach_desktop_icons_sort(reach_desktop_icons *icons, reach_item_menu_reply order);
void reach_desktop_icons_resize(reach_desktop_icons *icons, int32_t size);
void reach_desktop_icons_choose_side(reach_desktop_icons *icons,
                                     reach_config_desktop_icons_side side);
void reach_desktop_icons_open_menu(reach_desktop_icons *icons, const reach_pointer_event *event,
                                   float x, float y);
bool reach_desktop_icons_menu_command(reach_desktop_icons *icons, uint32_t command);
void reach_desktop_icons_request_undo(reach_desktop_icons *icons);
bool reach_desktop_icons_take_replies(reach_desktop_icons *icons);

std::vector<reach_desktop_item> reach_desktop_icons_selected(const reach_desktop_icons *icons,
                                                             bool with_recycle_bin);
size_t reach_desktop_icons_index_at(const reach_desktop_icons *icons, float x, float y);
void reach_desktop_icons_expect_arrivals(reach_desktop_icons *icons, float x, float y);
void reach_desktop_icons_report_failure(reach_desktop_icons *icons, reach_item_menu_action action);

void reach_desktop_icons_aim_external(reach_desktop_icons *icons, float x, float y);
void reach_desktop_icons_leave_external(reach_desktop_icons *icons);
int32_t reach_desktop_icons_set_hide_recycle_bin(reach_desktop_icons *icons, int32_t has_bin);
size_t reach_desktop_icons_drop_target_at(const reach_desktop_icons *icons, float x, float y,
                                          bool dragging_selection);
void reach_desktop_icons_drop_selection(reach_desktop_icons *icons, size_t target, bool copy);
void reach_desktop_icons_copy_to(reach_desktop_icons *icons,
                                 const std::vector<reach_desktop_item> &items, float x, float y);
size_t reach_desktop_icons_file_name(const uint16_t *path);
bool reach_desktop_icons_drag_out(reach_desktop_icons *icons, const reach_pointer_event *event);
bool reach_desktop_icons_take_drops(reach_desktop_icons *icons);

void reach_desktop_icons_begin_rename(reach_desktop_icons *icons, size_t index);
void reach_desktop_icons_end_rename(reach_desktop_icons *icons, bool save);
void reach_desktop_icons_paste_text(reach_desktop_icons *icons);
void reach_desktop_icons_edit_key(reach_desktop_icons *icons, const reach_ui_event *event);
void reach_desktop_icons_arrange_overlays(reach_desktop_icons *icons,
                                          const reach_text_measure_port *text_measure);

void reach_desktop_icons_handle_event(void *capsule, const reach_ui_event *event,
                                      reach_capsule_event_result *out);

void reach_desktop_icons_handle_pointer(void *capsule, const reach_pointer_event *event,
                                        reach_capsule_pointer_result *out);
int32_t reach_desktop_icons_tracking(const void *capsule);
void reach_desktop_icons_stop_gesture(reach_desktop_icons *icons);

#endif
