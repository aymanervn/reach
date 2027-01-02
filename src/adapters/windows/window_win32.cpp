#include "reach/adapters/windows/render_adapters.h"
#include "windows_messages_internal.h"
#include "render_device_hint_internal.h"
#include "reach/adapters/windows/window_focus.h"

#include <dwmapi.h>
#include <dbt.h>
#include <windows.h>
#include <windowsx.h>
#include <wtsapi32.h>

#include <math.h>
#include <new>
#include <wchar.h>

#define IDI_ICON1 101
#define IDI_SETTINGS_ICON 102
#define REACH_PLATFORM_WINDOW_MAX_PENDING_EVENTS 128

struct reach_platform_window
{
    HWND hwnd;
    HWND owner;
    uint32_t window_flags;
    reach_platform_window_event_callback callback;
    void *callback_user;
    reach_ui_event pending_events[REACH_PLATFORM_WINDOW_MAX_PENDING_EVENTS];
    size_t pending_event_count;
    reach_platform_window_caption caption;
    int tracking_mouse_leave;
    int pointer_move_enabled;
    int suppress_capture_changed;
    int shell_hook_registered;
    UINT shell_hook_message;
    int session_notification_registered;
    reach_rect_f32 input_regions[REACH_PLATFORM_WINDOW_MAX_INPUT_REGIONS];
    size_t input_region_count;
    int input_regions_active;
    reach_platform_window_input_presentation input_presentation;
    int input_passthrough;
    int setting_bounds;
    int input_shape_applied;
    reach_cursor_kind cursor_kind;
    reach_rect_f32 cursor_region;
    int clip_requested;
    reach_rect_f32 clip_bounds;
    int clip_applied;
    RECT clip_region;
};

static int32_t reach_platform_window_point_in_caption(const reach_platform_window *window, float x,
                                                      float y)
{
    if (window == nullptr || !reach_rect_contains_inclusive(window->caption.bounds, x, y))
    {
        return 0;
    }

    for (size_t index = 0; index < window->caption.exclusion_count &&
                           index < REACH_PLATFORM_WINDOW_MAX_CAPTION_EXCLUSIONS;
         ++index)
    {
        if (reach_rect_contains_inclusive(window->caption.exclusions[index], x, y))
        {
            return 0;
        }
    }

    return 1;
}

// WORKAROUND: without the undocumented SetTaskmanWindow, user32 parks minimized windows as caption
// bars on the desktop.
static void reach_platform_window_register_taskman(reach_platform_window *window)
{
    if (window == nullptr || window->hwnd == nullptr)
    {
        return;
    }

    HWND shell_window = GetShellWindow();
    if (shell_window != nullptr)
    {
        DWORD shell_process_id = 0;
        GetWindowThreadProcessId(shell_window, &shell_process_id);
        if (shell_process_id != GetCurrentProcessId())
        {
            return;
        }
    }

    if (RegisterShellHookWindow(window->hwnd))
    {
        window->shell_hook_registered = 1;
        window->shell_hook_message = RegisterWindowMessageW(L"SHELLHOOK");
    }

    typedef BOOL(WINAPI * reach_set_taskman_window_fn)(HWND);
    reach_set_taskman_window_fn set_taskman_window = reinterpret_cast<reach_set_taskman_window_fn>(
        GetProcAddress(GetModuleHandleW(L"user32.dll"), "SetTaskmanWindow"));
    if (set_taskman_window != nullptr)
    {
        (void)set_taskman_window(window->hwnd);
    }
}

static void reach_platform_window_unregister_taskman(reach_platform_window *window)
{
    if (window == nullptr || window->hwnd == nullptr || !window->shell_hook_registered)
    {
        return;
    }

    (void)DeregisterShellHookWindow(window->hwnd);
    window->shell_hook_registered = 0;
    window->shell_hook_message = 0;
}

static void reach_platform_window_register_session_notification(reach_platform_window *window)
{
    if (window != nullptr && window->hwnd != nullptr &&
        (window->window_flags & REACH_WINDOW_SESSION_EVENTS) != 0 &&
        WTSRegisterSessionNotification(window->hwnd, NOTIFY_FOR_THIS_SESSION))
    {
        window->session_notification_registered = 1;
    }
}

static void reach_platform_window_unregister_session_notification(reach_platform_window *window)
{
    if (window == nullptr || window->hwnd == nullptr || !window->session_notification_registered)
    {
        return;
    }

    (void)WTSUnRegisterSessionNotification(window->hwnd);
    window->session_notification_registered = 0;
}

static int32_t reach_platform_window_queue_event(reach_platform_window *window,
                                                 const reach_ui_event *event);

static void reach_platform_window_release_capture(HWND hwnd)
{
    if (hwnd != nullptr && GetCapture() == hwnd)
    {
        ReleaseCapture();
    }
}

static void reach_platform_window_dispatch_buttons_until(HWND hwnd, LONG time)
{
    MSG message = {};
    while (PeekMessageW(&message, hwnd, WM_LBUTTONDOWN, WM_MBUTTONDBLCLK, PM_NOREMOVE) &&
           (LONG)(message.time - (DWORD)time) <= 0 &&
           PeekMessageW(&message, hwnd, message.message, message.message, PM_REMOVE))
    {
        DispatchMessageW(&message);
    }
}

static HICON reach_load_window_icon(int resource_id, int width, int height)
{
    HINSTANCE instance = GetModuleHandleW(nullptr);
    HICON icon = (HICON)LoadImageW(instance, MAKEINTRESOURCEW(resource_id), IMAGE_ICON, width,
                                   height, LR_DEFAULTCOLOR | LR_SHARED);
    if (icon == nullptr && resource_id != IDI_ICON1)
    {
        icon = (HICON)LoadImageW(instance, MAKEINTRESOURCEW(IDI_ICON1), IMAGE_ICON, width, height,
                                 LR_DEFAULTCOLOR | LR_SHARED);
    }
    return icon;
}

static int32_t reach_platform_window_unpresent_point(const reach_platform_window *window,
                                                     double now_seconds, float *point_x,
                                                     float *point_y)
{
    const reach_platform_window_input_presentation *presentation = &window->input_presentation;
    if (presentation->bounds.width <= 0.0f)
        return 1;
    float scale_x = presentation->scale.generation
                        ? reach_motion_value_at(&presentation->scale, now_seconds)
                        : 1.0f;
    float scale_y = presentation->scale_y.generation
                        ? reach_motion_value_at(&presentation->scale_y, now_seconds)
                        : scale_x;
    if (scale_x <= 0.0f || scale_y <= 0.0f)
        return 0;
    float center_x = presentation->center_x.generation
                         ? reach_motion_value_at(&presentation->center_x, now_seconds)
                         : presentation->bounds.x + presentation->bounds.width * .5f;
    float center_y = presentation->center_y.generation
                         ? reach_motion_value_at(&presentation->center_y, now_seconds)
                         : presentation->bounds.y + presentation->bounds.height * .5f;
    *point_x =
        center_x +
        (*point_x - center_x - reach_motion_value_at(&presentation->x, now_seconds)) / scale_x;
    *point_y =
        center_y +
        (*point_y - center_y - reach_motion_value_at(&presentation->y, now_seconds)) / scale_y;
    return 1;
}

