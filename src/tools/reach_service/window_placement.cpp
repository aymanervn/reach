#include "window_placement.h"
#include "window_actions.h"

#include "reach/adapters/windows/reach_service_shared_state.h"
#include "reach/adapters/windows/window_query.h"

#include <dwmapi.h>
#include <shellscalingapi.h>

#include <mutex>
#include <vector>

static const DWORD REACH_PLACEMENT_SETTLE_MS = 600;
static const DWORD REACH_PLACEMENT_STREAM_MS = 100;
static const DWORD REACH_PLACEMENT_OWNED_MS = 1000;
static const DWORD REACH_PLACEMENT_MEASURE_MS = 50;
static const DWORD REACH_DWMA_CORNER_PREFERENCE = 33;
static const DWORD REACH_DWMA_BORDER_COLOR = 34;
static const DWORD REACH_DWM_BORDER_DEFAULT = 0xFFFFFFFF;
static const DWORD REACH_DWM_CORNER_DEFAULT = 0;
static const DWORD REACH_DWM_CORNER_SQUARE = 1;
static const LONG REACH_PLACEMENT_MAX_BORDER = 64;
static const LONG REACH_PLACEMENT_TOLERANCE = 2;

enum reach_placing_goal
{
    REACH_PLACING_RECT,
    REACH_PLACING_NORMAL,
    REACH_PLACING_MAXIMIZED,
    REACH_PLACING_SNAPPED,
};

struct reach_placing_window
{
    HWND hwnd;
    reach_placing_goal goal;
    RECT before;
    RECT expected;
    int32_t moved;
    int32_t silent;
    ULONGLONG touched;
};

struct reach_own_window
{
    HWND hwnd;
    RECT rect;
    UINT dpi;
};

struct reach_front_surface
{
    HWND surface;
    HWND reference;
};

static reach_window_placement_callbacks g_callbacks;
static std::mutex g_place_mutex;
static uint64_t g_last_batch;
static SRWLOCK g_placing_lock = SRWLOCK_INIT;
static std::vector<reach_placing_window> g_placing;
static HANDLE g_placing_event;
static SRWLOCK g_own_lock = SRWLOCK_INIT;
static std::vector<reach_own_window> g_own;
static reach_own_window g_dragged;
static SRWLOCK g_front_lock = SRWLOCK_INIT;
static std::vector<reach_front_surface> g_fronts;

static int32_t reach_placement_near(LONG a, LONG b)
{
    return (a < b ? b - a : a - b) <= REACH_PLACEMENT_TOLERANCE;
}

static int32_t reach_placement_rect_near(const RECT &a, const RECT &b)
{
    return reach_placement_near(a.left, b.left) && reach_placement_near(a.top, b.top) &&
           reach_placement_near(a.right, b.right) && reach_placement_near(a.bottom, b.bottom);
}

int32_t reach_window_placement_frame(HWND hwnd, RECT *out_frame)
{
    return SUCCEEDED(DwmGetWindowAttribute(hwnd, DWMWA_EXTENDED_FRAME_BOUNDS, out_frame,
                                           sizeof(*out_frame))) ||
           GetWindowRect(hwnd, out_frame);
}

static RECT reach_placement_borders(HWND hwnd)
{
    RECT frame = {};
    RECT window = {};
    if (!reach_window_placement_frame(hwnd, &frame) || !GetWindowRect(hwnd, &window))
    {
        return {};
    }
    RECT borders = {frame.left - window.left, frame.top - window.top, window.right - frame.right,
                    window.bottom - frame.bottom};
    const LONG sides[4] = {borders.left, borders.top, borders.right, borders.bottom};
    for (LONG side : sides)
    {
        if (side < -REACH_PLACEMENT_MAX_BORDER || side > REACH_PLACEMENT_MAX_BORDER)
        {
            return {};
        }
    }
    return borders;
}

static RECT reach_placement_outer_rect(HWND hwnd, const reach_service_window_placement *placement)
{
    RECT borders = reach_placement_borders(hwnd);
    return {placement->x - borders.left, placement->y - borders.top,
            placement->x + placement->width + borders.right,
            placement->y + placement->height + borders.bottom};
}

static int32_t reach_placement_monitor(const RECT *rect, MONITORINFO *out_info)
{
    out_info->cbSize = sizeof(*out_info);
    return GetMonitorInfoW(MonitorFromRect(rect, MONITOR_DEFAULTTONEAREST), out_info) != 0;
}

static void reach_placement_workspace_offset(HWND hwnd, HMONITOR monitor, POINT *out_offset)
{
    *out_offset = {};
    MONITORINFO info = {};
    info.cbSize = sizeof(info);
    if ((GetWindowLongPtrW(hwnd, GWL_EXSTYLE) & WS_EX_TOOLWINDOW) == 0 &&
        GetMonitorInfoW(monitor, &info))
    {
        out_offset->x = info.rcWork.left - info.rcMonitor.left;
        out_offset->y = info.rcWork.top - info.rcMonitor.top;
    }
}

static LONG reach_placement_scale(LONG value, LONG from_start, LONG from_end, LONG to_start,
                                  LONG to_end)
{
    return to_start + MulDiv(value - from_start, to_end - to_start, from_end - from_start);
}

