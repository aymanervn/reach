#include "reach/adapters/windows/render_adapters.h"
#include "reach/adapters/windows/diagnostics_log.h"

#include <windows.h>

#include <new>
#include <stdio.h>
#include <vector>

struct reach_surface_stack
{
    int32_t reserved;
};

static void reach_surface_stack_log_error(const char *step, HWND hwnd, DWORD error)
{
    char line[192] = {};
    snprintf(line, sizeof(line), "surface stack %s failed hwnd=%p error=%lu", step, (void *)hwnd,
             (unsigned long)error);
    reach_log_error(line);
}

static reach_result reach_surface_stack_commit(reach_surface_stack *stack,
                                               const reach_surface_stack_entry *entries,
                                               size_t count)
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
        if (entries[index].window == 0)
        {
            continue;
        }
        if (entries[index].plane != REACH_SURFACE_PLANE_SHELL &&
            entries[index].plane != REACH_SURFACE_PLANE_DESKTOP)
        {
            continue;
        }
        HWND hwnd = reinterpret_cast<HWND>(entries[index].window);
        if (!IsWindow(hwnd))
        {
            reach_surface_stack_log_error("validate", hwnd, ERROR_INVALID_WINDOW_HANDLE);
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

    constexpr UINT flags = SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_NOOWNERZORDER;
    if (!shell_windows.empty())
    {
        HDWP hdwp = BeginDeferWindowPos(static_cast<int>(shell_windows.size()));
        if (hdwp == nullptr)
        {
            reach_surface_stack_log_error("BeginDeferWindowPos", shell_windows[0], GetLastError());
            return REACH_ERROR;
        }

        for (size_t index = 0; index < shell_windows.size(); ++index)
        {
            HWND hwnd = shell_windows[index];
            HWND insert_after = index == 0 ? HWND_TOPMOST : shell_windows[index - 1];
            HDWP next = DeferWindowPos(hdwp, hwnd, insert_after, 0, 0, 0, 0, flags);
            if (next == nullptr)
            {
                reach_surface_stack_log_error("DeferWindowPos", hwnd, GetLastError());
                return REACH_ERROR;
            }
            hdwp = next;
        }

        if (!EndDeferWindowPos(hdwp))
        {
            reach_surface_stack_log_error("EndDeferWindowPos", shell_windows[0], GetLastError());
            return REACH_ERROR;
        }
    }

    for (size_t index = 1; index < desktop_windows.size(); ++index)
    {
        if (!SetWindowPos(desktop_windows[index], desktop_windows[index - 1], 0, 0, 0, 0, flags))
        {
            reach_surface_stack_log_error("SetWindowPos", desktop_windows[index], GetLastError());
            return REACH_ERROR;
        }
    }

    return REACH_OK;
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
