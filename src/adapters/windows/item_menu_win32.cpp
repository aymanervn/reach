#include "reach/adapters/windows/system_adapters.h"
#include "shortcut_win32.h"
#include "user_launch_win32.h"
#include "window_management/shell_access_win32.h"

#include "reach/protocol/item_menu_protocol.h"

#include <windows.h>
#include <shlwapi.h>

#include <algorithm>
#include <cstring>
#include <new>
#include <vector>

static_assert(REACH_ITEM_MENU_MAX_ITEMS == 2 * REACH_MAX_DESKTOP_ITEMS, "item limits must match");
static_assert(REACH_ITEM_MENU_PATH_CAPACITY == REACH_DESKTOP_ITEM_TEXT_CAPACITY,
              "path limits must match");

static const DWORD REACH_ITEM_MENU_OPEN_TIMEOUT_MS = 5000;
static const DWORD REACH_ITEM_MENU_PATIENCE_MS = 500;

struct reach_item_menu
{
    HANDLE cancel_event;
};

static std::vector<unsigned char> reach_item_menu_message(const reach_item_menu_request *request)
{
    const reach_desktop_item *items = request->items;
    const size_t count = std::min(request->count, (size_t)REACH_ITEM_MENU_MAX_ITEMS);
    reach_item_menu_header header = {};
    header.action = (uint32_t)request->action;
    header.x = request->x;
    header.y = request->y;
    header.item_count = (uint32_t)count;
    header.checked = (uint32_t)request->checked;
    header.can_undo = request->can_undo ? 1u : 0u;
    header.deleted_after = request->deleted_after;
    std::vector<reach_item_menu_entry> entries(count);
    for (size_t index = 0; index < count; ++index)
    {
        entries[index].recycle_bin = items[index].kind == REACH_DESKTOP_ITEM_RECYCLE_BIN;
        (void)reach_copy_utf16(entries[index].path, REACH_ITEM_MENU_PATH_CAPACITY,
                               items[index].path);
    }
    std::vector<unsigned char> message(sizeof(header) + count * sizeof(reach_item_menu_entry));
    std::memcpy(message.data(), &header, sizeof(header));
    if (count > 0)
    {
        std::memcpy(message.data() + sizeof(header), entries.data(),
                    message.size() - sizeof(header));
    }
    return message;
}

static HRESULT reach_item_menu_allow_foreground(const reach_shell_access *, void *context)
{
    return AllowSetForegroundWindow(*static_cast<const DWORD *>(context)) ? S_OK : E_ACCESSDENIED;
}

static void reach_item_menu_grant_foreground(HANDLE process)
{
    DWORD process_id = GetProcessId(process);
    if (FAILED(reach_shell_access_run_any_thread(reach_item_menu_allow_foreground, &process_id)) &&
        !AllowSetForegroundWindow(process_id))
    {
        reach_log_info("item menu: the foreground could not be handed over");
    }
}

static reach_result reach_item_menu_read_reply(HANDLE process, reach_item_menu_reply *out_reply)
{
    DWORD code = 1;
    if (!GetExitCodeProcess(process, &code))
    {
        return REACH_ERROR;
    }
    if (code > REACH_ITEM_MENU_REPLY_EXIT_CODE &&
        code < REACH_ITEM_MENU_REPLY_EXIT_CODE + REACH_ITEM_MENU_REPLY_COUNT)
    {
        *out_reply = (reach_item_menu_reply)(code - REACH_ITEM_MENU_REPLY_EXIT_CODE);
        return REACH_OK;
    }
    return code == 0 ? REACH_OK : REACH_ERROR;
}

