#include "reach/adapters/windows/diagnostics_log.h"

#include "reach/support/diagnostics_log.h"
#include "reach/support/util.h"

#include <windows.h>
#include <knownfolders.h>
#include <shlobj.h>
#include <shellapi.h>
#include <shlwapi.h>

#include <algorithm>
#include <string>
#include <vector>
#include <wchar.h>

static const wchar_t *REACH_DIAGNOSTICS_MUTEX_NAME = L"Local\\Reach.Diagnostics.Log";
static const DWORD REACH_DIAGNOSTICS_MUTEX_WAIT_MS = 2000;
static const wchar_t *REACH_DIAGNOSTICS_NOTICE_FILE = L"notice.pending";

static char reach_diagnostics_process[32] = "reach";
static HANDLE reach_diagnostics_mutex = nullptr;
static wchar_t reach_diagnostics_dir[MAX_PATH] = {};
static INIT_ONCE reach_diagnostics_dir_once = INIT_ONCE_STATIC_INIT;

static BOOL CALLBACK reach_diagnostics_resolve_directory(PINIT_ONCE, PVOID, PVOID *)
{
    PWSTR local_app_data = nullptr;
    if (FAILED(SHGetKnownFolderPath(FOLDERID_LocalAppData, KF_FLAG_DEFAULT, nullptr,
                                    &local_app_data)) ||
        local_app_data == nullptr)
    {
        return TRUE;
    }

    wchar_t path[MAX_PATH] = {};
    int ok = wcscpy_s(path, MAX_PATH, local_app_data) == 0;
    CoTaskMemFree(local_app_data);
    if (!ok || !PathAppendW(path, L"Reach"))
    {
        return TRUE;
    }

    CreateDirectoryW(path, nullptr);
    if (!PathAppendW(path, L"diagnostics"))
    {
        return TRUE;
    }

    if (!CreateDirectoryW(path, nullptr) && GetLastError() != ERROR_ALREADY_EXISTS)
    {
        return TRUE;
    }

    wcscpy_s(reach_diagnostics_dir, MAX_PATH, path);
    return TRUE;
}

int32_t reach_diagnostics_directory(wchar_t *out_path, size_t path_count)
{
    if (out_path == nullptr || path_count == 0)
    {
        return 0;
    }

    InitOnceExecuteOnce(&reach_diagnostics_dir_once, reach_diagnostics_resolve_directory, nullptr,
                        nullptr);
    if (reach_diagnostics_dir[0] == 0)
    {
        out_path[0] = 0;
        return 0;
    }

    return wcscpy_s(out_path, path_count, reach_diagnostics_dir) == 0;
}

static int reach_diagnostics_generation_path(int32_t generation, wchar_t *out_path)
{
    wchar_t directory[MAX_PATH] = {};
    if (!reach_diagnostics_directory(directory, MAX_PATH))
    {
        return 0;
    }

    wchar_t name[32] = {};
    if (generation == 0)
    {
        wcscpy_s(name, L"events.log");
    }
    else
    {
        swprintf_s(name, L"events.%d.log", (int)generation);
    }

    wcscpy_s(out_path, MAX_PATH, directory);
    return PathAppendW(out_path, name);
}

static void reach_diagnostics_rotate(void)
{
    reach_log_rotation_step steps[REACH_DIAGNOSTICS_LOG_KEEP + 1] = {};
    uint32_t count =
        reach_log_rotation_steps(REACH_DIAGNOSTICS_LOG_KEEP, steps, REACH_DIAGNOSTICS_LOG_KEEP + 1);
    for (uint32_t index = 0; index < count; ++index)
    {
        wchar_t from[MAX_PATH] = {};
        if (!reach_diagnostics_generation_path(steps[index].from, from))
        {
            continue;
        }

        if (steps[index].to < 0)
        {
            DeleteFileW(from);
            continue;
        }

        wchar_t to[MAX_PATH] = {};
        if (reach_diagnostics_generation_path(steps[index].to, to))
        {
            MoveFileExW(from, to, MOVEFILE_REPLACE_EXISTING);
        }
    }
}

