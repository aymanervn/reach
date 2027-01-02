#include "reach/adapters/windows/diagnostics_log.h"
#include "reach/adapters/windows/window_focus.h"
#include "reach/protocol/item_menu_protocol.h"
#include "reach/support/util.h"

#include <windows.h>
#include <shellapi.h>
#include <shlobj.h>
#include <shlwapi.h>
#include <shobjidl.h>
#include <propkey.h>
#include <wrl/client.h>

#include <algorithm>
#include <cstdio>
#include <string>
#include <utility>
#include <vector>

using Microsoft::WRL::ComPtr;

static const wchar_t *REACH_MENU_WINDOW_CLASS = L"ReachItemMenuOwner";
static const UINT REACH_MENU_FIRST_COMMAND = 1;
static const UINT REACH_MENU_LAST_COMMAND = 0x7eff;
static const UINT REACH_MENU_OWN_COMMAND = 0x7f00;
static const UINT REACH_MENU_PASTE_COMMAND = REACH_MENU_OWN_COMMAND + REACH_ITEM_MENU_REPLY_PASTE;
static const ULONGLONG REACH_MENU_SETTLE_MS = 10000;
static const ULONGLONG REACH_MENU_FOCUS_RETURN_MS = 250;
static const ULONGLONG REACH_MENU_MAX_WAIT_MS = 30000;
static const ULONGLONG REACH_MENU_CLIPBOARD_WAIT_MS = 3000;
static const DWORD REACH_MENU_CLIPBOARD_RETRY_MS = 20;
static const double REACH_MENU_SECONDS_PER_DAY = 86400.0;
static const double REACH_MENU_UNIX_EPOCH_DAYS = 25569.0;

static HANDLE reach_menu_ready;
static ComPtr<IContextMenu2> reach_menu_context2;
static ComPtr<IContextMenu3> reach_menu_context3;
static bool reach_menu_new_items_pending;
static HMENU reach_menu_new_submenu;
static reach_item_menu_reply reach_menu_reply;

class reach_menu_reference final : public IUnknown
{
  public:
    STDMETHODIMP QueryInterface(REFIID id, void **out) override
    {
        if (out == nullptr)
        {
            return E_POINTER;
        }
        *out = id == IID_IUnknown ? this : nullptr;
        if (*out == nullptr)
        {
            return E_NOINTERFACE;
        }
        AddRef();
        return S_OK;
    }

    STDMETHODIMP_(ULONG) AddRef() override
    {
        return (ULONG)InterlockedIncrement(&holders);
    }

    STDMETHODIMP_(ULONG) Release() override
    {
        const LONG left = InterlockedDecrement(&holders);
        (void)PostThreadMessageW(thread, WM_NULL, 0, 0);
        return (ULONG)left;
    }

    const DWORD thread = GetCurrentThreadId();
    volatile LONG holders = 0;
};

static void reach_menu_log(const char *step, HRESULT result)
{
    char line[96] = {};
    (void)snprintf(line, sizeof(line), "%s hr=0x%08lX", step, (unsigned long)result);
    reach_log_error(line);
}

static bool reach_menu_read(HANDLE input, void *out, size_t size)
{
    auto *bytes = static_cast<unsigned char *>(out);
    while (size > 0)
    {
        DWORD read = 0;
        if (!ReadFile(input, bytes, (DWORD)size, &read, nullptr) || read == 0)
        {
            return false;
        }
        bytes += read;
        size -= read;
    }
    return true;
}

static bool reach_menu_read_request(HANDLE input, reach_item_menu_header *header,
                                    std::vector<reach_item_menu_entry> *entries)
{
    if (!reach_menu_read(input, header, sizeof(*header)) ||
        header->action >= REACH_ITEM_MENU_ACTION_COUNT ||
        header->item_count > REACH_ITEM_MENU_MAX_ITEMS)
    {
        return false;
    }
    entries->resize(header->item_count);
    if (!entries->empty() &&
        !reach_menu_read(input, entries->data(), entries->size() * sizeof(reach_item_menu_entry)))
    {
        return false;
    }
    for (reach_item_menu_entry &entry : *entries)
    {
        entry.path[REACH_ITEM_MENU_PATH_CAPACITY - 1] = 0;
    }
    return true;
}

static const wchar_t *reach_menu_path(const reach_item_menu_entry &entry)
{
    return reinterpret_cast<const wchar_t *>(entry.path);
}

static std::wstring reach_menu_parsing_name(IShellFolder *desktop, LPCITEMIDLIST item)
{
    STRRET name = {};
    PWSTR text = nullptr;
    std::wstring path;
    if (SUCCEEDED(desktop->GetDisplayNameOf(item, SHGDN_FORPARSING, &name)) &&
        SUCCEEDED(StrRetToStrW(&name, item, &text)))
    {
        path = text;
    }
    CoTaskMemFree(text);
    return path;
}

static size_t reach_menu_find(const std::vector<reach_item_menu_entry> &entries,
                              const std::wstring &path)
{
    for (size_t index = 0; index < entries.size(); ++index)
    {
        if (!entries[index].recycle_bin &&
            CompareStringOrdinal(path.c_str(), -1, reach_menu_path(entries[index]), -1, TRUE) ==
                CSTR_EQUAL)
        {
            return index;
        }
    }
    return entries.size();
}

static bool reach_menu_exists(const wchar_t *path)
{
    return GetFileAttributesW(path) != INVALID_FILE_ATTRIBUTES;
}

static std::vector<LPITEMIDLIST> reach_menu_items(IShellFolder *desktop,
                                                  const std::vector<reach_item_menu_entry> &entries)
{
    std::vector<LPITEMIDLIST> found(entries.size());
    for (size_t index = 0; index < entries.size(); ++index)
    {
        if (entries[index].recycle_bin)
        {
            (void)SHGetKnownFolderIDList(FOLDERID_RecycleBinFolder, KF_FLAG_DEFAULT, nullptr,
                                         &found[index]);
        }
    }
    ComPtr<IEnumIDList> list;
    if (desktop->EnumObjects(nullptr, SHCONTF_FOLDERS | SHCONTF_NONFOLDERS, &list) == S_OK)
    {
        LPITEMIDLIST item = nullptr;
        while (list->Next(1, &item, nullptr) == S_OK)
        {
            const size_t index = reach_menu_find(entries, reach_menu_parsing_name(desktop, item));
            if (index < entries.size() && found[index] == nullptr)
            {
                found[index] = item;
            }
            else
            {
                CoTaskMemFree(item);
            }
        }
    }
    std::vector<LPITEMIDLIST> items;
    for (LPITEMIDLIST item : found)
    {
        if (item != nullptr)
        {
            items.push_back(item);
        }
    }
    return items;
}

static void reach_menu_load_new_items(HWND owner)
{
    ComPtr<IShellFolder> desktop;
    ComPtr<IContextMenu> context;
    ComPtr<IContextMenu3> submenus;
    const HMENU menu = CreatePopupMenu();
    if (menu != nullptr && SUCCEEDED(SHGetDesktopFolder(&desktop)) &&
        SUCCEEDED(desktop->CreateViewObject(owner, IID_PPV_ARGS(&context))) &&
        SUCCEEDED(context->QueryContextMenu(menu, 0, REACH_MENU_FIRST_COMMAND,
                                            REACH_MENU_LAST_COMMAND, CMF_NORMAL)) &&
        SUCCEEDED(context.As(&submenus)))
    {
        for (int index = 0; index < GetMenuItemCount(menu); ++index)
        {
            const HMENU submenu = GetSubMenu(menu, index);
            LRESULT result = 0;
            if (submenu != nullptr)
            {
                (void)submenus->HandleMenuMsg2(WM_INITMENUPOPUP, reinterpret_cast<WPARAM>(submenu),
                                               index, &result);
            }
        }
    }
    if (menu != nullptr)
    {
        DestroyMenu(menu);
    }
}

