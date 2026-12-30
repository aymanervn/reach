#include "reach/adapters/windows/system_adapters.h"
#include "callback_gate_win32.h"

#include "reach/ports/mobile_hotspot.h"
#include "reach/support/util.h"

#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0A00
#endif

#include <windows.h>
#include <winrt/base.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Networking.Connectivity.h>
#include <winrt/Windows.Networking.NetworkOperators.h>

#include <memory>
#include <new>
#include <stdio.h>

namespace connectivity = winrt::Windows::Networking::Connectivity;
namespace operators = winrt::Windows::Networking::NetworkOperators;

#define REACH_MOBILE_HOTSPOT_SWITCH_TIMEOUT_MILLISECONDS 30000

typedef reach_callback_gate<reach_mobile_hotspot_change_callback_any_thread>
    reach_mobile_hotspot_gate;

struct reach_mobile_hotspot_adapter
{
    std::shared_ptr<reach_mobile_hotspot_gate> gate;
    winrt::handle stopping;
    winrt::event_token network_token = {};
    connectivity::ConnectionProfile shared_profile = nullptr;
};

static void reach_mobile_hotspot_log_failure(const char *action, uint32_t code)
{
    char line[96];
    snprintf(line, sizeof(line), "mobile hotspot: %s failed code=0x%08x", action, code);
    reach_log_error(line);
}

static void reach_mobile_hotspot_ensure_subscribed(reach_mobile_hotspot_adapter *adapter)
{
    if (adapter->network_token.value != 0)
    {
        return;
    }
    try
    {
        adapter->network_token = connectivity::NetworkInformation::NetworkStatusChanged(
            [gate = adapter->gate](winrt::Windows::Foundation::IInspectable const &)
            { reach_callback_gate_call(*gate); });
    }
    catch (winrt::hresult_error const &error)
    {
        reach_mobile_hotspot_log_failure("watch", (uint32_t)error.code().value);
    }
    catch (...)
    {
        reach_mobile_hotspot_log_failure("watch", (uint32_t)E_OUTOFMEMORY);
    }
}

static void reach_mobile_hotspot_thread_attach(void *)
{
    try
    {
        winrt::init_apartment(winrt::apartment_type::multi_threaded);
    }
    catch (winrt::hresult_error const &)
    {
    }
}

static void reach_mobile_hotspot_thread_detach(void *userdata)
{
    auto *adapter = static_cast<reach_mobile_hotspot_adapter *>(userdata);
    try
    {
        if (adapter->network_token.value != 0)
        {
            connectivity::NetworkInformation::NetworkStatusChanged(adapter->network_token);
        }
    }
    catch (...)
    {
    }
    adapter->network_token = {};
    adapter->shared_profile = nullptr;
    winrt::uninit_apartment();
}

static int32_t reach_mobile_hotspot_update_profile(reach_mobile_hotspot_adapter *adapter)
{
    auto profile = connectivity::NetworkInformation::GetInternetConnectionProfile();
    const int32_t allowed =
        profile != nullptr &&
        operators::NetworkOperatorTetheringManager::GetTetheringCapabilityFromConnectionProfile(
            profile) == operators::TetheringCapability::Enabled;
    if (allowed)
    {
        adapter->shared_profile = profile;
    }
    else if (adapter->shared_profile == nullptr)
    {
        auto profiles = connectivity::NetworkInformation::GetConnectionProfiles();
        if (profiles.Size() > 0)
        {
            adapter->shared_profile = profiles.GetAt(0);
        }
    }
    return allowed;
}

static void reach_mobile_hotspot_read_current(reach_mobile_hotspot_adapter *adapter,
                                              reach_mobile_hotspot_state *out_state)
{
    const int32_t allowed = reach_mobile_hotspot_update_profile(adapter);
    if (adapter->shared_profile == nullptr)
    {
        return;
    }
    auto manager = operators::NetworkOperatorTetheringManager::CreateFromConnectionProfile(
        adapter->shared_profile);
    const auto state = manager.TetheringOperationalState();
    out_state->enabled = state == operators::TetheringOperationalState::On;
    out_state->changing = state == operators::TetheringOperationalState::InTransition;
    out_state->available = allowed || out_state->enabled || out_state->changing;
    out_state->device_count = out_state->enabled ? (int32_t)manager.ClientCount() : 0;
}

static reach_result reach_mobile_hotspot_read_state(void *userdata,
                                                    reach_mobile_hotspot_state *out_state)
{
    auto *adapter = static_cast<reach_mobile_hotspot_adapter *>(userdata);
    if (adapter == nullptr || out_state == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }
    reach_mobile_hotspot_ensure_subscribed(adapter);
    uint32_t code = 0;
    for (int32_t attempt = 0; attempt < 2; ++attempt)
    {
        *out_state = {};
        try
        {
            reach_mobile_hotspot_read_current(adapter, out_state);
            return REACH_OK;
        }
        catch (winrt::hresult_error const &error)
        {
            code = (uint32_t)error.code().value;
        }
        catch (...)
        {
            code = (uint32_t)E_OUTOFMEMORY;
        }
        adapter->shared_profile = nullptr;
    }
    *out_state = {};
    reach_mobile_hotspot_log_failure("read", code);
    return REACH_ERROR;
}

