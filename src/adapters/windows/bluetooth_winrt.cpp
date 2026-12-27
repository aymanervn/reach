#include "reach/adapters/windows/system_adapters.h"
#include "callback_gate_win32.h"

#include "reach/ports/bluetooth.h"

#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0A00
#endif

#include <windows.h>
#include <winrt/base.h>
#include <winrt/Windows.Devices.Enumeration.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Foundation.Collections.h>

#include <chrono>
#include <condition_variable>
#include <memory>
#include <mutex>
#include <new>
#include <vector>

namespace enumeration = winrt::Windows::Devices::Enumeration;

#define REACH_BLUETOOTH_CLASSIC_PROTOCOL L"{e0cbf06c-cd8b-4647-bb8a-263b43f0f974}"
#define REACH_BLUETOOTH_LE_PROTOCOL L"{bb7bb05e-5972-42b5-94fc-76eaa7084d49}"

static constexpr std::chrono::milliseconds REACH_BLUETOOTH_PAIRED_READY_WAIT{250};
static constexpr ULONGLONG REACH_BLUETOOTH_PAIRED_RESTART_MILLISECONDS = 5000;

enum reach_bluetooth_source
{
    REACH_BLUETOOTH_SOURCE_PAIRED = 0,
    REACH_BLUETOOTH_SOURCE_SCAN
};

struct reach_bluetooth_entry
{
    reach_bluetooth_source source;
    reach_bluetooth_device device;
    enumeration::DeviceInformation information;
};

struct reach_bluetooth_event_gate
{
    std::mutex mutex;
    std::condition_variable cv;
    int32_t active = 0;
    int32_t closed = 0;
};

class reach_bluetooth_event_pass
{
  public:
    explicit reach_bluetooth_event_pass(reach_bluetooth_event_gate &gate) : gate_(gate)
    {
        std::lock_guard<std::mutex> lock(gate_.mutex);
        entered_ = !gate_.closed;
        if (entered_)
        {
            ++gate_.active;
        }
    }

    ~reach_bluetooth_event_pass()
    {
        if (!entered_)
        {
            return;
        }
        std::lock_guard<std::mutex> lock(gate_.mutex);
        if (--gate_.active == 0)
        {
            gate_.cv.notify_all();
        }
    }

    reach_bluetooth_event_pass(const reach_bluetooth_event_pass &) = delete;
    reach_bluetooth_event_pass &operator=(const reach_bluetooth_event_pass &) = delete;

    bool entered() const
    {
        return entered_;
    }

  private:
    reach_bluetooth_event_gate &gate_;
    bool entered_ = false;
};

struct reach_bluetooth_watcher_pair
{
    enumeration::DeviceWatcher classic{nullptr};
    enumeration::DeviceWatcher le{nullptr};
    winrt::event_token classic_tokens[4] = {};
    winrt::event_token le_tokens[4] = {};
};

struct reach_bluetooth_adapter
{
    std::mutex mutex;
    std::condition_variable paired_ready;
    std::vector<reach_bluetooth_entry> entries;
    std::mutex watcher_mutex;
    reach_bluetooth_watcher_pair scan_watchers;
    reach_bluetooth_watcher_pair paired_watchers;
    enumeration::DeviceInformationCustomPairing pairing;
    winrt::event_token pairing_token;
    winrt::Windows::Foundation::IAsyncOperation<enumeration::DevicePairingResult> pair_operation;
    std::shared_ptr<reach_bluetooth_event_gate> event_gate;
    enumeration::DevicePairingRequestedEventArgs pairing_args;
    winrt::Windows::Foundation::Deferral pairing_deferral;
    reach_bluetooth_pairing_request pairing_request;
    uint16_t completed_device_id[REACH_BLUETOOTH_DEVICE_ID_CAPACITY];
    reach_bluetooth_pair_result completed_result;
    int32_t scanning;
    int32_t watching;
    int32_t paired_enumerations_pending;
    ULONGLONG paired_started_at;
    reach_callback_gate<reach_bluetooth_change_callback_any_thread> callbacks;

    reach_bluetooth_adapter()
        : pairing(nullptr), pair_operation(nullptr), pairing_args(nullptr),
          pairing_deferral(nullptr), pairing_request{}, completed_device_id{},
          completed_result(REACH_BLUETOOTH_PAIR_RESULT_NONE), scanning(0), watching(0),
          paired_enumerations_pending(0), paired_started_at(0)
    {
    }
};

static void reach_bluetooth_notify(reach_bluetooth_adapter *adapter, uint32_t flags)
{
    if (adapter != nullptr && flags != 0)
    {
        reach_callback_gate_call(adapter->callbacks, flags);
    }
}