static LRESULT CALLBACK reach_menu_owner_proc(HWND window, UINT message, WPARAM wparam,
                                              LPARAM lparam)
{
    if (message == WM_CLOSE)
    {
        return 0;
    }
    if (message == WM_INITMENUPOPUP && WaitForSingleObject(reach_menu_ready, 0) != WAIT_OBJECT_0)
    {
        SetEvent(reach_menu_ready);
    }
    else if (message == WM_INITMENUPOPUP && reach_menu_new_items_pending &&
             reinterpret_cast<HMENU>(wparam) == reach_menu_new_submenu)
    {
        reach_menu_new_items_pending = false;
        reach_menu_load_new_items(window);
    }
    if (message == WM_INITMENUPOPUP || message == WM_DRAWITEM || message == WM_MEASUREITEM ||
        message == WM_MENUCHAR)
    {
        LRESULT result = 0;
        if (reach_menu_context3 != nullptr &&
            SUCCEEDED(reach_menu_context3->HandleMenuMsg2(message, wparam, lparam, &result)))
        {
            return result;
        }
        if (reach_menu_context2 != nullptr &&
            SUCCEEDED(reach_menu_context2->HandleMenuMsg(message, wparam, lparam)))
        {
            return 0;
        }
    }
    return DefWindowProcW(window, message, wparam, lparam);
}

static HWND reach_menu_create_owner(int32_t x, int32_t y)
{
    WNDCLASSW window_class = {};
    window_class.lpfnWndProc = reach_menu_owner_proc;
    window_class.hInstance = GetModuleHandleW(nullptr);
    window_class.lpszClassName = REACH_MENU_WINDOW_CLASS;
    RegisterClassW(&window_class);
    const HWND owner =
        CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_LAYERED, REACH_MENU_WINDOW_CLASS, L"", WS_POPUP, x,
                        y, 1, 1, nullptr, nullptr, window_class.hInstance, nullptr);
    if (owner != nullptr)
    {
        ShowWindow(owner, SW_SHOWNA);
    }
    return owner;
}

static ComPtr<IContextMenu> reach_menu_paste_context(HWND owner)
{
    ComPtr<IContextMenu> context;
    ComPtr<IShellFolder> parent;
    PIDLIST_ABSOLUTE folder = nullptr;
    PCUITEMID_CHILD child = nullptr;
    if (SUCCEEDED(SHGetKnownFolderIDList(FOLDERID_Desktop, KF_FLAG_DEFAULT, nullptr, &folder)) &&
        SUCCEEDED(SHBindToParent(folder, IID_PPV_ARGS(&parent), &child)))
    {
        (void)parent->GetUIObjectOf(owner, 1, &child, IID_IContextMenu, nullptr,
                                    reinterpret_cast<void **>(context.GetAddressOf()));
    }
    CoTaskMemFree(folder);
    return context;
}

static std::wstring reach_menu_paste_label(HWND owner)
{
    std::wstring label;
    const ComPtr<IContextMenu> context = reach_menu_paste_context(owner);
    const HMENU menu = CreatePopupMenu();
    if (context != nullptr && menu != nullptr &&
        SUCCEEDED(context->QueryContextMenu(menu, 0, REACH_MENU_FIRST_COMMAND,
                                            REACH_MENU_LAST_COMMAND, CMF_NORMAL)))
    {
        for (int index = 0; index < GetMenuItemCount(menu) && label.empty(); ++index)
        {
            wchar_t verb[32] = {};
            wchar_t text[64] = {};
            const UINT command = GetMenuItemID(menu, index);
            if (command >= REACH_MENU_FIRST_COMMAND && command <= REACH_MENU_LAST_COMMAND &&
                (GetMenuState(menu, (UINT)index, MF_BYPOSITION) & (MF_GRAYED | MF_DISABLED)) == 0 &&
                SUCCEEDED(context->GetCommandString(command - REACH_MENU_FIRST_COMMAND, GCS_VERBW,
                                                    nullptr, reinterpret_cast<char *>(verb),
                                                    ARRAYSIZE(verb))) &&
                wcscmp(verb, L"paste") == 0 &&
                GetMenuStringW(menu, (UINT)index, text, ARRAYSIZE(text), MF_BYPOSITION) > 0)
            {
                label = text;
            }
        }
    }
    if (menu != nullptr)
    {
        DestroyMenu(menu);
    }
    return label;
}

static bool reach_menu_clipboard_has_items(void)
{
    return IsClipboardFormatAvailable(CF_HDROP) ||
           IsClipboardFormatAvailable(RegisterClipboardFormatW(CFSTR_SHELLIDLIST)) ||
           IsClipboardFormatAvailable(RegisterClipboardFormatW(CFSTR_FILEDESCRIPTORW));
}

static void reach_menu_add_paste(HWND owner, HMENU menu)
{
    const std::wstring label =
        reach_menu_clipboard_has_items() ? reach_menu_paste_label(owner) : std::wstring();
    if (!label.empty())
    {
        (void)InsertMenuW(menu, 0, MF_BYPOSITION | MF_STRING, REACH_MENU_PASTE_COMMAND,
                          label.c_str());
        (void)InsertMenuW(menu, 1, MF_BYPOSITION | MF_SEPARATOR, 0, nullptr);
    }
}

struct reach_menu_own_item
{
    reach_item_menu_reply reply;
    const wchar_t *label;
};

static HMENU reach_menu_own_submenu(const reach_menu_own_item *items, size_t count,
                                    uint32_t checked)
{
    const HMENU menu = CreatePopupMenu();
    for (size_t index = 0; menu != nullptr && index < count; ++index)
    {
        const UINT command = REACH_MENU_OWN_COMMAND + items[index].reply;
        (void)AppendMenuW(menu, MF_STRING, command, items[index].label);
        if (items[index].reply == checked)
        {
            (void)CheckMenuRadioItem(menu, command, command, command, MF_BYCOMMAND);
        }
    }
    return menu;
}

static void reach_menu_add_own_items(HMENU menu, const reach_item_menu_header &header)
{
    static const reach_menu_own_item sizes[] = {
        {REACH_ITEM_MENU_REPLY_ICONS_LARGE, L"&Large icons"},
        {REACH_ITEM_MENU_REPLY_ICONS_MEDIUM, L"&Medium icons"},
        {REACH_ITEM_MENU_REPLY_ICONS_SMALL, L"&Small icons"}};
    static const reach_menu_own_item orders[] = {{REACH_ITEM_MENU_REPLY_SORT_NAME, L"&Name"},
                                                 {REACH_ITEM_MENU_REPLY_SORT_TYPE, L"&Type"},
                                                 {REACH_ITEM_MENU_REPLY_SORT_SIZE, L"&Size"},
                                                 {REACH_ITEM_MENU_REPLY_SORT_DATE, L"&Date"}};
    UINT at = 0;
    const HMENU view = reach_menu_own_submenu(sizes, ARRAYSIZE(sizes), header.checked);
    const HMENU sort = reach_menu_own_submenu(orders, ARRAYSIZE(orders), 0);
    (void)InsertMenuW(menu, at++, MF_BYPOSITION | MF_POPUP, reinterpret_cast<UINT_PTR>(view),
                      L"&View");
    (void)InsertMenuW(menu, at++, MF_BYPOSITION | MF_POPUP, reinterpret_cast<UINT_PTR>(sort),
                      L"S&ort by");
    (void)InsertMenuW(menu, at++, MF_BYPOSITION | MF_STRING,
                      REACH_MENU_OWN_COMMAND + REACH_ITEM_MENU_REPLY_REFRESH, L"R&efresh");
    if (header.can_undo)
    {
        (void)InsertMenuW(menu, at++, MF_BYPOSITION | MF_STRING,
                          REACH_MENU_OWN_COMMAND + REACH_ITEM_MENU_REPLY_UNDO, L"&Undo\tCtrl+Z");
    }
    (void)InsertMenuW(menu, at, MF_BYPOSITION | MF_SEPARATOR, 0, nullptr);
}

static void reach_menu_note_new_submenu(HMENU menu)
{
    reach_menu_new_submenu = nullptr;
    for (int index = 0; index < GetMenuItemCount(menu); ++index)
    {
        const HMENU submenu = GetSubMenu(menu, index);
        if (submenu != nullptr)
        {
            reach_menu_new_submenu = submenu;
            return;
        }
    }
}

