#include "reach/adapters/windows/render_adapters.h"
#include "reach/adapters/windows/diagnostics_log.h"

#include <windows.h>

#include <algorithm>
#include <new>
#include <stdio.h>
#include <vector>

struct reach_surface_stack
{
    std::vector<HWND> promoted_desktop_windows;
    HWND promoted_wallpaper = nullptr;
    bool was_raised = false;
};

static void reach_surface_stack_log_error(const char *step, HWND hwnd, DWORD error)
{
    char line[192] = {};
    snprintf(line, sizeof(line), "surface stack %s failed hwnd=%p error=%lu", step, (void *)hwnd,
             (unsigned long)error);
    reach_log_error(line);
}

static HWND reach_surface_stack_hwnd(reach_window_id id)
{
    HWND hwnd = reinterpret_cast<HWND>(id);
    return hwnd != nullptr && IsWindow(hwnd) ? hwnd : nullptr;
}

static bool reach_surface_stack_defer(HDWP &batch, HWND hwnd, HWND after, UINT flags)
{
    HDWP next = DeferWindowPos(batch, hwnd, after, 0, 0, 0, 0, flags);
    if (next == nullptr)
    {
        reach_surface_stack_log_error("DeferWindowPos", hwnd, GetLastError());
        return false;
    }
    batch = next;
    return true;
}

static bool reach_surface_stack_end(HDWP batch, HWND hwnd)
{
    if (!EndDeferWindowPos(batch))
    {
        reach_surface_stack_log_error("EndDeferWindowPos", hwnd, GetLastError());
        return false;
    }
    return true;
}

static bool reach_surface_stack_is_topmost(HWND hwnd)
{
    return hwnd != nullptr && IsWindow(hwnd) &&
           (GetWindowLongPtrW(hwnd, GWL_EXSTYLE) & WS_EX_TOPMOST) != 0;
}

static bool reach_surface_stack_has_visible_above(HWND hwnd)
{
    for (HWND walk = GetWindow(hwnd, GW_HWNDPREV); walk != nullptr;
         walk = GetWindow(walk, GW_HWNDPREV))
    {
        if (IsWindowVisible(walk))
        {
            return true;
        }
    }
    return false;
}

static bool reach_surface_stack_immediately_below_visible(HWND above, HWND target)
{
    for (HWND walk = GetWindow(above, GW_HWNDNEXT); walk != nullptr;
         walk = GetWindow(walk, GW_HWNDNEXT))
    {
        if (walk == target)
        {
            return true;
        }
        if (IsWindowVisible(walk))
        {
            return false;
        }
    }
    return false;
}