static void reach_bluetooth_copy_hstring(uint16_t *destination, size_t capacity,
                                         winrt::hstring const &value)
{
    reach_copy_utf16(destination, capacity, reinterpret_cast<const uint16_t *>(value.c_str()));
}

static int32_t reach_bluetooth_property_flag(enumeration::DeviceInformation const &information,
                                             winrt::hstring const &key)
{
    auto properties = information.Properties();
    if (!properties.HasKey(key))
    {
        return 0;
    }
    auto value = properties.Lookup(key);
    if (value == nullptr)
    {
        return 0;
    }
    try
    {
        return winrt::unbox_value<bool>(value) ? 1 : 0;
    }
    catch (winrt::hresult_error const &)
    {
        return 0;
    }
}

static reach_bluetooth_device_kind reach_bluetooth_kind_from_category(winrt::hstring const &value)
{
    const wchar_t *text = value.c_str();
    if (wcsncmp(text, L"Audio", 5) == 0)
    {
        return REACH_BLUETOOTH_DEVICE_AUDIO;
    }
    if (wcsncmp(text, L"Input.Keyboard", 14) == 0)
    {
        return REACH_BLUETOOTH_DEVICE_KEYBOARD;
    }
    if (wcsncmp(text, L"Input.Mouse", 11) == 0 || wcsncmp(text, L"Input.Pointing", 14) == 0)
    {
        return REACH_BLUETOOTH_DEVICE_MOUSE;
    }
    if (wcsncmp(text, L"Phone", 5) == 0)
    {
        return REACH_BLUETOOTH_DEVICE_PHONE;
    }
    if (wcsncmp(text, L"Computer", 8) == 0)
    {
        return REACH_BLUETOOTH_DEVICE_COMPUTER;
    }
    if (wcsncmp(text, L"Wearable", 8) == 0)
    {
        return REACH_BLUETOOTH_DEVICE_WEARABLE;
    }
    if (wcsncmp(text, L"Printer", 7) == 0 || wcsncmp(text, L"Imaging", 7) == 0)
    {
        return REACH_BLUETOOTH_DEVICE_PRINTER;
    }
    return REACH_BLUETOOTH_DEVICE_UNKNOWN;
}

static void reach_bluetooth_read_icon(enumeration::DeviceInformation const &information,
                                      uint16_t *out_path)
{
    out_path[0] = 0;
    auto properties = information.Properties();
    winrt::hstring key = L"System.Devices.Icon";
    if (!properties.HasKey(key))
    {
        return;
    }
    auto value = properties.Lookup(key);
    if (value == nullptr)
    {
        return;
    }
    try
    {
        winrt::hstring icon = winrt::unbox_value<winrt::hstring>(value);
        wchar_t expanded[REACH_BLUETOOTH_ICON_PATH_CAPACITY] = {};
        DWORD written =
            ExpandEnvironmentStringsW(icon.c_str(), expanded, REACH_BLUETOOTH_ICON_PATH_CAPACITY);
        const wchar_t *source =
            written > 0 && written <= REACH_BLUETOOTH_ICON_PATH_CAPACITY ? expanded : icon.c_str();
        reach_copy_utf16(out_path, REACH_BLUETOOTH_ICON_PATH_CAPACITY,
                         reinterpret_cast<const uint16_t *>(source));
    }
    catch (winrt::hresult_error const &)
    {
        out_path[0] = 0;
    }
}

static reach_bluetooth_device_kind
reach_bluetooth_read_kind(enumeration::DeviceInformation const &information)
{
    auto properties = information.Properties();
    winrt::hstring key = L"System.Devices.Aep.Category";
    if (!properties.HasKey(key))
    {
        return REACH_BLUETOOTH_DEVICE_UNKNOWN;
    }
    auto value = properties.Lookup(key);
    if (value == nullptr)
    {
        return REACH_BLUETOOTH_DEVICE_UNKNOWN;
    }
    try
    {
        auto categories = winrt::unbox_value<winrt::com_array<winrt::hstring>>(value);
        for (auto const &category : categories)
        {
            reach_bluetooth_device_kind kind = reach_bluetooth_kind_from_category(category);
            if (kind != REACH_BLUETOOTH_DEVICE_UNKNOWN)
            {
                return kind;
            }
        }
    }
    catch (winrt::hresult_error const &)
    {
    }
    return REACH_BLUETOOTH_DEVICE_UNKNOWN;
}