static UINT reach_menu_choose(HWND owner, HMENU menu, IContextMenu *context,
                              const reach_item_menu_header &header,
                              const std::vector<reach_item_menu_entry> &entries)
{
    UINT command = 0;
    const bool background = entries.empty();
    const bool renames = entries.size() == 1 && !entries[0].recycle_bin;
    const HRESULT result =
        context->QueryContextMenu(menu, 0, REACH_MENU_FIRST_COMMAND, REACH_MENU_LAST_COMMAND,
                                  renames ? CMF_CANRENAME : CMF_NORMAL);
    if (FAILED(result) || GetMenuItemCount(menu) <= 0)
    {
        reach_menu_log("the menu could not be filled", result);
    }
    else
    {
        if (background)
        {
            reach_menu_note_new_submenu(menu);
            reach_menu_add_paste(owner, menu);
            reach_menu_add_own_items(menu, header);
            reach_menu_new_items_pending = true;
        }
        (void)context->QueryInterface(IID_PPV_ARGS(&reach_menu_context2));
        (void)context->QueryInterface(IID_PPV_ARGS(&reach_menu_context3));
        if (!SetForegroundWindow(owner) &&
            !reach_window_take_foreground_any_thread(owner, REACH_WINDOW_FOCUS_KEYBOARD))
        {
            reach_log_info("the menu opened without the foreground");
        }
        command = (UINT)TrackPopupMenuEx(menu, TPM_RETURNCMD | TPM_RIGHTBUTTON, header.x, header.y,
                                         owner, nullptr);
        reach_menu_context2.Reset();
        reach_menu_context3.Reset();
    }
    return command;
}

static bool reach_menu_run(HWND owner, IContextMenu *context, UINT command,
                           const reach_item_menu_header &header, const std::wstring &directory)
{
    CMINVOKECOMMANDINFOEX info = {};
    info.cbSize = sizeof(info);
    info.fMask = CMIC_MASK_UNICODE | CMIC_MASK_NOASYNC | CMIC_MASK_PTINVOKE;
    info.hwnd = owner;
    info.lpVerb = MAKEINTRESOURCEA(command - REACH_MENU_FIRST_COMMAND);
    info.lpVerbW = MAKEINTRESOURCEW(command - REACH_MENU_FIRST_COMMAND);
    info.lpDirectoryW = directory.empty() ? nullptr : directory.c_str();
    info.nShow = SW_SHOWNORMAL;
    info.ptInvoke = {header.x, header.y};
    const HRESULT result = context->InvokeCommand(reinterpret_cast<CMINVOKECOMMANDINFO *>(&info));
    if (FAILED(result) && result != HRESULT_FROM_WIN32(ERROR_CANCELLED))
    {
        reach_menu_log("the command failed", result);
        return false;
    }
    return true;
}

static HRESULT reach_menu_run_verb(HWND owner, IContextMenu *context, const char *verb,
                                   const wchar_t *wide_verb, DWORD flags = 0)
{
    CMINVOKECOMMANDINFOEX info = {};
    info.cbSize = sizeof(info);
    info.fMask = CMIC_MASK_UNICODE | CMIC_MASK_NOASYNC | flags;
    info.hwnd = owner;
    info.lpVerb = verb;
    info.lpVerbW = wide_verb;
    info.nShow = SW_SHOWNORMAL;
    return context->InvokeCommand(reinterpret_cast<CMINVOKECOMMANDINFO *>(&info));
}

static bool reach_menu_wait_for_clipboard(ULONGLONG deadline)
{
    const ULONGLONG retry_at = GetTickCount64() + REACH_MENU_CLIPBOARD_RETRY_MS;
    for (ULONGLONG now = GetTickCount64(); now < retry_at; now = GetTickCount64())
    {
        (void)MsgWaitForMultipleObjectsEx(0, nullptr, (DWORD)(retry_at - now), QS_ALLINPUT,
                                          MWMO_INPUTAVAILABLE);
        MSG message = {};
        while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE))
        {
            TranslateMessage(&message);
            DispatchMessageW(&message);
        }
    }
    return GetTickCount64() < deadline;
}

static HRESULT reach_menu_flush_clipboard(ULONGLONG deadline)
{
    HRESULT result = OleFlushClipboard();
    while (result == CLIPBRD_E_CANT_OPEN && reach_menu_wait_for_clipboard(deadline))
    {
        result = OleFlushClipboard();
    }
    return result;
}

static BOOL CALLBACK reach_menu_find_window(HWND window, LPARAM param)
{
    DWORD process_id = 0;
    wchar_t name[32] = {};
    GetWindowThreadProcessId(window, &process_id);
    if (process_id != GetCurrentProcessId() || !IsWindowVisible(window) ||
        (GetClassNameW(window, name, ARRAYSIZE(name)) > 0 &&
         wcscmp(name, REACH_MENU_WINDOW_CLASS) == 0))
    {
        return TRUE;
    }
    *reinterpret_cast<bool *>(param) = true;
    return FALSE;
}

static bool reach_menu_has_window(void)
{
    bool found = false;
    EnumWindows(reach_menu_find_window, reinterpret_cast<LPARAM>(&found));
    return found;
}

static void CALLBACK reach_menu_on_window_event(HWINEVENTHOOK, DWORD, HWND, LONG, LONG, DWORD,
                                                DWORD)
{
    (void)PostThreadMessageW(GetCurrentThreadId(), WM_NULL, 0, 0);
}

static void reach_menu_return_foreground(HWND owner)
{
    if (GetForegroundWindow() == owner)
    {
        (void)SetForegroundWindow(GetShellWindow());
    }
}

static std::wstring reach_menu_verb(IContextMenu *context, UINT command)
{
    wchar_t verb[64] = {};
    const HRESULT result =
        context->GetCommandString(command - REACH_MENU_FIRST_COMMAND, GCS_VERBW, nullptr,
                                  reinterpret_cast<LPSTR>(verb), ARRAYSIZE(verb));
    return SUCCEEDED(result) ? verb : L"";
}

static bool reach_menu_is_clipboard_verb(const std::wstring &verb)
{
    return verb == L"copy" || verb == L"cut" || verb == L"paste";
}

static bool reach_menu_creates_file(const std::wstring &verb)
{
    return verb == L"NewFolder" || (verb.size() > 1 && verb[0] == L'.' && verb != L".lnk");
}

static reach_item_menu_reply
reach_menu_reply_for_verb(const std::wstring &verb,
                          const std::vector<reach_item_menu_entry> &entries, bool shift)
{
    const bool files = !entries.empty() && std::none_of(entries.begin(), entries.end(),
                                                        [](const reach_item_menu_entry &entry)
                                                        { return entry.recycle_bin != 0; });
    if (files && verb == L"rename")
    {
        return REACH_ITEM_MENU_REPLY_RENAME;
    }
    if (files && verb == L"delete")
    {
        return shift ? REACH_ITEM_MENU_REPLY_DELETE_PERMANENTLY : REACH_ITEM_MENU_REPLY_DELETE;
    }
    return REACH_ITEM_MENU_REPLY_NONE;
}

static void reach_menu_wait_for_command(HWND owner, const reach_menu_reference &reference,
                                        LONG own_holders, ULONGLONG focus_return_ms,
                                        ULONGLONG settle_ms = REACH_MENU_SETTLE_MS)
{
    const HWINEVENTHOOK hook = SetWinEventHook(EVENT_OBJECT_DESTROY, EVENT_OBJECT_HIDE, nullptr,
                                               reach_menu_on_window_event, GetCurrentProcessId(), 0,
                                               WINEVENT_OUTOFCONTEXT);
    const ULONGLONG started = GetTickCount64();
    ULONGLONG idle_since = GetTickCount64();
    bool was_busy = false;
    for (;;)
    {
        MSG message = {};
        while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE))
        {
            TranslateMessage(&message);
            DispatchMessageW(&message);
        }
        const ULONGLONG now = GetTickCount64();
        const ULONGLONG spent = now - started;
        if (spent >= REACH_MENU_MAX_WAIT_MS)
        {
            break;
        }
        const LONG holders = reference.holders;
        own_holders = std::min(own_holders, holders);
        const bool busy = holders > own_holders || reach_menu_has_window();
        idle_since = busy || was_busy ? now : idle_since;
        was_busy = busy;
        if (now - idle_since >= settle_ms)
        {
            break;
        }
        const bool focus_is_due = now - idle_since >= focus_return_ms;
        if (!busy && focus_is_due)
        {
            reach_menu_return_foreground(owner);
        }
        const ULONGLONG deadline = focus_is_due ? settle_ms : focus_return_ms;
        const ULONGLONG remaining = REACH_MENU_MAX_WAIT_MS - spent;
        const DWORD wait =
            busy ? (DWORD)remaining : (DWORD)std::min(remaining, deadline - (now - idle_since));
        (void)MsgWaitForMultipleObjectsEx(0, nullptr, wait, QS_ALLINPUT, MWMO_INPUTAVAILABLE);
    }
    if (hook != nullptr)
    {
        UnhookWinEvent(hook);
    }
}

