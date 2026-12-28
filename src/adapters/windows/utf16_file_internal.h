#ifndef REACH_ADAPTERS_WINDOWS_UTF16_FILE_INTERNAL_H
#define REACH_ADAPTERS_WINDOWS_UTF16_FILE_INTERNAL_H

#include "reach/support/util.h"

#include <string>

reach_result reach_utf16_file_write_atomic(const wchar_t *path, const std::wstring &text);
reach_result reach_utf16_file_read(const wchar_t *path, std::wstring *out_text);

#endif
