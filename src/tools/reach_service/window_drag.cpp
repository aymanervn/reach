#include "window_drag.h"

#include "window_placement.h"
#include "../../adapters/windows/window_management/window_query_win32.h"
#include "../../adapters/windows/mouse_hook_thread_win32.h"

#include <limits.h>
#include <windowsx.h>

static const UINT REACH_DRAG_WM_PULL = WM_APP + 60;
static const UINT REACH_DRAG_WM_CARRY = WM_APP + 61;
static const UINT REACH_DRAG_WM_RELEASE = WM_APP + 62;
static const UINT REACH_DRAG_WM_ESCAPE = WM_APP + 63;
static const WPARAM REACH_DRAG_MOVE_COMMAND = SC_MOVE | HTCAPTION;
static const UINT REACH_DRAG_ASK_MS = 100;
static const UINT REACH_DRAG_RESTART_MS = 500;
static const ULONGLONG REACH_DRAG_STEP_MS = 100;
static const UINT REACH_DRAG_SETTLE_MS = 40;
static const LONG REACH_DRAG_SETTLE_GAP = 64;

enum reach_drag_hook_mode : LONG
{
    REACH_DRAG_HOOK_OFF = 0,
    REACH_DRAG_HOOK_WATCH = 1,
    REACH_DRAG_HOOK_CARRY = 2,
};

struct reach_drag_hook_state
{
    volatile LONG mode;
    HWND volatile watched;
    HWND volatile pressed;
    POINT press;
    volatile LONG pointer_x;
    volatile LONG pointer_y;
    volatile LONG carry_pending;
};

struct reach_drag_state
{
    reach_service_window_manipulation record;
    HWND window;
    RECT start_window;
    UINT start_dpi;
    int32_t relevant;
    int32_t classified;
    int32_t loosening;
    int32_t ending_move;
    RECT held;
    POINT held_at;
    int32_t pulled;
    RECT pulled_from;
    RECT pulled_to;
    int32_t carried;
    POINT carry_grab;
    LONG carry_limit;
    POINT carry_target;
    ULONGLONG carry_step;
    int32_t from_maximized;
    POINT maximized_press;
    RECT maximized_frame;
    RECT own;
    int32_t has_own;
    int32_t clipped;
    HMONITOR clip_monitor;
    RECT clip;
    LONG grab_left;
    LONG grab_top;
    int32_t grab_known;
    LONG clip_offset;
};

static reach_window_drag_callbacks g_callbacks;
static reach_drag_state g_drag;
static reach_drag_hook_state g_hook_state;
static reach_mouse_hook *g_hook;
static DWORD g_drag_thread;
static uint32_t g_session_counter;
static UINT_PTR g_restart_timer;
static UINT_PTR g_settle_timer;

static int32_t reach_drag_primary_button_down(void)
{
    int key = GetSystemMetrics(SM_SWAPBUTTON) ? VK_RBUTTON : VK_LBUTTON;
    return (GetAsyncKeyState(key) & 0x8000) != 0;
}

static LRESULT CALLBACK reach_drag_mouse_proc(int code, WPARAM wparam, LPARAM lparam)
{
    if (code != HC_ACTION)
    {
        return CallNextHookEx(nullptr, code, wparam, lparam);
    }
    const MSLLHOOKSTRUCT *mouse = reinterpret_cast<const MSLLHOOKSTRUCT *>(lparam);
    LONG mode = InterlockedCompareExchange(&g_hook_state.mode, 0, 0);
    if (mode == REACH_DRAG_HOOK_WATCH)
    {
        if (wparam == WM_LBUTTONDOWN)
        {
            HWND root = GetAncestor(WindowFromPoint(mouse->pt), GA_ROOT);
            g_hook_state.press = mouse->pt;
            g_hook_state.pressed = root == g_hook_state.watched ? root : nullptr;
        }
        else if (wparam == WM_LBUTTONUP)
        {
            g_hook_state.pressed = nullptr;
        }
        else if (wparam == WM_MOUSEMOVE && g_hook_state.pressed != nullptr)
        {
            LONG dx = mouse->pt.x - g_hook_state.press.x;
            LONG dy = mouse->pt.y - g_hook_state.press.y;
            dx = dx < 0 ? -dx : dx;
            dy = dy < 0 ? -dy : dy;
            if (dx > GetSystemMetrics(SM_CXDRAG) || dy > GetSystemMetrics(SM_CYDRAG))
            {
                HWND pressed = g_hook_state.pressed;
                g_hook_state.pressed = nullptr;
                (void)PostThreadMessageW(g_drag_thread, REACH_DRAG_WM_PULL,
                                         reinterpret_cast<WPARAM>(pressed),
                                         MAKELPARAM(g_hook_state.press.x, g_hook_state.press.y));
            }
        }
    }
    else if (mode == REACH_DRAG_HOOK_CARRY)
    {
        g_hook_state.pointer_x = mouse->pt.x;
        g_hook_state.pointer_y = mouse->pt.y;
        if (wparam == WM_MOUSEMOVE)
        {
            if (InterlockedExchange(&g_hook_state.carry_pending, 1) == 0)
            {
                (void)PostThreadMessageW(g_drag_thread, REACH_DRAG_WM_CARRY, 0, 0);
            }
        }
        else if (wparam == WM_LBUTTONUP)
        {
            InterlockedExchange(&g_hook_state.mode, REACH_DRAG_HOOK_OFF);
            (void)PostThreadMessageW(g_drag_thread, REACH_DRAG_WM_RELEASE, 0, 0);
        }
    }
    return CallNextHookEx(nullptr, code, wparam, lparam);
}