static reach_result reach_surface_stack_raise(reach_surface_stack *stack,
                                              const std::vector<HWND> &shell_windows,
                                              const std::vector<HWND> &desktop_windows,
                                              HWND wallpaper)
{
    if (wallpaper == nullptr || shell_windows.empty())
    {
        return REACH_ERROR;
    }
    constexpr UINT flags = SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_NOOWNERZORDER;
    const bool wallpaper_already_raised =
        stack->was_raised && reach_surface_stack_is_topmost(wallpaper);
    bool all_desktop_topmost = true;
    for (HWND hwnd : desktop_windows)
    {
        if (!reach_surface_stack_is_topmost(hwnd))
        {
            all_desktop_topmost = false;
            break;
        }
    }

    if (wallpaper_already_raised && all_desktop_topmost)
    {
        std::vector<HWND> above;
        above.reserve(shell_windows.size() + desktop_windows.size());
        above.insert(above.end(), shell_windows.begin(), shell_windows.end());
        above.insert(above.end(), desktop_windows.begin(), desktop_windows.end());
        bool order_valid = reach_surface_stack_is_topmost(above[0]) &&
                           !reach_surface_stack_has_visible_above(above[0]);
        for (size_t index = 1; order_valid && index < above.size(); ++index)
        {
            order_valid =
                reach_surface_stack_is_topmost(above[index]) &&
                reach_surface_stack_immediately_below_visible(above[index - 1], above[index]);
        }
        if (!order_valid)
        {
            HDWP batch = BeginDeferWindowPos(static_cast<int>(above.size()));
            if (batch == nullptr)
            {
                reach_surface_stack_log_error("BeginDeferWindowPos", above[0], GetLastError());
                return REACH_ERROR;
            }
            HWND previous = HWND_TOPMOST;
            for (HWND hwnd : above)
            {
                if (!reach_surface_stack_defer(batch, hwnd, previous, flags))
                {
                    return REACH_ERROR;
                }
                previous = hwnd;
            }
            if (!reach_surface_stack_end(batch, above[0]))
            {
                return REACH_ERROR;
            }
        }
        if (!reach_surface_stack_immediately_below_visible(above.back(), wallpaper))
        {
            if (!SetWindowPos(wallpaper, above.back(), 0, 0, 0, 0, flags))
            {
                reach_surface_stack_log_error("SetWindowPos", wallpaper, GetLastError());
                return REACH_ERROR;
            }
        }
    }
    else if (wallpaper_already_raised)
    {
        const size_t operations = shell_windows.size() + desktop_windows.size();
        HDWP batch = BeginDeferWindowPos(static_cast<int>(operations));
        if (batch == nullptr)
        {
            reach_surface_stack_log_error("BeginDeferWindowPos", shell_windows[0], GetLastError());
            return REACH_ERROR;
        }
        for (auto it = desktop_windows.rbegin(); it != desktop_windows.rend(); ++it)
        {
            if (!reach_surface_stack_defer(batch, *it, HWND_TOPMOST, flags))
            {
                return REACH_ERROR;
            }
        }
        for (auto it = shell_windows.rbegin(); it != shell_windows.rend(); ++it)
        {
            if (!reach_surface_stack_defer(batch, *it, HWND_TOPMOST, flags))
            {
                return REACH_ERROR;
            }
        }
        if (!reach_surface_stack_end(batch, shell_windows[0]))
        {
            return REACH_ERROR;
        }
        HWND anchor = desktop_windows.empty() ? shell_windows.back() : desktop_windows.back();
        if (!reach_surface_stack_immediately_below_visible(anchor, wallpaper))
        {
            if (!SetWindowPos(wallpaper, anchor, 0, 0, 0, 0, flags))
            {
                reach_surface_stack_log_error("SetWindowPos", wallpaper, GetLastError());
                return REACH_ERROR;
            }
        }
    }
    else
    {
        const size_t operations = shell_windows.size() + desktop_windows.size() + 1;
        HDWP batch = BeginDeferWindowPos(static_cast<int>(operations));
        if (batch == nullptr)
        {
            reach_surface_stack_log_error("BeginDeferWindowPos", shell_windows[0], GetLastError());
            return REACH_ERROR;
        }
        if (!reach_surface_stack_defer(batch, wallpaper, HWND_TOPMOST, flags))
        {
            return REACH_ERROR;
        }
        for (auto it = desktop_windows.rbegin(); it != desktop_windows.rend(); ++it)
        {
            if (!reach_surface_stack_defer(batch, *it, HWND_TOPMOST, flags))
            {
                return REACH_ERROR;
            }
        }
        for (auto it = shell_windows.rbegin(); it != shell_windows.rend(); ++it)
        {
            const UINT show = !stack->was_raised && !IsWindowVisible(*it) ? SWP_SHOWWINDOW : 0;
            if (!reach_surface_stack_defer(batch, *it, HWND_TOPMOST, flags | show))
            {
                return REACH_ERROR;
            }
        }
        if (!reach_surface_stack_end(batch, shell_windows[0]))
        {
            return REACH_ERROR;
        }
    }
    for (HWND hwnd : desktop_windows)
    {
        if (std::find(stack->promoted_desktop_windows.begin(),
                      stack->promoted_desktop_windows.end(),
                      hwnd) == stack->promoted_desktop_windows.end())
        {
            stack->promoted_desktop_windows.push_back(hwnd);
        }
    }
    stack->promoted_wallpaper = wallpaper;
    stack->was_raised = true;
    return REACH_OK;
}

static bool reach_surface_stack_restore_above(HWND window, HWND reference)
{
    constexpr UINT flags = SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_NOOWNERZORDER;
    if (!IsWindow(window) || !IsWindow(reference))
        return false;
    HWND previous = GetWindow(reference, GW_HWNDPREV);
    if (previous == window && !(GetWindowLongPtrW(window, GWL_EXSTYLE) & WS_EX_TOPMOST))
        return true;
    if (previous == nullptr || (GetWindowLongPtrW(previous, GWL_EXSTYLE) & WS_EX_TOPMOST))
        previous = HWND_NOTOPMOST;
    if (SetWindowPos(window, previous, 0, 0, 0, 0, flags))
        return true;
    reach_surface_stack_log_error("restore", window, GetLastError());
    (void)SetWindowPos(window, HWND_NOTOPMOST, 0, 0, 0, 0, flags);
    return false;
}

