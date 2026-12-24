#ifndef REACH_ADAPTERS_WINDOWS_PACKAGE_IDENTITY_H
#define REACH_ADAPTERS_WINDOWS_PACKAGE_IDENTITY_H

#include <stdint.h>

#include "reach/support/util.h"

#ifdef __cplusplus
extern "C"
{
#endif

    reach_result reach_windows_identity_sign_and_trust(const wchar_t *install_dir);

    reach_result reach_windows_identity_register(const wchar_t *install_dir);

    int32_t reach_windows_identity_registered(const wchar_t *install_dir);

    int32_t reach_windows_identity_registered_elsewhere(const wchar_t *install_dir);

    int32_t reach_windows_identity_signed(const wchar_t *install_dir);

    reach_result reach_windows_identity_remove(void);

#ifdef __cplusplus
}
#endif

#endif