static void reach_drag_set_hook(reach_drag_hook_mode mode)
{
    if (mode != REACH_DRAG_HOOK_OFF && g_hook == nullptr &&
        reach_windows_install_mouse_hook(reach_drag_mouse_proc, &g_hook) != REACH_OK)
    {
        g_hook = nullptr;
        mode = REACH_DRAG_HOOK_OFF;
    }
    InterlockedExchange(&g_hook_state.mode, mode);
    if (mode == REACH_DRAG_HOOK_OFF && g_hook != nullptr)
    {
        reach_windows_remove_mouse_hook(g_hook);
        g_hook = nullptr;
    }
}

static int32_t reach_drag_hits_caption(HWND hwnd, POINT point)
{
    DWORD_PTR hit = 0;
    return SendMessageTimeoutW(hwnd, WM_NCHITTEST, 0, MAKELPARAM(point.x, point.y),
                               SMTO_ABORTIFHUNG, REACH_DRAG_ASK_MS, &hit) != 0 &&
           static_cast<LRESULT>(hit) == HTCAPTION;
}

static int32_t reach_drag_on_caption(HWND hwnd, POINT point)
{
    HWND inner = WindowFromPoint(point);
    if (inner != nullptr && inner != hwnd && GetAncestor(inner, GA_ROOT) == hwnd &&
        (GetWindowLongPtrW(inner, GWL_STYLE) & WS_CAPTION) != WS_CAPTION &&
        reach_drag_hits_caption(inner, point))
    {
        return 1;
    }
    return reach_drag_hits_caption(hwnd, point);
}

struct reach_drag_above_query
{
    RECT monitor;
    LONG x;
    int32_t found;
};

static BOOL CALLBACK reach_drag_above_proc(HMONITOR monitor, HDC dc, LPRECT rect, LPARAM param)
{
    (void)monitor;
    (void)dc;
    reach_drag_above_query *query = reinterpret_cast<reach_drag_above_query *>(param);
    if (rect->bottom == query->monitor.top && query->x >= rect->left && query->x < rect->right)
    {
        query->found = 1;
        return FALSE;
    }
    return TRUE;
}

static int32_t reach_drag_top_limit(POINT pointer, HMONITOR *out_monitor, LONG *out_limit)
{
    HMONITOR monitor = MonitorFromPoint(pointer, MONITOR_DEFAULTTONEAREST);
    MONITORINFO info = {};
    info.cbSize = sizeof(info);
    *out_monitor = monitor;
    if (!GetMonitorInfoW(monitor, &info))
    {
        return 0;
    }
    reach_drag_above_query query = {info.rcMonitor, pointer.x, 0};
    (void)EnumDisplayMonitors(nullptr, nullptr, reach_drag_above_proc,
                              reinterpret_cast<LPARAM>(&query));
    *out_limit = info.rcWork.top;
    return !query.found;
}

static void reach_drag_release_clip(void)
{
    if (g_drag.clipped)
    {
        (void)ClipCursor(nullptr);
    }
    g_drag.clipped = 0;
    g_drag.clip_monitor = nullptr;
}

static int32_t reach_drag_pointer_ignores_clip(POINT pointer)
{
    return g_drag.clipped && pointer.y < g_drag.clip.top;
}

static int32_t reach_drag_pinned(POINT pointer, HMONITOR monitor)
{
    return g_drag.clipped && monitor == g_drag.clip_monitor && pointer.y == g_drag.clip.top;
}

static void reach_drag_stop_settle_timer(void)
{
    if (g_settle_timer != 0)
    {
        (void)KillTimer(nullptr, g_settle_timer);
        g_settle_timer = 0;
    }
}

