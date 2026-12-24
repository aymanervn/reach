#include "uwp_objects.h"

#include "../../adapters/windows/window_management/window_query_win32.h"
#include "reach/adapters/windows/crash_dump.h"
#include "reach/adapters/windows/diagnostics_log.h"
#include "reach/protocol/uwp_host_protocol.h"
#include "reach/support/util.h"

#include <windows.h>
#include <appmodel.h>
#include <dwmapi.h>
#include <roapi.h>
#include <rpc.h>
#include <shellscalingapi.h>
#include <shobjidl_core.h>
#include <tlhelp32.h>
#include <winstring.h>

#include <algorithm>
#include <cstdarg>
#include <cstdio>
#include <map>
#include <set>
#include <string>
#include <vector>

static const IID REACH_UWP_WINDOW_STATICS = {
    0x5e75aba7, 0xc424, 0x4076, {0x9d, 0x47, 0x40, 0x9a, 0x1e, 0xda, 0x08, 0x7f}};
static const IID REACH_UWP_MODEL_STATICS = {
    0xb880ce78, 0x2e50, 0x5a73, {0xbf, 0xaa, 0xa3, 0xf9, 0xa8, 0xb2, 0xf0, 0x42}};
static const IID REACH_UWP_LIFECYCLE_STATICS = {
    0x6c691047, 0x8db8, 0x5d6e, {0xa3, 0x82, 0xae, 0x35, 0xac, 0xda, 0x1d, 0xd5}};
static const IID REACH_UWP_ADDED_HANDLER = {
    0xeabd8a28, 0x864a, 0x5a9b, {0xb5, 0x2a, 0x13, 0x8d, 0x7e, 0xe7, 0xb4, 0x6d}};
static const IID REACH_UWP_REMOVED_HANDLER = {
    0xcd1c6a79, 0x8432, 0x5586, {0xa0, 0xb3, 0xfd, 0x5e, 0x7c, 0xc6, 0x01, 0x1d}};
static const IID REACH_UWP_ACTIVATION_HANDLER = {
    0x1b592477, 0x7baa, 0x51d9, {0xa2, 0xd0, 0x04, 0x9a, 0x51, 0x25, 0x3b, 0xfe}};
static const IID REACH_UWP_SHOW_HANDLER = {
    0x455be8eb, 0x8c12, 0x581c, {0x99, 0x6d, 0x9f, 0xf7, 0x29, 0xdf, 0x57, 0x8a}};
static const IID REACH_UWP_CONSOLIDATE_HANDLER = {
    0x431d0c9d, 0x1023, 0x5336, {0xa0, 0x1b, 0xf5, 0x8e, 0xe2, 0x4a, 0xf9, 0xdc}};
static const IID REACH_UWP_SWITCH_HANDLER = {
    0xca63d03a, 0xc24a, 0x5db5, {0xba, 0x28, 0xb1, 0xee, 0x98, 0x04, 0x8a, 0xaf}};
static const IID REACH_UWP_CLOSE_COMPLETED_HANDLER = {
    0xc1d3d1a2, 0xae17, 0x5a5f, {0xb5, 0xa2, 0xbd, 0xcc, 0x88, 0x44, 0x88, 0x9a}};
static const IID REACH_UWP_MODEL_WATCHER = {
    0x05794c5e, 0xe0da, 0x40a2, {0xb4, 0x2f, 0xc6, 0xb1, 0x09, 0xda, 0x71, 0xc2}};
static const IID REACH_UWP_WINDOW_ARGUMENTS = {
    0x754cf58a, 0x00db, 0x5c0c, {0x9a, 0x7b, 0x35, 0x3c, 0x82, 0xb5, 0x97, 0x7c}};
static const IID REACH_UWP_APP_MODEL = {
    0x43c44496, 0x73a7, 0x4b25, {0xb8, 0x76, 0x1d, 0xf2, 0x70, 0x8e, 0x3e, 0x45}};
static const CLSID REACH_UWP_BROKER_CLASS = {
    0x228826af, 0x02e1, 0x4226, {0xa9, 0xe0, 0x99, 0xa8, 0x55, 0xe4, 0x55, 0xa6}};
static const IID REACH_UWP_BROKER = {
    0x9767060c, 0x9476, 0x42e2, {0x8f, 0x7b, 0x2f, 0x10, 0xfd, 0x13, 0x76, 0x5c}};
static const IID REACH_UWP_SIZING_BROKER = {
    0x93a0eed6, 0xefe7, 0x4b0d, {0x81, 0xd0, 0xaa, 0x5e, 0xe7, 0x71, 0x2f, 0xe2}};
static const IID REACH_UWP_FULL_SCREEN_BROKER = {
    0x796be4b3, 0x0fb1, 0x415d, {0x99, 0x84, 0x0b, 0xc8, 0xb7, 0x2e, 0x5f, 0xa2}};
static const IID REACH_UWP_TITLE_BAR_BROKER = {
    0xde7191d5, 0xdd43, 0x43d3, {0xa4, 0x7b, 0xdb, 0x4d, 0x68, 0xf4, 0x24, 0x79}};
static const CLSID REACH_UWP_FRAME_MANAGER_CLASS = {
    0xb9b05098, 0x3e30, 0x483f, {0x87, 0xf7, 0x02, 0x7c, 0xa7, 0x8d, 0xa2, 0x87}};
static const IID REACH_UWP_FRAME_MANAGER = {
    0xa914f499, 0x4633, 0x4b26, {0xa9, 0x3e, 0x70, 0x7e, 0xb5, 0xbd, 0xc0, 0xb6}};
static const IID REACH_UWP_FRAME = {
    0x143715d9, 0xa015, 0x40ea, {0xb6, 0x95, 0xd5, 0xcc, 0x26, 0x7e, 0x36, 0xee}};
static const IID REACH_UWP_FRAME_EVENTS = {
    0xea5d0de4, 0x770d, 0x4da0, {0xa9, 0xf8, 0xd7, 0xf9, 0xa1, 0x40, 0xff, 0x79}};

static const int32_t REACH_UWP_SESSION_RUN = 29;
static const int32_t REACH_UWP_WINDOW_STATICS_CREATE_WATCHER = 6;
static const int32_t REACH_UWP_WINDOW_STATICS_GET_WINDOW = 10;
static const int32_t REACH_UWP_WINDOW_STATICS_SET_VISIBILITY = 17;
static const int32_t REACH_UWP_WINDOW_WATCHER_START = 21;
static const int32_t REACH_UWP_WINDOW_GET_MODEL = 6;
static const int32_t REACH_UWP_WINDOW_ARGUMENTS_GET_WINDOW = 6;
static const int32_t REACH_UWP_MODEL_WATCHER_ADD_CONSOLIDATE = 14;
static const int32_t REACH_UWP_MODEL_WATCHER_ADD_SHOW = 24;
static const int32_t REACH_UWP_MODEL_WATCHER_ADD_SWITCH = 28;
static const int32_t REACH_UWP_SWITCH_GET_REQUESTING_WINDOW = 6;
static const int32_t REACH_UWP_SWITCH_GET_OPTIONS = 7;
static const int32_t REACH_UWP_SWITCH_CONSOLIDATE = 2;
static const int32_t REACH_UWP_APP_MODEL_GET_CAN_HANDLE_CLOSE = 12;
static const int32_t REACH_UWP_APP_MODEL_GET_FULL_SCREEN = 16;
static const int32_t REACH_UWP_APP_MODEL_GET_OWN_ACTIVATION = 40;
static const int32_t REACH_UWP_APP_MODEL_GET_LAUNCH_SIZE = 49;
static const int32_t REACH_UWP_APP_MODEL_GET_LAUNCH_MODE = 50;
static const int32_t REACH_UWP_APP_MODEL_GET_MIN_SIZE = 52;
static const int32_t REACH_UWP_LIFECYCLE_GET_MANAGER = 6;
static const int32_t REACH_UWP_LIFECYCLE_HOST_MANAGER = 7;
static const int32_t REACH_UWP_MANAGER_GET_CONTEXT = 13;
static const int32_t REACH_UWP_MANAGER_GET_WINDOW_CONTEXT = 14;
static const int32_t REACH_UWP_MANAGER_CREATE_WATCHER = 15;
static const int32_t REACH_UWP_WATCHER_ADD_ADDED = 10;
static const int32_t REACH_UWP_WATCHER_ADD_REMOVED = 12;
static const int32_t REACH_UWP_WATCHER_ADD_ACTIVATION = 18;
static const int32_t REACH_UWP_WATCHER_ADD_WINDOW_CREATED = 20;
static const int32_t REACH_UWP_WATCHER_START = 24;
static const int32_t REACH_UWP_ACTIVATION_GET_CONTEXT = 7;
static const int32_t REACH_UWP_CONTEXT_GET_ID = 6;
static const int32_t REACH_UWP_CONTEXT_GET_WINDOW = 7;
static const int32_t REACH_UWP_CONTEXT_SET_VISIBLE = 14;
static const int32_t REACH_UWP_MODEL_CLOSE_REQUESTED_ASYNC = 6;
static const int32_t REACH_UWP_MODEL_BEGIN_BOUNDS = 7;
static const int32_t REACH_UWP_MODEL_SET_ADJACENT_LEFT = 8;
static const int32_t REACH_UWP_MODEL_SET_ADJACENT_RIGHT = 9;
static const int32_t REACH_UWP_MODEL_SET_BOUNDS = 13;
static const int32_t REACH_UWP_MODEL_SET_CONSOLIDATED = 14;
static const int32_t REACH_UWP_MODEL_SET_FULL_SCREEN = 15;
static const int32_t REACH_UWP_MODEL_SET_VISIBLE_BOUNDS = 27;
static const int32_t REACH_UWP_MODEL_SET_VISIBILITY = 28;
static const int32_t REACH_UWP_CLOSED_BY_APP = 1;
static const int32_t REACH_UWP_CLOSED_BY_USER = 2;
static const int32_t REACH_UWP_ASYNC_PUT_COMPLETED = 6;
static const int32_t REACH_UWP_ASYNC_GET_RESULTS = 8;
static const int32_t REACH_UWP_BOUNDS_COMMIT = 7;
static const int32_t REACH_UWP_FRAMES_CREATE = 3;
static const int32_t REACH_UWP_FRAMES_DESTROY = 5;
static const int32_t REACH_UWP_FRAMES_GET_ALL = 6;
static const int32_t REACH_UWP_FRAMES_ADD_EVENTS = 7;
static const int32_t REACH_UWP_FRAMES_REMOVE_EVENTS = 8;
static const int32_t REACH_UWP_LIST_GET_COUNT = 3;
static const int32_t REACH_UWP_LIST_GET_AT = 4;
static const int32_t REACH_UWP_FRAME_GET_WINDOW = 3;
static const int32_t REACH_UWP_FRAME_GET_PRESENTED = 5;
static const int32_t REACH_UWP_FRAME_SET_PRESENTED = 6;
static const int32_t REACH_UWP_FRAME_SET_APPLICATION_ID = 9;
static const int32_t REACH_UWP_FRAME_SET_MINIMUM_SIZE = 10;
static const int32_t REACH_UWP_FRAME_SET_CHROME_OPTIONS = 14;
static const int32_t REACH_UWP_FRAME_GET_OFFSETS = 15;
static const int32_t REACH_UWP_FRAME_GET_DRAWN_BY_APP = 16;
static const int32_t REACH_UWP_FRAME_GET_TITLE_BAR = 18;
static const int32_t REACH_UWP_FRAME_SET_OPERATING_MODE = 22;
static const int32_t REACH_UWP_FRAME_SET_SIZE_OVERRIDES_PHYSICAL = 23;
static const int32_t REACH_UWP_FRAME_SET_SIZE_OVERRIDES_LOGICAL = 24;
static const int32_t REACH_UWP_FRAME_ENSURE_SIZE_CONSTRAINTS = 28;
static const int32_t REACH_UWP_TITLE_BAR_SET_TEXT = 3;
static const int32_t REACH_UWP_TITLE_BAR_SET_VISIBLE = 4;
static const int32_t REACH_UWP_TITLE_BAR_SET_SHOWN = 6;
static const int32_t REACH_UWP_TITLE_BAR_SET_SYSTEM_MENU = 7;
static const int32_t REACH_UWP_TITLE_BAR_REFRESH_COLORS = 8;
static const int32_t REACH_UWP_TITLE_BAR_REFRESH_DRAWN_BY_APP = 9;
static const int32_t REACH_UWP_TITLE_BAR_REFRESH_DRAG_AREA = 10;
static const int32_t REACH_UWP_TITLE_BAR_SET_BUTTONS = 11;
static const int32_t REACH_UWP_TITLE_BAR_SET_DRAG = 13;
static const int32_t REACH_UWP_TITLE_BAR_SET_HIDDEN = 15;
static const int32_t REACH_UWP_TITLE_BAR_SET_SUPPRESSED = 17;

static const DWORD REACH_UWP_COMMAND_MINIMIZE = 0x21eb0539;
static const DWORD REACH_UWP_COMMAND_MAXIMIZE = 0xc974c177;
static const DWORD REACH_UWP_COMMAND_RESTORE = 0xba7b41f8;
static const DWORD REACH_UWP_COMMAND_CLOSE = 0x55ba4179;
static const DWORD REACH_UWP_COMMAND_FULL_SCREEN = 0x4ef2ebb4;
static const DWORD REACH_UWP_COMMAND_EXIT_FULL_SCREEN = 0xdbef95bd;

static const int REACH_UWP_WINDOWING_MODEL_UNIVERSAL = 1;
static const int REACH_UWP_LAUNCH_MODE_PREFERRED_SIZE = 1;
static const int REACH_UWP_LAUNCH_MODE_FULL_SCREEN = 2;
static const LONG REACH_UWP_MIN_WIDTH_FLOOR = 192;
static const LONG REACH_UWP_MIN_HEIGHT_FLOOR = 48;
static const LONG REACH_UWP_MIN_LIMIT_CEILING = 500;
static const SIZE REACH_UWP_DEFAULT_MIN_SIZE = {320, 320};
static const wchar_t REACH_UWP_MIN_WIDTH_PROP[] = L"Windows.ApplicationView.PreferredMinSize.X";
static const wchar_t REACH_UWP_MIN_HEIGHT_PROP[] = L"Windows.ApplicationView.PreferredMinSize.Y";
static const SIZE REACH_UWP_DEFAULT_SIZES[] = {{1200, 900}, {1024, 768}, {800, 600}, {500, 500}};
static const LONG REACH_UWP_CASCADE_STEP = 32;
static const wchar_t REACH_UWP_SIZES_KEY[] = L"Software\\Reach\\AppWindowSizes";
static const DWORD REACH_UWP_START_TIMEOUT_MS = 10000;