static std::wstring reach_menu_directory(const std::vector<reach_item_menu_entry> &entries)
{
    for (const reach_item_menu_entry &entry : entries)
    {
        wchar_t folder[REACH_ITEM_MENU_PATH_CAPACITY] = {};
        if (!entry.recycle_bin && wcscpy_s(folder, reach_menu_path(entry)) == 0 &&
            PathRemoveFileSpecW(folder))
        {
            return folder;
        }
    }
    PWSTR desktop = nullptr;
    std::wstring directory;
    if (entries.empty() &&
        SUCCEEDED(SHGetKnownFolderPath(FOLDERID_Desktop, KF_FLAG_DEFAULT, nullptr, &desktop)))
    {
        directory = desktop;
    }
    CoTaskMemFree(desktop);
    return directory;
}

static bool reach_menu_paste(HWND owner, const reach_menu_reference &reference)
{
    const ComPtr<IContextMenu> context = reach_menu_paste_context(owner);
    if (context == nullptr)
    {
        reach_log_error("the desktop folder cannot be pasted into");
        return false;
    }
    const ULONGLONG deadline = GetTickCount64() + REACH_MENU_CLIPBOARD_WAIT_MS;
    while (!OpenClipboard(owner))
    {
        if (!reach_menu_wait_for_clipboard(deadline))
        {
            reach_log_error("paste failed: the clipboard stayed busy");
            return false;
        }
    }
    CloseClipboard();
    const LONG own_holders = reference.holders;
    SetEvent(reach_menu_ready);
    HRESULT result = reach_menu_run_verb(owner, context.Get(), "paste", L"paste");
    while (result == CLIPBRD_E_CANT_OPEN && reach_menu_wait_for_clipboard(deadline))
    {
        result = reach_menu_run_verb(owner, context.Get(), "paste", L"paste");
    }
    if (FAILED(result) && result != HRESULT_FROM_WIN32(ERROR_CANCELLED))
    {
        reach_menu_log("paste failed", result);
        return false;
    }
    reach_menu_wait_for_command(owner, reference, own_holders, REACH_MENU_FOCUS_RETURN_MS);
    reach_menu_reply = REACH_ITEM_MENU_REPLY_CHANGED;
    return true;
}

static bool reach_menu_put_on_clipboard(HWND owner, IContextMenu *context, const char *verb,
                                        const wchar_t *wide_verb)
{
    const ULONGLONG deadline = GetTickCount64() + REACH_MENU_CLIPBOARD_WAIT_MS;
    HRESULT result = reach_menu_run_verb(owner, context, verb, wide_verb);
    while (result == CLIPBRD_E_CANT_OPEN && reach_menu_wait_for_clipboard(deadline))
    {
        result = reach_menu_run_verb(owner, context, verb, wide_verb);
    }
    if (SUCCEEDED(result))
    {
        result = reach_menu_flush_clipboard(deadline);
    }
    if (FAILED(result))
    {
        reach_menu_log("the items could not be copied", result);
        return false;
    }
    SetEvent(reach_menu_ready);
    return true;
}

static bool reach_menu_set_clipboard_text(const std::wstring &text)
{
    const size_t size = (text.size() + 1) * sizeof(wchar_t);
    const HGLOBAL memory = GlobalAlloc(GMEM_MOVEABLE, size);
    void *destination = memory != nullptr ? GlobalLock(memory) : nullptr;
    if (destination != nullptr)
    {
        CopyMemory(destination, text.c_str(), size);
        GlobalUnlock(memory);
        if (EmptyClipboard() && SetClipboardData(CF_UNICODETEXT, memory) != nullptr)
        {
            return true;
        }
    }
    GlobalFree(memory);
    return false;
}

static bool reach_menu_copy_paths(HWND owner, const std::vector<reach_item_menu_entry> &entries)
{
    if (entries.empty())
    {
        return false;
    }
    std::wstring text;
    for (const reach_item_menu_entry &entry : entries)
    {
        text += (text.empty() ? L"\"" : L"\r\n\"") + std::wstring(reach_menu_path(entry)) + L"\"";
    }
    const ULONGLONG deadline = GetTickCount64() + REACH_MENU_CLIPBOARD_WAIT_MS;
    while (!OpenClipboard(owner))
    {
        if (!reach_menu_wait_for_clipboard(deadline))
        {
            reach_log_error("the paths could not be copied: the clipboard stayed busy");
            return false;
        }
    }
    const bool copied = reach_menu_set_clipboard_text(text);
    CloseClipboard();
    if (copied)
    {
        SetEvent(reach_menu_ready);
    }
    return copied;
}

static bool reach_menu_launch(HWND owner, IContextMenu *context,
                              const reach_item_menu_header &header,
                              const std::vector<reach_item_menu_entry> &entries,
                              const reach_menu_reference &reference)
{
    const HMENU menu = CreatePopupMenu();
    UINT command = (UINT)-1;
    if (menu != nullptr &&
        SUCCEEDED(context->QueryContextMenu(menu, 0, REACH_MENU_FIRST_COMMAND,
                                            REACH_MENU_LAST_COMMAND, CMF_DEFAULTONLY)))
    {
        command = GetMenuDefaultItem(menu, FALSE, 0);
    }
    bool launched = false;
    if (command != (UINT)-1)
    {
        const LONG own_holders = reference.holders;
        launched = reach_menu_run(owner, context, command, header, reach_menu_directory(entries));
        if (launched)
        {
            SetEvent(reach_menu_ready);
            reach_menu_wait_for_command(owner, reference, own_holders, REACH_MENU_SETTLE_MS);
        }
    }
    if (menu != nullptr)
    {
        DestroyMenu(menu);
    }
    return launched;
}

template <typename type>
static ComPtr<type> reach_menu_items_as(HWND owner,
                                        const std::vector<reach_item_menu_entry> &entries)
{
    ComPtr<IShellFolder> desktop;
    ComPtr<type> object;
    HRESULT result = SHGetDesktopFolder(&desktop);
    if (SUCCEEDED(result))
    {
        const std::vector<LPITEMIDLIST> items = reach_menu_items(desktop.Get(), entries);
        result =
            items.empty()
                ? HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND)
                : desktop->GetUIObjectOf(owner, (UINT)items.size(),
                                         const_cast<LPCITEMIDLIST *>(items.data()), __uuidof(type),
                                         nullptr, reinterpret_cast<void **>(object.GetAddressOf()));
        for (LPITEMIDLIST item : items)
        {
            CoTaskMemFree(item);
        }
    }
    if (FAILED(result))
    {
        reach_menu_log("the items could not be used", result);
        object.Reset();
    }
    return object;
}

static bool reach_menu_create_empty_file(const wchar_t *path)
{
    const HANDLE file =
        CreateFileW(path, GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE)
    {
        return false;
    }
    CloseHandle(file);
    return true;
}

static bool reach_menu_create_new(bool folder)
{
    const auto *name = reinterpret_cast<const wchar_t *>(folder ? REACH_ITEM_MENU_NEW_FOLDER_NAME
                                                                : REACH_ITEM_MENU_NEW_FILE_NAME);
    const wchar_t *extension = folder ? L"" : L".txt";
    PWSTR desktop = nullptr;
    HRESULT result = SHGetKnownFolderPath(FOLDERID_Desktop, KF_FLAG_DEFAULT, nullptr, &desktop);
    const std::wstring base =
        SUCCEEDED(result) ? std::wstring(desktop) + L"\\" + name : std::wstring();
    CoTaskMemFree(desktop);
    std::wstring path = base + extension;
    bool created = false;
    for (int number = 2; number <= 99999 && SUCCEEDED(result) && !created; ++number)
    {
        if (path.size() < REACH_ITEM_MENU_PATH_CAPACITY)
        {
            created = folder ? CreateDirectoryW(path.c_str(), nullptr) != FALSE
                             : reach_menu_create_empty_file(path.c_str());
        }
        if (!created)
        {
            if (path.size() >= REACH_ITEM_MENU_PATH_CAPACITY)
            {
                result = HRESULT_FROM_WIN32(ERROR_BAD_PATHNAME);
                break;
            }
            const DWORD error = GetLastError();
            if (error != ERROR_ALREADY_EXISTS && error != ERROR_FILE_EXISTS)
            {
                result = HRESULT_FROM_WIN32(error);
            }
            path = base + L" (" + std::to_wstring(number) + L")" + extension;
        }
    }
    if (!created && SUCCEEDED(result))
    {
        result = HRESULT_FROM_WIN32(ERROR_ALREADY_EXISTS);
    }
    if (FAILED(result))
    {
        reach_menu_log("the new item could not be created", result);
        return false;
    }
    SHChangeNotify(folder ? SHCNE_MKDIR : SHCNE_CREATE, SHCNF_PATHW, path.c_str(), nullptr);
    reach_menu_reply = REACH_ITEM_MENU_REPLY_CHANGED;
    SetEvent(reach_menu_ready);
    return true;
}