static void reach_bluetooth_read_container(enumeration::DeviceInformation const &information,
                                           uint8_t *out_container)
{
    try
    {
        auto value = information.Properties().TryLookup(L"System.Devices.Aep.ContainerId");
        if (value != nullptr)
        {
            const winrt::guid container = winrt::unbox_value<winrt::guid>(value);
            static_assert(sizeof(container) == REACH_BLUETOOTH_CONTAINER_SIZE);
            memcpy(out_container, &container, sizeof(container));
        }
    }
    catch (winrt::hresult_error const &)
    {
    }
}

static void reach_bluetooth_fill_device(reach_bluetooth_device *device,
                                        enumeration::DeviceInformation const &information)
{
    *device = {};
    reach_bluetooth_copy_hstring(device->id, REACH_BLUETOOTH_DEVICE_ID_CAPACITY, information.Id());
    reach_bluetooth_copy_hstring(device->name, REACH_BLUETOOTH_NAME_CAPACITY, information.Name());
    reach_bluetooth_read_icon(information, device->icon_path);
    reach_bluetooth_read_container(information, device->container);
    device->kind = reach_bluetooth_read_kind(information);
    device->connected = reach_bluetooth_property_flag(
        information, winrt::hstring(L"System.Devices.Aep.IsConnected"));
    try
    {
        device->paired = information.Pairing().IsPaired() ? 1 : 0;
        device->can_pair = information.Pairing().CanPair() ? 1 : 0;
    }
    catch (winrt::hresult_error const &)
    {
        device->paired = 0;
        device->can_pair = 0;
    }
}

static void reach_bluetooth_store(reach_bluetooth_adapter *adapter, reach_bluetooth_source source,
                                  enumeration::DeviceInformation const &information)
{
    reach_bluetooth_device device = {};
    reach_bluetooth_fill_device(&device, information);
    if (device.id[0] == 0 || device.name[0] == 0)
    {
        return;
    }

    std::lock_guard<std::mutex> lock(adapter->mutex);
    size_t source_count = 0;
    for (size_t index = 0; index < adapter->entries.size(); ++index)
    {
        if (adapter->entries[index].source != source)
        {
            continue;
        }
        ++source_count;
        if (!reach_bluetooth_device_id_equal(adapter->entries[index].device.id, device.id))
        {
            continue;
        }
        adapter->entries[index].device = device;
        adapter->entries[index].information = information;
        return;
    }
    if (source_count >= REACH_BLUETOOTH_MAX_DEVICES)
    {
        return;
    }
    reach_bluetooth_entry entry = {source, device, information};
    adapter->entries.push_back(entry);
}

static void reach_bluetooth_update(reach_bluetooth_adapter *adapter, reach_bluetooth_source source,
                                   enumeration::DeviceInformationUpdate const &update)
{
    winrt::hstring id = update.Id();
    std::lock_guard<std::mutex> lock(adapter->mutex);
    for (size_t index = 0; index < adapter->entries.size(); ++index)
    {
        uint16_t candidate[REACH_BLUETOOTH_DEVICE_ID_CAPACITY] = {};
        reach_bluetooth_copy_hstring(candidate, REACH_BLUETOOTH_DEVICE_ID_CAPACITY, id);
        if (adapter->entries[index].source != source ||
            !reach_bluetooth_device_id_equal(adapter->entries[index].device.id, candidate))
        {
            continue;
        }
        try
        {
            adapter->entries[index].information.Update(update);
            reach_bluetooth_fill_device(&adapter->entries[index].device,
                                        adapter->entries[index].information);
        }
        catch (winrt::hresult_error const &)
        {
        }
        return;
    }
}

static void reach_bluetooth_remove(reach_bluetooth_adapter *adapter, reach_bluetooth_source source,
                                   enumeration::DeviceInformationUpdate const &update)
{
    uint16_t candidate[REACH_BLUETOOTH_DEVICE_ID_CAPACITY] = {};
    reach_bluetooth_copy_hstring(candidate, REACH_BLUETOOTH_DEVICE_ID_CAPACITY, update.Id());

    std::lock_guard<std::mutex> lock(adapter->mutex);
    for (size_t index = 0; index < adapter->entries.size(); ++index)
    {
        if (adapter->entries[index].source != source ||
            !reach_bluetooth_device_id_equal(adapter->entries[index].device.id, candidate))
        {
            continue;
        }
        adapter->entries.erase(adapter->entries.begin() + (long long)index);
        return;
    }
}

