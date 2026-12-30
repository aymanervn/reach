#include "reach/adapters/windows/workload_metrics.h"

#include "reach/support/workload.h"

#include <windows.h>
#include <psapi.h>
#include <sddl.h>
#include <tlhelp32.h>

#include <cstdio>
#include <new>
#include <vector>

struct reach_windows_workload_monitor
{
    HANDLE snapshot_event = nullptr;
    HANDLE wait_handle = nullptr;
};

static uint64_t reach_windows_count_private_working_set_bytes(void)
{
    HANDLE process = GetCurrentProcess();
    SYSTEM_INFO sys_info = {};
    GetSystemInfo(&sys_info);
    const uint64_t page_size = sys_info.dwPageSize != 0 ? sys_info.dwPageSize : 4096u;

    size_t entries = 65536;
    for (int attempt = 0; attempt < 4; ++attempt)
    {
        std::vector<ULONG_PTR> buffer(entries + 1, 0);
        if (QueryWorkingSet(process, buffer.data(),
                            static_cast<DWORD>(buffer.size() * sizeof(ULONG_PTR))))
        {
            const ULONG_PTR count = buffer[0];
            uint64_t private_pages = 0;
            for (ULONG_PTR index = 1; index <= count && index < buffer.size(); ++index)
            {
                const ULONG_PTR entry = buffer[index];
                const int shared = (entry & 0x100u) != 0;
                if (!shared)
                {
                    ++private_pages;
                }
            }
            return private_pages * page_size;
        }
        if (GetLastError() != ERROR_BAD_LENGTH)
        {
            break;
        }
        const ULONG_PTR needed = buffer[0];
        entries = needed > entries ? static_cast<size_t>(needed) + 4096 : entries * 2;
    }
    return 0;
}

static uint64_t reach_windows_count_process_threads(void)
{
    const DWORD pid = GetCurrentProcessId();
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
    if (snap == INVALID_HANDLE_VALUE)
    {
        return 0;
    }
    uint64_t count = 0;
    THREADENTRY32 entry = {};
    entry.dwSize = sizeof(entry);
    if (Thread32First(snap, &entry))
    {
        do
        {
            if (entry.th32OwnerProcessID == pid)
            {
                ++count;
            }
        } while (Thread32Next(snap, &entry));
    }
    CloseHandle(snap);
    return count;
}

static size_t reach_windows_workload_process_metrics(void *, reach_workload_metric *out,
                                                     size_t capacity)
{
    if (out == nullptr || capacity == 0)
    {
        return 0;
    }
    size_t count = 0;
    auto push = [&](const char *name, uint64_t value)
    {
        if (count < capacity)
        {
            out[count++] = {name, value};
        }
    };

    HANDLE process = GetCurrentProcess();
    PROCESS_MEMORY_COUNTERS_EX pmc = {};
    pmc.cb = sizeof(pmc);
    if (GetProcessMemoryInfo(process, reinterpret_cast<PROCESS_MEMORY_COUNTERS *>(&pmc),
                             sizeof(pmc)))
    {
        const uint64_t ws = static_cast<uint64_t>(pmc.WorkingSetSize);
        const uint64_t private_ws = reach_windows_count_private_working_set_bytes();
        const uint64_t shared_ws = ws > private_ws ? ws - private_ws : 0;
        push("private_commit_bytes", static_cast<uint64_t>(pmc.PrivateUsage));
        push("working_set_bytes", ws);
        push("peak_working_set_bytes", static_cast<uint64_t>(pmc.PeakWorkingSetSize));
        push("private_working_set_bytes", private_ws);
        push("shared_working_set_bytes", shared_ws);
    }

    DWORD handles = 0;
    if (GetProcessHandleCount(process, &handles))
    {
        push("handles", static_cast<uint64_t>(handles));
    }
    push("gdi_objects", static_cast<uint64_t>(GetGuiResources(process, GR_GDIOBJECTS)));
    push("user_objects", static_cast<uint64_t>(GetGuiResources(process, GR_USEROBJECTS)));
    push("threads", reach_windows_count_process_threads());
    return count;
}

static VOID CALLBACK reach_windows_workload_on_snapshot(PVOID, BOOLEAN timed_out)
{
    if (!timed_out)
    {
        reach_workload_record_phase("on_demand");
    }
}

reach_windows_workload_monitor *reach_windows_workload_monitor_create(const char *application,
                                                                      int32_t background_wait)
{
    if (!reach_workload_enabled() || application == nullptr || *application == '\0')
    {
        return nullptr;
    }

    reach_windows_workload_monitor *monitor = new (std::nothrow) reach_windows_workload_monitor();
    if (monitor == nullptr)
    {
        return nullptr;
    }

    reach_workload_register_metrics(reach_windows_workload_process_metrics, monitor);

    wchar_t name[128] = {};
    swprintf_s(name, L"Local\\ReachWorkloadSnapshot.%hs", application);
    PSECURITY_DESCRIPTOR sd = nullptr;
    SECURITY_ATTRIBUTES sa = {};
    sa.nLength = sizeof(sa);
    sa.bInheritHandle = FALSE;
    if (ConvertStringSecurityDescriptorToSecurityDescriptorW(
            L"D:P(A;;GA;;;IU)(A;;GA;;;SY)(A;;GA;;;BA)", SDDL_REVISION_1, &sd, nullptr))
    {
        sa.lpSecurityDescriptor = sd;
    }
    monitor->snapshot_event =
        CreateEventW(sa.lpSecurityDescriptor != nullptr ? &sa : nullptr, FALSE, FALSE, name);
    if (sd != nullptr)
    {
        LocalFree(sd);
    }

    if (background_wait && monitor->snapshot_event != nullptr)
    {
        (void)RegisterWaitForSingleObject(&monitor->wait_handle, monitor->snapshot_event,
                                          reach_windows_workload_on_snapshot, monitor, INFINITE,
                                          WT_EXECUTEDEFAULT);
    }

    return monitor;
}

void *reach_windows_workload_monitor_event(const reach_windows_workload_monitor *monitor)
{
    return monitor != nullptr ? monitor->snapshot_event : nullptr;
}

void reach_windows_workload_monitor_destroy(reach_windows_workload_monitor *monitor)
{
    if (monitor == nullptr)
    {
        return;
    }
    if (monitor->wait_handle != nullptr)
    {
        (void)UnregisterWaitEx(monitor->wait_handle, INVALID_HANDLE_VALUE);
        monitor->wait_handle = nullptr;
    }
    reach_workload_unregister_metrics(reach_windows_workload_process_metrics, monitor);
    if (monitor->snapshot_event != nullptr)
    {
        CloseHandle(monitor->snapshot_event);
        monitor->snapshot_event = nullptr;
    }
    delete monitor;
}