enum reach_uwp_message
{
    REACH_UWP_MESSAGE_APP = WM_APP + 1,
    REACH_UWP_MESSAGE_APP_ACTIVATED,
    REACH_UWP_MESSAGE_APP_REMOVED,
    REACH_UWP_MESSAGE_APP_SUSPENDED,
    REACH_UWP_MESSAGE_REPAIR,
    REACH_UWP_MESSAGE_WINDOW_SHOW,
    REACH_UWP_MESSAGE_WINDOW_CLOSE,
    REACH_UWP_MESSAGE_WINDOW_CLOSE_RESULT,
    REACH_UWP_MESSAGE_WINDOW_SWITCH,
    REACH_UWP_MESSAGE_WINDOW_RESIZE,
    REACH_UWP_MESSAGE_WINDOW_MIN_SIZE,
    REACH_UWP_MESSAGE_WINDOW_FULL_SCREEN,
    REACH_UWP_MESSAGE_WINDOW_TITLE_BAR,
    REACH_UWP_MESSAGE_FRAME_COMMAND,
    REACH_UWP_MESSAGE_FRAME_LAYOUT
};

enum reach_uwp_title_bar_update
{
    REACH_UWP_TITLE_BAR_UPDATE_COLORS = 1,
    REACH_UWP_TITLE_BAR_UPDATE_DRAWN_BY_APP = 2,
    REACH_UWP_TITLE_BAR_UPDATE_DRAG_AREA = 3
};

struct reach_uwp_app
{
    UINT32 id;
    HWND window;
    HWND frame_window;
    void *context;
    void *frame;
    void *close_operation;
    HWINEVENTHOOK removal_hook;
    HWINEVENTHOOK location_hook;
    RECT pushed;
    RECT wanted;
    RECT sent;
    POINT corner;
    SIZE size;
    RECT restore_rect;
    WINDOWPLACEMENT restore_placement;
    uint16_t close_token;
    int32_t resize_in_flight;
    int32_t restore_maximized;
    int32_t full_screen;
    int32_t visible;
    int32_t shown;
    int32_t was_shown;
};

struct reach_uwp_ending
{
    HANDLE process;
    DWORD process_id;
    int32_t shares_package;
    wchar_t package[PACKAGE_FULL_NAME_MAX_LENGTH + 1];
};

struct reach_uwp_full_screen_request
{
    HWND window;
    int32_t enabled;
    HANDLE done;
    std::atomic<int32_t> refs;
};

struct reach_uwp_bounds
{
    float x;
    float y;
    float width;
    float height;
};

struct reach_uwp_size
{
    float width;
    float height;
};

static DWORD reach_uwp_main_thread = 0;
static HANDLE reach_uwp_ready = nullptr;
static void *reach_uwp_session = nullptr;
static void *reach_uwp_windows = nullptr;
static void *reach_uwp_window_watcher = nullptr;
static void *reach_uwp_model = nullptr;
static int32_t reach_uwp_accepts_requests = 0;
static void *reach_uwp_manager = nullptr;
static void *reach_uwp_watcher = nullptr;
static void *reach_uwp_frames = nullptr;
static HANDLE reach_uwp_frame_process = nullptr;
static HWINEVENTHOOK reach_uwp_frame_hook = nullptr;
static std::map<HWND, reach_uwp_app> reach_uwp_apps;
static std::map<HWND, SIZE> reach_uwp_wanted_sizes;
static std::map<HWND, SIZE> reach_uwp_wanted_min_sizes;
static SRWLOCK reach_uwp_full_screen_lock = SRWLOCK_INIT;
static std::set<HWND> reach_uwp_full_screen_windows;
static SRWLOCK reach_uwp_refused_services_lock = SRWLOCK_INIT;
static std::set<std::wstring> reach_uwp_refused_services;
static IPackageDebugSettings *reach_uwp_packages = nullptr;
static std::set<DWORD> reach_uwp_ending_processes;
static std::atomic<int32_t> reach_uwp_waiting_launches{0};

static void reach_uwp_log(int32_t error, const char *format, ...)
{
    char line[256] = {};
    va_list arguments;
    va_start(arguments, format);
    vsnprintf(line, sizeof(line), format, arguments);
    va_end(arguments);
    if (error)
    {
        reach_log_error(line);
    }
    else
    {
        reach_log_info(line);
    }
}

static HRESULT reach_uwp_check(const char *step, HRESULT result)
{
    if (FAILED(result))
    {
        reach_uwp_log(1, "%s failed result=0x%08lX", step, (unsigned long)result);
    }
    return result;
}

[[noreturn]] static void reach_uwp_end(const char *reason)
{
    reach_uwp_log(1, "ending reason=%s", reason);
    TerminateProcess(GetCurrentProcess(), 1);
    Sleep(INFINITE);
    abort();
}

static void reach_uwp_post(UINT message, WPARAM wparam, LPARAM lparam)
{
    if (!PostThreadMessageW(reach_uwp_main_thread, message, wparam, lparam))
    {
        reach_uwp_log(1, "message %u lost error=%lu", message, GetLastError());
    }
}

static int32_t reach_uwp_is_full_screen_tracked(HWND window)
{
    AcquireSRWLockShared(&reach_uwp_full_screen_lock);
    const int32_t tracked = reach_uwp_full_screen_windows.count(window) != 0 ? 1 : 0;
    ReleaseSRWLockShared(&reach_uwp_full_screen_lock);
    return tracked;
}

static void reach_uwp_set_full_screen_tracked(HWND window, int32_t enabled)
{
    AcquireSRWLockExclusive(&reach_uwp_full_screen_lock);
    if (enabled)
    {
        reach_uwp_full_screen_windows.insert(window);
    }
    else
    {
        reach_uwp_full_screen_windows.erase(window);
    }
    ReleaseSRWLockExclusive(&reach_uwp_full_screen_lock);
}

static void reach_uwp_release_full_screen_request(reach_uwp_full_screen_request *request)
{
    if (request != nullptr && request->refs.fetch_sub(1) == 1)
    {
        if (request->done != nullptr)
        {
            CloseHandle(request->done);
        }
        delete request;
    }
}

static void reach_uwp_request_full_screen_sync(HWND window, int32_t enabled)
{
    reach_uwp_set_full_screen_tracked(window, enabled);
    auto *request = new reach_uwp_full_screen_request{
        window, enabled, CreateEventW(nullptr, TRUE, FALSE, nullptr), 2};
    reach_uwp_post(REACH_UWP_MESSAGE_WINDOW_FULL_SCREEN, reinterpret_cast<WPARAM>(request), 0);
    if (request->done != nullptr)
    {
        (void)WaitForSingleObject(request->done, 2000);
    }
    reach_uwp_release_full_screen_request(request);
}

static void reach_uwp_log_refused_service(REFGUID service)
{
    unsigned long caller_pid = 0;
    (void)I_RpcBindingInqLocalClientPID(nullptr, &caller_pid);
    wchar_t app_name[APPLICATION_USER_MODEL_ID_MAX_LENGTH] = L"unknown";
    if (caller_pid != 0)
    {
        HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, caller_pid);
        if (process != nullptr)
        {
            UINT32 app_length = ARRAYSIZE(app_name);
            wchar_t path[MAX_PATH] = {};
            DWORD path_length = ARRAYSIZE(path);
            if (GetApplicationUserModelId(process, &app_length, app_name) != ERROR_SUCCESS &&
                QueryFullProcessImageNameW(process, 0, path, &path_length))
            {
                const wchar_t *base = wcsrchr(path, L'\\');
                wcsncpy_s(app_name, base != nullptr ? base + 1 : path, _TRUNCATE);
            }
            CloseHandle(process);
        }
    }
    wchar_t guid[64] = {};
    (void)StringFromGUID2(service, guid, ARRAYSIZE(guid));
    const std::wstring key = std::wstring(app_name) + L"|" + guid;
    AcquireSRWLockExclusive(&reach_uwp_refused_services_lock);
    const bool inserted = reach_uwp_refused_services.insert(key).second;
    ReleaseSRWLockExclusive(&reach_uwp_refused_services_lock);
    if (inserted)
    {
        reach_uwp_log(0, "broker service refused app=%ls service=%ls", app_name, guid);
    }
}

static HRESULT reach_uwp_ask_reach(uint32_t command, HWND window, int32_t enabled)
{
    const reach_uwp_host_request request = {(uint64_t)(uintptr_t)window, command, enabled};
    reach_uwp_host_response response = {};
    DWORD transferred = 0;
    if (!WriteFile(GetStdHandle(STD_OUTPUT_HANDLE), &request, sizeof(request), &transferred,
                   nullptr) ||
        !ReadFile(GetStdHandle(STD_INPUT_HANDLE), &response, sizeof(response), &transferred,
                  nullptr) ||
        transferred != sizeof(response))
    {
        reach_uwp_end("reach stopped answering");
    }
    return response.result;
}

struct reach_uwp_app_handler : reach_uwp_receiver
{
    reach_uwp_app_handler(const IID &interface_id, UINT message)
        : reach_uwp_receiver(interface_id), message(message)
    {
    }

    virtual HRESULT STDMETHODCALLTYPE Invoke(void *, void *id)
    {
        reach_uwp_post(message, (UINT32)(uintptr_t)id, 0);
        return S_OK;
    }

  private:
    UINT message;
};

struct reach_uwp_activation_handler : reach_uwp_receiver
{
    reach_uwp_activation_handler() : reach_uwp_receiver(REACH_UWP_ACTIVATION_HANDLER)
    {
    }

    virtual HRESULT STDMETHODCALLTYPE Invoke(void *, void *request)
    {
        void *context = nullptr;
        UINT32 id = 0;
        HRESULT result = reach_uwp_call(request, REACH_UWP_ACTIVATION_GET_CONTEXT, &context);
        if (SUCCEEDED(result) && context != nullptr)
        {
            result = reach_uwp_call(context, REACH_UWP_CONTEXT_GET_ID, &id);
        }
        reach_uwp_release(&context);
        if (SUCCEEDED(reach_uwp_check("activation request", result)))
        {
            ++reach_uwp_waiting_launches;
            reach_uwp_post(REACH_UWP_MESSAGE_APP_ACTIVATED, id, 0);
        }
        return S_OK;
    }
};

static HRESULT reach_uwp_requested_window(void *request, UINT32 *out_window)
{
    void *arguments = nullptr;
    HRESULT result =
        static_cast<IUnknown *>(request)->QueryInterface(REACH_UWP_WINDOW_ARGUMENTS, &arguments);
    if (SUCCEEDED(result))
    {
        result = reach_uwp_call(arguments, REACH_UWP_WINDOW_ARGUMENTS_GET_WINDOW, out_window);
    }
    reach_uwp_release(&arguments);
    return result;
}

struct reach_uwp_request_handler : reach_uwp_receiver
{
    reach_uwp_request_handler(const IID &interface_id, UINT message)
        : reach_uwp_receiver(interface_id), message(message)
    {
    }

    virtual HRESULT STDMETHODCALLTYPE Invoke(void *, void *request)
    {
        UINT32 window = 0;
        if (SUCCEEDED(
                reach_uwp_check("window request", reach_uwp_requested_window(request, &window))))
        {
            reach_uwp_log(0, "app asked to %s window=%08x",
                          message == REACH_UWP_MESSAGE_WINDOW_CLOSE ? "close" : "show", window);
            reach_uwp_post(message, window, 0);
        }
        return S_OK;
    }

  private:
    UINT message;
};

struct reach_uwp_switch_handler : reach_uwp_receiver
{
    reach_uwp_switch_handler() : reach_uwp_receiver(REACH_UWP_SWITCH_HANDLER)
    {
    }

    virtual HRESULT STDMETHODCALLTYPE Invoke(void *, void *request)
    {
        UINT32 from = 0;
        UINT32 to = 0;
        int options = 0;
        HRESULT result = reach_uwp_requested_window(request, &to);
        if (SUCCEEDED(result))
        {
            result = reach_uwp_call(request, REACH_UWP_SWITCH_GET_REQUESTING_WINDOW, &from);
        }
        if (SUCCEEDED(result))
        {
            result = reach_uwp_call(request, REACH_UWP_SWITCH_GET_OPTIONS, &options);
        }
        if (SUCCEEDED(reach_uwp_check("switch request", result)))
        {
            reach_uwp_log(0, "app asked to switch from=%08x to=%08x options=%d", from, to, options);
            reach_uwp_post(REACH_UWP_MESSAGE_WINDOW_SWITCH, ((WPARAM)from << 32) | to,
                           (options & REACH_UWP_SWITCH_CONSOLIDATE) != 0);
        }
        return S_OK;
    }
};

struct reach_uwp_close_handler : IUnknown
{
    reach_uwp_close_handler(HWND window, uint16_t token) : window(window), token(token)
    {
        (void)CoCreateFreeThreadedMarshaler(this, &marshaler);
    }

    ~reach_uwp_close_handler()
    {
        if (marshaler != nullptr)
        {
            marshaler->Release();
        }
    }

    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID requested, void **out_object) override
    {
        if (requested == IID_IUnknown || requested == REACH_UWP_CLOSE_COMPLETED_HANDLER ||
            requested == __uuidof(IAgileObject))
        {
            *out_object = this;
            AddRef();
            return S_OK;
        }
        if (requested == IID_IMarshal && marshaler != nullptr)
        {
            return marshaler->QueryInterface(requested, out_object);
        }
        *out_object = nullptr;
        return E_NOINTERFACE;
    }

    ULONG STDMETHODCALLTYPE AddRef() override
    {
        return ++references;
    }

    ULONG STDMETHODCALLTYPE Release() override
    {
        const ULONG remaining = --references;
        if (remaining == 0)
        {
            delete this;
        }
        return remaining;
    }

    virtual HRESULT STDMETHODCALLTYPE Invoke(void *operation, int status)
    {
        unsigned char cancelled = 0;
        const HRESULT result =
            status == 1 && operation != nullptr
                ? reach_uwp_call(operation, REACH_UWP_ASYNC_GET_RESULTS, &cancelled)
                : E_FAIL;
        const int32_t keep_open = status == 1 && SUCCEEDED(result) && cancelled != 0 ? 1 : 0;
        reach_uwp_post(REACH_UWP_MESSAGE_WINDOW_CLOSE_RESULT, (WPARAM)window,
                       MAKELPARAM(keep_open, token));
        return S_OK;
    }

  private:
    HWND window;
    uint16_t token;
    IUnknown *marshaler = nullptr;
    std::atomic<ULONG> references{1};
};

