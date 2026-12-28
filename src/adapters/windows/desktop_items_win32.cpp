#include "desktop_cells_internal.h"

#include "reach/adapters/windows/system_adapters.h"
#include "reach/ports/desktop_items.h"

#include <windows.h>
#include <objbase.h>
#include <shellapi.h>
#include <shlobj.h>
#include <shlwapi.h>

#include <algorithm>
#include <new>
#include <string>
#include <thread>
#include <vector>

static const DWORD REACH_DESKTOP_ITEMS_SETTLE_MS = 300;

struct reach_desktop_items_source
{
    HANDLE stop_event;
    std::thread thread;
    void (*changed)(void *user);
    void *user;
    bool long_path_logged;
};

static std::wstring reach_desktop_items_folder(REFKNOWNFOLDERID id, bool *out_missing = nullptr)
{
    std::wstring folder;
    PWSTR path = nullptr;
    const HRESULT result = SHGetKnownFolderPath(id, KF_FLAG_DEFAULT, nullptr, &path);
    if (out_missing != nullptr)
    {
        *out_missing = result == HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND) ||
                       result == HRESULT_FROM_WIN32(ERROR_PATH_NOT_FOUND);
    }
    if (SUCCEEDED(result) && path != nullptr)
    {
        folder = path;
    }
    CoTaskMemFree(path);
    return folder;
}

static void reach_desktop_items_copy_text(uint16_t *out, const wchar_t *text)
{
    (void)reach_copy_utf16(out, REACH_DESKTOP_ITEM_TEXT_CAPACITY,
                           reinterpret_cast<const uint16_t *>(text));
}

