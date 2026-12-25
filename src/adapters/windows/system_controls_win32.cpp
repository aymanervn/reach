#include "reach/adapters/windows/system_adapters.h"
#include "callback_gate_win32.h"

#include "reach/adapters/windows/diagnostics_log.h"
#include "reach/ports/system_controls.h"
#include "system_controls_network.h"

#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0601
#endif

#include <winsock2.h>
#include <windows.h>
#include <powrprof.h>
#include <powersetting.h>
#include <wlanapi.h>
#include <iphlpapi.h>
#include <wbemidl.h>
#include <roapi.h>
#include <winrt/base.h>
#include <winrt/Windows.Devices.Radios.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <wrl/client.h>

#include <atomic>
#include <cstdio>
#include <cstring>
#include <memory>
#include <new>

using Microsoft::WRL::ComPtr;

typedef enum reach_bluetooth_request_type
{
    REACH_BLUETOOTH_REQUEST_NONE = 0,
    REACH_BLUETOOTH_REQUEST_GET_STATE,
    REACH_BLUETOOTH_REQUEST_SET_ENABLED,
    REACH_BLUETOOTH_REQUEST_SET_ENABLED_ASYNC
} reach_bluetooth_request_type;

static const GUID *const REACH_CONTROL_POWER_SETTINGS[] = {
    &GUID_ENERGY_SAVER_STATUS,
    &GUID_POWER_SAVING_STATUS,
    &GUID_BATTERY_PERCENTAGE_REMAINING,
    &GUID_ACDC_POWER_SOURCE,
    &GUID_DEVICE_POWER_POLICY_VIDEO_BRIGHTNESS,
};
static constexpr DWORD REACH_ENERGY_SAVER_STATUS_UNKNOWN = MAXDWORD;
static constexpr DWORD REACH_BRIGHTNESS_PERCENT_UNKNOWN = MAXDWORD;
// WORKAROUND: the brightness notification names no source, so a change soon after
// set_brightness_level counts as Reach's own.
static constexpr ULONGLONG REACH_BRIGHTNESS_ECHO_MS = 1000;

struct reach_system_controls_addr_state
{
    HANDLE event = nullptr;
    HANDLE stop = nullptr;
    OVERLAPPED overlapped = {};
    std::shared_ptr<reach_callback_gate<reach_system_controls_change_callback_any_thread>>
        callbacks;

    ~reach_system_controls_addr_state()
    {
        if (event != nullptr)
        {
            CloseHandle(event);
            event = nullptr;
        }
        if (stop != nullptr)
        {
            CloseHandle(stop);
            stop = nullptr;
        }
    }
};

struct reach_system_controls_adapter
{
    HANDLE wlan;
    HANDLE addr_change_thread;
    std::shared_ptr<reach_system_controls_addr_state> addr_state;
    std::shared_ptr<reach_callback_gate<reach_system_controls_change_callback_any_thread>>
        callbacks;
    HPOWERNOTIFY power_notifications[ARRAYSIZE(REACH_CONTROL_POWER_SETTINGS)];
    DEVICE_NOTIFY_SUBSCRIBE_PARAMETERS power_subscription;
    std::atomic<DWORD> energy_saver_status{REACH_ENERGY_SAVER_STATUS_UNKNOWN};
    std::atomic<DWORD> observed_brightness_percent{REACH_BRIGHTNESS_PERCENT_UNKNOWN};
    std::atomic<ULONGLONG> brightness_set_tick{0};
    HANDLE bluetooth_thread;
    HANDLE bluetooth_stop;
    HANDLE bluetooth_request;
    HANDLE bluetooth_complete;
    CRITICAL_SECTION bluetooth_lock;
    int32_t bluetooth_lock_initialized;
    reach_bluetooth_request_type bluetooth_request_type;
    int32_t bluetooth_request_pending;
    int32_t bluetooth_request_enabled;
    reach_result bluetooth_request_result;
    reach_bluetooth_state bluetooth_request_state;
};

struct reach_com_scope
{
    int32_t uninitialize;
    reach_result result;

    reach_com_scope() : uninitialize(0), result(REACH_OK)
    {
        HRESULT hr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
        if (hr == S_OK)
        {
            uninitialize = 1;
        }
        else if (hr == S_FALSE || hr == RPC_E_CHANGED_MODE)
        {
            result = REACH_OK;
        }
        else
        {
            result = REACH_ERROR;
        }
    }

    ~reach_com_scope()
    {
        if (uninitialize)
        {
            CoUninitialize();
        }
    }
};

static void reach_system_controls_notify(reach_system_controls_adapter *adapter, uint32_t flags)
{
    if (adapter != nullptr && adapter->callbacks != nullptr && flags != 0)
    {
        reach_callback_gate_call(*adapter->callbacks, flags);
    }
}

static void reach_system_controls_observe_brightness(reach_system_controls_adapter *adapter,
                                                     const POWERBROADCAST_SETTING *change)
{
    if (change->DataLength != sizeof(DWORD))
    {
        return;
    }

    DWORD percent = 0;
    std::memcpy(&percent, change->Data, sizeof(percent));
    if (percent > 100)
    {
        percent = 100;
    }

    const DWORD previous = adapter->observed_brightness_percent.exchange(percent);
    if (previous == REACH_BRIGHTNESS_PERCENT_UNKNOWN || previous == percent)
    {
        return;
    }
    if (GetTickCount64() - adapter->brightness_set_tick.load() < REACH_BRIGHTNESS_ECHO_MS)
    {
        return;
    }
    reach_system_controls_notify(adapter, REACH_SYSTEM_CONTROLS_CHANGE_BRIGHTNESS |
                                              REACH_SYSTEM_CONTROLS_CHANGE_BRIGHTNESS_OBSERVED);
}

static ULONG CALLBACK reach_system_controls_power_notification(void *context, ULONG type,
                                                               void *setting)
{
    if (type == PBT_POWERSETTINGCHANGE)
    {
        auto *adapter = static_cast<reach_system_controls_adapter *>(context);
        const auto *change = static_cast<const POWERBROADCAST_SETTING *>(setting);
        if (change != nullptr &&
            IsEqualGUID(change->PowerSetting, GUID_DEVICE_POWER_POLICY_VIDEO_BRIGHTNESS))
        {
            reach_system_controls_observe_brightness(adapter, change);
            return ERROR_SUCCESS;
        }
        if (change != nullptr && IsEqualGUID(change->PowerSetting, GUID_ACDC_POWER_SOURCE))
        {
            adapter->observed_brightness_percent.store(REACH_BRIGHTNESS_PERCENT_UNKNOWN);
        }
        if (change != nullptr && IsEqualGUID(change->PowerSetting, GUID_ENERGY_SAVER_STATUS) &&
            change->DataLength == sizeof(DWORD))
        {
            DWORD status = 0;
            std::memcpy(&status, change->Data, sizeof(status));
            adapter->energy_saver_status.store(
                status <= ENERGY_SAVER_HIGH_SAVINGS ? status : REACH_ENERGY_SAVER_STATUS_UNKNOWN,
                std::memory_order_relaxed);
        }
        reach_system_controls_notify(adapter, REACH_SYSTEM_CONTROLS_CHANGE_POWER);
    }
    return ERROR_SUCCESS;
}

static int32_t reach_bluetooth_worker_find_radio(winrt::Windows::Devices::Radios::Radio *out_radio)
{
    namespace radios = winrt::Windows::Devices::Radios;

    if (out_radio == nullptr)
    {
        return 0;
    }

    *out_radio = nullptr;

    try
    {
        auto radio_list = radios::Radio::GetRadiosAsync().get();
        for (auto const &radio : radio_list)
        {
            if (radio.Kind() == radios::RadioKind::Bluetooth)
            {
                *out_radio = radio;
                return 1;
            }
        }
    }
    catch (winrt::hresult_error const &)
    {
        *out_radio = nullptr;
    }

    return 0;
}