static void CALLBACK reach_drag_settled(HWND hwnd, UINT message, UINT_PTR timer, DWORD time)
{
    (void)hwnd;
    (void)message;
    (void)time;
    (void)KillTimer(nullptr, timer);
    g_settle_timer = 0;
    HMONITOR monitor = nullptr;
    LONG limit = 0;
    RECT frame = {};
    POINT pointer = {};
    if (g_drag.window == nullptr || g_drag.carried || g_drag.loosening || !GetCursorPos(&pointer) ||
        !reach_window_placement_frame(g_drag.window, &frame) ||
        !reach_drag_top_limit(pointer, &monitor, &limit) || !reach_drag_pinned(pointer, monitor) ||
        frame.top == limit || frame.top - limit > REACH_DRAG_SETTLE_GAP)
    {
        return;
    }
    const LONG gap = frame.top - limit;
    RECT clip = g_drag.clip;
    clip.top -= gap;
    if (ClipCursor(&clip))
    {
        g_drag.clip = clip;
        g_drag.clip_offset -= gap;
        (void)SetCursorPos(pointer.x, clip.top);
    }
}

static void reach_drag_hold_below_limit(const RECT *frame, POINT pointer)
{
    HMONITOR monitor = nullptr;
    LONG limit = 0;
    int32_t limited = reach_drag_top_limit(pointer, &monitor, &limit);
    if (!limited)
    {
        reach_drag_release_clip();
        g_drag.record.flags &= ~REACH_SERVICE_MANIPULATION_AT_STOP;
        return;
    }
    const int32_t pinned = reach_drag_pinned(pointer, monitor);
    if (pinned && frame->top != limit)
    {
        g_settle_timer =
            SetTimer(nullptr, g_settle_timer, REACH_DRAG_SETTLE_MS, reach_drag_settled);
    }
    if ((g_drag.record.flags & REACH_SERVICE_MANIPULATION_MOVE) != 0 &&
        (pinned || frame->top <= limit + 1))
    {
        g_drag.record.flags |= REACH_SERVICE_MANIPULATION_AT_STOP;
    }
    else
    {
        g_drag.record.flags &= ~REACH_SERVICE_MANIPULATION_AT_STOP;
    }
    if (g_drag.carried)
    {
        g_drag.carry_limit = limit;
        return;
    }
    if (g_drag.clipped && monitor == g_drag.clip_monitor)
    {
        return;
    }
    if (!g_drag.clipped)
    {
        if (!g_drag.grab_known)
        {
            g_drag.grab_top = pointer.y - frame->top;
        }
        g_drag.clip_offset = 0;
    }
    RECT clip = {};
    clip.left = GetSystemMetrics(SM_XVIRTUALSCREEN);
    clip.right = clip.left + GetSystemMetrics(SM_CXVIRTUALSCREEN);
    clip.bottom = GetSystemMetrics(SM_YVIRTUALSCREEN) + GetSystemMetrics(SM_CYVIRTUALSCREEN);
    clip.top = limit + g_drag.grab_top + g_drag.clip_offset;
    if (ClipCursor(&clip))
    {
        g_drag.clipped = 1;
        g_drag.clip = clip;
        g_drag.clip_monitor = monitor;
    }
}

static void reach_drag_publish(void)
{
    if (g_drag.relevant)
    {
        g_callbacks.publish(&g_drag.record);
    }
}

static void reach_drag_update_pointer(POINT pointer)
{
    g_drag.record.pointer_x = pointer.x;
    g_drag.record.pointer_y = pointer.y;
}

static void reach_drag_set_start_frame(const RECT *frame)
{
    g_drag.record.start_x = frame->left;
    g_drag.record.start_y = frame->top;
    g_drag.record.start_width = frame->right - frame->left;
    g_drag.record.start_height = frame->bottom - frame->top;
}

static void reach_drag_stop_restart_timer(void)
{
    if (g_restart_timer != 0)
    {
        (void)KillTimer(nullptr, g_restart_timer);
        g_restart_timer = 0;
    }
}

