#include "reach/adapters/windows/system_adapters.h"
#include "callback_gate_win32.h"

#include "reach/ports/notification_listener.h"

#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0A00
#endif

#include <windows.h>
#include <appmodel.h>
#include <winrt/Windows.Data.Xml.Dom.h>
#include <winrt/base.h>
#include <winrt/Windows.ApplicationModel.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Networking.PushNotifications.h>
#include <winrt/Windows.UI.Notifications.h>
#include <winrt/Windows.UI.Notifications.Management.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <memory>
#include <mutex>
#include <new>
#include <thread>
#include <vector>

namespace notifications = winrt::Windows::UI::Notifications;
namespace push = winrt::Windows::Networking::PushNotifications;
namespace management = winrt::Windows::UI::Notifications::Management;

static constexpr std::chrono::seconds REACH_NOTIFICATION_LISTENER_WAIT_LIMIT(10);
static constexpr wchar_t REACH_NOTIFICATION_LISTENER_SETTING_KEY[] =
    L"Software\\Microsoft\\Windows\\CurrentVersion\\PushNotifications";

struct reach_notification_listener_delivery
{
    const reach_notification_change *change = nullptr;
    const reach_notification_list_read *read = nullptr;
    const int32_t *enabled = nullptr;
    const reach_result *clear_result = nullptr;
    const uint32_t *remove_ids = nullptr;
    const reach_result *remove_results = nullptr;
    uint32_t remove_count = 0;
};

struct reach_notification_listener_session
    : std::enable_shared_from_this<reach_notification_listener_session>
{
    std::mutex order;
    reach_callback_gate<void (*)(void *user, const reach_notification_listener_delivery *delivery)>
        gate;
    reach_notification_listener_callbacks callbacks = {};

    std::mutex commands_mutex;
    std::condition_variable commands_changed;
    bool closed = false;
    bool list_wanted = false;
    bool clear_wanted = false;
    bool setting_changed = false;
    bool toast_pending = false;
    std::vector<uint32_t> remove_ids;
};

struct reach_notification_listener_adapter
{
    std::shared_ptr<reach_notification_listener_session> session;
    std::thread worker;
};

static std::mutex reach_toast_mutex;
static std::wstring reach_toast_pending_title;
static std::wstring reach_toast_pending_body;
static bool reach_toast_pending_ready = false;
static std::weak_ptr<reach_notification_listener_session> reach_toast_active_session;

static void reach_notification_listener_log(const char *what, HRESULT code)
{
    char line[256] = {};
    snprintf(line, sizeof(line), "notifications: %s hr=0x%08lX", what,
             static_cast<unsigned long>(code));
    reach_log_error(line);
}

static void
reach_notification_listener_deliver_any_thread(void *user,
                                               const reach_notification_listener_delivery *delivery)
{
    const reach_notification_listener_callbacks *callbacks =
        static_cast<const reach_notification_listener_callbacks *>(user);
    if (delivery->change != nullptr)
    {
        callbacks->changed_any_thread(callbacks->user, delivery->change);
    }
    else if (delivery->read != nullptr)
    {
        callbacks->list_read_any_thread(callbacks->user, delivery->read);
    }
    else if (delivery->enabled != nullptr)
    {
        callbacks->setting_changed_any_thread(callbacks->user, *delivery->enabled);
    }
    else if (delivery->clear_result != nullptr)
    {
        callbacks->clear_finished_any_thread(callbacks->user, *delivery->clear_result);
    }
    else
    {
        callbacks->remove_finished_any_thread(callbacks->user, delivery->remove_ids,
                                              delivery->remove_results, delivery->remove_count);
    }
}

static void reach_notification_listener_copy(uint16_t *destination, size_t capacity,
                                             winrt::hstring const &value)
{
    if (reach_copy_utf16(destination, capacity,
                         reinterpret_cast<const uint16_t *>(value.c_str())) != REACH_OK &&
        IS_HIGH_SURROGATE(destination[capacity - 2]))
    {
        destination[capacity - 2] = 0;
    }
}

