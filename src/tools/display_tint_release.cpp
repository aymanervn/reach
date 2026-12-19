#include "display_tint_release.h"

#include "reach/platform/windows_adapters.h"
#include "reach/support/util.h"

#include <memory>
#include <new>

void reach_tool_release_display_tint(void)
{
    uint16_t config_path[260] = {};
    reach_config_store_port store = {};
    if (reach_windows_default_config_path(config_path, 260) != REACH_OK ||
        reach_windows_create_config_store(config_path, &store) != REACH_OK)
    {
        reach_log_error("display tint release could not open the config");
        return;
    }
    std::unique_ptr<reach_config_snapshot> snapshot(new (std::nothrow) reach_config_snapshot{});
    reach_display_tint_port tint = {};
    if (snapshot != nullptr && store.ops.load(store.store, snapshot.get()) == REACH_OK &&
        snapshot->night_light && reach_windows_create_display_tint(&tint) == REACH_OK)
    {
        (void)tint.clear();
    }
    store.ops.destroy(store.store);
}
