#include "reach/adapters/windows/system_adapters.h"

#include "reach/ports/item_drag.h"
#include "reach/protocol/item_menu_protocol.h"
#include "reach/support/util.h"

#include <windows.h>
#include <shellapi.h>
#include <shlobj.h>
#include <shlwapi.h>
#include <shobjidl.h>
#include <wrl/client.h>

#include <algorithm>
#include <atomic>
#include <memory>
#include <mutex>
#include <new>
#include <string>
#include <vector>

using Microsoft::WRL::ComPtr;

static constexpr uint32_t reach_item_drag_transfer_limit = REACH_ITEM_MENU_MAX_ITEMS / 2;

struct reach_item_drop_contents
{
    ComPtr<IStream> data;
    ComPtr<IStream> async;
    std::vector<reach_desktop_item> files;
    POINTL at = {};
    std::wstring kept;

    void finish(bool done)
    {
        if (async != nullptr)
        {
            ComPtr<IDataObjectAsyncCapability> capability;
            if (SUCCEEDED(
                    CoGetInterfaceAndReleaseStream(async.Detach(), IID_PPV_ARGS(&capability))))
            {
                (void)capability->EndOperation(done ? S_OK : E_FAIL, nullptr,
                                               done ? DROPEFFECT_COPY : DROPEFFECT_NONE);
            }
        }
        release();
    }

    void release()
    {
        if (data != nullptr)
        {
            (void)CoReleaseMarshalData(data.Get());
            data.Reset();
        }
        if (async != nullptr)
        {
            (void)CoReleaseMarshalData(async.Get());
            async.Reset();
        }
    }

    ~reach_item_drop_contents()
    {
        release();
    }
};

struct reach_item_drag_activity
{
    std::atomic<DWORD> thread{0};
    HANDLE idle = nullptr;
};

struct reach_item_drag
{
    std::atomic<int32_t> cancelled{0};
    std::atomic<DWORD> input_thread{0};
    reach_item_drag_activity dragging;
    reach_item_drag_activity saving;
    std::vector<HWND> windows;
    bool ole = false;

    std::mutex mutex;
    std::vector<std::shared_ptr<reach_item_drop_contents>> contents;
};

static bool reach_item_drag_button_held(void)
{
    const int button = GetSystemMetrics(SM_SWAPBUTTON) != 0 ? VK_RBUTTON : VK_LBUTTON;
    return (GetAsyncKeyState(button) & 0x8000) != 0;
}

class reach_item_drag_source final : public IDropSource
{
  public:
    explicit reach_item_drag_source(const reach_item_drag *drag) : drag_(drag)
    {
    }

    STDMETHODIMP QueryInterface(REFIID id, void **out) override
    {
        if (out == nullptr)
        {
            return E_POINTER;
        }
        *out = id == IID_IUnknown || id == IID_IDropSource ? this : nullptr;
        return *out != nullptr ? (AddRef(), S_OK) : E_NOINTERFACE;
    }

    STDMETHODIMP_(ULONG) AddRef() override
    {
        return (ULONG)++references_;
    }

    STDMETHODIMP_(ULONG) Release() override
    {
        const long left = --references_;
        if (left == 0)
        {
            delete this;
        }
        return (ULONG)left;
    }

    STDMETHODIMP QueryContinueDrag(BOOL escape, DWORD keys) override
    {
        if (escape || drag_->cancelled.load() || (keys & MK_RBUTTON) != 0)
        {
            return DRAGDROP_S_CANCEL;
        }
        return (keys & MK_LBUTTON) != 0 || reach_item_drag_button_held() ? S_OK : DRAGDROP_S_DROP;
    }

    STDMETHODIMP GiveFeedback(DWORD) override
    {
        return DRAGDROP_S_USEDEFAULTCURSORS;
    }

  private:
    const reach_item_drag *drag_;
    std::atomic<long> references_{1};
};

static ComPtr<IDataObject> reach_item_drag_data(const reach_desktop_item *items, size_t count)
{
    std::vector<PIDLIST_ABSOLUTE> ids;
    for (size_t index = 0; index < count; ++index)
    {
        if (items[index].kind != REACH_DESKTOP_ITEM_FILE || items[index].path[0] == 0)
        {
            continue;
        }
        PIDLIST_ABSOLUTE id = nullptr;
        if (SUCCEEDED(SHParseDisplayName(reinterpret_cast<const wchar_t *>(items[index].path),
                                         nullptr, &id, 0, nullptr)))
        {
            ids.push_back(id);
        }
    }
    ComPtr<IShellItemArray> array;
    ComPtr<IDataObject> data;
    if (ids.size() == count &&
        SUCCEEDED(SHCreateShellItemArrayFromIDLists(
            (UINT)ids.size(), const_cast<LPCITEMIDLIST *>(ids.data()), &array)))
    {
        (void)array->BindToHandler(nullptr, BHID_DataObject, IID_PPV_ARGS(&data));
    }
    for (PIDLIST_ABSOLUTE id : ids)
    {
        CoTaskMemFree(id);
    }
    return data;
}

