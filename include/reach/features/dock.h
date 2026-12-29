#ifndef REACH_FEATURES_DOCK_H
#define REACH_FEATURES_DOCK_H

#include <stddef.h>
#include <stdint.h>

#include "reach/core/pinned_app.h"
#include "reach/features/common/bar_visibility.h"
#include "reach/features/common/menu_commands.h"
#include "reach/features/feature_capsule.h"
#include "reach/features/feature_contract.h"
#include "reach/services/icon_service.h"
#include "reach/services/recycle_bin.h"
#include "reach/services/window_tracking.h"
#include "reach/support/util.h"

#ifdef __cplusplus
extern "C"
{
#endif

#define REACH_MAX_DOCK_RUNNING_APPS 96
#define REACH_MAX_DOCK_ITEMS (REACH_MAX_PINNED_APPS + REACH_MAX_DOCK_RUNNING_APPS)

    typedef enum reach_dock_control_slot
    {
        REACH_DOCK_CONTROL_NONE = 0,
        REACH_DOCK_CONTROL_ITEM = 1,
        REACH_DOCK_CONTROL_TRIGGER = 2
    } reach_dock_control_slot;

    typedef struct reach_dock_routes
    {
        void *user;

        void (*item_context_menu)(void *user, const reach_menu_request *request);

        void (*item_hovered)(void *user, const reach_menu_request *request);
        double (*hover_takeover_seconds)(void *user);
        void (*trigger_activated)(void *user, size_t trigger);
        void (*item_windows_changed)(void *user, const reach_menu_request *request);
        void (*render_dragged)(void *user, const reach_theme *theme, reach_rect_f32 area,
                               uint64_t parent_id, uint64_t first_id,
                               reach_render_command_buffer *commands);
    } reach_dock_routes;

    typedef reach_result reach_dock_size_submit(void *context, int32_t size_percent);

    typedef struct reach_dock_size_writer
    {
        void *context;
        reach_dock_size_submit *submit;
    } reach_dock_size_writer;

#define REACH_DOCK_TRIGGER_PRIMARY 0

    typedef struct reach_dock reach_dock;

    reach_result reach_dock_create(reach_dock **out_animations);
    void reach_dock_destroy(reach_dock *animations);
    void reach_dock_attach_services(reach_dock *dock, reach_icon_service *icons,
                                    reach_window_tracking *windows);
    void reach_dock_bind_size_writer(reach_dock *dock, reach_dock_size_writer writer);
    void reach_dock_set_routes(reach_dock *dock, const reach_dock_routes *routes);
    const reach_feature_capsule_ops *reach_dock_capsule_ops(void);
    const reach_bar_reveal_ops *reach_dock_reveal_ops(void);
    void reach_dock_attach_recycle_bin(reach_dock *dock, reach_recycle_bin *recycle_bin);

    typedef enum reach_dock_drop_spot
    {
        REACH_DOCK_DROP_NONE = 0,
        REACH_DOCK_DROP_REFUSED,
        REACH_DOCK_DROP_RECYCLE_BIN
    } reach_dock_drop_spot;

    reach_dock_drop_spot reach_dock_aim_drop(reach_dock *dock, const reach_point_i32 *point,
                                             reach_rect_f32 dragged, int32_t *out_redraw);

    enum
    {
        REACH_DOCK_FEEDBACK_TRIGGER = REACH_MAX_DOCK_ITEMS
    };
    int32_t reach_dock_retain_context_feedback(reach_dock *dock);
    const reach_feature_control_ops *reach_dock_control_ops(void);
    const reach_feature_surface_ops *reach_dock_surface_ops(void);
    reach_surface_traits reach_dock_surface_traits(void);
    int32_t reach_dock_resolve_anchor(const void *capsule, uint32_t slot, size_t index,
                                      uint64_t identity, reach_feature_anchor *out);

#ifdef __cplusplus
}
#endif

#endif