static enumeration::DeviceWatcher reach_bluetooth_create_watcher(const wchar_t *protocol,
                                                                 reach_bluetooth_source source)
{
    winrt::hstring selector =
        winrt::hstring(L"System.Devices.Aep.ProtocolId:=\"") + protocol + L"\"";
    if (source == REACH_BLUETOOTH_SOURCE_PAIRED)
    {
        selector =
            selector +
            L" AND (System.Devices.Aep.IsPaired:=System.StructuredQueryType.Boolean#True OR "
            L"System.Devices.Aep.Bluetooth.IssueInquiry:=System.StructuredQueryType.Boolean#False)";
    }

    auto properties = winrt::single_threaded_vector<winrt::hstring>(
        {L"System.Devices.Aep.IsConnected", L"System.Devices.Aep.IsPaired",
         L"System.Devices.Aep.CanPair", L"System.Devices.Aep.Category",
         L"System.Devices.Aep.ContainerId", L"System.Devices.Icon"});

    return enumeration::DeviceInformation::CreateWatcher(
        selector, properties, enumeration::DeviceInformationKind::AssociationEndpoint);
}

static void reach_bluetooth_enumeration_completed(reach_bluetooth_adapter *adapter,
                                                  reach_bluetooth_source source)
{
    if (source == REACH_BLUETOOTH_SOURCE_SCAN)
    {
        reach_bluetooth_notify(adapter, REACH_BLUETOOTH_CHANGE_SCAN_COMPLETE |
                                            REACH_BLUETOOTH_CHANGE_DEVICES);
        return;
    }
    {
        std::lock_guard<std::mutex> lock(adapter->mutex);
        if (adapter->paired_enumerations_pending > 0)
        {
            --adapter->paired_enumerations_pending;
        }
    }
    adapter->paired_ready.notify_all();
    reach_bluetooth_notify(adapter, REACH_BLUETOOTH_CHANGE_DEVICES);
}

static void reach_bluetooth_attach_watcher(reach_bluetooth_adapter *adapter,
                                           enumeration::DeviceWatcher const &watcher,
                                           winrt::event_token *tokens,
                                           reach_bluetooth_source source)
{
    std::shared_ptr<reach_bluetooth_event_gate> gate = adapter->event_gate;
    tokens[0] = watcher.Added(
        [adapter, gate, source](enumeration::DeviceWatcher const &,
                                enumeration::DeviceInformation const &information)
        {
            reach_bluetooth_event_pass pass(*gate);
            if (!pass.entered())
            {
                return;
            }
            reach_bluetooth_store(adapter, source, information);
            reach_bluetooth_notify(adapter, REACH_BLUETOOTH_CHANGE_DEVICES);
        });
    tokens[1] = watcher.Updated(
        [adapter, gate, source](enumeration::DeviceWatcher const &,
                                enumeration::DeviceInformationUpdate const &update)
        {
            reach_bluetooth_event_pass pass(*gate);
            if (!pass.entered())
            {
                return;
            }
            reach_bluetooth_update(adapter, source, update);
            reach_bluetooth_notify(adapter, REACH_BLUETOOTH_CHANGE_DEVICES);
        });
    tokens[2] = watcher.Removed(
        [adapter, gate, source](enumeration::DeviceWatcher const &,
                                enumeration::DeviceInformationUpdate const &update)
        {
            reach_bluetooth_event_pass pass(*gate);
            if (!pass.entered())
            {
                return;
            }
            reach_bluetooth_remove(adapter, source, update);
            reach_bluetooth_notify(adapter, REACH_BLUETOOTH_CHANGE_DEVICES);
        });
    tokens[3] = watcher.EnumerationCompleted(
        [adapter, gate, source](enumeration::DeviceWatcher const &,
                                winrt::Windows::Foundation::IInspectable const &)
        {
            reach_bluetooth_event_pass pass(*gate);
            if (!pass.entered())
            {
                return;
            }
            reach_bluetooth_enumeration_completed(adapter, source);
        });
}

static void reach_bluetooth_stop_watcher(enumeration::DeviceWatcher &watcher,
                                         winrt::event_token *tokens)
{
    if (watcher == nullptr)
    {
        return;
    }
    try
    {
        watcher.Stop();
    }
    catch (winrt::hresult_error const &)
    {
    }
    watcher.Added(tokens[0]);
    watcher.Updated(tokens[1]);
    watcher.Removed(tokens[2]);
    watcher.EnumerationCompleted(tokens[3]);
    watcher = nullptr;
}

static void reach_bluetooth_stop_watchers(reach_bluetooth_watcher_pair &watchers)
{
    reach_bluetooth_stop_watcher(watchers.classic, watchers.classic_tokens);
    reach_bluetooth_stop_watcher(watchers.le, watchers.le_tokens);
}