struct reach_uwp_sizing_broker : reach_uwp_receiver
{
    reach_uwp_sizing_broker() : reach_uwp_receiver(REACH_UWP_SIZING_BROKER)
    {
    }

    virtual HRESULT STDMETHODCALLTYPE TryResize(HWND window, SIZE size, int *out_resized)
    {
        *out_resized = size.cx > 0 && size.cy > 0 && size.cx <= SHRT_MAX && size.cy <= SHRT_MAX;
        if (*out_resized)
        {
            reach_uwp_post(REACH_UWP_MESSAGE_WINDOW_RESIZE, (WPARAM)window,
                           MAKELPARAM(size.cx, size.cy));
        }
        return S_OK;
    }

    virtual HRESULT STDMETHODCALLTYPE SetPreferredMinSize(HWND window, SIZE size)
    {
        LONG width = 0;
        LONG height = 0;
        if (size.cx != 0 || size.cy != 0)
        {
            width =
                std::max(REACH_UWP_MIN_WIDTH_FLOOR, std::min(REACH_UWP_MIN_LIMIT_CEILING, size.cx));
            height = std::max(REACH_UWP_MIN_HEIGHT_FLOOR,
                              std::min(REACH_UWP_MIN_LIMIT_CEILING, size.cy));
        }
        (void)SetPropW(window, REACH_UWP_MIN_WIDTH_PROP,
                       reinterpret_cast<HANDLE>(static_cast<intptr_t>(width)));
        (void)SetPropW(window, REACH_UWP_MIN_HEIGHT_PROP,
                       reinterpret_cast<HANDLE>(static_cast<intptr_t>(height)));
        reach_uwp_post(REACH_UWP_MESSAGE_WINDOW_MIN_SIZE, (WPARAM)window,
                       MAKELPARAM(width, height));
        return S_OK;
    }
    virtual HRESULT STDMETHODCALLTYPE Unused5()
    {
        return E_NOTIMPL;
    }
    virtual HRESULT STDMETHODCALLTYPE Unused6()
    {
        return E_NOTIMPL;
    }
    virtual HRESULT STDMETHODCALLTYPE Unused7()
    {
        return E_NOTIMPL;
    }
    virtual HRESULT STDMETHODCALLTYPE Unused8()
    {
        return E_NOTIMPL;
    }
    virtual HRESULT STDMETHODCALLTYPE Unused9()
    {
        return E_NOTIMPL;
    }
};

struct reach_uwp_full_screen_broker : reach_uwp_receiver
{
    reach_uwp_full_screen_broker() : reach_uwp_receiver(REACH_UWP_FULL_SCREEN_BROKER)
    {
    }

    virtual HRESULT STDMETHODCALLTYPE IsFullScreenMode(HWND window, int *out_full_screen)
    {
        if (out_full_screen == nullptr)
        {
            return E_POINTER;
        }
        *out_full_screen = reach_uwp_is_full_screen_tracked(window);
        return S_OK;
    }

    virtual HRESULT STDMETHODCALLTYPE TryEnterFullScreenMode(HWND window, int *out_entered)
    {
        if (out_entered == nullptr)
        {
            return E_POINTER;
        }
        const int entered = window != nullptr && IsWindow(window) ? 1 : 0;
        *out_entered = entered;
        if (entered)
        {
            reach_uwp_request_full_screen_sync(window, 1);
        }
        return S_OK;
    }

    virtual HRESULT STDMETHODCALLTYPE ExitFullScreenMode(HWND window)
    {
        reach_uwp_request_full_screen_sync(window, 0);
        return S_OK;
    }

    virtual HRESULT STDMETHODCALLTYPE ShowStandardSystemOverlays(HWND)
    {
        return S_OK;
    }

    virtual HRESULT STDMETHODCALLTYPE SetSystemOverlaysMode(HWND, int)
    {
        return S_OK;
    }

    virtual HRESULT STDMETHODCALLTYPE SetIsLightweightFullScreenModeAllowed(HWND, unsigned char)
    {
        return S_OK;
    }
};

struct reach_uwp_title_bar_broker : reach_uwp_receiver
{
    reach_uwp_title_bar_broker() : reach_uwp_receiver(REACH_UWP_TITLE_BAR_BROKER)
    {
    }

    virtual HRESULT STDMETHODCALLTYPE OnTitleBarColorUpdated(HWND window)
    {
        reach_uwp_post(REACH_UWP_MESSAGE_WINDOW_TITLE_BAR, (WPARAM)window,
                       REACH_UWP_TITLE_BAR_UPDATE_COLORS);
        return S_OK;
    }

    virtual HRESULT STDMETHODCALLTYPE OnTitleBarDrawnByAppUpdated(HWND window)
    {
        reach_uwp_post(REACH_UWP_MESSAGE_WINDOW_TITLE_BAR, (WPARAM)window,
                       REACH_UWP_TITLE_BAR_UPDATE_DRAWN_BY_APP);
        return S_OK;
    }

    virtual HRESULT STDMETHODCALLTYPE OnTitleBarHitTestVisualUpdated(HWND window)
    {
        reach_uwp_post(REACH_UWP_MESSAGE_WINDOW_TITLE_BAR, (WPARAM)window,
                       REACH_UWP_TITLE_BAR_UPDATE_DRAG_AREA);
        return S_OK;
    }

    virtual HRESULT STDMETHODCALLTYPE Unused6()
    {
        return E_NOTIMPL;
    }

    virtual HRESULT STDMETHODCALLTYPE Unused7()
    {
        return E_NOTIMPL;
    }

    virtual HRESULT STDMETHODCALLTYPE Unused8()
    {
        return E_NOTIMPL;
    }
};

struct reach_uwp_broker : reach_uwp_receiver
{
    reach_uwp_broker(reach_uwp_sizing_broker *sizing, reach_uwp_full_screen_broker *full_screen,
                     reach_uwp_title_bar_broker *title_bar)
        : reach_uwp_receiver(REACH_UWP_BROKER), sizing(sizing), full_screen(full_screen),
          title_bar(title_bar)
    {
    }

    virtual HRESULT STDMETHODCALLTYPE Unused3()
    {
        return E_NOTIMPL;
    }
    virtual HRESULT STDMETHODCALLTYPE Unused4()
    {
        return E_NOTIMPL;
    }
    virtual HRESULT STDMETHODCALLTYPE Unused5()
    {
        return E_NOTIMPL;
    }
    virtual HRESULT STDMETHODCALLTYPE Unused6()
    {
        return E_NOTIMPL;
    }
    virtual HRESULT STDMETHODCALLTYPE Unused7()
    {
        return E_NOTIMPL;
    }
    virtual HRESULT STDMETHODCALLTYPE Unused8()
    {
        return E_NOTIMPL;
    }
    virtual HRESULT STDMETHODCALLTYPE Unused9()
    {
        return E_NOTIMPL;
    }
    virtual HRESULT STDMETHODCALLTYPE Unused10()
    {
        return E_NOTIMPL;
    }
    virtual HRESULT STDMETHODCALLTYPE Unused11()
    {
        return E_NOTIMPL;
    }

    virtual HRESULT STDMETHODCALLTYPE GetService(REFGUID service, REFIID requested,
                                                 void **out_object)
    {
        *out_object = nullptr;
        if (service == REACH_UWP_SIZING_BROKER)
        {
            return sizing->QueryInterface(requested, out_object);
        }
        if (service == REACH_UWP_FULL_SCREEN_BROKER)
        {
            return full_screen->QueryInterface(requested, out_object);
        }
        if (service == REACH_UWP_TITLE_BAR_BROKER)
        {
            return title_bar->QueryInterface(requested, out_object);
        }
        reach_uwp_log_refused_service(service);
        return E_NOINTERFACE;
    }

    virtual HRESULT STDMETHODCALLTYPE Unused13()
    {
        return E_NOTIMPL;
    }

  private:
    reach_uwp_sizing_broker *sizing;
    reach_uwp_full_screen_broker *full_screen;
    reach_uwp_title_bar_broker *title_bar;
};

struct reach_uwp_broker_factory : reach_uwp_receiver
{
    explicit reach_uwp_broker_factory(reach_uwp_broker *broker)
        : reach_uwp_receiver(IID_IClassFactory), broker(broker)
    {
    }

    virtual HRESULT STDMETHODCALLTYPE CreateInstance(IUnknown *outer, REFIID requested,
                                                     void **out_object)
    {
        *out_object = nullptr;
        return outer != nullptr ? CLASS_E_NOAGGREGATION
                                : broker->QueryInterface(requested, out_object);
    }

    virtual HRESULT STDMETHODCALLTYPE LockServer(BOOL)
    {
        return S_OK;
    }

  private:
    reach_uwp_broker *broker;
};

struct reach_uwp_frame_handler : reach_uwp_receiver
{
    reach_uwp_frame_handler() : reach_uwp_receiver(REACH_UWP_FRAME_EVENTS)
    {
    }

    virtual HRESULT STDMETHODCALLTYPE OnPositionChanged(void *frame)
    {
        post(REACH_UWP_MESSAGE_FRAME_LAYOUT, frame, 0);
        return S_OK;
    }

    virtual HRESULT STDMETHODCALLTYPE OnCommand(void *frame, const GUID *command, DWORD)
    {
        post(REACH_UWP_MESSAGE_FRAME_COMMAND, frame, (LPARAM)command->Data1);
        return S_OK;
    }

    virtual HRESULT STDMETHODCALLTYPE OnChromeOffsetsChanged(void *frame)
    {
        post(REACH_UWP_MESSAGE_FRAME_LAYOUT, frame, 0);
        return S_OK;
    }

  private:
    static void post(UINT message, void *frame, LPARAM value)
    {
        HWND window = nullptr;
        if (SUCCEEDED(reach_uwp_call(frame, REACH_UWP_FRAME_GET_WINDOW, &window)))
        {
            reach_uwp_post(message, (WPARAM)window, value);
        }
    }
};

static HRESULT reach_uwp_factory(const wchar_t *name, const IID &interface_id, void **out_factory)
{
    HSTRING text = nullptr;
    HRESULT result = WindowsCreateString(name, (UINT32)wcslen(name), &text);
    if (SUCCEEDED(result))
    {
        result = RoGetActivationFactory(text, interface_id, out_factory);
        WindowsDeleteString(text);
    }
    return result;
}

static HRESULT reach_uwp_create_manager(void)
{
    typedef HRESULT(WINAPI * create_session)(void **);
    const HMODULE core_messaging =
        LoadLibraryExW(L"CoreMessaging.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    const auto create =
        core_messaging != nullptr
            ? reinterpret_cast<create_session>(GetProcAddress(core_messaging, "CoreUICreate"))
            : nullptr;
    void *lifecycle = nullptr;
    HRESULT result =
        reach_uwp_check("session", create != nullptr ? create(&reach_uwp_session) : E_NOTIMPL);
    if (SUCCEEDED(result))
    {
        result = reach_uwp_check(
            "window statics",
            reach_uwp_factory(L"Windows.Internal.ApplicationModel.WindowManagement.WindowInProc",
                              REACH_UWP_WINDOW_STATICS, &reach_uwp_windows));
    }
    if (SUCCEEDED(result))
    {
        result = reach_uwp_check("window watcher",
                                 reach_uwp_call(reach_uwp_windows,
                                                REACH_UWP_WINDOW_STATICS_CREATE_WATCHER,
                                                &reach_uwp_window_watcher));
    }
    if (SUCCEEDED(result))
    {
        result = reach_uwp_check(
            "model statics",
            reach_uwp_factory(
                L"Windows.Internal.ApplicationModel.WindowManagement.UniversalAppModelInProc",
                REACH_UWP_MODEL_STATICS, &reach_uwp_model));
    }
    if (SUCCEEDED(result))
    {
        result = reach_uwp_check(
            "lifecycle statics",
            reach_uwp_factory(L"Windows.Internal.Shell.UwpWindowLifecycleManagement."
                              L"UwpWindowLifecycleManager",
                              REACH_UWP_LIFECYCLE_STATICS, &lifecycle));
    }
    if (SUCCEEDED(result))
    {
        result = reach_uwp_check("lifecycle host",
                                 reach_uwp_call(lifecycle, REACH_UWP_LIFECYCLE_HOST_MANAGER));
    }
    if (SUCCEEDED(result))
    {
        result = reach_uwp_check(
            "lifecycle manager",
            reach_uwp_call(lifecycle, REACH_UWP_LIFECYCLE_GET_MANAGER, &reach_uwp_manager));
    }
    if (SUCCEEDED(result))
    {
        result = reach_uwp_check("lifecycle watcher",
                                 reach_uwp_call(reach_uwp_manager, REACH_UWP_MANAGER_CREATE_WATCHER,
                                                &reach_uwp_watcher));
    }
    return result;
}

static DWORD WINAPI reach_uwp_session_thread(void *)
{
    HRESULT result =
        reach_uwp_check("session apartment", CoInitializeEx(nullptr, COINIT_MULTITHREADED));
    if (SUCCEEDED(result))
    {
        result = reach_uwp_create_manager();
    }
    if (FAILED(result))
    {
        reach_uwp_end("windows app manager unavailable");
    }
    SetEvent(reach_uwp_ready);
    (void)reach_uwp_call(reach_uwp_session, REACH_UWP_SESSION_RUN);
    reach_uwp_end("session loop ended");
}

static void reach_uwp_accept_requests(void)
{
    if (reach_uwp_accepts_requests)
    {
        return;
    }
    reach_uwp_accepts_requests = 1;
    INT64 token = 0;
    void *model_watcher = nullptr;
    HRESULT result = reach_uwp_check("model watcher",
                                     static_cast<IUnknown *>(reach_uwp_window_watcher)
                                         ->QueryInterface(REACH_UWP_MODEL_WATCHER, &model_watcher));
    const struct
    {
        int32_t slot;
        reach_uwp_receiver *handler;
    } requests[] = {
        {REACH_UWP_MODEL_WATCHER_ADD_SHOW,
         new reach_uwp_request_handler(REACH_UWP_SHOW_HANDLER, REACH_UWP_MESSAGE_WINDOW_SHOW)},
        {REACH_UWP_MODEL_WATCHER_ADD_CONSOLIDATE,
         new reach_uwp_request_handler(REACH_UWP_CONSOLIDATE_HANDLER,
                                       REACH_UWP_MESSAGE_WINDOW_CLOSE)},
        {REACH_UWP_MODEL_WATCHER_ADD_SWITCH, new reach_uwp_switch_handler()}};
    for (const auto &entry : requests)
    {
        if (SUCCEEDED(result))
        {
            result = reach_uwp_check("window request handler",
                                     reach_uwp_call(model_watcher, entry.slot,
                                                    static_cast<void *>(entry.handler), &token));
        }
    }
    reach_uwp_release(&model_watcher);
}

static HRESULT reach_uwp_start_watching(void)
{
    INT64 token = 0;
    HRESULT result =
        reach_uwp_check("window watcher start",
                        reach_uwp_call(reach_uwp_window_watcher, REACH_UWP_WINDOW_WATCHER_START));
    const struct
    {
        int32_t slot;
        reach_uwp_receiver *handler;
    } handlers[] = {
        {REACH_UWP_WATCHER_ADD_ADDED,
         new reach_uwp_app_handler(REACH_UWP_ADDED_HANDLER, REACH_UWP_MESSAGE_APP)},
        {REACH_UWP_WATCHER_ADD_REMOVED,
         new reach_uwp_app_handler(REACH_UWP_REMOVED_HANDLER, REACH_UWP_MESSAGE_APP_REMOVED)},
        {REACH_UWP_WATCHER_ADD_ACTIVATION, new reach_uwp_activation_handler()},
        {REACH_UWP_WATCHER_ADD_WINDOW_CREATED,
         new reach_uwp_app_handler(REACH_UWP_ADDED_HANDLER, REACH_UWP_MESSAGE_APP)}};
    for (const auto &entry : handlers)
    {
        if (SUCCEEDED(result))
        {
            result = reach_uwp_check("app watcher handler",
                                     reach_uwp_call(reach_uwp_watcher, entry.slot,
                                                    static_cast<void *>(entry.handler), &token));
        }
    }
    return SUCCEEDED(result)
               ? reach_uwp_check("app watcher start",
                                 reach_uwp_call(reach_uwp_watcher, REACH_UWP_WATCHER_START))
               : result;
}

static HRESULT reach_uwp_offer_broker(void)
{
    DWORD cookie = 0;
    auto *broker =
        new reach_uwp_broker(new reach_uwp_sizing_broker(), new reach_uwp_full_screen_broker(),
                             new reach_uwp_title_bar_broker());
    return reach_uwp_check(
        "shell broker",
        CoRegisterClassObject(REACH_UWP_BROKER_CLASS,
                              reinterpret_cast<IUnknown *>(new reach_uwp_broker_factory(broker)),
                              CLSCTX_LOCAL_SERVER, REGCLS_MULTIPLEUSE, &cookie));
}

static HANDLE reach_uwp_open_process(HWND window)
{
    DWORD process_id = 0;
    GetWindowThreadProcessId(window, &process_id);
    return OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION | SYNCHRONIZE, FALSE, process_id);
}