static HANDLE reach_diagnostics_open_live(void)
{
    wchar_t path[MAX_PATH] = {};
    if (!reach_diagnostics_generation_path(0, path))
    {
        return INVALID_HANDLE_VALUE;
    }

    return CreateFileW(path, FILE_APPEND_DATA,
                       FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_ALWAYS,
                       FILE_ATTRIBUTE_NORMAL, nullptr);
}

void reach_diagnostics_log_write(const char *level, const char *message)
{
    if (message == nullptr)
    {
        return;
    }

    SYSTEMTIME now = {};
    GetSystemTime(&now);
    reach_log_timestamp stamp = {now.wYear,   now.wMonth,  now.wDay,         now.wHour,
                                 now.wMinute, now.wSecond, now.wMilliseconds};

    char line[REACH_DIAGNOSTICS_LINE_CAPACITY] = {};
    size_t length = reach_log_format_line(line, sizeof(line), &stamp, reach_diagnostics_process,
                                          GetCurrentProcessId(), level, message);
    if (length == 0)
    {
        return;
    }

    bool locked = false;
    if (reach_diagnostics_mutex != nullptr)
    {
        DWORD wait = WaitForSingleObject(reach_diagnostics_mutex, REACH_DIAGNOSTICS_MUTEX_WAIT_MS);
        locked = wait == WAIT_OBJECT_0 || wait == WAIT_ABANDONED;
    }

    HANDLE file = reach_diagnostics_open_live();
    if (file != INVALID_HANDLE_VALUE)
    {
        LARGE_INTEGER size = {};
        if (locked && GetFileSizeEx(file, &size) &&
            reach_log_rotation_needed((uint64_t)size.QuadPart, length,
                                      REACH_DIAGNOSTICS_LOG_LIMIT_BYTES))
        {
            CloseHandle(file);
            reach_diagnostics_rotate();
            file = reach_diagnostics_open_live();
        }

        if (file != INVALID_HANDLE_VALUE)
        {
            DWORD written = 0;
            WriteFile(file, line, (DWORD)length, &written, nullptr);
            CloseHandle(file);
        }
    }

    if (locked)
    {
        ReleaseMutex(reach_diagnostics_mutex);
    }
}

static void reach_diagnostics_sink(const char *level, const char *message)
{
    reach_diagnostics_log_write(level, message);
}

void reach_diagnostics_log_install(const char *process_name)
{
    if (process_name != nullptr && process_name[0] != 0)
    {
        strncpy_s(reach_diagnostics_process, sizeof(reach_diagnostics_process), process_name,
                  _TRUNCATE);
    }

    if (reach_diagnostics_mutex == nullptr)
    {
        reach_diagnostics_mutex = CreateMutexW(nullptr, FALSE, REACH_DIAGNOSTICS_MUTEX_NAME);
    }

    reach_log_set_sink(reach_diagnostics_sink);
}

static size_t reach_diagnostics_read_file(const wchar_t *path, char *out, size_t capacity)
{
    if (out == nullptr || capacity == 0)
    {
        return 0;
    }

    out[0] = 0;
    HANDLE file =
        CreateFileW(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                    nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE)
    {
        return 0;
    }

    LARGE_INTEGER size = {};
    size_t usable = capacity - 1;
    size_t skip = 0;
    if (GetFileSizeEx(file, &size) && (uint64_t)size.QuadPart > usable)
    {
        LARGE_INTEGER offset = {};
        offset.QuadPart = size.QuadPart - (LONGLONG)usable;
        SetFilePointerEx(file, offset, nullptr, FILE_BEGIN);
        skip = 1;
    }

    DWORD read = 0;
    BOOL ok = ReadFile(file, out, (DWORD)usable, &read, nullptr);
    CloseHandle(file);
    if (!ok)
    {
        out[0] = 0;
        return 0;
    }

    out[read] = 0;
    if (skip)
    {
        char *newline = (char *)memchr(out, '\n', read);
        if (newline == nullptr)
        {
            out[0] = 0;
            return 0;
        }
        size_t drop = (size_t)(newline - out) + 1;
        memmove(out, out + drop, read - drop + 1);
        read -= (DWORD)drop;
    }
    return read;
}