static reach_result reach_bluetooth_start_watchers(reach_bluetooth_adapter *adapter,
                                                   reach_bluetooth_watcher_pair &watchers,
                                                   reach_bluetooth_source source)
{
    try
    {
        watchers.classic = reach_bluetooth_create_watcher(REACH_BLUETOOTH_CLASSIC_PROTOCOL, source);
        watchers.le = reach_bluetooth_create_watcher(REACH_BLUETOOTH_LE_PROTOCOL, source);
        reach_bluetooth_attach_watcher(adapter, watchers.classic, watchers.classic_tokens, source);
        reach_bluetooth_attach_watcher(adapter, watchers.le, watchers.le_tokens, source);
        watchers.classic.Start();
        watchers.le.Start();
        return REACH_OK;
    }
    catch (winrt::hresult_error const &)
    {
        reach_bluetooth_stop_watchers(watchers);
        return REACH_ERROR;
    }
}

static bool reach_bluetooth_watcher_running(enumeration::DeviceWatcher const &watcher)
{
    if (watcher == nullptr)
    {
        return false;
    }
    try
    {
        enumeration::DeviceWatcherStatus status = watcher.Status();
        return status == enumeration::DeviceWatcherStatus::Started ||
               status == enumeration::DeviceWatcherStatus::EnumerationCompleted;
    }
    catch (winrt::hresult_error const &)
    {
        return false;
    }
}

static bool reach_bluetooth_ensure_paired_watchers(reach_bluetooth_adapter *adapter)
{
    {
        std::lock_guard<std::mutex> watcher_lock(adapter->watcher_mutex);
        if (!adapter->watching)
        {
            return false;
        }
        if (reach_bluetooth_watcher_running(adapter->paired_watchers.classic) &&
            reach_bluetooth_watcher_running(adapter->paired_watchers.le))
        {
            return true;
        }
        const ULONGLONG now = GetTickCount64();
        if (adapter->paired_started_at != 0 &&
            now - adapter->paired_started_at < REACH_BLUETOOTH_PAIRED_RESTART_MILLISECONDS)
        {
            return adapter->paired_watchers.classic != nullptr;
        }
        adapter->paired_started_at = now;
        reach_bluetooth_stop_watchers(adapter->paired_watchers);
        {
            std::lock_guard<std::mutex> lock(adapter->mutex);
            for (size_t index = adapter->entries.size(); index > 0; --index)
            {
                if (adapter->entries[index - 1].source == REACH_BLUETOOTH_SOURCE_PAIRED)
                {
                    adapter->entries.erase(adapter->entries.begin() + (long long)(index - 1));
                }
            }
            adapter->paired_enumerations_pending = 2;
        }
        if (reach_bluetooth_start_watchers(adapter, adapter->paired_watchers,
                                           REACH_BLUETOOTH_SOURCE_PAIRED) != REACH_OK)
        {
            return false;
        }
    }
    std::unique_lock<std::mutex> lock(adapter->mutex);
    (void)adapter->paired_ready.wait_for(lock, REACH_BLUETOOTH_PAIRED_READY_WAIT, [adapter]()
                                         { return adapter->paired_enumerations_pending == 0; });
    return true;
}

static void reach_bluetooth_thread_attach(void *)
{
    try
    {
        winrt::init_apartment(winrt::apartment_type::multi_threaded);
    }
    catch (winrt::hresult_error const &)
    {
    }
}

static void reach_bluetooth_thread_detach(void *)
{
    winrt::uninit_apartment();
}

static reach_result reach_bluetooth_set_scan_enabled(void *userdata, int32_t enabled)
{
    reach_bluetooth_adapter *adapter = static_cast<reach_bluetooth_adapter *>(userdata);
    if (adapter == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }

    std::lock_guard<std::mutex> lock(adapter->watcher_mutex);
    if (!enabled)
    {
        reach_bluetooth_stop_watchers(adapter->scan_watchers);
        adapter->scanning = 0;
        return REACH_OK;
    }
    if (adapter->scan_watchers.classic != nullptr)
    {
        return REACH_OK;
    }
    reach_result result = reach_bluetooth_start_watchers(adapter, adapter->scan_watchers,
                                                         REACH_BLUETOOTH_SOURCE_SCAN);
    adapter->scanning = result == REACH_OK ? 1 : 0;
    return result;
}