static LPCWSTR reach_platform_window_cursor_id(reach_cursor_kind kind)
{
    switch (kind)
    {
    case REACH_CURSOR_RESIZE_VERTICAL:
        return IDC_SIZENS;
    case REACH_CURSOR_RESIZE_HORIZONTAL:
        return IDC_SIZEWE;
    case REACH_CURSOR_DEFAULT:
    default:
        return IDC_ARROW;
    }
}

static void reach_platform_window_update_cursor(const reach_platform_window *window, HWND hwnd,
                                                bool client_area)
{
    if (window != nullptr && window->cursor_kind != REACH_CURSOR_DEFAULT && client_area)
    {
        POINT point = {};
        if (GetCursorPos(&point) && ScreenToClient(hwnd, &point))
        {
            float point_x = (float)point.x;
            float point_y = (float)point.y;
            const reach_rect_f32 &region = window->cursor_region;
            if (reach_platform_window_unpresent_point(window, reach_motion_now_seconds(), &point_x,
                                                      &point_y) &&
                point_x >= region.x && point_x < region.x + region.width && point_y >= region.y &&
                point_y < region.y + region.height)
            {
                SetCursor(
                    LoadCursor(nullptr, reach_platform_window_cursor_id(window->cursor_kind)));
                return;
            }
        }
    }
    SetCursor(LoadCursor(
        nullptr, window != nullptr && (window->window_flags & REACH_WINDOW_CROSSHAIR_CURSOR) != 0
                     ? IDC_CROSS
                     : IDC_ARROW));
}

static uint32_t reach_platform_window_modifiers(void)
{
    uint32_t modifiers = 0;
    if ((GetKeyState(VK_CONTROL) & 0x8000) != 0)
    {
        modifiers |= REACH_UI_EVENT_MODIFIER_CTRL;
    }
    if ((GetKeyState(VK_SHIFT) & 0x8000) != 0)
    {
        modifiers |= REACH_UI_EVENT_MODIFIER_SHIFT;
    }
    if ((GetKeyState(VK_MENU) & 0x8000) != 0)
    {
        modifiers |= REACH_UI_EVENT_MODIFIER_ALT;
    }
    return modifiers;
}

static const WPARAM REACH_PLATFORM_SHELL_HOOK_APP_CLOSE = 0x20;