size_t reach_diagnostics_read_log(char *out, size_t capacity)
{
    wchar_t path[MAX_PATH] = {};
    if (!reach_diagnostics_generation_path(0, path))
    {
        if (out != nullptr && capacity > 0)
        {
            out[0] = 0;
        }
        return 0;
    }
    return reach_diagnostics_read_file(path, out, capacity);
}

static int reach_diagnostics_notice_path(wchar_t *out_path)
{
    return reach_diagnostics_directory(out_path, MAX_PATH) &&
           PathAppendW(out_path, REACH_DIAGNOSTICS_NOTICE_FILE);
}

size_t reach_diagnostics_read_notice(char *out, size_t capacity)
{
    wchar_t path[MAX_PATH] = {};
    if (!reach_diagnostics_notice_path(path))
    {
        if (out != nullptr && capacity > 0)
        {
            out[0] = 0;
        }
        return 0;
    }
    return reach_diagnostics_read_file(path, out, capacity);
}

void reach_diagnostics_clear_notice(void)
{
    wchar_t path[MAX_PATH] = {};
    if (reach_diagnostics_notice_path(path))
    {
        DeleteFileW(path);
    }
}

static uint64_t reach_diagnostics_filetime_u64(const FILETIME &time)
{
    return ((uint64_t)time.dwHighDateTime << 32) | time.dwLowDateTime;
}