static reach_result reach_item_drag_run(reach_item_drag *drag, const reach_desktop_item *items,
                                        size_t count)
{
    const ComPtr<IDataObject> data = reach_item_drag_data(items, count);
    ComPtr<IDropSource> source;
    source.Attach(new (std::nothrow) reach_item_drag_source(drag));
    if (data == nullptr || source == nullptr)
    {
        return REACH_ERROR;
    }
    if (!reach_item_drag_button_held())
    {
        return REACH_OK;
    }
    // WORKAROUND: the mouse button went down in a window of the UI thread, and Windows only lets a
    // thread follow the mouse outside its own windows when it shares that thread's input.
    const DWORD input_thread = drag->input_thread.load();
    const BOOL attached = AttachThreadInput(GetCurrentThreadId(), input_thread, TRUE);
    DWORD effect = DROPEFFECT_NONE;
    const HRESULT result =
        SHDoDragDrop(nullptr, data.Get(), source.Get(),
                     DROPEFFECT_COPY | DROPEFFECT_MOVE | DROPEFFECT_LINK, &effect);
    if (attached)
    {
        (void)AttachThreadInput(GetCurrentThreadId(), input_thread, FALSE);
    }
    return SUCCEEDED(result) ? REACH_OK : REACH_ERROR;
}

static bool reach_item_drag_begin_activity(reach_item_drag_activity *activity)
{
    if (FAILED(OleInitialize(nullptr)))
    {
        return false;
    }
    (void)CoEnableCallCancellation(nullptr);
    ResetEvent(activity->idle);
    activity->thread.store(GetCurrentThreadId());
    return true;
}

static void reach_item_drag_end_activity(reach_item_drag_activity *activity)
{
    (void)CoDisableCallCancellation(nullptr);
    OleUninitialize();
    activity->thread.store(0);
    SetEvent(activity->idle);
}

static reach_result reach_item_drag_win32_drag(reach_item_drag *drag,
                                               const reach_desktop_item *items, size_t count)
{
    if (drag == nullptr || items == nullptr || count == 0)
    {
        return REACH_INVALID_ARGUMENT;
    }
    if (!reach_item_drag_begin_activity(&drag->dragging))
    {
        return REACH_ERROR;
    }
    const reach_result result =
        drag->cancelled.load() ? REACH_OK : reach_item_drag_run(drag, items, count);
    reach_item_drag_end_activity(&drag->dragging);
    return result;
}

static void reach_item_drag_wait_for(reach_item_drag_activity *activity)
{
    const DWORD thread = activity->thread.load();
    if (thread != 0)
    {
        (void)CoCancelCall(thread, 0);
        (void)PostThreadMessageW(thread, WM_NULL, 0, 0);
    }
    DWORD signaled = 0;
    const HRESULT waited =
        CoWaitForMultipleHandles(COWAIT_DISPATCH_CALLS, 2000, 1, &activity->idle, &signaled);
    if (waited == RPC_S_CALLPENDING || FAILED(waited))
    {
        reach_log_error("item drag: a worker thread ignored the cancellation request");
    }
}

static void reach_item_drag_win32_finish(reach_item_drag *drag)
{
    reach_item_drag_wait_for(&drag->dragging);
    reach_item_drag_wait_for(&drag->saving);
}

static void reach_item_drag_win32_set_cancelled(reach_item_drag *drag, int32_t cancelled)
{
    drag->cancelled.store(cancelled);
}

static int32_t reach_item_drag_win32_is_over_other_app(reach_item_drag *, int32_t x, int32_t y)
{
    const HWND window = WindowFromPoint({x, y});
    DWORD process = 0;
    return window != nullptr && GetWindowThreadProcessId(window, &process) != 0 &&
           process != GetCurrentProcessId();
}

static std::wstring reach_item_drag_folder(void)
{
    PWSTR path = nullptr;
    std::wstring folder;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_Desktop, KF_FLAG_DEFAULT, nullptr, &path)))
    {
        folder = path;
    }
    CoTaskMemFree(path);
    return folder;
}

static bool reach_item_drag_is_temporary(const std::vector<reach_desktop_item> &items)
{
    wchar_t short_folder[MAX_PATH] = {};
    wchar_t folder[MAX_PATH] = {};
    if (GetTempPathW(MAX_PATH, short_folder) == 0 ||
        GetLongPathNameW(short_folder, folder, MAX_PATH) == 0)
    {
        return true;
    }
    PathRemoveBackslashW(folder);
    for (const reach_desktop_item &item : items)
    {
        wchar_t path[MAX_PATH] = {};
        if (!PathIsSameRootW(folder, reinterpret_cast<const wchar_t *>(item.path)))
        {
            continue;
        }
        if (GetLongPathNameW(reinterpret_cast<const wchar_t *>(item.path), path, MAX_PATH) == 0)
        {
            return false;
        }
        if (PathIsPrefixW(folder, path))
        {
            return true;
        }
    }
    return false;
}

static bool reach_item_drag_read_files(IDataObject *data, std::vector<reach_desktop_item> *items)
{
    FORMATETC format = {CF_HDROP, nullptr, DVASPECT_CONTENT, -1, TYMED_HGLOBAL};
    STGMEDIUM medium = {};
    if (data == nullptr || FAILED(data->GetData(&format, &medium)))
    {
        return false;
    }
    if (medium.tymed != TYMED_HGLOBAL || medium.hGlobal == nullptr)
    {
        ReleaseStgMedium(&medium);
        return false;
    }
    const auto files = static_cast<HDROP>(medium.hGlobal);
    const UINT count = DragQueryFileW(files, 0xFFFFFFFF, nullptr, 0);
    bool read = count > 0 && count <= reach_item_drag_transfer_limit;
    for (UINT index = 0; read && index < count; ++index)
    {
        reach_desktop_item item = {};
        read = DragQueryFileW(files, index, nullptr, 0) < REACH_DESKTOP_ITEM_TEXT_CAPACITY &&
               DragQueryFileW(files, index, reinterpret_cast<wchar_t *>(item.path),
                              REACH_DESKTOP_ITEM_TEXT_CAPACITY) > 0;
        items->push_back(item);
    }
    ReleaseStgMedium(&medium);
    return read;
}