static LRESULT CALLBACK reach_window_proc(HWND hwnd, UINT message, WPARAM wparam, LPARAM lparam)
{
    reach_platform_window *window =
        reinterpret_cast<reach_platform_window *>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));

    if (window != nullptr && window->shell_hook_message != 0 &&
        message == window->shell_hook_message)
    {
        if (wparam == REACH_PLATFORM_SHELL_HOOK_APP_CLOSE && lparam != 0)
        {
            HWND target = reinterpret_cast<HWND>(lparam);
            HWND root = IsWindow(target) ? GetAncestor(target, GA_ROOT) : nullptr;
            DWORD root_process_id = 0;
            if (root != nullptr && GetWindowThreadProcessId(root, &root_process_id) != 0 &&
                root_process_id != GetCurrentProcessId())
            {
                (void)PostMessageW(root, WM_SYSCOMMAND, SC_CLOSE, 0);
            }
        }
        return 0;
    }

    switch (message)
    {
    case WM_CLOSE:
        if (window != nullptr && (window->window_flags & REACH_WINDOW_CLOSE_REQUEST_EVENT) != 0)
        {
            reach_ui_event event = {};
            event.type = REACH_UI_EVENT_WINDOW_CLOSE_REQUESTED;
            reach_platform_window_queue_event(window, &event);
            return 0;
        }
        return DefWindowProcW(hwnd, message, wparam, lparam);
    case WM_NCDESTROY:
        if (window != nullptr)
        {
            window->hwnd = nullptr;
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, 0);
        }
        return DefWindowProcW(hwnd, message, wparam, lparam);
    case WM_NCHITTEST:
        if (window != nullptr && window->input_passthrough)
        {
            return HTTRANSPARENT;
        }
        if (window != nullptr && (window->input_regions_active ||
                                  window->input_presentation.input_regions_at != nullptr))
        {
            POINT point = {GET_X_LPARAM(lparam), GET_Y_LPARAM(lparam)};
            ScreenToClient(hwnd, &point);
            float point_x = (float)point.x;
            float point_y = (float)point.y;
            const reach_platform_window_input_presentation *presentation =
                &window->input_presentation;
            double now_seconds = reach_motion_now_seconds();
            if (!reach_platform_window_unpresent_point(window, now_seconds, &point_x, &point_y))
                return HTTRANSPARENT;
            if (presentation->input_regions_at != nullptr)
            {
                reach_rect_f32 regions[REACH_PLATFORM_WINDOW_MAX_INPUT_REGIONS] = {};
                size_t count = presentation->input_regions_at(
                    presentation->input_regions_user, now_seconds, regions,
                    REACH_PLATFORM_WINDOW_MAX_INPUT_REGIONS);
                if (count > REACH_PLATFORM_WINDOW_MAX_INPUT_REGIONS)
                    count = REACH_PLATFORM_WINDOW_MAX_INPUT_REGIONS;
                const auto &transform = presentation->input_regions_transform;
                for (size_t index = 0; index < count; ++index)
                {
                    reach_rect_f32 region = regions[index];
                    region.x = region.x * transform.scale_x + transform.offset_x;
                    region.y = region.y * transform.scale_y + transform.offset_y;
                    region.width *= transform.scale_x;
                    region.height *= transform.scale_y;
                    if (region.width > 0 && region.height > 0 &&
                        reach_rect_contains_inclusive(region, point_x, point_y))
                        return HTCLIENT;
                }
                return HTTRANSPARENT;
            }
            if (presentation->has_motion_bounds)
            {
                reach_rect_f32 bounds =
                    reach_rect_motion_value_at(&presentation->motion_bounds, now_seconds);
                return bounds.width > 0 && bounds.height > 0 &&
                               reach_rect_contains_inclusive(bounds, point_x, point_y)
                           ? HTCLIENT
                           : HTTRANSPARENT;
            }
            for (size_t index = 0; index < window->input_region_count; ++index)
            {
                if (reach_rect_contains_inclusive(window->input_regions[index], point_x, point_y))
                {
                    return HTCLIENT;
                }
            }
            return HTTRANSPARENT;
        }
        return DefWindowProcW(hwnd, message, wparam, lparam);
    case WM_SETCURSOR:
        reach_platform_window_update_cursor(window, hwnd, LOWORD(lparam) == HTCLIENT);
        return TRUE;
    case WM_MOUSEACTIVATE:
        if (window != nullptr && (window->window_flags & REACH_WINDOW_ACTIVATE) == 0)
        {
            return MA_NOACTIVATE;
        }
        return DefWindowProcW(hwnd, message, wparam, lparam);
    case WM_ACTIVATE:
        if (window != nullptr && LOWORD(wparam) == WA_INACTIVE &&
            (window->window_flags & REACH_WINDOW_FOCUS_LOST_EVENT) != 0)
        {
            reach_ui_event event = {};
            event.type = REACH_UI_EVENT_WINDOW_FOCUS_LOST;
            reach_platform_window_queue_event(window, &event);
        }
        return DefWindowProcW(hwnd, message, wparam, lparam);
    case REACH_WM_WALLPAPER_CHANGED:
        if (window != nullptr)
        {
            reach_ui_event event = {};
            event.type = REACH_UI_EVENT_WALLPAPER_CHANGED;
            reach_platform_window_queue_event(window, &event);
        }
        return 0;
    case REACH_WM_FOREGROUND_CHANGED:
        if (window != nullptr)
        {
            reach_ui_event event = {};
            event.type = REACH_UI_EVENT_FOREGROUND_CHANGED;
            reach_platform_window_queue_event(window, &event);
        }
        return 0;
    case REACH_WM_CONFIG_CHANGED:
        if (window != nullptr)
        {
            reach_ui_event event = {};
            event.type = REACH_UI_EVENT_CONFIG_CHANGED;
            reach_platform_window_queue_event(window, &event);
        }
        return 0;
    case REACH_WM_FEATURE_WORK_READY:
        if (window != nullptr)
        {
            reach_ui_event event = {};
            event.type = REACH_UI_EVENT_FEATURE_WORK_READY;
            reach_platform_window_queue_event(window, &event);
        }
        return 0;
    case REACH_WM_CLIPBOARD_CHANGED:
        if (window != nullptr)
        {
            reach_ui_event event = {};
            event.type = REACH_UI_EVENT_CLIPBOARD_CHANGED;
            reach_platform_window_queue_event(window, &event);
        }
        return 0;
    case REACH_WM_NOW_PLAYING_CHANGED:
        if (window != nullptr)
        {
            reach_ui_event event = {};
            event.type = REACH_UI_EVENT_NOW_PLAYING_CHANGED;
            reach_platform_window_queue_event(window, &event);
        }
        return 0;
    case REACH_WM_FILE_OPEN_REQUESTED:
        if (window != nullptr)
        {
            reach_ui_event event = {};
            event.type = REACH_UI_EVENT_FILE_OPEN_REQUESTED;
            reach_platform_window_queue_event(window, &event);
        }
        return 0;
    case REACH_WM_DESKTOP_KEY:
        if (window != nullptr)
        {
            reach_ui_event event = {};
            event.type = REACH_UI_EVENT_DESKTOP_KEY;
            event.id = LOWORD(wparam);
            event.modifiers = HIWORD(wparam);
            event.x = (int32_t)lparam;
            reach_platform_window_dispatch_buttons_until(hwnd, GetMessageTime());
            window =
                reinterpret_cast<reach_platform_window *>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
            if (window != nullptr)
            {
                reach_platform_window_queue_event(window, &event);
            }
        }
        return 0;
    case REACH_WM_SYSTEM_STATS_CHANGED:
        if (window != nullptr)
        {
            reach_ui_event event = {};
            event.type = REACH_UI_EVENT_SYSTEM_STATS_CHANGED;
            reach_platform_window_queue_event(window, &event);
        }
        return 0;
    case REACH_WM_INPUT_LANGUAGE_CHANGED:
        if (window != nullptr)
        {
            reach_ui_event event = {};
            event.type = REACH_UI_EVENT_INPUT_LANGUAGE_CHANGED;
            reach_platform_window_queue_event(window, &event);
        }
        return 0;
    case REACH_WM_WALLPAPER_TONE_CHANGED:
        if (window != nullptr)
        {
            reach_ui_event event = {};
            event.type = REACH_UI_EVENT_WALLPAPER_TONE_CHANGED;
            reach_platform_window_queue_event(window, &event);
        }
        return 0;
    case WM_DISPLAYCHANGE:
        reach_windows_render_device_hint(REACH_RENDER_DEVICE_HINT_DISPLAY);

        if (window != nullptr)
        {
            reach_ui_event event = {};
            event.type = REACH_UI_EVENT_DISPLAY_CHANGED;
            reach_platform_window_queue_event(window, &event);
        }
        return 0;
    case WM_DPICHANGED:
    {
        if (window != nullptr && window->setting_bounds)
        {
            return 0;
        }
        RECT *suggested = reinterpret_cast<RECT *>(lparam);
        SetWindowPos(hwnd, nullptr, suggested->left, suggested->top,
                     suggested->right - suggested->left, suggested->bottom - suggested->top,
                     SWP_NOZORDER | SWP_NOACTIVATE);

        if (window != nullptr)
        {
            reach_ui_event event = {};
            event.type = REACH_UI_EVENT_DISPLAY_CHANGED;
            reach_platform_window_queue_event(window, &event);
        }
        return 0;
    }
    case WM_WTSSESSION_CHANGE:
        if (wparam == WTS_SESSION_LOCK)
        {
            if (window != nullptr)
            {
                reach_ui_event event = {};
                event.type = REACH_UI_EVENT_SESSION_LOCKED;
                reach_platform_window_queue_event(window, &event);
            }
        }
        else if (wparam == WTS_SESSION_UNLOCK)
        {
            reach_windows_render_device_hint(REACH_RENDER_DEVICE_HINT_UNLOCK);
            if (window != nullptr)
            {
                reach_ui_event event = {};
                event.type = REACH_UI_EVENT_SESSION_UNLOCKED;
                reach_platform_window_queue_event(window, &event);
            }
        }
        return 0;
    case WM_POWERBROADCAST:
        if (wparam == PBT_APMRESUMEAUTOMATIC || wparam == PBT_APMRESUMESUSPEND ||
            wparam == PBT_APMRESUMECRITICAL)
        {
            reach_windows_render_device_hint(REACH_RENDER_DEVICE_HINT_RESUME);
        }
        if (window != nullptr &&
            (wparam == PBT_APMRESUMEAUTOMATIC || wparam == PBT_APMRESUMESUSPEND ||
             wparam == PBT_APMRESUMECRITICAL))
        {
            reach_ui_event event = {};
            event.type = REACH_UI_EVENT_DISPLAY_CHANGED;
            reach_platform_window_queue_event(window, &event);
        }
        return DefWindowProcW(hwnd, message, wparam, lparam);
    case WM_DEVICECHANGE:
        if (window != nullptr && (wparam == DBT_DEVNODES_CHANGED || wparam == DBT_CONFIGCHANGED))
        {
            reach_ui_event event = {};
            event.type = REACH_UI_EVENT_MONITOR_TOPOLOGY_HINT;
            reach_platform_window_queue_event(window, &event);
        }
        return DefWindowProcW(hwnd, message, wparam, lparam);
    case WM_SETTINGCHANGE:
        if (window != nullptr)
        {
            reach_ui_event event = {};
            event.type = wparam == SPI_SETWORKAREA ? REACH_UI_EVENT_DISPLAY_CHANGED
                                                   : REACH_UI_EVENT_MONITOR_TOPOLOGY_HINT;
            reach_platform_window_queue_event(window, &event);
        }
        return DefWindowProcW(hwnd, message, wparam, lparam);
    case WM_SYSKEYDOWN:
        if (window != nullptr && (window->window_flags & REACH_WINDOW_TEXT_INPUT) != 0 &&
            wparam == VK_MENU)
        {
            if ((HIWORD(lparam) & KF_REPEAT) == 0)
            {
                reach_ui_event event = {};
                event.type = REACH_UI_EVENT_MODIFIERS_CHANGED;
                event.modifiers = reach_platform_window_modifiers() | REACH_UI_EVENT_MODIFIER_ALT;
                reach_platform_window_queue_event(window, &event);
            }
            return 0;
        }
        return DefWindowProcW(hwnd, message, wparam, lparam);
    case WM_SYSKEYUP:
        if (window != nullptr && (window->window_flags & REACH_WINDOW_TEXT_INPUT) != 0 &&
            wparam == VK_MENU)
        {
            reach_ui_event event = {};
            event.type = REACH_UI_EVENT_MODIFIERS_CHANGED;
            event.modifiers = reach_platform_window_modifiers() & ~REACH_UI_EVENT_MODIFIER_ALT;
            reach_platform_window_queue_event(window, &event);
            return 0;
        }
        return DefWindowProcW(hwnd, message, wparam, lparam);
    case WM_KEYUP:
        if (window != nullptr && (window->window_flags & REACH_WINDOW_TEXT_INPUT) != 0 &&
            wparam == VK_SHIFT)
        {
            reach_ui_event event = {};
            event.type = REACH_UI_EVENT_MODIFIERS_CHANGED;
            event.modifiers = reach_platform_window_modifiers();
            reach_platform_window_queue_event(window, &event);
        }
        return DefWindowProcW(hwnd, message, wparam, lparam);
    case WM_KEYDOWN:
        if (window != nullptr)
        {
            reach_ui_event event = {};
            event.modifiers = reach_platform_window_modifiers();
            int32_t ctrl_down = (event.modifiers & REACH_UI_EVENT_MODIFIER_CTRL) != 0;
            int32_t first_press = (HIWORD(lparam) & KF_REPEAT) == 0;
            if (wparam == VK_ESCAPE)
            {
                event.type = REACH_UI_EVENT_ESCAPE;
            }
            else if (wparam == VK_RETURN)
            {
                event.type = REACH_UI_EVENT_ENTER;
            }
            else if (wparam == VK_UP)
            {
                event.type = REACH_UI_EVENT_ARROW_UP;
            }
            else if (wparam == VK_DOWN)
            {
                event.type = REACH_UI_EVENT_ARROW_DOWN;
            }
            else if (wparam == VK_LEFT && (window->window_flags & REACH_WINDOW_TEXT_INPUT) == 0)
            {
                event.type = REACH_UI_EVENT_ARROW_LEFT;
            }
            else if (wparam == VK_RIGHT && (window->window_flags & REACH_WINDOW_TEXT_INPUT) == 0)
            {
                event.type = REACH_UI_EVENT_ARROW_RIGHT;
            }
            else if (wparam == VK_TAB && (window->window_flags & REACH_WINDOW_TEXT_INPUT) != 0)
            {
                event.type = REACH_UI_EVENT_TAB;
            }
            else if (wparam == VK_SHIFT)
            {
                if (first_press && (window->window_flags & REACH_WINDOW_TEXT_INPUT) != 0)
                {
                    event.type = REACH_UI_EVENT_MODIFIERS_CHANGED;
                }
            }
            else if ((window->window_flags & REACH_WINDOW_TEXT_INPUT) != 0)
            {
                reach_ui_edit_key edit_key = REACH_UI_EDIT_KEY_NONE;
                switch (wparam)
                {
                case VK_BACK:
                    edit_key = REACH_UI_EDIT_KEY_BACKSPACE;
                    break;
                case VK_DELETE:
                    edit_key = REACH_UI_EDIT_KEY_DELETE;
                    break;
                case VK_LEFT:
                    edit_key = REACH_UI_EDIT_KEY_LEFT;
                    break;
                case VK_RIGHT:
                    edit_key = REACH_UI_EDIT_KEY_RIGHT;
                    break;
                case VK_HOME:
                    edit_key = REACH_UI_EDIT_KEY_HOME;
                    break;
                case VK_END:
                    edit_key = REACH_UI_EDIT_KEY_END;
                    break;
                case 'A':
                    if (ctrl_down)
                    {
                        edit_key = REACH_UI_EDIT_KEY_SELECT_ALL;
                    }
                    break;
                case 'V':
                    if (ctrl_down)
                    {
                        edit_key = REACH_UI_EDIT_KEY_PASTE;
                    }
                    break;
                default:
                    break;
                }
                if (edit_key != REACH_UI_EDIT_KEY_NONE)
                {
                    event.type = REACH_UI_EVENT_TEXT_EDIT;
                    event.id = (uint32_t)edit_key;
                }
            }
            if (event.type != REACH_UI_EVENT_NONE)
            {
                reach_platform_window_queue_event(window, &event);
                return 0;
            }
        }
        return DefWindowProcW(hwnd, message, wparam, lparam);
    case WM_CHAR:
        if (window != nullptr && ((window->window_flags & REACH_WINDOW_TEXT_INPUT) != 0))
        {

            if (wparam >= 0x20 && wparam != 0x7F)
            {
                reach_ui_event event = {};
                event.type = REACH_UI_EVENT_TEXT_CHAR;
                event.id = (uint32_t)wparam;
                reach_platform_window_queue_event(window, &event);
                return 0;
            }
        }
        return DefWindowProcW(hwnd, message, wparam, lparam);
    case WM_LBUTTONDOWN:
    case WM_MBUTTONDOWN:
    case WM_RBUTTONDOWN:
    case WM_LBUTTONDBLCLK:
    case WM_MBUTTONDBLCLK:
    case WM_RBUTTONDBLCLK:
        if (window != nullptr)
        {
            const bool primary = message == WM_LBUTTONDOWN || message == WM_LBUTTONDBLCLK;
            const bool middle = message == WM_MBUTTONDOWN || message == WM_MBUTTONDBLCLK;
            if (message == WM_LBUTTONDOWN && primary &&
                reach_platform_window_point_in_caption(window, (float)GET_X_LPARAM(lparam),
                                                       (float)GET_Y_LPARAM(lparam)))
            {
                ReleaseCapture();
                SendMessageW(hwnd, WM_NCLBUTTONDOWN, HTCAPTION, 0);
                return 0;
            }
            POINT point = {};
            point.x = GET_X_LPARAM(lparam);
            point.y = GET_Y_LPARAM(lparam);
            ClientToScreen(hwnd, &point);

            reach_ui_event event = {};
            event.type = REACH_UI_EVENT_POINTER_DOWN;
            event.button = primary  ? REACH_POINTER_BUTTON_PRIMARY
                           : middle ? REACH_POINTER_BUTTON_MIDDLE
                                    : REACH_POINTER_BUTTON_SECONDARY;
            event.double_click = message == WM_LBUTTONDBLCLK || message == WM_MBUTTONDBLCLK ||
                                 message == WM_RBUTTONDBLCLK;
            event.modifiers = reach_platform_window_modifiers();
            event.x = point.x;
            event.y = point.y;
            reach_platform_window_queue_event(window, &event);
        }
        return 0;
    case WM_LBUTTONUP:
    case WM_MBUTTONUP:
    case WM_RBUTTONUP:
        if (window != nullptr)
        {
            POINT point = {};
            point.x = GET_X_LPARAM(lparam);
            point.y = GET_Y_LPARAM(lparam);
            ClientToScreen(hwnd, &point);
            reach_ui_event event = {};
            event.type = REACH_UI_EVENT_POINTER_UP;
            event.button = message == WM_RBUTTONUP   ? REACH_POINTER_BUTTON_SECONDARY
                           : message == WM_MBUTTONUP ? REACH_POINTER_BUTTON_MIDDLE
                                                     : REACH_POINTER_BUTTON_PRIMARY;
            event.modifiers = reach_platform_window_modifiers();
            event.x = point.x;
            event.y = point.y;
            reach_platform_window_queue_event(window, &event);
        }
        return 0;
    case WM_MOUSEMOVE:
        if (window != nullptr)
        {
            if (!window->pointer_move_enabled)
            {
                return 0;
            }
            if (!window->tracking_mouse_leave)
            {
                TRACKMOUSEEVENT track = {};
                track.cbSize = sizeof(track);
                track.dwFlags = TME_LEAVE;
                track.hwndTrack = hwnd;
                window->tracking_mouse_leave = TrackMouseEvent(&track) ? 1 : 0;
            }
            POINT point = {};
            point.x = GET_X_LPARAM(lparam);
            point.y = GET_Y_LPARAM(lparam);
            ClientToScreen(hwnd, &point);
            reach_ui_event event = {};
            event.type = REACH_UI_EVENT_POINTER_MOVE;
            event.x = point.x;
            event.y = point.y;
            reach_platform_window_queue_event(window, &event);
        }
        return 0;
    case WM_MOUSEWHEEL:
        if (window != nullptr)
        {
            reach_ui_event event = {};
            event.type = REACH_UI_EVENT_POINTER_WHEEL;
            event.x = GET_X_LPARAM(lparam);
            event.y = GET_Y_LPARAM(lparam);
            event.wheel_delta = GET_WHEEL_DELTA_WPARAM(wparam);
            reach_platform_window_queue_event(window, &event);
            return 0;
        }
        return DefWindowProcW(hwnd, message, wparam, lparam);
    case WM_MOUSELEAVE:
        if (window != nullptr)
        {
            window->tracking_mouse_leave = 0;
            reach_ui_event event = {};
            event.type = REACH_UI_EVENT_POINTER_LEAVE;
            reach_platform_window_queue_event(window, &event);
        }
        return 0;
    case WM_CANCELMODE:
        if (window != nullptr)
        {
            window->tracking_mouse_leave = 0;
            reach_ui_event event = {};
            event.type = REACH_UI_EVENT_POINTER_CANCEL;
            reach_platform_window_queue_event(window, &event);
        }
        reach_platform_window_release_capture(hwnd);
        return DefWindowProcW(hwnd, message, wparam, lparam);
    case WM_CAPTURECHANGED:
        if (window != nullptr)
        {
            if (window->suppress_capture_changed)
            {
                window->suppress_capture_changed = 0;
                return DefWindowProcW(hwnd, message, wparam, lparam);
            }
            window->tracking_mouse_leave = 0;
            reach_ui_event event = {};
            event.type = REACH_UI_EVENT_POINTER_CANCEL;
            reach_platform_window_queue_event(window, &event);
        }
        return DefWindowProcW(hwnd, message, wparam, lparam);
    case WM_SIZE:
    case WM_MOVE:
        if (window != nullptr && (window->window_flags & REACH_WINDOW_BOUNDS_EVENTS) != 0)
        {
            reach_ui_event event = {};
            event.type = REACH_UI_EVENT_WINDOW_BOUNDS_CHANGED;
            reach_platform_window_queue_event(window, &event);
        }
        return DefWindowProcW(hwnd, message, wparam, lparam);
    case WM_ERASEBKGND:
        return 1;
    default:
        return DefWindowProcW(hwnd, message, wparam, lparam);
    }

    return DefWindowProcW(hwnd, message, wparam, lparam);
}