static reach_result reach_bluetooth_worker_get_state(winrt::Windows::Devices::Radios::Radio *radio,
                                                     reach_bluetooth_state *out_state)
{
    if (radio == nullptr || out_state == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }

    *out_state = {};
    if (*radio == nullptr && !reach_bluetooth_worker_find_radio(radio))
    {
        return REACH_OK;
    }

    try
    {
        out_state->available = 1;
        out_state->enabled =
            radio->State() == winrt::Windows::Devices::Radios::RadioState::On ? 1 : 0;
    }
    catch (winrt::hresult_error const &)
    {
        *radio = nullptr;
        *out_state = {};
        return REACH_ERROR;
    }

    return REACH_OK;
}

static reach_result
reach_bluetooth_worker_set_enabled(winrt::Windows::Devices::Radios::Radio *radio, int32_t enabled)
{
    namespace radios = winrt::Windows::Devices::Radios;

    if (radio == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }

    try
    {
        auto access = radios::Radio::RequestAccessAsync().get();
        if (access != radios::RadioAccessStatus::Allowed)
        {
            return REACH_ERROR;
        }

        if (*radio == nullptr && !reach_bluetooth_worker_find_radio(radio))
        {
            return REACH_ERROR;
        }

        auto result =
            radio->SetStateAsync(enabled ? radios::RadioState::On : radios::RadioState::Off).get();
        return result == radios::RadioAccessStatus::Allowed ? REACH_OK : REACH_ERROR;
    }
    catch (winrt::hresult_error const &)
    {
        *radio = nullptr;
        return REACH_ERROR;
    }
}

static DWORD WINAPI reach_bluetooth_worker_thread(void *context);

static void reach_system_controls_stop_bluetooth_worker(reach_system_controls_adapter *adapter);

static reach_result
reach_system_controls_start_bluetooth_worker(reach_system_controls_adapter *adapter)
{
    if (adapter == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }
    if (adapter->bluetooth_thread != nullptr)
    {
        return REACH_OK;
    }

    InitializeCriticalSection(&adapter->bluetooth_lock);
    adapter->bluetooth_lock_initialized = 1;

    adapter->bluetooth_stop = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    adapter->bluetooth_request = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    adapter->bluetooth_complete = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    if (adapter->bluetooth_stop == nullptr || adapter->bluetooth_request == nullptr ||
        adapter->bluetooth_complete == nullptr)
    {
        reach_system_controls_stop_bluetooth_worker(adapter);
        return REACH_ERROR;
    }

    adapter->bluetooth_thread =
        CreateThread(nullptr, 0, reach_bluetooth_worker_thread, adapter, 0, nullptr);
    if (adapter->bluetooth_thread == nullptr)
    {
        reach_system_controls_stop_bluetooth_worker(adapter);
        return REACH_ERROR;
    }
    return REACH_OK;
}

static void reach_system_controls_stop_bluetooth_worker(reach_system_controls_adapter *adapter)
{
    if (adapter == nullptr)
    {
        return;
    }

    if (adapter->bluetooth_stop != nullptr)
    {
        SetEvent(adapter->bluetooth_stop);
    }
    if (adapter->bluetooth_request != nullptr)
    {
        SetEvent(adapter->bluetooth_request);
    }
    if (adapter->bluetooth_thread != nullptr)
    {
        WaitForSingleObject(adapter->bluetooth_thread, INFINITE);
        CloseHandle(adapter->bluetooth_thread);
        adapter->bluetooth_thread = nullptr;
    }
    if (adapter->bluetooth_stop != nullptr)
    {
        CloseHandle(adapter->bluetooth_stop);
        adapter->bluetooth_stop = nullptr;
    }
    if (adapter->bluetooth_request != nullptr)
    {
        CloseHandle(adapter->bluetooth_request);
        adapter->bluetooth_request = nullptr;
    }
    if (adapter->bluetooth_complete != nullptr)
    {
        CloseHandle(adapter->bluetooth_complete);
        adapter->bluetooth_complete = nullptr;
    }
    if (adapter->bluetooth_lock_initialized)
    {
        DeleteCriticalSection(&adapter->bluetooth_lock);
        adapter->bluetooth_lock_initialized = 0;
    }
    adapter->bluetooth_request_type = REACH_BLUETOOTH_REQUEST_NONE;
    adapter->bluetooth_request_pending = 0;
    adapter->bluetooth_request_result = REACH_ERROR;
    adapter->bluetooth_request_state = {};
}

static void WINAPI reach_system_controls_wlan_notification(PWLAN_NOTIFICATION_DATA data,
                                                           PVOID context)
{
    (void)data;
    reach_system_controls_notify(static_cast<reach_system_controls_adapter *>(context),
                                 REACH_SYSTEM_CONTROLS_CHANGE_NETWORK);
}

static DWORD WINAPI reach_system_controls_addr_change_thread(void *context)
{
    auto *state_holder = static_cast<std::shared_ptr<reach_system_controls_addr_state> *>(context);
    std::shared_ptr<reach_system_controls_addr_state> state;
    if (state_holder != nullptr)
    {
        state = std::move(*state_holder);
        delete state_holder;
    }
    if (state == nullptr || state->event == nullptr || state->stop == nullptr)
    {
        return 0;
    }

    HANDLE waits[2] = {state->stop, state->event};

    while (WaitForSingleObject(state->stop, 0) == WAIT_TIMEOUT)
    {
        ResetEvent(state->event);
        state->overlapped = {};
        state->overlapped.hEvent = state->event;

        HANDLE notification_handle = nullptr;
        DWORD result = NotifyAddrChange(&notification_handle, &state->overlapped);
        if (result != NO_ERROR && result != ERROR_IO_PENDING)
        {
            return 0;
        }

        DWORD wait_result = WaitForMultipleObjects(2, waits, FALSE, INFINITE);
        if (wait_result == WAIT_OBJECT_0)
        {
            CancelIPChangeNotify(&state->overlapped);
            return 0;
        }
        if (wait_result == WAIT_OBJECT_0 + 1)
        {
            if (state->callbacks != nullptr)
            {
                reach_callback_gate_call(*state->callbacks, REACH_SYSTEM_CONTROLS_CHANGE_NETWORK);
            }
        }
        else
        {
            CancelIPChangeNotify(&state->overlapped);
            return 0;
        }
    }

    return 0;
}