static FORMATETC reach_item_drag_descriptor_format(void)
{
    static const UINT format = RegisterClipboardFormatW(CFSTR_FILEDESCRIPTORW);
    return {(CLIPFORMAT)format, nullptr, DVASPECT_CONTENT, -1, TYMED_HGLOBAL};
}

static bool reach_item_drag_has_contents(IDataObject *data)
{
    FORMATETC format = reach_item_drag_descriptor_format();
    return data != nullptr && data->QueryGetData(&format) == S_OK;
}

static bool reach_item_drag_has_folder(const std::vector<reach_desktop_item> &items)
{
    return std::any_of(
        items.begin(), items.end(), [](const reach_desktop_item &item)
        { return PathIsDirectoryW(reinterpret_cast<const wchar_t *>(item.path)) != FALSE; });
}

static bool reach_item_drag_is_reserved_name(const std::wstring &name)
{
    static constexpr const wchar_t *reserved[] = {
        L"CON",  L"PRN",  L"AUX",  L"NUL",  L"COM1", L"COM2", L"COM3", L"COM4",
        L"COM5", L"COM6", L"COM7", L"COM8", L"COM9", L"LPT1", L"LPT2", L"LPT3",
        L"LPT4", L"LPT5", L"LPT6", L"LPT7", L"LPT8", L"LPT9"};
    std::wstring base = name.substr(0, name.find_first_of(L'.'));
    base.erase(base.find_last_not_of(L" .") + 1);
    return std::any_of(std::begin(reserved), std::end(reserved), [&base](const wchar_t *entry)
                       { return _wcsicmp(base.c_str(), entry) == 0; });
}

static bool reach_item_drag_name_file(const std::wstring &folder, const wchar_t *wanted,
                                      reach_desktop_item *item)
{
    std::wstring name(wanted);
    if (name.find_first_of(L"\\/") != std::wstring::npos)
    {
        return false;
    }
    std::replace_if(
        name.begin(), name.end(), [](wchar_t character)
        { return character < L' ' || wcschr(L":*?\"<>|", character) != nullptr; }, L'_');
    name.erase(name.find_last_not_of(L" .") + 1);
    if (!name.empty() && reach_item_drag_is_reserved_name(name))
    {
        name.insert(name.begin(), L'_');
    }
    static constexpr size_t room_for_number = 8;
    const size_t used = folder.size() + 1 + room_for_number;
    if (name.empty() || used >= REACH_DESKTOP_ITEM_TEXT_CAPACITY)
    {
        return false;
    }
    const size_t limit = REACH_DESKTOP_ITEM_TEXT_CAPACITY - 1 - used;
    const size_t dot = std::min(name.rfind(L'.'), name.size());
    const std::wstring extension = name.substr(dot);
    if (extension.size() >= limit)
    {
        return false;
    }
    const std::wstring beginning =
        folder + L"\\" + name.substr(0, std::min(dot, limit - extension.size()));
    std::wstring path = beginning + extension;
    bool free_name = false;
    for (size_t number = 2;; ++number)
    {
        if (GetFileAttributesW(path.c_str()) == INVALID_FILE_ATTRIBUTES)
        {
            free_name = true;
            break;
        }
        if (number > 99999)
        {
            break;
        }
        path = beginning + L" (" + std::to_wstring(number) + L")" + extension;
    }
    if (!free_name || path.size() >= REACH_DESKTOP_ITEM_TEXT_CAPACITY)
    {
        return false;
    }
    std::copy_n(path.c_str(), path.size() + 1, reinterpret_cast<wchar_t *>(item->path));
    return true;
}

static bool reach_item_drag_write(HANDLE file, const void *bytes, size_t size)
{
    const auto *next = static_cast<const uint8_t *>(bytes);
    while (size > 0)
    {
        const DWORD part = (DWORD)std::min<size_t>(size, 1u << 20);
        DWORD written = 0;
        if (!WriteFile(file, next, part, &written, nullptr) || written != part)
        {
            return false;
        }
        next += part;
        size -= part;
    }
    return true;
}

static bool reach_item_drag_write_stream(const reach_item_drag *drag,
                                         reach_item_drop_contents &contents, HANDLE file,
                                         IStream *stream)
{
    std::vector<uint8_t> buffer(1u << 18);
    (void)stream->Seek({}, STREAM_SEEK_SET, nullptr);
    for (;;)
    {
        ULONG read = 0;
        if (drag->cancelled.load() ||
            FAILED(stream->Read(buffer.data(), (ULONG)buffer.size(), &read)))
        {
            return false;
        }
        if (read == 0)
        {
            return true;
        }
        if (!reach_item_drag_write(file, buffer.data(), read))
        {
            return false;
        }
    }
}

static bool reach_item_drag_write_storage(const wchar_t *path, IStorage *storage)
{
    ComPtr<IStorage> file;
    return SUCCEEDED(StgCreateDocfile(path, STGM_CREATE | STGM_READWRITE | STGM_SHARE_EXCLUSIVE, 0,
                                      &file)) &&
           SUCCEEDED(storage->CopyTo(0, nullptr, nullptr, file.Get())) &&
           SUCCEEDED(file->Commit(STGC_DEFAULT));
}