static void reach_drag_begin(HWND hwnd)
{
    int32_t from_maximized = g_drag.from_maximized && g_drag.window == hwnd;
    RECT maximized_frame = g_drag.maximized_frame;
    const POINT maximized_press = g_drag.maximized_press;
    RECT own = g_drag.own;
    const RECT pulled_from = g_drag.pulled_from;
    const RECT pulled_to = g_drag.pulled_to;
    const int32_t grab_known = from_maximized && g_drag.grab_known;
    const LONG grab_left = g_drag.grab_left;
    const LONG grab_top = g_drag.grab_top;
    reach_drag_stop_restart_timer();
    reach_drag_stop_settle_timer();
    reach_drag_release_clip();
    g_drag = {};
    g_drag.window = hwnd;
    g_drag.grab_known = grab_known;
    g_drag.grab_left = grab_left;
    g_drag.grab_top = grab_top;
    g_drag.relevant = g_callbacks.relevant(hwnd);
    (void)GetWindowRect(hwnd, &g_drag.start_window);
    g_drag.start_dpi = GetDpiForWindow(hwnd);

    reach_service_placement_result measured = {};
    if (g_drag.relevant)
    {
        reach_window_placement_measure(hwnd, &measured);
    }
    g_drag.record.window = reinterpret_cast<uint64_t>(hwnd);
    g_drag.record.active = 1;
    g_drag.record.session = ++g_session_counter;
    g_drag.record.minimum_width = measured.minimum_width;
    g_drag.record.minimum_height = measured.minimum_height;
    if (measured.resizable)
    {
        g_drag.record.flags |= REACH_SERVICE_MANIPULATION_RESIZABLE;
    }
    RECT frame = {};
    if (reach_window_placement_frame(hwnd, &frame))
    {
        reach_drag_set_start_frame(&frame);
    }
    if (from_maximized)
    {
        g_drag.record.flags |=
            REACH_SERVICE_MANIPULATION_FROM_MAXIMIZED | REACH_SERVICE_MANIPULATION_MOVE;
        g_drag.classified = 1;
        g_drag.from_maximized = 1;
        g_drag.pulled = 1;
        g_drag.pulled_from = pulled_from;
        g_drag.pulled_to = pulled_to;
        g_drag.own = own;
        g_drag.has_own = 1;
        reach_drag_set_start_frame(&maximized_frame);
    }
    else if (reach_window_placement_in_spot(hwnd))
    {
        g_drag.record.flags |= REACH_SERVICE_MANIPULATION_FROM_SPOT;
    }
    POINT pointer = {};
    (void)GetCursorPos(&pointer);
    g_drag.record.press_x = from_maximized ? maximized_press.x : pointer.x;
    g_drag.record.press_y = from_maximized ? maximized_press.y : pointer.y;
    reach_drag_update_pointer(pointer);
    reach_drag_publish();
}

static void reach_drag_settle_resized_top(void)
{
    RECT frame = {};
    RECT window = {};
    if ((g_drag.record.flags & REACH_SERVICE_MANIPULATION_RESIZE) == 0 || !g_drag.clipped ||
        !reach_window_placement_frame(g_drag.window, &frame) ||
        !GetWindowRect(g_drag.window, &window))
    {
        return;
    }
    const LONG limit = g_drag.clip.top - g_drag.grab_top - g_drag.clip_offset;
    const LONG shift = limit - frame.top;
    if (shift > 0)
    {
        (void)SetWindowPos(g_drag.window, nullptr, window.left, window.top + shift,
                           window.right - window.left, window.bottom - window.top - shift,
                           SWP_NOZORDER | SWP_NOACTIVATE);
    }
}

static void reach_drag_finish(int32_t cancelled)
{
    if (g_drag.window == nullptr)
    {
        return;
    }
    reach_drag_stop_restart_timer();
    reach_drag_stop_settle_timer();
    if (!cancelled)
    {
        reach_drag_settle_resized_top();
    }
    reach_drag_release_clip();
    POINT pointer = {};
    (void)GetCursorPos(&pointer);
    reach_drag_update_pointer(pointer);
    if (cancelled)
    {
        g_drag.record.flags |= REACH_SERVICE_MANIPULATION_CANCELLED;
        if (g_drag.has_own)
        {
            reach_window_placement_restore_own(g_drag.window, &g_drag.own);
        }
    }
    else
    {
        reach_window_placement_note_dragged(
            g_drag.window, g_drag.has_own ? &g_drag.own : &g_drag.start_window, g_drag.start_dpi);
    }
    g_drag.record.active = 0;
    reach_service_window_manipulation record = g_drag.record;
    int32_t relevant = g_drag.relevant;
    g_drag = {};
    if (relevant)
    {
        g_callbacks.finish(&record);
    }
    else
    {
        g_callbacks.abandon();
    }
    reach_window_drag_sync_foreground();
}

static void CALLBACK reach_drag_restart_missed(HWND hwnd, UINT message, UINT_PTR timer, DWORD time)
{
    (void)hwnd;
    (void)message;
    (void)time;
    (void)KillTimer(nullptr, timer);
    g_restart_timer = 0;
    if (g_drag.ending_move)
    {
        g_drag.ending_move = 0;
        g_drag.loosening = 0;
    }
    else if (g_drag.loosening)
    {
        g_drag.loosening = 0;
        reach_drag_finish(0);
    }
    else if (g_drag.record.active == 0)
    {
        g_drag = {};
        reach_window_drag_sync_foreground();
    }
}

static void reach_drag_carry_step(int32_t last)
{
    const ULONGLONG now = GetTickCount64();
    if (!last && g_drag.carry_step != 0 && now - g_drag.carry_step < REACH_DRAG_STEP_MS)
    {
        return;
    }
    const LONG top = g_hook_state.pointer_y - g_drag.carry_grab.y;
    const POINT target = {g_hook_state.pointer_x - g_drag.carry_grab.x,
                          top < g_drag.carry_limit ? g_drag.carry_limit : top};
    if (target.x == g_drag.carry_target.x && target.y == g_drag.carry_target.y)
    {
        return;
    }
    g_drag.carry_target = target;
    g_drag.carry_step = now;
    (void)SetWindowPos(g_drag.window, nullptr, target.x, target.y, 0, 0,
                       SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_ASYNCWINDOWPOS);
}