static DWORD reach_uwp_process(HWND window)
{
    DWORD process_id = 0;
    GetWindowThreadProcessId(window, &process_id);
    return process_id;
}

static int32_t reach_uwp_process_is_open(DWORD process_id)
{
    for (const auto &entry : reach_uwp_apps)
    {
        if (entry.second.shown && reach_uwp_process(entry.first) == process_id)
        {
            return 1;
        }
    }
    return 0;
}

static int32_t reach_uwp_is_other_app(DWORD process_id, const wchar_t *package, const wchar_t *app)
{
    HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, process_id);
    if (process == nullptr)
    {
        return 0;
    }
    wchar_t other_package[PACKAGE_FULL_NAME_MAX_LENGTH + 1] = {};
    wchar_t other_app[APPLICATION_USER_MODEL_ID_MAX_LENGTH] = {};
    UINT32 package_length = ARRAYSIZE(other_package);
    UINT32 app_length = ARRAYSIZE(other_app);
    const int32_t other =
        GetPackageFullName(process, &package_length, other_package) == ERROR_SUCCESS &&
        _wcsicmp(package, other_package) == 0 &&
        (GetApplicationUserModelId(process, &app_length, other_app) != ERROR_SUCCESS ||
         _wcsicmp(app, other_app) != 0);
    CloseHandle(process);
    return other;
}

static int32_t reach_uwp_shares_package(const reach_uwp_ending *ending)
{
    wchar_t app[APPLICATION_USER_MODEL_ID_MAX_LENGTH] = {};
    UINT32 length = ARRAYSIZE(app);
    HANDLE processes = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (processes == INVALID_HANDLE_VALUE ||
        GetApplicationUserModelId(ending->process, &length, app) != ERROR_SUCCESS)
    {
        if (processes != INVALID_HANDLE_VALUE)
        {
            CloseHandle(processes);
        }
        return 1;
    }
    int32_t shared = 0;
    PROCESSENTRY32W entry = {sizeof(entry)};
    for (BOOL found = Process32FirstW(processes, &entry); found && !shared;
         found = Process32NextW(processes, &entry))
    {
        shared = _wcsicmp(entry.szExeFile, L"RuntimeBroker.exe") != 0 &&
                 reach_uwp_is_other_app(entry.th32ProcessID, ending->package, app);
    }
    CloseHandle(processes);
    return shared;
}

static int32_t reach_uwp_package_is_open(const wchar_t *package)
{
    for (const auto &entry : reach_uwp_apps)
    {
        wchar_t name[PACKAGE_FULL_NAME_MAX_LENGTH + 1] = {};
        UINT32 length = ARRAYSIZE(name);
        HANDLE process = entry.second.shown ? reach_uwp_open_process(entry.first) : nullptr;
        const int32_t open = process != nullptr &&
                             GetPackageFullName(process, &length, name) == ERROR_SUCCESS &&
                             _wcsicmp(name, package) == 0;
        if (process != nullptr)
        {
            CloseHandle(process);
        }
        if (open)
        {
            return 1;
        }
    }
    return 0;
}

static void CALLBACK reach_uwp_suspend_on_worker(PTP_CALLBACK_INSTANCE, void *context)
{
    reach_uwp_ending *ending = static_cast<reach_uwp_ending *>(context);
    ending->shares_package = reach_uwp_shares_package(ending);
    (void)reach_uwp_check("app suspend", reach_uwp_packages->Suspend(ending->package));
    reach_uwp_post(REACH_UWP_MESSAGE_APP_SUSPENDED, reinterpret_cast<WPARAM>(context), 0);
}

static void reach_uwp_on_app_suspended(reach_uwp_ending *ending)
{
    if (reach_uwp_waiting_launches > 0)
    {
        reach_uwp_post(REACH_UWP_MESSAGE_APP_SUSPENDED, reinterpret_cast<WPARAM>(ending), 0);
        return;
    }
    if (reach_uwp_process_is_open(ending->process_id))
    {
        (void)reach_uwp_check("app resume", reach_uwp_packages->Resume(ending->package));
    }
    else if (ending->shares_package || reach_uwp_package_is_open(ending->package))
    {
        (void)TerminateProcess(ending->process, 0);
        (void)reach_uwp_check("app resume", reach_uwp_packages->Resume(ending->package));
        reach_uwp_log(0, "app ended alone process=%lu package=%ls", ending->process_id,
                      ending->package);
    }
    else
    {
        (void)reach_uwp_check("app end",
                              reach_uwp_packages->TerminateAllProcesses(ending->package));
        reach_uwp_log(0, "app ended package=%ls", ending->package);
    }
    reach_uwp_ending_processes.erase(ending->process_id);
    CloseHandle(ending->process);
    delete ending;
}

static void reach_uwp_end_closed_process(DWORD process_id)
{
    if (process_id == 0 || reach_uwp_process_is_open(process_id) ||
        reach_uwp_ending_processes.count(process_id) != 0)
    {
        return;
    }
    if (reach_uwp_packages == nullptr &&
        FAILED(reach_uwp_check("package settings",
                               CoCreateInstance(CLSID_PackageDebugSettings, nullptr, CLSCTX_ALL,
                                                IID_PPV_ARGS(&reach_uwp_packages)))))
    {
        return;
    }
    auto *ending = new reach_uwp_ending{};
    UINT32 length = ARRAYSIZE(ending->package);
    ending->process_id = process_id;
    ending->process =
        OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION | PROCESS_TERMINATE, FALSE, process_id);
    if (ending->process == nullptr ||
        GetPackageFullName(ending->process, &length, ending->package) != ERROR_SUCCESS ||
        !TrySubmitThreadpoolCallback(reach_uwp_suspend_on_worker, ending, nullptr))
    {
        reach_uwp_log(1, "closed app kept process=%lu error=%lu", process_id, GetLastError());
        if (ending->process != nullptr)
        {
            CloseHandle(ending->process);
        }
        delete ending;
        return;
    }
    reach_uwp_ending_processes.insert(process_id);
}

static int32_t reach_uwp_is_app(HWND window)
{
    typedef LONG(WINAPI * get_windowing_model)(HANDLE, int *);
    static const auto windowing_model = reinterpret_cast<get_windowing_model>(
        GetProcAddress(GetModuleHandleW(L"kernelbase.dll"), "AppPolicyGetWindowingModel"));
    static const wchar_t *const system_surfaces[] = {
        L"TextInputHost.exe", L"ShellExperienceHost.exe", L"StartMenuExperienceHost.exe",
        L"SearchHost.exe", L"LockApp.exe"};

    wchar_t class_name[64] = {};
    GetClassNameW(window, class_name, ARRAYSIZE(class_name));
    if (wcscmp(class_name, L"Windows.UI.Core.CoreWindow") != 0)
    {
        return 0;
    }

    HANDLE process = reach_uwp_open_process(window);
    HANDLE token = nullptr;
    wchar_t path[MAX_PATH] = {};
    DWORD length = MAX_PATH;
    int model = -1;
    LONG error = ERROR_ACCESS_DENIED;
    if (process != nullptr && QueryFullProcessImageNameW(process, 0, path, &length) &&
        OpenProcessToken(process, TOKEN_QUERY, &token))
    {
        error = windowing_model != nullptr ? windowing_model(token, &model) : ERROR_PROC_NOT_FOUND;
        CloseHandle(token);
    }
    if (process != nullptr)
    {
        CloseHandle(process);
    }
    if (error != ERROR_SUCCESS || model != REACH_UWP_WINDOWING_MODEL_UNIVERSAL)
    {
        return 0;
    }

    const wchar_t *name = wcsrchr(path, L'\\');
    name = name != nullptr ? name + 1 : path;
    for (const wchar_t *surface : system_surfaces)
    {
        if (_wcsicmp(name, surface) == 0)
        {
            return 0;
        }
    }
    return 1;
}

static void *reach_uwp_open_model(HWND window)
{
    void *item = nullptr;
    void *base = nullptr;
    void *model = nullptr;
    HRESULT result = reach_uwp_call(reach_uwp_windows, REACH_UWP_WINDOW_STATICS_GET_WINDOW,
                                    (UINT32)(uintptr_t)window, &item);
    if (SUCCEEDED(result) && item != nullptr)
    {
        result = reach_uwp_call(item, REACH_UWP_WINDOW_GET_MODEL, &base);
    }
    if (SUCCEEDED(result) && base != nullptr)
    {
        result = static_cast<IUnknown *>(base)->QueryInterface(REACH_UWP_APP_MODEL, &model);
    }
    (void)reach_uwp_check("app model", result);
    reach_uwp_release(&base);
    reach_uwp_release(&item);
    return model;
}

static int32_t reach_uwp_can_handle_close(HWND window)
{
    void *model = reach_uwp_open_model(window);
    unsigned char can_handle = 0;
    if (model != nullptr)
    {
        (void)reach_uwp_check(
            "close policy",
            reach_uwp_call(model, REACH_UWP_APP_MODEL_GET_CAN_HANDLE_CLOSE, &can_handle));
        reach_uwp_release(&model);
    }
    return can_handle != 0 ? 1 : 0;
}

static int32_t reach_uwp_opens_own_window(HWND window)
{
    void *model = reach_uwp_open_model(window);
    unsigned char own_activation = 0;
    if (model != nullptr)
    {
        (void)reach_uwp_check(
            "activation policy",
            reach_uwp_call(model, REACH_UWP_APP_MODEL_GET_OWN_ACTIVATION, &own_activation));
        reach_uwp_release(&model);
    }
    return own_activation ||
           GetPropW(window, L"Windows.ImmersiveShell.DisableShowingMainViewOnActivation") !=
               nullptr;
}

static SIZE reach_uwp_clamp_min_size(SIZE size)
{
    return {std::max(REACH_UWP_MIN_WIDTH_FLOOR, std::min(REACH_UWP_MIN_LIMIT_CEILING, size.cx)),
            std::max(REACH_UWP_MIN_HEIGHT_FLOOR, std::min(REACH_UWP_MIN_LIMIT_CEILING, size.cy))};
}

static SIZE reach_uwp_minimum_size(HWND window)
{
    const auto wanted = reach_uwp_wanted_min_sizes.find(window);
    if (wanted != reach_uwp_wanted_min_sizes.end() && wanted->second.cx > 0 &&
        wanted->second.cy > 0)
    {
        return reach_uwp_clamp_min_size(wanted->second);
    }
    const LONG prop_x =
        static_cast<LONG>(reinterpret_cast<intptr_t>(GetPropW(window, REACH_UWP_MIN_WIDTH_PROP)));
    const LONG prop_y =
        static_cast<LONG>(reinterpret_cast<intptr_t>(GetPropW(window, REACH_UWP_MIN_HEIGHT_PROP)));
    if (prop_x > 0 && prop_y > 0)
    {
        return reach_uwp_clamp_min_size({prop_x, prop_y});
    }
    void *model = reach_uwp_open_model(window);
    reach_uwp_size size = {};
    if (model != nullptr)
    {
        (void)reach_uwp_call(model, REACH_UWP_APP_MODEL_GET_MIN_SIZE, &size);
        reach_uwp_release(&model);
    }
    if (size.width >= 1.0f && size.height >= 1.0f)
    {
        return reach_uwp_clamp_min_size({(LONG)size.width, (LONG)size.height});
    }
    return REACH_UWP_DEFAULT_MIN_SIZE;
}