static reach_result reach_register_platform_class(const wchar_t *class_name, int icon_resource)
{
    WNDCLASSEXW wc = {};
    wc.cbSize = sizeof(wc);
    wc.style = CS_DBLCLKS;
    wc.lpfnWndProc = reach_window_proc;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
    wc.hIcon = reach_load_window_icon(icon_resource, GetSystemMetrics(SM_CXICON),
                                      GetSystemMetrics(SM_CYICON));
    wc.hIconSm = reach_load_window_icon(icon_resource, GetSystemMetrics(SM_CXSMICON),
                                        GetSystemMetrics(SM_CYSMICON));
    wc.lpszClassName = class_name;
    return RegisterClassExW(&wc) != 0 || GetLastError() == ERROR_CLASS_ALREADY_EXISTS ? REACH_OK
                                                                                      : REACH_ERROR;
}

static DWORD reach_window_ex_style(uint32_t window_flags, HWND owner)
{
    DWORD style =
        (window_flags & REACH_WINDOW_APPLICATION) != 0 ? WS_EX_APPWINDOW : WS_EX_TOOLWINDOW;
    style |= (window_flags & REACH_WINDOW_COMPOSITION_BACKED) != 0 ? WS_EX_NOREDIRECTIONBITMAP
                                                                   : WS_EX_LAYERED;
    if (owner == nullptr &&
        (window_flags & (REACH_WINDOW_APPLICATION | REACH_WINDOW_AMONG_APPS)) == 0)
    {
        style |= WS_EX_TOPMOST;
    }
    if ((window_flags & REACH_WINDOW_CLICK_THROUGH) != 0)
    {
        style |= WS_EX_LAYERED | WS_EX_TRANSPARENT;
    }
    if ((window_flags & REACH_WINDOW_ACTIVATE) == 0)
    {
        style |= WS_EX_NOACTIVATE;
    }
    return style;
}