static void reach_drag_carry_from(HWND hwnd, POINT pointer, POINT grab)
{
    HMONITOR monitor = nullptr;
    LONG limit = 0;
    g_drag.carried = 1;
    g_drag.window = hwnd;
    g_drag.carry_grab = grab;
    g_drag.carry_limit = reach_drag_top_limit(pointer, &monitor, &limit) ? limit : LONG_MIN;
    g_drag.carry_target = {LONG_MIN, LONG_MIN};
    g_drag.carry_step = 0;
    g_hook_state.pointer_x = pointer.x;
    g_hook_state.pointer_y = pointer.y;
    InterlockedExchange(&g_hook_state.carry_pending, 0);
    reach_drag_set_hook(REACH_DRAG_HOOK_CARRY);
    if (g_hook == nullptr || !reach_drag_primary_button_down())
    {
        (void)PostThreadMessageW(g_drag_thread, REACH_DRAG_WM_RELEASE, 0, 0);
    }
}

static void reach_drag_carry(HWND hwnd, POINT pointer)
{
    RECT window = {};
    if (GetWindowRect(hwnd, &window))
    {
        reach_drag_carry_from(hwnd, pointer, {pointer.x - window.left, pointer.y - window.top});
    }
}

static int32_t reach_drag_same_size(const RECT *first, const RECT *second)
{
    return first->right - first->left == second->right - second->left &&
           first->bottom - first->top == second->bottom - second->top;
}

static int32_t reach_drag_lost_pulled_size(const RECT *window)
{
    return g_drag.pulled && reach_drag_same_size(window, &g_drag.pulled_from) &&
           !reach_drag_same_size(window, &g_drag.pulled_to);
}

static int32_t reach_drag_app_is_moving(HWND hwnd)
{
    GUITHREADINFO info = {};
    info.cbSize = sizeof(info);
    return GetGUIThreadInfo(GetWindowThreadProcessId(hwnd, nullptr), &info) &&
           (info.flags & GUI_INMOVESIZE) != 0;
}

static int32_t reach_drag_take_over(HWND hwnd, const RECT *window, const RECT *frame, POINT pointer)
{
    const POINT grab = {g_drag.grab_known ? g_drag.grab_left : pointer.x - window->left,
                        g_drag.grab_top + (g_drag.grab_known ? 0 : frame->top - window->top)};
    HMONITOR monitor = nullptr;
    LONG limit = 0;
    DWORD_PTR ignored = 0;
    if (!reach_drag_top_limit(pointer, &monitor, &limit) ||
        SendMessageTimeoutW(hwnd, WM_CANCELMODE, 0, 0, SMTO_ABORTIFHUNG, REACH_DRAG_ASK_MS,
                            &ignored) == 0)
    {
        return 0;
    }
    reach_drag_release_clip();
    RECT current = {};
    if (GetWindowRect(hwnd, &current) && reach_drag_lost_pulled_size(&current))
    {
        RECT target = g_drag.pulled_to;
        OffsetRect(&target, pointer.x - grab.x - target.left, pointer.y - grab.y - target.top);
        const DPI_AWARENESS_CONTEXT scale = reach_window_placement_enter_app_scale(hwnd, &target);
        (void)SetWindowPos(hwnd, nullptr, target.left, target.top, target.right - target.left,
                           target.bottom - target.top, SWP_NOZORDER | SWP_NOACTIVATE);
        reach_window_placement_leave_app_scale(scale);
    }
    reach_drag_carry_from(hwnd, pointer, grab);
    reach_drag_carry_step(0);
    return 1;
}

static void reach_drag_start_restart_timer(void)
{
    if (g_restart_timer == 0)
    {
        g_restart_timer = SetTimer(nullptr, 0, REACH_DRAG_RESTART_MS, reach_drag_restart_missed);
    }
}