static bool reach_menu_run_and_wait(HWND owner, IContextMenu *context, const char *verb,
                                    const wchar_t *wide_verb, const reach_menu_reference &reference)
{
    const LONG own_holders = reference.holders;
    const bool modal = lstrcmpiA(verb, "properties") == 0;
    if (modal)
    {
        SetEvent(reach_menu_ready);
    }
    const HRESULT result = reach_menu_run_verb(owner, context, verb, wide_verb);
    if (FAILED(result) && result != HRESULT_FROM_WIN32(ERROR_CANCELLED))
    {
        reach_menu_log("the command failed", result);
        return false;
    }
    if (!modal)
    {
        SetEvent(reach_menu_ready);
    }
    reach_menu_wait_for_command(owner, reference, own_holders, REACH_MENU_SETTLE_MS);
    return true;
}

static bool reach_menu_execute(HWND owner, const std::vector<reach_item_menu_entry> &entries,
                               const wchar_t *verb, const reach_menu_reference &reference)
{
    const LONG own_holders = reference.holders;
    const std::wstring directory = reach_menu_directory(entries);
    SHELLEXECUTEINFOW info = {};
    info.cbSize = sizeof(info);
    info.fMask = SEE_MASK_NOASYNC;
    info.hwnd = owner;
    info.lpVerb = verb;
    info.lpFile = reach_menu_path(entries[0]);
    info.lpDirectory = directory.c_str();
    info.nShow = SW_SHOWNORMAL;
    const bool modal = lstrcmpiW(verb, L"runas") == 0 || lstrcmpiW(verb, L"print") == 0;
    if (modal)
    {
        SetEvent(reach_menu_ready);
    }
    if (!ShellExecuteExW(&info) && GetLastError() != ERROR_CANCELLED)
    {
        reach_menu_log("the command failed", HRESULT_FROM_WIN32(GetLastError()));
        return false;
    }
    if (!modal)
    {
        SetEvent(reach_menu_ready);
    }
    reach_menu_wait_for_command(owner, reference, own_holders, REACH_MENU_SETTLE_MS);
    return true;
}

static bool reach_menu_open_location(const reach_item_menu_entry &entry)
{
    ComPtr<IShellItem2> shortcut;
    PWSTR path = nullptr;
    PIDLIST_ABSOLUTE target = nullptr;
    HRESULT result =
        SHCreateItemFromParsingName(reach_menu_path(entry), nullptr, IID_PPV_ARGS(&shortcut));
    if (SUCCEEDED(result))
    {
        result = shortcut->GetString(PKEY_Link_TargetParsingPath, &path);
    }
    if (SUCCEEDED(result))
    {
        result = SHParseDisplayName(path, nullptr, &target, 0, nullptr);
    }
    if (SUCCEEDED(result))
    {
        result = SHOpenFolderAndSelectItems(target, 0, nullptr, 0);
    }
    CoTaskMemFree(target);
    CoTaskMemFree(path);
    if (FAILED(result))
    {
        reach_menu_log("the file location could not be opened", result);
        return false;
    }
    SetEvent(reach_menu_ready);
    return true;
}

static std::wstring reach_menu_quote_argument(const wchar_t *value)
{
    std::wstring quoted = L"\"";
    size_t backslashes = 0;
    for (const wchar_t *cursor = value; cursor != nullptr && *cursor != L'\0'; ++cursor)
    {
        if (*cursor == L'\\')
        {
            ++backslashes;
        }
        else if (*cursor == L'"')
        {
            quoted.append(backslashes * 2u + 1u, L'\\');
            quoted.push_back(L'"');
            backslashes = 0;
        }
        else
        {
            quoted.append(backslashes, L'\\');
            quoted.push_back(*cursor);
            backslashes = 0;
        }
    }
    quoted.append(backslashes * 2u, L'\\');
    quoted.push_back(L'"');
    return quoted;
}

static bool reach_menu_set_wallpaper(const reach_item_menu_entry &entry)
{
    wchar_t program[MAX_PATH] = {};
    const DWORD length = GetModuleFileNameW(nullptr, program, MAX_PATH);
    if (length == 0 || length >= MAX_PATH || !PathRemoveFileSpecW(program) ||
        !PathAppendW(program, L"reach.exe"))
    {
        return false;
    }
    std::wstring command = reach_menu_quote_argument(program) + L" --wallpaper " +
                           reach_menu_quote_argument(reach_menu_path(entry));
    STARTUPINFOW startup = {};
    startup.cb = sizeof(startup);
    PROCESS_INFORMATION process = {};
    if (!CreateProcessW(program, command.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr,
                        &startup, &process))
    {
        reach_menu_log("the wallpaper could not be set", HRESULT_FROM_WIN32(GetLastError()));
        return false;
    }
    (void)AllowSetForegroundWindow(process.dwProcessId);
    CloseHandle(process.hThread);
    CloseHandle(process.hProcess);
    SetEvent(reach_menu_ready);
    return true;
}

static bool reach_menu_compress(HWND owner, const std::vector<reach_item_menu_entry> &entries,
                                const reach_menu_reference &reference)
{
    static const CLSID zip_target = {
        0x888dca60, 0xfc0a, 0x11cf, {0x8f, 0x0f, 0x00, 0xc0, 0x4f, 0xd7, 0xd0, 0x62}};
    const LONG own_holders = reference.holders;
    const ComPtr<IDataObject> data = reach_menu_items_as<IDataObject>(owner, entries);
    if (data == nullptr)
    {
        return false;
    }
    ComPtr<IDropTarget> target;
    HRESULT result =
        CoCreateInstance(zip_target, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&target));
    if (SUCCEEDED(result))
    {
        DWORD effect = DROPEFFECT_COPY;
        result = target->DragEnter(data.Get(), MK_LBUTTON, {}, &effect);
        if (SUCCEEDED(result))
        {
            effect = DROPEFFECT_COPY;
            SetEvent(reach_menu_ready);
            result = target->Drop(data.Get(), MK_LBUTTON, {}, &effect);
        }
    }
    if (FAILED(result))
    {
        reach_menu_log("the items could not be compressed", result);
        return false;
    }
    reach_menu_reply = REACH_ITEM_MENU_REPLY_CHANGED;
    reach_menu_wait_for_command(owner, reference, own_holders, REACH_MENU_SETTLE_MS);
    return true;
}

static HRESULT reach_menu_rename_as_administrator(HWND owner, const wchar_t *from,
                                                  const wchar_t *to)
{
    PIDLIST_ABSOLUTE item = nullptr;
    PCUITEMID_CHILD child = nullptr;
    ComPtr<IShellFolder> parent;
    HRESULT result = SHParseDisplayName(from, nullptr, &item, 0, nullptr);
    if (SUCCEEDED(result))
    {
        result = SHBindToParent(item, IID_PPV_ARGS(&parent), &child);
    }
    if (SUCCEEDED(result))
    {
        result = parent->SetNameOf(owner, child, PathFindFileNameW(to),
                                   SHGDN_INFOLDER | SHGDN_FORPARSING, nullptr);
    }
    CoTaskMemFree(item);
    return result;
}

static bool reach_menu_rename_one(HWND owner, const wchar_t *from, const wchar_t *to)
{
    if (MoveFileExW(from, to, MOVEFILE_COPY_ALLOWED))
    {
        const bool folder = PathIsDirectoryW(to) != FALSE;
        SHChangeNotify(folder ? SHCNE_RENAMEFOLDER : SHCNE_RENAMEITEM, SHCNF_PATHW, from, to);
        return true;
    }
    const DWORD error = GetLastError();
    HRESULT result = HRESULT_FROM_WIN32(error);
    if (error == ERROR_ACCESS_DENIED && !PathFileExistsW(to))
    {
        result = reach_menu_rename_as_administrator(owner, from, to);
    }
    if (FAILED(result))
    {
        reach_menu_log("rename failed", result);
    }
    return SUCCEEDED(result);
}

