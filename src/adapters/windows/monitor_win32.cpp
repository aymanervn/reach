#include "reach/adapters/windows/system_adapters.h"
#include <windows.h>
#include <shellscalingapi.h>

#include <new>
#include <string>
#include <vector>

struct reach_monitor_list
{
    std::vector<reach_monitor_info> monitors;
    std::vector<std::wstring> devices;
    int32_t enumeration_failed;
    int32_t work_area_initialized;
    int32_t work_area_changed;
    reach_rect_i32 controlled_monitor;
    reach_rect_i32 controlled_work_area;
    std::wstring controlled_device;
};

static reach_result reach_monitor_refresh(reach_monitor_list *list);
static reach_result reach_monitor_set_work_area(reach_monitor_list *list,
                                                reach_rect_i32 monitor_bounds,
                                                reach_rect_i32 work_area);

static reach_rect_i32 reach_rect_from_win32(const RECT &rect)
{
    reach_rect_i32 result = {};
    result.left = rect.left;
    result.top = rect.top;
    result.right = rect.right;
    result.bottom = rect.bottom;
    return result;
}

static uint32_t reach_monitor_device_id(const wchar_t *device)
{
    uint32_t hash = 2166136261u;
    if (device != nullptr)
    {
        while (*device != L'\0')
        {
            hash ^= (uint32_t)*device++;
            hash *= 16777619u;
        }
    }
    return hash != 0 ? hash : 1u;
}

static std::wstring reach_monitor_device_identity(const wchar_t *device)
{
    DISPLAY_DEVICEW panel = {};
    panel.cb = sizeof(panel);
    if (EnumDisplayDevicesW(device, 0, &panel, EDD_GET_DEVICE_INTERFACE_NAME) &&
        panel.DeviceID[0] != L'\0')
    {
        return panel.DeviceID;
    }
    return device != nullptr ? device : L"";
}

static uint32_t reach_monitor_panel_id(const wchar_t *device)
{
    std::wstring identity = reach_monitor_device_identity(device);
    return reach_monitor_device_id(identity.c_str());
}

static BOOL CALLBACK reach_monitor_enum_proc(HMONITOR monitor, HDC dc, LPRECT rect, LPARAM param)
{
    (void)dc;
    (void)rect;

    reach_monitor_list *list = reinterpret_cast<reach_monitor_list *>(param);
    MONITORINFOEXW info = {};
    info.cbSize = sizeof(info);
    if (!GetMonitorInfoW(monitor, &info))
    {
        list->enumeration_failed = 1;
        return FALSE;
    }

    reach_monitor_info item = {};
    item.id = reach_monitor_panel_id(info.szDevice);
    item.bounds = reach_rect_from_win32(info.rcMonitor);
    item.work_area = reach_rect_from_win32(info.rcWork);
    item.primary = (info.dwFlags & MONITORINFOF_PRIMARY) != 0;
    item.dpi_x = 96;
    item.dpi_y = 96;

    UINT dpi_x = 96;
    UINT dpi_y = 96;
    if (SUCCEEDED(GetDpiForMonitor(monitor, MDT_EFFECTIVE_DPI, &dpi_x, &dpi_y)))
    {
        item.dpi_x = static_cast<int32_t>(dpi_x);
        item.dpi_y = static_cast<int32_t>(dpi_y);
    }

    DEVMODEW devmode = {};
    devmode.dmSize = sizeof(devmode);
    if (EnumDisplaySettingsW(info.szDevice, ENUM_CURRENT_SETTINGS, &devmode))
    {
        item.refresh_rate_hz = static_cast<int32_t>(devmode.dmDisplayFrequency);
    }

    list->monitors.push_back(item);
    list->devices.push_back(reach_monitor_device_identity(info.szDevice));
    return TRUE;
}

static reach_result reach_monitor_list_create(reach_monitor_list **out_list)
{
    if (out_list == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }

    reach_monitor_list *list = new (std::nothrow) reach_monitor_list();
    if (list == nullptr)
    {
        *out_list = nullptr;
        return REACH_ERROR;
    }

    *out_list = list;
    return reach_monitor_refresh(list);
}