static DWORD WINAPI reach_bluetooth_worker_thread(void *context)
{
    reach_system_controls_adapter *adapter = static_cast<reach_system_controls_adapter *>(context);
    if (adapter == nullptr || adapter->bluetooth_stop == nullptr ||
        adapter->bluetooth_request == nullptr)
    {
        return 0;
    }

    try
    {
        winrt::init_apartment(winrt::apartment_type::multi_threaded);
    }
    catch (winrt::hresult_error const &)
    {
        return 0;
    }

    winrt::Windows::Devices::Radios::Radio radio = nullptr;
    winrt::event_token state_token{};
    int32_t state_subscribed = 0;

    if (reach_bluetooth_worker_find_radio(&radio))
    {
        try
        {
            state_token = radio.StateChanged(
                [adapter](winrt::Windows::Devices::Radios::Radio const &,
                          winrt::Windows::Foundation::IInspectable const &)
                { reach_system_controls_notify(adapter, REACH_SYSTEM_CONTROLS_CHANGE_BLUETOOTH); });
            state_subscribed = 1;
        }
        catch (winrt::hresult_error const &)
        {
            state_subscribed = 0;
        }
    }

    HANDLE waits[2] = {adapter->bluetooth_stop, adapter->bluetooth_request};

    int32_t running = 1;
    while (running)
    {
        DWORD wait_result = WaitForMultipleObjects(2, waits, FALSE, INFINITE);
        if (wait_result == WAIT_OBJECT_0)
        {
            running = 0;
            break;
        }
        if (wait_result != WAIT_OBJECT_0 + 1)
        {
            continue;
        }

        reach_bluetooth_request_type request_type = REACH_BLUETOOTH_REQUEST_NONE;
        int32_t request_enabled = 0;
        if (adapter->bluetooth_lock_initialized)
        {
            EnterCriticalSection(&adapter->bluetooth_lock);
            request_type = adapter->bluetooth_request_type;
            request_enabled = adapter->bluetooth_request_enabled;
            LeaveCriticalSection(&adapter->bluetooth_lock);
        }

        reach_result result = REACH_ERROR;
        reach_bluetooth_state state = {};
        uint32_t notify_flags = 0;

        if (request_type == REACH_BLUETOOTH_REQUEST_GET_STATE)
        {
            result = reach_bluetooth_worker_get_state(&radio, &state);
        }
        else if (request_type == REACH_BLUETOOTH_REQUEST_SET_ENABLED)
        {
            result = reach_bluetooth_worker_set_enabled(&radio, request_enabled);
        }
        else if (request_type == REACH_BLUETOOTH_REQUEST_SET_ENABLED_ASYNC)
        {
            result = reach_bluetooth_worker_set_enabled(&radio, request_enabled);
            notify_flags = REACH_SYSTEM_CONTROLS_CHANGE_BLUETOOTH |
                           REACH_SYSTEM_CONTROLS_CHANGE_BLUETOOTH_REQUEST;
        }

        if (adapter->bluetooth_lock_initialized)
        {
            EnterCriticalSection(&adapter->bluetooth_lock);
            adapter->bluetooth_request_result = result;
            adapter->bluetooth_request_state = state;
            adapter->bluetooth_request_type = REACH_BLUETOOTH_REQUEST_NONE;
            adapter->bluetooth_request_pending = 0;
            LeaveCriticalSection(&adapter->bluetooth_lock);
        }
        if (adapter->bluetooth_complete != nullptr)
        {
            SetEvent(adapter->bluetooth_complete);
        }
        if (notify_flags != 0)
        {
            reach_system_controls_notify(adapter, notify_flags);
        }
    }

    if (state_subscribed)
    {
        try
        {
            radio.StateChanged(state_token);
        }
        catch (winrt::hresult_error const &)
        {
        }
    }
    radio = nullptr;
    winrt::uninit_apartment();
    return 0;
}

static void reach_system_controls_copy_ssid(uint16_t *dst, size_t dst_count, const DOT11_SSID *ssid)
{
    if (dst == nullptr || dst_count == 0)
    {
        return;
    }

    dst[0] = 0;
    if (ssid == nullptr)
    {
        return;
    }

    ULONG source_count = ssid->uSSIDLength;
    if (source_count > sizeof(ssid->ucSSID))
    {
        source_count = sizeof(ssid->ucSSID);
    }

    int converted = MultiByteToWideChar(CP_UTF8, 0, reinterpret_cast<const char *>(ssid->ucSSID),
                                        (int)source_count, reinterpret_cast<wchar_t *>(dst),
                                        (int)(dst_count - 1));
    if (converted <= 0)
    {
        converted = MultiByteToWideChar(CP_ACP, 0, reinterpret_cast<const char *>(ssid->ucSSID),
                                        (int)source_count, reinterpret_cast<wchar_t *>(dst),
                                        (int)(dst_count - 1));
    }
    dst[converted > 0 ? (size_t)converted : 0] = 0;
}

static void reach_system_controls_set_disconnected_network(reach_network_state *state)
{
    if (state == nullptr)
    {
        return;
    }

    *state = {};
    state->kind = REACH_NETWORK_KIND_NONE;
    reach_copy_ascii_to_utf16(state->label, REACH_SYSTEM_NETWORK_LABEL_CAPACITY, "No internet");
}

static void reach_system_controls_set_ethernet_network(reach_network_state *state)
{
    if (state == nullptr)
    {
        return;
    }

    *state = {};
    state->kind = REACH_NETWORK_KIND_ETHERNET;
    state->connected = 1;
    state->signal_strength = 100;
    reach_copy_ascii_to_utf16(state->label, REACH_SYSTEM_NETWORK_LABEL_CAPACITY, "Ethernet");
}

static void reach_system_controls_set_wifi_network(reach_network_state *state,
                                                   int32_t signal_strength, const DOT11_SSID *ssid)
{
    if (state == nullptr)
    {
        return;
    }

    *state = {};
    state->kind = REACH_NETWORK_KIND_WIFI;
    state->connected = 1;
    state->signal_strength = signal_strength;
    if (state->signal_strength < 0)
    {
        state->signal_strength = 0;
    }
    if (state->signal_strength > 100)
    {
        state->signal_strength = 100;
    }
    reach_system_controls_copy_ssid(state->label, REACH_SYSTEM_NETWORK_LABEL_CAPACITY, ssid);
    if (state->label[0] == 0)
    {
        reach_copy_ascii_to_utf16(state->label, REACH_SYSTEM_NETWORK_LABEL_CAPACITY, "Wi-Fi");
    }
}

static reach_network_kind reach_system_controls_get_adapter_network_kind(void)
{
    ULONG buffer_size = 0;
    ULONG flags = GAA_FLAG_SKIP_ANYCAST | GAA_FLAG_SKIP_MULTICAST | GAA_FLAG_SKIP_DNS_SERVER;

    ULONG result = GetAdaptersAddresses(AF_UNSPEC, flags, nullptr, nullptr, &buffer_size);
    if (result != ERROR_BUFFER_OVERFLOW || buffer_size == 0)
    {
        return REACH_NETWORK_KIND_NONE;
    }

    IP_ADAPTER_ADDRESSES *addresses =
        reinterpret_cast<IP_ADAPTER_ADDRESSES *>(new (std::nothrow) unsigned char[buffer_size]);
    if (addresses == nullptr)
    {
        return REACH_NETWORK_KIND_NONE;
    }

    result = GetAdaptersAddresses(AF_UNSPEC, flags, nullptr, addresses, &buffer_size);

    reach_network_kind kind = REACH_NETWORK_KIND_NONE;
    if (result == NO_ERROR)
    {
        size_t adapter_count = 0;
        for (IP_ADAPTER_ADDRESSES *adapter = addresses; adapter != nullptr; adapter = adapter->Next)
        {
            ++adapter_count;
        }

        reach_windows_network_adapter *adapters =
            new (std::nothrow) reach_windows_network_adapter[adapter_count];
        if (adapters != nullptr)
        {
            size_t index = 0;
            for (IP_ADAPTER_ADDRESSES *adapter = addresses; adapter != nullptr;
                 adapter = adapter->Next)
            {
                adapters[index].if_type = adapter->IfType;
                adapters[index].oper_up = adapter->OperStatus == IfOperStatusUp;
                adapters[index].has_unicast = adapter->FirstUnicastAddress != nullptr;
                ++index;
            }
            kind = reach_windows_network_kind_from_adapters(adapters, adapter_count);
            delete[] adapters;
        }
    }

    delete[] reinterpret_cast<unsigned char *>(addresses);
    return kind;
}