static bool reach_menu_rename(HWND owner, const reach_item_menu_header &header,
                              const std::vector<reach_item_menu_entry> &entries)
{
    bool renamed = !entries.empty() && entries.size() % 2 == 0;
    SetEvent(reach_menu_ready);
    for (size_t index = 0; index + 1 < entries.size(); index += 2)
    {
        renamed = reach_menu_rename_one(owner, reach_menu_path(entries[index]),
                                        reach_menu_path(entries[index + 1])) &&
                  renamed;
    }
    if (renamed && header.can_undo)
    {
        reach_menu_reply = REACH_ITEM_MENU_REPLY_RENAMED;
    }
    return renamed;
}

static std::wstring reach_menu_target(const reach_item_menu_entry &entry)
{
    const wchar_t *path = reach_menu_path(entry);
    PWSTR desktop = nullptr;
    std::wstring target = path;
    if (PathIsRelativeW(path) &&
        SUCCEEDED(SHGetKnownFolderPath(FOLDERID_Desktop, KF_FLAG_DEFAULT, nullptr, &desktop)))
    {
        target = std::wstring(desktop) + L"\\" + path;
    }
    CoTaskMemFree(desktop);
    return target;
}

static bool reach_menu_move_quietly(const std::vector<reach_item_menu_entry> &entries)
{
    size_t moved = 0;
    while (moved + 1 < entries.size() &&
           MoveFileExW(reach_menu_path(entries[moved]),
                       reach_menu_target(entries[moved + 1]).c_str(), 0))
    {
        moved += 2;
    }
    const bool all = moved == entries.size();
    for (size_t index = 0; index < moved; index += 2)
    {
        const wchar_t *from = reach_menu_path(entries[index]);
        const std::wstring to = reach_menu_target(entries[index + 1]);
        if (all)
        {
            SHChangeNotify(PathIsDirectoryW(to.c_str()) ? SHCNE_RENAMEFOLDER : SHCNE_RENAMEITEM,
                           SHCNF_PATHW, from, to.c_str());
        }
        else if (!MoveFileExW(to.c_str(), from, 0))
        {
            reach_log_error("a file could not be moved back");
        }
    }
    return all;
}

static bool reach_menu_stays_on_desktop(const reach_item_menu_entry &from,
                                        const reach_item_menu_entry &to)
{
    PWSTR shared = nullptr;
    const std::wstring path = reach_menu_path(from);
    const std::wstring folder = path.substr(0, path.rfind(L'\\'));
    const bool on_shared_desktop =
        PathIsRelativeW(reach_menu_path(to)) &&
        SUCCEEDED(
            SHGetKnownFolderPath(FOLDERID_PublicDesktop, KF_FLAG_DEFAULT, nullptr, &shared)) &&
        lstrcmpiW(folder.c_str(), shared) == 0;
    CoTaskMemFree(shared);
    return on_shared_desktop || lstrcmpiW(path.c_str(), reach_menu_target(to).c_str()) == 0;
}

static HRESULT reach_menu_transfer_with_windows(HWND owner,
                                                const std::vector<reach_item_menu_entry> &entries,
                                                bool copy)
{
    ComPtr<IFileOperation> operation;
    HRESULT result = CoCreateInstance(CLSID_FileOperation, nullptr, CLSCTX_INPROC_SERVER,
                                      IID_PPV_ARGS(&operation));
    bool same_place = false;
    for (size_t index = 0; index + 1 < entries.size(); index += 2)
    {
        same_place |= reach_menu_stays_on_desktop(entries[index], entries[index + 1]);
    }
    if (SUCCEEDED(result))
    {
        (void)operation->SetOwnerWindow(owner);
        result = operation->SetOperationFlags(FOF_ALLOWUNDO | FOF_NOCONFIRMMKDIR |
                                              (copy && same_place ? FOF_RENAMEONCOLLISION : 0));
    }
    for (size_t index = 0; SUCCEEDED(result) && index + 1 < entries.size(); index += 2)
    {
        const std::wstring to = reach_menu_target(entries[index + 1]);
        const std::wstring folder = to.substr(0, PathFindFileNameW(to.c_str()) - to.c_str());
        ComPtr<IShellItem> item;
        ComPtr<IShellItem> parent;
        result = SHCreateItemFromParsingName(reach_menu_path(entries[index]), nullptr,
                                             IID_PPV_ARGS(&item));
        if (SUCCEEDED(result))
        {
            result = SHCreateItemFromParsingName(folder.c_str(), nullptr, IID_PPV_ARGS(&parent));
        }
        if (SUCCEEDED(result))
        {
            const wchar_t *name = PathFindFileNameW(reach_menu_path(entries[index + 1]));
            const wchar_t *target_name = *name == L'\0' ? nullptr : name;
            result = copy ? operation->CopyItem(item.Get(), parent.Get(), target_name, nullptr)
                          : operation->MoveItem(item.Get(), parent.Get(), target_name, nullptr);
        }
    }
    if (FAILED(result))
    {
        return result;
    }
    return operation->PerformOperations();
}

static bool reach_menu_transfer(HWND owner, const reach_item_menu_header &header,
                                const std::vector<reach_item_menu_entry> &entries,
                                const reach_menu_reference &reference)
{
    if (entries.empty() || entries.size() % 2 != 0)
    {
        return false;
    }
    const bool copy = header.action == REACH_ITEM_MENU_ACTION_COPY_ITEMS;
    std::vector<reach_item_menu_entry> pairs;
    for (size_t index = 0; index + 1 < entries.size(); index += 2)
    {
        if (copy || lstrcmpiW(reach_menu_path(entries[index]),
                              reach_menu_target(entries[index + 1]).c_str()) != 0)
        {
            pairs.insert(pairs.end(), {entries[index], entries[index + 1]});
        }
    }
    SetEvent(reach_menu_ready);
    if (pairs.empty())
    {
        return true;
    }
    if (header.can_undo)
    {
        reach_menu_reply = reach_menu_move_quietly(pairs) ? REACH_ITEM_MENU_REPLY_RENAMED
                                                          : REACH_ITEM_MENU_REPLY_MOVE_WITH_WINDOWS;
        return true;
    }
    const LONG own_holders = reference.holders;
    const HRESULT result = reach_menu_transfer_with_windows(owner, pairs, copy);
    if (FAILED(result) && result != HRESULT_FROM_WIN32(ERROR_CANCELLED))
    {
        reach_menu_log("the files could not be moved or copied", result);
        return false;
    }
    reach_menu_wait_for_command(owner, reference, own_holders, REACH_MENU_FOCUS_RETURN_MS);
    reach_menu_reply = REACH_ITEM_MENU_REPLY_CHANGED;
    return true;
}

struct reach_menu_deleted_item
{
    LPITEMIDLIST item;
    std::wstring path;
    std::wstring path_with_extension;
    double deleted_at;
};

static bool reach_menu_read_deleted(IShellFolder2 *bin, LPITEMIDLIST item,
                                    reach_menu_deleted_item *out)
{
    STRRET name = {};
    PWSTR path = nullptr;
    VARIANT deleted = {};
    const PROPERTYKEY deleted_key = {PSGUID_DISPLACED, PID_DISPLACED_DATE};
    const bool read = SUCCEEDED(bin->GetDisplayNameOf(item, SHGDN_NORMAL, &name)) &&
                      SUCCEEDED(StrRetToStrW(&name, item, &path)) &&
                      SUCCEEDED(bin->GetDetailsEx(item, &deleted_key, &deleted)) &&
                      deleted.vt == VT_DATE;
    if (read)
    {
        const std::wstring stored = reach_menu_parsing_name(bin, item);
        out->item = item;
        out->path = path;
        out->path_with_extension = out->path + PathFindExtensionW(stored.c_str());
        out->deleted_at = deleted.date;
    }
    CoTaskMemFree(path);
    VariantClear(&deleted);
    return read;
}