static reach_result reach_bluetooth_read_devices(void *userdata,
                                                 reach_bluetooth_device_list *out_devices)
{
    reach_bluetooth_adapter *adapter = static_cast<reach_bluetooth_adapter *>(userdata);
    if (adapter == nullptr || out_devices == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }

    *out_devices = {};
    const bool paired_tracked = reach_bluetooth_ensure_paired_watchers(adapter);
    bool scan_flags_stale = false;
    {
        std::lock_guard<std::mutex> lock(adapter->watcher_mutex);
        scan_flags_stale = paired_tracked && adapter->scan_watchers.classic == nullptr;
    }
    {
        std::lock_guard<std::mutex> lock(adapter->mutex);
        for (reach_bluetooth_source source :
             {REACH_BLUETOOTH_SOURCE_PAIRED, REACH_BLUETOOTH_SOURCE_SCAN})
        {
            for (size_t index = 0; index < adapter->entries.size() &&
                                   out_devices->count < REACH_BLUETOOTH_MAX_DEVICES;
                 ++index)
            {
                if (adapter->entries[index].source != source)
                {
                    continue;
                }
                reach_bluetooth_device &device = out_devices->devices[out_devices->count++];
                device = adapter->entries[index].device;
                if (source == REACH_BLUETOOTH_SOURCE_SCAN && scan_flags_stale)
                {
                    device.paired = 0;
                    device.connected = 0;
                }
            }
        }
    }
    reach_bluetooth_device_list_normalize(out_devices);
    return REACH_OK;
}

static reach_result reach_bluetooth_read_pairing_request(void *userdata,
                                                         reach_bluetooth_pairing_request *out)
{
    reach_bluetooth_adapter *adapter = static_cast<reach_bluetooth_adapter *>(userdata);
    if (adapter == nullptr || out == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }
    std::lock_guard<std::mutex> lock(adapter->mutex);
    *out = adapter->pairing_request;
    return REACH_OK;
}

static void
reach_bluetooth_on_pairing_requested(reach_bluetooth_adapter *adapter,
                                     enumeration::DevicePairingRequestedEventArgs const &args)
{
    if (args.PairingKind() == enumeration::DevicePairingKinds::ConfirmOnly)
    {
        args.Accept();
        return;
    }
    if (args.PairingKind() != enumeration::DevicePairingKinds::ConfirmPinMatch)
    {
        return;
    }

    {
        std::lock_guard<std::mutex> lock(adapter->mutex);
        adapter->pairing_args = args;
        adapter->pairing_deferral = args.GetDeferral();
        adapter->pairing_request = {};
        adapter->pairing_request.active = 1;
        adapter->pairing_request.needs_confirmation = 1;
        reach_bluetooth_copy_hstring(adapter->pairing_request.device_id,
                                     REACH_BLUETOOTH_DEVICE_ID_CAPACITY,
                                     args.DeviceInformation().Id());
        reach_bluetooth_copy_hstring(adapter->pairing_request.pin, REACH_BLUETOOTH_PIN_CAPACITY,
                                     args.Pin());
    }
    reach_bluetooth_notify(adapter, REACH_BLUETOOTH_CHANGE_PAIRING);
}

static reach_bluetooth_pair_result
reach_bluetooth_result_from_status(enumeration::DevicePairingResultStatus status)
{
    switch (status)
    {
    case enumeration::DevicePairingResultStatus::Paired:
    case enumeration::DevicePairingResultStatus::AlreadyPaired:
        return REACH_BLUETOOTH_PAIR_RESULT_SUCCEEDED;
    case enumeration::DevicePairingResultStatus::RejectedByHandler:
    case enumeration::DevicePairingResultStatus::PairingCanceled:
        return REACH_BLUETOOTH_PAIR_RESULT_REJECTED;
    case enumeration::DevicePairingResultStatus::ConnectionRejected:
    case enumeration::DevicePairingResultStatus::Failed:
        return REACH_BLUETOOTH_PAIR_RESULT_FAILED;
    default:
        return REACH_BLUETOOTH_PAIR_RESULT_FAILED;
    }
}