static void reach_uwp_apply_minimum_size(const reach_uwp_app *app)
{
    if (app == nullptr || app->frame == nullptr)
    {
        return;
    }
    const SIZE minimum = reach_uwp_minimum_size(app->window);
    (void)reach_uwp_check("frame minimum size",
                          reach_uwp_call(app->frame, REACH_UWP_FRAME_SET_MINIMUM_SIZE, &minimum));
    if (app->shown && !app->full_screen && !IsIconic(app->frame_window) &&
        !IsZoomed(app->frame_window))
    {
        (void)reach_uwp_check("frame size constraints",
                              reach_uwp_call(app->frame, REACH_UWP_FRAME_ENSURE_SIZE_CONSTRAINTS));
    }
}

static void reach_uwp_on_window_min_size(HWND window, SIZE size)
{
    if (size.cx > 0 && size.cy > 0)
    {
        reach_uwp_wanted_min_sizes[window] = size;
    }
    else
    {
        reach_uwp_wanted_min_sizes.erase(window);
    }
    const auto entry = reach_uwp_apps.find(window);
    if (entry != reach_uwp_apps.end())
    {
        reach_uwp_apply_minimum_size(&entry->second);
    }
}

static int32_t reach_uwp_launch_full_screen(HWND window)
{
    void *model = reach_uwp_open_model(window);
    int mode = 0;
    unsigned char full_screen = 0;
    if (model != nullptr)
    {
        (void)reach_uwp_call(model, REACH_UWP_APP_MODEL_GET_LAUNCH_MODE, &mode);
        (void)reach_uwp_call(model, REACH_UWP_APP_MODEL_GET_FULL_SCREEN, &full_screen);
        reach_uwp_release(&model);
    }
    return mode == REACH_UWP_LAUNCH_MODE_FULL_SCREEN || full_screen != 0 ? 1 : 0;
}

static int32_t reach_uwp_launch_size(HWND window, SIZE *out_size)
{
    void *model = reach_uwp_open_model(window);
    reach_uwp_size size = {};
    int mode = 0;
    if (model != nullptr)
    {
        (void)reach_uwp_check("launch mode",
                              reach_uwp_call(model, REACH_UWP_APP_MODEL_GET_LAUNCH_MODE, &mode));
        (void)reach_uwp_check("launch size",
                              reach_uwp_call(model, REACH_UWP_APP_MODEL_GET_LAUNCH_SIZE, &size));
        reach_uwp_release(&model);
    }
    if (mode != REACH_UWP_LAUNCH_MODE_PREFERRED_SIZE || size.width < 1 || size.height < 1)
    {
        return 0;
    }
    *out_size = {(LONG)size.width, (LONG)size.height};
    return 1;
}

static void reach_uwp_find_context(reach_uwp_app *app)
{
    HRESULT result = reach_uwp_call(reach_uwp_manager, REACH_UWP_MANAGER_GET_WINDOW_CONTEXT,
                                    (INT64)(intptr_t)app->window, &app->context);
    if (SUCCEEDED(result) && app->context != nullptr)
    {
        result = reach_uwp_call(app->context, REACH_UWP_CONTEXT_GET_ID, &app->id);
    }
    (void)reach_uwp_check("app context", result);
}

static void reach_uwp_set_visible(reach_uwp_app *app, int32_t visible)
{
    if (app->visible == visible)
    {
        return;
    }
    app->visible = visible;
    if (app->context == nullptr)
    {
        reach_uwp_find_context(app);
    }
    if (app->context != nullptr)
    {
        (void)reach_uwp_check(
            "app visibility",
            reach_uwp_call(app->context, REACH_UWP_CONTEXT_SET_VISIBLE, (int)visible));
    }
    const UINT32 window_id = (UINT32)(uintptr_t)app->window;
    void *operation = nullptr;
    (void)reach_uwp_check("window visibility",
                          reach_uwp_call(reach_uwp_windows, REACH_UWP_WINDOW_STATICS_SET_VISIBILITY,
                                         window_id, (int)visible, &operation));
    reach_uwp_release(&operation);
    if (SUCCEEDED(reach_uwp_check("model visibility",
                                  reach_uwp_call(reach_uwp_model, REACH_UWP_MODEL_SET_VISIBILITY,
                                                 window_id, (int)visible, &operation))))
    {
        reach_uwp_accept_requests();
    }
    reach_uwp_release(&operation);
}

static void reach_uwp_push_bounds(HWND window, const RECT *wanted)
{
    reach_uwp_bounds bounds = {(float)wanted->left, (float)wanted->top,
                               (float)(wanted->right - wanted->left),
                               (float)(wanted->bottom - wanted->top)};
    void *batch = nullptr;
    const UINT32 window_id = (UINT32)(uintptr_t)window;
    (void)reach_uwp_check(
        "bounds batch",
        reach_uwp_call(reach_uwp_model, REACH_UWP_MODEL_BEGIN_BOUNDS, window_id, 0, &batch));
    (void)reach_uwp_check(
        "bounds", reach_uwp_call(reach_uwp_model, REACH_UWP_MODEL_SET_BOUNDS, window_id, &bounds));
    (void)reach_uwp_check(
        "visible bounds",
        reach_uwp_call(reach_uwp_model, REACH_UWP_MODEL_SET_VISIBLE_BOUNDS, window_id, &bounds));
    if (batch != nullptr)
    {
        (void)reach_uwp_check("bounds commit", reach_uwp_call(batch, REACH_UWP_BOUNDS_COMMIT));
        reach_uwp_release(&batch);
    }
}

static void reach_uwp_send_bounds(reach_uwp_app *app, const RECT *wanted)
{
    app->sent = *wanted;
    app->resize_in_flight = app->location_hook != nullptr ? 1 : 0;
    if (!SetWindowPos(app->window, nullptr, wanted->left, wanted->top, wanted->right - wanted->left,
                      wanted->bottom - wanted->top,
                      SWP_NOZORDER | SWP_NOACTIVATE | SWP_ASYNCWINDOWPOS))
    {
        app->resize_in_flight = 0;
        (void)reach_uwp_check("app placement", HRESULT_FROM_WIN32(GetLastError()));
    }
    if (!app->resize_in_flight)
    {
        app->pushed = *wanted;
        reach_uwp_push_bounds(app->window, wanted);
    }
}

static void reach_uwp_commit_bounds(reach_uwp_app *app)
{
    if (!app->shown || !IsWindow(app->window) || IsIconic(app->frame_window))
    {
        return;
    }
    if (app->wanted.right <= app->wanted.left || app->wanted.bottom <= app->wanted.top)
    {
        return;
    }
    RECT current = {};
    if (!GetWindowRect(app->window, &current))
    {
        return;
    }
    MapWindowPoints(nullptr, app->frame_window, reinterpret_cast<POINT *>(&current), 2);
    if (current.right <= current.left || current.bottom <= current.top)
    {
        return;
    }
    if (EqualRect(&current, &app->wanted))
    {
        app->resize_in_flight = 0;
        if (!EqualRect(&app->pushed, &app->wanted))
        {
            app->pushed = app->wanted;
            reach_uwp_push_bounds(app->window, &app->wanted);
        }
        return;
    }
    if (!EqualRect(&app->sent, &app->wanted))
    {
        reach_uwp_send_bounds(app, &app->wanted);
    }
}

static void reach_uwp_layout(reach_uwp_app *app)
{
    if (!app->shown || !IsWindow(app->window))
    {
        return;
    }
    if (IsIconic(app->frame_window))
    {
        reach_uwp_set_visible(app, 0);
        return;
    }
    reach_uwp_set_visible(app, 1);
    RECT outer = {};
    if (GetWindowRect(app->frame_window, &outer))
    {
        app->corner = {outer.left, outer.top};
    }

    RECT offsets = {};
    RECT client = {};
    RECT current = {};
    int drawn_by_app = 0;
    if (FAILED(reach_uwp_call(app->frame, REACH_UWP_FRAME_GET_OFFSETS, &offsets)) ||
        FAILED(reach_uwp_call(app->frame, REACH_UWP_FRAME_GET_DRAWN_BY_APP, &drawn_by_app)) ||
        !GetClientRect(app->frame_window, &client) || !GetWindowRect(app->window, &current))
    {
        return;
    }
    const RECT wanted = app->full_screen
                            ? RECT{0, 0, client.right, client.bottom}
                            : RECT{offsets.left, drawn_by_app ? 0 : offsets.top,
                                   client.right - offsets.right, client.bottom - offsets.bottom};
    if (wanted.right <= wanted.left || wanted.bottom <= wanted.top)
    {
        return;
    }
    MapWindowPoints(nullptr, app->frame_window, reinterpret_cast<POINT *>(&current), 2);
    if (!app->full_screen && !IsZoomed(app->frame_window) &&
        !reach_window_is_snapped(app->frame_window))
    {
        const int dpi = (int)GetDpiForWindow(app->frame_window);
        app->size = {MulDiv(wanted.right - wanted.left, USER_DEFAULT_SCREEN_DPI, dpi),
                     MulDiv(wanted.bottom, USER_DEFAULT_SCREEN_DPI, dpi)};
    }
    app->wanted = wanted;
    if (EqualRect(&current, &wanted))
    {
        app->resize_in_flight = 0;
        if (!EqualRect(&app->pushed, &wanted))
        {
            app->pushed = wanted;
            reach_uwp_push_bounds(app->window, &wanted);
        }
        return;
    }
    if (!app->resize_in_flight)
    {
        reach_uwp_send_bounds(app, &wanted);
    }
}

static void reach_uwp_take_foreground(HWND window)
{
    (void)reach_uwp_check("foreground permission",
                          reach_uwp_ask_reach(REACH_UWP_HOST_COMMAND_ALLOW_FOREGROUND, nullptr, 1));
    if (!SetForegroundWindow(window))
    {
        reach_uwp_log(1, "foreground refused");
    }
}

static void reach_uwp_set_full_screen(reach_uwp_app *app, int32_t enabled, int32_t layout_after);

static void reach_uwp_present(reach_uwp_app *app)
{
    const int32_t first_show = !app->was_shown;
    app->shown = 1;
    app->was_shown = 1;
    if (!app->full_screen && (reach_uwp_is_full_screen_tracked(app->window) ||
                              (first_show && reach_uwp_launch_full_screen(app->window))))
    {
        reach_uwp_set_full_screen(app, 1, 0);
    }
    app->pushed = {};
    app->wanted = {};
    app->sent = {};
    app->resize_in_flight = 0;
    reach_uwp_layout(app);
    (void)reach_uwp_check("app uncloak",
                          reach_uwp_ask_reach(REACH_UWP_HOST_COMMAND_CLOAK, app->window, 0));
    (void)reach_uwp_check("frame uncloak",
                          reach_uwp_ask_reach(REACH_UWP_HOST_COMMAND_CLOAK, app->frame_window, 0));
    reach_uwp_take_foreground(app->frame_window);
}

static int32_t reach_uwp_application_id(HWND window, wchar_t *out_id)
{
    UINT32 length = APPLICATION_USER_MODEL_ID_MAX_LENGTH;
    HANDLE process = reach_uwp_open_process(window);
    const int32_t found =
        process != nullptr && GetApplicationUserModelId(process, &length, out_id) == ERROR_SUCCESS;
    if (process != nullptr)
    {
        CloseHandle(process);
    }
    return found;
}

static int32_t reach_uwp_remembered_size(HWND window, SIZE *out_size)
{
    wchar_t id[APPLICATION_USER_MODEL_ID_MAX_LENGTH] = {};
    SIZE size = {};
    DWORD bytes = sizeof(size);
    if (!reach_uwp_application_id(window, id) ||
        RegGetValueW(HKEY_CURRENT_USER, REACH_UWP_SIZES_KEY, id, RRF_RT_REG_BINARY, nullptr, &size,
                     &bytes) != ERROR_SUCCESS ||
        bytes != sizeof(size) || size.cx <= 0 || size.cy <= 0 || size.cx > SHRT_MAX ||
        size.cy > SHRT_MAX)
    {
        return 0;
    }
    *out_size = size;
    return 1;
}

static SIZE reach_uwp_add_title_bar(const reach_uwp_app *app, SIZE content)
{
    RECT offsets = {};
    int drawn_by_app = 0;
    (void)reach_uwp_check("frame offsets",
                          reach_uwp_call(app->frame, REACH_UWP_FRAME_GET_OFFSETS, &offsets));
    (void)reach_uwp_check(
        "frame drawn by app",
        reach_uwp_call(app->frame, REACH_UWP_FRAME_GET_DRAWN_BY_APP, &drawn_by_app));
    const int dpi = (int)GetDpiForWindow(app->frame_window);
    return {content.cx,
            content.cy + (drawn_by_app ? 0 : MulDiv(offsets.top, USER_DEFAULT_SCREEN_DPI, dpi))};
}

static void reach_uwp_remember_size(const reach_uwp_app *app)
{
    wchar_t id[APPLICATION_USER_MODEL_ID_MAX_LENGTH] = {};
    SIZE size = app->size;
    SIZE content = {};
    if (reach_uwp_launch_size(app->window, &content))
    {
        size = reach_uwp_add_title_bar(app, content);
    }
    if (size.cx > 0 && size.cy > 0 && reach_uwp_application_id(app->window, id))
    {
        (void)reach_uwp_check("window size saving", HRESULT_FROM_WIN32(RegSetKeyValueW(
                                                        HKEY_CURRENT_USER, REACH_UWP_SIZES_KEY, id,
                                                        REG_BINARY, &size, sizeof(size))));
    }
}

static void reach_uwp_remember_open_sizes(HWND window)
{
    DWORD process_id = 0;
    GetWindowThreadProcessId(window, &process_id);
    for (const auto &entry : reach_uwp_apps)
    {
        DWORD other_id = 0;
        GetWindowThreadProcessId(entry.first, &other_id);
        if (entry.second.shown && other_id == process_id)
        {
            reach_uwp_remember_size(&entry.second);
        }
    }
}