static int32_t reach_system_controls_get_wlan_network_state(reach_network_state *out_state)
{
    if (out_state == nullptr)
    {
        return 0;
    }

    HANDLE wlan = nullptr;
    DWORD negotiated_version = 0;
    DWORD wlan_result = WlanOpenHandle(2, nullptr, &negotiated_version, &wlan);

    if (wlan_result != ERROR_SUCCESS || wlan == nullptr)
    {
        return 0;
    }

    int32_t connected = 0;
    PWLAN_INTERFACE_INFO_LIST interfaces = nullptr;
    wlan_result = WlanEnumInterfaces(wlan, nullptr, &interfaces);
    if (wlan_result == ERROR_SUCCESS && interfaces != nullptr)
    {
        for (DWORD index = 0; index < interfaces->dwNumberOfItems; ++index)
        {
            WLAN_INTERFACE_INFO *info = &interfaces->InterfaceInfo[index];
            if (info->isState != wlan_interface_state_connected)
            {
                continue;
            }

            DWORD data_size = 0;
            PWLAN_CONNECTION_ATTRIBUTES attributes = nullptr;
            WLAN_OPCODE_VALUE_TYPE opcode_type = wlan_opcode_value_type_invalid;
            DWORD query_result = WlanQueryInterface(
                wlan, &info->InterfaceGuid, wlan_intf_opcode_current_connection, nullptr,
                &data_size, reinterpret_cast<PVOID *>(&attributes), &opcode_type);
            if (query_result == ERROR_SUCCESS && attributes != nullptr)
            {
                reach_system_controls_set_wifi_network(
                    out_state, (int32_t)attributes->wlanAssociationAttributes.wlanSignalQuality,
                    &attributes->wlanAssociationAttributes.dot11Ssid);
                connected = 1;
                WlanFreeMemory(attributes);
                break;
            }
            if (attributes != nullptr)
            {
                WlanFreeMemory(attributes);
            }
        }
    }
    if (interfaces != nullptr)
    {
        WlanFreeMemory(interfaces);
    }
    WlanCloseHandle(wlan, nullptr);
    return connected;
}

static reach_result reach_system_controls_get_network_state(void *userdata,
                                                            reach_network_state *out_state)
{
    (void)userdata;

    if (out_state == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }

    reach_system_controls_set_disconnected_network(out_state);

    if (reach_system_controls_get_wlan_network_state(out_state))
    {
        return REACH_OK;
    }

    reach_network_kind adapter_kind = reach_system_controls_get_adapter_network_kind();
    if (adapter_kind == REACH_NETWORK_KIND_WIFI)
    {
        reach_system_controls_set_wifi_network(out_state, 100, nullptr);
    }
    else if (adapter_kind == REACH_NETWORK_KIND_ETHERNET)
    {
        reach_system_controls_set_ethernet_network(out_state);
    }

    return REACH_OK;
}

static reach_result reach_system_controls_get_bluetooth_state(void *userdata,
                                                              reach_bluetooth_state *out_state)
{
    if (out_state == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }

    *out_state = {};
    reach_system_controls_adapter *adapter = static_cast<reach_system_controls_adapter *>(userdata);
    if (adapter == nullptr || adapter->bluetooth_thread == nullptr ||
        adapter->bluetooth_request == nullptr || adapter->bluetooth_complete == nullptr ||
        adapter->bluetooth_stop == nullptr || !adapter->bluetooth_lock_initialized)
    {
        return REACH_OK;
    }
    if (WaitForSingleObject(adapter->bluetooth_thread, 0) == WAIT_OBJECT_0)
    {
        return REACH_ERROR;
    }

    ResetEvent(adapter->bluetooth_complete);
    EnterCriticalSection(&adapter->bluetooth_lock);
    if (adapter->bluetooth_request_pending)
    {
        LeaveCriticalSection(&adapter->bluetooth_lock);
        return REACH_ERROR;
    }
    adapter->bluetooth_request_pending = 1;
    adapter->bluetooth_request_type = REACH_BLUETOOTH_REQUEST_GET_STATE;
    adapter->bluetooth_request_state = {};
    adapter->bluetooth_request_result = REACH_ERROR;
    LeaveCriticalSection(&adapter->bluetooth_lock);
    SetEvent(adapter->bluetooth_request);

    HANDLE waits[3] = {adapter->bluetooth_complete, adapter->bluetooth_stop,
                       adapter->bluetooth_thread};
    DWORD wait_result = WaitForMultipleObjects(3, waits, FALSE, INFINITE);
    if (wait_result != WAIT_OBJECT_0)
    {
        return REACH_ERROR;
    }

    reach_result result = REACH_ERROR;
    EnterCriticalSection(&adapter->bluetooth_lock);
    result = adapter->bluetooth_request_result;
    *out_state = adapter->bluetooth_request_state;
    LeaveCriticalSection(&adapter->bluetooth_lock);
    return result;
}

static reach_result reach_system_controls_set_bluetooth_enabled(void *userdata, int32_t enabled)
{
    reach_system_controls_adapter *adapter = static_cast<reach_system_controls_adapter *>(userdata);
    if (adapter == nullptr || adapter->bluetooth_thread == nullptr ||
        adapter->bluetooth_request == nullptr || adapter->bluetooth_complete == nullptr ||
        adapter->bluetooth_stop == nullptr || !adapter->bluetooth_lock_initialized)
    {
        return REACH_ERROR;
    }
    if (WaitForSingleObject(adapter->bluetooth_thread, 0) == WAIT_OBJECT_0)
    {
        return REACH_ERROR;
    }

    ResetEvent(adapter->bluetooth_complete);
    EnterCriticalSection(&adapter->bluetooth_lock);
    if (adapter->bluetooth_request_pending)
    {
        LeaveCriticalSection(&adapter->bluetooth_lock);
        return REACH_ERROR;
    }
    adapter->bluetooth_request_pending = 1;
    adapter->bluetooth_request_type = REACH_BLUETOOTH_REQUEST_SET_ENABLED;
    adapter->bluetooth_request_enabled = enabled ? 1 : 0;
    adapter->bluetooth_request_result = REACH_ERROR;
    LeaveCriticalSection(&adapter->bluetooth_lock);
    SetEvent(adapter->bluetooth_request);

    HANDLE waits[3] = {adapter->bluetooth_complete, adapter->bluetooth_stop,
                       adapter->bluetooth_thread};
    DWORD wait_result = WaitForMultipleObjects(3, waits, FALSE, INFINITE);
    if (wait_result != WAIT_OBJECT_0)
    {
        return REACH_ERROR;
    }

    reach_result result = REACH_ERROR;
    EnterCriticalSection(&adapter->bluetooth_lock);
    result = adapter->bluetooth_request_result;
    LeaveCriticalSection(&adapter->bluetooth_lock);
    return result;
}

static reach_result reach_system_controls_request_bluetooth_enabled(void *userdata, int32_t enabled)
{
    reach_system_controls_adapter *adapter = static_cast<reach_system_controls_adapter *>(userdata);
    if (adapter == nullptr || adapter->bluetooth_thread == nullptr ||
        adapter->bluetooth_request == nullptr || adapter->bluetooth_stop == nullptr ||
        !adapter->bluetooth_lock_initialized)
    {
        return REACH_ERROR;
    }
    if (WaitForSingleObject(adapter->bluetooth_thread, 0) == WAIT_OBJECT_0)
    {
        return REACH_ERROR;
    }

    EnterCriticalSection(&adapter->bluetooth_lock);
    if (adapter->bluetooth_request_pending)
    {
        LeaveCriticalSection(&adapter->bluetooth_lock);
        return REACH_ERROR;
    }
    adapter->bluetooth_request_pending = 1;
    adapter->bluetooth_request_type = REACH_BLUETOOTH_REQUEST_SET_ENABLED_ASYNC;
    adapter->bluetooth_request_enabled = enabled ? 1 : 0;
    adapter->bluetooth_request_result = REACH_ERROR;
    LeaveCriticalSection(&adapter->bluetooth_lock);
    SetEvent(adapter->bluetooth_request);
    return REACH_OK;
}