static reach_result reach_bluetooth_pair(void *userdata, const uint16_t *device_id)
{
    reach_bluetooth_adapter *adapter = static_cast<reach_bluetooth_adapter *>(userdata);
    if (adapter == nullptr || device_id == nullptr || device_id[0] == 0)
    {
        return REACH_INVALID_ARGUMENT;
    }

    enumeration::DeviceInformation information(nullptr);
    {
        std::lock_guard<std::mutex> lock(adapter->mutex);
        for (size_t index = 0; index < adapter->entries.size(); ++index)
        {
            if (reach_bluetooth_device_id_equal(adapter->entries[index].device.id, device_id))
            {
                information = adapter->entries[index].information;
                break;
            }
        }
    }
    if (information == nullptr)
    {
        return REACH_ERROR;
    }

    try
    {
        if (adapter->pairing != nullptr && adapter->pairing_token.value != 0)
        {
            adapter->pairing.PairingRequested(adapter->pairing_token);
            adapter->pairing_token = {};
        }
        adapter->pairing = information.Pairing().Custom();
        adapter->pairing_token = adapter->pairing.PairingRequested(
            [adapter](enumeration::DeviceInformationCustomPairing const &,
                      enumeration::DevicePairingRequestedEventArgs const &args)
            { reach_bluetooth_on_pairing_requested(adapter, args); });

        uint16_t requested_id[REACH_BLUETOOTH_DEVICE_ID_CAPACITY] = {};
        reach_copy_utf16(requested_id, REACH_BLUETOOTH_DEVICE_ID_CAPACITY, device_id);

        if (adapter->pair_operation != nullptr)
        {
            try
            {
                adapter->pair_operation.Cancel();
            }
            catch (winrt::hresult_error const &)
            {
            }
            adapter->pair_operation = nullptr;
        }
        auto operation =
            adapter->pairing.PairAsync(enumeration::DevicePairingKinds::ConfirmOnly |
                                           enumeration::DevicePairingKinds::ConfirmPinMatch,
                                       enumeration::DevicePairingProtectionLevel::Default);
        adapter->pair_operation = operation;
        std::shared_ptr<reach_bluetooth_event_gate> gate = adapter->event_gate;
        operation.Completed(
            [adapter, gate, requested_id](
                winrt::Windows::Foundation::IAsyncOperation<enumeration::DevicePairingResult> const
                    &async,
                winrt::Windows::Foundation::AsyncStatus)
            {
                if (gate == nullptr)
                {
                    return;
                }
                reach_bluetooth_event_pass pass(*gate);
                if (!pass.entered())
                {
                    return;
                }
                reach_bluetooth_pair_result result = REACH_BLUETOOTH_PAIR_RESULT_FAILED;
                try
                {
                    result = reach_bluetooth_result_from_status(async.GetResults().Status());
                }
                catch (winrt::hresult_error const &)
                {
                }
                {
                    std::lock_guard<std::mutex> lock(adapter->mutex);
                    reach_copy_utf16(adapter->completed_device_id,
                                     REACH_BLUETOOTH_DEVICE_ID_CAPACITY, requested_id);
                    adapter->completed_result = result;
                    adapter->pairing_request = {};
                    adapter->pairing_args = nullptr;
                    adapter->pairing_deferral = nullptr;
                }
                reach_bluetooth_notify(adapter, REACH_BLUETOOTH_CHANGE_PAIRING |
                                                    REACH_BLUETOOTH_CHANGE_DEVICES);
            });
        return REACH_OK;
    }
    catch (winrt::hresult_error const &)
    {
        return REACH_ERROR;
    }
}

static reach_result reach_bluetooth_respond_pairing(void *userdata, int32_t accept)
{
    reach_bluetooth_adapter *adapter = static_cast<reach_bluetooth_adapter *>(userdata);
    if (adapter == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }

    enumeration::DevicePairingRequestedEventArgs args(nullptr);
    winrt::Windows::Foundation::Deferral deferral(nullptr);
    {
        std::lock_guard<std::mutex> lock(adapter->mutex);
        if (!adapter->pairing_request.active)
        {
            return REACH_ERROR;
        }
        args = adapter->pairing_args;
        deferral = adapter->pairing_deferral;
        adapter->pairing_request = {};
        adapter->pairing_args = nullptr;
        adapter->pairing_deferral = nullptr;
    }

    try
    {
        if (accept && args != nullptr)
        {
            args.Accept();
        }
        if (deferral != nullptr)
        {
            deferral.Complete();
        }
    }
    catch (winrt::hresult_error const &)
    {
        return REACH_ERROR;
    }
    return REACH_OK;
}

static reach_result reach_bluetooth_take_pair_result(void *userdata, uint16_t *out_device_id,
                                                     size_t device_id_capacity,
                                                     reach_bluetooth_pair_result *out_result)
{
    reach_bluetooth_adapter *adapter = static_cast<reach_bluetooth_adapter *>(userdata);
    if (adapter == nullptr || out_result == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }

    std::lock_guard<std::mutex> lock(adapter->mutex);
    *out_result = adapter->completed_result;
    if (out_device_id != nullptr && device_id_capacity > 0)
    {
        reach_copy_utf16(out_device_id, device_id_capacity, adapter->completed_device_id);
    }
    adapter->completed_result = REACH_BLUETOOTH_PAIR_RESULT_NONE;
    adapter->completed_device_id[0] = 0;
    return REACH_OK;
}