DPI_AWARENESS_CONTEXT reach_window_placement_enter_app_scale(HWND hwnd, RECT *rect)
{
    const DPI_AWARENESS_CONTEXT app = GetWindowDpiAwarenessContext(hwnd);
    MONITORINFO physical = {};
    physical.cbSize = sizeof(physical);
    MONITORINFO seen = physical;
    HMONITOR monitor = MonitorFromRect(rect, MONITOR_DEFAULTTONEAREST);
    if (GetAwarenessFromDpiAwarenessContext(app) == DPI_AWARENESS_PER_MONITOR_AWARE ||
        !GetMonitorInfoW(monitor, &physical))
    {
        return nullptr;
    }
    const DPI_AWARENESS_CONTEXT own = SetThreadDpiAwarenessContext(app);
    if (own != nullptr && GetMonitorInfoW(monitor, &seen))
    {
        const RECT &from = physical.rcMonitor;
        const RECT &to = seen.rcMonitor;
        rect->left = reach_placement_scale(rect->left, from.left, from.right, to.left, to.right);
        rect->right = reach_placement_scale(rect->right, from.left, from.right, to.left, to.right);
        rect->top = reach_placement_scale(rect->top, from.top, from.bottom, to.top, to.bottom);
        rect->bottom =
            reach_placement_scale(rect->bottom, from.top, from.bottom, to.top, to.bottom);
    }
    return own;
}

void reach_window_placement_leave_app_scale(DPI_AWARENESS_CONTEXT own)
{
    if (own != nullptr)
    {
        (void)SetThreadDpiAwarenessContext(own);
    }
}

static int32_t reach_placement_normal_rect(HWND hwnd, RECT *out_rect)
{
    const int32_t has_rect = GetWindowRect(hwnd, out_rect) != 0;
    if (!IsZoomed(hwnd) && !IsIconic(hwnd) && !reach_window_is_snapped(hwnd))
    {
        return has_rect;
    }
    WINDOWPLACEMENT placement = {};
    placement.length = sizeof(placement);
    if (!GetWindowPlacement(hwnd, &placement) || IsRectEmpty(&placement.rcNormalPosition))
    {
        return 0;
    }
    POINT offset = {};
    reach_placement_workspace_offset(
        hwnd, MonitorFromRect(&placement.rcNormalPosition, MONITOR_DEFAULTTONEAREST), &offset);
    *out_rect = placement.rcNormalPosition;
    OffsetRect(out_rect, offset.x, offset.y);
    return 1;
}

static void reach_placement_set_edges(HWND hwnd, DWORD corners, DWORD color)
{
    (void)DwmSetWindowAttribute(hwnd, REACH_DWMA_CORNER_PREFERENCE, &corners, sizeof(corners));
    (void)DwmSetWindowAttribute(hwnd, REACH_DWMA_BORDER_COLOR, &color, sizeof(color));
}

int32_t reach_window_placement_in_spot(HWND hwnd)
{
    int32_t found = 0;
    AcquireSRWLockShared(&g_own_lock);
    for (const reach_own_window &own : g_own)
    {
        found |= own.hwnd == hwnd;
    }
    ReleaseSRWLockShared(&g_own_lock);
    return found;
}

int32_t reach_window_placement_own_rect(HWND hwnd, RECT *out_rect)
{
    int32_t found = 0;
    UINT dpi = 0;
    AcquireSRWLockShared(&g_own_lock);
    for (const reach_own_window &own : g_own)
    {
        if (own.hwnd == hwnd)
        {
            *out_rect = own.rect;
            dpi = own.dpi;
            found = 1;
            break;
        }
    }
    ReleaseSRWLockShared(&g_own_lock);
    if (!found)
    {
        return reach_placement_normal_rect(hwnd, out_rect);
    }
    UINT current = GetDpiForWindow(hwnd);
    if (dpi != 0 && current != 0 && dpi != current)
    {
        out_rect->right = out_rect->left + MulDiv(out_rect->right - out_rect->left, current, dpi);
        out_rect->bottom = out_rect->top + MulDiv(out_rect->bottom - out_rect->top, current, dpi);
    }
    return 1;
}

void reach_window_placement_fit_own_to_monitor(HWND hwnd, RECT *own)
{
    UINT from_x = 0;
    UINT from_y = 0;
    UINT to_x = 0;
    UINT to_y = 0;
    if (GetAwarenessFromDpiAwarenessContext(GetWindowDpiAwarenessContext(hwnd)) ==
            DPI_AWARENESS_PER_MONITOR_AWARE ||
        FAILED(GetDpiForMonitor(MonitorFromRect(own, MONITOR_DEFAULTTONEAREST), MDT_EFFECTIVE_DPI,
                                &from_x, &from_y)) ||
        FAILED(GetDpiForMonitor(MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST),
                                MDT_EFFECTIVE_DPI, &to_x, &to_y)))
    {
        return;
    }
    own->right = own->left + MulDiv(own->right - own->left, to_x, from_x);
    own->bottom = own->top + MulDiv(own->bottom - own->top, to_y, from_y);
}

static void reach_placement_remember_own(HWND hwnd)
{
    RECT rect = {};
    if (reach_window_placement_in_spot(hwnd) || !reach_placement_normal_rect(hwnd, &rect))
    {
        return;
    }
    AcquireSRWLockExclusive(&g_own_lock);
    g_own.push_back({hwnd, rect, GetDpiForWindow(hwnd)});
    ReleaseSRWLockExclusive(&g_own_lock);
}

void reach_window_placement_clear(HWND hwnd)
{
    int32_t removed = 0;
    AcquireSRWLockExclusive(&g_own_lock);
    for (size_t index = 0; index < g_own.size(); ++index)
    {
        if (g_own[index].hwnd == hwnd)
        {
            g_own.erase(g_own.begin() + index);
            removed = 1;
            break;
        }
    }
    ReleaseSRWLockExclusive(&g_own_lock);
    if (removed && IsWindow(hwnd))
    {
        reach_placement_set_edges(hwnd, REACH_DWM_CORNER_DEFAULT, REACH_DWM_BORDER_DEFAULT);
    }
}

void reach_window_placement_restore_own(HWND hwnd, const RECT *rect)
{
    reach_window_placement_clear(hwnd);
    AcquireSRWLockExclusive(&g_own_lock);
    g_own.push_back({hwnd, *rect, GetDpiForWindow(hwnd)});
    ReleaseSRWLockExclusive(&g_own_lock);
}