static void reach_notification_listener_read_app(notifications::UserNotification const &source,
                                                 reach_notification_record &record)
{
    winrt::Windows::ApplicationModel::AppInfo info(nullptr);
    try
    {
        info = source.AppInfo();
    }
    catch (...)
    {
        const HRESULT hr = winrt::to_hresult();
        if (hr != E_NOTIMPL)
        {
            reach_notification_listener_log("app info read failed", hr);
        }
    }
    if (info == nullptr)
    {
        return;
    }
    try
    {
        reach_notification_listener_copy(record.aumid, REACH_NOTIFICATION_AUMID_CAPACITY,
                                         info.AppUserModelId());
    }
    catch (...)
    {
        reach_notification_listener_log("app id read failed", winrt::to_hresult());
    }
    try
    {
        auto display = info.DisplayInfo();
        if (display != nullptr)
        {
            reach_notification_listener_copy(record.app_name, REACH_NOTIFICATION_APP_NAME_CAPACITY,
                                             display.DisplayName());
        }
    }
    catch (...)
    {
        reach_notification_listener_log("app name read failed", winrt::to_hresult());
    }
}

static void reach_notification_listener_read_time(notifications::UserNotification const &source,
                                                  reach_notification_record &record)
{
    try
    {
        record.created_unix_ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                                     winrt::clock::to_sys(source.CreationTime()).time_since_epoch())
                                     .count();
    }
    catch (...)
    {
        reach_notification_listener_log("creation time read failed", winrt::to_hresult());
    }
}

static void reach_notification_listener_read_lines(notifications::UserNotification const &source,
                                                   reach_notification_record &record)
{
    try
    {
        auto toast = source.Notification();
        if (toast == nullptr)
        {
            return;
        }
        auto visual = toast.Visual();
        if (visual == nullptr)
        {
            return;
        }
        auto binding = visual.GetBinding(notifications::KnownNotificationBindings::ToastGeneric());
        if (binding == nullptr)
        {
            return;
        }
        for (auto const &element : binding.GetTextElements())
        {
            if (record.line_count == REACH_NOTIFICATION_LINE_COUNT)
            {
                break;
            }
            reach_notification_listener_copy(record.lines[record.line_count],
                                             REACH_NOTIFICATION_LINE_CAPACITY, element.Text());
            ++record.line_count;
        }
    }
    catch (...)
    {
        reach_notification_listener_log("text read failed", winrt::to_hresult());
    }
}

static void reach_notification_listener_on_changed_any_thread(
    reach_notification_listener_session &session,
    management::UserNotificationListener const &sender,
    notifications::UserNotificationChangedEventArgs const &args)
{
    std::lock_guard<std::mutex> lock(session.order);
    if (!reach_callback_gate_is_open(session.gate))
    {
        return;
    }
    try
    {
        reach_notification_change change = {};
        change.record.id = args.UserNotificationId();
        if (args.ChangeKind() == notifications::UserNotificationChangedKind::Removed)
        {
            change.kind = REACH_NOTIFICATION_REMOVED;
        }
        else
        {
            auto source = sender.GetNotification(change.record.id);
            if (source == nullptr)
            {
                return;
            }
            change.kind = REACH_NOTIFICATION_ADDED;
            reach_notification_listener_read_app(source, change.record);
            reach_notification_listener_read_time(source, change.record);
            reach_notification_listener_read_lines(source, change.record);
        }
        reach_notification_listener_delivery delivery = {};
        delivery.change = &change;
        reach_callback_gate_call(session.gate, &delivery);
    }
    catch (...)
    {
        reach_notification_listener_log("change read failed", winrt::to_hresult());
    }
}

