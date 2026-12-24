#ifndef REACH_PORTS_FILE_BROWSER_H
#define REACH_PORTS_FILE_BROWSER_H

#include <stdint.h>

#include "reach/support/util.h"

#ifdef __cplusplus
extern "C"
{
#endif

    typedef struct reach_file_browser reach_file_browser;

    typedef struct reach_file_browser_ops
    {
        reach_result (*open_default)(reach_file_browser *browser);
        reach_result (*open_path)(reach_file_browser *browser, const uint16_t *path);
        reach_result (*reveal_path)(reach_file_browser *browser, const uint16_t *path);
        reach_result (*open_shell_location)(reach_file_browser *browser,
                                            const uint16_t *shell_location);
        reach_result (*open_recycle_bin)(reach_file_browser *browser);
        int32_t (*path_exists)(reach_file_browser *browser, const uint16_t *path);
        void (*destroy)(reach_file_browser *browser);
    } reach_file_browser_ops;

    typedef struct reach_file_browser_port
    {
        reach_file_browser *browser;
        reach_file_browser_ops ops;
    } reach_file_browser_port;

#ifdef __cplusplus
}
#endif

#endif
