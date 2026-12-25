#include "reach/adapters/windows/system_adapters.h"
#include "reach/ports/recycle_bin.h"

#include <windows.h>
#include <objbase.h>
#include <sddl.h>
#include <shellapi.h>
#include <winioctl.h>

#include <atomic>
#include <new>
#include <string>
#include <thread>
#include <vector>

static const DWORD REACH_RECYCLE_BIN_SETTLE_MS = 300;

struct reach_recycle_bin_source
{
    HANDLE stop_event;
    std::thread thread;
    void (*changed)(void *user);
    void *user;
};

struct reach_recycle_bin_watched
{
    HANDLE handle;
    std::wstring root;
    bool waits_for_user_folder;
};

static std::atomic<int32_t> reach_recycle_bin_emptying;

static std::wstring reach_recycle_bin_user_sid(void)
{
    std::wstring sid;
    HANDLE token = nullptr;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token))
    {
        return sid;
    }
    DWORD bytes = 0;
    GetTokenInformation(token, TokenUser, nullptr, 0, &bytes);
    std::vector<BYTE> buffer(bytes);
    LPWSTR text = nullptr;
    if (bytes > 0 && GetTokenInformation(token, TokenUser, buffer.data(), bytes, &bytes) &&
        ConvertSidToStringSidW(reinterpret_cast<TOKEN_USER *>(buffer.data())->User.Sid, &text))
    {
        sid = text;
        LocalFree(text);
    }
    CloseHandle(token);
    return sid;
}

static bool reach_recycle_bin_drive_detaches(wchar_t letter)
{
    const wchar_t path[] = {L'\\', L'\\', L'.', L'\\', letter, L':', 0};
    HANDLE volume = CreateFileW(path, 0, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING,
                                0, nullptr);
    if (volume == INVALID_HANDLE_VALUE)
    {
        return true;
    }
    STORAGE_HOTPLUG_INFO info = {};
    DWORD bytes = 0;
    BOOL known = DeviceIoControl(volume, IOCTL_STORAGE_GET_HOTPLUG_INFO, nullptr, 0, &info,
                                 sizeof(info), &bytes, nullptr);
    CloseHandle(volume);
    return !known || info.MediaRemovable || info.MediaHotplug || info.DeviceHotplug;
}

static bool reach_recycle_bin_watch_user_folder(reach_recycle_bin_watched *watched,
                                                const std::wstring &sid)
{
    HANDLE handle =
        FindFirstChangeNotificationW((watched->root + L"\\" + sid).c_str(), FALSE,
                                     FILE_NOTIFY_CHANGE_FILE_NAME | FILE_NOTIFY_CHANGE_DIR_NAME);
    if (handle == INVALID_HANDLE_VALUE)
    {
        return false;
    }
    if (watched->handle != INVALID_HANDLE_VALUE)
    {
        FindCloseChangeNotification(watched->handle);
    }
    watched->handle = handle;
    watched->waits_for_user_folder = false;
    return true;
}

static std::vector<reach_recycle_bin_watched> reach_recycle_bin_open(const std::wstring &sid)
{
    std::vector<reach_recycle_bin_watched> watched;
    DWORD drives = GetLogicalDrives();
    for (wchar_t letter = L'A'; letter <= L'Z'; ++letter)
    {
        const wchar_t root[] = {letter, L':', L'\\', 0};
        if ((drives & (1u << (letter - L'A'))) == 0 || GetDriveTypeW(root) != DRIVE_FIXED ||
            reach_recycle_bin_drive_detaches(letter))
        {
            continue;
        }
        reach_recycle_bin_watched entry = {INVALID_HANDLE_VALUE,
                                           std::wstring(root) + L"$Recycle.Bin", false};
        if (!reach_recycle_bin_watch_user_folder(&entry, sid))
        {
            entry.handle = FindFirstChangeNotificationW(entry.root.c_str(), FALSE,
                                                        FILE_NOTIFY_CHANGE_DIR_NAME);
            entry.waits_for_user_folder = true;
        }
        if (entry.handle != INVALID_HANDLE_VALUE)
        {
            watched.push_back(entry);
        }
    }
    return watched;
}

static void reach_recycle_bin_watch_main(reach_recycle_bin_source *source)
{
    const std::wstring sid = reach_recycle_bin_user_sid();
    if (sid.empty())
    {
        return;
    }
    std::vector<reach_recycle_bin_watched> watched = reach_recycle_bin_open(sid);
    for (;;)
    {
        std::vector<HANDLE> handles = {source->stop_event};
        for (const reach_recycle_bin_watched &entry : watched)
        {
            handles.push_back(entry.handle);
        }
        DWORD wait = WaitForMultipleObjects((DWORD)handles.size(), handles.data(), FALSE, INFINITE);
        size_t index = wait - WAIT_OBJECT_0;
        if (index == 0 || index >= handles.size())
        {
            break;
        }
        if (WaitForSingleObject(source->stop_event, REACH_RECYCLE_BIN_SETTLE_MS) == WAIT_OBJECT_0)
        {
            break;
        }
        reach_recycle_bin_watched &entry = watched[index - 1];
        bool moved =
            entry.waits_for_user_folder && reach_recycle_bin_watch_user_folder(&entry, sid);
        if (!moved && !FindNextChangeNotification(entry.handle))
        {
            FindCloseChangeNotification(entry.handle);
            watched.erase(watched.begin() + (ptrdiff_t)(index - 1));
        }
        source->changed(source->user);
    }
    for (const reach_recycle_bin_watched &entry : watched)
    {
        FindCloseChangeNotification(entry.handle);
    }
}