static reach_result reach_bluetooth_unpair(void *userdata, const uint16_t *device_id)
{
    reach_bluetooth_adapter *adapter = static_cast<reach_bluetooth_adapter *>(userdata);
    if (adapter == nullptr || device_id == nullptr || device_id[0] == 0)
    {
        return REACH_INVALID_ARGUMENT;
    }

    enumeration::DeviceInformation information(nullptr);
    {
        std::lock_guard<std::mutex> lock(adapter->mutex);
        for (size_t index = 0; index < adapter->entries.size(); ++index)
        {
            if (reach_bluetooth_device_id_equal(adapter->entries[index].device.id, device_id))
            {
                information = adapter->entries[index].information;
                break;
            }
        }
    }
    if (information == nullptr)
    {
        return REACH_ERROR;
    }

    try
    {
        auto result = information.Pairing().UnpairAsync().get();
        reach_bluetooth_notify(adapter, REACH_BLUETOOTH_CHANGE_DEVICES);
        return result.Status() == enumeration::DeviceUnpairingResultStatus::Unpaired ||
                       result.Status() == enumeration::DeviceUnpairingResultStatus::AlreadyUnpaired
                   ? REACH_OK
                   : REACH_ERROR;
    }
    catch (winrt::hresult_error const &)
    {
        return REACH_ERROR;
    }
}

static reach_result
reach_bluetooth_start_watching(void *userdata, reach_bluetooth_change_callback_any_thread callback,
                               void *callback_user)
{
    reach_bluetooth_adapter *adapter = static_cast<reach_bluetooth_adapter *>(userdata);
    if (adapter == nullptr || callback == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }
    reach_callback_gate_open(adapter->callbacks, callback, callback_user);
    std::lock_guard<std::mutex> lock(adapter->watcher_mutex);
    adapter->watching = 1;
    return REACH_OK;
}

static void reach_bluetooth_stop_watching(void *userdata)
{
    reach_bluetooth_adapter *adapter = static_cast<reach_bluetooth_adapter *>(userdata);
    if (adapter == nullptr)
    {
        return;
    }
    {
        std::lock_guard<std::mutex> lock(adapter->watcher_mutex);
        adapter->watching = 0;
        reach_bluetooth_stop_watchers(adapter->scan_watchers);
        reach_bluetooth_stop_watchers(adapter->paired_watchers);
        adapter->paired_started_at = 0;
    }
    if (adapter->pair_operation != nullptr)
    {
        try
        {
            adapter->pair_operation.Cancel();
        }
        catch (winrt::hresult_error const &)
        {
        }
        adapter->pair_operation = nullptr;
    }
    if (adapter->pairing != nullptr && adapter->pairing_token.value != 0)
    {
        try
        {
            adapter->pairing.PairingRequested(adapter->pairing_token);
        }
        catch (winrt::hresult_error const &)
        {
        }
        adapter->pairing_token = {};
    }
    adapter->pairing = nullptr;
    reach_callback_gate_close(adapter->callbacks);
}

static void reach_bluetooth_destroy(void *userdata)
{
    reach_bluetooth_adapter *adapter = static_cast<reach_bluetooth_adapter *>(userdata);
    if (adapter == nullptr)
    {
        return;
    }
    reach_bluetooth_stop_watching(adapter);
    if (adapter->event_gate != nullptr)
    {
        std::unique_lock<std::mutex> lock(adapter->event_gate->mutex);
        adapter->event_gate->closed = 1;
        adapter->event_gate->cv.wait(lock,
                                     [adapter]() { return adapter->event_gate->active == 0; });
    }
    {
        std::lock_guard<std::mutex> lock(adapter->mutex);
        adapter->entries.clear();
    }
    delete adapter;
}

reach_result reach_windows_create_bluetooth(reach_bluetooth_port *out_port)
{
    if (out_port == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }
    *out_port = {};

    reach_bluetooth_adapter *adapter = new (std::nothrow) reach_bluetooth_adapter();
    if (adapter == nullptr)
    {
        return REACH_ERROR;
    }
    try
    {
        adapter->event_gate = std::make_shared<reach_bluetooth_event_gate>();
    }
    catch (...)
    {
        delete adapter;
        return REACH_ERROR;
    }

    out_port->userdata = adapter;
    out_port->thread_attach_on_worker = reach_bluetooth_thread_attach;
    out_port->thread_detach_on_worker = reach_bluetooth_thread_detach;
    out_port->set_scan_enabled = reach_bluetooth_set_scan_enabled;
    out_port->read_devices = reach_bluetooth_read_devices;
    out_port->read_pairing_request = reach_bluetooth_read_pairing_request;
    out_port->pair = reach_bluetooth_pair;
    out_port->respond_pairing = reach_bluetooth_respond_pairing;
    out_port->take_pair_result = reach_bluetooth_take_pair_result;
    out_port->unpair = reach_bluetooth_unpair;
    out_port->start_watching = reach_bluetooth_start_watching;
    out_port->stop_watching = reach_bluetooth_stop_watching;
    out_port->destroy = reach_bluetooth_destroy;
    return REACH_OK;
}
