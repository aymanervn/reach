#include "utf16_file_internal.h"

#include <shlobj.h>
#include <windows.h>

static const wchar_t reach_utf16_file_byte_order_mark = 0xFEFF;
static const LONGLONG REACH_UTF16_FILE_MAX_BYTES = 4 * 1024 * 1024;

reach_result reach_utf16_file_write_atomic(const wchar_t *path, const std::wstring &text)
{
    if (path == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }
    std::wstring directory(path);
    const size_t separator = directory.find_last_of(L"\\/");
    if (separator != std::wstring::npos)
    {
        directory.resize(separator);
        (void)SHCreateDirectoryExW(nullptr, directory.c_str(), nullptr);
    }
    std::wstring temp_path(path);
    temp_path.append(L".");
    temp_path.append(std::to_wstring(GetCurrentProcessId()));
    temp_path.append(L".");
    temp_path.append(std::to_wstring(GetCurrentThreadId()));
    temp_path.append(L".tmp");
    HANDLE file = CreateFileW(temp_path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
                              FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE)
    {
        return REACH_ERROR;
    }

    std::wstring output;
    output.push_back(reach_utf16_file_byte_order_mark);
    output.append(text);

    DWORD written = 0;
    DWORD byte_count = (DWORD)(output.size() * sizeof(wchar_t));
    int32_t ok = WriteFile(file, output.data(), byte_count, &written, nullptr) &&
                 written == byte_count && FlushFileBuffers(file);
    CloseHandle(file);
    if (!ok ||
        !MoveFileExW(temp_path.c_str(), path, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
    {
        DeleteFileW(temp_path.c_str());
        return REACH_ERROR;
    }
    return REACH_OK;
}

reach_result reach_utf16_file_read(const wchar_t *path, std::wstring *out_text)
{
    if (path == nullptr || out_text == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }
    out_text->clear();
    HANDLE file =
        CreateFileW(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                    nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE)
    {
        const DWORD error = GetLastError();
        return error == ERROR_FILE_NOT_FOUND || error == ERROR_PATH_NOT_FOUND ? REACH_OK
                                                                              : REACH_ERROR;
    }
    LARGE_INTEGER size = {};
    bool ok = GetFileSizeEx(file, &size) && size.QuadPart >= 0 &&
              size.QuadPart <= REACH_UTF16_FILE_MAX_BYTES && (size.QuadPart & 1) == 0;
    if (ok && size.QuadPart > 0)
    {
        out_text->resize(static_cast<size_t>(size.QuadPart) / sizeof(wchar_t));
        const DWORD bytes = static_cast<DWORD>(out_text->size() * sizeof(wchar_t));
        DWORD read = 0;
        ok = ReadFile(file, out_text->data(), bytes, &read, nullptr) && read == bytes;
    }
    CloseHandle(file);
    if (!ok)
    {
        out_text->clear();
        return REACH_ERROR;
    }
    if (!out_text->empty())
    {
        if (out_text->front() != reach_utf16_file_byte_order_mark)
        {
            out_text->clear();
            return REACH_ERROR;
        }
        out_text->erase(0, 1);
    }
    return REACH_OK;
}