static void reach_recycle_bin_read_icon(const wchar_t *value, const wchar_t *fallback,
                                        uint16_t *out_icon)
{
    static const wchar_t key[] = L"CLSID\\{645FF040-5081-101B-9F08-00AA002F954E}\\DefaultIcon";
    static const wchar_t user_key[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\"
                                      L"CLSID\\{645FF040-5081-101B-9F08-00AA002F954E}\\DefaultIcon";
    wchar_t text[REACH_RECYCLE_BIN_ICON_CAPACITY] = {};
    DWORD bytes = sizeof(text);
    if (RegGetValueW(HKEY_CURRENT_USER, user_key, value, RRF_RT_REG_SZ, nullptr, text, &bytes) !=
            ERROR_SUCCESS ||
        text[0] == 0)
    {
        bytes = sizeof(text);
        if (RegGetValueW(HKEY_CLASSES_ROOT, key, value, RRF_RT_REG_SZ, nullptr, text, &bytes) !=
                ERROR_SUCCESS ||
            text[0] == 0)
        {
            wcscpy_s(text, fallback);
        }
    }
    reach_copy_utf16(out_icon, REACH_RECYCLE_BIN_ICON_CAPACITY,
                     reinterpret_cast<const uint16_t *>(text));
}

static reach_result reach_recycle_bin_win32_sample(reach_recycle_bin_source *,
                                                   reach_recycle_bin_sample *out_sample)
{
    if (out_sample == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }
    *out_sample = {};
    SHQUERYRBINFO info = {};
    info.cbSize = sizeof(info);
    out_sample->full = SUCCEEDED(SHQueryRecycleBinW(nullptr, &info)) && info.i64NumItems > 0;

    wchar_t fallback[REACH_RECYCLE_BIN_ICON_CAPACITY] = {};
    UINT length = GetSystemDirectoryW(fallback, MAX_PATH);
    if (length == 0 || length >= MAX_PATH)
    {
        return REACH_ERROR;
    }
    wcscat_s(fallback, out_sample->full ? L"\\imageres.dll,-54" : L"\\imageres.dll,-55");
    reach_recycle_bin_read_icon(out_sample->full ? L"full" : L"empty", fallback,
                                out_sample->icon_ref);
    return REACH_OK;
}

static reach_result reach_recycle_bin_win32_start_watch(reach_recycle_bin_source *source,
                                                        void (*changed_on_watch_thread)(void *user),
                                                        void *user)
{
    if (source == nullptr || changed_on_watch_thread == nullptr || source->thread.joinable())
    {
        return REACH_INVALID_ARGUMENT;
    }
    source->changed = changed_on_watch_thread;
    source->user = user;
    ResetEvent(source->stop_event);
    try
    {
        source->thread = std::thread(reach_recycle_bin_watch_main, source);
    }
    catch (...)
    {
        return REACH_ERROR;
    }
    return REACH_OK;
}

static void reach_recycle_bin_win32_stop_watch(reach_recycle_bin_source *source)
{
    if (source == nullptr || !source->thread.joinable())
    {
        return;
    }
    SetEvent(source->stop_event);
    source->thread.join();
}

static void reach_recycle_bin_empty_main(void)
{
    HRESULT com = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    (void)SHEmptyRecycleBinW(nullptr, nullptr, 0);
    if (SUCCEEDED(com))
    {
        CoUninitialize();
    }
    reach_recycle_bin_emptying = 0;
}

static reach_result reach_recycle_bin_win32_request_empty(reach_recycle_bin_source *)
{
    if (reach_recycle_bin_emptying.exchange(1) != 0)
    {
        return REACH_OK;
    }
    try
    {
        std::thread(reach_recycle_bin_empty_main).detach();
    }
    catch (...)
    {
        reach_recycle_bin_emptying = 0;
        return REACH_ERROR;
    }
    return REACH_OK;
}

static void reach_recycle_bin_win32_destroy(reach_recycle_bin_source *source)
{
    if (source == nullptr)
    {
        return;
    }
    reach_recycle_bin_win32_stop_watch(source);
    CloseHandle(source->stop_event);
    delete source;
}

reach_result reach_windows_create_recycle_bin(reach_recycle_bin_port *out_port)
{
    if (out_port == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }
    *out_port = {};
    reach_recycle_bin_source *source = new (std::nothrow) reach_recycle_bin_source();
    if (source == nullptr)
    {
        return REACH_ERROR;
    }
    source->stop_event = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    if (source->stop_event == nullptr)
    {
        delete source;
        return REACH_ERROR;
    }
    out_port->source = source;
    out_port->ops.sample = reach_recycle_bin_win32_sample;
    out_port->ops.start_watch = reach_recycle_bin_win32_start_watch;
    out_port->ops.stop_watch = reach_recycle_bin_win32_stop_watch;
    out_port->ops.request_empty = reach_recycle_bin_win32_request_empty;
    out_port->ops.destroy = reach_recycle_bin_win32_destroy;
    return REACH_OK;
}