static void reach_notification_listener_escape_xml(const std::wstring &input, std::wstring &output)
{
    for (wchar_t character : input)
    {
        switch (character)
        {
        case L'&':
            output += L"&amp;";
            break;
        case L'<':
            output += L"&lt;";
            break;
        case L'>':
            output += L"&gt;";
            break;
        case L'"':
            output += L"&quot;";
            break;
        case L'\'':
            output += L"&apos;";
            break;
        default:
            output += character;
        }
    }
}

static void reach_notification_listener_show_toast(const std::wstring &title,
                                                   const std::wstring &body)
{
    try
    {
        std::wstring escaped_title;
        std::wstring escaped_body;
        reach_notification_listener_escape_xml(title, escaped_title);
        reach_notification_listener_escape_xml(body, escaped_body);
        const std::wstring xml = L"<toast><visual><binding template=\"ToastGeneric\"><text>" +
                                 escaped_title + L"</text><text>" + escaped_body +
                                 L"</text></binding></visual></toast>";
        winrt::Windows::Data::Xml::Dom::XmlDocument document;
        document.LoadXml(xml);
        notifications::ToastNotification toast(document);
        notifications::ToastNotificationManager::CreateToastNotifier().Show(toast);
        reach_log_info("notifications: toast shown");
    }
    catch (...)
    {
        reach_notification_listener_log("toast failed", winrt::to_hresult());
    }
}

static HRESULT
reach_notification_listener_subscribe(std::shared_ptr<reach_notification_listener_session> session,
                                      management::UserNotificationListener &listener,
                                      winrt::event_token &token)
{
    try
    {
        listener = management::UserNotificationListener::Current();
        if (listener.GetAccessStatus() != management::UserNotificationListenerAccessStatus::Allowed)
        {
            return E_ACCESSDENIED;
        }
        token = listener.NotificationChanged(
            [session](management::UserNotificationListener const &sender,
                      notifications::UserNotificationChangedEventArgs const &args)
            { reach_notification_listener_on_changed_any_thread(*session, sender, args); });
        return S_OK;
    }
    catch (...)
    {
        return winrt::to_hresult();
    }
}

template <typename Operation>
static auto reach_notification_listener_wait_for(reach_notification_listener_session &session,
                                                 Operation operation)
{
    auto finished = std::make_shared<std::atomic<bool>>(false);
    operation.Completed(
        [finished, shared = session.shared_from_this()](auto const &, auto const &)
        {
            {
                std::lock_guard<std::mutex> lock(shared->commands_mutex);
                *finished = true;
            }
            shared->commands_changed.notify_all();
        });
    bool closed = false;
    {
        std::unique_lock<std::mutex> lock(session.commands_mutex);
        (void)session.commands_changed.wait_for(lock, REACH_NOTIFICATION_LISTENER_WAIT_LIMIT,
                                                [&session, &finished]
                                                { return session.closed || *finished; });
        closed = session.closed;
    }
    if (*finished && operation.Status() == winrt::Windows::Foundation::AsyncStatus::Completed)
    {
        return operation.GetResults();
    }
    if (!*finished)
    {
        operation.Cancel();
        winrt::throw_hresult(closed ? E_ABORT : HRESULT_FROM_WIN32(ERROR_TIMEOUT));
    }
    const HRESULT code = operation.ErrorCode();
    winrt::throw_hresult(FAILED(code) ? code : E_FAIL);
}