static reach_result reach_platform_window_show(reach_platform_window *window)
{
    if (window == nullptr || window->hwnd == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }

    if (window->owner != nullptr)
    {
        HWND insert_after =
            IsWindow(window->owner) ? GetWindow(window->owner, GW_HWNDPREV) : nullptr;
        if (insert_after == window->hwnd)
        {
            if (!IsWindowVisible(window->hwnd))
            {
                ShowWindow(window->hwnd, SW_SHOWNOACTIVATE);
            }
            return REACH_OK;
        }
        SetWindowPos(window->hwnd, insert_after != nullptr ? insert_after : HWND_TOP, 0, 0, 0, 0,
                     SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_SHOWWINDOW);
        return REACH_OK;
    }

    int32_t no_activate = (window->window_flags & REACH_WINDOW_ACTIVATE) == 0;
    if (no_activate && IsWindowVisible(window->hwnd))
    {
        return REACH_OK;
    }

    int show_command =
        no_activate ? SW_SHOWNOACTIVATE : (IsIconic(window->hwnd) ? SW_RESTORE : SW_SHOW);
    ShowWindow(window->hwnd, show_command);
    if (no_activate)
    {
        SetWindowPos(window->hwnd, nullptr, 0, 0, 0, 0,
                     SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOOWNERZORDER |
                         SWP_SHOWWINDOW);
    }
    else
    {
        (void)reach_window_take_foreground_any_thread(window->hwnd, REACH_WINDOW_FOCUS_KEYBOARD);
    }
    return REACH_OK;
}

static reach_result reach_platform_window_hide(reach_platform_window *window)
{
    if (window == nullptr || window->hwnd == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }

    reach_platform_window_release_capture(window->hwnd);
    ShowWindow(window->hwnd, SW_HIDE);
    return REACH_OK;
}