static void reach_diagnostics_remove_tree(const wchar_t *path)
{
    DWORD attributes = GetFileAttributesW(path);
    if (attributes == INVALID_FILE_ATTRIBUTES)
    {
        return;
    }
    if ((attributes & FILE_ATTRIBUTE_DIRECTORY) == 0)
    {
        DeleteFileW(path);
        return;
    }

    std::wstring pattern = std::wstring(path) + L"\\*";
    WIN32_FIND_DATAW found = {};
    HANDLE search = FindFirstFileW(pattern.c_str(), &found);
    if (search != INVALID_HANDLE_VALUE)
    {
        do
        {
            if (lstrcmpW(found.cFileName, L".") == 0 || lstrcmpW(found.cFileName, L"..") == 0)
            {
                continue;
            }
            std::wstring child = std::wstring(path) + L"\\" + found.cFileName;
            if ((found.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0)
            {
                reach_diagnostics_remove_tree(child.c_str());
            }
            else
            {
                DeleteFileW(child.c_str());
            }
        } while (FindNextFileW(search, &found));
        FindClose(search);
    }
    RemoveDirectoryW(path);
}

static void reach_diagnostics_prune_captures(const wchar_t *directory, uint64_t cutoff)
{
    struct capture_entry
    {
        std::wstring path;
        uint64_t modified;
    };

    std::wstring pattern = std::wstring(directory) + L"\\capture-*";
    WIN32_FIND_DATAW found = {};
    HANDLE search = FindFirstFileW(pattern.c_str(), &found);
    if (search == INVALID_HANDLE_VALUE)
    {
        return;
    }

    std::vector<capture_entry> captures;
    do
    {
        if ((found.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) == 0)
        {
            continue;
        }
        if (lstrcmpiW(found.cFileName, L"capture-ffmpeg") == 0 ||
            lstrcmpiW(found.cFileName, L"capture-tools") == 0)
        {
            continue;
        }
        captures.push_back({std::wstring(directory) + L"\\" + found.cFileName,
                            reach_diagnostics_filetime_u64(found.ftLastWriteTime)});
    } while (FindNextFileW(search, &found));
    FindClose(search);

    std::sort(captures.begin(), captures.end(), [](const capture_entry &a, const capture_entry &b)
              { return a.modified > b.modified; });
    for (size_t index = 0; index < captures.size(); ++index)
    {
        if (index >= 3 || captures[index].modified < cutoff)
        {
            reach_diagnostics_remove_tree(captures[index].path.c_str());
        }
    }
}

static void reach_diagnostics_prune_pattern(const wchar_t *directory, const wchar_t *wildcard,
                                            uint64_t cutoff, size_t keep_newest)
{
    struct file_entry
    {
        std::wstring path;
        uint64_t modified;
    };

    std::wstring pattern = std::wstring(directory) + L"\\" + wildcard;
    WIN32_FIND_DATAW found = {};
    HANDLE search = FindFirstFileW(pattern.c_str(), &found);
    if (search == INVALID_HANDLE_VALUE)
    {
        return;
    }

    std::vector<file_entry> files;
    do
    {
        if ((found.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0)
        {
            continue;
        }
        files.push_back({std::wstring(directory) + L"\\" + found.cFileName,
                         reach_diagnostics_filetime_u64(found.ftLastWriteTime)});
    } while (FindNextFileW(search, &found));
    FindClose(search);

    std::sort(files.begin(), files.end(),
              [](const file_entry &a, const file_entry &b) { return a.modified > b.modified; });
    for (size_t index = 0; index < files.size(); ++index)
    {
        if (index >= keep_newest || files[index].modified < cutoff)
        {
            DeleteFileW(files[index].path.c_str());
        }
    }
}

void reach_diagnostics_prune(void)
{
    wchar_t directory[MAX_PATH] = {};
    if (!reach_diagnostics_directory(directory, MAX_PATH))
    {
        return;
    }

    FILETIME now_ft = {};
    GetSystemTimeAsFileTime(&now_ft);
    const uint64_t now = reach_diagnostics_filetime_u64(now_ft);
    const uint64_t seven_days = 7ull * 24ull * 60ull * 60ull * 10000000ull;
    const uint64_t cutoff = now > seven_days ? now - seven_days : 0;

    reach_diagnostics_prune_captures(directory, cutoff);
    reach_diagnostics_prune_pattern(directory, L"workload-*.json", cutoff, 5);
    reach_diagnostics_prune_pattern(directory, L"workspace-*.out", cutoff, 0);
    reach_diagnostics_prune_pattern(directory, L"workspace-*.err", cutoff, 0);
}

void reach_diagnostics_clear_all(void)
{
    wchar_t directory[MAX_PATH] = {};
    if (!reach_diagnostics_directory(directory, MAX_PATH))
    {
        return;
    }

    bool locked = false;
    if (reach_diagnostics_mutex != nullptr)
    {
        DWORD wait = WaitForSingleObject(reach_diagnostics_mutex, REACH_DIAGNOSTICS_MUTEX_WAIT_MS);
        locked = wait == WAIT_OBJECT_0 || wait == WAIT_ABANDONED;
    }

    std::wstring dumps = std::wstring(directory) + L"\\dumps";
    std::wstring symbols = std::wstring(directory) + L"\\symbols";
    reach_diagnostics_remove_tree(dumps.c_str());
    reach_diagnostics_remove_tree(symbols.c_str());
    reach_diagnostics_prune_captures(directory, UINT64_MAX);
    reach_diagnostics_prune_pattern(directory, L"workload-*.json", UINT64_MAX, 0);
    reach_diagnostics_prune_pattern(directory, L"workspace-*.out", UINT64_MAX, 0);
    reach_diagnostics_prune_pattern(directory, L"workspace-*.err", UINT64_MAX, 0);

    for (int32_t generation = 1; generation <= REACH_DIAGNOSTICS_LOG_KEEP; ++generation)
    {
        wchar_t rotated[MAX_PATH] = {};
        if (reach_diagnostics_generation_path(generation, rotated))
        {
            DeleteFileW(rotated);
        }
    }

    wchar_t live[MAX_PATH] = {};
    if (reach_diagnostics_generation_path(0, live))
    {
        HANDLE file =
            CreateFileW(live, GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                        nullptr, TRUNCATE_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (file != INVALID_HANDLE_VALUE)
        {
            CloseHandle(file);
        }
    }

    reach_diagnostics_clear_notice();

    if (locked)
    {
        ReleaseMutex(reach_diagnostics_mutex);
    }
}