void reach_window_placement_note_dragged(HWND hwnd, const RECT *start, UINT dpi)
{
    AcquireSRWLockExclusive(&g_own_lock);
    g_dragged = {hwnd, *start, dpi};
    ReleaseSRWLockExclusive(&g_own_lock);
}

static void reach_placement_adopt_dragged(HWND hwnd)
{
    if (reach_window_placement_in_spot(hwnd))
    {
        return;
    }
    AcquireSRWLockExclusive(&g_own_lock);
    if (g_dragged.hwnd == hwnd)
    {
        g_own.push_back(g_dragged);
    }
    ReleaseSRWLockExclusive(&g_own_lock);
}

static reach_placing_window *reach_placing_find(HWND hwnd)
{
    for (reach_placing_window &placing : g_placing)
    {
        if (placing.hwnd == hwnd)
        {
            return &placing;
        }
    }
    return nullptr;
}

static void reach_placing_begin(HWND hwnd, reach_placing_goal goal, const RECT *expected)
{
    AcquireSRWLockExclusive(&g_placing_lock);
    reach_placing_window *placing = reach_placing_find(hwnd);
    if (placing == nullptr)
    {
        g_placing.push_back({});
        placing = &g_placing.back();
        placing->hwnd = hwnd;
    }
    placing->goal = goal;
    placing->moved = 0;
    placing->touched = GetTickCount64();
    placing->expected = expected != nullptr ? *expected : RECT{};
    (void)GetWindowRect(hwnd, &placing->before);
    ReleaseSRWLockExclusive(&g_placing_lock);
}

static void reach_placing_end(HWND hwnd)
{
    AcquireSRWLockExclusive(&g_placing_lock);
    for (size_t index = 0; index < g_placing.size(); ++index)
    {
        if (g_placing[index].hwnd == hwnd)
        {
            g_placing.erase(g_placing.begin() + index);
            break;
        }
    }
    ReleaseSRWLockExclusive(&g_placing_lock);
}

static int32_t reach_placing_silent(HWND hwnd)
{
    AcquireSRWLockShared(&g_placing_lock);
    const reach_placing_window *placing = reach_placing_find(hwnd);
    int32_t silent = placing != nullptr && placing->silent;
    ReleaseSRWLockShared(&g_placing_lock);
    return silent;
}

static int32_t reach_placing_settled(const reach_placing_window *placing)
{
    HWND hwnd = placing->hwnd;
    if (!IsWindow(hwnd))
    {
        return 1;
    }
    if (placing->goal == REACH_PLACING_MAXIMIZED)
    {
        return IsZoomed(hwnd);
    }
    if (placing->goal == REACH_PLACING_NORMAL)
    {
        return !IsZoomed(hwnd) && !IsIconic(hwnd);
    }
    if (placing->goal == REACH_PLACING_SNAPPED)
    {
        if (!reach_window_is_snapped(hwnd))
        {
            return 0;
        }
        RECT frame = {};
        if (!reach_window_placement_frame(hwnd, &frame))
        {
            return 1;
        }
        if (reach_placement_rect_near(frame, placing->expected))
        {
            return 1;
        }
        RECT actual = {};
        if (!GetWindowRect(hwnd, &actual))
        {
            return 1;
        }
        const RECT &before = placing->before;
        const int32_t moved_rect = actual.left != before.left || actual.top != before.top ||
                                   actual.right != before.right || actual.bottom != before.bottom;
        return placing->moved && moved_rect;
    }
    RECT actual = {};
    if (!GetWindowRect(hwnd, &actual))
    {
        return 1;
    }
    if (reach_placement_rect_near(actual, placing->expected))
    {
        return 1;
    }
    const RECT &before = placing->before;
    int32_t resized = actual.right - actual.left != before.right - before.left ||
                      actual.bottom - actual.top != before.bottom - before.top;
    return placing->moved && resized && reach_placement_near(actual.left, placing->expected.left) &&
           reach_placement_near(actual.top, placing->expected.top);
}

int32_t reach_window_placement_note_event(HWND hwnd, DWORD event)
{
    if (event == EVENT_OBJECT_DESTROY)
    {
        reach_window_placement_clear(hwnd);
    }
    if (event == EVENT_OBJECT_NAMECHANGE || event == EVENT_SYSTEM_FOREGROUND)
    {
        return 0;
    }

    HWND root = GetAncestor(hwnd, GA_ROOT);
    root = root != nullptr ? root : hwnd;
    int32_t owned = 0;
    AcquireSRWLockExclusive(&g_placing_lock);
    for (size_t index = 0; index < g_placing.size(); ++index)
    {
        reach_placing_window *placing = &g_placing[index];
        if (placing->hwnd != root)
        {
            continue;
        }
        if (event == EVENT_OBJECT_LOCATIONCHANGE &&
            GetTickCount64() - placing->touched < REACH_PLACEMENT_OWNED_MS)
        {
            owned = 1;
            if (hwnd == root)
            {
                placing->moved = 1;
                SetEvent(g_placing_event);
            }
        }
        else if (hwnd == root)
        {
            g_placing.erase(g_placing.begin() + index);
            SetEvent(g_placing_event);
        }
        break;
    }
    ReleaseSRWLockExclusive(&g_placing_lock);
    return owned;
}

static void reach_placing_wait(const std::vector<HWND> &windows, DWORD timeout_ms,
                               int32_t mark_silent)
{
    ULONGLONG deadline = GetTickCount64() + timeout_ms;
    for (;;)
    {
        int32_t waiting = 0;
        ULONGLONG now = GetTickCount64();
        AcquireSRWLockExclusive(&g_placing_lock);
        for (HWND hwnd : windows)
        {
            reach_placing_window *placing = reach_placing_find(hwnd);
            if (placing == nullptr || placing->silent || reach_placing_settled(placing))
            {
                continue;
            }
            waiting = 1;
            if (mark_silent && now >= deadline)
            {
                placing->silent = 1;
            }
        }
        ReleaseSRWLockExclusive(&g_placing_lock);
        if (!waiting || now >= deadline)
        {
            return;
        }
        (void)WaitForSingleObject(g_placing_event, (DWORD)(deadline - now));
    }
}