static reach_result reach_platform_window_apply_region(reach_platform_window *window)
{
    int32_t shaped = (window->window_flags & REACH_WINDOW_SHAPED_BY_INPUT) != 0 &&
                     window->input_regions_active != 0;
    int clipped = 0;
    RECT region = {};
    if (window->clip_requested)
    {
        RECT bounds = {};
        if (!GetWindowRect(window->hwnd, &bounds))
        {
            return REACH_ERROR;
        }
        RECT clip = {(LONG)floorf(window->clip_bounds.x), (LONG)floorf(window->clip_bounds.y),
                     (LONG)ceilf(window->clip_bounds.x + window->clip_bounds.width),
                     (LONG)ceilf(window->clip_bounds.y + window->clip_bounds.height)};
        RECT visible = {};
        if (clip.right > clip.left && clip.bottom > clip.top &&
            IntersectRect(&visible, &bounds, &clip))
        {
            OffsetRect(&visible, -bounds.left, -bounds.top);
        }
        RECT whole = {0, 0, bounds.right - bounds.left, bounds.bottom - bounds.top};
        clipped = !EqualRect(&visible, &whole) ? 1 : 0;
        region = visible;
    }

    if (!shaped && clipped == window->clip_applied && !window->input_shape_applied &&
        (!clipped || EqualRect(&region, &window->clip_region)))
    {
        return REACH_OK;
    }

    HRGN handle = nullptr;
    if (shaped)
    {
        handle = CreateRectRgn(0, 0, 0, 0);
        if (handle == nullptr)
        {
            return REACH_ERROR;
        }
        for (size_t index = 0; index < window->input_region_count; ++index)
        {
            const reach_rect_f32 &part_rect = window->input_regions[index];
            HRGN part = CreateRectRgn((int)floorf(part_rect.x), (int)floorf(part_rect.y),
                                      (int)ceilf(part_rect.x + part_rect.width),
                                      (int)ceilf(part_rect.y + part_rect.height));
            if (part != nullptr)
            {
                (void)CombineRgn(handle, handle, part, RGN_OR);
                DeleteObject(part);
            }
        }
        if (clipped)
        {
            HRGN clip_rgn = CreateRectRgn(region.left, region.top, region.right, region.bottom);
            if (clip_rgn == nullptr)
            {
                DeleteObject(handle);
                return REACH_ERROR;
            }
            (void)CombineRgn(handle, handle, clip_rgn, RGN_AND);
            DeleteObject(clip_rgn);
        }
    }
    else if (clipped)
    {
        handle = CreateRectRgn(region.left, region.top, region.right, region.bottom);
        if (handle == nullptr)
        {
            return REACH_ERROR;
        }
    }

    BOOL redraw = (window->window_flags & REACH_WINDOW_COMPOSITION_BACKED) == 0 ? TRUE : FALSE;
    if (SetWindowRgn(window->hwnd, handle, redraw) == 0)
    {
        if (handle != nullptr)
        {
            DeleteObject(handle);
        }
        return REACH_ERROR;
    }
    window->clip_applied = clipped;
    window->clip_region = region;
    window->input_shape_applied = shaped ? 1 : 0;
    return REACH_OK;
}

static reach_result reach_platform_window_set_bounds(reach_platform_window *window,
                                                     reach_rect_f32 bounds)
{
    if (window == nullptr || window->hwnd == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }

    int x = (int)floorf(bounds.x);
    int y = (int)floorf(bounds.y);
    int width = (int)ceilf(bounds.x + bounds.width) - x;
    int height = (int)ceilf(bounds.y + bounds.height) - y;
    if (width < 0)
        width = 0;
    if (height < 0)
        height = 0;

    window->setting_bounds = 1;
    BOOL ok =
        SetWindowPos(window->hwnd, nullptr, x, y, width, height, SWP_NOACTIVATE | SWP_NOZORDER);
    window->setting_bounds = 0;
    if (!ok)
    {
        return REACH_ERROR;
    }
    return reach_platform_window_apply_region(window);
}

static reach_result reach_platform_window_set_clip_bounds(reach_platform_window *window,
                                                          const reach_rect_f32 *screen_bounds)
{
    if (window == nullptr || window->hwnd == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }

    window->clip_requested = screen_bounds != nullptr ? 1 : 0;
    window->clip_bounds = screen_bounds != nullptr ? *screen_bounds : reach_rect_f32{};
    return reach_platform_window_apply_region(window);
}

static reach_result reach_platform_window_set_caption(reach_platform_window *window,
                                                      const reach_platform_window_caption *caption)
{
    REACH_ASSERT(window != nullptr);
    if (window == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }

    if (caption == nullptr)
    {
        window->caption = {};
        return REACH_OK;
    }

    window->caption = *caption;
    if (window->caption.exclusion_count > REACH_PLATFORM_WINDOW_MAX_CAPTION_EXCLUSIONS)
    {
        window->caption.exclusion_count = REACH_PLATFORM_WINDOW_MAX_CAPTION_EXCLUSIONS;
    }
    return REACH_OK;
}

static reach_result reach_platform_window_get_bounds(const reach_platform_window *window,
                                                     reach_rect_f32 *out_bounds)
{
    if (window == nullptr || window->hwnd == nullptr || out_bounds == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }

    RECT rect = {};
    if (!GetWindowRect(window->hwnd, &rect))
    {
        return REACH_ERROR;
    }

    out_bounds->x = (float)rect.left;
    out_bounds->y = (float)rect.top;
    out_bounds->width = (float)(rect.right - rect.left);
    out_bounds->height = (float)(rect.bottom - rect.top);
    return REACH_OK;
}

static float reach_platform_window_dpi_scale(const reach_platform_window *window)
{
    if (window == nullptr || window->hwnd == nullptr)
    {
        return 1.0f;
    }
    UINT dpi = GetDpiForWindow(window->hwnd);
    return dpi > 0 ? (float)dpi / 96.0f : 1.0f;
}

static reach_result
reach_platform_window_set_event_callback(reach_platform_window *window,
                                         reach_platform_window_event_callback callback, void *user)
{
    if (window == nullptr || window->hwnd == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }

    window->callback = callback;
    window->callback_user = user;
    return REACH_OK;
}

static int32_t reach_platform_window_has_pending_events(const reach_platform_window *window)
{
    return window != nullptr && window->pending_event_count > 0;
}

static reach_result reach_platform_window_dispatch_events(reach_platform_window *window)
{
    if (window == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }

    if (window->callback == nullptr || window->pending_event_count == 0)
    {
        return REACH_OK;
    }

    reach_ui_event events[REACH_PLATFORM_WINDOW_MAX_PENDING_EVENTS] = {};
    size_t event_count = window->pending_event_count;
    for (size_t index = 0; index < event_count; ++index)
    {
        events[index] = window->pending_events[index];
    }
    window->pending_event_count = 0;

    for (size_t index = 0; index < event_count; ++index)
    {
        window->callback(window->callback_user, &events[index]);
    }

    return REACH_OK;
}

static reach_result reach_platform_window_set_pointer_move_enabled(reach_platform_window *window,
                                                                   int32_t enabled)
{
    if (window == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }

    window->pointer_move_enabled = enabled ? 1 : 0;

    if (!window->pointer_move_enabled)
    {
        if (window->tracking_mouse_leave)
        {
            TRACKMOUSEEVENT track = {};
            track.cbSize = sizeof(track);
            track.dwFlags = TME_LEAVE | TME_CANCEL;
            track.hwndTrack = window->hwnd;
            (void)TrackMouseEvent(&track);
        }
        window->tracking_mouse_leave = 0;
    }

    return REACH_OK;
}