static void reach_notification_listener_read_list(reach_notification_listener_session &session,
                                                  int32_t packaged, int32_t initial,
                                                  int64_t live_since_unix_ms)
{
    if (!reach_callback_gate_is_open(session.gate))
    {
        return;
    }
    reach_notification_list_read read = {};
    read.result = REACH_ERROR;
    read.initial = initial;
    read.live_since_unix_ms = live_since_unix_ms;
    if (!packaged)
    {
        reach_notification_listener_delivery delivery = {};
        delivery.read = &read;
        reach_callback_gate_call(session.gate, &delivery);
        return;
    }
    std::vector<reach_notification_record> records;
    try
    {
        auto listener = management::UserNotificationListener::Current();
        if (listener.GetAccessStatus() != management::UserNotificationListenerAccessStatus::Allowed)
        {
            winrt::throw_hresult(E_ACCESSDENIED);
        }
        auto saved = reach_notification_listener_wait_for(
            session, listener.GetNotificationsAsync(notifications::NotificationKinds::Toast));
        const uint32_t saved_count = saved.Size();
        records.reserve(saved_count);
        for (uint32_t index = 0; index < saved_count; ++index)
        {
            if (!reach_callback_gate_is_open(session.gate))
            {
                return;
            }
            try
            {
                auto source = saved.GetAt(index);
                if (source == nullptr)
                {
                    continue;
                }
                const uint32_t id = source.Id();
                reach_notification_record &record = records.emplace_back();
                record.id = id;
                reach_notification_listener_read_app(source, record);
                reach_notification_listener_read_time(source, record);
                reach_notification_listener_read_lines(source, record);
            }
            catch (...)
            {
                reach_notification_listener_log("list item skipped", winrt::to_hresult());
            }
        }
        if (records.empty() && saved_count != 0)
        {
            winrt::throw_hresult(E_FAIL);
        }
        std::stable_sort(
            records.begin(), records.end(),
            [](const reach_notification_record &left, const reach_notification_record &right)
            { return left.created_unix_ms > right.created_unix_ms; });
        read.result = REACH_OK;
        read.records = records.data();
        read.count = static_cast<uint32_t>(
            std::min<size_t>(records.size(), REACH_NOTIFICATION_LIST_CAPACITY));
        read.dropped_count = static_cast<uint32_t>(records.size()) - read.count;
        char line[96] = {};
        snprintf(line, sizeof(line), "notifications: list read count=%u dropped=%u", read.count,
                 read.dropped_count);
        reach_log_info(line);
    }
    catch (...)
    {
        reach_notification_listener_log("list read failed", winrt::to_hresult());
    }
    reach_notification_listener_delivery delivery = {};
    delivery.read = &read;
    reach_callback_gate_call(session.gate, &delivery);
}

static void reach_notification_listener_remove(reach_notification_listener_session &session,
                                               int32_t packaged, const std::vector<uint32_t> &ids)
{
    const uint32_t count = static_cast<uint32_t>(ids.size());
    uint32_t failed_count = 0;
    HRESULT last_failure = S_OK;
    auto remove_one = [packaged, &last_failure, &failed_count](uint32_t id)
    {
        if (!packaged)
        {
            last_failure = HRESULT_FROM_WIN32(APPMODEL_ERROR_NO_PACKAGE);
            ++failed_count;
            return REACH_ERROR;
        }
        try
        {
            management::UserNotificationListener::Current().RemoveNotification(id);
            return REACH_OK;
        }
        catch (...)
        {
            last_failure = winrt::to_hresult();
            ++failed_count;
            return REACH_ERROR;
        }
    };
    auto log_result = [count, &failed_count, &last_failure]()
    {
        char line[128] = {};
        if (failed_count == 0)
        {
            snprintf(line, sizeof(line), "notifications: removed count=%u failed=0", count);
            reach_log_info(line);
        }
        else
        {
            snprintf(line, sizeof(line), "removed count=%u failed=%u", count - failed_count,
                     failed_count);
            reach_notification_listener_log(line, last_failure);
        }
    };

    for (size_t offset = 0; offset < ids.size();)
    {
        const size_t remaining = ids.size() - offset;
        const uint32_t chunk =
            static_cast<uint32_t>(std::min<size_t>(remaining, REACH_NOTIFICATION_LIST_CAPACITY));
        reach_result results[REACH_NOTIFICATION_LIST_CAPACITY] = {};
        for (uint32_t index = 0; index < chunk; ++index)
        {
            if (!reach_callback_gate_is_open(session.gate))
            {
                return;
            }
            results[index] = remove_one(ids[offset + index]);
        }
        reach_notification_listener_delivery delivery = {};
        delivery.remove_ids = ids.data() + offset;
        delivery.remove_results = results;
        delivery.remove_count = chunk;
        {
            std::lock_guard<std::mutex> lock(session.order);
            reach_callback_gate_call(session.gate, &delivery);
        }
        offset += chunk;
    }
    log_result();
}