static reach_result reach_surface_stack_lower(reach_surface_stack *stack,
                                              const std::vector<HWND> &shell_windows,
                                              const std::vector<HWND> &desktop_windows,
                                              HWND wallpaper, HWND primary_surface,
                                              HWND parking_reference)
{
    constexpr UINT flags = SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_NOOWNERZORDER;
    if (stack->was_raised)
    {
        std::vector<HWND> demote = desktop_windows;
        for (HWND hwnd : stack->promoted_desktop_windows)
        {
            if (std::find(demote.begin(), demote.end(), hwnd) == demote.end())
            {
                demote.push_back(hwnd);
            }
        }
        bool restored = reach_surface_stack_restore_above(
            wallpaper != nullptr ? wallpaper : stack->promoted_wallpaper, parking_reference);
        HWND below = primary_surface;
        for (auto it = demote.rbegin(); it != demote.rend(); ++it)
        {
            if (!IsWindow(*it))
                continue;
            if (reach_surface_stack_restore_above(*it, below))
                below = *it;
            else
                restored = false;
        }
        if (!restored)
            return REACH_ERROR;
        stack->promoted_desktop_windows.clear();
        stack->promoted_wallpaper = nullptr;
        stack->was_raised = false;
    }
    else
    {
        for (size_t index = 1; index < desktop_windows.size(); ++index)
        {
            if (!SetWindowPos(desktop_windows[index], desktop_windows[index - 1], 0, 0, 0, 0,
                              flags))
            {
                reach_surface_stack_log_error("SetWindowPos", desktop_windows[index],
                                              GetLastError());
                return REACH_ERROR;
            }
        }
    }
    if (!shell_windows.empty())
    {
        HDWP batch = BeginDeferWindowPos(static_cast<int>(shell_windows.size()));
        if (batch == nullptr)
        {
            reach_surface_stack_log_error("BeginDeferWindowPos", shell_windows[0], GetLastError());
            return REACH_ERROR;
        }
        HWND previous = HWND_TOPMOST;
        for (HWND hwnd : shell_windows)
        {
            if (!reach_surface_stack_defer(batch, hwnd, previous, flags))
            {
                return REACH_ERROR;
            }
            previous = hwnd;
        }
        if (!reach_surface_stack_end(batch, shell_windows[0]))
        {
            return REACH_ERROR;
        }
    }
    return REACH_OK;
}

static reach_result reach_surface_stack_commit(reach_surface_stack *stack,
                                               const reach_surface_stack_entry *entries,
                                               size_t count, reach_window_id wallpaper_id,
                                               reach_window_id primary_surface_id,
                                               reach_window_id parking_reference_id,
                                               int32_t raise_desktop)
{
    if (stack == nullptr || (entries == nullptr && count > 0))
    {
        return REACH_INVALID_ARGUMENT;
    }
    std::vector<HWND> shell_windows;
    std::vector<HWND> desktop_windows;
    shell_windows.reserve(count);
    desktop_windows.reserve(count);
    for (size_t index = 0; index < count; ++index)
    {
        if (entries[index].window == 0 || (entries[index].plane != REACH_SURFACE_PLANE_SHELL &&
                                           entries[index].plane != REACH_SURFACE_PLANE_DESKTOP))
        {
            continue;
        }
        HWND hwnd = reach_surface_stack_hwnd(entries[index].window);
        if (hwnd == nullptr)
        {
            reach_surface_stack_log_error("validate", reinterpret_cast<HWND>(entries[index].window),
                                          ERROR_INVALID_WINDOW_HANDLE);
            continue;
        }
        if (entries[index].plane == REACH_SURFACE_PLANE_SHELL)
        {
            shell_windows.push_back(hwnd);
        }
        else
        {
            desktop_windows.push_back(hwnd);
        }
    }
    HWND wallpaper = reach_surface_stack_hwnd(wallpaper_id);
    HWND primary_surface = reach_surface_stack_hwnd(primary_surface_id);
    HWND parking_reference = reach_surface_stack_hwnd(parking_reference_id);
    if (raise_desktop)
    {
        std::vector<HWND> visible_desktop_windows;
        for (HWND hwnd : desktop_windows)
        {
            if (IsWindowVisible(hwnd))
            {
                visible_desktop_windows.push_back(hwnd);
            }
        }
        reach_result result =
            reach_surface_stack_raise(stack, shell_windows, visible_desktop_windows, wallpaper);
        if (result != REACH_OK && wallpaper != nullptr && parking_reference != nullptr)
        {
            (void)reach_surface_stack_restore_above(wallpaper, parking_reference);
        }
        return result;
    }
    reach_result result = reach_surface_stack_lower(stack, shell_windows, desktop_windows,
                                                    wallpaper, primary_surface, parking_reference);
    return result;
}

static void reach_surface_stack_destroy(reach_surface_stack *stack)
{
    delete stack;
}

reach_result reach_windows_create_surface_stack(reach_surface_stack_port *out_port)
{
    if (out_port == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }
    *out_port = {};
    reach_surface_stack *stack = new (std::nothrow) reach_surface_stack();
    if (stack == nullptr)
    {
        return REACH_ERROR;
    }
    out_port->stack = stack;
    out_port->ops.commit = reach_surface_stack_commit;
    out_port->ops.destroy = reach_surface_stack_destroy;
    return REACH_OK;
}