static bool reach_item_drag_mark_from_internet(const wchar_t *path)
{
    static const char mark[] = "[ZoneTransfer]\r\nZoneId=3\r\n";
    const std::wstring text(path);
    std::wstring stream;
    if (text.rfind(L"\\\\", 0) == 0 && text.rfind(L"\\\\?\\", 0) != 0)
    {
        stream = L"\\\\?\\UNC\\" + text.substr(2) + L":Zone.Identifier";
    }
    else if (text.rfind(L"\\\\?\\", 0) == 0)
    {
        stream = text + L":Zone.Identifier";
    }
    else
    {
        stream = L"\\\\?\\" + text + L":Zone.Identifier";
    }
    const HANDLE file = CreateFileW(stream.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
                                    FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE)
    {
        const DWORD error = GetLastError();
        return error == ERROR_INVALID_FUNCTION || error == ERROR_NOT_SUPPORTED ||
               error == ERROR_INVALID_NAME;
    }
    const bool written = reach_item_drag_write(file, mark, sizeof(mark) - 1);
    CloseHandle(file);
    return written;
}

static bool reach_item_drag_save_medium(const reach_item_drag *drag,
                                        reach_item_drop_contents &contents,
                                        const FILEDESCRIPTORW &description, const STGMEDIUM &medium,
                                        const wchar_t *path)
{
    if (medium.tymed == TYMED_ISTORAGE)
    {
        return medium.pstg != nullptr && reach_item_drag_write_storage(path, medium.pstg);
    }
    const HANDLE file =
        CreateFileW(path, GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE)
    {
        return false;
    }
    bool saved = false;
    if (medium.tymed == TYMED_ISTREAM)
    {
        saved = medium.pstm != nullptr &&
                reach_item_drag_write_stream(drag, contents, file, medium.pstm);
    }
    else if (medium.tymed == TYMED_HGLOBAL && medium.hGlobal != nullptr)
    {
        const SIZE_T held = GlobalSize(medium.hGlobal);
        const uint64_t told =
            ((uint64_t)description.nFileSizeHigh << 32) | description.nFileSizeLow;
        const bool sized = (description.dwFlags & FD_FILESIZE) != 0;
        const void *bytes = GlobalLock(medium.hGlobal);
        saved = bytes != nullptr && (!sized || told <= held) &&
                reach_item_drag_write(file, bytes, sized ? (size_t)told : held);
        if (bytes != nullptr)
        {
            GlobalUnlock(medium.hGlobal);
        }
    }
    CloseHandle(file);
    return saved;
}

static bool reach_item_drag_read_descriptions(IDataObject *data,
                                              std::vector<FILEDESCRIPTORW> *descriptions)
{
    FORMATETC format = reach_item_drag_descriptor_format();
    STGMEDIUM medium = {};
    if (data == nullptr || FAILED(data->GetData(&format, &medium)))
    {
        return false;
    }
    if (medium.tymed != TYMED_HGLOBAL || medium.hGlobal == nullptr)
    {
        ReleaseStgMedium(&medium);
        return false;
    }
    const SIZE_T size = GlobalSize(medium.hGlobal);
    const auto *group = static_cast<const FILEGROUPDESCRIPTORW *>(GlobalLock(medium.hGlobal));
    if (group != nullptr)
    {
        const size_t header = offsetof(FILEGROUPDESCRIPTORW, fgd);
        if (size >= header && group->cItems <= reach_item_drag_transfer_limit &&
            size >= header + group->cItems * sizeof(FILEDESCRIPTORW))
        {
            descriptions->assign(group->fgd, group->fgd + group->cItems);
        }
        GlobalUnlock(medium.hGlobal);
    }
    ReleaseStgMedium(&medium);
    return !descriptions->empty();
}

static bool reach_item_drag_save_contents(const reach_item_drag *drag,
                                          reach_item_drop_contents &contents, IDataObject *data,
                                          const std::wstring &folder,
                                          std::vector<reach_desktop_item> *saved)
{
    static const UINT contents_format = RegisterClipboardFormatW(CFSTR_FILECONTENTS);
    std::vector<FILEDESCRIPTORW> descriptions;
    if (!reach_item_drag_read_descriptions(data, &descriptions))
    {
        return false;
    }
    for (size_t index = 0; index < descriptions.size(); ++index)
    {
        FILEDESCRIPTORW &description = descriptions[index];
        description.cFileName[MAX_PATH - 1] = 0;
        if (((description.dwFlags & FD_ATTRIBUTES) != 0 &&
             (description.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0) ||
            drag->cancelled.load())
        {
            return false;
        }
        saved->push_back({});
        const auto *path = reinterpret_cast<const wchar_t *>(saved->back().path);
        FORMATETC format = {(CLIPFORMAT)contents_format, nullptr, DVASPECT_CONTENT, (LONG)index,
                            TYMED_ISTREAM | TYMED_HGLOBAL | TYMED_ISTORAGE};
        STGMEDIUM medium = {};
        if (!reach_item_drag_name_file(folder, description.cFileName, &saved->back()) ||
            FAILED(data->GetData(&format, &medium)))
        {
            return false;
        }
        const bool written =
            reach_item_drag_save_medium(drag, contents, description, medium, path) &&
            reach_item_drag_mark_from_internet(path);
        ReleaseStgMedium(&medium);
        if (!written)
        {
            return false;
        }
    }
    return true;
}

static DWORD CALLBACK reach_item_drag_copy_progress(LARGE_INTEGER, LARGE_INTEGER, LARGE_INTEGER,
                                                    LARGE_INTEGER, DWORD, DWORD, HANDLE, HANDLE,
                                                    void *user)
{
    const auto *drag = static_cast<const reach_item_drag *>(user);
    return drag->cancelled.load() ? PROGRESS_CANCEL : PROGRESS_CONTINUE;
}

static bool reach_item_drag_copy_files(const reach_item_drag *drag,
                                       reach_item_drop_contents &contents,
                                       const std::wstring &folder,
                                       std::vector<reach_desktop_item> *saved)
{
    for (const reach_desktop_item &file : contents.files)
    {
        const auto *path = reinterpret_cast<const wchar_t *>(file.path);
        saved->push_back({});
        if (drag->cancelled.load() ||
            !reach_item_drag_name_file(folder, PathFindFileNameW(path), &saved->back()) ||
            !CopyFileExW(path, reinterpret_cast<const wchar_t *>(saved->back().path),
                         reach_item_drag_copy_progress, const_cast<reach_item_drag *>(drag),
                         nullptr, COPY_FILE_FAIL_IF_EXISTS))
        {
            return false;
        }
    }
    return true;
}

static void reach_item_drag_remove_files(const std::wstring &folder)
{
    WIN32_FIND_DATAW found = {};
    const HANDLE search = FindFirstFileW((folder + L"\\*").c_str(), &found);
    if (search == INVALID_HANDLE_VALUE)
    {
        return;
    }
    do
    {
        if ((found.dwFileAttributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT)) ==
            0)
        {
            (void)DeleteFileW((folder + L"\\" + found.cFileName).c_str());
        }
    } while (FindNextFileW(search, &found));
    FindClose(search);
}