static reach_result reach_item_menu_wait_until_ready(const reach_item_menu *menu, HANDLE ready,
                                                     HANDLE process, bool can_cancel)
{
    const HANDLE handles[] = {ready, process, menu->cancel_event};
    const DWORD wait =
        WaitForMultipleObjects(can_cancel ? 3 : 2, handles, FALSE, REACH_ITEM_MENU_OPEN_TIMEOUT_MS);
    if (wait == WAIT_OBJECT_0 || wait == WAIT_OBJECT_0 + 1)
    {
        return REACH_OK;
    }
    if (wait != WAIT_OBJECT_0 + 2)
    {
        reach_log_error("item menu: the helper did not answer in time");
    }
    (void)TerminateProcess(process, 1);
    return REACH_ERROR;
}

static reach_result reach_item_menu_wait_for_choice(const reach_item_menu *menu, HANDLE process,
                                                    reach_item_menu_reply *out_reply)
{
    const HANDLE handles[] = {process, menu->cancel_event};
    if (WaitForMultipleObjects(ARRAYSIZE(handles), handles, FALSE, INFINITE) == WAIT_OBJECT_0)
    {
        (void)reach_item_menu_read_reply(process, out_reply);
    }
    return REACH_OK;
}

static reach_result reach_item_menu_wait_for_change(const reach_item_menu *menu, HANDLE process,
                                                    const reach_item_menu_request *request,
                                                    reach_item_menu_reply *out_reply)
{
    const HANDLE handles[] = {process, menu->cancel_event};
    const reach_item_menu_action action = request->action;
    const bool runs_in_background =
        action == REACH_ITEM_MENU_ACTION_PASTE || action == REACH_ITEM_MENU_ACTION_COPY_ITEMS ||
        action == REACH_ITEM_MENU_ACTION_DELETE_PERMANENTLY ||
        (action == REACH_ITEM_MENU_ACTION_MOVE_ITEMS && !request->can_undo);
    DWORD wait = WAIT_TIMEOUT;
    if (!runs_in_background)
    {
        wait = WaitForMultipleObjects(ARRAYSIZE(handles), handles, FALSE, INFINITE);
    }
    if (wait != WAIT_OBJECT_0)
    {
        wait = WaitForSingleObject(process, REACH_ITEM_MENU_PATIENCE_MS);
    }
    if (wait == WAIT_OBJECT_0)
    {
        return reach_item_menu_read_reply(process, out_reply);
    }
    *out_reply = REACH_ITEM_MENU_REPLY_CHANGED;
    return REACH_OK;
}

static reach_result reach_item_menu_wait(const reach_item_menu *menu, HANDLE ready, HANDLE process,
                                         const reach_item_menu_request *request,
                                         reach_item_menu_reply *out_reply)
{
    const reach_item_menu_action action = request->action;
    const bool opens = action == REACH_ITEM_MENU_ACTION_OPEN;
    if (reach_item_menu_wait_until_ready(menu, ready, process, opens) != REACH_OK)
    {
        return REACH_ERROR;
    }
    if (WaitForSingleObject(ready, 0) != WAIT_OBJECT_0)
    {
        const reach_result result = reach_item_menu_read_reply(process, out_reply);
        return *out_reply != REACH_ITEM_MENU_REPLY_NONE ? result : REACH_ERROR;
    }
    switch (action)
    {
    case REACH_ITEM_MENU_ACTION_OPEN:
        return reach_item_menu_wait_for_choice(menu, process, out_reply);
    case REACH_ITEM_MENU_ACTION_COPY:
    case REACH_ITEM_MENU_ACTION_CUT:
    case REACH_ITEM_MENU_ACTION_LAUNCH:
    case REACH_ITEM_MENU_ACTION_PROPERTIES:
    case REACH_ITEM_MENU_ACTION_RUN_AS_ADMIN:
    case REACH_ITEM_MENU_ACTION_OPEN_LOCATION:
    case REACH_ITEM_MENU_ACTION_PRINT:
    case REACH_ITEM_MENU_ACTION_COPY_PATH:
        return REACH_OK;
    case REACH_ITEM_MENU_ACTION_COMPRESS:
    case REACH_ITEM_MENU_ACTION_CREATE_SHORTCUT:
        *out_reply = REACH_ITEM_MENU_REPLY_CHANGED;
        return REACH_OK;
    default:
        return reach_item_menu_wait_for_change(menu, process, request, out_reply);
    }
}