static int32_t reach_placement_is_reach_surface(HWND hwnd)
{
    wchar_t class_name[32] = {};
    return GetClassNameW(hwnd, class_name, 32) > 0 &&
           lstrcmpiW(class_name, L"ReachPlatformWindow") == 0;
}

static void reach_placement_note_front(HWND surface, HWND reference)
{
    AcquireSRWLockExclusive(&g_front_lock);
    for (size_t index = 0; index < g_fronts.size();)
    {
        if (g_fronts[index].surface == surface || !IsWindow(g_fronts[index].surface))
        {
            g_fronts.erase(g_fronts.begin() + index);
        }
        else
        {
            ++index;
        }
    }
    if (reference != nullptr)
    {
        g_fronts.push_back({surface, reference});
    }
    ReleaseSRWLockExclusive(&g_front_lock);
}

static void reach_placement_stack_surface(HWND surface, HWND reference, int32_t in_front)
{
    const int32_t surface_topmost = (GetWindowLongPtrW(surface, GWL_EXSTYLE) & WS_EX_TOPMOST) != 0;
    const int32_t reference_topmost =
        (GetWindowLongPtrW(reference, GWL_EXSTYLE) & WS_EX_TOPMOST) != 0;
    HWND insert_after = reference;
    if (in_front)
    {
        insert_after = GetWindow(reference, GW_HWNDPREV);
        if (insert_after == surface && surface_topmost == reference_topmost)
        {
            return;
        }
        const int32_t above_topmost =
            insert_after != nullptr &&
            (GetWindowLongPtrW(insert_after, GWL_EXSTYLE) & WS_EX_TOPMOST) != 0;
        if (insert_after == nullptr || above_topmost != reference_topmost)
        {
            insert_after = reference_topmost ? HWND_TOPMOST : HWND_NOTOPMOST;
        }
    }
    const UINT flags =
        SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_NOOWNERZORDER | SWP_ASYNCWINDOWPOS;
    if (surface_topmost != reference_topmost && insert_after != HWND_TOPMOST &&
        insert_after != HWND_NOTOPMOST)
    {
        (void)SetWindowPos(surface, reference_topmost ? HWND_TOPMOST : HWND_NOTOPMOST, 0, 0, 0, 0,
                           flags);
    }
    (void)SetWindowPos(surface, insert_after, 0, 0, 0, 0, flags);
}

static void reach_placement_stack(const reach_service_window_placement *placement)
{
    HWND surface = reinterpret_cast<HWND>(static_cast<uintptr_t>(placement->window));
    HWND reference = reinterpret_cast<HWND>(static_cast<uintptr_t>(placement->reference));
    if (!reach_placement_is_reach_surface(surface) || !IsWindow(reference))
    {
        return;
    }
    const int32_t in_front = (placement->flags & REACH_SERVICE_PLACE_STACK_FRONT) != 0;
    reach_placement_note_front(surface, in_front ? reference : nullptr);
    reach_placement_stack_surface(surface, reference, in_front);
}

static int32_t reach_placement_is_above(HWND surface, HWND reference)
{
    for (HWND above = GetWindow(reference, GW_HWNDPREV); above != nullptr;
         above = GetWindow(above, GW_HWNDPREV))
    {
        if (above == surface)
        {
            return 1;
        }
    }
    return 0;
}

void reach_window_placement_keep_fronts(void)
{
    AcquireSRWLockShared(&g_front_lock);
    const std::vector<reach_front_surface> fronts = g_fronts;
    ReleaseSRWLockShared(&g_front_lock);
    for (const reach_front_surface &front : fronts)
    {
        if (!reach_placement_is_reach_surface(front.surface) || !IsWindowVisible(front.surface) ||
            !IsWindowVisible(front.reference))
        {
            continue;
        }
        const int32_t surface_topmost =
            (GetWindowLongPtrW(front.surface, GWL_EXSTYLE) & WS_EX_TOPMOST) != 0;
        const int32_t reference_topmost =
            (GetWindowLongPtrW(front.reference, GWL_EXSTYLE) & WS_EX_TOPMOST) != 0;
        if (surface_topmost != reference_topmost ||
            !reach_placement_is_above(front.surface, front.reference))
        {
            reach_placement_stack_surface(front.surface, front.reference, 1);
        }
    }
}

static void reach_placement_move(HWND hwnd, int32_t x, int32_t y)
{
    if (!IsIconic(hwnd))
    {
        (void)SetWindowPos(hwnd, nullptr, x, y, 0, 0,
                           SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOSENDCHANGING |
                               SWP_ASYNCWINDOWPOS);
    }
}

int32_t reach_window_placement_needs_direct_call(HWND hwnd)
{
    return reach_window_is_store_frame(hwnd) && !IsHungAppWindow(hwnd);
}

static int32_t reach_placement_set_rect(HWND hwnd, const RECT *rect, UINT delivery)
{
    RECT target = *rect;
    const DPI_AWARENESS_CONTEXT own = reach_window_placement_enter_app_scale(hwnd, &target);
    const int32_t placed =
        SetWindowPos(hwnd, nullptr, target.left, target.top, target.right - target.left,
                     target.bottom - target.top, SWP_NOZORDER | SWP_NOACTIVATE | delivery) != 0;
    reach_window_placement_leave_app_scale(own);
    return placed;
}