static int32_t reach_system_controls_read_theme_value(HKEY key, const wchar_t *name,
                                                      DWORD *out_value)
{
    DWORD value = 0;
    DWORD type = 0;
    DWORD size = sizeof(value);
    LONG status =
        RegQueryValueExW(key, name, nullptr, &type, reinterpret_cast<BYTE *>(&value), &size);
    if (status != ERROR_SUCCESS || type != REG_DWORD || size != sizeof(value))
    {
        return 0;
    }
    *out_value = value;
    return 1;
}

static reach_result reach_system_controls_set_theme_modes(void *userdata,
                                                          reach_theme_mode system_mode,
                                                          reach_theme_mode app_mode,
                                                          int32_t enable_transparency)
{
    (void)userdata;
    if ((system_mode != REACH_THEME_MODE_DARK && system_mode != REACH_THEME_MODE_LIGHT) ||
        (app_mode != REACH_THEME_MODE_DARK && app_mode != REACH_THEME_MODE_LIGHT))
    {
        return REACH_INVALID_ARGUMENT;
    }

    HKEY key = nullptr;
    if (RegCreateKeyExW(HKEY_CURRENT_USER,
                        L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize", 0,
                        nullptr, 0, KEY_QUERY_VALUE | KEY_SET_VALUE, nullptr, &key,
                        nullptr) != ERROR_SUCCESS)
    {
        return REACH_ERROR;
    }

    struct reach_theme_registry_value
    {
        const wchar_t *name;
        DWORD target;
        bool refresh_tray;
    } values[] = {
        {L"SystemUsesLightTheme", system_mode == REACH_THEME_MODE_LIGHT ? 1u : 0u, true},
        {L"AppsUseLightTheme", app_mode == REACH_THEME_MODE_LIGHT ? 1u : 0u, true},
        {enable_transparency ? L"EnableTransparency" : nullptr, 1u, false},
    };

    bool changed = false;
    bool refresh_tray = false;
    reach_result result = REACH_OK;
    for (const reach_theme_registry_value &value : values)
    {
        DWORD current = 0;
        if (value.name == nullptr ||
            (reach_system_controls_read_theme_value(key, value.name, &current) &&
             current == value.target))
        {
            continue;
        }
        if (RegSetValueExW(key, value.name, 0, REG_DWORD,
                           reinterpret_cast<const BYTE *>(&value.target),
                           sizeof(value.target)) != ERROR_SUCCESS)
        {
            result = REACH_ERROR;
            continue;
        }
        changed = true;
        refresh_tray |= value.refresh_tray;
    }
    RegCloseKey(key);

    if (changed)
    {
        DWORD_PTR broadcast_result = 0;
        (void)SendMessageTimeoutW(HWND_BROADCAST, WM_SETTINGCHANGE, 0,
                                  reinterpret_cast<LPARAM>(L"ImmersiveColorSet"),
                                  SMTO_ABORTIFHUNG | SMTO_NORMAL, 2000, &broadcast_result);
    }
    if (refresh_tray)
    {
        UINT taskbar_created = RegisterWindowMessageW(L"TaskbarCreated");
        if (taskbar_created != 0)
        {
            (void)SendNotifyMessageW(HWND_BROADCAST, taskbar_created, 0, 0);
        }
    }
    return result;
}

static reach_result reach_system_controls_get_power_state(void *userdata,
                                                          reach_power_state *out_state)
{
    if (out_state == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }

    *out_state = {};

    SYSTEM_POWER_STATUS status = {};
    if (!GetSystemPowerStatus(&status))
    {
        return REACH_ERROR;
    }

    out_state->has_battery = (status.BatteryFlag & 128) == 0 && status.BatteryFlag != 255 ? 1 : 0;
    out_state->battery_percent =
        status.BatteryLifePercent == 255 ? -1 : (int32_t)status.BatteryLifePercent;
    const auto *adapter = static_cast<const reach_system_controls_adapter *>(userdata);
    const DWORD energy_saver_status =
        adapter != nullptr ? adapter->energy_saver_status.load(std::memory_order_relaxed)
                           : REACH_ENERGY_SAVER_STATUS_UNKNOWN;
    // WORKAROUND: the legacy battery-saver flag can be off while Windows is in Standard Energy
    // Saver mode.
    out_state->battery_saver_on = energy_saver_status == REACH_ENERGY_SAVER_STATUS_UNKNOWN
                                      ? status.SystemStatusFlag == 1
                                      : energy_saver_status != ENERGY_SAVER_OFF;
    out_state->battery_charging = out_state->has_battery && status.ACLineStatus == 1 ? 1 : 0;
    out_state->battery_seconds_remaining =
        out_state->has_battery && status.ACLineStatus == 0 && status.BatteryLifeTime != (DWORD)-1
            ? (int32_t)status.BatteryLifeTime
            : -1;
    return REACH_OK;
}

static const wchar_t REACH_POWER_BACKUP_KEY[] = L"Software\\Reach";
static const wchar_t REACH_POWER_BACKUP_VALUE[] = L"BatterySaverThreshold";
static const DWORD REACH_LEGACY_SAVER_THRESHOLD_OVERRIDE = 100;

static int32_t reach_system_controls_read_saver_backup(DWORD *out_threshold)
{
    HKEY key = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, REACH_POWER_BACKUP_KEY, 0, KEY_QUERY_VALUE, &key) !=
        ERROR_SUCCESS)
    {
        return 0;
    }

    DWORD value = 0;
    DWORD size = sizeof(value);
    DWORD type = 0;
    LONG status = RegQueryValueExW(key, REACH_POWER_BACKUP_VALUE, nullptr, &type,
                                   reinterpret_cast<BYTE *>(&value), &size);
    RegCloseKey(key);

    if (status != ERROR_SUCCESS || type != REG_DWORD ||
        value >= REACH_LEGACY_SAVER_THRESHOLD_OVERRIDE)
    {
        return 0;
    }

    *out_threshold = value;
    return 1;
}

static void reach_system_controls_clear_saver_backup(void)
{
    HKEY key = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, REACH_POWER_BACKUP_KEY, 0, KEY_SET_VALUE, &key) !=
        ERROR_SUCCESS)
    {
        return;
    }

    (void)RegDeleteValueW(key, REACH_POWER_BACKUP_VALUE);
    RegCloseKey(key);
}

static void reach_system_controls_restore_legacy_saver_threshold()
{
    DWORD saved_threshold = 0;
    if (!reach_system_controls_read_saver_backup(&saved_threshold))
        return;

    GUID *scheme = nullptr;
    if (PowerGetActiveScheme(nullptr, &scheme) != ERROR_SUCCESS || scheme == nullptr)
        return;

    DWORD current = 0;
    if (PowerReadDCValueIndex(nullptr, scheme, &GUID_ENERGY_SAVER_SUBGROUP,
                              &GUID_ENERGY_SAVER_BATTERY_THRESHOLD, &current) == ERROR_SUCCESS &&
        current == REACH_LEGACY_SAVER_THRESHOLD_OVERRIDE &&
        PowerWriteDCValueIndex(nullptr, scheme, &GUID_ENERGY_SAVER_SUBGROUP,
                               &GUID_ENERGY_SAVER_BATTERY_THRESHOLD,
                               saved_threshold) == ERROR_SUCCESS)
    {
        if (PowerSetActiveScheme(nullptr, scheme) == ERROR_SUCCESS)
            reach_system_controls_clear_saver_backup();
        else
            (void)PowerWriteDCValueIndex(nullptr, scheme, &GUID_ENERGY_SAVER_SUBGROUP,
                                         &GUID_ENERGY_SAVER_BATTERY_THRESHOLD, current);
    }
    LocalFree(scheme);
}