static std::vector<reach_menu_deleted_item> reach_menu_list_deleted(IShellFolder2 *bin,
                                                                    int64_t deleted_after)
{
    const double earliest =
        (double)(deleted_after - 2) / REACH_MENU_SECONDS_PER_DAY + REACH_MENU_UNIX_EPOCH_DAYS;
    std::vector<reach_menu_deleted_item> deleted;
    ComPtr<IEnumIDList> list;
    if (bin->EnumObjects(nullptr, SHCONTF_FOLDERS | SHCONTF_NONFOLDERS | SHCONTF_INCLUDEHIDDEN,
                         &list) != S_OK)
    {
        return deleted;
    }
    LPITEMIDLIST item = nullptr;
    while (list->Next(1, &item, nullptr) == S_OK)
    {
        reach_menu_deleted_item entry = {};
        if (reach_menu_read_deleted(bin, item, &entry) && entry.deleted_at >= earliest)
        {
            deleted.push_back(std::move(entry));
        }
        else
        {
            CoTaskMemFree(item);
        }
    }
    std::stable_sort(deleted.begin(), deleted.end(),
                     [](const reach_menu_deleted_item &a, const reach_menu_deleted_item &b)
                     { return a.deleted_at < b.deleted_at; });
    return deleted;
}

static size_t reach_menu_count_existing(const std::vector<reach_item_menu_entry> &entries)
{
    return (size_t)std::count_if(entries.begin(), entries.end(),
                                 [](const reach_item_menu_entry &entry)
                                 { return reach_menu_exists(reach_menu_path(entry)); });
}

static std::vector<LPITEMIDLIST>
reach_menu_deleted_matches(const std::vector<reach_menu_deleted_item> &deleted, const wchar_t *path)
{
    std::vector<LPITEMIDLIST> matches;
    for (const reach_menu_deleted_item &entry : deleted)
    {
        for (const auto name :
             {&reach_menu_deleted_item::path_with_extension, &reach_menu_deleted_item::path})
        {
            if (CompareStringOrdinal((entry.*name).c_str(), -1, path, -1, TRUE) == CSTR_EQUAL &&
                std::find(matches.begin(), matches.end(), entry.item) == matches.end())
            {
                matches.push_back(entry.item);
            }
        }
    }
    return matches;
}

static bool reach_menu_restore(HWND owner, const reach_item_menu_header &header,
                               const std::vector<reach_item_menu_entry> &entries,
                               const reach_menu_reference &reference)
{
    ComPtr<IShellFolder2> bin;
    ComPtr<IContextMenu> context;
    PIDLIST_ABSOLUTE folder = nullptr;
    if (FAILED(
            SHGetKnownFolderIDList(FOLDERID_RecycleBinFolder, KF_FLAG_DEFAULT, nullptr, &folder)) ||
        FAILED(SHBindToObject(nullptr, folder, nullptr, IID_PPV_ARGS(&bin))))
    {
        CoTaskMemFree(folder);
        reach_log_error("restore failed: the recycle bin could not be read");
        return false;
    }
    CoTaskMemFree(folder);
    const auto deleted = reach_menu_list_deleted(bin.Get(), header.deleted_after);
    std::vector<LPCITEMIDLIST> items;
    bool unique = !entries.empty();
    for (const reach_item_menu_entry &entry : entries)
    {
        const std::vector<LPITEMIDLIST> matches =
            reach_menu_deleted_matches(deleted, reach_menu_path(entry));
        if (matches.size() != 1 || std::find(items.begin(), items.end(), matches[0]) != items.end())
        {
            unique = false;
            break;
        }
        items.push_back(matches[0]);
    }
    if (!unique)
    {
        reach_log_error("restore failed: an item is not uniquely found in the recycle bin");
    }
    else if (reach_menu_count_existing(entries) != 0)
    {
        unique = false;
        reach_log_error("restore failed: the original location already holds an item");
    }
    const bool found =
        unique &&
        SUCCEEDED(bin->GetUIObjectOf(owner, (UINT)items.size(), items.data(), IID_IContextMenu,
                                     nullptr, reinterpret_cast<void **>(context.GetAddressOf())));
    bool restored = false;
    if (found)
    {
        const LONG own_holders = reference.holders;
        SetEvent(reach_menu_ready);
        const HRESULT result = reach_menu_run_verb(owner, context.Get(), "undelete", L"undelete");
        if (FAILED(result) && result != HRESULT_FROM_WIN32(ERROR_CANCELLED))
        {
            reach_menu_log("restore failed", result);
        }
        reach_menu_wait_for_command(owner, reference, own_holders, REACH_MENU_FOCUS_RETURN_MS);
        restored = SUCCEEDED(result) && reach_menu_count_existing(entries) == entries.size();
    }
    else if (unique)
    {
        reach_log_error("restore failed: not every item is in the recycle bin");
    }
    for (const reach_menu_deleted_item &entry : deleted)
    {
        CoTaskMemFree(entry.item);
    }
    return restored;
}

static bool reach_menu_recycle_anywhere(HWND owner,
                                        const std::vector<reach_item_menu_entry> &entries)
{
    ComPtr<IFileOperation> operation;
    HRESULT result = CoCreateInstance(CLSID_FileOperation, nullptr, CLSCTX_INPROC_SERVER,
                                      IID_PPV_ARGS(&operation));
    if (SUCCEEDED(result))
    {
        (void)operation->SetOwnerWindow(owner);
        result = operation->SetOperationFlags(FOF_ALLOWUNDO | FOF_NOCONFIRMATION |
                                              FOF_WANTNUKEWARNING | FOFX_RECYCLEONDELETE);
    }
    for (const reach_item_menu_entry &entry : entries)
    {
        ComPtr<IShellItem> item;
        if (SUCCEEDED(result))
        {
            result =
                SHCreateItemFromParsingName(reach_menu_path(entry), nullptr, IID_PPV_ARGS(&item));
        }
        if (SUCCEEDED(result))
        {
            result = operation->DeleteItem(item.Get(), nullptr);
        }
    }
    if (SUCCEEDED(result))
    {
        SetEvent(reach_menu_ready);
        result = operation->PerformOperations();
    }
    const size_t left = reach_menu_count_existing(entries);
    reach_menu_reply = left == entries.size() ? REACH_ITEM_MENU_REPLY_NONE
                       : left == 0            ? REACH_ITEM_MENU_REPLY_DELETED
                                              : REACH_ITEM_MENU_REPLY_CHANGED;
    if (FAILED(result) && result != HRESULT_FROM_WIN32(ERROR_CANCELLED))
    {
        reach_menu_log("delete failed", result);
        return left < entries.size();
    }
    return true;
}

static bool reach_menu_are_on_desktop(const std::vector<reach_item_menu_entry> &entries)
{
    if (entries.empty())
    {
        return false;
    }
    ComPtr<IShellFolder> desktop;
    if (FAILED(SHGetDesktopFolder(&desktop)))
    {
        return false;
    }
    const std::vector<LPITEMIDLIST> items = reach_menu_items(desktop.Get(), entries);
    for (LPITEMIDLIST item : items)
    {
        CoTaskMemFree(item);
    }
    return items.size() == entries.size();
}

static bool reach_menu_delete(HWND owner, IContextMenu *context,
                              const std::vector<reach_item_menu_entry> &entries, bool permanently,
                              const reach_menu_reference &reference)
{
    const LONG own_holders = reference.holders;
    SetEvent(reach_menu_ready);
    const HRESULT result = reach_menu_run_verb(owner, context, "delete", L"delete",
                                               permanently ? CMIC_MASK_SHIFT_DOWN : 0);
    if (FAILED(result) && result != HRESULT_FROM_WIN32(ERROR_CANCELLED))
    {
        reach_menu_log("delete failed", result);
    }
    reach_menu_wait_for_command(owner, reference, own_holders, REACH_MENU_FOCUS_RETURN_MS,
                                REACH_MENU_FOCUS_RETURN_MS);
    const size_t left = reach_menu_count_existing(entries);
    reach_menu_reply = left == entries.size()      ? REACH_ITEM_MENU_REPLY_NONE
                       : left == 0 && !permanently ? REACH_ITEM_MENU_REPLY_DELETED
                                                   : REACH_ITEM_MENU_REPLY_CHANGED;
    return true;
}