int32_t reach_window_placement_refit_maximized(HWND hwnd, const RECT &frame)
{
    const RECT borders = reach_placement_borders(hwnd);
    const RECT outer = {frame.left - borders.left, frame.top - borders.top,
                        frame.right + borders.right, frame.bottom + borders.bottom};
    const UINT delivery = reach_window_placement_needs_direct_call(hwnd) ? 0u : SWP_ASYNCWINDOWPOS;
    return reach_placement_set_rect(hwnd, &outer, SWP_FRAMECHANGED | delivery);
}

static void reach_placement_refit_work_area(const RECT *work_area)
{
    if (work_area == nullptr || work_area->right <= work_area->left ||
        work_area->bottom <= work_area->top || g_callbacks.list_tracked_any_thread == nullptr)
    {
        return;
    }

    HMONITOR target_monitor = MonitorFromRect(work_area, MONITOR_DEFAULTTONEAREST);
    MONITORINFO monitor_info = {};
    monitor_info.cbSize = sizeof(monitor_info);
    if (target_monitor == nullptr || !GetMonitorInfoW(target_monitor, &monitor_info))
    {
        return;
    }

    std::vector<HWND> windows;
    g_callbacks.list_tracked_any_thread(windows);
    const size_t count = windows.size();
    HWND dragged = g_callbacks.manipulated_any_thread != nullptr
                       ? g_callbacks.manipulated_any_thread()
                       : nullptr;
    const LONG work_height = work_area->bottom - work_area->top;
    const LONG work_width = work_area->right - work_area->left;
    int32_t moved = 0;

    for (size_t index = 0; index < count; ++index)
    {
        HWND hwnd = windows[index];
        if (hwnd == nullptr || hwnd == dragged || !IsWindow(hwnd) || !IsWindowVisible(hwnd) ||
            IsIconic(hwnd) || IsHungAppWindow(hwnd))
        {
            continue;
        }
        if (MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST) != target_monitor)
        {
            continue;
        }
        if (reach_window_management_is_fullscreen(hwnd) || reach_window_placement_in_spot(hwnd))
        {
            continue;
        }

        RECT frame = {};
        if (!reach_window_placement_frame(hwnd, &frame))
        {
            continue;
        }
        if (IsZoomed(hwnd))
        {
            if (!reach_placement_rect_near(frame, *work_area) &&
                reach_window_placement_refit_maximized(hwnd, *work_area))
            {
                moved = 1;
            }
            continue;
        }

        if (frame.left >= work_area->left && frame.right <= work_area->right &&
            frame.top >= work_area->top && frame.bottom <= work_area->bottom)
        {
            continue;
        }

        RECT borders = reach_placement_borders(hwnd);
        const UINT async_flag =
            reach_window_placement_needs_direct_call(hwnd) ? 0u : SWP_ASYNCWINDOWPOS;
        RECT target = frame;
        const LONG height = frame.bottom - frame.top;
        const LONG width = frame.right - frame.left;
        const int32_t resizable = (GetWindowLongPtrW(hwnd, GWL_STYLE) & WS_THICKFRAME) != 0;
        if (height > work_height && resizable)
        {
            target.top = work_area->top;
            target.bottom = work_area->bottom;
        }
        else
        {
            if (target.bottom > work_area->bottom)
            {
                LONG shift = target.bottom - work_area->bottom;
                target.top -= shift;
                target.bottom -= shift;
            }
            if (target.top < work_area->top)
            {
                LONG shift = work_area->top - target.top;
                target.top += shift;
                target.bottom += shift;
            }
        }
        if (width > work_width && resizable)
        {
            target.left = work_area->left;
            target.right = work_area->right;
        }
        else
        {
            if (target.right > work_area->right)
            {
                LONG shift = target.right - work_area->right;
                target.left -= shift;
                target.right -= shift;
            }
            if (target.left < work_area->left)
            {
                LONG shift = work_area->left - target.left;
                target.left += shift;
                target.right += shift;
            }
        }
        if (reach_placement_rect_near(frame, target))
        {
            continue;
        }
        RECT outer = {target.left - borders.left, target.top - borders.top,
                      target.right + borders.right, target.bottom + borders.bottom};
        int32_t same_size = (target.right - target.left) == (frame.right - frame.left) &&
                            (target.bottom - target.top) == (frame.bottom - frame.top);
        if (reach_placement_set_rect(hwnd, &outer, (same_size ? SWP_NOSIZE : 0u) | async_flag))
        {
            moved = 1;
        }
    }

    if (moved && g_callbacks.settled_any_thread != nullptr)
    {
        g_callbacks.settled_any_thread();
    }
}