static void reach_desktop_items_describe(const WIN32_FIND_DATAW &found, const wchar_t *type,
                                         reach_desktop_item *item)
{
    wchar_t text[REACH_DESKTOP_ITEM_DETAIL_CAPACITY] = {};
    const auto keep = [&text](uint16_t *out)
    {
        (void)reach_copy_utf16(out, REACH_DESKTOP_ITEM_DETAIL_CAPACITY,
                               reinterpret_cast<const uint16_t *>(text));
    };
    item->folder = (found.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
    item->size = ((uint64_t)found.nFileSizeHigh << 32) | found.nFileSizeLow;
    item->modified = ((uint64_t)found.ftLastWriteTime.dwHighDateTime << 32) |
                     found.ftLastWriteTime.dwLowDateTime;
    (void)wcsncpy_s(text, type, _TRUNCATE);
    keep(item->type);
    if (!item->folder && StrFormatByteSizeW((LONGLONG)item->size, text, ARRAYSIZE(text)) != nullptr)
    {
        keep(item->size_text);
    }
    DWORD format = FDTF_SHORTDATE | FDTF_SHORTTIME;
    if (SHFormatDateTimeW(&found.ftLastWriteTime, &format, text, ARRAYSIZE(text)) > 0)
    {
        keep(item->modified_text);
    }
}

static bool reach_desktop_items_read_folder(reach_desktop_items_source *source, REFKNOWNFOLDERID id,
                                            bool required, std::vector<reach_desktop_item> *items)
{
    bool missing = false;
    const std::wstring folder = reach_desktop_items_folder(id, &missing);
    if (folder.empty())
    {
        return !required && missing;
    }
    WIN32_FIND_DATAW found = {};
    HANDLE search = FindFirstFileExW((folder + L"\\*").c_str(), FindExInfoBasic, &found,
                                     FindExSearchNameMatch, nullptr, 0);
    if (search == INVALID_HANDLE_VALUE)
    {
        const DWORD error = GetLastError();
        return !required && (error == ERROR_PATH_NOT_FOUND || error == ERROR_FILE_NOT_FOUND);
    }
    do
    {
        if ((found.dwFileAttributes & (FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_SYSTEM)) != 0 ||
            wcscmp(found.cFileName, L".") == 0 || wcscmp(found.cFileName, L"..") == 0)
        {
            continue;
        }
        const std::wstring path = folder + L"\\" + found.cFileName;
        if (path.size() >= REACH_DESKTOP_ITEM_TEXT_CAPACITY)
        {
            if (!source->long_path_logged)
            {
                reach_log_info("desktop items: an item with a path over 259 characters is skipped");
            }
            source->long_path_logged = true;
            continue;
        }
        reach_desktop_item item = {};
        item.kind = REACH_DESKTOP_ITEM_FILE;
        reach_desktop_items_copy_text(item.path, path.c_str());
        SHFILEINFOW info = {};
        const bool named = SHGetFileInfoW(path.c_str(), 0, &info, sizeof(info),
                                          SHGFI_DISPLAYNAME | SHGFI_TYPENAME) != 0 &&
                           info.szDisplayName[0] != 0;
        reach_desktop_items_copy_text(item.name, named ? info.szDisplayName : found.cFileName);
        reach_desktop_items_describe(found, info.szTypeName, &item);
        items->push_back(item);
    } while (FindNextFileW(search, &found));
    const DWORD error = GetLastError();
    FindClose(search);
    return error == ERROR_NO_MORE_FILES;
}

static reach_desktop_item reach_desktop_items_recycle_bin(void)
{
    reach_desktop_item item = {};
    item.kind = REACH_DESKTOP_ITEM_RECYCLE_BIN;
    IShellItem *bin = nullptr;
    PWSTR name = nullptr;
    if (SUCCEEDED(SHGetKnownFolderItem(FOLDERID_RecycleBinFolder, KF_FLAG_DEFAULT, nullptr,
                                       IID_PPV_ARGS(&bin))))
    {
        (void)bin->GetDisplayName(SIGDN_NORMALDISPLAY, &name);
        bin->Release();
    }
    reach_desktop_items_copy_text(item.name,
                                  name != nullptr && name[0] != 0 ? name : L"Recycle Bin");
    CoTaskMemFree(name);
    return item;
}

static reach_result reach_desktop_items_win32_list(reach_desktop_items_source *source,
                                                   reach_desktop_item *out_items, size_t capacity,
                                                   size_t *out_count)
{
    if (source == nullptr || out_items == nullptr || out_count == nullptr || capacity == 0)
    {
        return REACH_INVALID_ARGUMENT;
    }
    *out_count = 0;
    const HRESULT com = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    std::vector<reach_desktop_item> items;
    const bool listed =
        reach_desktop_items_read_folder(source, FOLDERID_Desktop, true, &items) &&
        reach_desktop_items_read_folder(source, FOLDERID_PublicDesktop, false, &items);
    if (listed)
    {
        std::stable_sort(
            items.begin(), items.end(),
            [](const reach_desktop_item &a, const reach_desktop_item &b)
            {
                const int order = StrCmpLogicalW(reinterpret_cast<const wchar_t *>(a.name),
                                                 reinterpret_cast<const wchar_t *>(b.name));
                return order != 0 ? order < 0 : reach_utf16_compare(a.path, b.path) < 0;
            });
        items.insert(items.begin(), reach_desktop_items_recycle_bin());
        *out_count = items.size();
        std::copy_n(items.begin(), std::min(items.size(), capacity), out_items);
    }
    if (SUCCEEDED(com))
    {
        CoUninitialize();
    }
    return listed ? REACH_OK : REACH_ERROR;
}

static void reach_desktop_items_watch_main(reach_desktop_items_source *source)
{
    std::vector<HANDLE> handles = {source->stop_event};
    for (const KNOWNFOLDERID &id : {FOLDERID_Desktop, FOLDERID_PublicDesktop})
    {
        const std::wstring folder = reach_desktop_items_folder(id);
        const HANDLE handle = folder.empty()
                                  ? INVALID_HANDLE_VALUE
                                  : FindFirstChangeNotificationW(folder.c_str(), FALSE,
                                                                 FILE_NOTIFY_CHANGE_FILE_NAME |
                                                                     FILE_NOTIFY_CHANGE_DIR_NAME |
                                                                     FILE_NOTIFY_CHANGE_ATTRIBUTES);
        if (handle != INVALID_HANDLE_VALUE)
        {
            handles.push_back(handle);
        }
        else
        {
            reach_log_error("desktop items: a desktop folder could not be watched");
        }
    }
    source->changed(source->user);
    for (;;)
    {
        const DWORD wait =
            WaitForMultipleObjects((DWORD)handles.size(), handles.data(), FALSE, INFINITE);
        const size_t index = wait - WAIT_OBJECT_0;
        if (index == 0 || index >= handles.size() ||
            WaitForSingleObject(source->stop_event, REACH_DESKTOP_ITEMS_SETTLE_MS) == WAIT_OBJECT_0)
        {
            break;
        }
        if (!FindNextChangeNotification(handles[index]))
        {
            reach_log_error("desktop items: a desktop folder is no longer watched");
            FindCloseChangeNotification(handles[index]);
            handles.erase(handles.begin() + (ptrdiff_t)index);
        }
        source->changed(source->user);
    }
    for (size_t index = 1; index < handles.size(); ++index)
    {
        FindCloseChangeNotification(handles[index]);
    }
}

static reach_result reach_desktop_items_win32_start_watch(reach_desktop_items_source *source,
                                                          void (*changed_on_worker)(void *user),
                                                          void *user)
{
    if (source == nullptr || changed_on_worker == nullptr || source->thread.joinable())
    {
        return REACH_INVALID_ARGUMENT;
    }
    source->changed = changed_on_worker;
    source->user = user;
    ResetEvent(source->stop_event);
    try
    {
        source->thread = std::thread(reach_desktop_items_watch_main, source);
    }
    catch (...)
    {
        return REACH_ERROR;
    }
    return REACH_OK;
}

static void reach_desktop_items_win32_stop_watch(reach_desktop_items_source *source)
{
    if (source == nullptr || !source->thread.joinable())
    {
        return;
    }
    SetEvent(source->stop_event);
    source->thread.join();
}

static reach_result
reach_desktop_items_win32_load_placements(reach_desktop_items_source *,
                                          reach_desktop_placement *out_placements, size_t capacity,
                                          size_t *out_count)
{
    return reach_desktop_cells_load(out_placements, capacity, out_count);
}

static reach_result
reach_desktop_items_win32_save_placements(reach_desktop_items_source *,
                                          const reach_desktop_placement *placements, size_t count)
{
    return reach_desktop_cells_save(placements, count);
}

static void reach_desktop_items_win32_destroy(reach_desktop_items_source *source)
{
    if (source == nullptr)
    {
        return;
    }
    reach_desktop_items_win32_stop_watch(source);
    CloseHandle(source->stop_event);
    delete source;
}

reach_result reach_windows_create_desktop_items(reach_desktop_items_port *out_port)
{
    if (out_port == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }
    *out_port = {};
    reach_desktop_items_source *source = new (std::nothrow) reach_desktop_items_source();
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
    out_port->ops.list_on_worker = reach_desktop_items_win32_list;
    out_port->ops.start_watch = reach_desktop_items_win32_start_watch;
    out_port->ops.stop_watch = reach_desktop_items_win32_stop_watch;
    out_port->ops.load_placements_on_worker = reach_desktop_items_win32_load_placements;
    out_port->ops.save_placements_on_worker = reach_desktop_items_win32_save_placements;
    out_port->ops.destroy = reach_desktop_items_win32_destroy;
    return REACH_OK;
}