static reach_result reach_system_controls_set_battery_saver_enabled(void *userdata, int32_t enabled)
{
    (void)userdata;
    // WORKAROUND: Energy Saver has no public toggle; this publishes the WNF override Windows
    // Settings uses for a manual toggle.
    using publish_power_state_fn =
        LONG(NTAPI *)(uint64_t, const void *, const void *, ULONG, const void *);
    static const auto publish_power_state = reinterpret_cast<publish_power_state_fn>(
        GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "RtlPublishWnfStateData"));
    if (publish_power_state == nullptr)
        return REACH_NOT_IMPLEMENTED;

    constexpr uint64_t WNF_PO_ENERGY_SAVER_OVERRIDE = UINT64_C(0x41c6013da3bc3075);
    const DWORD override_value = enabled ? 1u : 0u;
    const LONG status = publish_power_state(WNF_PO_ENERGY_SAVER_OVERRIDE, nullptr, &override_value,
                                            sizeof(override_value), nullptr);
    if (status < 0)
    {
        char message[128];
        snprintf(message, sizeof(message), "Energy Saver override failed ntstatus=0x%08lX",
                 (unsigned long)status);
        reach_diagnostics_log_write("warn", message);
        return REACH_ERROR;
    }

    if (!enabled)
        reach_system_controls_restore_legacy_saver_threshold();
    return REACH_OK;
}

static int32_t reach_system_controls_variant_bool(const VARIANT *variant)
{
    if (variant == nullptr)
    {
        return 0;
    }
    if (variant->vt == VT_BOOL)
    {
        return variant->boolVal == VARIANT_TRUE ? 1 : 0;
    }
    if (variant->vt == VT_I4 || variant->vt == VT_INT)
    {
        return variant->lVal != 0 ? 1 : 0;
    }
    return 0;
}

static int32_t reach_system_controls_variant_i32(const VARIANT *variant, int32_t *out_value)
{
    if (variant == nullptr || out_value == nullptr)
    {
        return 0;
    }

    if (variant->vt == VT_UI1)
    {
        *out_value = (int32_t)variant->bVal;
        return 1;
    }
    if (variant->vt == VT_I4 || variant->vt == VT_INT)
    {
        *out_value = (int32_t)variant->lVal;
        return 1;
    }
    if (variant->vt == VT_UI4 || variant->vt == VT_UINT)
    {
        *out_value = (int32_t)variant->ulVal;
        return 1;
    }
    return 0;
}

static HRESULT reach_system_controls_connect_wmi(IWbemServices **out_services)
{
    if (out_services == nullptr)
    {
        return E_INVALIDARG;
    }
    *out_services = nullptr;

    ComPtr<IWbemLocator> locator;
    HRESULT hr =
        CoCreateInstance(CLSID_WbemLocator, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&locator));
    if (FAILED(hr))
    {
        return hr;
    }

    BSTR namespace_name = SysAllocString(L"ROOT\\WMI");
    if (namespace_name == nullptr)
    {
        return E_OUTOFMEMORY;
    }

    ComPtr<IWbemServices> services;
    hr = locator->ConnectServer(namespace_name, nullptr, nullptr, nullptr, 0, nullptr, nullptr,
                                &services);
    SysFreeString(namespace_name);
    if (FAILED(hr))
    {
        return hr;
    }

    (void)CoSetProxyBlanket(services.Get(), RPC_C_AUTHN_WINNT, RPC_C_AUTHZ_NONE, nullptr,
                            RPC_C_AUTHN_LEVEL_CALL, RPC_C_IMP_LEVEL_IMPERSONATE, nullptr,
                            EOAC_NONE);

    *out_services = services.Detach();
    return S_OK;
}

static HRESULT reach_system_controls_find_brightness_instance(IWbemServices *services,
                                                              int32_t *out_percent,
                                                              BSTR *out_instance_name)
{
    if (services == nullptr)
    {
        return E_INVALIDARG;
    }
    if (out_percent != nullptr)
    {
        *out_percent = 0;
    }
    if (out_instance_name != nullptr)
    {
        *out_instance_name = nullptr;
    }

    BSTR language = SysAllocString(L"WQL");
    BSTR query =
        SysAllocString(L"SELECT Active, CurrentBrightness, InstanceName FROM WmiMonitorBrightness");
    if (language == nullptr || query == nullptr)
    {
        if (language != nullptr)
            SysFreeString(language);
        if (query != nullptr)
            SysFreeString(query);
        return E_OUTOFMEMORY;
    }

    ComPtr<IEnumWbemClassObject> enumerator;
    HRESULT hr =
        services->ExecQuery(language, query, WBEM_FLAG_FORWARD_ONLY | WBEM_FLAG_RETURN_IMMEDIATELY,
                            nullptr, &enumerator);
    SysFreeString(language);
    SysFreeString(query);
    if (FAILED(hr))
    {
        return hr;
    }

    int32_t found = 0;
    int32_t selected_percent = 0;
    BSTR selected_instance = nullptr;

    while (true)
    {
        ComPtr<IWbemClassObject> object;
        ULONG returned = 0;
        hr = enumerator->Next(WBEM_INFINITE, 1, &object, &returned);
        if (FAILED(hr) || returned == 0)
        {
            break;
        }

        VARIANT active_variant = {};
        VARIANT brightness_variant = {};
        VARIANT instance_variant = {};
        VariantInit(&active_variant);
        VariantInit(&brightness_variant);
        VariantInit(&instance_variant);

        int32_t active = 0;
        int32_t percent = 0;
        HRESULT active_hr = object->Get(L"Active", 0, &active_variant, nullptr, nullptr);
        HRESULT brightness_hr =
            object->Get(L"CurrentBrightness", 0, &brightness_variant, nullptr, nullptr);
        HRESULT instance_hr = object->Get(L"InstanceName", 0, &instance_variant, nullptr, nullptr);
        if (SUCCEEDED(active_hr))
        {
            active = reach_system_controls_variant_bool(&active_variant);
        }
        if (SUCCEEDED(brightness_hr) &&
            reach_system_controls_variant_i32(&brightness_variant, &percent))
        {
            if (percent < 0)
                percent = 0;
            if (percent > 100)
                percent = 100;
            if (!found || active)
            {
                found = 1;
                selected_percent = percent;
                if (selected_instance != nullptr)
                {
                    SysFreeString(selected_instance);
                    selected_instance = nullptr;
                }
                if (SUCCEEDED(instance_hr) && instance_variant.vt == VT_BSTR &&
                    instance_variant.bstrVal != nullptr)
                {
                    selected_instance = SysAllocString(instance_variant.bstrVal);
                }
            }
        }

        VariantClear(&active_variant);
        VariantClear(&brightness_variant);
        VariantClear(&instance_variant);

        if (found && active)
        {
            break;
        }
    }

    if (!found)
    {
        if (selected_instance != nullptr)
        {
            SysFreeString(selected_instance);
        }
        return WBEM_E_NOT_FOUND;
    }

    if (out_percent != nullptr)
    {
        *out_percent = selected_percent;
    }
    if (out_instance_name != nullptr)
    {
        *out_instance_name = selected_instance;
    }
    else if (selected_instance != nullptr)
    {
        SysFreeString(selected_instance);
    }
    return S_OK;
}