static void reach_placement_apply_batch(const reach_service_window_placement *placements,
                                        uint32_t count)
{
    std::vector<HWND> waiting;
    std::vector<HWND> ended;
    for (uint32_t index = 0; index < count; ++index)
    {
        const reach_service_window_placement *placement = &placements[index];
        if (placement->flags == REACH_SERVICE_PLACE_WORK_AREA)
        {
            RECT work_area = {placement->x, placement->y, placement->x + placement->width,
                              placement->y + placement->height};
            reach_placement_refit_work_area(&work_area);
            continue;
        }
        HWND hwnd = reinterpret_cast<HWND>(static_cast<uintptr_t>(placement->window));
        if ((placement->flags & REACH_SERVICE_PLACE_STACK_KINDS) != 0)
        {
            reach_placement_stack(placement);
            continue;
        }
        if (g_callbacks.tracked_any_thread == nullptr || !g_callbacks.tracked_any_thread(hwnd))
        {
            continue;
        }
        int32_t end = (placement->flags & REACH_SERVICE_PLACE_END) != 0;
        if ((placement->flags & REACH_SERVICE_PLACE_CLEAR) != 0)
        {
            RECT current = {};
            reach_window_placement_clear(hwnd);
            if (!IsIconic(hwnd) && GetWindowRect(hwnd, &current))
            {
                reach_window_placement_unsnap(hwnd, &current);
            }
            continue;
        }
        if ((placement->flags & REACH_SERVICE_PLACE_EDGE_COLOR) != 0)
        {
            if (reach_window_placement_in_spot(hwnd))
            {
                reach_placement_set_edges(hwnd, REACH_DWM_CORNER_SQUARE, placement->edge_color);
            }
            continue;
        }
        if ((placement->flags & REACH_SERVICE_PLACE_POSITION) != 0)
        {
            if (end)
            {
                reach_placing_end(hwnd);
            }
            else
            {
                RECT expected = {placement->x, placement->y, placement->x, placement->y};
                reach_placing_begin(hwnd, REACH_PLACING_RECT, &expected);
            }
            reach_placement_move(hwnd, placement->x, placement->y);
            continue;
        }
        if ((placement->flags & REACH_SERVICE_PLACE_SPOT) == 0 || IsZoomed(hwnd) ||
            IsIconic(hwnd) || (!end && reach_placing_silent(hwnd)))
        {
            continue;
        }
        RECT expected = reach_placement_outer_rect(hwnd, placement);
        reach_placing_begin(hwnd, REACH_PLACING_RECT, &expected);
        if (reach_placement_set_rect(hwnd, &expected, SWP_ASYNCWINDOWPOS))
        {
            waiting.push_back(hwnd);
        }
        if (end)
        {
            ended.push_back(hwnd);
        }
    }

    if (!waiting.empty())
    {
        reach_placing_wait(waiting, REACH_PLACEMENT_STREAM_MS, 1);
    }
    for (HWND hwnd : ended)
    {
        reach_placing_end(hwnd);
    }
    if (!ended.empty() && g_callbacks.settled_any_thread != nullptr)
    {
        g_callbacks.settled_any_thread();
    }
}

static void reach_placement_drain(const reach_service_window_placement *superseding,
                                  uint32_t superseding_count)
{
    constexpr uint32_t capacity =
        REACH_SERVICE_MAX_PLACEMENTS * REACH_SERVICE_PLACEMENT_QUEUE_CAPACITY;
    reach_service_window_placement pending[capacity];
    for (;;)
    {
        uint32_t count = 0;
        if (reach_service_shared_drain_placements(&g_last_batch, pending, capacity, &count) !=
                REACH_OK ||
            count == 0)
        {
            return;
        }
        uint32_t kept = 0;
        for (uint32_t index = 0; index < count; ++index)
        {
            int32_t superseded = 0;
            for (uint32_t other = 0; other < superseding_count; ++other)
            {
                superseded |= pending[index].window != 0 &&
                              superseding[other].window == pending[index].window &&
                              (pending[index].flags & REACH_SERVICE_PLACE_STACK_KINDS) == 0;
            }
            if (!superseded)
            {
                pending[kept++] = pending[index];
            }
        }
        if (kept > 0)
        {
            reach_placement_apply_batch(pending, kept);
        }
    }
}

void reach_window_placement_apply_pending(void)
{
    std::lock_guard<std::mutex> lock(g_place_mutex);
    reach_placement_drain(nullptr, 0);
}

int32_t reach_window_placement_set_normal(HWND hwnd, WINDOWPLACEMENT *placement, const RECT *normal)
{
    RECT target = *normal;
    const DPI_AWARENESS_CONTEXT own = reach_window_placement_enter_app_scale(hwnd, &target);
    POINT offset = {};
    reach_placement_workspace_offset(hwnd, MonitorFromRect(&target, MONITOR_DEFAULTTONEAREST),
                                     &offset);
    OffsetRect(&target, -offset.x, -offset.y);
    placement->rcNormalPosition = target;
    const int32_t placed = SetWindowPlacement(hwnd, placement) != 0;
    reach_window_placement_leave_app_scale(own);
    return placed;
}

static void reach_placement_show(HWND hwnd, UINT command, const RECT *normal)
{
    WINDOWPLACEMENT placement = {};
    placement.length = sizeof(placement);
    if (!GetWindowPlacement(hwnd, &placement))
    {
        return;
    }
    placement.flags = reach_window_placement_needs_direct_call(hwnd) ? 0 : WPF_ASYNCWINDOWPLACEMENT;
    placement.showCmd = command;
    if (normal == nullptr)
    {
        (void)SetWindowPlacement(hwnd, &placement);
        return;
    }
    (void)reach_window_placement_set_normal(hwnd, &placement, normal);
}

void reach_window_placement_unsnap(HWND hwnd, const RECT *target)
{
    if (reach_window_is_snapped(hwnd))
    {
        reach_placement_show(hwnd, SW_SHOWNOACTIVATE, target);
    }
}

static UINT reach_placement_monitor_dpi(const RECT *rect)
{
    UINT x = 0;
    UINT y = 0;
    return SUCCEEDED(GetDpiForMonitor(MonitorFromRect(rect, MONITOR_DEFAULTTONEAREST),
                                      MDT_EFFECTIVE_DPI, &x, &y))
               ? x
               : USER_DEFAULT_SCREEN_DPI;
}

static RECT reach_placement_move_to_work_area(HWND hwnd, RECT rect, const RECT *work_area)
{
    const int32_t resized_by_app =
        GetAwarenessFromDpiAwarenessContext(GetWindowDpiAwarenessContext(hwnd)) ==
        DPI_AWARENESS_PER_MONITOR_AWARE;
    const UINT window_dpi = resized_by_app ? GetDpiForWindow(hwnd) : 0;
    const UINT from = window_dpi != 0 ? window_dpi : reach_placement_monitor_dpi(&rect);
    const UINT to = reach_placement_monitor_dpi(work_area);
    const LONG work_width = work_area->right - work_area->left;
    const LONG work_height = work_area->bottom - work_area->top;
    LONG width = MulDiv(rect.right - rect.left, to, from);
    LONG height = MulDiv(rect.bottom - rect.top, to, from);
    width = width < work_width ? width : work_width;
    height = height < work_height ? height : work_height;
    const LONG left = work_area->left + (work_width - width) / 2;
    const LONG top = work_area->top + (work_height - height) / 2;
    if (resized_by_app)
    {
        width = MulDiv(width, from, to);
        height = MulDiv(height, from, to);
    }
    return {left, top, left + width, top + height};
}