static bool reach_item_drag_marshal_data(IDataObject *data, reach_item_drop_contents *contents,
                                         ComPtr<IDataObjectAsyncCapability> *capability)
{
    ComPtr<IDataObjectAsyncCapability> source;
    BOOL asynchronous = FALSE;
    if (FAILED(data->QueryInterface(IID_PPV_ARGS(&source))) ||
        FAILED(source->GetAsyncMode(&asynchronous)) || asynchronous == FALSE ||
        FAILED(CoMarshalInterThreadInterfaceInStream(IID_IDataObject, data, &contents->data)) ||
        FAILED(CoMarshalInterThreadInterfaceInStream(IID_IDataObjectAsyncCapability, source.Get(),
                                                     &contents->async)))
    {
        return false;
    }
    *capability = source;
    return true;
}

static std::mutex reach_item_drag_staging_mutex;
static std::vector<std::wstring> reach_item_drag_staging_held;

static void reach_item_drag_hold_staging(const std::wstring &folder)
{
    std::lock_guard<std::mutex> lock(reach_item_drag_staging_mutex);
    reach_item_drag_staging_held.push_back(folder);
}

static void reach_item_drag_release_staging(const std::wstring &folder)
{
    std::lock_guard<std::mutex> lock(reach_item_drag_staging_mutex);
    auto &held = reach_item_drag_staging_held;
    held.erase(std::remove(held.begin(), held.end(), folder), held.end());
}

static bool reach_item_drag_is_staging_held(const std::wstring &folder)
{
    std::lock_guard<std::mutex> lock(reach_item_drag_staging_mutex);
    return std::find(reach_item_drag_staging_held.begin(), reach_item_drag_staging_held.end(),
                     folder) != reach_item_drag_staging_held.end();
}

static bool reach_item_drag_is_staging_name(const std::wstring &name)
{
    if (name.size() != 38 || name[0] != L'{' || name[37] != L'}')
    {
        return false;
    }
    for (size_t index = 1; index < 37; ++index)
    {
        const wchar_t character = name[index];
        const bool hex =
            (character >= L'0' && character <= L'9') || (character >= L'A' && character <= L'F');
        const bool dash = index == 9 || index == 14 || index == 19 || index == 24;
        if (dash)
        {
            if (character != L'-')
            {
                return false;
            }
        }
        else if (!hex)
        {
            return false;
        }
    }
    return true;
}

static std::wstring reach_item_drag_staging_root(void)
{
    PWSTR local_app_data = nullptr;
    std::wstring parent;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_LocalAppData, KF_FLAG_DEFAULT, nullptr,
                                       &local_app_data)) &&
        local_app_data != nullptr)
    {
        parent = std::wstring(local_app_data) + L"\\Reach";
    }
    CoTaskMemFree(local_app_data);
    if (parent.empty())
    {
        return {};
    }
    const std::wstring root = parent + L"\\drop-staging";
    const HRESULT created = SHCreateDirectoryExW(nullptr, root.c_str(), nullptr);
    const DWORD parent_attributes = GetFileAttributesW(parent.c_str());
    const DWORD attributes = GetFileAttributesW(root.c_str());
    if ((created != ERROR_SUCCESS && created != ERROR_ALREADY_EXISTS) ||
        attributes == INVALID_FILE_ATTRIBUTES ||
        (attributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT)) !=
            FILE_ATTRIBUTE_DIRECTORY ||
        parent_attributes == INVALID_FILE_ATTRIBUTES ||
        (parent_attributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT)) !=
            FILE_ATTRIBUTE_DIRECTORY)
    {
        return {};
    }
    return root;
}