static reach_result reach_system_controls_get_brightness_state(void *userdata,
                                                               reach_brightness_state *out_state)
{
    (void)userdata;

    if (out_state == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }

    *out_state = {};

    reach_com_scope com_scope;
    if (com_scope.result != REACH_OK)
    {
        return REACH_ERROR;
    }

    ComPtr<IWbemServices> services;
    HRESULT hr = reach_system_controls_connect_wmi(&services);
    if (FAILED(hr))
    {
        return REACH_ERROR;
    }

    int32_t percent = 0;
    hr = reach_system_controls_find_brightness_instance(services.Get(), &percent, nullptr);
    if (FAILED(hr))
    {
        out_state->available = 0;
        out_state->level = 0.0f;
        return REACH_OK;
    }

    out_state->available = 1;
    out_state->level = (float)percent / 100.0f;
    return REACH_OK;
}

static reach_result reach_system_controls_get_observed_brightness(void *userdata,
                                                                  reach_brightness_state *out_state)
{
    auto *adapter = static_cast<reach_system_controls_adapter *>(userdata);
    if (adapter == nullptr || out_state == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }

    const DWORD percent = adapter->observed_brightness_percent.load();
    *out_state = {};
    if (percent == REACH_BRIGHTNESS_PERCENT_UNKNOWN)
    {
        return REACH_ERROR;
    }
    out_state->available = 1;
    out_state->level = (float)percent / 100.0f;
    return REACH_OK;
}

static reach_result reach_system_controls_set_brightness_level(void *userdata, float level)
{
    auto *adapter = static_cast<reach_system_controls_adapter *>(userdata);
    if (adapter != nullptr)
    {
        adapter->brightness_set_tick.store(GetTickCount64());
    }

    if (level < 0.0f)
    {
        level = 0.0f;
    }
    if (level > 1.0f)
    {
        level = 1.0f;
    }

    reach_com_scope com_scope;
    if (com_scope.result != REACH_OK)
    {
        return REACH_ERROR;
    }

    ComPtr<IWbemServices> services;
    HRESULT hr = reach_system_controls_connect_wmi(&services);
    if (FAILED(hr))
    {
        return REACH_ERROR;
    }

    BSTR instance_name = nullptr;
    hr = reach_system_controls_find_brightness_instance(services.Get(), nullptr, &instance_name);
    if (FAILED(hr) || instance_name == nullptr)
    {
        if (instance_name != nullptr)
        {
            SysFreeString(instance_name);
        }
        return REACH_ERROR;
    }

    BSTR language = SysAllocString(L"WQL");
    BSTR query = SysAllocString(L"SELECT __PATH, InstanceName FROM WmiMonitorBrightnessMethods");
    if (language == nullptr || query == nullptr)
    {
        SysFreeString(instance_name);
        if (language != nullptr)
            SysFreeString(language);
        if (query != nullptr)
            SysFreeString(query);
        return REACH_ERROR;
    }

    ComPtr<IEnumWbemClassObject> enumerator;
    hr = services->ExecQuery(language, query, WBEM_FLAG_FORWARD_ONLY | WBEM_FLAG_RETURN_IMMEDIATELY,
                             nullptr, &enumerator);
    SysFreeString(language);
    SysFreeString(query);
    if (FAILED(hr))
    {
        SysFreeString(instance_name);
        return REACH_ERROR;
    }

    BSTR method_path = nullptr;
    while (true)
    {
        ComPtr<IWbemClassObject> object;
        ULONG returned = 0;
        hr = enumerator->Next(WBEM_INFINITE, 1, &object, &returned);
        if (FAILED(hr) || returned == 0)
        {
            break;
        }

        VARIANT path_variant = {};
        VARIANT instance_variant = {};
        VariantInit(&path_variant);
        VariantInit(&instance_variant);
        HRESULT path_hr = object->Get(L"__PATH", 0, &path_variant, nullptr, nullptr);
        HRESULT instance_hr = object->Get(L"InstanceName", 0, &instance_variant, nullptr, nullptr);
        if (SUCCEEDED(path_hr) && SUCCEEDED(instance_hr) && path_variant.vt == VT_BSTR &&
            instance_variant.vt == VT_BSTR && path_variant.bstrVal != nullptr &&
            instance_variant.bstrVal != nullptr &&
            wcscmp(instance_variant.bstrVal, instance_name) == 0)
        {
            method_path = SysAllocString(path_variant.bstrVal);
            VariantClear(&path_variant);
            VariantClear(&instance_variant);
            break;
        }
        VariantClear(&path_variant);
        VariantClear(&instance_variant);
    }
    SysFreeString(instance_name);

    if (method_path == nullptr)
    {
        return REACH_ERROR;
    }

    BSTR class_name = SysAllocString(L"WmiMonitorBrightnessMethods");
    BSTR method_name = SysAllocString(L"WmiSetBrightness");
    if (class_name == nullptr || method_name == nullptr)
    {
        SysFreeString(method_path);
        if (class_name != nullptr)
            SysFreeString(class_name);
        if (method_name != nullptr)
            SysFreeString(method_name);
        return REACH_ERROR;
    }

    ComPtr<IWbemClassObject> class_object;
    ComPtr<IWbemClassObject> method_definition;
    ComPtr<IWbemClassObject> in_parameters;
    hr = services->GetObject(class_name, 0, nullptr, &class_object, nullptr);
    if (SUCCEEDED(hr))
    {
        hr = class_object->GetMethod(method_name, 0, &method_definition, nullptr);
    }
    if (SUCCEEDED(hr))
    {
        hr = method_definition->SpawnInstance(0, &in_parameters);
    }
    if (SUCCEEDED(hr))
    {
        VARIANT timeout = {};
        VARIANT brightness = {};
        VariantInit(&timeout);
        VariantInit(&brightness);
        timeout.vt = VT_I4;
        timeout.lVal = 1;
        brightness.vt = VT_UI1;
        brightness.bVal = (BYTE)(level * 100.0f + 0.5f);
        hr = in_parameters->Put(L"Timeout", 0, &timeout, 0);
        if (SUCCEEDED(hr))
        {
            hr = in_parameters->Put(L"Brightness", 0, &brightness, 0);
        }
        VariantClear(&timeout);
        VariantClear(&brightness);
    }
    if (SUCCEEDED(hr))
    {
        hr = services->ExecMethod(method_path, method_name, 0, nullptr, in_parameters.Get(),
                                  nullptr, nullptr);
    }
    if (adapter != nullptr)
    {
        adapter->brightness_set_tick.store(GetTickCount64());
    }

    SysFreeString(method_path);
    SysFreeString(class_name);
    SysFreeString(method_name);
    return SUCCEEDED(hr) ? REACH_OK : REACH_ERROR;
}

static INPUT reach_system_controls_key_input(WORD virtual_key, DWORD flags)
{
    INPUT input = {};
    input.type = INPUT_KEYBOARD;
    input.ki.wVk = virtual_key;
    input.ki.dwFlags = flags;
    return input;
}