struct reach_placement_step
{
    HWND hwnd;
    const reach_service_window_placement *placement;
    RECT target;
    RECT tried;
    int32_t outer_target;
    int32_t done;
    int32_t failed;
};

static void reach_placement_prepare_step(reach_placement_step *step)
{
    const reach_service_window_placement *placement = step->placement;
    HWND hwnd = step->hwnd;
    step->target = {placement->x, placement->y, placement->x + placement->width,
                    placement->y + placement->height};
    if ((placement->flags & REACH_SERVICE_PLACE_DROPPED) != 0)
    {
        reach_placement_adopt_dragged(hwnd);
    }
    if ((placement->flags & REACH_SERVICE_PLACE_MAXIMIZE) != 0)
    {
        RECT normal = {};
        MONITORINFO target = {};
        MONITORINFO current = {};
        int32_t has_normal = reach_window_placement_own_rect(hwnd, &normal);
        reach_window_placement_clear(hwnd);
        if (has_normal && placement->width > 0 && reach_placement_monitor(&step->target, &target) &&
            reach_placement_monitor(&normal, &current) &&
            !EqualRect(&target.rcMonitor, &current.rcMonitor))
        {
            normal = reach_placement_move_to_work_area(hwnd, normal, &target.rcWork);
        }
        if (IsZoomed(hwnd))
        {
            reach_placing_begin(hwnd, REACH_PLACING_NORMAL, nullptr);
            reach_placement_show(hwnd, SW_SHOWNOACTIVATE, has_normal ? &normal : nullptr);
            reach_placing_wait({hwnd}, REACH_PLACEMENT_STREAM_MS, 0);
        }
        reach_placing_begin(hwnd, REACH_PLACING_MAXIMIZED, nullptr);
        reach_placement_show(hwnd, SW_SHOWMAXIMIZED, has_normal ? &normal : nullptr);
        step->done = 1;
        return;
    }

    if ((placement->flags & REACH_SERVICE_PLACE_SPOT) != 0)
    {
        reach_placement_remember_own(hwnd);
        reach_placement_set_edges(hwnd, REACH_DWM_CORNER_SQUARE, placement->edge_color);
        if ((placement->flags & REACH_SERVICE_PLACE_SNAPPED) != 0 && !IsIconic(hwnd))
        {
            reach_placing_begin(hwnd, REACH_PLACING_SNAPPED, &step->target);
            return;
        }
        if (!IsZoomed(hwnd) && !IsIconic(hwnd) && reach_window_is_snapped(hwnd))
        {
            return;
        }
    }
    else if ((placement->flags & REACH_SERVICE_PLACE_FREE) != 0)
    {
        if (placement->width <= 0 || placement->height <= 0)
        {
            step->outer_target = 1;
            if (!reach_window_placement_own_rect(hwnd, &step->target))
            {
                step->done = 1;
            }
            else if (MonitorFromRect(&step->target, MONITOR_DEFAULTTONULL) == nullptr)
            {
                MONITORINFO info = {};
                RECT current = {};
                if (GetWindowRect(hwnd, &current) && reach_placement_monitor(&current, &info))
                {
                    step->target =
                        reach_placement_move_to_work_area(hwnd, step->target, &info.rcWork);
                }
            }
        }
        reach_window_placement_clear(hwnd);
    }
    if (!step->done && (IsZoomed(hwnd) || IsIconic(hwnd) || reach_window_is_snapped(hwnd)))
    {
        reach_placing_begin(hwnd, REACH_PLACING_NORMAL, nullptr);
        reach_placement_show(hwnd, SW_SHOWNOACTIVATE, &step->target);
    }
}

static int32_t reach_placement_advance_step(reach_placement_step *step)
{
    RECT actual = {};
    if (step->done || !GetWindowRect(step->hwnd, &actual))
    {
        return 0;
    }
    if (IsZoomed(step->hwnd) || IsIconic(step->hwnd))
    {
        step->failed = 1;
        step->done = 1;
        return 0;
    }
    RECT expected = step->target;
    if (!step->outer_target)
    {
        RECT borders = reach_placement_borders(step->hwnd);
        expected = {expected.left - borders.left, expected.top - borders.top,
                    expected.right + borders.right, expected.bottom + borders.bottom};
    }
    if (EqualRect(&expected, &step->tried) || EqualRect(&expected, &actual))
    {
        step->done = 1;
        return 0;
    }
    step->tried = expected;
    reach_placing_begin(step->hwnd, REACH_PLACING_RECT, &expected);
    if (!reach_placement_set_rect(
            step->hwnd, &expected,
            reach_window_placement_needs_direct_call(step->hwnd) ? 0 : SWP_ASYNCWINDOWPOS))
    {
        step->failed = 1;
        step->done = 1;
        return 0;
    }
    return 1;
}

static void reach_placement_fill_result(HWND hwnd, reach_service_placement_result *result)
{
    RECT frame = {};
    result->window = reinterpret_cast<uint64_t>(hwnd);
    result->resizable = (GetWindowLongPtrW(hwnd, GWL_STYLE) & WS_THICKFRAME) != 0;
    if (reach_window_placement_frame(hwnd, &frame))
    {
        result->x = frame.left;
        result->y = frame.top;
        result->width = frame.right - frame.left;
        result->height = frame.bottom - frame.top;
    }
    RECT own = {};
    if (reach_window_placement_in_spot(hwnd) && reach_window_placement_own_rect(hwnd, &own))
    {
        RECT borders = reach_placement_borders(hwnd);
        result->own_x = own.left + borders.left;
        result->own_y = own.top + borders.top;
        result->own_width = own.right - own.left - borders.left - borders.right;
        result->own_height = own.bottom - own.top - borders.top - borders.bottom;
    }
}

