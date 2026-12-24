#ifndef REACH_APP_MANIFEST_WIN32_H
#define REACH_APP_MANIFEST_WIN32_H

#include <stdint.h>

#include <string>

int32_t reach_app_manifest_value(const std::wstring &manifest_path,
                                 const wchar_t *app_user_model_id, const wchar_t *name,
                                 std::wstring *out_value);
int32_t reach_app_needs_window_host(const wchar_t *app_user_model_id);

#endif