static void reach_item_drag_remove_staging(const std::wstring &root)
{
    static constexpr uint64_t minute = 60ull * 10000000;
    static constexpr uint64_t day = 24 * 60 * minute;
    WIN32_FIND_DATAW found = {};
    const HANDLE search = FindFirstFileW((root + L"\\*").c_str(), &found);
    if (search == INVALID_HANDLE_VALUE)
    {
        return;
    }
    FILETIME now = {};
    GetSystemTimeAsFileTime(&now);
    const auto ticks = [](FILETIME time)
    { return ((uint64_t)time.dwHighDateTime << 32) | time.dwLowDateTime; };
    do
    {
        const std::wstring folder = root + L"\\" + found.cFileName;
        const bool owned = (found.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0 &&
                           (found.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) == 0 &&
                           reach_item_drag_is_staging_name(found.cFileName);
        if (!owned || reach_item_drag_is_staging_held(folder))
        {
            continue;
        }
        if (ticks(now) > ticks(found.ftLastWriteTime) + day)
        {
            reach_item_drag_remove_files(folder);
        }
        if (ticks(now) > ticks(found.ftLastWriteTime) + minute)
        {
            (void)RemoveDirectoryW(folder.c_str());
        }
    } while (FindNextFileW(search, &found));
    FindClose(search);
}

static std::wstring reach_item_drag_make_folder(void)
{
    GUID id = {};
    wchar_t name[40] = {};
    const std::wstring root = reach_item_drag_staging_root();
    if (root.empty() || FAILED(CoCreateGuid(&id)) || StringFromGUID2(id, name, 40) == 0)
    {
        return {};
    }
    const std::wstring path = root + L"\\" + name;
    return CreateDirectoryW(path.c_str(), nullptr) ? path : std::wstring();
}

static bool reach_item_drag_keep_files(reach_item_drop_contents *contents)
{
    for (const reach_desktop_item &file : contents->files)
    {
        const auto *source = reinterpret_cast<const wchar_t *>(file.path);
        const DWORD attributes = GetFileAttributesW(source);
        if (attributes == INVALID_FILE_ATTRIBUTES || (attributes & FILE_ATTRIBUTE_DIRECTORY) != 0)
        {
            return false;
        }
    }
    contents->kept = reach_item_drag_make_folder();
    if (!contents->kept.empty())
    {
        reach_item_drag_hold_staging(contents->kept);
    }
    std::vector<reach_desktop_item> kept;
    for (const reach_desktop_item &file : contents->files)
    {
        const auto *path = reinterpret_cast<const wchar_t *>(file.path);
        kept.push_back({});
        if (contents->kept.empty() ||
            !reach_item_drag_name_file(contents->kept, PathFindFileNameW(path), &kept.back()) ||
            !CreateHardLinkW(reinterpret_cast<const wchar_t *>(kept.back().path), path, nullptr))
        {
            return false;
        }
    }
    contents->files = kept;
    return true;
}

static void reach_item_drag_drop_kept(reach_item_drop_contents *contents)
{
    if (!contents->kept.empty())
    {
        reach_item_drag_remove_files(contents->kept);
        (void)RemoveDirectoryW(contents->kept.c_str());
        reach_item_drag_release_staging(contents->kept);
        contents->kept.clear();
    }
}

static bool reach_item_drag_save(const reach_item_drag *drag, reach_item_drop_contents *contents,
                                 std::vector<reach_desktop_item> *saved)
{
    const std::wstring staging = reach_item_drag_staging_root();
    if (!staging.empty())
    {
        reach_item_drag_remove_staging(staging);
    }
    ComPtr<IDataObject> data;
    const bool unmarshaled =
        contents->data == nullptr ||
        SUCCEEDED(CoGetInterfaceAndReleaseStream(contents->data.Detach(), IID_PPV_ARGS(&data)));
    const std::wstring folder = reach_item_drag_make_folder();
    if (!folder.empty())
    {
        reach_item_drag_hold_staging(folder);
    }
    const bool done = unmarshaled && !folder.empty() &&
                      (data == nullptr ? reach_item_drag_copy_files(drag, *contents, folder, saved)
                                       : reach_item_drag_save_contents(drag, *contents, data.Get(),
                                                                       folder, saved));
    reach_item_drag_drop_kept(contents);
    if (done)
    {
        reach_item_drag_release_staging(folder);
        return true;
    }
    for (const reach_desktop_item &item : *saved)
    {
        if (item.path[0] != 0)
        {
            (void)DeleteFileW(reinterpret_cast<const wchar_t *>(item.path));
        }
    }
    if (!folder.empty())
    {
        (void)RemoveDirectoryW(folder.c_str());
        reach_item_drag_release_staging(folder);
    }
    return false;
}

static int32_t
reach_item_drag_win32_save_drop(reach_item_drag *drag,
                                reach_item_drop_callback_on_worker callback_on_worker, void *user)
{
    std::shared_ptr<reach_item_drop_contents> contents;
    {
        std::lock_guard<std::mutex> lock(drag->mutex);
        if (drag->contents.empty())
        {
            return 0;
        }
        contents = drag->contents.front();
        drag->contents.erase(drag->contents.begin());
    }
    std::vector<reach_desktop_item> saved;
    bool done = false;
    const bool active = reach_item_drag_begin_activity(&drag->saving);
    if (!active || drag->cancelled.load())
    {
        reach_item_drag_drop_kept(contents.get());
    }
    else
    {
        done = reach_item_drag_save(drag, contents.get(), &saved);
    }
    if (active)
    {
        contents->finish(done);
        reach_item_drag_end_activity(&drag->saving);
    }
    reach_item_drop drop = {};
    drop.saved = 1;
    drop.kind = done ? REACH_ITEM_DROP_DROPPED : REACH_ITEM_DROP_FAILED;
    drop.x = contents->at.x;
    drop.y = contents->at.y;
    drop.items = saved.data();
    drop.count = done ? saved.size() : 0;
    (void)callback_on_worker(user, &drop);
    return 1;
}

class reach_item_drop_target final : public IDropTarget
{
  public:
    reach_item_drop_target(reach_item_drag *drag, HWND window, reach_item_drop_callback callback,
                           void *user)
        : drag_(drag), window_(window), callback_(callback), user_(user),
          folder_(reach_item_drag_folder())
    {
        (void)CoCreateInstance(CLSID_DragDropHelper, nullptr, CLSCTX_INPROC_SERVER,
                               IID_PPV_ARGS(&helper_));
    }

    STDMETHODIMP QueryInterface(REFIID id, void **out) override
    {
        if (out == nullptr)
        {
            return E_POINTER;
        }
        *out = id == IID_IUnknown || id == IID_IDropTarget ? this : nullptr;
        return *out != nullptr ? (AddRef(), S_OK) : E_NOINTERFACE;
    }

    STDMETHODIMP_(ULONG) AddRef() override
    {
        return (ULONG)++references_;
    }

    STDMETHODIMP_(ULONG) Release() override
    {
        const long left = --references_;
        if (left == 0)
        {
            delete this;
        }
        return (ULONG)left;
    }

    STDMETHODIMP DragEnter(IDataObject *data, DWORD keys, POINTL at, DWORD *effect) override
    {
        if (data == nullptr || effect == nullptr)
        {
            return E_POINTER;
        }
        read(data);
        *effect = hover(keys, at, *effect);
        POINT point = {at.x, at.y};
        if (helper_ != nullptr)
        {
            (void)helper_->DragEnter(window_, data, &point, *effect);
        }
        return S_OK;
    }

    STDMETHODIMP DragOver(DWORD keys, POINTL at, DWORD *effect) override
    {
        if (effect == nullptr)
        {
            return E_POINTER;
        }
        *effect = hover(keys, at, *effect);
        POINT point = {at.x, at.y};
        if (helper_ != nullptr)
        {
            (void)helper_->DragOver(&point, *effect);
        }
        return S_OK;
    }

    STDMETHODIMP DragLeave() override
    {
        if (helper_ != nullptr)
        {
            (void)helper_->DragLeave();
        }
        (void)report(REACH_ITEM_DROP_LEFT, {}, DROPEFFECT_NONE);
        items_.clear();
        return S_OK;
    }

    STDMETHODIMP Drop(IDataObject *data, DWORD keys, POINTL at, DWORD *effect) override
    {
        if (data == nullptr || effect == nullptr)
        {
            return E_POINTER;
        }
        read(data);
        DWORD chosen = hover(keys, at, *effect);
        POINT point = {at.x, at.y};
        if (helper_ != nullptr)
        {
            (void)helper_->Drop(data, &point, chosen);
        }
        if (chosen != DROPEFFECT_NONE && !passing_)
        {
            (void)report(REACH_ITEM_DROP_DROPPED, at, chosen);
        }
        else
        {
            (void)report(REACH_ITEM_DROP_LEFT, at, DROPEFFECT_NONE);
            if (chosen != DROPEFFECT_NONE && !save(data, at))
            {
                chosen = DROPEFFECT_NONE;
            }
        }
        items_.clear();
        // WORKAROUND: the files are moved after this call, and reporting a move would let the
        // source app delete them first.
        *effect = chosen == DROPEFFECT_COPY ? DROPEFFECT_COPY : DROPEFFECT_NONE;
        return S_OK;
    }

  private:
    void read(IDataObject *data)
    {
        items_.clear();
        if (!reach_item_drag_read_files(data, &items_))
        {
            items_.clear();
        }
        has_contents_ = reach_item_drag_has_contents(data);
        passing_ = items_.empty() ? has_contents_ : reach_item_drag_is_temporary(items_);
        if (passing_ && !has_contents_ && reach_item_drag_has_folder(items_))
        {
            passing_ = false;
            items_.clear();
        }
    }

    DWORD hover(DWORD keys, POINTL at, DWORD allowed) const
    {
        const DWORD effect = choose(keys, allowed);
        return report(REACH_ITEM_DROP_OVER, at, effect) ? effect : (DWORD)DROPEFFECT_NONE;
    }

    bool save(IDataObject *data, POINTL at) const
    {
        const auto contents = std::make_shared<reach_item_drop_contents>();
        contents->at = at;
        ComPtr<IDataObjectAsyncCapability> capability;
        bool ready = false;
        bool started = false;
        if (!items_.empty())
        {
            contents->files = items_;
            ready = reach_item_drag_keep_files(contents.get());
            if (!ready)
            {
                contents->files.clear();
            }
        }
        if (!ready && has_contents_ &&
            reach_item_drag_marshal_data(data, contents.get(), &capability))
        {
            ready = true;
        }
        if (ready && capability != nullptr)
        {
            started = SUCCEEDED(capability->StartOperation(nullptr));
            ready = started;
        }
        if (ready)
        {
            {
                std::lock_guard<std::mutex> lock(drag_->mutex);
                drag_->contents.push_back(contents);
            }
            if (report(REACH_ITEM_DROP_SAVING, at, DROPEFFECT_COPY))
            {
                return true;
            }
            bool erased = false;
            {
                std::lock_guard<std::mutex> lock(drag_->mutex);
                auto &queue = drag_->contents;
                erased = std::find(queue.begin(), queue.end(), contents) != queue.end();
                queue.erase(std::remove(queue.begin(), queue.end(), contents), queue.end());
            }
            if (!erased)
            {
                return false;
            }
        }
        if (started)
        {
            (void)capability->EndOperation(E_FAIL, nullptr, DROPEFFECT_NONE);
        }
        reach_item_drag_drop_kept(contents.get());
        (void)report(REACH_ITEM_DROP_FAILED, at, DROPEFFECT_NONE);
        return false;
    }

    DWORD choose(DWORD keys, DWORD allowed) const
    {
        if (passing_)
        {
            return allowed & DROPEFFECT_COPY;
        }
        if (items_.empty())
        {
            return DROPEFFECT_NONE;
        }
        const bool same_drive =
            PathIsSameRootW(folder_.c_str(), reinterpret_cast<const wchar_t *>(items_[0].path)) !=
            FALSE;
        const bool copy = (keys & MK_CONTROL) != 0 || (!same_drive && (keys & MK_SHIFT) == 0);
        const DWORD wanted = copy ? DROPEFFECT_COPY : DROPEFFECT_MOVE;
        const DWORD other = copy ? DROPEFFECT_MOVE : DROPEFFECT_COPY;
        return (allowed & wanted) != 0           ? wanted
               : !copy && (allowed & other) != 0 ? other
                                                 : (DWORD)DROPEFFECT_NONE;
    }

    bool report(reach_item_drop_kind kind, POINTL at, DWORD effect) const
    {
        reach_item_drop drop = {};
        drop.kind = kind;
        drop.x = at.x;
        drop.y = at.y;
        drop.copy = effect == DROPEFFECT_COPY;
        if (kind == REACH_ITEM_DROP_DROPPED)
        {
            drop.items = items_.data();
            drop.count = items_.size();
        }
        return callback_(user_, &drop) != 0;
    }

    reach_item_drag *drag_;
    HWND window_;
    reach_item_drop_callback callback_;
    void *user_;
    std::wstring folder_;
    std::vector<reach_desktop_item> items_;
    bool has_contents_ = false;
    bool passing_ = false;
    ComPtr<IDropTargetHelper> helper_;
    std::atomic<long> references_{1};
};

static void reach_item_drag_stop_accepting(reach_item_drag *drag)
{
    for (HWND window : drag->windows)
    {
        (void)RevokeDragDrop(window);
    }
    drag->windows.clear();
    std::vector<std::shared_ptr<reach_item_drop_contents>> queued;
    {
        std::lock_guard<std::mutex> lock(drag->mutex);
        queued.swap(drag->contents);
    }
    for (const auto &contents : queued)
    {
        reach_item_drag_drop_kept(contents.get());
        contents->finish(false);
    }
    if (drag->ole)
    {
        OleUninitialize();
        drag->ole = false;
    }
}

static reach_result reach_item_drag_win32_accept(reach_item_drag *drag,
                                                 const reach_window_id *windows, size_t count,
                                                 reach_item_drop_callback callback, void *user)
{
    if (drag == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }
    reach_item_drag_stop_accepting(drag);
    if (count == 0 || callback == nullptr)
    {
        return REACH_OK;
    }
    drag->input_thread.store(GetCurrentThreadId());
    drag->ole = SUCCEEDED(OleInitialize(nullptr));
    for (size_t index = 0; index < count; ++index)
    {
        ComPtr<IDropTarget> target;
        const auto window = reinterpret_cast<HWND>(windows[index]);
        target.Attach(new (std::nothrow) reach_item_drop_target(drag, window, callback, user));
        if (!drag->ole || target == nullptr || FAILED(RegisterDragDrop(window, target.Get())))
        {
            target.Reset();
            reach_item_drag_stop_accepting(drag);
            return REACH_ERROR;
        }
        drag->windows.push_back(window);
    }
    return REACH_OK;
}

static void reach_item_drag_win32_destroy(reach_item_drag *drag)
{
    if (drag != nullptr)
    {
        reach_item_drag_stop_accepting(drag);
        CloseHandle(drag->dragging.idle);
        CloseHandle(drag->saving.idle);
        delete drag;
    }
}

reach_result reach_windows_create_item_drag(reach_item_drag_port *out_port)
{
    if (out_port == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }
    *out_port = {};
    out_port->drag = new (std::nothrow) reach_item_drag();
    if (out_port->drag == nullptr)
    {
        return REACH_ERROR;
    }
    reach_item_drag *drag = out_port->drag;
    drag->dragging.idle = CreateEventW(nullptr, TRUE, TRUE, nullptr);
    drag->saving.idle = CreateEventW(nullptr, TRUE, TRUE, nullptr);
    if (drag->dragging.idle == nullptr || drag->saving.idle == nullptr)
    {
        if (drag->dragging.idle != nullptr)
        {
            CloseHandle(drag->dragging.idle);
        }
        delete drag;
        *out_port = {};
        return REACH_ERROR;
    }
    out_port->ops.drag_on_worker = reach_item_drag_win32_drag;
    out_port->ops.set_cancelled_any_thread = reach_item_drag_win32_set_cancelled;
    out_port->ops.is_over_other_app = reach_item_drag_win32_is_over_other_app;
    out_port->ops.accept_drops = reach_item_drag_win32_accept;
    out_port->ops.save_drop_on_worker = reach_item_drag_win32_save_drop;
    out_port->ops.finish_drag = reach_item_drag_win32_finish;
    out_port->ops.destroy = reach_item_drag_win32_destroy;
    return REACH_OK;
}
