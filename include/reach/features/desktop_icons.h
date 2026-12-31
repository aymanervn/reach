#ifndef REACH_FEATURES_DESKTOP_ICONS_H
#define REACH_FEATURES_DESKTOP_ICONS_H

#include "reach/core/config.h"
#include "reach/features/common/menu_commands.h"
#include "reach/features/feature_capsule.h"
#include "reach/features/feature_contract.h"
#include "reach/services/desktop_items.h"
#include "reach/services/icon_service.h"
#include "reach/services/item_drag.h"
#include "reach/services/item_menu.h"
#include "reach/services/recycle_bin.h"

#ifdef __cplusplus
extern "C"
{
#endif

    typedef struct reach_desktop_icons reach_desktop_icons;

    typedef reach_result reach_desktop_text_read(void *user, uint16_t *out_text, size_t capacity);

    typedef enum reach_desktop_drop_spot
    {
        REACH_DESKTOP_DROP_NONE = 0,
        REACH_DESKTOP_DROP_REFUSED,
        REACH_DESKTOP_DROP_RECYCLE_BIN
    } reach_desktop_drop_spot;

    typedef struct reach_desktop_icons_routes
    {
        void *user;
        void (*menu_failed)(void *user, reach_item_menu_action action);
        reach_desktop_text_read *read_text;
        int32_t (*clipboard_has_files)(void *user);
        void (*open_menu)(void *user, const reach_menu_request *request);
        void (*open_target)(void *user, const reach_feature_target *target);
        void (*open_with)(void *user, const uint16_t *path);
        reach_desktop_drop_spot (*drag_over_external)(void *user, const reach_point_i32 *point,
                                                      reach_rect_f32 dragged);
    } reach_desktop_icons_routes;

    typedef reach_result reach_desktop_icon_size_submit(void *context, int32_t size);

    typedef struct reach_desktop_icon_size_writer
    {
        void *context;
        reach_desktop_icon_size_submit *submit;
    } reach_desktop_icon_size_writer;

    typedef reach_result reach_desktop_icon_side_submit(void *context,
                                                        reach_config_desktop_icons_side side);

    typedef struct reach_desktop_icon_side_writer
    {
        void *context;
        reach_desktop_icon_side_submit *submit;
    } reach_desktop_icon_side_writer;

    reach_result reach_desktop_icons_create(reach_desktop_icons **out_icons);
    void reach_desktop_icons_destroy(reach_desktop_icons *icons);
    void reach_desktop_icons_attach_services(reach_desktop_icons *icons, reach_desktop_items *items,
                                             reach_item_menu_service *item_menu,
                                             reach_recycle_bin *recycle_bin,
                                             reach_icon_service *icon_service);
    void reach_desktop_icons_set_routes(reach_desktop_icons *icons,
                                        const reach_desktop_icons_routes *routes);
    void reach_desktop_icons_attach_item_drag(reach_desktop_icons *icons,
                                              reach_item_drag_service *item_drag);
    void reach_desktop_icons_bind_size_writer(reach_desktop_icons *icons,
                                              reach_desktop_icon_size_writer writer);
    void reach_desktop_icons_bind_side_writer(reach_desktop_icons *icons,
                                              reach_desktop_icon_side_writer writer);
    int32_t reach_desktop_icons_set_hidden(reach_desktop_icons *icons, int32_t hidden);
    int32_t reach_desktop_icons_set_obstacles(reach_desktop_icons *icons,
                                              const reach_rect_f32 *obstacles, size_t count);
    void reach_desktop_icons_render_dragged(const reach_desktop_icons *icons,
                                            const reach_theme *theme, reach_rect_f32 area,
                                            uint64_t parent_id, uint64_t first_id,
                                            reach_render_command_buffer *commands);
    int32_t reach_desktop_icons_leave(reach_desktop_icons *icons);
    const reach_ui_event_type *reach_desktop_icons_events(size_t *out_count);
    const reach_feature_capsule_ops *reach_desktop_icons_capsule_ops(void);
    const reach_feature_control_ops *reach_desktop_icons_control_ops(void);
    const reach_feature_surface_ops *reach_desktop_icons_surface_ops(void);
    reach_surface_traits reach_desktop_icons_surface_traits(void);

#ifdef __cplusplus
}
#endif

#endif