static void reach_drag_ask_to_move(HWND hwnd, POINT placed_at)
{
    POINT pointer = placed_at;
    RECT target = {};
    if (GetCursorPos(&pointer) && (pointer.x != placed_at.x || pointer.y != placed_at.y) &&
        GetWindowRect(hwnd, &target))
    {
        OffsetRect(&target, pointer.x - placed_at.x, pointer.y - placed_at.y);
        const DPI_AWARENESS_CONTEXT scale = reach_window_placement_enter_app_scale(hwnd, &target);
        (void)SetWindowPos(hwnd, nullptr, target.left, target.top, 0, 0,
                           SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
        reach_window_placement_leave_app_scale(scale);
    }
    RECT window = {};
    g_drag.grab_known = GetWindowRect(hwnd, &window) != 0;
    g_drag.grab_left = pointer.x - window.left;
    g_drag.grab_top = pointer.y - window.top;
    reach_drag_start_restart_timer();
    (void)PostMessageW(hwnd, WM_SYSCOMMAND, REACH_DRAG_MOVE_COMMAND,
                       MAKELPARAM(pointer.x, pointer.y));
}

static int32_t reach_drag_take_over_pull(HWND hwnd)
{
    RECT window = {};
    RECT frame = {};
    POINT pointer = {};
    if (!reach_drag_app_is_moving(hwnd) || !GetWindowRect(hwnd, &window) ||
        !reach_window_placement_frame(hwnd, &frame) || !GetCursorPos(&pointer))
    {
        return 0;
    }
    if (g_drag.record.active == 0)
    {
        reach_drag_begin(hwnd);
    }
    return reach_drag_take_over(hwnd, &window, &frame, pointer);
}

static RECT reach_drag_rect_under_pointer(HWND hwnd, const RECT *held, RECT own, POINT press,
                                          POINT pointer)
{
    reach_window_placement_fit_own_to_monitor(hwnd, &own);
    LONG held_width = held->right - held->left;
    LONG width = own.right - own.left;
    LONG height = own.bottom - own.top;
    LONG across = held_width > 0 ? MulDiv(press.x - held->left, width, held_width) : width / 2;
    LONG down = press.y - held->top;
    down = down < 0 ? 0 : down >= height ? height - 1 : down;
    LONG left = pointer.x - across;
    LONG top = pointer.y - down;
    return {left, top, left + width, top + height};
}

static void reach_drag_loosen(HWND hwnd, const RECT *held, POINT pointer)
{
    RECT own = {};
    if (!reach_window_placement_own_rect(hwnd, &own))
    {
        return;
    }
    g_drag.loosening = 1;
    g_drag.ending_move = 1;
    g_drag.held = *held;
    g_drag.held_at = pointer;
    reach_drag_start_restart_timer();
    DWORD_PTR ignored = 0;
    if (SendMessageTimeoutW(hwnd, WM_CANCELMODE, 0, 0, SMTO_ABORTIFHUNG, REACH_DRAG_ASK_MS,
                            &ignored) == 0 &&
        g_drag.ending_move)
    {
        g_drag.loosening = 0;
        g_drag.ending_move = 0;
        reach_drag_stop_restart_timer();
    }
}

static void reach_drag_finish_loosening(void)
{
    HWND hwnd = g_drag.window;
    RECT own = {};
    POINT pointer = {};
    (void)GetCursorPos(&pointer);
    g_drag.ending_move = 0;
    reach_drag_stop_restart_timer();
    if (reach_window_placement_own_rect(hwnd, &own))
    {
        g_drag.own = own;
        g_drag.has_own = 1;
        reach_window_placement_clear(hwnd);
        RECT target =
            reach_drag_rect_under_pointer(hwnd, &g_drag.held, own, g_drag.held_at, pointer);
        g_drag.pulled = 1;
        g_drag.pulled_from = g_drag.held;
        g_drag.pulled_to = target;
        g_drag.grab_known = 1;
        g_drag.grab_left = pointer.x - target.left;
        g_drag.grab_top = pointer.y - target.top;
        const DPI_AWARENESS_CONTEXT scale = reach_window_placement_enter_app_scale(hwnd, &target);
        (void)SetWindowPos(hwnd, nullptr, target.left, target.top, target.right - target.left,
                           target.bottom - target.top, SWP_NOZORDER | SWP_NOACTIVATE);
        reach_window_placement_leave_app_scale(scale);
    }
    if (!reach_drag_primary_button_down())
    {
        g_drag.loosening = 0;
        reach_drag_finish(0);
    }
    else if (reach_window_is_store_frame(hwnd))
    {
        reach_drag_carry(hwnd, pointer);
    }
    else if (!reach_drag_take_over_pull(hwnd))
    {
        reach_drag_ask_to_move(hwnd, pointer);
    }
}

static void reach_drag_update(void)
{
    HWND hwnd = g_drag.window;
    RECT frame = {};
    RECT window = {};
    POINT pointer = {};
    if (hwnd == nullptr || !GetCursorPos(&pointer) || !GetWindowRect(hwnd, &window) ||
        !reach_window_placement_frame(hwnd, &frame))
    {
        return;
    }
    if (frame.top < window.top || frame.bottom > window.bottom || frame.left < window.left ||
        frame.right > window.right)
    {
        frame = window;
    }
    if (!g_drag.classified)
    {
        const RECT &start = g_drag.start_window;
        int32_t resized = window.right - window.left != start.right - start.left ||
                          window.bottom - window.top != start.bottom - start.top;
        int32_t moved = window.left != start.left || window.top != start.top;
        if (!resized && !moved)
        {
            return;
        }
        g_drag.classified = 1;
        g_drag.record.flags |=
            resized ? REACH_SERVICE_MANIPULATION_RESIZE : REACH_SERVICE_MANIPULATION_MOVE;
        if (!resized && (g_drag.record.flags & REACH_SERVICE_MANIPULATION_FROM_SPOT) != 0)
        {
            reach_drag_update_pointer(pointer);
            reach_drag_publish();
            reach_drag_loosen(hwnd, &window, pointer);
            return;
        }
    }
    int32_t moving = (g_drag.record.flags & REACH_SERVICE_MANIPULATION_MOVE) != 0;
    if (moving &&
        (reach_drag_pointer_ignores_clip(pointer) || reach_drag_lost_pulled_size(&window)) &&
        reach_drag_take_over(hwnd, &window, &frame, pointer))
    {
        return;
    }
    if (moving || window.top != g_drag.start_window.top)
    {
        reach_drag_hold_below_limit(&frame, pointer);
    }
    reach_drag_update_pointer(pointer);
    reach_drag_publish();
}

static void reach_drag_pull(HWND hwnd, POINT press)
{
    RECT held = {};
    RECT own = {};
    POINT pointer = {};
    WINDOWPLACEMENT placement = {};
    placement.length = sizeof(placement);
    if (!reach_drag_primary_button_down() || !IsZoomed(hwnd) || !g_callbacks.relevant(hwnd) ||
        !reach_drag_on_caption(hwnd, press) || !GetWindowRect(hwnd, &held) ||
        !reach_window_placement_own_rect(hwnd, &own) || !GetWindowPlacement(hwnd, &placement) ||
        !GetCursorPos(&pointer))
    {
        return;
    }
    RECT frame = {};
    (void)reach_window_placement_frame(hwnd, &frame);
    MONITORINFO info = {};
    info.cbSize = sizeof(info);
    if (!GetMonitorInfoW(MonitorFromPoint(pointer, MONITOR_DEFAULTTONEAREST), &info))
    {
        return;
    }
    const RECT pulled_from = held;
    held.top = held.top > info.rcWork.top ? held.top : info.rcWork.top;
    RECT target = reach_drag_rect_under_pointer(hwnd, &held, own, press, pointer);

    reach_window_placement_clear(hwnd);
    placement.flags = 0;
    placement.showCmd = SW_SHOWNORMAL;
    g_drag = {};
    g_drag.window = hwnd;
    g_drag.from_maximized = 1;
    g_drag.maximized_press = press;
    g_drag.maximized_frame = frame;
    g_drag.own = own;
    g_drag.pulled = 1;
    g_drag.pulled_from = pulled_from;
    g_drag.pulled_to = target;
    g_drag.grab_known = 1;
    g_drag.grab_left = pointer.x - target.left;
    g_drag.grab_top = pointer.y - target.top;
    if (!reach_window_placement_set_normal(hwnd, &placement, &target))
    {
        g_drag = {};
        return;
    }
    if (!reach_drag_primary_button_down())
    {
        reach_drag_begin(hwnd);
        reach_drag_finish(0);
        return;
    }
    if (reach_window_is_store_frame(hwnd))
    {
        reach_drag_begin(hwnd);
        reach_drag_carry(hwnd, pointer);
        return;
    }
    if (!reach_drag_take_over_pull(hwnd))
    {
        reach_drag_ask_to_move(hwnd, pointer);
    }
}

static void reach_drag_restarted(HWND hwnd)
{
    RECT frame = {};
    RECT window = {};
    POINT pointer = {};
    if (g_drag.grab_known && GetCursorPos(&pointer) && GetWindowRect(hwnd, &window) &&
        reach_window_placement_frame(hwnd, &frame))
    {
        const LONG x = pointer.x - window.left - g_drag.grab_left;
        const LONG y = pointer.y - window.top - g_drag.grab_top;
        if ((x < -REACH_DRAG_SETTLE_GAP || x > REACH_DRAG_SETTLE_GAP ||
             y < -REACH_DRAG_SETTLE_GAP || y > REACH_DRAG_SETTLE_GAP) &&
            reach_drag_take_over(hwnd, &window, &frame, pointer))
        {
            return;
        }
    }
    reach_drag_update();
}

int32_t reach_window_drag_handle_event(HWND hwnd, DWORD event)
{
    if (event == EVENT_SYSTEM_MOVESIZESTART)
    {
        if (g_drag.window == hwnd && g_drag.carried)
        {
            reach_drag_update();
            return 1;
        }
        if (g_drag.window == hwnd && g_drag.loosening)
        {
            g_drag.loosening = 0;
            reach_drag_stop_restart_timer();
            reach_drag_release_clip();
            reach_drag_restarted(hwnd);
            return 1;
        }
        reach_drag_begin(hwnd);
        if (g_drag.classified)
        {
            reach_drag_restarted(hwnd);
        }
        return 1;
    }
    if (g_drag.window != hwnd || g_drag.record.active == 0)
    {
        return 0;
    }
    if (event == EVENT_SYSTEM_MOVESIZEEND)
    {
        if (g_drag.carried)
        {
            return 1;
        }
        if (g_drag.ending_move)
        {
            reach_drag_finish_loosening();
            return 1;
        }
        if (g_drag.loosening && reach_drag_primary_button_down())
        {
            return 1;
        }
        int32_t cancelled = !g_drag.loosening && (reach_drag_primary_button_down() ||
                                                  (GetAsyncKeyState(VK_ESCAPE) & 0x8000) != 0);
        reach_drag_finish(cancelled);
        return 1;
    }
    if (event == EVENT_OBJECT_LOCATIONCHANGE)
    {
        if (g_drag.carried)
        {
            g_drag.carry_step = 0;
            reach_drag_carry_step(0);
        }
        else if (!g_drag.loosening)
        {
            reach_drag_update();
        }
        return 1;
    }
    if (event == EVENT_OBJECT_DESTROY || event == EVENT_SYSTEM_MINIMIZESTART)
    {
        reach_drag_set_hook(REACH_DRAG_HOOK_OFF);
        reach_drag_finish(1);
        return 0;
    }
    return 0;
}

void reach_window_drag_sync_foreground(void)
{
    if (g_drag.carried)
    {
        return;
    }
    HWND foreground = GetForegroundWindow();
    int32_t watch = foreground != nullptr && IsZoomed(foreground) && !IsIconic(foreground) &&
                    g_drag.window == nullptr;
    if (!watch)
    {
        if (g_hook != nullptr)
        {
            g_hook_state.watched = nullptr;
            g_hook_state.pressed = nullptr;
            reach_drag_set_hook(REACH_DRAG_HOOK_OFF);
        }
        return;
    }
    if (g_hook != nullptr && g_hook_state.watched == foreground &&
        g_hook_state.mode == REACH_DRAG_HOOK_WATCH)
    {
        return;
    }
    POINT pointer = {};
    g_hook_state.pressed = nullptr;
    g_hook_state.watched = foreground;
    if (reach_drag_primary_button_down() && GetCursorPos(&pointer) &&
        GetAncestor(WindowFromPoint(pointer), GA_ROOT) == foreground)
    {
        g_hook_state.press = pointer;
        g_hook_state.pressed = foreground;
    }
    reach_drag_set_hook(REACH_DRAG_HOOK_WATCH);
}

int32_t reach_window_drag_handle_message(const MSG *message)
{
    if (message->hwnd != nullptr)
    {
        return 0;
    }
    if (message->message == REACH_DRAG_WM_PULL)
    {
        POINT press = {GET_X_LPARAM(message->lParam), GET_Y_LPARAM(message->lParam)};
        if (g_drag.window == nullptr)
        {
            reach_drag_pull(reinterpret_cast<HWND>(message->wParam), press);
        }
        return 1;
    }
    if (message->message == REACH_DRAG_WM_CARRY)
    {
        InterlockedExchange(&g_hook_state.carry_pending, 0);
        if (g_drag.carried)
        {
            reach_drag_carry_step(0);
            reach_drag_update();
        }
        return 1;
    }
    if (message->message == REACH_DRAG_WM_RELEASE)
    {
        if (g_drag.carried)
        {
            reach_drag_set_hook(REACH_DRAG_HOOK_OFF);
            reach_drag_carry_step(1);
            reach_drag_finish(0);
        }
        return 1;
    }
    if (message->message == REACH_DRAG_WM_ESCAPE)
    {
        if (g_drag.carried)
        {
            reach_drag_set_hook(REACH_DRAG_HOOK_OFF);
            RECT start = g_drag.start_window;
            HWND hwnd = g_drag.window;
            if ((g_drag.record.flags & (REACH_SERVICE_MANIPULATION_FROM_MAXIMIZED |
                                        REACH_SERVICE_MANIPULATION_FROM_SPOT)) == 0)
            {
                (void)SetWindowPos(hwnd, nullptr, start.left, start.top, 0, 0,
                                   SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_ASYNCWINDOWPOS);
            }
            reach_drag_finish(1);
        }
        return 1;
    }
    return 0;
}

void reach_window_drag_escape_any_thread(void)
{
    if (InterlockedCompareExchange(&g_hook_state.mode, 0, 0) == REACH_DRAG_HOOK_CARRY)
    {
        (void)PostThreadMessageW(g_drag_thread, REACH_DRAG_WM_ESCAPE, 0, 0);
    }
}

void reach_window_drag_attach(const reach_window_drag_callbacks *callbacks)
{
    g_callbacks = *callbacks;
    g_drag_thread = GetCurrentThreadId();
    reach_window_drag_sync_foreground();
}

void reach_window_drag_detach(void)
{
    reach_drag_release_clip();
    reach_drag_set_hook(REACH_DRAG_HOOK_OFF);
    g_drag = {};
    g_drag_thread = 0;
}
