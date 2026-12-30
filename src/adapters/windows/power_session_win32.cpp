#include "reach/adapters/windows/system_adapters.h"
#include <windows.h>
#include <powrprof.h>

#include <mutex>
#include <new>

struct reach_power_session
{
    std::mutex resume_mutex;
    reach_power_session_resumed_on_worker resumed = nullptr;
    void *resumed_user = nullptr;
    HPOWERNOTIFY resume_registration = nullptr;
    std::mutex display_mutex;
    reach_power_session_display_changed_on_worker display_changed = nullptr;
    void *display_user = nullptr;
    HPOWERNOTIFY display_registration = nullptr;
};

static reach_result reach_power_session_screen_off(reach_power_session *session)
{
    (void)session;
    return SendNotifyMessageW(HWND_BROADCAST, WM_SYSCOMMAND, SC_MONITORPOWER, 2) ? REACH_OK
                                                                                 : REACH_ERROR;
}

static reach_result reach_power_enable_shutdown_privilege(void)
{
    HANDLE token = nullptr;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_ADJUST_PRIVILEGES | TOKEN_QUERY, &token))
    {
        return REACH_ERROR;
    }

    TOKEN_PRIVILEGES privileges = {};
    privileges.PrivilegeCount = 1;
    privileges.Privileges[0].Attributes = SE_PRIVILEGE_ENABLED;
    if (!LookupPrivilegeValueW(nullptr, SE_SHUTDOWN_NAME, &privileges.Privileges[0].Luid))
    {
        CloseHandle(token);
        return REACH_ERROR;
    }

    BOOL adjusted = AdjustTokenPrivileges(token, FALSE, &privileges, 0, nullptr, nullptr);
    CloseHandle(token);
    return adjusted ? REACH_OK : REACH_ERROR;
}

static reach_result reach_power_session_lock(reach_power_session *session)
{
    (void)session;
    return LockWorkStation() ? REACH_OK : REACH_ERROR;
}

static reach_result reach_power_session_sleep(reach_power_session *session)
{
    (void)session;
    return SetSuspendState(FALSE, FALSE, FALSE) ? REACH_OK : REACH_ERROR;
}

static reach_result reach_power_session_exit_windows(UINT flags)
{
    if ((flags & (EWX_REBOOT | EWX_POWEROFF)) != 0 &&
        reach_power_enable_shutdown_privilege() != REACH_OK)
    {
        return REACH_ERROR;
    }
    return ExitWindowsEx(flags, 0) ? REACH_OK : REACH_ERROR;
}

static reach_result reach_power_session_restart(reach_power_session *session)
{
    (void)session;
    return reach_power_session_exit_windows(EWX_REBOOT);
}

static reach_result reach_power_session_shutdown(reach_power_session *session)
{
    (void)session;
    return reach_power_session_exit_windows(EWX_POWEROFF);
}

static reach_result reach_power_session_sign_out(reach_power_session *session)
{
    (void)session;
    return reach_power_session_exit_windows(EWX_LOGOFF);
}

static reach_result reach_power_session_input_idle_milliseconds(reach_power_session *session,
                                                                uint64_t *out_milliseconds)
{
    (void)session;
    REACH_ASSERT(out_milliseconds != nullptr);
    if (out_milliseconds == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }
    LASTINPUTINFO info = {};
    info.cbSize = sizeof(info);
    if (!GetLastInputInfo(&info))
    {
        return REACH_ERROR;
    }
    *out_milliseconds = (uint64_t)(uint32_t)(GetTickCount() - info.dwTime);
    return REACH_OK;
}

static reach_result reach_power_session_system_awake_required(reach_power_session *session,
                                                              int32_t *out_required)
{
    (void)session;
    REACH_ASSERT(out_required != nullptr);
    if (out_required == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }
    ULONG state = 0;
    if (CallNtPowerInformation(SystemExecutionState, nullptr, 0, &state, sizeof(state)) != 0)
    {
        return REACH_ERROR;
    }
    *out_required = (state & (ES_SYSTEM_REQUIRED | ES_DISPLAY_REQUIRED)) != 0;
    return REACH_OK;
}

static uint64_t reach_power_session_now_milliseconds(reach_power_session *session)
{
    (void)session;
    return (uint64_t)GetTickCount64();
}

static uint64_t reach_power_session_awake_milliseconds(reach_power_session *session)
{
    (void)session;
    ULONGLONG ticks = 0;
    (void)QueryUnbiasedInterruptTime(&ticks);
    return (uint64_t)(ticks / 10000u);
}

static ULONG CALLBACK reach_power_session_suspend_resume(void *context, ULONG type, void *setting)
{
    (void)setting;
    if (type != PBT_APMRESUMEAUTOMATIC && type != PBT_APMRESUMESUSPEND &&
        type != PBT_APMRESUMECRITICAL)
    {
        return ERROR_SUCCESS;
    }
    auto *session = static_cast<reach_power_session *>(context);
    std::lock_guard<std::mutex> lock(session->resume_mutex);
    if (session->resumed != nullptr)
    {
        session->resumed(session->resumed_user);
    }
    return ERROR_SUCCESS;
}

