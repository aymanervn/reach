#ifndef REACHCTL_COMMON_H
#define REACHCTL_COMMON_H

#include "reach/support/util.h"

#include <windows.h>
#include <stdint.h>

void reachctl_print(const wchar_t *message);

reach_result reachctl_target_exe(uint16_t *path, DWORD path_count);
int32_t reachctl_deploy_root(const uint16_t *exe_path, wchar_t *out_root, DWORD capacity);
reach_result reachctl_initialize_config(void);
int32_t reachctl_update_pending(void);

#endif