static reach_result reach_item_menu_win32_run(reach_item_menu *menu,
                                              const reach_item_menu_request *menu_request,
                                              reach_item_menu_reply *out_reply)
{
    if (menu == nullptr || menu_request == nullptr || out_reply == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }
    wchar_t path[MAX_PATH] = {};
    const DWORD length = GetModuleFileNameW(nullptr, path, MAX_PATH);
    if (length == 0 || length >= MAX_PATH || !PathRemoveFileSpecW(path) ||
        !PathAppendW(path, L"reachMenu.exe"))
    {
        return REACH_ERROR;
    }

    const std::vector<unsigned char> message = reach_item_menu_message(menu_request);
    HANDLE child_input = nullptr;
    HANDLE request = nullptr;
    HANDLE process = nullptr;
    HANDLE ready = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    bool opened = false;
    if (ready != nullptr && CreatePipe(&child_input, &request, nullptr, (DWORD)message.size()) &&
        reach_windows_start_helper(path, child_input, ready, nullptr, &process) == REACH_OK)
    {
        reach_item_menu_grant_foreground(process);
        DWORD written = 0;
        opened = WriteFile(request, message.data(), (DWORD)message.size(), &written, nullptr) &&
                 written == message.size() &&
                 reach_item_menu_wait(menu, ready, process, menu_request, out_reply) == REACH_OK;
    }
    else
    {
        reach_log_error("item menu: the helper could not be started");
    }
    for (HANDLE handle : {child_input, request, process, ready})
    {
        if (handle != nullptr)
        {
            CloseHandle(handle);
        }
    }
    return opened ? REACH_OK : REACH_ERROR;
}

static void reach_item_menu_win32_set_cancelled(reach_item_menu *menu, int32_t cancelled)
{
    (void)(cancelled ? SetEvent(menu->cancel_event) : ResetEvent(menu->cancel_event));
}

static void reach_item_menu_win32_destroy(reach_item_menu *menu)
{
    if (menu != nullptr)
    {
        CloseHandle(menu->cancel_event);
        delete menu;
    }
}

static bool reach_item_menu_is_program(const wchar_t *path)
{
    const wchar_t *extension = PathFindExtensionW(path);
    return lstrcmpiW(extension, L".exe") == 0 || lstrcmpiW(extension, L".bat") == 0 ||
           lstrcmpiW(extension, L".cmd") == 0;
}

static uint32_t reach_item_menu_win32_find_extras(reach_item_menu *, const uint16_t *path)
{
    const auto *file = reinterpret_cast<const wchar_t *>(path);
    const wchar_t *extension = PathFindExtensionW(file);
    uint32_t extras = reach_item_menu_is_program(file) ? REACH_ITEM_MENU_EXTRA_RUN_AS_ADMIN : 0;
    if (lstrcmpiW(extension, L".lnk") == 0)
    {
        reach_windows_shortcut_info shortcut = {};
        if (reach_windows_read_shortcut(file, &shortcut, false) && shortcut.target_path[0] != 0)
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
    return extras;
}

reach_result reach_windows_create_item_menu(reach_item_menu_port *out_port)
{
    if (out_port == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }
    *out_port = {};
    auto *menu = new (std::nothrow) reach_item_menu();
    if (menu == nullptr)
    {
        return REACH_ERROR;
    }
    menu->cancel_event = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    if (menu->cancel_event == nullptr)
    {
        delete menu;
        return REACH_ERROR;
    }
    out_port->menu = menu;
    out_port->ops.run_on_worker = reach_item_menu_win32_run;
    out_port->ops.set_cancelled_any_thread = reach_item_menu_win32_set_cancelled;
    out_port->ops.find_extras = reach_item_menu_win32_find_extras;
    out_port->ops.destroy = reach_item_menu_win32_destroy;
    return REACH_OK;
}
