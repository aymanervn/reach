#ifndef REACH_PORTS_TRAY_PROVIDER_H
#define REACH_PORTS_TRAY_PROVIDER_H

#include <stddef.h>
#include <stdint.h>

#include "reach/core/tray.h"
#include "reach/support/util.h"

#ifdef __cplusplus
extern "C"
{
#endif

    typedef struct reach_tray_provider reach_tray_provider;

    typedef void (*reach_tray_changed_callback)(void *user);

    typedef struct reach_tray_provider_ops
    {
        reach_result (*refresh)(reach_tray_provider *provider);
        int32_t (*needs_refresh)(const reach_tray_provider *provider);
        size_t (*item_count)(const reach_tray_provider *provider);
        reach_result (*item_at)(const reach_tray_provider *provider, size_t index,
                                reach_tray_item *out_item);
        reach_result (*activate)(reach_tray_provider *provider, uint32_t item_id,
                                 reach_tray_action action);
        int32_t (*take_retired_icon)(reach_tray_provider *provider, uint64_t *out_icon_id);
        void (*release_retired_icon)(reach_tray_provider *provider, uint64_t icon_id);
        void (*set_changed_callback)(reach_tray_provider *provider,
                                     reach_tray_changed_callback callback, void *user);
        void (*destroy)(reach_tray_provider *provider);
    } reach_tray_provider_ops;

    typedef struct reach_tray_provider_port
    {
        reach_tray_provider *provider;
        reach_tray_provider_ops ops;
    } reach_tray_provider_port;

#ifdef __cplusplus
}
#endif

#endif