static reach_result reach_platform_window_set_pointer_capture(reach_platform_window *window,
                                                              int32_t enabled)
{
    if (window == nullptr || window->hwnd == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }

    if (enabled)
    {
        SetCapture(window->hwnd);
        return GetCapture() == window->hwnd ? REACH_OK : REACH_ERROR;
    }

    if (GetCapture() == window->hwnd)
    {
        window->suppress_capture_changed = 1;
        ReleaseCapture();
    }
    return REACH_OK;
}

static int32_t reach_platform_window_queue_event(reach_platform_window *window,
                                                 const reach_ui_event *event)
{
    if (window == nullptr || event == nullptr || event->type == REACH_UI_EVENT_NONE)
    {
        return 0;
    }

    if (event->type == REACH_UI_EVENT_POINTER_MOVE && window->pending_event_count > 0 &&
        window->pending_events[window->pending_event_count - 1].type == REACH_UI_EVENT_POINTER_MOVE)
    {
        window->pending_events[window->pending_event_count - 1] = *event;
        return 1;
    }

    if (event->type == REACH_UI_EVENT_MONITOR_TOPOLOGY_HINT)
    {
        for (size_t index = 0; index < window->pending_event_count; ++index)
        {
            if (window->pending_events[index].type == event->type)
            {
                return 1;
            }
        }
    }

    if (window->pending_event_count < REACH_PLATFORM_WINDOW_MAX_PENDING_EVENTS)
    {
        window->pending_events[window->pending_event_count++] = *event;
    }
    else
    {
        window->pending_events[REACH_PLATFORM_WINDOW_MAX_PENDING_EVENTS - 1] = *event;
    }
    return 1;
}

static reach_result reach_platform_window_take_keyboard_focus(reach_platform_window *window)
{
    if (window == nullptr || window->hwnd == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }
    (void)reach_window_take_foreground_any_thread(window->hwnd, REACH_WINDOW_FOCUS_KEYBOARD);
    return GetForegroundWindow() == window->hwnd ? REACH_OK : REACH_ERROR;
}

static reach_result reach_platform_window_raise(reach_platform_window *window)
{
    if (window == nullptr || window->hwnd == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }
    if (!IsWindow(window->hwnd))
    {
        return REACH_ERROR;
    }

    if ((window->window_flags & REACH_WINDOW_ACTIVATE) == 0)
    {
        ShowWindow(window->hwnd, SW_SHOWNOACTIVATE);
        return REACH_OK;
    }

    int show_command = IsIconic(window->hwnd) ? SW_RESTORE : SW_SHOW;
    ShowWindow(window->hwnd, show_command);
    (void)reach_window_take_foreground_any_thread(window->hwnd, REACH_WINDOW_FOCUS_RAISE |
                                                                    REACH_WINDOW_FOCUS_KEYBOARD);

    return IsWindow(window->hwnd) ? REACH_OK : REACH_ERROR;
}

static reach_result reach_platform_window_minimize(reach_platform_window *window)
{
    if (window == nullptr || window->hwnd == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }

    ShowWindow(window->hwnd, SW_MINIMIZE);
    return REACH_OK;
}

static int32_t reach_platform_window_is_minimized(const reach_platform_window *window)
{
    return window != nullptr && window->hwnd != nullptr && IsIconic(window->hwnd);
}

static int32_t reach_platform_window_is_active(const reach_platform_window *window)
{
    return window != nullptr && window->hwnd != nullptr && GetForegroundWindow() == window->hwnd;
}

static reach_window_id reach_platform_window_native_id(const reach_platform_window *window)
{
    return window == nullptr ? 0 : reinterpret_cast<reach_window_id>(window->hwnd);
}

static reach_result reach_platform_window_set_input_regions(reach_platform_window *window,
                                                            const reach_rect_f32 *regions,
                                                            size_t region_count)
{
    if (window == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }

    if (regions == nullptr || region_count == 0)
    {
        int32_t had_shape = window->input_shape_applied;
        window->input_region_count = 0;
        window->input_regions_active = 0;
        return had_shape ? reach_platform_window_apply_region(window) : REACH_OK;
    }

    int32_t shaped = (window->window_flags & REACH_WINDOW_SHAPED_BY_INPUT) != 0;
    int32_t shape_changed =
        shaped && (!window->input_shape_applied || window->input_region_count != region_count);

    if (region_count > REACH_PLATFORM_WINDOW_MAX_INPUT_REGIONS)
    {
        region_count = REACH_PLATFORM_WINDOW_MAX_INPUT_REGIONS;
    }

    for (size_t index = 0; index < region_count; ++index)
    {
        shape_changed |= shaped && !reach_rect_equal(window->input_regions[index], regions[index]);
        window->input_regions[index] = regions[index];
    }
    window->input_region_count = region_count;
    window->input_regions_active = 1;
    return shape_changed ? reach_platform_window_apply_region(window) : REACH_OK;
}

static void reach_platform_window_refresh_cursor(reach_platform_window *window)
{
    // WORKAROUND: Windows sends no WM_SETCURSOR under mouse capture, so the press-time cursor
    // stays.
    if (GetCapture() != nullptr)
        return;
    POINT point = {};
    if (window->hwnd == nullptr || !GetCursorPos(&point) ||
        WindowFromPoint(point) != window->hwnd ||
        SendMessageW(window->hwnd, WM_NCHITTEST, 0, MAKELPARAM(point.x, point.y)) != HTCLIENT)
        return;
    reach_platform_window_update_cursor(window, window->hwnd, true);
}

static reach_result reach_platform_window_set_cursor_region(reach_platform_window *window,
                                                            const reach_rect_f32 *region,
                                                            reach_cursor_kind kind)
{
    if (window == nullptr)
        return REACH_INVALID_ARGUMENT;
    const reach_cursor_kind previous_kind = window->cursor_kind;
    const reach_rect_f32 previous = window->cursor_region;
    window->cursor_kind = region != nullptr && region->width > 0.0f && region->height > 0.0f
                              ? kind
                              : REACH_CURSOR_DEFAULT;
    window->cursor_region =
        window->cursor_kind != REACH_CURSOR_DEFAULT ? *region : reach_rect_f32{};
    // WORKAROUND: Windows asks for the cursor only on mouse moves, so a region appearing under a
    // resting pointer refreshes it here.
    if (previous_kind != window->cursor_kind ||
        (window->cursor_kind != REACH_CURSOR_DEFAULT &&
         !reach_rect_equal(previous, window->cursor_region)))
        reach_platform_window_refresh_cursor(window);
    return REACH_OK;
}

static reach_result reach_platform_window_set_input_presentation(
    reach_platform_window *window, const reach_platform_window_input_presentation *presentation)
{
    if (window == nullptr)
        return REACH_INVALID_ARGUMENT;
    window->input_presentation =
        presentation != nullptr ? *presentation : reach_platform_window_input_presentation{};
    return REACH_OK;
}

static reach_result reach_platform_window_set_input_passthrough(reach_platform_window *window,
                                                                int32_t enabled)
{
    if (window == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }

    window->input_passthrough = enabled != 0;
    return REACH_OK;
}

