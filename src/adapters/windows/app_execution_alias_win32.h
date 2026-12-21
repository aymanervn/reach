#ifndef REACH_APP_EXECUTION_ALIAS_WIN32_H
#define REACH_APP_EXECUTION_ALIAS_WIN32_H

#include <stddef.h>
#include <stdint.h>

int32_t reach_app_execution_alias_find(const wchar_t *aliases_directory,
                                       const wchar_t *app_user_model_id, wchar_t *out_path,
                                       size_t path_count);

#endif