static void reach_notification_listener_clear(reach_notification_listener_session &session,
                                              int32_t packaged)
{
    reach_result outcome = REACH_ERROR;
    if (!packaged)
    {
        reach_notification_listener_log("clear failed",
                                        HRESULT_FROM_WIN32(APPMODEL_ERROR_NO_PACKAGE));
    }
    else
    {
        try
        {
            management::UserNotificationListener::Current().ClearNotifications();
            outcome = REACH_OK;
            reach_log_info("notifications: cleared");
        }
        catch (...)
        {
            reach_notification_listener_log("clear failed", winrt::to_hresult());
        }
    }
    if (!reach_callback_gate_is_open(session.gate))
    {
        return;
    }
    reach_notification_listener_delivery delivery = {};
    delivery.clear_result = &outcome;
    std::lock_guard<std::mutex> lock(session.order);
    reach_callback_gate_call(session.gate, &delivery);
}

struct reach_notification_listener_setting_watch
{
    reach_notification_listener_session &session;
    HKEY key = nullptr;
    HANDLE changed = nullptr;
    PTP_WAIT wait = nullptr;
    int32_t enabled = 1;

    ~reach_notification_listener_setting_watch()
    {
        if (wait != nullptr)
        {
            SetThreadpoolWait(wait, nullptr, nullptr);
            WaitForThreadpoolWaitCallbacks(wait, TRUE);
            CloseThreadpoolWait(wait);
        }
        if (key != nullptr)
        {
            RegCloseKey(key);
        }
        if (changed != nullptr)
        {
            CloseHandle(changed);
        }
    }
};

static void CALLBACK reach_notification_listener_on_setting_any_thread(PTP_CALLBACK_INSTANCE,
                                                                       void *user, PTP_WAIT,
                                                                       TP_WAIT_RESULT)
{
    auto *session = static_cast<reach_notification_listener_session *>(user);
    {
        std::lock_guard<std::mutex> lock(session->commands_mutex);
        session->setting_changed = true;
    }
    session->commands_changed.notify_all();
}

static void
reach_notification_listener_follow_setting(reach_notification_listener_setting_watch &watch)
{
    if (watch.wait != nullptr &&
        RegNotifyChangeKeyValue(watch.key, FALSE,
                                REG_NOTIFY_CHANGE_LAST_SET | REG_NOTIFY_THREAD_AGNOSTIC,
                                watch.changed, TRUE) == ERROR_SUCCESS)
    {
        SetThreadpoolWait(watch.wait, watch.changed, nullptr);
    }
    DWORD value = 1;
    DWORD size = sizeof(value);
    const LSTATUS read =
        RegGetValueW(watch.key, nullptr, L"ToastEnabled", RRF_RT_REG_DWORD, nullptr, &value, &size);
    const int32_t enabled = read != ERROR_SUCCESS || value != 0;
    if (watch.enabled == enabled)
    {
        return;
    }
    watch.enabled = enabled;
    reach_log_info(enabled ? "notifications: turned on in Windows"
                           : "notifications: turned off in Windows");
    reach_notification_listener_delivery delivery = {};
    delivery.enabled = &watch.enabled;
    reach_callback_gate_call(watch.session.gate, &delivery);
}

static void
reach_notification_listener_open_setting(reach_notification_listener_setting_watch &watch)
{
    const LSTATUS opened = RegOpenKeyExW(HKEY_CURRENT_USER, REACH_NOTIFICATION_LISTENER_SETTING_KEY,
                                         0, KEY_QUERY_VALUE | KEY_NOTIFY, &watch.key);
    if (opened != ERROR_SUCCESS)
    {
        watch.key = nullptr;
        reach_notification_listener_log("setting unreadable", HRESULT_FROM_WIN32(opened));
        return;
    }
    watch.changed = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    if (watch.changed != nullptr)
    {
        watch.wait = CreateThreadpoolWait(reach_notification_listener_on_setting_any_thread,
                                          &watch.session, nullptr);
    }
    reach_notification_listener_follow_setting(watch);
}