static void reach_power_session_stop_watching_resume(reach_power_session *session)
{
    if (session == nullptr)
    {
        return;
    }
    {
        std::lock_guard<std::mutex> lock(session->resume_mutex);
        session->resumed = nullptr;
        session->resumed_user = nullptr;
    }
    if (session->resume_registration != nullptr)
    {
        (void)PowerUnregisterSuspendResumeNotification(session->resume_registration);
        session->resume_registration = nullptr;
    }
}

static reach_result
reach_power_session_start_watching_resume(reach_power_session *session,
                                          reach_power_session_resumed_on_worker resumed, void *user)
{
    if (session == nullptr || resumed == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }
    reach_power_session_stop_watching_resume(session);
    {
        std::lock_guard<std::mutex> lock(session->resume_mutex);
        session->resumed = resumed;
        session->resumed_user = user;
    }
    DEVICE_NOTIFY_SUBSCRIBE_PARAMETERS parameters = {};
    parameters.Callback = reach_power_session_suspend_resume;
    parameters.Context = session;
    if (PowerRegisterSuspendResumeNotification(DEVICE_NOTIFY_CALLBACK, &parameters,
                                               &session->resume_registration) != ERROR_SUCCESS)
    {
        session->resume_registration = nullptr;
        reach_power_session_stop_watching_resume(session);
        return REACH_ERROR;
    }
    return REACH_OK;
}

static ULONG CALLBACK reach_power_session_display_state(void *context, ULONG type, void *setting)
{
    const auto *state = static_cast<const POWERBROADCAST_SETTING *>(setting);
    if (type != PBT_POWERSETTINGCHANGE || state == nullptr ||
        !IsEqualGUID(state->PowerSetting, GUID_CONSOLE_DISPLAY_STATE) ||
        state->DataLength < sizeof(DWORD))
    {
        return ERROR_SUCCESS;
    }
    const DWORD value = *reinterpret_cast<const DWORD *>(state->Data);
    auto *session = static_cast<reach_power_session *>(context);
    std::lock_guard<std::mutex> lock(session->display_mutex);
    if (session->display_changed != nullptr)
    {
        session->display_changed(session->display_user, value != 0);
    }
    return ERROR_SUCCESS;
}

static void reach_power_session_stop_watching_display(reach_power_session *session)
{
    if (session == nullptr)
    {
        return;
    }
    {
        std::lock_guard<std::mutex> lock(session->display_mutex);
        session->display_changed = nullptr;
        session->display_user = nullptr;
    }
    if (session->display_registration != nullptr)
    {
        (void)PowerSettingUnregisterNotification(session->display_registration);
        session->display_registration = nullptr;
    }
}

static reach_result reach_power_session_start_watching_display(
    reach_power_session *session, reach_power_session_display_changed_on_worker display_changed,
    void *user)
{
    if (session == nullptr || display_changed == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }
    reach_power_session_stop_watching_display(session);
    {
        std::lock_guard<std::mutex> lock(session->display_mutex);
        session->display_changed = display_changed;
        session->display_user = user;
    }
    DEVICE_NOTIFY_SUBSCRIBE_PARAMETERS parameters = {};
    parameters.Callback = reach_power_session_display_state;
    parameters.Context = session;
    if (PowerSettingRegisterNotification(&GUID_CONSOLE_DISPLAY_STATE, DEVICE_NOTIFY_CALLBACK,
                                         &parameters,
                                         &session->display_registration) != ERROR_SUCCESS)
    {
        session->display_registration = nullptr;
        reach_power_session_stop_watching_display(session);
        return REACH_ERROR;
    }
    return REACH_OK;
}

static void reach_power_session_destroy(reach_power_session *session)
{
    reach_power_session_stop_watching_display(session);
    reach_power_session_stop_watching_resume(session);
    delete session;
}

reach_result reach_windows_create_power_session(reach_power_session_port *out_port)
{
    if (out_port == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }

    *out_port = {};
    reach_power_session *session = new (std::nothrow) reach_power_session();
    if (session == nullptr)
    {
        return REACH_ERROR;
    }

    out_port->session = session;
    out_port->ops.screen_off = reach_power_session_screen_off;
    out_port->ops.lock = reach_power_session_lock;
    out_port->ops.sleep = reach_power_session_sleep;
    out_port->ops.restart = reach_power_session_restart;
    out_port->ops.shutdown = reach_power_session_shutdown;
    out_port->ops.sign_out = reach_power_session_sign_out;
    out_port->ops.input_idle_milliseconds = reach_power_session_input_idle_milliseconds;
    out_port->ops.system_awake_required = reach_power_session_system_awake_required;
    out_port->ops.now_milliseconds = reach_power_session_now_milliseconds;
    out_port->ops.awake_milliseconds = reach_power_session_awake_milliseconds;
    out_port->ops.start_watching_resume = reach_power_session_start_watching_resume;
    out_port->ops.stop_watching_resume = reach_power_session_stop_watching_resume;
    out_port->ops.start_watching_display = reach_power_session_start_watching_display;
    out_port->ops.stop_watching_display = reach_power_session_stop_watching_display;
    out_port->ops.destroy = reach_power_session_destroy;
    return REACH_OK;
}