static void reach_monitor_list_destroy(reach_monitor_list *list)
{
    if (list != nullptr && list->work_area_changed)
    {
        for (size_t index = 0; index < list->devices.size(); ++index)
        {
            if (list->devices[index] == list->controlled_device)
            {
                (void)reach_monitor_set_work_area(list, list->monitors[index].bounds,
                                                  list->monitors[index].bounds);
                break;
            }
        }
    }
    delete list;
}

static reach_result reach_monitor_refresh(reach_monitor_list *list)
{
    if (list == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }

    reach_monitor_list snapshot = {};
    if (!EnumDisplayMonitors(nullptr, nullptr, reach_monitor_enum_proc,
                             reinterpret_cast<LPARAM>(&snapshot)) ||
        snapshot.enumeration_failed || snapshot.monitors.empty())
    {
        return REACH_ERROR;
    }

    if (list->work_area_changed && !list->controlled_device.empty())
    {
        size_t controlled_index = snapshot.devices.size();
        for (size_t index = 0; index < snapshot.devices.size(); ++index)
        {
            if (snapshot.devices[index] == list->controlled_device)
            {
                controlled_index = index;
                break;
            }
        }
        if (controlled_index < snapshot.monitors.size())
        {
            reach_rect_i32 next_monitor = snapshot.monitors[controlled_index].bounds;
            int32_t left_inset = list->controlled_work_area.left - list->controlled_monitor.left;
            int32_t top_inset = list->controlled_work_area.top - list->controlled_monitor.top;
            int32_t right_inset = list->controlled_monitor.right - list->controlled_work_area.right;
            int32_t bottom_inset =
                list->controlled_monitor.bottom - list->controlled_work_area.bottom;
            list->controlled_monitor = next_monitor;
            list->controlled_work_area = {
                next_monitor.left + left_inset, next_monitor.top + top_inset,
                next_monitor.right - right_inset, next_monitor.bottom - bottom_inset};
        }
        else
        {
            list->work_area_changed = 0;
            list->controlled_monitor = {};
            list->controlled_work_area = {};
            list->controlled_device.clear();
        }
    }

    int32_t work_area_initialized = 0;
    if (list->work_area_initialized && !list->controlled_device.empty())
    {
        for (size_t index = 0; index < snapshot.devices.size(); ++index)
        {
            if (snapshot.devices[index] == list->controlled_device &&
                reach_rect_i32_equal(snapshot.monitors[index].bounds, list->controlled_monitor) &&
                reach_rect_i32_equal(snapshot.monitors[index].work_area,
                                     list->controlled_work_area))
            {
                work_area_initialized = 1;
                break;
            }
        }
    }

    list->monitors.swap(snapshot.monitors);
    list->devices.swap(snapshot.devices);
    list->work_area_initialized = work_area_initialized;

    return REACH_OK;
}

static size_t reach_monitor_count(const reach_monitor_list *list)
{
    return list == nullptr ? 0 : list->monitors.size();
}

static int32_t reach_monitor_get(const reach_monitor_list *list, size_t index,
                                 reach_monitor_info *out_monitor)
{
    if (list == nullptr || out_monitor == nullptr || index >= list->monitors.size())
    {
        return 0;
    }

    *out_monitor = list->monitors[index];
    return 1;
}

static int32_t reach_monitor_primary(const reach_monitor_list *list,
                                     reach_monitor_info *out_monitor)
{
    if (list == nullptr || out_monitor == nullptr || list->monitors.empty())
    {
        return 0;
    }

    for (const reach_monitor_info &monitor : list->monitors)
    {
        if (monitor.primary)
        {
            *out_monitor = monitor;
            return 1;
        }
    }

    *out_monitor = list->monitors[0];
    return 1;
}

static RECT reach_monitor_win32_rect(reach_rect_i32 rect)
{
    return {rect.left, rect.top, rect.right, rect.bottom};
}