static void reach_notification_listener_serve(reach_notification_listener_session &session,
                                              reach_notification_listener_setting_watch &watch,
                                              int32_t packaged, int64_t live_since_unix_ms)
{
    for (;;)
    {
        std::vector<uint32_t> remove_ids;
        bool list_wanted = false;
        bool clear_wanted = false;
        bool setting_changed = false;
        bool toast_pending = false;
        {
            std::unique_lock<std::mutex> lock(session.commands_mutex);
            session.commands_changed.wait(lock,
                                          [&session]
                                          {
                                              return session.closed || session.list_wanted ||
                                                     session.clear_wanted ||
                                                     session.setting_changed ||
                                                     session.toast_pending ||
                                                     !session.remove_ids.empty();
                                          });
            if (session.closed)
            {
                return;
            }
            remove_ids.swap(session.remove_ids);
            std::swap(list_wanted, session.list_wanted);
            std::swap(clear_wanted, session.clear_wanted);
            std::swap(setting_changed, session.setting_changed);
            std::swap(toast_pending, session.toast_pending);
        }
        if (toast_pending)
        {
            std::wstring title;
            std::wstring body;
            {
                std::lock_guard<std::mutex> lock(reach_toast_mutex);
                if (reach_toast_pending_ready)
                {
                    title.swap(reach_toast_pending_title);
                    body.swap(reach_toast_pending_body);
                    reach_toast_pending_ready = false;
                }
            }
            if (!title.empty())
            {
                reach_notification_listener_show_toast(title, body);
            }
        }
        if (setting_changed)
        {
            reach_notification_listener_follow_setting(watch);
        }
        if (!remove_ids.empty())
        {
            reach_notification_listener_remove(session, packaged, remove_ids);
        }
        if (clear_wanted)
        {
            reach_notification_listener_clear(session, packaged);
        }
        if (list_wanted)
        {
            reach_notification_listener_read_list(session, packaged, 0, live_since_unix_ms);
        }
    }
}

static void reach_notification_listener_warm_up(reach_notification_listener_session &session)
{
    HRESULT outcome = S_OK;
    try
    {
        reach_notification_listener_wait_for(session,
                                             push::PushNotificationChannelManager::
                                                 CreatePushNotificationChannelForApplicationAsync())
            .Close();
    }
    catch (...)
    {
        outcome = winrt::to_hresult();
    }
    char line[96] = {};
    snprintf(line, sizeof(line), "notifications: warm-up hr=0x%08lX",
             static_cast<unsigned long>(outcome));
    reach_log_info(line);
}