static reach_result reach_platform_window_post_event_any_thread(reach_platform_window *window,
                                                                reach_ui_event_type type)
{
    if (window == nullptr || window->hwnd == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }

    UINT message = 0;
    switch (type)
    {
    case REACH_UI_EVENT_FEATURE_WORK_READY:
        message = REACH_WM_FEATURE_WORK_READY;
        break;
    case REACH_UI_EVENT_CONFIG_CHANGED:
        message = REACH_WM_CONFIG_CHANGED;
        break;
    case REACH_UI_EVENT_CLIPBOARD_CHANGED:
        message = REACH_WM_CLIPBOARD_CHANGED;
        break;
    case REACH_UI_EVENT_WALLPAPER_CHANGED:
        message = REACH_WM_WALLPAPER_CHANGED;
        break;
    case REACH_UI_EVENT_NOW_PLAYING_CHANGED:
        message = REACH_WM_NOW_PLAYING_CHANGED;
        break;
    case REACH_UI_EVENT_FILE_OPEN_REQUESTED:
        message = REACH_WM_FILE_OPEN_REQUESTED;
        break;
    case REACH_UI_EVENT_SYSTEM_STATS_CHANGED:
        message = REACH_WM_SYSTEM_STATS_CHANGED;
        break;
    case REACH_UI_EVENT_INPUT_LANGUAGE_CHANGED:
        message = REACH_WM_INPUT_LANGUAGE_CHANGED;
        break;
    case REACH_UI_EVENT_WALLPAPER_TONE_CHANGED:
        message = REACH_WM_WALLPAPER_TONE_CHANGED;
        break;
    case REACH_UI_EVENT_FOREGROUND_CHANGED:
        message = REACH_WM_FOREGROUND_CHANGED;
        break;
    default:
        return REACH_INVALID_ARGUMENT;
    }

    return PostMessageW(window->hwnd, message, 0, 0) ? REACH_OK : REACH_ERROR;
}

static reach_result reach_platform_window_post_ui_event_any_thread(reach_platform_window *window,
                                                                   const reach_ui_event *event)
{
    if (window == nullptr || window->hwnd == nullptr || event == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }
    return PostMessageW(window->hwnd, REACH_WM_DESKTOP_KEY, MAKEWPARAM(event->id, event->modifiers),
                        event->x)
               ? REACH_OK
               : REACH_ERROR;
}

static void reach_platform_window_destroy(reach_platform_window *window)
{
    if (window == nullptr)
    {
        return;
    }

    if (window->hwnd != nullptr)
    {
        reach_platform_window_unregister_taskman(window);
        reach_platform_window_unregister_session_notification(window);
        reach_platform_window_release_capture(window->hwnd);
        DestroyWindow(window->hwnd);
        window->hwnd = nullptr;
    }
    delete window;
}

static reach_result reach_windows_create_window(uint32_t window_flags, reach_window_id owner_id,
                                                const wchar_t *class_name, const wchar_t *title,
                                                int icon_resource,
                                                reach_platform_window_port *out_port)
{
    if (out_port == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }

    *out_port = {};
    HWND owner = reinterpret_cast<HWND>(owner_id);
    if (owner != nullptr && !IsWindow(owner))
    {
        return REACH_INVALID_ARGUMENT;
    }

    reach_result result = reach_register_platform_class(class_name, icon_resource);
    if (result != REACH_OK)
    {
        return result;
    }

    reach_platform_window *window = new (std::nothrow) reach_platform_window();
    if (window == nullptr)
    {
        return REACH_ERROR;
    }
    window->owner = owner;
    window->window_flags = window_flags;
    window->pointer_move_enabled = 1;
    DWORD style = owner != nullptr ? (WS_POPUP | WS_CLIPSIBLINGS) : WS_POPUP;
    window->hwnd =
        CreateWindowExW(reach_window_ex_style(window_flags, owner), class_name, title, style, 0, 0,
                        1, 1, owner, nullptr, GetModuleHandleW(nullptr), nullptr);
    if (window->hwnd == nullptr)
    {
        delete window;
        return REACH_ERROR;
    }
    if ((window_flags & REACH_WINDOW_CLICK_THROUGH) != 0)
    {
        (void)SetLayeredWindowAttributes(window->hwnd, 0, 255, LWA_ALPHA);
    }
    if (owner == nullptr)
    {
        HICON large_icon = reach_load_window_icon(icon_resource, GetSystemMetrics(SM_CXICON),
                                                  GetSystemMetrics(SM_CYICON));
        HICON small_icon = reach_load_window_icon(icon_resource, GetSystemMetrics(SM_CXSMICON),
                                                  GetSystemMetrics(SM_CYSMICON));
        if (large_icon != nullptr)
        {
            SendMessageW(window->hwnd, WM_SETICON, ICON_BIG, reinterpret_cast<LPARAM>(large_icon));
        }
        if (small_icon != nullptr)
        {
            SendMessageW(window->hwnd, WM_SETICON, ICON_SMALL,
                         reinterpret_cast<LPARAM>(small_icon));
        }
    }
    SetWindowLongPtrW(window->hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(window));
    reach_platform_window_register_session_notification(window);
    if ((window_flags & REACH_WINDOW_DESKTOP_MINIMIZE_SUPPORT) != 0)
    {
        reach_platform_window_register_taskman(window);
    }
    out_port->window = window;
    out_port->ops.show = reach_platform_window_show;
    out_port->ops.hide = reach_platform_window_hide;
    out_port->ops.set_bounds = reach_platform_window_set_bounds;
    out_port->ops.get_bounds = reach_platform_window_get_bounds;
    out_port->ops.dpi_scale = reach_platform_window_dpi_scale;
    out_port->ops.set_caption = reach_platform_window_set_caption;
    out_port->ops.set_event_callback = reach_platform_window_set_event_callback;
    out_port->ops.has_pending_events = reach_platform_window_has_pending_events;
    out_port->ops.dispatch_events = reach_platform_window_dispatch_events;
    out_port->ops.set_pointer_move_enabled = reach_platform_window_set_pointer_move_enabled;
    out_port->ops.set_pointer_capture = reach_platform_window_set_pointer_capture;
    out_port->ops.raise = reach_platform_window_raise;
    out_port->ops.minimize = reach_platform_window_minimize;
    out_port->ops.is_minimized = reach_platform_window_is_minimized;
    out_port->ops.is_active = reach_platform_window_is_active;
    out_port->ops.native_id = reach_platform_window_native_id;
    out_port->ops.post_event_any_thread = reach_platform_window_post_event_any_thread;
    out_port->ops.post_ui_event_any_thread = reach_platform_window_post_ui_event_any_thread;
    out_port->ops.set_input_passthrough = reach_platform_window_set_input_passthrough;
    out_port->ops.set_input_regions = reach_platform_window_set_input_regions;
    out_port->ops.set_input_presentation = reach_platform_window_set_input_presentation;
    out_port->ops.take_keyboard_focus = reach_platform_window_take_keyboard_focus;
    out_port->ops.set_cursor_region = reach_platform_window_set_cursor_region;
    out_port->ops.set_clip_bounds = reach_platform_window_set_clip_bounds;
    out_port->ops.destroy = reach_platform_window_destroy;
    return REACH_OK;
}

reach_result reach_windows_create_platform_window(uint32_t window_flags, reach_window_id owner,
                                                  reach_platform_window_port *out_port)
{
    return reach_windows_create_window(window_flags, owner, L"ReachPlatformWindow", L"Reach",
                                       IDI_ICON1, out_port);
}

reach_result reach_windows_create_settings_window(uint32_t window_flags,
                                                  reach_platform_window_port *out_port)
{
    return reach_windows_create_window(window_flags, 0, L"ReachSettingsWindow", L"Reach Settings",
                                       IDI_SETTINGS_ICON, out_port);
}