static reach_result reach_system_controls_open_project_menu(void *userdata)
{
    (void)userdata;

    // WORKAROUND: Windows has no API for the Project flyout, so Win+P is injected.

    INPUT inputs[] = {
        reach_system_controls_key_input(VK_LWIN, 0),
        reach_system_controls_key_input(0x50, 0),
        reach_system_controls_key_input(0x50, KEYEVENTF_KEYUP),
        reach_system_controls_key_input(VK_LWIN, KEYEVENTF_KEYUP),
    };

    UINT sent = SendInput((UINT)(sizeof(inputs) / sizeof(inputs[0])), inputs, sizeof(INPUT));
    return sent == (sizeof(inputs) / sizeof(inputs[0])) ? REACH_OK : REACH_ERROR;
}

static reach_result reach_system_controls_start_watching(
    void *userdata, reach_system_controls_change_callback_any_thread callback, void *callback_user)
{
    reach_system_controls_adapter *adapter = static_cast<reach_system_controls_adapter *>(userdata);
    if (adapter == nullptr || callback == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }

    if (adapter->callbacks == nullptr)
    {
        return REACH_ERROR;
    }
    if (reach_callback_gate_is_open(*adapter->callbacks))
    {
        return REACH_OK;
    }

    reach_callback_gate_open(*adapter->callbacks, callback, callback_user);

    adapter->power_subscription.Callback = reach_system_controls_power_notification;
    adapter->power_subscription.Context = adapter;
    bool power_watching = false;
    for (size_t index = 0; index < ARRAYSIZE(REACH_CONTROL_POWER_SETTINGS); ++index)
    {
        const DWORD result = PowerSettingRegisterNotification(
            REACH_CONTROL_POWER_SETTINGS[index], DEVICE_NOTIFY_CALLBACK,
            &adapter->power_subscription, &adapter->power_notifications[index]);
        power_watching |= result == ERROR_SUCCESS;
    }

    DWORD negotiated_version = 0;
    DWORD wlan_result = WlanOpenHandle(2, nullptr, &negotiated_version, &adapter->wlan);
    if (wlan_result == ERROR_SUCCESS && adapter->wlan != nullptr)
    {
        DWORD previous_sources = 0;
        wlan_result = WlanRegisterNotification(
            adapter->wlan, WLAN_NOTIFICATION_SOURCE_ACM | WLAN_NOTIFICATION_SOURCE_MSM, FALSE,
            reach_system_controls_wlan_notification, adapter, nullptr, &previous_sources);
        if (wlan_result != ERROR_SUCCESS)
        {
            WlanCloseHandle(adapter->wlan, nullptr);
            adapter->wlan = nullptr;
        }
    }

    auto addr_state = std::shared_ptr<reach_system_controls_addr_state>(
        new (std::nothrow) reach_system_controls_addr_state());
    if (addr_state != nullptr)
    {
        addr_state->callbacks = adapter->callbacks;
        addr_state->event = CreateEventW(nullptr, TRUE, FALSE, nullptr);
        addr_state->stop = CreateEventW(nullptr, TRUE, FALSE, nullptr);
        if (addr_state->event != nullptr && addr_state->stop != nullptr)
        {
            auto *thread_state =
                new (std::nothrow) std::shared_ptr<reach_system_controls_addr_state>(addr_state);
            if (thread_state != nullptr)
            {
                adapter->addr_state = addr_state;
                adapter->addr_change_thread = CreateThread(
                    nullptr, 0, reach_system_controls_addr_change_thread, thread_state, 0, nullptr);
                if (adapter->addr_change_thread == nullptr)
                {
                    delete thread_state;
                    adapter->addr_state.reset();
                }
            }
        }
    }

    if (adapter->wlan == nullptr && adapter->addr_change_thread == nullptr &&
        adapter->bluetooth_thread == nullptr && !power_watching)
    {
        adapter->addr_state.reset();
        reach_callback_gate_close(*adapter->callbacks);
        return REACH_ERROR;
    }

    return REACH_OK;
}

static void reach_system_controls_stop_watching(void *userdata)
{
    reach_system_controls_adapter *adapter = static_cast<reach_system_controls_adapter *>(userdata);
    if (adapter == nullptr)
    {
        return;
    }

    for (HPOWERNOTIFY &notification : adapter->power_notifications)
    {
        if (notification != nullptr)
        {
            (void)PowerSettingUnregisterNotification(notification);
            notification = nullptr;
        }
    }
    adapter->energy_saver_status.store(REACH_ENERGY_SAVER_STATUS_UNKNOWN,
                                       std::memory_order_relaxed);
    adapter->observed_brightness_percent.store(REACH_BRIGHTNESS_PERCENT_UNKNOWN);
    if (adapter->callbacks != nullptr)
    {
        reach_callback_gate_close(*adapter->callbacks);
    }
    reach_system_controls_stop_bluetooth_worker(adapter);

    std::shared_ptr<reach_system_controls_addr_state> addr_state = std::move(adapter->addr_state);
    if (addr_state != nullptr && addr_state->stop != nullptr)
    {
        SetEvent(addr_state->stop);
    }
    if (adapter->addr_change_thread != nullptr)
    {
        WaitForSingleObject(adapter->addr_change_thread, 2000);
        CloseHandle(adapter->addr_change_thread);
        adapter->addr_change_thread = nullptr;
    }
    if (adapter->wlan != nullptr)
    {
        (void)WlanRegisterNotification(adapter->wlan, WLAN_NOTIFICATION_SOURCE_NONE, FALSE, nullptr,
                                       nullptr, nullptr, nullptr);
        WlanCloseHandle(adapter->wlan, nullptr);
        adapter->wlan = nullptr;
    }
}

static void reach_system_controls_destroy(void *userdata)
{
    reach_system_controls_adapter *adapter = static_cast<reach_system_controls_adapter *>(userdata);
    reach_system_controls_stop_watching(adapter);
    delete adapter;
}

extern "C" reach_result reach_windows_create_system_controls(reach_system_controls_port *out_port)
{
    if (out_port == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }

    *out_port = {};

    reach_system_controls_adapter *adapter = new (std::nothrow) reach_system_controls_adapter();
    if (adapter == nullptr)
    {
        return REACH_ERROR;
    }
    adapter->callbacks =
        std::shared_ptr<reach_callback_gate<reach_system_controls_change_callback_any_thread>>(new (
            std::nothrow) reach_callback_gate<reach_system_controls_change_callback_any_thread>());
    if (adapter->callbacks == nullptr)
    {
        delete adapter;
        return REACH_ERROR;
    }
    if (reach_system_controls_start_bluetooth_worker(adapter) != REACH_OK)
    {
        reach_system_controls_stop_bluetooth_worker(adapter);
    }

    out_port->userdata = adapter;
    out_port->get_network_state = reach_system_controls_get_network_state;
    out_port->get_bluetooth_state = reach_system_controls_get_bluetooth_state;
    out_port->set_bluetooth_enabled = reach_system_controls_set_bluetooth_enabled;
    out_port->request_bluetooth_enabled = reach_system_controls_request_bluetooth_enabled;
    out_port->get_power_state = reach_system_controls_get_power_state;
    out_port->set_battery_saver_enabled = reach_system_controls_set_battery_saver_enabled;
    out_port->get_brightness_state = reach_system_controls_get_brightness_state;
    out_port->set_brightness_level = reach_system_controls_set_brightness_level;
    out_port->get_observed_brightness_any_thread = reach_system_controls_get_observed_brightness;
    out_port->open_project_menu = reach_system_controls_open_project_menu;
    out_port->set_theme_modes = reach_system_controls_set_theme_modes;
    out_port->start_watching = reach_system_controls_start_watching;
    out_port->stop_watching = reach_system_controls_stop_watching;
    out_port->destroy = reach_system_controls_destroy;
    return REACH_OK;
}