static reach_result reach_mobile_hotspot_set_enabled(void *userdata, int32_t enabled)
{
    auto *adapter = static_cast<reach_mobile_hotspot_adapter *>(userdata);
    if (adapter == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }
    const char *action = enabled ? "start" : "stop";
    try
    {
        (void)reach_mobile_hotspot_update_profile(adapter);
        if (adapter->shared_profile == nullptr)
        {
            return REACH_ERROR;
        }
        auto manager = operators::NetworkOperatorTetheringManager::CreateFromConnectionProfile(
            adapter->shared_profile);
        auto done = std::make_shared<winrt::handle>(CreateEventW(nullptr, TRUE, FALSE, nullptr));
        winrt::check_bool(static_cast<bool>(*done));
        auto operation = enabled ? manager.StartTetheringAsync() : manager.StopTetheringAsync();
        operation.Completed([done](auto const &, auto const &) { SetEvent(done->get()); });

        HANDLE waits[2] = {adapter->stopping.get(), done->get()};
        const DWORD wait = WaitForMultipleObjects(2, waits, FALSE,
                                                  REACH_MOBILE_HOTSPOT_SWITCH_TIMEOUT_MILLISECONDS);
        if (wait == WAIT_OBJECT_0)
        {
            return REACH_ERROR;
        }
        if (wait != WAIT_OBJECT_0 + 1)
        {
            reach_mobile_hotspot_log_failure(action, wait);
            return REACH_ERROR;
        }
        const auto status = operation.GetResults().Status();
        if (status == operators::TetheringOperationStatus::Success ||
            (enabled && status == operators::TetheringOperationStatus::AlreadyOn))
        {
            return REACH_OK;
        }
        reach_mobile_hotspot_log_failure(action, (uint32_t)status);
        return REACH_ERROR;
    }
    catch (winrt::hresult_error const &error)
    {
        reach_mobile_hotspot_log_failure(action, (uint32_t)error.code().value);
        return REACH_ERROR;
    }
    catch (...)
    {
        reach_mobile_hotspot_log_failure(action, (uint32_t)E_OUTOFMEMORY);
        return REACH_ERROR;
    }
}

static reach_result reach_mobile_hotspot_start_watching(
    void *userdata, reach_mobile_hotspot_change_callback_any_thread callback, void *callback_user)
{
    auto *adapter = static_cast<reach_mobile_hotspot_adapter *>(userdata);
    if (adapter == nullptr || callback == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }
    ResetEvent(adapter->stopping.get());
    reach_callback_gate_open(*adapter->gate, callback, callback_user);
    return REACH_OK;
}

static void reach_mobile_hotspot_stop_watching(void *userdata)
{
    auto *adapter = static_cast<reach_mobile_hotspot_adapter *>(userdata);
    if (adapter == nullptr)
    {
        return;
    }
    SetEvent(adapter->stopping.get());
    reach_callback_gate_close(*adapter->gate);
}

static void reach_mobile_hotspot_destroy(void *userdata)
{
    delete static_cast<reach_mobile_hotspot_adapter *>(userdata);
}

reach_result reach_windows_create_mobile_hotspot(reach_mobile_hotspot_port *out_port)
{
    if (out_port == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }
    *out_port = {};

    std::unique_ptr<reach_mobile_hotspot_adapter> adapter(new (std::nothrow)
                                                              reach_mobile_hotspot_adapter());
    if (adapter == nullptr)
    {
        return REACH_ERROR;
    }
    try
    {
        adapter->gate = std::make_shared<reach_mobile_hotspot_gate>();
    }
    catch (std::bad_alloc const &)
    {
        return REACH_ERROR;
    }
    adapter->stopping.attach(CreateEventW(nullptr, TRUE, FALSE, nullptr));
    if (!adapter->stopping)
    {
        return REACH_ERROR;
    }

    out_port->userdata = adapter.release();
    out_port->thread_attach_on_worker = reach_mobile_hotspot_thread_attach;
    out_port->thread_detach_on_worker = reach_mobile_hotspot_thread_detach;
    out_port->read_state_on_worker = reach_mobile_hotspot_read_state;
    out_port->set_enabled_on_worker = reach_mobile_hotspot_set_enabled;
    out_port->start_watching = reach_mobile_hotspot_start_watching;
    out_port->stop_watching = reach_mobile_hotspot_stop_watching;
    out_port->destroy = reach_mobile_hotspot_destroy;
    return REACH_OK;
}