static bool reach_menu_show(HWND owner, IContextMenu *context, const reach_item_menu_header &header,
                            const std::vector<reach_item_menu_entry> &entries,
                            const reach_menu_reference &reference)
{
    const HMENU menu = CreatePopupMenu();
    if (menu == nullptr)
    {
        return false;
    }
    bool shown = true;
    const UINT command = reach_menu_choose(owner, menu, context, header, entries);
    const bool shift = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
    const std::wstring verb =
        command >= REACH_MENU_FIRST_COMMAND && command <= REACH_MENU_LAST_COMMAND
            ? reach_menu_verb(context, command)
            : std::wstring();
    const bool own = command > REACH_MENU_OWN_COMMAND &&
                     command < REACH_MENU_OWN_COMMAND + REACH_ITEM_MENU_REPLY_COUNT;
    reach_menu_reply = own ? (reach_item_menu_reply)(command - REACH_MENU_OWN_COMMAND)
                           : reach_menu_reply_for_verb(verb, entries, shift);
    if (reach_menu_reply != REACH_ITEM_MENU_REPLY_NONE)
    {
        DestroyMenu(menu);
        return true;
    }
    if (command != 0)
    {
        const ULONGLONG focus_return_ms =
            reach_menu_is_clipboard_verb(verb) ? REACH_MENU_FOCUS_RETURN_MS : REACH_MENU_SETTLE_MS;
        const LONG own_holders = reference.holders;
        reach_menu_run(owner, context, command, header, reach_menu_directory(entries));
        if (entries.empty() && reach_menu_creates_file(verb) && reference.holders <= own_holders)
        {
            reach_menu_reply = REACH_ITEM_MENU_REPLY_CREATED;
            DestroyMenu(menu);
            return true;
        }
        reach_menu_wait_for_command(owner, reference, own_holders, focus_return_ms);
        (void)reach_menu_flush_clipboard(GetTickCount64() + REACH_MENU_CLIPBOARD_WAIT_MS);
    }
    DestroyMenu(menu);
    return shown;
}

static ComPtr<IContextMenu> reach_menu_context(HWND owner,
                                               const std::vector<reach_item_menu_entry> &entries)
{
    if (!entries.empty())
    {
        return reach_menu_items_as<IContextMenu>(owner, entries);
    }
    ComPtr<IShellFolder> desktop;
    ComPtr<IContextMenu> context;
    HRESULT result = SHGetDesktopFolder(&desktop);
    if (SUCCEEDED(result))
    {
        result = desktop->CreateViewObject(owner, IID_PPV_ARGS(&context));
    }
    if (FAILED(result))
    {
        reach_menu_log("the menu could not be created", result);
        context.Reset();
    }
    return context;
}

static bool reach_menu_run_action(HWND owner, IContextMenu *context,
                                  const reach_item_menu_header &header,
                                  const std::vector<reach_item_menu_entry> &entries,
                                  const reach_menu_reference &reference)
{
    switch (header.action)
    {
    case REACH_ITEM_MENU_ACTION_OPEN:
        return reach_menu_show(owner, context, header, entries, reference);
    case REACH_ITEM_MENU_ACTION_LAUNCH:
        return reach_menu_launch(owner, context, header, entries, reference);
    case REACH_ITEM_MENU_ACTION_DELETE:
    case REACH_ITEM_MENU_ACTION_DELETE_PERMANENTLY:
        return reach_menu_delete(owner, context, entries,
                                 header.action == REACH_ITEM_MENU_ACTION_DELETE_PERMANENTLY,
                                 reference);
    case REACH_ITEM_MENU_ACTION_PROPERTIES:
        return reach_menu_run_and_wait(owner, context, "properties", L"properties", reference);
    case REACH_ITEM_MENU_ACTION_CREATE_SHORTCUT:
        return reach_menu_run_and_wait(owner, context, "link", L"link", reference);
    case REACH_ITEM_MENU_ACTION_CUT:
        return reach_menu_put_on_clipboard(owner, context, "cut", L"cut");
    default:
        return reach_menu_put_on_clipboard(owner, context, "copy", L"copy");
    }
}

static bool reach_menu_serve(const reach_item_menu_header &header,
                             const std::vector<reach_item_menu_entry> &entries,
                             const reach_menu_reference &reference)
{
    const HWND owner = reach_menu_create_owner(header.x, header.y);
    if (owner == nullptr)
    {
        reach_log_error("the menu window could not be created");
        return false;
    }
    bool served = false;
    if (header.action == REACH_ITEM_MENU_ACTION_PASTE)
    {
        served = reach_menu_paste(owner, reference);
    }
    else if (header.action == REACH_ITEM_MENU_ACTION_NEW_FOLDER ||
             header.action == REACH_ITEM_MENU_ACTION_NEW_FILE)
    {
        served = reach_menu_create_new(header.action == REACH_ITEM_MENU_ACTION_NEW_FOLDER);
    }
    else if (header.action == REACH_ITEM_MENU_ACTION_COPY_PATH)
    {
        served = reach_menu_copy_paths(owner, entries);
    }
    else if (header.action == REACH_ITEM_MENU_ACTION_OPEN_LOCATION)
    {
        served = !entries.empty() && reach_menu_open_location(entries[0]);
    }
    else if (header.action == REACH_ITEM_MENU_ACTION_SET_WALLPAPER)
    {
        served = !entries.empty() && reach_menu_set_wallpaper(entries[0]);
    }
    else if (header.action == REACH_ITEM_MENU_ACTION_RUN_AS_ADMIN ||
             header.action == REACH_ITEM_MENU_ACTION_PRINT)
    {
        served =
            !entries.empty() && PathFileExistsW(reach_menu_path(entries[0])) &&
            reach_menu_execute(owner, entries,
                               header.action == REACH_ITEM_MENU_ACTION_PRINT ? L"print" : L"runas",
                               reference);
    }
    else if (header.action == REACH_ITEM_MENU_ACTION_COMPRESS)
    {
        served = reach_menu_compress(owner, entries, reference);
    }
    else if (header.action == REACH_ITEM_MENU_ACTION_RENAME)
    {
        served = reach_menu_rename(owner, header, entries);
    }
    else if (header.action == REACH_ITEM_MENU_ACTION_MOVE_ITEMS ||
             header.action == REACH_ITEM_MENU_ACTION_COPY_ITEMS)
    {
        served = reach_menu_transfer(owner, header, entries, reference);
    }
    else if (header.action == REACH_ITEM_MENU_ACTION_DELETE && !reach_menu_are_on_desktop(entries))
    {
        served = reach_menu_recycle_anywhere(owner, entries);
    }
    else if (header.action == REACH_ITEM_MENU_ACTION_RESTORE)
    {
        served = reach_menu_restore(owner, header, entries, reference);
    }
    else if (const ComPtr<IContextMenu> context = reach_menu_context(owner, entries))
    {
        served = reach_menu_run_action(owner, context.Get(), header, entries, reference);
    }
    reach_menu_return_foreground(owner);
    DestroyWindow(owner);
    return served;
}

// WORKAROUND: Windows has no documented way to give a Win32 menu the dark theme.
static void reach_menu_follow_theme(void)
{
    static const WORD set_preferred_app_mode = 135;
    static const int allow_dark = 1;
    typedef int(WINAPI * set_mode)(int);
    const HMODULE theme = LoadLibraryExW(L"uxtheme.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    const auto set = theme != nullptr ? reinterpret_cast<set_mode>(GetProcAddress(
                                            theme, MAKEINTRESOURCEA(set_preferred_app_mode)))
                                      : nullptr;
    if (set != nullptr)
    {
        (void)set(allow_dark);
    }
}

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int)
{
    reach_diagnostics_log_install("reachMenu");
    const HANDLE input = GetStdHandle(STD_INPUT_HANDLE);
    reach_menu_ready = GetStdHandle(STD_OUTPUT_HANDLE);
    if (GetFileType(input) != FILE_TYPE_PIPE)
    {
        reach_log_info("launch refused reason=not_started_by_reach exit=0");
        return 0;
    }
    SetStdHandle(STD_INPUT_HANDLE, nullptr);
    SetStdHandle(STD_OUTPUT_HANDLE, nullptr);

    reach_item_menu_header header = {};
    std::vector<reach_item_menu_entry> entries;
    const bool received = reach_menu_read_request(input, &header, &entries);
    CloseHandle(input);
    if (!received)
    {
        reach_log_error("the request could not be read");
        return 1;
    }
    const HRESULT result = OleInitialize(nullptr);
    if (FAILED(result))
    {
        reach_menu_log("com initialization failed", result);
        return 1;
    }
    reach_menu_follow_theme();
    static reach_menu_reference reference;
    SHSetInstanceExplorer(&reference);
    (void)SHSetThreadRef(&reference);
    const bool served = reach_menu_serve(header, entries, reference);
    (void)SHSetThreadRef(nullptr);
    SHSetInstanceExplorer(nullptr);
    OleUninitialize();
    if (!served)
    {
        return 1;
    }
    return reach_menu_reply == REACH_ITEM_MENU_REPLY_NONE
               ? 0
               : REACH_ITEM_MENU_REPLY_EXIT_CODE + reach_menu_reply;
}
