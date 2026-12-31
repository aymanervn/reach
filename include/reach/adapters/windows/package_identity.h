#ifndef REACH_ADAPTERS_WINDOWS_PACKAGE_IDENTITY_H
#define REACH_ADAPTERS_WINDOWS_PACKAGE_IDENTITY_H

#include <stdint.h>

#include "reach/support/util.h"

#ifdef __cplusplus
extern "C"
{
#endif

    int32_t reach_windows_identity_machine_ready(const wchar_t *install_dir);

    reach_result reach_windows_identity_provision_machine(const wchar_t *install_dir);

    reach_result reach_windows_identity_register(const wchar_t *install_dir, int32_t allow_move,
                                                 int32_t *move_deferred);

    reach_result reach_windows_identity_reregister(const wchar_t *install_dir);

    reach_result reach_windows_identity_cleanup(const wchar_t *install_dir);

    reach_result reach_windows_identity_remove(const wchar_t *install_dir);

#ifdef __cplusplus
}
#endif

#endif
