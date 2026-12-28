#include "window_drag.h"

#include "window_placement.h"
#include "reach/adapters/windows/window_query.h"
#include "reach/adapters/windows/mouse_hook_thread.h"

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
    REACH_DRAG_HOOK_RELEASE = 3,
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
    volatile LONG gesture;
    volatile LONG released_gesture;
};

struct reach_drag_state
{
    reach_service_window_manipulation record;
    HWND window;
    RECT start_window;
    UINT start_dpi;
    int32_t relevant;
    int32_t classified;
    int32_t held;
    int32_t snapped;
    int32_t loosened;
    int32_t pulled;
    RECT pulled_from;
    RECT pulled_to;
    int32_t carried;
    int32_t released;
    int32_t handoff_pending;
    LONG hook_gesture;
    POINT release_pointer;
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
    LONG published_x;
    LONG published_y;
    LONG published_top;
    uint32_t published_flags;
};

static reach_window_drag_callbacks g_callbacks;
static reach_drag_state g_drag;
static reach_drag_hook_state g_hook_state;
static reach_mouse_hook *g_hook;
static DWORD g_drag_thread;
static uint32_t g_session_counter;
static UINT_PTR g_restart_timer;
static UINT_PTR g_settle_timer;

static int32_t reach_drag_app_is_moving(HWND hwnd);
static int32_t reach_drag_cancel_app_move(HWND hwnd);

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
            InterlockedIncrement(&g_hook_state.gesture);
            HWND root = GetAncestor(WindowFromPoint(mouse->pt), GA_ROOT);
            g_hook_state.press = mouse->pt;
            g_hook_state.pressed = root == g_hook_state.watched ? root : nullptr;
        }
        else if (wparam == WM_LBUTTONUP)
        {
            InterlockedIncrement(&g_hook_state.gesture);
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
                g_hook_state.pressed = nullptr;
                (void)PostThreadMessageW(g_drag_thread, REACH_DRAG_WM_PULL,
                                         static_cast<WPARAM>(g_hook_state.gesture),
                                         MAKELPARAM(g_hook_state.press.x, g_hook_state.press.y));
            }
        }
    }
    else if (mode == REACH_DRAG_HOOK_CARRY || mode == REACH_DRAG_HOOK_RELEASE)
    {
        const LONG gesture = g_hook_state.gesture;
        g_hook_state.pointer_x = mouse->pt.x;
        g_hook_state.pointer_y = mouse->pt.y;
        if (mode == REACH_DRAG_HOOK_CARRY && wparam == WM_MOUSEMOVE)
        {
            if (InterlockedExchange(&g_hook_state.carry_pending, 1) == 0)
            {
                (void)PostThreadMessageW(g_drag_thread, REACH_DRAG_WM_CARRY,
                                         static_cast<WPARAM>(gesture), 0);
            }
        }
        else if (wparam == WM_LBUTTONUP)
        {
            InterlockedExchange(&g_hook_state.released_gesture, gesture);
            InterlockedExchange(&g_hook_state.mode, REACH_DRAG_HOOK_OFF);
            if (mode == REACH_DRAG_HOOK_CARRY)
            {
                (void)PostThreadMessageW(g_drag_thread, REACH_DRAG_WM_RELEASE,
                                         static_cast<WPARAM>(gesture), 0);
            }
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
    *out_limit = info.rcWork.top;
    if (info.rcMonitor.top == GetSystemMetrics(SM_YVIRTUALSCREEN))
    {
        return 1;
    }
    reach_drag_above_query query = {info.rcMonitor, pointer.x, 0};
    (void)EnumDisplayMonitors(nullptr, nullptr, reach_drag_above_proc,
                              reinterpret_cast<LPARAM>(&query));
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
    if (g_drag.window == nullptr || g_drag.carried || !GetCursorPos(&pointer) ||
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
        if (g_drag.carried)
        {
            g_drag.carry_limit = LONG_MIN;
        }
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

static void reach_drag_publish(int32_t begin = 0)
{
    g_drag.record.pointer_top = g_drag.clipped ? g_drag.clip.top : LONG_MIN;
    if (g_drag.relevant)
    {
        if (!begin && g_drag.published_x == g_drag.record.pointer_x &&
            g_drag.published_y == g_drag.record.pointer_y &&
            g_drag.published_top == g_drag.record.pointer_top &&
            g_drag.published_flags == g_drag.record.flags)
        {
            return;
        }
        g_drag.published_x = g_drag.record.pointer_x;
        g_drag.published_y = g_drag.record.pointer_y;
        g_drag.published_top = g_drag.record.pointer_top;
        g_drag.published_flags = g_drag.record.flags;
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
    else
    {
        const int32_t in_spot = reach_window_placement_in_spot(hwnd);
        g_drag.snapped = reach_window_is_snapped(hwnd);
        g_drag.held = (in_spot || g_drag.snapped) && g_drag.relevant &&
                      reach_window_placement_own_rect(hwnd, &g_drag.own);
        if (in_spot)
        {
            g_drag.record.flags |= REACH_SERVICE_MANIPULATION_FROM_SPOT;
        }
    }
    POINT pointer = {};
    (void)GetCursorPos(&pointer);
    g_drag.record.press_x = from_maximized ? maximized_press.x : pointer.x;
    g_drag.record.press_y = from_maximized ? maximized_press.y : pointer.y;
    reach_drag_update_pointer(pointer);
    reach_drag_publish(1);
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

static void reach_drag_place(HWND hwnd, RECT target, UINT flags)
{
    if (reach_window_is_snapped(hwnd))
    {
        reach_window_placement_unsnap(hwnd, &target);
        return;
    }
    const DPI_AWARENESS_CONTEXT scale = reach_window_placement_enter_app_scale(hwnd, &target);
    (void)SetWindowPos(hwnd, nullptr, target.left, target.top, target.right - target.left,
                       target.bottom - target.top, SWP_NOZORDER | SWP_NOACTIVATE | flags);
    reach_window_placement_leave_app_scale(scale);
}

static int32_t reach_drag_same_size(const RECT *first, const RECT *second)
{
    return first->right - first->left == second->right - second->left &&
           first->bottom - first->top == second->bottom - second->top;
}

static int32_t reach_drag_lost_own_size(const RECT *window)
{
    return (g_drag.pulled || g_drag.loosened) &&
           reach_drag_same_size(window, &g_drag.pulled_from) &&
           !reach_drag_same_size(window, &g_drag.pulled_to);
}

static void reach_drag_keep_own_size(POINT pointer)
{
    RECT window = {};
    if (!GetWindowRect(g_drag.window, &window) || !reach_drag_lost_own_size(&window))
    {
        return;
    }
    RECT target = g_drag.pulled_to;
    OffsetRect(&target, pointer.x - g_drag.grab_left - target.left,
               pointer.y - g_drag.grab_top - target.top);
    reach_drag_place(g_drag.window, target, 0);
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

static void reach_drag_loosen(HWND hwnd, const RECT *own)
{
    g_drag.held = 0;
    g_drag.loosened = 1;
    g_drag.has_own = 1;
    g_drag.pulled_from = g_drag.start_window;
    g_drag.pulled_to = *own;
    reach_window_placement_clear(hwnd);
}

static int32_t reach_drag_note_loosened(HWND hwnd, const RECT *window)
{
    if (!g_drag.snapped || reach_window_is_snapped(hwnd))
    {
        return 0;
    }
    reach_drag_loosen(hwnd, window);
    return 1;
}

static void reach_drag_free_held(POINT pointer)
{
    const POINT press = {g_drag.record.press_x, g_drag.record.press_y};
    const LONG threshold = GetSystemMetricsForDpi(SM_CXDRAG, g_drag.start_dpi);
    const LONG x = pointer.x - press.x;
    const LONG y = pointer.y - press.y;
    if (!g_drag.held || (g_drag.record.flags & REACH_SERVICE_MANIPULATION_MOVE) == 0 ||
        x * x + y * y < threshold * threshold)
    {
        return;
    }
    const RECT target = reach_drag_rect_under_pointer(g_drag.window, &g_drag.start_window,
                                                      g_drag.own, press, pointer);
    reach_drag_loosen(g_drag.window, &target);
    reach_drag_place(g_drag.window, target, 0);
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
    POINT pointer = g_drag.released ? g_drag.release_pointer : POINT{};
    if (!g_drag.released)
    {
        (void)GetCursorPos(&pointer);
    }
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
        reach_drag_keep_own_size(pointer);
        reach_drag_free_held(pointer);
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

static void reach_drag_finish_handoff(void)
{
    const HWND hwnd = g_drag.window;
    const POINT release = {g_hook_state.pointer_x, g_hook_state.pointer_y};
    if (reach_drag_app_is_moving(hwnd))
    {
        (void)reach_drag_cancel_app_move(hwnd);
    }
    if (g_drag.window != hwnd || !g_drag.handoff_pending)
    {
        return;
    }
    if (!g_drag.record.active)
    {
        reach_drag_begin(hwnd);
    }
    g_drag.released = 1;
    g_drag.release_pointer = release;
    reach_drag_finish(0);
}

static void CALLBACK reach_drag_restart_missed(HWND hwnd, UINT message, UINT_PTR timer, DWORD time)
{
    (void)hwnd;
    (void)message;
    (void)time;
    if (timer != g_restart_timer)
    {
        return;
    }
    reach_drag_stop_restart_timer();
    if (g_drag.handoff_pending)
    {
        reach_drag_set_hook(REACH_DRAG_HOOK_OFF);
        if (g_hook_state.released_gesture == g_drag.hook_gesture ||
            !reach_drag_primary_button_down())
        {
            reach_drag_finish_handoff();
            return;
        }
        g_drag.handoff_pending = 0;
    }
    if (g_drag.released)
    {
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
    const LONG pointer_x = g_drag.released ? g_drag.release_pointer.x : g_hook_state.pointer_x;
    const LONG pointer_y = g_drag.released ? g_drag.release_pointer.y : g_hook_state.pointer_y;
    if (last)
    {
        HMONITOR monitor = nullptr;
        LONG limit = 0;
        g_drag.carry_limit =
            reach_drag_top_limit({pointer_x, pointer_y}, &monitor, &limit) ? limit : LONG_MIN;
    }
    const LONG top = pointer_y - g_drag.carry_grab.y;
    const POINT target = {pointer_x - g_drag.carry_grab.x,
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
    g_drag.hook_gesture = InterlockedIncrement(&g_hook_state.gesture);
    g_hook_state.pointer_x = pointer.x;
    g_hook_state.pointer_y = pointer.y;
    InterlockedExchange(&g_hook_state.carry_pending, 0);
    reach_drag_set_hook(REACH_DRAG_HOOK_CARRY);
    if (g_hook == nullptr || !reach_drag_primary_button_down())
    {
        (void)PostThreadMessageW(g_drag_thread, REACH_DRAG_WM_RELEASE,
                                 static_cast<WPARAM>(g_drag.hook_gesture), 0);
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

static int32_t reach_drag_app_is_moving(HWND hwnd)
{
    GUITHREADINFO info = {};
    info.cbSize = sizeof(info);
    return GetGUIThreadInfo(GetWindowThreadProcessId(hwnd, nullptr), &info) &&
           (info.flags & GUI_INMOVESIZE) != 0;
}

static int32_t reach_drag_cancel_app_move(HWND hwnd)
{
    DWORD_PTR ignored = 0;
    return SendMessageTimeoutW(hwnd, WM_CANCELMODE, 0, 0, SMTO_ABORTIFHUNG, REACH_DRAG_ASK_MS,
                               &ignored) != 0;
}

static int32_t reach_drag_take_over(HWND hwnd, const RECT *window, const RECT *frame, POINT pointer)
{
    const POINT grab = {g_drag.grab_known ? g_drag.grab_left : pointer.x - window->left,
                        g_drag.grab_top + (g_drag.grab_known ? 0 : frame->top - window->top)};
    HMONITOR monitor = nullptr;
    LONG limit = 0;
    if (!reach_drag_top_limit(pointer, &monitor, &limit) || !reach_drag_cancel_app_move(hwnd))
    {
        return 0;
    }
    reach_drag_release_clip();
    g_drag.grab_left = grab.x;
    g_drag.grab_top = grab.y;
    reach_drag_keep_own_size(pointer);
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
    g_drag.handoff_pending = 1;
    g_drag.hook_gesture = InterlockedIncrement(&g_hook_state.gesture);
    g_hook_state.pointer_x = pointer.x;
    g_hook_state.pointer_y = pointer.y;
    reach_drag_set_hook(REACH_DRAG_HOOK_RELEASE);
    reach_drag_start_restart_timer();
    if (g_hook == nullptr || g_restart_timer == 0 || !reach_drag_primary_button_down() ||
        g_hook_state.released_gesture == g_drag.hook_gesture ||
        !PostMessageW(hwnd, WM_SYSCOMMAND, REACH_DRAG_MOVE_COMMAND,
                      MAKELPARAM(pointer.x, pointer.y)))
    {
        reach_drag_set_hook(REACH_DRAG_HOOK_OFF);
        reach_drag_finish_handoff();
    }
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
        int32_t came_loose = g_drag.snapped && !reach_window_is_snapped(hwnd);
        if (!resized && !moved)
        {
            return;
        }
        g_drag.classified = 1;
        g_drag.record.flags |= resized && !came_loose ? REACH_SERVICE_MANIPULATION_RESIZE
                                                      : REACH_SERVICE_MANIPULATION_MOVE;
    }
    if (g_drag.loosened && !reach_drag_same_size(&window, &g_drag.pulled_from))
    {
        g_drag.pulled_to = window;
    }
    int32_t moving = (g_drag.record.flags & REACH_SERVICE_MANIPULATION_MOVE) != 0;
    if (moving && g_drag.held && !reach_drag_note_loosened(hwnd, &window))
    {
        reach_drag_update_pointer(pointer);
        reach_drag_publish();
        return;
    }
    if (moving && !g_drag.carried &&
        (reach_drag_pointer_ignores_clip(pointer) ||
         (g_drag.pulled && reach_drag_lost_own_size(&window))) &&
        reach_drag_take_over(hwnd, &window, &frame, pointer))
    {
        return;
    }
    if (moving || window.top != g_drag.start_window.top)
    {
        reach_drag_hold_below_limit(&frame, pointer);
    }
    if (g_drag.carried)
    {
        reach_drag_carry_step(0);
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
    reach_drag_place(hwnd, target, SWP_NOSENDCHANGING);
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
        if (g_drag.handoff_pending)
        {
            reach_drag_set_hook(REACH_DRAG_HOOK_OFF);
            if (g_drag.window == hwnd && (g_hook_state.released_gesture == g_drag.hook_gesture ||
                                          !reach_drag_primary_button_down()))
            {
                reach_drag_finish_handoff();
                return 1;
            }
        }
        if (g_drag.window == hwnd && g_drag.carried)
        {
            (void)reach_drag_cancel_app_move(hwnd);
            return 1;
        }
        reach_drag_begin(hwnd);
        if (g_drag.classified)
        {
            reach_drag_restarted(hwnd);
        }
        return 1;
    }
    if (g_drag.window == hwnd && g_drag.handoff_pending &&
        (event == EVENT_OBJECT_DESTROY || event == EVENT_SYSTEM_MINIMIZESTART))
    {
        reach_drag_stop_restart_timer();
        reach_drag_set_hook(REACH_DRAG_HOOK_OFF);
        if (!g_drag.record.active)
        {
            g_drag = {};
            reach_window_drag_sync_foreground();
            return 0;
        }
    }
    if (g_drag.window != hwnd || g_drag.record.active == 0)
    {
        return 0;
    }
    if (event == EVENT_SYSTEM_MOVESIZEEND)
    {
        if (g_drag.carried)
        {
            POINT pointer = g_drag.release_pointer;
            if (g_drag.released || GetCursorPos(&pointer))
            {
                reach_drag_keep_own_size(pointer);
            }
            g_drag.carry_target = {LONG_MIN, LONG_MIN};
            reach_drag_carry_step(1);
            if (g_drag.released)
            {
                reach_drag_finish(0);
            }
            return 1;
        }
        int32_t cancelled = reach_drag_primary_button_down() ||
                            (GetAsyncKeyState(VK_ESCAPE) & 0x8000) != 0 ||
                            (g_drag.loosened && reach_window_is_snapped(hwnd));
        reach_drag_finish(cancelled);
        return 1;
    }
    if (event == EVENT_OBJECT_LOCATIONCHANGE)
    {
        if (g_drag.released)
        {
            return 1;
        }
        if (g_drag.carried)
        {
            g_drag.carry_step = 0;
        }
        reach_drag_update();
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
    if (g_drag.carried || g_drag.handoff_pending)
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
    InterlockedIncrement(&g_hook_state.gesture);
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
        if (g_drag.window == nullptr && g_hook_state.mode == REACH_DRAG_HOOK_WATCH &&
            static_cast<LONG>(message->wParam) == g_hook_state.gesture)
        {
            reach_drag_pull(g_hook_state.watched, press);
        }
        return 1;
    }
    if (message->message != REACH_DRAG_WM_CARRY && message->message != REACH_DRAG_WM_RELEASE &&
        message->message != REACH_DRAG_WM_ESCAPE)
    {
        return 0;
    }
    if (!g_drag.carried || g_drag.released ||
        static_cast<LONG>(message->wParam) != g_drag.hook_gesture)
    {
        return 1;
    }
    if (message->message == REACH_DRAG_WM_CARRY)
    {
        InterlockedExchange(&g_hook_state.carry_pending, 0);
        reach_drag_update();
        return 1;
    }
    reach_drag_set_hook(REACH_DRAG_HOOK_OFF);
    if (message->message == REACH_DRAG_WM_RELEASE)
    {
        g_drag.release_pointer = {g_hook_state.pointer_x, g_hook_state.pointer_y};
        g_drag.released = 1;
        reach_drag_carry_step(1);
        if (g_drag.pulled && reach_drag_app_is_moving(g_drag.window))
        {
            reach_drag_start_restart_timer();
        }
        else
        {
            reach_drag_finish(0);
        }
        return 1;
    }
    RECT start = g_drag.start_window;
    HWND hwnd = g_drag.window;
    if ((g_drag.record.flags &
         (REACH_SERVICE_MANIPULATION_FROM_MAXIMIZED | REACH_SERVICE_MANIPULATION_FROM_SPOT)) == 0)
    {
        (void)SetWindowPos(hwnd, nullptr, start.left, start.top, 0, 0,
                           SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_ASYNCWINDOWPOS);
    }
    reach_drag_finish(1);
    return 1;
}

void reach_window_drag_escape_any_thread(void)
{
    const LONG gesture = g_hook_state.gesture;
    if (InterlockedCompareExchange(&g_hook_state.mode, 0, 0) == REACH_DRAG_HOOK_CARRY)
    {
        (void)PostThreadMessageW(g_drag_thread, REACH_DRAG_WM_ESCAPE, static_cast<WPARAM>(gesture),
                                 0);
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