static reach_result reach_monitor_apply_work_area(reach_rect_i32 monitor_bounds,
                                                  reach_rect_i32 work_area)
{
    (void)monitor_bounds;
    RECT desired = reach_monitor_win32_rect(work_area);
    return SystemParametersInfoW(SPI_SETWORKAREA, 0, &desired, SPIF_SENDCHANGE) ? REACH_OK
                                                                                : REACH_ERROR;
}

static void reach_monitor_update_cached_work_area(reach_monitor_list *list,
                                                  reach_rect_i32 monitor_bounds,
                                                  reach_rect_i32 work_area)
{
    for (reach_monitor_info &monitor : list->monitors)
    {
        if (reach_rect_i32_equal(monitor.bounds, monitor_bounds))
        {
            monitor.work_area = work_area;
            return;
        }
    }
}

static reach_result reach_monitor_set_work_area(reach_monitor_list *list,
                                                reach_rect_i32 monitor_bounds,
                                                reach_rect_i32 work_area)
{
    if (list == nullptr || reach_rect_i32_empty(monitor_bounds) ||
        reach_rect_i32_empty(work_area) || work_area.left < monitor_bounds.left ||
        work_area.top < monitor_bounds.top || work_area.right > monitor_bounds.right ||
        work_area.bottom > monitor_bounds.bottom)
    {
        return REACH_INVALID_ARGUMENT;
    }

    size_t target_index = list->monitors.size();
    for (size_t index = 0; index < list->monitors.size(); ++index)
    {
        if (reach_rect_i32_equal(list->monitors[index].bounds, monitor_bounds))
        {
            target_index = index;
            break;
        }
    }
    if (target_index >= list->devices.size())
    {
        return REACH_INVALID_ARGUMENT;
    }
    const std::wstring &target_device = list->devices[target_index];

    if (list->work_area_initialized && list->controlled_device == target_device &&
        reach_rect_i32_equal(list->controlled_work_area, work_area))
    {
        return REACH_OK;
    }

    if (list->controlled_device != target_device && reach_rect_i32_equal(monitor_bounds, work_area))
    {
        if (reach_monitor_apply_work_area(monitor_bounds, work_area) != REACH_OK)
        {
            return REACH_ERROR;
        }
        reach_monitor_update_cached_work_area(list, monitor_bounds, work_area);
        return REACH_OK;
    }

    if (list->work_area_changed && list->controlled_device != target_device)
    {
        for (size_t index = 0; index < list->devices.size(); ++index)
        {
            if (list->devices[index] == list->controlled_device)
            {
                if (reach_monitor_apply_work_area(list->monitors[index].bounds,
                                                  list->monitors[index].bounds) != REACH_OK)
                {
                    return REACH_ERROR;
                }
                list->monitors[index].work_area = list->monitors[index].bounds;
            }
        }
    }

    if (reach_monitor_apply_work_area(monitor_bounds, work_area) != REACH_OK)
    {
        return REACH_ERROR;
    }

    list->work_area_initialized = 1;
    list->work_area_changed = !reach_rect_i32_equal(monitor_bounds, work_area);
    list->controlled_monitor = monitor_bounds;
    list->controlled_work_area = work_area;
    list->controlled_device = target_device;
    reach_monitor_update_cached_work_area(list, monitor_bounds, work_area);
    return REACH_OK;
}

reach_result reach_windows_create_monitor_list(reach_monitor_port *out_port)
{
    if (out_port == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }

    *out_port = {};
    reach_result result = reach_monitor_list_create(&out_port->list);
    if (result != REACH_OK)
    {
        return result;
    }

    out_port->ops.destroy = reach_monitor_list_destroy;
    out_port->ops.refresh = reach_monitor_refresh;
    out_port->ops.count = reach_monitor_count;
    out_port->ops.get = reach_monitor_get;
    out_port->ops.primary = reach_monitor_primary;
    out_port->ops.set_work_area = reach_monitor_set_work_area;
    return REACH_OK;
}
