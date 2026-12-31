#include "desktop_cells_internal.h"

#include "shortcut_win32.h"

#include "reach/adapters/windows/config_adapters.h"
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
#include <unordered_map>
#include <vector>

static const DWORD REACH_DESKTOP_ITEMS_SETTLE_MS = 300;

struct reach_desktop_items_metadata
{
    uint64_t size;
    uint64_t modified;
    DWORD attributes;
    std::wstring name;
    std::wstring type;
    std::wstring size_text;
    std::wstring modified_text;
    uint32_t menu_extras;
};

struct reach_desktop_items_source
{
    HANDLE stop_event;
    std::thread thread;
    void (*changed)(void *user);
    void *user;
    bool long_path_logged;
    std::unordered_map<std::wstring, reach_desktop_items_metadata> metadata;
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

template <size_t N>
static void reach_desktop_items_copy_text(uint16_t (&out)[N], const wchar_t *text)
{
    (void)reach_copy_utf16(out, N, reinterpret_cast<const uint16_t *>(text));
}

static bool reach_item_menu_is_program(const wchar_t *path)
{
    const wchar_t *extension = PathFindExtensionW(path);
    return lstrcmpiW(extension, L".exe") == 0 || lstrcmpiW(extension, L".bat") == 0 ||
           lstrcmpiW(extension, L".cmd") == 0;
}

static uint32_t reach_item_menu_win32_find_extras(const wchar_t *path)
{
    const wchar_t *extension = PathFindExtensionW(path);
    uint32_t extras = reach_item_menu_is_program(path) ? REACH_ITEM_MENU_EXTRA_RUN_AS_ADMIN : 0;
    if (lstrcmpiW(extension, L".lnk") == 0)
    {
        reach_windows_shortcut_info shortcut = {};
        if (reach_windows_read_shortcut(path, &shortcut, false) && shortcut.target_path[0] != 0)
        {
            extras |= REACH_ITEM_MENU_EXTRA_OPEN_LOCATION;
            extras |= reach_item_menu_is_program(shortcut.target_path)
                          ? REACH_ITEM_MENU_EXTRA_RUN_AS_ADMIN
                          : 0;
        }
        return extras;
    }
    DWORD length = 0;
    if (extension[0] != 0 && SUCCEEDED(AssocQueryStringW(ASSOCF_NONE, ASSOCSTR_COMMAND, extension,
                                                         L"print", nullptr, &length)))
    {
        extras |= REACH_ITEM_MENU_EXTRA_PRINT;
    }
    if (reach_windows_is_wallpaper_file(reinterpret_cast<const uint16_t *>(path)))
    {
        extras |= REACH_ITEM_MENU_EXTRA_SET_WALLPAPER;
    }
    return extras;
}

static bool reach_desktop_items_read_folder(
    reach_desktop_items_source *source, REFKNOWNFOLDERID id, bool required,
    std::vector<reach_desktop_item> *items,
    std::unordered_map<std::wstring, reach_desktop_items_metadata> *fresh)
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
        const uint64_t size = ((uint64_t)found.nFileSizeHigh << 32) | found.nFileSizeLow;
        const uint64_t modified = ((uint64_t)found.ftLastWriteTime.dwHighDateTime << 32) |
                                  found.ftLastWriteTime.dwLowDateTime;
        const auto known = source->metadata.find(path);
        const bool unchanged = known != source->metadata.end() && known->second.size == size &&
                               known->second.modified == modified &&
                               known->second.attributes == found.dwFileAttributes;
        std::wstring name;
        std::wstring type;
        std::wstring size_text;
        std::wstring modified_text;
        if (unchanged)
        {
            name = known->second.name;
            type = known->second.type;
            size_text = known->second.size_text;
            modified_text = known->second.modified_text;
            item.menu_extras = known->second.menu_extras;
            (*fresh)[path] = known->second;
        }
        else
        {
            SHFILEINFOW info = {};
            const bool named = SHGetFileInfoW(path.c_str(), 0, &info, sizeof(info),
                                              SHGFI_DISPLAYNAME | SHGFI_TYPENAME) != 0 &&
                               info.szDisplayName[0] != 0;
            name = named ? info.szDisplayName : found.cFileName;
            type = info.szTypeName;
            if ((found.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) == 0)
            {
                item.menu_extras = reach_item_menu_win32_find_extras(path.c_str());
                wchar_t bytes[REACH_DESKTOP_ITEM_DETAIL_CAPACITY] = {};
                if (StrFormatByteSizeW((LONGLONG)size, bytes, ARRAYSIZE(bytes)) != nullptr)
                {
                    size_text = bytes;
                }
            }
            wchar_t stamp[REACH_DESKTOP_ITEM_DETAIL_CAPACITY] = {};
            DWORD format = FDTF_SHORTDATE | FDTF_SHORTTIME;
            if (SHFormatDateTimeW(&found.ftLastWriteTime, &format, stamp, ARRAYSIZE(stamp)) > 0)
            {
                modified_text = stamp;
            }
            (*fresh)[path] = {size, modified,  found.dwFileAttributes, name,
                              type, size_text, modified_text,          item.menu_extras};
        }
        item.folder = (found.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
        item.size = size;
        item.modified = modified;
        reach_desktop_items_copy_text(item.name, name.c_str());
        reach_desktop_items_copy_text(item.type, type.c_str());
        reach_desktop_items_copy_text(item.size_text, size_text.c_str());
        reach_desktop_items_copy_text(item.modified_text, modified_text.c_str());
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
    std::unordered_map<std::wstring, reach_desktop_items_metadata> fresh;
    const bool listed =
        reach_desktop_items_read_folder(source, FOLDERID_Desktop, true, &items, &fresh) &&
        reach_desktop_items_read_folder(source, FOLDERID_PublicDesktop, false, &items, &fresh);
    if (listed)
    {
        source->metadata.swap(fresh);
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
        const HANDLE handle =
            folder.empty() ? INVALID_HANDLE_VALUE
                           : FindFirstChangeNotificationW(
                                 folder.c_str(), FALSE,
                                 FILE_NOTIFY_CHANGE_FILE_NAME | FILE_NOTIFY_CHANGE_DIR_NAME |
                                     FILE_NOTIFY_CHANGE_ATTRIBUTES | FILE_NOTIFY_CHANGE_LAST_WRITE |
                                     FILE_NOTIFY_CHANGE_SIZE);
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