static SIZE reach_uwp_frame_size(const reach_uwp_app *app, SIZE size)
{
    const int dpi = (int)GetDpiForWindow(app->frame_window);
    RECT offsets = {};
    RECT outer = {};
    RECT client = {};
    (void)reach_uwp_check("frame offsets",
                          reach_uwp_call(app->frame, REACH_UWP_FRAME_GET_OFFSETS, &offsets));
    GetWindowRect(app->frame_window, &outer);
    GetClientRect(app->frame_window, &client);
    return {MulDiv(size.cx, dpi, USER_DEFAULT_SCREEN_DPI) + offsets.left + offsets.right +
                (outer.right - outer.left) - client.right,
            MulDiv(size.cy, dpi, USER_DEFAULT_SCREEN_DPI) + offsets.bottom +
                (outer.bottom - outer.top) - client.bottom};
}

static RECT reach_uwp_work_area(HMONITOR monitor)
{
    MONITORINFO info = {};
    info.cbSize = sizeof(info);
    GetMonitorInfoW(monitor, &info);
    return info.rcWork;
}

static RECT reach_uwp_monitor_area(HMONITOR monitor)
{
    MONITORINFO info = {};
    info.cbSize = sizeof(info);
    GetMonitorInfoW(monitor, &info);
    return info.rcMonitor;
}

static SIZE reach_uwp_first_size(const reach_uwp_app *app, const RECT *work)
{
    const LONG room_x = work->right - work->left;
    const LONG room_y = work->bottom - work->top;
    SIZE content = {};
    SIZE size = {};
    const auto wanted = reach_uwp_wanted_sizes.find(app->window);
    reach_uwp_remember_open_sizes(app->window);
    if (wanted != reach_uwp_wanted_sizes.end())
    {
        size = reach_uwp_frame_size(app, reach_uwp_add_title_bar(app, wanted->second));
        reach_uwp_wanted_sizes.erase(wanted);
    }
    else if (reach_uwp_launch_size(app->window, &content))
    {
        size = reach_uwp_frame_size(app, reach_uwp_add_title_bar(app, content));
    }
    else if (reach_uwp_remembered_size(app->window, &content))
    {
        const SIZE minimum = reach_uwp_add_title_bar(app, reach_uwp_minimum_size(app->window));
        content.cx = std::max(content.cx, minimum.cx);
        content.cy = std::max(content.cy, minimum.cy);
        size = reach_uwp_frame_size(app, content);
    }
    else
    {
        for (const SIZE &standard : REACH_UWP_DEFAULT_SIZES)
        {
            size = reach_uwp_frame_size(app, reach_uwp_add_title_bar(app, standard));
            if (size.cx <= room_x && size.cy <= room_y)
            {
                break;
            }
        }
    }
    return {std::min(size.cx, room_x), std::min(size.cy, room_y)};
}

static int32_t reach_uwp_corner_taken(const reach_uwp_app *placed, POINT corner, LONG step)
{
    for (const auto &entry : reach_uwp_apps)
    {
        const reach_uwp_app *app = &entry.second;
        if (app->shown && app->window != placed->window && labs(app->corner.x - corner.x) < step &&
            labs(app->corner.y - corner.y) < step)
        {
            return 1;
        }
    }
    return 0;
}

static void reach_uwp_place_frame(const reach_uwp_app *app)
{
    POINT cursor = {};
    GetCursorPos(&cursor);
    const RECT work = reach_uwp_work_area(MonitorFromPoint(cursor, MONITOR_DEFAULTTOPRIMARY));
    (void)SetWindowPos(app->frame_window, nullptr, work.left, work.top, 0, 0,
                       SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);

    const SIZE size = reach_uwp_first_size(app, &work);
    const LONG step = MulDiv(REACH_UWP_CASCADE_STEP, (int)GetDpiForWindow(app->frame_window),
                             USER_DEFAULT_SCREEN_DPI);
    POINT corner = {work.left + (work.right - work.left - size.cx) / 2,
                    work.top + (work.bottom - work.top - size.cy) / 2};
    for (size_t tried = 0;
         tried < reach_uwp_apps.size() && reach_uwp_corner_taken(app, corner, step); ++tried)
    {
        corner.x += step;
        corner.y += step;
        if (corner.x + size.cx > work.right)
        {
            corner.x = work.left;
        }
        if (corner.y + size.cy > work.bottom)
        {
            corner.y = work.top;
        }
    }
    if (!SetWindowPos(app->frame_window, nullptr, corner.x, corner.y, size.cx, size.cy,
                      SWP_NOZORDER | SWP_NOACTIVATE))
    {
        (void)reach_uwp_check("frame placement", HRESULT_FROM_WIN32(GetLastError()));
    }
}

static void reach_uwp_on_window_resize(HWND window, SIZE content)
{
    const auto entry = reach_uwp_apps.find(window);
    if (entry == reach_uwp_apps.end())
    {
        if (IsWindow(window))
        {
            reach_uwp_wanted_sizes[window] = content;
        }
        return;
    }
    const HWND frame_window = entry->second.frame_window;
    if (entry->second.full_screen || IsIconic(frame_window) || IsZoomed(frame_window))
    {
        return;
    }
    const RECT work =
        reach_uwp_work_area(MonitorFromWindow(frame_window, MONITOR_DEFAULTTONEAREST));
    const SIZE wanted =
        reach_uwp_frame_size(&entry->second, reach_uwp_add_title_bar(&entry->second, content));
    const SIZE size = {std::min(wanted.cx, work.right - work.left),
                       std::min(wanted.cy, work.bottom - work.top)};
    RECT place = {};
    GetWindowRect(frame_window, &place);
    const LONG x = std::max(work.left, std::min(place.left, work.right - size.cx));
    const LONG y = std::max(work.top, std::min(place.top, work.bottom - size.cy));
    if (!SetWindowPos(frame_window, nullptr, x, y, size.cx, size.cy, SWP_NOZORDER | SWP_NOACTIVATE))
    {
        (void)reach_uwp_check("frame resize", HRESULT_FROM_WIN32(GetLastError()));
    }
}

static void reach_uwp_set_application_id(const reach_uwp_app *app)
{
    wchar_t id[APPLICATION_USER_MODEL_ID_MAX_LENGTH] = {};
    if (reach_uwp_application_id(app->window, id))
    {
        reach_uwp_log(0, "app shown id=%ls", id);
        (void)reach_uwp_check("frame app id",
                              reach_uwp_call(app->frame, REACH_UWP_FRAME_SET_APPLICATION_ID,
                                             static_cast<const wchar_t *>(id), 0));
    }
}

static void reach_uwp_set_up_title_bar(const reach_uwp_app *app)
{
    void *bar = nullptr;
    if (FAILED(reach_uwp_check("title bar",
                               reach_uwp_call(app->frame, REACH_UWP_FRAME_GET_TITLE_BAR, &bar))))
    {
        return;
    }
    wchar_t title[256] = {};
    InternalGetWindowText(app->window, title, ARRAYSIZE(title));
    const HRESULT results[] = {
        reach_uwp_call(bar, REACH_UWP_TITLE_BAR_SET_TEXT, static_cast<const wchar_t *>(title)),
        reach_uwp_call(bar, REACH_UWP_TITLE_BAR_SET_BUTTONS, 0x37, 0x17),
        reach_uwp_call(bar, REACH_UWP_TITLE_BAR_SET_VISIBLE, 1),
        reach_uwp_call(bar, REACH_UWP_TITLE_BAR_SET_SHOWN, 1, 0),
        reach_uwp_call(bar, REACH_UWP_TITLE_BAR_SET_SYSTEM_MENU, 1),
        reach_uwp_call(bar, REACH_UWP_TITLE_BAR_SET_DRAG, 0xff),
        reach_uwp_call(bar, REACH_UWP_TITLE_BAR_SET_HIDDEN, 0),
        reach_uwp_call(bar, REACH_UWP_TITLE_BAR_SET_SUPPRESSED, 0xff, 0),
        reach_uwp_call(bar, REACH_UWP_TITLE_BAR_REFRESH_DRAWN_BY_APP),
        reach_uwp_call(bar, REACH_UWP_TITLE_BAR_REFRESH_DRAG_AREA),
        reach_uwp_call(bar, REACH_UWP_TITLE_BAR_REFRESH_COLORS)};
    for (const HRESULT result : results)
    {
        (void)reach_uwp_check("title bar setup", result);
    }
    reach_uwp_release(&bar);
}

static void reach_uwp_apply_full_screen_chrome(const reach_uwp_app *app, int32_t enabled)
{
    const SIZE physical_min = {1, 1};
    const HRESULT frame_results[] = {
        reach_uwp_call(app->frame, REACH_UWP_FRAME_SET_SIZE_OVERRIDES_PHYSICAL,
                       enabled ? &physical_min : nullptr, static_cast<const SIZE *>(nullptr)),
        reach_uwp_call(app->frame, REACH_UWP_FRAME_SET_SIZE_OVERRIDES_LOGICAL,
                       static_cast<const SIZE *>(nullptr), static_cast<const SIZE *>(nullptr)),
        reach_uwp_call(app->frame, REACH_UWP_FRAME_SET_CHROME_OPTIONS, 0xff,
                       enabled ? 0x00 : 0x61)};
    for (const HRESULT result : frame_results)
    {
        (void)reach_uwp_check("full screen chrome", result);
    }

    void *bar = nullptr;
    if (FAILED(reach_uwp_check("full screen title bar",
                               reach_uwp_call(app->frame, REACH_UWP_FRAME_GET_TITLE_BAR, &bar))))
    {
        return;
    }
    const HRESULT bar_results[] = {
        reach_uwp_call(bar, REACH_UWP_TITLE_BAR_SET_SHOWN, 1, enabled ? 1 : 0),
        reach_uwp_call(bar, REACH_UWP_TITLE_BAR_SET_HIDDEN, 0),
        reach_uwp_call(bar, REACH_UWP_TITLE_BAR_SET_VISIBLE, enabled ? 0 : 1),
        reach_uwp_call(bar, REACH_UWP_TITLE_BAR_SET_BUTTONS, 0x37, enabled ? 0x25 : 0x17),
        reach_uwp_call(bar, REACH_UWP_TITLE_BAR_SET_SYSTEM_MENU, enabled ? 0x60 : 1),
        reach_uwp_call(bar, REACH_UWP_TITLE_BAR_SET_DRAG, enabled ? 0 : 0xff),
        reach_uwp_call(bar, REACH_UWP_TITLE_BAR_SET_SUPPRESSED, 0xff, 0)};
    for (const HRESULT result : bar_results)
    {
        (void)reach_uwp_check("full screen title bar setup", result);
    }
    reach_uwp_release(&bar);
}

static void reach_uwp_push_full_screen(HWND window, int32_t enabled)
{
    void *batch = nullptr;
    const UINT32 window_id = (UINT32)(uintptr_t)window;
    const unsigned char value = enabled ? 1 : 0;
    (void)reach_uwp_check(
        "full screen batch",
        reach_uwp_call(reach_uwp_model, REACH_UWP_MODEL_BEGIN_BOUNDS, window_id, 0, &batch));
    (void)reach_uwp_check(
        "full screen mode",
        reach_uwp_call(reach_uwp_model, REACH_UWP_MODEL_SET_FULL_SCREEN, window_id, value));
    (void)reach_uwp_check(
        "full screen left edge",
        reach_uwp_call(reach_uwp_model, REACH_UWP_MODEL_SET_ADJACENT_LEFT, window_id, value));
    (void)reach_uwp_check(
        "full screen right edge",
        reach_uwp_call(reach_uwp_model, REACH_UWP_MODEL_SET_ADJACENT_RIGHT, window_id, value));
    if (batch != nullptr)
    {
        (void)reach_uwp_check("full screen commit", reach_uwp_call(batch, REACH_UWP_BOUNDS_COMMIT));
        reach_uwp_release(&batch);
    }
}