reach_result reach_window_placement_place(const reach_service_window_placement *placements,
                                          uint32_t count, reach_service_placement_result *results)
{
    if (placements == nullptr || results == nullptr || count == 0 ||
        count > REACH_SERVICE_MAX_PLACEMENTS)
    {
        return REACH_INVALID_ARGUMENT;
    }

    std::lock_guard<std::mutex> lock(g_place_mutex);
    reach_placement_drain(placements, count);

    reach_placement_step steps[REACH_SERVICE_MAX_PLACEMENTS] = {};
    std::vector<HWND> windows;
    for (uint32_t index = 0; index < count; ++index)
    {
        reach_placement_step *step = &steps[index];
        step->placement = &placements[index];
        step->hwnd = reinterpret_cast<HWND>(static_cast<uintptr_t>(placements[index].window));
        if ((placements[index].flags & (REACH_SERVICE_PLACE_SPOT | REACH_SERVICE_PLACE_FREE |
                                        REACH_SERVICE_PLACE_MAXIMIZE)) == 0 ||
            g_callbacks.tracked_any_thread == nullptr ||
            !g_callbacks.tracked_any_thread(step->hwnd) || IsHungAppWindow(step->hwnd) ||
            ((placements[index].flags & REACH_SERVICE_PLACE_SPOT) != 0 &&
             (GetWindowLongPtrW(step->hwnd, GWL_STYLE) & WS_THICKFRAME) == 0))
        {
            step->failed = 1;
            step->done = 1;
            continue;
        }
        reach_placement_prepare_step(step);
        windows.push_back(step->hwnd);
    }

    ULONGLONG deadline = GetTickCount64() + REACH_PLACEMENT_SETTLE_MS;
    reach_placing_wait(windows, REACH_PLACEMENT_SETTLE_MS, 0);
    for (int pass = 0; pass < 3; ++pass)
    {
        int32_t placed = 0;
        for (uint32_t index = 0; index < count; ++index)
        {
            placed |= reach_placement_advance_step(&steps[index]);
        }
        ULONGLONG now = GetTickCount64();
        if (!placed || now >= deadline)
        {
            break;
        }
        reach_placing_wait(windows, (DWORD)(deadline - now), 0);
    }

    reach_result outcome = REACH_OK;
    for (uint32_t index = 0; index < count; ++index)
    {
        reach_placement_step *step = &steps[index];
        reach_placing_end(step->hwnd);
        if (!step->failed && (step->placement->flags & REACH_SERVICE_PLACE_SPOT) != 0 &&
            reach_window_placement_in_spot(step->hwnd))
        {
            reach_placement_set_edges(step->hwnd, REACH_DWM_CORNER_SQUARE,
                                      step->placement->edge_color);
        }
        reach_placement_fill_result(step->hwnd, &results[index]);
        if ((step->placement->flags & REACH_SERVICE_PLACE_MAXIMIZE) != 0 && !IsZoomed(step->hwnd))
        {
            step->failed = 1;
        }
        results[index].result = step->failed ? REACH_ERROR : REACH_OK;
        if (step->failed)
        {
            outcome = REACH_ERROR;
        }
    }
    return outcome;
}

void reach_window_placement_measure(HWND hwnd, reach_service_placement_result *result)
{
    *result = {};
    reach_placement_fill_result(hwnd, result);
    if (!IsWindow(hwnd))
    {
        result->result = REACH_ERROR;
        return;
    }
    UINT dpi = GetDpiForWindow(hwnd);
    MINMAXINFO info = {};
    info.ptMinTrackSize.x = GetSystemMetricsForDpi(SM_CXMINTRACK, dpi);
    info.ptMinTrackSize.y = GetSystemMetricsForDpi(SM_CYMINTRACK, dpi);
    info.ptMaxTrackSize.x = GetSystemMetricsForDpi(SM_CXMAXTRACK, dpi);
    info.ptMaxTrackSize.y = GetSystemMetricsForDpi(SM_CYMAXTRACK, dpi);
    DWORD_PTR ignored = 0;
    (void)SendMessageTimeoutW(hwnd, WM_GETMINMAXINFO, 0, reinterpret_cast<LPARAM>(&info),
                              SMTO_ABORTIFHUNG | SMTO_BLOCK, REACH_PLACEMENT_MEASURE_MS, &ignored);
    RECT borders = reach_placement_borders(hwnd);
    LONG width = info.ptMinTrackSize.x - borders.left - borders.right;
    LONG height = info.ptMinTrackSize.y - borders.top - borders.bottom;
    result->minimum_width = width > 0 ? width : 0;
    result->minimum_height = height > 0 ? height : 0;
    result->result = REACH_OK;
}

reach_result reach_window_placement_start(const reach_window_placement_callbacks *callbacks)
{
    if (callbacks == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }
    g_callbacks = *callbacks;
    g_placing_event = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    return g_placing_event != nullptr ? REACH_OK : REACH_ERROR;
}

void reach_window_placement_stop(void)
{
    std::vector<reach_own_window> own;
    AcquireSRWLockExclusive(&g_own_lock);
    own.swap(g_own);
    ReleaseSRWLockExclusive(&g_own_lock);
    for (const reach_own_window &window : own)
    {
        if (IsWindow(window.hwnd))
        {
            reach_placement_set_edges(window.hwnd, REACH_DWM_CORNER_DEFAULT,
                                      REACH_DWM_BORDER_DEFAULT);
        }
    }
    if (g_placing_event != nullptr)
    {
        CloseHandle(g_placing_event);
        g_placing_event = nullptr;
    }
}