static void
reach_notification_listener_run(std::shared_ptr<reach_notification_listener_session> session)
{
    reach_notification_listener_setting_watch watch{*session};
    reach_notification_listener_open_setting(watch);
    management::UserNotificationListener listener(nullptr);
    winrt::event_token token{};
    HRESULT outcome = HRESULT_FROM_WIN32(APPMODEL_ERROR_NO_PACKAGE);
    UINT32 length = 0;
    const int32_t packaged =
        GetCurrentPackageFullName(&length, nullptr) == ERROR_INSUFFICIENT_BUFFER;
    if (packaged)
    {
        reach_notification_listener_warm_up(*session);
        if (!reach_callback_gate_is_open(session->gate))
        {
            return;
        }
        outcome = reach_notification_listener_subscribe(session, listener, token);
    }

    int64_t live_since_unix_ms = 0;
    if (outcome == S_OK)
    {
        live_since_unix_ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                                 std::chrono::system_clock::now().time_since_epoch())
                                 .count();
        reach_log_info("notifications: subscribed");
    }
    else
    {
        reach_notification_listener_log("unavailable", outcome);
    }

    reach_notification_listener_read_list(*session, packaged, 1, live_since_unix_ms);
    if (outcome == S_OK)
    {
        std::wstring title;
        std::wstring body;
        bool ready = false;
        {
            std::lock_guard<std::mutex> lock(reach_toast_mutex);
            ready = reach_toast_pending_ready;
            title.swap(reach_toast_pending_title);
            body.swap(reach_toast_pending_body);
            reach_toast_pending_ready = false;
            reach_toast_active_session = session;
        }
        if (ready)
        {
            reach_notification_listener_show_toast(title, body);
        }
    }
    reach_notification_listener_serve(*session, watch, packaged, live_since_unix_ms);
    if (outcome != S_OK)
    {
        return;
    }
    try
    {
        listener.NotificationChanged(token);
    }
    catch (...)
    {
        reach_notification_listener_log("unsubscribe failed", winrt::to_hresult());
    }
}

static void reach_notification_listener_close_commands(reach_notification_listener_session &session)
{
    {
        std::lock_guard<std::mutex> lock(session.commands_mutex);
        session.closed = true;
    }
    session.commands_changed.notify_all();
}

static void reach_notification_listener_worker_main(
    std::shared_ptr<reach_notification_listener_session> session)
{
    try
    {
        winrt::init_apartment(winrt::apartment_type::multi_threaded);
    }
    catch (...)
    {
        reach_notification_listener_log("unavailable", winrt::to_hresult());
        reach_notification_listener_close_commands(*session);
        reach_notification_list_read read = {};
        read.result = REACH_ERROR;
        read.initial = 1;
        reach_notification_listener_delivery delivery = {};
        delivery.read = &read;
        reach_callback_gate_call(session->gate, &delivery);
        return;
    }
    reach_notification_listener_run(session);
    winrt::uninit_apartment();
}

static void reach_notification_listener_stop(void *userdata)
{
    reach_notification_listener_adapter *adapter =
        static_cast<reach_notification_listener_adapter *>(userdata);
    if (adapter == nullptr)
    {
        return;
    }
    if (adapter->session != nullptr)
    {
        reach_callback_gate_close(adapter->session->gate);
        reach_notification_listener_close_commands(*adapter->session);
        adapter->session.reset();
    }
    if (adapter->worker.joinable())
    {
        adapter->worker.join();
    }
}

static reach_result
reach_notification_listener_start(void *userdata,
                                  const reach_notification_listener_callbacks *callbacks)
{
    reach_notification_listener_adapter *adapter =
        static_cast<reach_notification_listener_adapter *>(userdata);
    if (adapter == nullptr || callbacks == nullptr || callbacks->changed_any_thread == nullptr ||
        callbacks->list_read_any_thread == nullptr ||
        callbacks->remove_finished_any_thread == nullptr ||
        callbacks->clear_finished_any_thread == nullptr ||
        callbacks->setting_changed_any_thread == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }
    if (adapter->worker.joinable())
    {
        return REACH_OK;
    }

    try
    {
        adapter->session = std::make_shared<reach_notification_listener_session>();
        adapter->session->callbacks = *callbacks;
        reach_callback_gate_open(adapter->session->gate,
                                 reach_notification_listener_deliver_any_thread,
                                 &adapter->session->callbacks);
        adapter->worker = std::thread(reach_notification_listener_worker_main, adapter->session);
        return REACH_OK;
    }
    catch (...)
    {
        reach_notification_listener_log("start failed", winrt::to_hresult());
    }
    reach_notification_listener_stop(adapter);
    return REACH_ERROR;
}

