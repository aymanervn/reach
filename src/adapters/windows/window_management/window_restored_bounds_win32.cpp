#include "window_restored_bounds_internal.h"

#include <windows.h>
#include <dwmapi.h>

static reach_rect_f32 reach_windows_restored_rect_f32(RECT rect)
{
    return {(float)rect.left, (float)rect.top, (float)(rect.right - rect.left),
            (float)(rect.bottom - rect.top)};
}

int32_t reach_windows_restored_bounds(uintptr_t window, reach_rect_f32 *out_window,
                                      reach_rect_f32 *out_frame)
{
    HWND hwnd = reinterpret_cast<HWND>(window);
    WINDOWPLACEMENT placement = {};
    placement.length = sizeof(placement);
    RECT minimized_window = {};
    RECT minimized_frame = {};
    if (out_window == nullptr || out_frame == nullptr || !IsWindow(hwnd) || !IsIconic(hwnd) ||
        !GetWindowPlacement(hwnd, &placement) ||
        placement.rcNormalPosition.right <= placement.rcNormalPosition.left ||
        placement.rcNormalPosition.bottom <= placement.rcNormalPosition.top)
    {
        return 0;
    }

    // WORKAROUND: DWM's bottom resize border on a minimized caption is unreliable, so every border
    // comes from the left one.
    LONG border = 0;
    if (GetWindowRect(hwnd, &minimized_window) &&
        SUCCEEDED(DwmGetWindowAttribute(hwnd, DWMWA_EXTENDED_FRAME_BOUNDS, &minimized_frame,
                                        sizeof(minimized_frame))) &&
        minimized_frame.left - minimized_window.left >= 0 &&
        minimized_window.right - minimized_frame.right ==
            minimized_frame.left - minimized_window.left)
    {
        border = minimized_frame.left - minimized_window.left;
    }

    HMONITOR monitor = MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST);
    MONITORINFO monitor_info = {};
    monitor_info.cbSize = sizeof(monitor_info);
    if (!GetMonitorInfoW(monitor, &monitor_info))
    {
        return 0;
    }

    RECT restored_window = {};
    RECT restored_frame = {};
    if (placement.showCmd == SW_SHOWMAXIMIZED || (placement.flags & WPF_RESTORETOMAXIMIZED) != 0)
    {
        restored_frame = monitor_info.rcWork;
        restored_window = restored_frame;
        InflateRect(&restored_window, border, border);
    }
    else
    {
        restored_window = placement.rcNormalPosition;
        if ((GetWindowLongPtrW(hwnd, GWL_EXSTYLE) & WS_EX_TOOLWINDOW) == 0)
        {
            OffsetRect(&restored_window, monitor_info.rcWork.left - monitor_info.rcMonitor.left,
                       monitor_info.rcWork.top - monitor_info.rcMonitor.top);
        }
        restored_frame = {restored_window.left + border, restored_window.top,
                          restored_window.right - border, restored_window.bottom - border};
        if (restored_frame.right <= restored_frame.left ||
            restored_frame.bottom <= restored_frame.top)
        {
            restored_frame = restored_window;
        }
    }

    *out_window = reach_windows_restored_rect_f32(restored_window);
    *out_frame = reach_windows_restored_rect_f32(restored_frame);
    return 1;
}
