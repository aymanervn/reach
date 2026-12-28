#include "reach/adapters/windows/system_adapters.h"

#include "reach/ports/item_drag.h"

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

struct reach_item_drop_contents
{
    ComPtr<IStream> data;
    std::vector<reach_desktop_item> files;
    POINTL at = {};
    bool asynchronous = false;
    HANDLE done = nullptr;
    std::wstring kept;
    std::atomic<ULONGLONG> progressed{0};
    std::atomic<bool> abandoned{false};
    std::atomic<bool> saved{false};

    void release()
    {
        if (data != nullptr)
        {
            (void)CoReleaseMarshalData(data.Get());
            data.Reset();
        }
    }

    ~reach_item_drop_contents()
    {
        release();
        if (done != nullptr)
        {
            CloseHandle(done);
        }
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
    std::shared_ptr<reach_item_drop_contents> current;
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
    activity->thread.store(GetCurrentThreadId());
    ResetEvent(activity->idle);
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
    static constexpr ULONGLONG patience_ms = 1000;
    const ULONGLONG started = GetTickCount64();
    DWORD signaled = 0;
    while (CoWaitForMultipleHandles(COWAIT_DISPATCH_CALLS, 50, 1, &activity->idle, &signaled) ==
           RPC_S_CALLPENDING)
    {
        const DWORD thread = activity->thread.load();
        if (thread != 0 && GetTickCount64() - started >= patience_ms)
        {
            (void)CoCancelCall(thread, 0);
        }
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
        if (GetLongPathNameW(reinterpret_cast<const wchar_t *>(item.path), path, MAX_PATH) == 0 ||
            PathIsPrefixW(folder, path))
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
    const auto files = static_cast<HDROP>(medium.hGlobal);
    const UINT count = DragQueryFileW(files, 0xFFFFFFFF, nullptr, 0);
    bool read = count > 0 && count <= REACH_MAX_DESKTOP_ITEMS;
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

static bool reach_item_drag_are_plain_files(const std::vector<reach_desktop_item> &items)
{
    return !items.empty() && std::all_of(items.begin(), items.end(),
                                         [](const reach_desktop_item &item)
                                         {
                                             const DWORD attributes = GetFileAttributesW(
                                                 reinterpret_cast<const wchar_t *>(item.path));
                                             return attributes != INVALID_FILE_ATTRIBUTES &&
                                                    (attributes & FILE_ATTRIBUTE_DIRECTORY) == 0;
                                         });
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
    for (size_t number = 2; GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES; ++number)
    {
        path = beginning + L" (" + std::to_wstring(number) + L")" + extension;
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
        contents.progressed.store(GetTickCount64());
        if (drag->cancelled.load() || contents.abandoned.load() ||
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
    const std::wstring stream = L"\\\\?\\" + std::wstring(path) + L":Zone.Identifier";
    const HANDLE file = CreateFileW(stream.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
                                    FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE)
    {
        return false;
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
        return reach_item_drag_write_storage(path, medium.pstg);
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
        saved = reach_item_drag_write_stream(drag, contents, file, medium.pstm);
    }
    else if (medium.tymed == TYMED_HGLOBAL)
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
    if (FAILED(data->GetData(&format, &medium)))
    {
        return false;
    }
    const SIZE_T size = GlobalSize(medium.hGlobal);
    const auto *group = static_cast<const FILEGROUPDESCRIPTORW *>(GlobalLock(medium.hGlobal));
    if (group != nullptr)
    {
        const size_t header = offsetof(FILEGROUPDESCRIPTORW, fgd);
        if (size >= header && group->cItems <= REACH_MAX_DESKTOP_ITEMS &&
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
            drag->cancelled.load() || contents.abandoned.load())
        {
            return false;
        }
        contents.progressed.store(GetTickCount64());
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

struct reach_item_drag_copying
{
    const reach_item_drag *drag;
    reach_item_drop_contents *contents;
};

static DWORD CALLBACK reach_item_drag_on_copied(LARGE_INTEGER, LARGE_INTEGER, LARGE_INTEGER,
                                                LARGE_INTEGER, DWORD, DWORD, HANDLE, HANDLE,
                                                void *user)
{
    const auto *copying = static_cast<const reach_item_drag_copying *>(user);
    copying->contents->progressed.store(GetTickCount64());
    return copying->drag->cancelled.load() || copying->contents->abandoned.load()
               ? PROGRESS_CANCEL
               : PROGRESS_CONTINUE;
}

static bool reach_item_drag_copy_files(const reach_item_drag *drag,
                                       reach_item_drop_contents &contents,
                                       const std::wstring &folder,
                                       std::vector<reach_desktop_item> *saved)
{
    reach_item_drag_copying copying = {drag, &contents};
    for (const reach_desktop_item &file : contents.files)
    {
        const auto *path = reinterpret_cast<const wchar_t *>(file.path);
        saved->push_back({});
        if (drag->cancelled.load() || contents.abandoned.load() ||
            !reach_item_drag_name_file(folder, PathFindFileNameW(path), &saved->back()) ||
            !CopyFileExW(path, reinterpret_cast<const wchar_t *>(saved->back().path),
                         reach_item_drag_on_copied, &copying, nullptr, COPY_FILE_FAIL_IF_EXISTS))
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
        if ((found.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) == 0)
        {
            (void)DeleteFileW((folder + L"\\" + found.cFileName).c_str());
        }
    } while (FindNextFileW(search, &found));
    FindClose(search);
}

static void reach_item_drag_remove_old_folders(const std::wstring &beginning)
{
    static constexpr uint64_t minute = 60ull * 10000000;
    static constexpr uint64_t day = 24 * 60 * minute;
    WIN32_FIND_DATAW found = {};
    const HANDLE search = FindFirstFileW((beginning + L"*").c_str(), &found);
    if (search == INVALID_HANDLE_VALUE)
    {
        return;
    }
    FILETIME now = {};
    GetSystemTimeAsFileTime(&now);
    const std::wstring parent = beginning.substr(0, beginning.find_last_of(L'\\') + 1);
    const auto ticks = [](FILETIME time)
    { return ((uint64_t)time.dwHighDateTime << 32) | time.dwLowDateTime; };
    do
    {
        const std::wstring folder = parent + found.cFileName;
        if ((found.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) == 0 &&
            ticks(now) > ticks(found.ftLastWriteTime) + day)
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
    wchar_t short_folder[MAX_PATH] = {};
    wchar_t folder[MAX_PATH] = {};
    GUID id = {};
    wchar_t name[40] = {};
    if (GetTempPathW(MAX_PATH, short_folder) == 0 ||
        GetLongPathNameW(short_folder, folder, MAX_PATH) == 0 || FAILED(CoCreateGuid(&id)) ||
        StringFromGUID2(id, name, 40) == 0)
    {
        return {};
    }
    const std::wstring beginning = std::wstring(folder) + L"reach-drop-";
    reach_item_drag_remove_old_folders(beginning);
    const std::wstring path = beginning + name;
    return CreateDirectoryW(path.c_str(), nullptr) ? path : std::wstring();
}

static bool reach_item_drag_keep_files(reach_item_drop_contents *contents)
{
    contents->kept = reach_item_drag_make_folder();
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

static bool reach_item_drag_save(const reach_item_drag *drag, reach_item_drop_contents *contents,
                                 std::vector<reach_desktop_item> *saved)
{
    ComPtr<IDataObject> data;
    if (contents->data != nullptr)
    {
        const HRESULT unmarshaled =
            CoGetInterfaceAndReleaseStream(contents->data.Detach(), IID_PPV_ARGS(&data));
        if (FAILED(unmarshaled))
        {
            return false;
        }
    }
    const std::wstring folder = reach_item_drag_make_folder();
    const bool done = !folder.empty() &&
                      (data == nullptr ? reach_item_drag_copy_files(drag, *contents, folder, saved)
                                       : reach_item_drag_save_contents(drag, *contents, data.Get(),
                                                                       folder, saved));
    if (!contents->kept.empty())
    {
        reach_item_drag_remove_files(contents->kept);
        (void)RemoveDirectoryW(contents->kept.c_str());
    }
    if (contents->asynchronous && data != nullptr)
    {
        ComPtr<IDataObjectAsyncCapability> capability;
        if (SUCCEEDED(data.As(&capability)))
        {
            (void)capability->EndOperation(done ? S_OK : E_FAIL, nullptr,
                                           done ? DROPEFFECT_COPY : DROPEFFECT_NONE);
        }
    }
    if (done && !contents->abandoned.load())
    {
        return true;
    }
    for (const reach_desktop_item &item : *saved)
    {
        if (item.path[0] != 0)
        {
            (void)DeleteFileW(reinterpret_cast<const wchar_t *>(item.path));
        }
    }
    (void)RemoveDirectoryW(folder.c_str());
    return false;
}

static int32_t reach_item_drag_win32_save_drop(reach_item_drag *drag,
                                               reach_item_drop_callback callback, void *user)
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
        contents->progressed.store(GetTickCount64());
        drag->current = contents;
    }
    std::vector<reach_desktop_item> saved;
    bool done = false;
    if (reach_item_drag_begin_activity(&drag->saving))
    {
        done = !drag->cancelled.load() && reach_item_drag_save(drag, contents.get(), &saved);
        contents->release();
        reach_item_drag_end_activity(&drag->saving);
    }
    {
        std::lock_guard<std::mutex> lock(drag->mutex);
        drag->current.reset();
    }
    reach_item_drop drop = {};
    drop.saved = 1;
    drop.kind = done ? REACH_ITEM_DROP_DROPPED : REACH_ITEM_DROP_FAILED;
    drop.x = contents->at.x;
    drop.y = contents->at.y;
    drop.items = saved.data();
    drop.count = done ? saved.size() : 0;
    contents->saved.store(done);
    (void)callback(user, &drop);
    SetEvent(contents->done);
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
        contents->done = CreateEventW(nullptr, TRUE, FALSE, nullptr);
        const bool busy = is_busy();
        ComPtr<IDataObjectAsyncCapability> capability;
        bool ready = false;
        if (reach_item_drag_are_plain_files(items_))
        {
            contents->files = items_;
            contents->asynchronous = reach_item_drag_keep_files(contents.get());
            ready = true;
        }
        else if (has_contents_ && SUCCEEDED(CoMarshalInterThreadInterfaceInStream(
                                      IID_IDataObject, data, &contents->data)))
        {
            BOOL asynchronous = FALSE;
            contents->asynchronous = SUCCEEDED(data->QueryInterface(IID_PPV_ARGS(&capability))) &&
                                     SUCCEEDED(capability->GetAsyncMode(&asynchronous)) &&
                                     asynchronous && SUCCEEDED(capability->StartOperation(nullptr));
            ready = true;
        }
        ready = ready && contents->done != nullptr && (contents->asynchronous || !busy);
        if (ready)
        {
            std::lock_guard<std::mutex> lock(drag_->mutex);
            drag_->contents.push_back(contents);
        }
        if (ready && report(REACH_ITEM_DROP_SAVING, at, DROPEFFECT_COPY))
        {
            return contents->asynchronous || wait(*contents);
        }
        {
            std::lock_guard<std::mutex> lock(drag_->mutex);
            auto &queued = drag_->contents;
            queued.erase(std::remove(queued.begin(), queued.end(), contents), queued.end());
        }
        if (!contents->kept.empty())
        {
            reach_item_drag_remove_files(contents->kept);
            (void)RemoveDirectoryW(contents->kept.c_str());
        }
        if (contents->asynchronous && capability != nullptr)
        {
            (void)capability->EndOperation(E_FAIL, nullptr, DROPEFFECT_NONE);
        }
        (void)report(REACH_ITEM_DROP_FAILED, at, DROPEFFECT_NONE);
        return false;
    }

    bool is_busy() const
    {
        static constexpr ULONGLONG stalled_ms = 10000;
        std::shared_ptr<reach_item_drop_contents> current;
        bool busy = false;
        {
            std::lock_guard<std::mutex> lock(drag_->mutex);
            current = drag_->current;
            busy = current != nullptr || !drag_->contents.empty();
        }
        if (current != nullptr && GetTickCount64() - current->progressed.load() >= stalled_ms)
        {
            current->abandoned.store(true);
            const DWORD thread = drag_->saving.thread.load();
            if (thread != 0)
            {
                (void)CoCancelCall(thread, 0);
            }
        }
        return busy;
    }

    static bool wait(reach_item_drop_contents &contents)
    {
        static constexpr DWORD patience_ms = 5000;
        DWORD signaled = 0;
        if (FAILED(CoWaitForMultipleHandles(COWAIT_DISPATCH_CALLS, patience_ms, 1, &contents.done,
                                            &signaled)))
        {
            contents.abandoned.store(true);
        }
        return contents.saved.load();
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
    {
        std::lock_guard<std::mutex> lock(drag->mutex);
        drag->contents.clear();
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