static reach_result reach_notification_listener_request_list(void *userdata)
{
    reach_notification_listener_adapter *adapter =
        static_cast<reach_notification_listener_adapter *>(userdata);
    if (adapter == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }
    if (adapter->session == nullptr)
    {
        return REACH_ERROR;
    }
    {
        std::lock_guard<std::mutex> lock(adapter->session->commands_mutex);
        if (adapter->session->closed)
        {
            return REACH_ERROR;
        }
        adapter->session->list_wanted = true;
    }
    adapter->session->commands_changed.notify_one();
    return REACH_OK;
}

static reach_result reach_notification_listener_request_remove(void *userdata, const uint32_t *ids,
                                                               uint32_t count)
{
    reach_notification_listener_adapter *adapter =
        static_cast<reach_notification_listener_adapter *>(userdata);
    if (adapter == nullptr || ids == nullptr || count == 0)
    {
        return REACH_INVALID_ARGUMENT;
    }
    if (adapter->session == nullptr)
    {
        return REACH_ERROR;
    }
    reach_notification_listener_session &session = *adapter->session;
    try
    {
        std::lock_guard<std::mutex> lock(session.commands_mutex);
        if (session.closed)
        {
            return REACH_ERROR;
        }
        session.remove_ids.insert(session.remove_ids.end(), ids, ids + count);
    }
    catch (...)
    {
        reach_notification_listener_log("remove request failed", winrt::to_hresult());
        return REACH_ERROR;
    }
    session.commands_changed.notify_one();
    return REACH_OK;
}

static reach_result reach_notification_listener_request_clear(void *userdata)
{
    reach_notification_listener_adapter *adapter =
        static_cast<reach_notification_listener_adapter *>(userdata);
    if (adapter == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }
    if (adapter->session == nullptr)
    {
        return REACH_ERROR;
    }
    {
        std::lock_guard<std::mutex> lock(adapter->session->commands_mutex);
        if (adapter->session->closed)
        {
            return REACH_ERROR;
        }
        adapter->session->clear_wanted = true;
    }
    adapter->session->commands_changed.notify_one();
    return REACH_OK;
}

static void reach_notification_listener_destroy(void *userdata)
{
    reach_notification_listener_adapter *adapter =
        static_cast<reach_notification_listener_adapter *>(userdata);
    if (adapter == nullptr)
    {
        return;
    }
    reach_notification_listener_stop(adapter);
    delete adapter;
}

void reach_windows_post_app_toast(const uint16_t *title, const uint16_t *body)
{
    if (title == nullptr)
    {
        return;
    }
    const std::wstring toast_title(reinterpret_cast<const wchar_t *>(title));
    const std::wstring toast_body =
        body != nullptr ? std::wstring(reinterpret_cast<const wchar_t *>(body)) : std::wstring();
    std::shared_ptr<reach_notification_listener_session> session;
    {
        std::lock_guard<std::mutex> lock(reach_toast_mutex);
        reach_toast_pending_title = toast_title;
        reach_toast_pending_body = toast_body;
        reach_toast_pending_ready = true;
        session = reach_toast_active_session.lock();
    }
    if (session != nullptr)
    {
        bool notify = false;
        {
            std::lock_guard<std::mutex> lock(session->commands_mutex);
            if (!session->closed)
            {
                session->toast_pending = true;
                notify = true;
            }
        }
        if (notify)
        {
            session->commands_changed.notify_one();
        }
    }
}

reach_result reach_windows_create_notification_listener(reach_notification_listener_port *out_port)
{
    if (out_port == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }
    *out_port = {};

    reach_notification_listener_adapter *adapter =
        new (std::nothrow) reach_notification_listener_adapter();
    if (adapter == nullptr)
    {
        return REACH_ERROR;
    }

    out_port->userdata = adapter;
    out_port->start = reach_notification_listener_start;
    out_port->request_list = reach_notification_listener_request_list;
    out_port->request_remove = reach_notification_listener_request_remove;
    out_port->request_clear = reach_notification_listener_request_clear;
    out_port->stop = reach_notification_listener_stop;
    out_port->destroy = reach_notification_listener_destroy;
    return REACH_OK;
}