static void reach_uwp_set_full_screen(reach_uwp_app *app, int32_t enabled, int32_t layout_after)
{
    reach_uwp_set_full_screen_tracked(app->window, enabled);
    if (app->full_screen == enabled)
    {
        return;
    }
    if (enabled)
    {
        app->restore_maximized = IsZoomed(app->frame_window) != 0 ? 1 : 0;
        app->restore_placement = {};
        app->restore_placement.length = sizeof(app->restore_placement);
        (void)GetWindowPlacement(app->frame_window, &app->restore_placement);
        (void)GetWindowRect(app->frame_window, &app->restore_rect);
        const RECT monitor =
            reach_uwp_monitor_area(MonitorFromWindow(app->frame_window, MONITOR_DEFAULTTONEAREST));
        app->full_screen = 1;
        reach_uwp_push_full_screen(app->window, 1);
        reach_uwp_apply_full_screen_chrome(app, 1);
        if (app->restore_maximized)
        {
            ShowWindow(app->frame_window, SW_SHOWNORMAL);
        }
        (void)SetWindowPos(app->frame_window, nullptr, monitor.left, monitor.top,
                           monitor.right - monitor.left, monitor.bottom - monitor.top,
                           SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
    }
    else
    {
        app->full_screen = 0;
        reach_uwp_push_full_screen(app->window, 0);
        reach_uwp_apply_full_screen_chrome(app, 0);
        if (app->restore_maximized &&
            app->restore_placement.length == sizeof(app->restore_placement))
        {
            (void)SetWindowPlacement(app->frame_window, &app->restore_placement);
            (void)SetWindowPos(app->frame_window, nullptr, 0, 0, 0, 0,
                               SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE |
                                   SWP_FRAMECHANGED);
        }
        else if (app->restore_rect.right > app->restore_rect.left &&
                 app->restore_rect.bottom > app->restore_rect.top)
        {
            (void)SetWindowPos(app->frame_window, nullptr, app->restore_rect.left,
                               app->restore_rect.top,
                               app->restore_rect.right - app->restore_rect.left,
                               app->restore_rect.bottom - app->restore_rect.top,
                               SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
        }
        else
        {
            reach_uwp_place_frame(app);
        }
        reach_uwp_apply_minimum_size(app);
    }
    if (layout_after && app->shown)
    {
        app->pushed = {};
        reach_uwp_layout(app);
    }
}

static void reach_uwp_on_window_full_screen(reach_uwp_full_screen_request *request)
{
    if (request == nullptr)
    {
        return;
    }
    const auto entry = reach_uwp_apps.find(request->window);
    if (entry != reach_uwp_apps.end() && entry->second.shown)
    {
        reach_uwp_set_full_screen(&entry->second, request->enabled, 1);
    }
    else if (!IsWindow(request->window))
    {
        reach_uwp_set_full_screen_tracked(request->window, 0);
    }
    if (request->done != nullptr)
    {
        SetEvent(request->done);
    }
    reach_uwp_release_full_screen_request(request);
}

static void reach_uwp_on_window_title_bar(HWND window, LPARAM update)
{
    const auto entry = reach_uwp_apps.find(window);
    if (entry == reach_uwp_apps.end() || entry->second.frame == nullptr)
    {
        return;
    }
    reach_uwp_app *app = &entry->second;
    void *bar = nullptr;
    if (FAILED(reach_uwp_check("title bar",
                               reach_uwp_call(app->frame, REACH_UWP_FRAME_GET_TITLE_BAR, &bar))))
    {
        return;
    }
    int32_t slot = REACH_UWP_TITLE_BAR_REFRESH_COLORS;
    if (update == REACH_UWP_TITLE_BAR_UPDATE_DRAWN_BY_APP)
    {
        slot = REACH_UWP_TITLE_BAR_REFRESH_DRAWN_BY_APP;
    }
    else if (update == REACH_UWP_TITLE_BAR_UPDATE_DRAG_AREA)
    {
        slot = REACH_UWP_TITLE_BAR_REFRESH_DRAG_AREA;
    }
    (void)reach_uwp_check("title bar update", reach_uwp_call(bar, slot));
    reach_uwp_release(&bar);
    if (update == REACH_UWP_TITLE_BAR_UPDATE_DRAWN_BY_APP)
    {
        reach_uwp_layout(app);
    }
}

static void reach_uwp_destroy_frame(void **frame)
{
    if (*frame != nullptr)
    {
        (void)reach_uwp_call(*frame, REACH_UWP_FRAME_SET_PRESENTED, static_cast<HWND>(nullptr));
        (void)reach_uwp_check("frame removal",
                              reach_uwp_call(reach_uwp_frames, REACH_UWP_FRAMES_DESTROY, *frame));
        reach_uwp_release(frame);
    }
}

static void reach_uwp_hide_window(HWND window)
{
    reach_uwp_log(0, "window without frame hidden window=%p", (void *)window);
    (void)reach_uwp_check("app cloak",
                          reach_uwp_ask_reach(REACH_UWP_HOST_COMMAND_CLOAK, window, 1));
}

static void reach_uwp_drop(std::map<HWND, reach_uwp_app>::iterator entry)
{
    reach_uwp_app *app = &entry->second;
    if (IsWindow(app->window))
    {
        reach_uwp_hide_window(app->window);
        reach_uwp_post(REACH_UWP_MESSAGE_REPAIR, 0, 0);
    }
    if (app->location_hook != nullptr)
    {
        UnhookWinEvent(app->location_hook);
    }
    if (app->removal_hook != nullptr)
    {
        UnhookWinEvent(app->removal_hook);
    }
    ++app->close_token;
    reach_uwp_release(&app->close_operation);
    reach_uwp_destroy_frame(&app->frame);
    reach_uwp_release(&app->context);
    reach_uwp_wanted_min_sizes.erase(entry->first);
    reach_uwp_set_full_screen_tracked(entry->first, 0);
    reach_uwp_apps.erase(entry);
}

static reach_uwp_app *reach_uwp_find_frame(HWND frame_window)
{
    for (auto &entry : reach_uwp_apps)
    {
        if (entry.second.frame_window == frame_window)
        {
            return &entry.second;
        }
    }
    return nullptr;
}

static void CALLBACK reach_uwp_on_frame_moved(HWINEVENTHOOK, DWORD, HWND window, LONG object,
                                              LONG child, DWORD, DWORD)
{
    reach_uwp_app *app =
        object == OBJID_WINDOW && child == CHILDID_SELF ? reach_uwp_find_frame(window) : nullptr;
    if (app != nullptr)
    {
        reach_uwp_layout(app);
    }
}

static void CALLBACK reach_uwp_on_app_moved(HWINEVENTHOOK, DWORD, HWND window, LONG object,
                                            LONG child, DWORD, DWORD)
{
    const auto entry = object == OBJID_WINDOW && child == CHILDID_SELF ? reach_uwp_apps.find(window)
                                                                       : reach_uwp_apps.end();
    if (entry != reach_uwp_apps.end())
    {
        reach_uwp_commit_bounds(&entry->second);
    }
}

static void CALLBACK reach_uwp_on_app_destroyed(HWINEVENTHOOK, DWORD, HWND window, LONG object,
                                                LONG child, DWORD, DWORD)
{
    const auto entry = object == OBJID_WINDOW && child == CHILDID_SELF ? reach_uwp_apps.find(window)
                                                                       : reach_uwp_apps.end();
    if (entry != reach_uwp_apps.end())
    {
        reach_uwp_drop(entry);
    }
}

static void reach_uwp_watch_frame_process(HWND frame_window)
{
    if (reach_uwp_frame_hook != nullptr)
    {
        return;
    }
    DWORD process_id = 0;
    GetWindowThreadProcessId(frame_window, &process_id);
    reach_uwp_frame_process = OpenProcess(SYNCHRONIZE, FALSE, process_id);
    reach_uwp_frame_hook =
        SetWinEventHook(EVENT_OBJECT_LOCATIONCHANGE, EVENT_OBJECT_LOCATIONCHANGE, nullptr,
                        reach_uwp_on_frame_moved, process_id, 0, WINEVENT_OUTOFCONTEXT);
    if (reach_uwp_frame_process == nullptr || reach_uwp_frame_hook == nullptr)
    {
        reach_uwp_end("frame process not watched");
    }
}

static HWINEVENTHOOK reach_uwp_watch_location(HWND window)
{
    DWORD process_id = 0;
    const DWORD thread_id = GetWindowThreadProcessId(window, &process_id);
    return process_id != 0
               ? SetWinEventHook(EVENT_OBJECT_LOCATIONCHANGE, EVENT_OBJECT_LOCATIONCHANGE, nullptr,
                                 reach_uwp_on_app_moved, process_id, thread_id,
                                 WINEVENT_OUTOFCONTEXT)
               : nullptr;
}

static HWINEVENTHOOK reach_uwp_watch_removal(HWND window)
{
    return SetWinEventHook(EVENT_OBJECT_DESTROY, EVENT_OBJECT_DESTROY, nullptr,
                           reach_uwp_on_app_destroyed, reach_uwp_process(window), 0,
                           WINEVENT_OUTOFCONTEXT);
}

static HRESULT reach_uwp_prepare_frame(reach_uwp_app *app)
{
    const HRESULT result = reach_uwp_check(
        "frame mode", reach_uwp_call(app->frame, REACH_UWP_FRAME_SET_OPERATING_MODE, 1));
    if (SUCCEEDED(result))
    {
        reach_uwp_set_up_title_bar(app);
        reach_uwp_apply_minimum_size(app);
        reach_uwp_place_frame(app);
    }
    return result;
}

static int32_t reach_uwp_adopt_frame(void *frame)
{
    reach_uwp_app app = {};
    app.frame = frame;
    app.visible = -1;
    if (FAILED(reach_uwp_call(frame, REACH_UWP_FRAME_GET_WINDOW, &app.frame_window)) ||
        FAILED(reach_uwp_call(frame, REACH_UWP_FRAME_GET_PRESENTED, &app.window)) ||
        !IsWindow(app.window) || !reach_uwp_is_app(app.window))
    {
        return 0;
    }

    app.removal_hook = reach_uwp_watch_removal(app.window);
    if (app.removal_hook == nullptr)
    {
        return 0;
    }
    app.location_hook = reach_uwp_watch_location(app.window);
    app.shown = IsWindowVisible(app.frame_window) != 0;
    app.was_shown = app.shown;
    app.full_screen = (GetWindowLongPtrW(app.frame_window, GWL_STYLE) & WS_CAPTION) == 0 ? 1 : 0;
    if (app.full_screen)
    {
        reach_uwp_set_full_screen_tracked(app.window, 1);
    }
    reach_uwp_find_context(&app);
    reach_uwp_watch_frame_process(app.frame_window);
    DWORD cloaked = 0;
    (void)DwmGetWindowAttribute(app.window, DWMWA_CLOAKED, &cloaked, sizeof(cloaked));
    reach_uwp_app *added = &(reach_uwp_apps[app.window] = app);
    if (app.shown && (cloaked & DWM_CLOAKED_SHELL) != 0)
    {
        added->shown = 0;
        (void)reach_uwp_prepare_frame(added);
        reach_uwp_present(added);
    }
    else
    {
        reach_uwp_apply_minimum_size(added);
        reach_uwp_layout(added);
    }
    reach_uwp_log(0, "app taken over open=%d context=%d", added->shown, app.context != nullptr);
    return 1;
}

static void reach_uwp_take_over_frames(void)
{
    void *list = nullptr;
    UINT count = 0;
    std::set<DWORD> closed;
    HRESULT result = reach_uwp_call(reach_uwp_frames, REACH_UWP_FRAMES_GET_ALL, &list);
    if (SUCCEEDED(result) && list != nullptr)
    {
        result = reach_uwp_call(list, REACH_UWP_LIST_GET_COUNT, &count);
    }
    (void)reach_uwp_check("frame list", result);
    for (UINT index = 0; index < count; ++index)
    {
        void *frame = nullptr;
        if (SUCCEEDED(reach_uwp_check("frame", reach_uwp_call(list, REACH_UWP_LIST_GET_AT, index,
                                                              &REACH_UWP_FRAME, &frame))) &&
            !reach_uwp_adopt_frame(frame))
        {
            HWND window = nullptr;
            (void)reach_uwp_call(frame, REACH_UWP_FRAME_GET_PRESENTED, &window);
            if (IsWindow(window))
            {
                reach_uwp_hide_window(window);
            }
            reach_uwp_destroy_frame(&frame);
        }
    }
    reach_uwp_release(&list);

    for (const auto &entry : reach_uwp_apps)
    {
        if (!entry.second.shown)
        {
            closed.insert(reach_uwp_process(entry.first));
        }
    }
    for (const DWORD process_id : closed)
    {
        reach_uwp_end_closed_process(process_id);
    }
}

static HRESULT reach_uwp_connect_frames(void)
{
    HRESULT result = reach_uwp_check("frame manager",
                                     CoCreateInstance(REACH_UWP_FRAME_MANAGER_CLASS, nullptr,
                                                      CLSCTX_LOCAL_SERVER, REACH_UWP_FRAME_MANAGER,
                                                      &reach_uwp_frames));
    DWORD cookie = 0;
    if (SUCCEEDED(result))
    {
        result = reach_uwp_check("frame events",
                                 reach_uwp_call(reach_uwp_frames, REACH_UWP_FRAMES_ADD_EVENTS,
                                                static_cast<void *>(new reach_uwp_frame_handler()),
                                                &cookie));
    }
    if (SUCCEEDED(result))
    {
        for (DWORD ended = 1; ended < cookie; ++ended)
        {
            (void)reach_uwp_call(reach_uwp_frames, REACH_UWP_FRAMES_REMOVE_EVENTS, ended);
        }
        reach_uwp_take_over_frames();
    }
    return result;
}

static HRESULT reach_uwp_create_frame(reach_uwp_app *app)
{
    HRESULT result = reach_uwp_check(
        "frame creation", reach_uwp_call(reach_uwp_frames, REACH_UWP_FRAMES_CREATE, &app->frame));
    if (SUCCEEDED(result))
    {
        result =
            reach_uwp_check("frame window", reach_uwp_call(app->frame, REACH_UWP_FRAME_GET_WINDOW,
                                                           &app->frame_window));
    }
    if (SUCCEEDED(result))
    {
        reach_uwp_watch_frame_process(app->frame_window);
        reach_uwp_set_application_id(app);
        result =
            reach_uwp_check("frame content",
                            reach_uwp_call(app->frame, REACH_UWP_FRAME_SET_PRESENTED, app->window));
    }
    if (SUCCEEDED(result))
    {
        result = reach_uwp_prepare_frame(app);
    }
    if (FAILED(result))
    {
        reach_uwp_destroy_frame(&app->frame);
    }
    return result;
}

static int32_t reach_uwp_add(reach_uwp_app *app)
{
    reach_uwp_set_visible(app, 1);
    app->location_hook = reach_uwp_watch_location(app->window);
    if (FAILED(reach_uwp_create_frame(app)))
    {
        if (app->location_hook != nullptr)
        {
            UnhookWinEvent(app->location_hook);
            app->location_hook = nullptr;
        }
        reach_uwp_release(&app->context);
        return 0;
    }
    reach_uwp_present(&(reach_uwp_apps[app->window] = *app));
    return 1;
}

static BOOL CALLBACK reach_uwp_find_loose_window(HWND window, LPARAM windows)
{
    if (IsWindowVisible(window) && reach_uwp_apps.count(window) == 0 && reach_uwp_is_app(window))
    {
        reinterpret_cast<std::vector<HWND> *>(windows)->push_back(window);
    }
    return TRUE;
}

static void reach_uwp_repair(void)
{
    std::vector<HWND> loose;
    (void)EnumWindows(reach_uwp_find_loose_window, reinterpret_cast<LPARAM>(&loose));
    for (const HWND window : loose)
    {
        const DWORD process_id = reach_uwp_process(window);
        if (reach_uwp_process_is_open(process_id) ||
            reach_uwp_ending_processes.count(process_id) != 0)
        {
            reach_uwp_hide_window(window);
            continue;
        }
        reach_uwp_app app = {};
        app.window = window;
        app.visible = -1;
        app.removal_hook = reach_uwp_watch_removal(window);
        reach_uwp_find_context(&app);
        reach_uwp_log(0, "window without frame repaired window=%p context=%d", (void *)window,
                      app.context != nullptr);
        if (!reach_uwp_add(&app))
        {
            UnhookWinEvent(app.removal_hook);
            reach_uwp_hide_window(window);
            reach_uwp_end_closed_process(process_id);
        }
    }
}

static void reach_uwp_show_again(reach_uwp_app *app)
{
    if (!IsWindowVisible(app->frame_window))
    {
        ShowWindow(app->frame_window, SW_SHOWNA);
    }
    if (IsIconic(app->frame_window))
    {
        ShowWindow(app->frame_window, SW_RESTORE);
    }
    reach_uwp_present(app);
}

static void reach_uwp_on_window_show(HWND window)
{
    const auto entry = reach_uwp_apps.find(window);
    if (entry != reach_uwp_apps.end())
    {
        reach_uwp_show_again(&entry->second);
    }
}

static void reach_uwp_on_app(UINT32 id, int32_t activated)
{
    void *context = nullptr;
    INT64 value = 0;
    HRESULT result = reach_uwp_call(reach_uwp_manager, REACH_UWP_MANAGER_GET_CONTEXT, id, &context);
    if (SUCCEEDED(result) && context != nullptr)
    {
        result = reach_uwp_call(context, REACH_UWP_CONTEXT_GET_WINDOW, &value);
    }
    const HWND window = reinterpret_cast<HWND>((intptr_t)value);
    if (FAILED(reach_uwp_check("app window", result)) || window == nullptr || !IsWindow(window))
    {
        reach_uwp_release(&context);
        return;
    }

    const auto known = reach_uwp_apps.find(window);
    if (known != reach_uwp_apps.end())
    {
        reach_uwp_app *app = &known->second;
        reach_uwp_release(&app->context);
        app->id = id;
        app->context = context;
        if (activated && !reach_uwp_opens_own_window(window))
        {
            reach_uwp_show_again(app);
        }
        return;
    }

    if (!reach_uwp_is_app(window))
    {
        reach_uwp_release(&context);
        return;
    }
    reach_uwp_app app = {};
    app.id = id;
    app.window = window;
    app.context = context;
    app.visible = -1;
    if (!reach_uwp_add(&app))
    {
        reach_uwp_hide_window(window);
        reach_uwp_end_closed_process(reach_uwp_process(window));
    }
}

static void reach_uwp_on_app_removed(UINT32 id)
{
    for (auto entry = reach_uwp_apps.begin(); entry != reach_uwp_apps.end(); ++entry)
    {
        if (entry->second.context != nullptr && entry->second.id == id)
        {
            reach_uwp_app *app = &entry->second;
            reach_uwp_release(&app->context);
            app->id = 0;
            if (app->removal_hook == nullptr)
            {
                app->removal_hook = reach_uwp_watch_removal(app->window);
            }
            if (app->removal_hook == nullptr || !IsWindow(app->window))
            {
                reach_uwp_drop(entry);
            }
            return;
        }
    }
}

static void reach_uwp_activate_next(HWND closed)
{
    if (GetForegroundWindow() != closed)
    {
        return;
    }
    HWND next = closed;
    while ((next = GetWindow(next, GW_HWNDNEXT)) != nullptr)
    {
        DWORD cloaked = 0;
        (void)DwmGetWindowAttribute(next, DWMWA_CLOAKED, &cloaked, sizeof(cloaked));
        if (IsWindowVisible(next) && !IsIconic(next) && !cloaked &&
            (GetWindowLongW(next, GWL_EXSTYLE) & (WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE)) == 0)
        {
            break;
        }
    }
    reach_uwp_take_foreground(next != nullptr ? next : GetShellWindow());
}

static void reach_uwp_close(reach_uwp_app *app, int32_t closed_by)
{
    ++app->close_token;
    reach_uwp_release(&app->close_operation);
    app->shown = 0;
    app->was_shown = 0;
    reach_uwp_remember_size(app);
    (void)reach_uwp_check("frame cloak",
                          reach_uwp_ask_reach(REACH_UWP_HOST_COMMAND_CLOAK, app->frame_window, 1));
    if (app->full_screen)
    {
        reach_uwp_set_full_screen(app, 0, 0);
    }
    reach_uwp_set_visible(app, 0);
    (void)reach_uwp_check("app close",
                          reach_uwp_call(reach_uwp_model, REACH_UWP_MODEL_SET_CONSOLIDATED,
                                         (UINT32)(uintptr_t)app->window, (int)closed_by));
    reach_uwp_activate_next(app->frame_window);
    ShowWindow(app->frame_window, SW_HIDE);
    reach_uwp_end_closed_process(reach_uwp_process(app->window));
}

static void reach_uwp_request_close(reach_uwp_app *app)
{
    if (IsHungAppWindow(app->window))
    {
        reach_uwp_close(app, REACH_UWP_CLOSED_BY_USER);
        return;
    }
    if (app->close_operation != nullptr)
    {
        reach_uwp_take_foreground(app->frame_window);
        return;
    }
    if (!reach_uwp_can_handle_close(app->window))
    {
        reach_uwp_close(app, REACH_UWP_CLOSED_BY_USER);
        return;
    }
    if (IsIconic(app->frame_window))
    {
        reach_uwp_show_again(app);
    }
    else
    {
        reach_uwp_set_visible(app, 1);
    }
    void *operation = nullptr;
    HRESULT result = reach_uwp_check(
        "close request", reach_uwp_call(reach_uwp_model, REACH_UWP_MODEL_CLOSE_REQUESTED_ASYNC,
                                        (UINT32)(uintptr_t)app->window, &operation));
    if (SUCCEEDED(result) && operation != nullptr)
    {
        const uint16_t token = static_cast<uint16_t>(app->close_token + 1);
        auto *handler = new reach_uwp_close_handler(app->window, token);
        result = reach_uwp_check(
            "close completion",
            reach_uwp_call(operation, REACH_UWP_ASYNC_PUT_COMPLETED, static_cast<void *>(handler)));
        handler->Release();
        if (SUCCEEDED(result))
        {
            app->close_token = token;
            app->close_operation = operation;
            reach_uwp_log(0, "app close requested window=%p", (void *)app->window);
            return;
        }
    }
    reach_uwp_release(&operation);
    reach_uwp_close(app, REACH_UWP_CLOSED_BY_USER);
}

static void reach_uwp_on_window_close_result(HWND window, int32_t keep_open, uint16_t token)
{
    const auto entry = reach_uwp_apps.find(window);
    if (entry == reach_uwp_apps.end())
    {
        return;
    }
    reach_uwp_app *app = &entry->second;
    if (app->close_operation == nullptr || app->close_token != token)
    {
        return;
    }
    reach_uwp_release(&app->close_operation);
    if (keep_open)
    {
        reach_uwp_log(0, "app cancelled close window=%p", (void *)window);
        return;
    }
    if (app->shown)
    {
        reach_uwp_close(app, REACH_UWP_CLOSED_BY_USER);
    }
}

static void reach_uwp_on_window_close(HWND window)
{
    const auto entry = reach_uwp_apps.find(window);
    if (entry != reach_uwp_apps.end() && entry->second.shown)
    {
        reach_uwp_close(&entry->second, REACH_UWP_CLOSED_BY_APP);
    }
}

static void reach_uwp_on_window_switch(HWND from, HWND to, int32_t close)
{
    const auto old_entry = reach_uwp_apps.find(from);
    const auto new_entry = reach_uwp_apps.find(to);
    if (new_entry == reach_uwp_apps.end() || from == to)
    {
        return;
    }
    const int32_t replaces = old_entry != reach_uwp_apps.end() && old_entry->second.shown;
    WINDOWPLACEMENT placement = {sizeof(placement)};
    if (replaces && !new_entry->second.shown &&
        GetWindowPlacement(old_entry->second.frame_window, &placement))
    {
        placement.showCmd = placement.showCmd == SW_SHOWMAXIMIZED ? SW_SHOWMAXIMIZED : SW_SHOWNA;
        SetWindowPlacement(new_entry->second.frame_window, &placement);
    }
    reach_uwp_show_again(&new_entry->second);
    if (replaces && close)
    {
        reach_uwp_close(&old_entry->second, REACH_UWP_CLOSED_BY_APP);
    }
}

static void reach_uwp_on_frame_command(HWND frame_window, DWORD command)
{
    reach_uwp_app *app = reach_uwp_find_frame(frame_window);
    if (app == nullptr || !app->shown)
    {
        return;
    }
    if (command == REACH_UWP_COMMAND_MINIMIZE)
    {
        ShowWindowAsync(frame_window, SW_MINIMIZE);
    }
    else if (command == REACH_UWP_COMMAND_MAXIMIZE)
    {
        ShowWindowAsync(frame_window, SW_MAXIMIZE);
    }
    else if (command == REACH_UWP_COMMAND_RESTORE &&
             (IsIconic(frame_window) || IsZoomed(frame_window)))
    {
        ShowWindowAsync(frame_window, SW_RESTORE);
    }
    else if (command == REACH_UWP_COMMAND_FULL_SCREEN)
    {
        reach_uwp_set_full_screen(app, 1, 1);
    }
    else if (command == REACH_UWP_COMMAND_EXIT_FULL_SCREEN)
    {
        reach_uwp_set_full_screen(app, 0, 1);
    }
    else if (command == REACH_UWP_COMMAND_CLOSE)
    {
        reach_uwp_request_close(app);
    }
}

static void reach_uwp_dispatch(const MSG *message)
{
    if (message->hwnd != nullptr)
    {
        DispatchMessageW(message);
        return;
    }
    if (message->message == REACH_UWP_MESSAGE_APP ||
        message->message == REACH_UWP_MESSAGE_APP_ACTIVATED)
    {
        reach_uwp_on_app((UINT32)message->wParam,
                         message->message == REACH_UWP_MESSAGE_APP_ACTIVATED);
        if (message->message == REACH_UWP_MESSAGE_APP_ACTIVATED)
        {
            --reach_uwp_waiting_launches;
        }
    }
    else if (message->message == REACH_UWP_MESSAGE_WINDOW_SHOW)
    {
        reach_uwp_on_window_show(reinterpret_cast<HWND>(message->wParam));
    }
    else if (message->message == REACH_UWP_MESSAGE_WINDOW_CLOSE)
    {
        reach_uwp_on_window_close(reinterpret_cast<HWND>(message->wParam));
    }
    else if (message->message == REACH_UWP_MESSAGE_WINDOW_CLOSE_RESULT)
    {
        reach_uwp_on_window_close_result(reinterpret_cast<HWND>(message->wParam),
                                         LOWORD(message->lParam), HIWORD(message->lParam));
    }
    else if (message->message == REACH_UWP_MESSAGE_WINDOW_SWITCH)
    {
        reach_uwp_on_window_switch(
            reinterpret_cast<HWND>((uintptr_t)(UINT32)(message->wParam >> 32)),
            reinterpret_cast<HWND>((uintptr_t)(UINT32)message->wParam), (int32_t)message->lParam);
    }
    else if (message->message == REACH_UWP_MESSAGE_WINDOW_RESIZE)
    {
        reach_uwp_on_window_resize(reinterpret_cast<HWND>(message->wParam),
                                   {LOWORD(message->lParam), HIWORD(message->lParam)});
    }
    else if (message->message == REACH_UWP_MESSAGE_WINDOW_MIN_SIZE)
    {
        reach_uwp_on_window_min_size(reinterpret_cast<HWND>(message->wParam),
                                     {LOWORD(message->lParam), HIWORD(message->lParam)});
    }
    else if (message->message == REACH_UWP_MESSAGE_WINDOW_FULL_SCREEN)
    {
        reach_uwp_on_window_full_screen(
            reinterpret_cast<reach_uwp_full_screen_request *>(message->wParam));
    }
    else if (message->message == REACH_UWP_MESSAGE_WINDOW_TITLE_BAR)
    {
        reach_uwp_on_window_title_bar(reinterpret_cast<HWND>(message->wParam), message->lParam);
    }
    else if (message->message == REACH_UWP_MESSAGE_REPAIR)
    {
        reach_uwp_repair();
    }
    else if (message->message == REACH_UWP_MESSAGE_APP_SUSPENDED)
    {
        reach_uwp_on_app_suspended(reinterpret_cast<reach_uwp_ending *>(message->wParam));
    }
    else if (message->message == REACH_UWP_MESSAGE_APP_REMOVED)
    {
        reach_uwp_on_app_removed((UINT32)message->wParam);
    }
    else if (message->message == REACH_UWP_MESSAGE_FRAME_COMMAND)
    {
        reach_uwp_on_frame_command(reinterpret_cast<HWND>(message->wParam), (DWORD)message->lParam);
    }
    else if (message->message == REACH_UWP_MESSAGE_FRAME_LAYOUT)
    {
        reach_uwp_app *app = reach_uwp_find_frame(reinterpret_cast<HWND>(message->wParam));
        if (app != nullptr)
        {
            reach_uwp_layout(app);
        }
    }
}

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int)
{
    reach_diagnostics_log_install("reachUwp");
    reach_crash_dump_install("reachUwp");
    if (GetFileType(GetStdHandle(STD_INPUT_HANDLE)) != FILE_TYPE_PIPE ||
        GetFileType(GetStdHandle(STD_OUTPUT_HANDLE)) != FILE_TYPE_PIPE)
    {
        reach_log_info("launch refused reason=not_started_by_reach exit=0");
        return 0;
    }

    reach_uwp_main_thread = GetCurrentThreadId();
    MSG message = {};
    PeekMessageW(&message, nullptr, 0, 0, PM_NOREMOVE);
    if (FAILED(reach_uwp_check("apartment", RoInitialize(RO_INIT_MULTITHREADED))))
    {
        reach_uwp_end("com initialization");
    }

    reach_uwp_ready = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    HANDLE session = CreateThread(nullptr, 0, reach_uwp_session_thread, nullptr, 0, nullptr);
    if (reach_uwp_ready == nullptr || session == nullptr ||
        WaitForSingleObject(reach_uwp_ready, REACH_UWP_START_TIMEOUT_MS) != WAIT_OBJECT_0)
    {
        reach_uwp_end("windows app manager not ready");
    }
    if (FAILED(reach_uwp_start_watching()) || FAILED(reach_uwp_connect_frames()) ||
        FAILED(reach_uwp_offer_broker()))
    {
        reach_uwp_end("start failed");
    }
    reach_uwp_repair();
    reach_log_info("ready");

    for (;;)
    {
        while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE))
        {
            reach_uwp_dispatch(&message);
        }
        const DWORD count = reach_uwp_frame_process != nullptr ? 1 : 0;
        const DWORD wait = MsgWaitForMultipleObjectsEx(count, &reach_uwp_frame_process, INFINITE,
                                                       QS_ALLINPUT, MWMO_INPUTAVAILABLE);
        if (count == 1 && wait == WAIT_OBJECT_0)
        {
            reach_uwp_end("application frame host ended");
        }
        if (wait == WAIT_FAILED)
        {
            reach_uwp_end("wait failed");
        }
    }
}
