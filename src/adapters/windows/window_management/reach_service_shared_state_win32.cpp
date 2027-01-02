#include "reach/adapters/windows/reach_service_shared_state.h"

#include <windows.h>
#include <sddl.h>

#include <atomic>
#include "reach/support/buffer_capacity.h"
#include <cwchar>
#include <vector>
#include <cstring>
#include <memory>
#include <new>
#include <type_traits>

static const size_t REACH_SHARED_MAX_SUBSCRIBERS = 4;

static_assert(std::is_trivial<reach_service_shared_state>::value);
static_assert(std::is_standard_layout<reach_service_shared_state>::value);
static_assert(std::is_trivial<reach_service_placement_queue>::value);
static_assert(std::is_standard_layout<reach_service_placement_queue>::value);

struct reach_shared_reader_subscriber
{
    reach_service_shared_reader_callback_on_worker callback;
    void *user;
};

struct reach_shared_window_mapping
{
    HANDLE mapping = nullptr;
    reach_service_window_snapshot *view = nullptr;
    uint64_t id = 0;
    uint32_t capacity = 0;

    void close()
    {
        if (view != nullptr)
            UnmapViewOfFile(view);
        if (mapping != nullptr)
            CloseHandle(mapping);
        view = nullptr;
        mapping = nullptr;
        id = 0;
        capacity = 0;
    }

    bool bind(HANDLE handle, DWORD access, uint64_t next_id, uint32_t count)
    {
        if (!handle)
            return false;
        auto *data = static_cast<reach_service_window_snapshot *>(MapViewOfFile(
            handle, access, 0, 0, (size_t)count * sizeof(reach_service_window_snapshot)));
        if (!data)
        {
            CloseHandle(handle);
            return false;
        }
        close();
        mapping = handle;
        view = data;
        id = next_id;
        capacity = count;
        return true;
    }

    ~reach_shared_window_mapping()
    {
        close();
    }
};

static void reach_shared_window_mapping_name(wchar_t (&name)[128], uint32_t pid, uint64_t id)
{
    swprintf_s(name, L"%ls.Windows.%lu.%llu", REACH_SERVICE_STATE_NAME, (unsigned long)pid,
               (unsigned long long)id);
}

struct reach_shared_reader_session
{
    reach_shared_window_mapping windows;
    std::vector<reach_service_window_snapshot> pending;
    uint64_t accepted_window_sequence = 0;
    HANDLE stop_event = nullptr;
    HANDLE mapping = nullptr;
    HANDLE update_event = nullptr;
    HANDLE writer_process = nullptr;
    const reach_service_shared_state *view = nullptr;
    DWORD writer_pid = 0;
    std::atomic<int32_t> stopped{0};

    void close_mapping()
    {
        windows.close();
        pending.clear();
        accepted_window_sequence = 0;
        if (writer_process != nullptr)
        {
            CloseHandle(writer_process);
            writer_process = nullptr;
            writer_pid = 0;
        }
        if (view != nullptr)
        {
            UnmapViewOfFile(view);
            view = nullptr;
        }
        if (mapping != nullptr)
        {
            CloseHandle(mapping);
            mapping = nullptr;
        }
        if (update_event != nullptr)
        {
            CloseHandle(update_event);
            update_event = nullptr;
        }
    }

    ~reach_shared_reader_session()
    {
        close_mapping();
        if (stop_event != nullptr)
        {
            CloseHandle(stop_event);
            stop_event = nullptr;
        }
    }
};

struct reach_shared_reader
{
    HANDLE thread;
    std::shared_ptr<reach_shared_reader_session> session;
    CRITICAL_SECTION lock;
    int32_t lock_initialized;
    int32_t connected;
    uint64_t last_window_sequence;
    uint64_t last_hotkey_sequence;
    uint64_t last_game_mode_sequence;
    uint64_t last_manipulation_sequence;
    reach_service_shared_state cache;
    std::vector<reach_service_window_snapshot> windows;
    reach_shared_reader_subscriber subscribers[REACH_SHARED_MAX_SUBSCRIBERS];
    SRWLOCK placements_lock;
    HANDLE placements_mapping;
    HANDLE placements_event;
    HANDLE placements_drained_event;
    reach_service_placement_queue *placements_view;
};

struct reach_shared_writer
{
    SRWLOCK publish_lock;
    HANDLE mapping;
    HANDLE update_event;
    reach_service_shared_state *view;
    HANDLE placements_mapping;
    HANDLE placements_event;
    HANDLE placements_drained_event;
    reach_service_placement_queue *placements_view;
    uint64_t next_hotkey_event;
    reach_shared_window_mapping windows;
};

static reach_shared_reader g_reader = {};
static reach_shared_writer g_writer = {SRWLOCK_INIT};

static SECURITY_ATTRIBUTES reach_shared_security(PSECURITY_DESCRIPTOR *sd)
{
    *sd = nullptr;
    SECURITY_ATTRIBUTES attributes = {};
    attributes.nLength = sizeof(attributes);
    attributes.bInheritHandle = FALSE;

    const wchar_t *sddl = L"D:P(A;;GA;;;IU)(A;;GA;;;SY)(A;;GA;;;BA)";
    if (ConvertStringSecurityDescriptorToSecurityDescriptorW(sddl, SDDL_REVISION_1, sd, nullptr))
    {
        attributes.lpSecurityDescriptor = *sd;
    }

    return attributes;
}

static void reach_shared_reader_lock(void)
{
    if (g_reader.lock_initialized)
    {
        EnterCriticalSection(&g_reader.lock);
    }
}

static void reach_shared_reader_unlock(void)
{
    if (g_reader.lock_initialized)
    {
        LeaveCriticalSection(&g_reader.lock);
    }
}

static void reach_shared_reader_dispatch(reach_service_shared_reader_event event)
{
    reach_shared_reader_subscriber subscribers[REACH_SHARED_MAX_SUBSCRIBERS] = {};
    reach_shared_reader_lock();
    for (size_t index = 0; index < REACH_SHARED_MAX_SUBSCRIBERS; ++index)
    {
        subscribers[index] = g_reader.subscribers[index];
    }
    reach_shared_reader_unlock();

    for (size_t index = 0; index < REACH_SHARED_MAX_SUBSCRIBERS; ++index)
    {
        if (subscribers[index].user != nullptr && subscribers[index].callback != nullptr)
        {
            subscribers[index].callback(subscribers[index].user, event);
        }
    }
}

static void reach_shared_reader_close_placements_mapping(void)
{
    AcquireSRWLockExclusive(&g_reader.placements_lock);
    if (g_reader.placements_view != nullptr)
    {
        UnmapViewOfFile(g_reader.placements_view);
        g_reader.placements_view = nullptr;
    }
    if (g_reader.placements_mapping != nullptr)
    {
        CloseHandle(g_reader.placements_mapping);
        g_reader.placements_mapping = nullptr;
    }
    if (g_reader.placements_event != nullptr)
    {
        CloseHandle(g_reader.placements_event);
        g_reader.placements_event = nullptr;
    }
    if (g_reader.placements_drained_event != nullptr)
    {
        CloseHandle(g_reader.placements_drained_event);
        g_reader.placements_drained_event = nullptr;
    }
    ReleaseSRWLockExclusive(&g_reader.placements_lock);
}

static void reach_shared_reader_close_mapping(reach_shared_reader_session *session)
{
    reach_shared_reader_close_placements_mapping();
    if (session != nullptr)
    {
        session->close_mapping();
    }
}

static void reach_shared_reader_accept_writer_pid(reach_shared_reader_session *session,
                                                  DWORD writer_pid)
{
    if (session == nullptr || writer_pid == 0 || writer_pid == GetCurrentProcessId())
    {
        return;
    }
    if (session->writer_process != nullptr && session->writer_pid == writer_pid)
    {
        return;
    }
    if (session->writer_process != nullptr)
    {
        CloseHandle(session->writer_process);
        session->writer_process = nullptr;
        session->writer_pid = 0;
    }

    HANDLE process = OpenProcess(SYNCHRONIZE, FALSE, writer_pid);
    if (process != nullptr)
    {
        session->writer_process = process;
        session->writer_pid = writer_pid;
    }
}

static int32_t reach_shared_reader_open_mapping(reach_shared_reader_session *session)
{
    if (session == nullptr)
    {
        return 0;
    }
    if (session->view != nullptr && session->update_event != nullptr)
    {
        return 1;
    }

    reach_shared_reader_close_mapping(session);
    session->mapping = OpenFileMappingW(FILE_MAP_READ, FALSE, REACH_SERVICE_STATE_NAME);
    if (session->mapping == nullptr)
    {
        return 0;
    }

    session->view = static_cast<const reach_service_shared_state *>(
        MapViewOfFile(session->mapping, FILE_MAP_READ, 0, 0, sizeof(reach_service_shared_state)));
    if (session->view == nullptr)
    {
        reach_shared_reader_close_mapping(session);
        return 0;
    }

    session->update_event = OpenEventW(SYNCHRONIZE, FALSE, REACH_SERVICE_UPDATE_EVENT_NAME);
    if (session->update_event == nullptr)
    {
        reach_shared_reader_close_mapping(session);
        return 0;
    }

    return 1;
}

static bool reach_shared_reader_copy_windows(reach_shared_reader_session *session,
                                             const reach_service_shared_state &state)
{
    if (state.window_count > state.window_capacity ||
        state.window_capacity > SIZE_MAX / sizeof(reach_service_window_snapshot))
        return false;
    if (session->accepted_window_sequence == state.window_sequence)
        return true;
    auto &mapping = session->windows;
    if (state.window_count == 0)
    {
        mapping.close();
        std::vector<reach_service_window_snapshot>().swap(session->pending);
        return true;
    }
    if (mapping.id != state.window_mapping_id || mapping.capacity != state.window_capacity)
    {
        wchar_t name[128];
        reach_shared_window_mapping_name(name, state.writer_pid, state.window_mapping_id);
        if (!mapping.bind(OpenFileMappingW(FILE_MAP_READ, FALSE, name), FILE_MAP_READ,
                          state.window_mapping_id, state.window_capacity))
            return false;
    }
    if (state.window_count <= session->pending.capacity() / 4)
        std::vector<reach_service_window_snapshot>().swap(session->pending);
    session->pending.assign(mapping.view, mapping.view + state.window_count);
    return true;
}

static int32_t reach_shared_reader_copy_from_view(reach_shared_reader_session *session,
                                                  reach_service_shared_state *out_state)
{
    if (session == nullptr || session->view == nullptr || out_state == nullptr)
    {
        return 0;
    }

    for (int attempt = 0; attempt < 6; ++attempt)
    {
        uint64_t before = session->view->publish_sequence;
        if ((before & 1u) != 0)
        {
            Sleep(0);
            continue;
        }

        MemoryBarrier();
        *out_state = *session->view;
        if (out_state->version != reach_service_protocol_version() ||
            out_state->layout_size != sizeof(reach_service_shared_state) ||
            !reach_shared_reader_copy_windows(session, *out_state))
            continue;
        MemoryBarrier();
        uint64_t after = session->view->publish_sequence;
        if (before == after && (after & 1u) == 0)
        {
            return 1;
        }
    }

    return 0;
}

static void reach_shared_reader_set_disconnected(reach_shared_reader_session *session)
{
    if (session == nullptr || session->stopped.load() != 0)
    {
        if (session != nullptr)
        {
            session->close_mapping();
        }
        return;
    }

    int32_t was_connected = 0;
    reach_shared_reader_lock();
    was_connected = g_reader.connected;
    g_reader.connected = 0;
    std::vector<reach_service_window_snapshot>().swap(g_reader.windows);
    std::memset(&g_reader.cache, 0, sizeof(g_reader.cache));
    g_reader.last_window_sequence = 0;
    g_reader.last_hotkey_sequence = 0;
    g_reader.last_game_mode_sequence = 0;
    g_reader.last_manipulation_sequence = 0;
    reach_shared_reader_unlock();

    reach_shared_reader_close_mapping(session);
    if (was_connected)
    {
        reach_shared_reader_dispatch(REACH_SERVICE_SHARED_EVENT_DISCONNECTED);
    }
}

static void reach_shared_reader_accept_state(reach_shared_reader_session *session,
                                             const reach_service_shared_state *state)
{
    if (session == nullptr || state == nullptr || session->stopped.load() != 0)
    {
        return;
    }

    reach_shared_reader_accept_writer_pid(session, state->writer_pid);

    int32_t became_connected = 0;
    int32_t windows_changed = 0;
    int32_t hotkeys_changed = 0;
    int32_t game_mode_changed = 0;
    int32_t manipulation_changed = 0;

    reach_shared_reader_lock();
    if (session->stopped.load() != 0)
    {
        reach_shared_reader_unlock();
        return;
    }
    if (!g_reader.connected)
    {
        became_connected = 1;
    }
    g_reader.connected = 1;
    windows_changed = state->window_sequence != g_reader.last_window_sequence;
    hotkeys_changed = state->hotkey_sequence != g_reader.last_hotkey_sequence;
    game_mode_changed = state->game_mode_sequence != g_reader.last_game_mode_sequence;
    manipulation_changed = state->manipulation_sequence != g_reader.last_manipulation_sequence;
    if (windows_changed)
    {
        g_reader.windows.swap(session->pending);
        if (g_reader.windows.size() <= session->pending.capacity() / 4)
            std::vector<reach_service_window_snapshot>().swap(session->pending);
        session->accepted_window_sequence = state->window_sequence;
    }
    g_reader.cache = *state;
    g_reader.last_window_sequence = state->window_sequence;
    g_reader.last_hotkey_sequence = state->hotkey_sequence;
    g_reader.last_game_mode_sequence = state->game_mode_sequence;
    g_reader.last_manipulation_sequence = state->manipulation_sequence;
    reach_shared_reader_unlock();

    if (became_connected)
    {
        reach_shared_reader_dispatch(REACH_SERVICE_SHARED_EVENT_CONNECTED);
    }
    if (windows_changed)
    {
        reach_shared_reader_dispatch(REACH_SERVICE_SHARED_EVENT_WINDOWS_CHANGED);
    }
    if (hotkeys_changed)
    {
        reach_shared_reader_dispatch(REACH_SERVICE_SHARED_EVENT_HOTKEYS_CHANGED);
    }
    if (game_mode_changed)
    {
        reach_shared_reader_dispatch(REACH_SERVICE_SHARED_EVENT_GAME_MODE_CHANGED);
    }
    if (manipulation_changed)
    {
        reach_shared_reader_dispatch(REACH_SERVICE_SHARED_EVENT_WINDOW_MANIPULATION_CHANGED);
    }
}

static DWORD WINAPI reach_shared_reader_thread(void *param)
{
    auto *session_holder = static_cast<std::shared_ptr<reach_shared_reader_session> *>(param);
    std::shared_ptr<reach_shared_reader_session> session;
    if (session_holder != nullptr)
    {
        session = std::move(*session_holder);
        delete session_holder;
    }
    if (session == nullptr || session->stop_event == nullptr)
    {
        return 0;
    }

    for (;;)
    {
        if (session->stopped.load() != 0 ||
            WaitForSingleObject(session->stop_event, 0) == WAIT_OBJECT_0)
        {
            session->close_mapping();
            return 0;
        }

        if (!reach_shared_reader_open_mapping(session.get()))
        {
            reach_shared_reader_set_disconnected(session.get());
            WaitForSingleObject(session->stop_event, 500);
            continue;
        }

        reach_service_shared_state state;
        const bool copied = reach_shared_reader_copy_from_view(session.get(), &state) != 0;
        if (copied)
        {
            reach_shared_reader_accept_state(session.get(), &state);
        }

        HANDLE handles[3] = {session->stop_event, session->update_event, session->writer_process};
        DWORD handle_count = session->writer_process != nullptr ? 3u : 2u;
        const DWORD timeout = copied && session->writer_process != nullptr ? INFINITE : 1000;
        DWORD wait = WaitForMultipleObjects(handle_count, handles, FALSE, timeout);
        if (wait == WAIT_OBJECT_0 || session->stopped.load() != 0)
        {
            session->close_mapping();
            return 0;
        }
        if (handle_count == 3u && wait == WAIT_OBJECT_0 + 2)
        {
            reach_shared_reader_set_disconnected(session.get());
            continue;
        }
        if (wait != WAIT_OBJECT_0 + 1 && wait != WAIT_TIMEOUT)
        {
            reach_shared_reader_set_disconnected(session.get());
        }
    }
}

static reach_result reach_shared_reader_ensure_started(void)
{
    if (!g_reader.lock_initialized)
    {
        InitializeCriticalSection(&g_reader.lock);
        g_reader.lock_initialized = 1;
    }
    if (g_reader.thread != nullptr && g_reader.session != nullptr)
    {
        return REACH_OK;
    }

    auto session = std::shared_ptr<reach_shared_reader_session>(new (std::nothrow)
                                                                    reach_shared_reader_session());
    if (session == nullptr)
    {
        return REACH_ERROR;
    }
    session->stop_event = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    if (session->stop_event == nullptr)
    {
        return REACH_ERROR;
    }

    auto *thread_session = new (std::nothrow) std::shared_ptr<reach_shared_reader_session>(session);
    if (thread_session == nullptr)
    {
        return REACH_ERROR;
    }

    HANDLE thread =
        CreateThread(nullptr, 0, reach_shared_reader_thread, thread_session, 0, nullptr);
    if (thread == nullptr)
    {
        delete thread_session;
        return REACH_ERROR;
    }

    g_reader.session = std::move(session);
    g_reader.thread = thread;
    return REACH_OK;
}

static int32_t reach_shared_reader_has_subscribers(void)
{
    for (size_t index = 0; index < REACH_SHARED_MAX_SUBSCRIBERS; ++index)
    {
        if (g_reader.subscribers[index].user != nullptr)
        {
            return 1;
        }
    }
    return 0;
}

static void reach_shared_reader_stop_if_unused(void)
{
    int32_t has_subscribers = 0;
    reach_shared_reader_lock();
    has_subscribers = reach_shared_reader_has_subscribers();
    reach_shared_reader_unlock();
    if (has_subscribers)
    {
        return;
    }

    std::shared_ptr<reach_shared_reader_session> session = std::move(g_reader.session);
    if (session != nullptr)
    {
        session->stopped.store(1);
        if (session->stop_event != nullptr)
        {
            SetEvent(session->stop_event);
        }
    }
    if (g_reader.thread != nullptr)
    {
        WaitForSingleObject(g_reader.thread, 1000);
        CloseHandle(g_reader.thread);
        g_reader.thread = nullptr;
    }
    reach_shared_reader_close_placements_mapping();

    reach_shared_reader_lock();
    g_reader.connected = 0;
    std::vector<reach_service_window_snapshot>().swap(g_reader.windows);
    std::memset(&g_reader.cache, 0, sizeof(g_reader.cache));
    g_reader.last_window_sequence = 0;
    g_reader.last_hotkey_sequence = 0;
    g_reader.last_game_mode_sequence = 0;
    g_reader.last_manipulation_sequence = 0;
    reach_shared_reader_unlock();
}

reach_result
reach_service_shared_reader_subscribe(reach_service_shared_reader_callback_on_worker callback,
                                      void *user)
{
    if (callback == nullptr || user == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }

    if (reach_shared_reader_ensure_started() != REACH_OK)
    {
        return REACH_ERROR;
    }

    reach_shared_reader_lock();
    size_t slot = REACH_SHARED_MAX_SUBSCRIBERS;
    for (size_t index = 0; index < REACH_SHARED_MAX_SUBSCRIBERS; ++index)
    {
        if (g_reader.subscribers[index].user == user)
        {
            slot = index;
            break;
        }
        if (slot == REACH_SHARED_MAX_SUBSCRIBERS && g_reader.subscribers[index].user == nullptr)
        {
            slot = index;
        }
    }
    if (slot == REACH_SHARED_MAX_SUBSCRIBERS)
    {
        reach_shared_reader_unlock();
        return REACH_ERROR;
    }
    g_reader.subscribers[slot].callback = callback;
    g_reader.subscribers[slot].user = user;
    reach_shared_reader_unlock();
    return REACH_OK;
}

void reach_service_shared_reader_unsubscribe(void *user)
{
    if (user == nullptr)
    {
        return;
    }

    reach_shared_reader_lock();
    for (size_t index = 0; index < REACH_SHARED_MAX_SUBSCRIBERS; ++index)
    {
        if (g_reader.subscribers[index].user == user)
        {
            g_reader.subscribers[index] = {};
        }
    }
    reach_shared_reader_unlock();
    reach_shared_reader_stop_if_unused();
}

int32_t reach_service_shared_reader_connected(void)
{
    reach_shared_reader_lock();
    int32_t connected = g_reader.connected;
    reach_shared_reader_unlock();
    return connected;
}

uint32_t reach_service_shared_reader_writer_pid(void)
{
    reach_shared_reader_lock();
    uint32_t pid = g_reader.connected ? g_reader.cache.writer_pid : 0;
    reach_shared_reader_unlock();
    return pid;
}

static int32_t reach_shared_reader_open_placements_locked(void)
{
    if (g_reader.placements_view != nullptr && g_reader.placements_event != nullptr &&
        g_reader.placements_drained_event != nullptr)
    {
        return 1;
    }

    if (g_reader.placements_view != nullptr)
    {
        UnmapViewOfFile(g_reader.placements_view);
        g_reader.placements_view = nullptr;
    }
    if (g_reader.placements_mapping != nullptr)
    {
        CloseHandle(g_reader.placements_mapping);
        g_reader.placements_mapping = nullptr;
    }
    if (g_reader.placements_event != nullptr)
    {
        CloseHandle(g_reader.placements_event);
        g_reader.placements_event = nullptr;
    }
    if (g_reader.placements_drained_event != nullptr)
    {
        CloseHandle(g_reader.placements_drained_event);
        g_reader.placements_drained_event = nullptr;
    }

    g_reader.placements_mapping =
        OpenFileMappingW(FILE_MAP_READ | FILE_MAP_WRITE, FALSE, REACH_SERVICE_PLACEMENTS_NAME);
    if (g_reader.placements_mapping == nullptr)
    {
        return 0;
    }

    g_reader.placements_view = static_cast<reach_service_placement_queue *>(
        MapViewOfFile(g_reader.placements_mapping, FILE_MAP_READ | FILE_MAP_WRITE, 0, 0,
                      sizeof(reach_service_placement_queue)));
    if (g_reader.placements_view == nullptr)
    {
        CloseHandle(g_reader.placements_mapping);
        g_reader.placements_mapping = nullptr;
        return 0;
    }

    g_reader.placements_event =
        OpenEventW(EVENT_MODIFY_STATE, FALSE, REACH_SERVICE_PLACEMENTS_EVENT_NAME);
    if (g_reader.placements_event == nullptr)
    {
        UnmapViewOfFile(g_reader.placements_view);
        g_reader.placements_view = nullptr;
        CloseHandle(g_reader.placements_mapping);
        g_reader.placements_mapping = nullptr;
        return 0;
    }

    g_reader.placements_drained_event =
        OpenEventW(SYNCHRONIZE, FALSE, REACH_SERVICE_PLACEMENTS_DRAINED_EVENT_NAME);
    if (g_reader.placements_drained_event == nullptr)
    {
        CloseHandle(g_reader.placements_event);
        g_reader.placements_event = nullptr;
        UnmapViewOfFile(g_reader.placements_view);
        g_reader.placements_view = nullptr;
        CloseHandle(g_reader.placements_mapping);
        g_reader.placements_mapping = nullptr;
        return 0;
    }

    return 1;
}

static int32_t reach_shared_placements_full_locked(const reach_service_placement_queue *queue)
{
    if (queue == nullptr || queue->ring_count < REACH_SERVICE_PLACEMENT_QUEUE_CAPACITY)
    {
        return 0;
    }
    uint64_t next_seq = queue->next_batch_sequence;
    uint64_t consumed = queue->consumed_batch_sequence;
    return next_seq > consumed + REACH_SERVICE_PLACEMENT_QUEUE_CAPACITY;
}

reach_result
reach_service_shared_publish_placements(const reach_service_window_placement *placements,
                                        uint32_t count)
{
    if (placements == nullptr || count == 0 || count > REACH_SERVICE_MAX_PLACEMENTS)
    {
        return REACH_INVALID_ARGUMENT;
    }
    if (!reach_service_shared_reader_connected())
    {
        return REACH_ERROR;
    }

    ULONGLONG deadline = GetTickCount64() + 250;
    AcquireSRWLockExclusive(&g_reader.placements_lock);
    for (;;)
    {
        if (!reach_shared_reader_open_placements_locked())
        {
            ReleaseSRWLockExclusive(&g_reader.placements_lock);
            return REACH_ERROR;
        }

        reach_service_placement_queue *queue = g_reader.placements_view;
        if (queue->version != reach_service_protocol_version() ||
            queue->layout_size != sizeof(reach_service_placement_queue))
        {
            ReleaseSRWLockExclusive(&g_reader.placements_lock);
            return REACH_ERROR;
        }

        if (!reach_shared_placements_full_locked(queue))
        {
            break;
        }

        ULONGLONG now = GetTickCount64();
        if (now >= deadline || !reach_service_shared_reader_connected())
        {
            ReleaseSRWLockExclusive(&g_reader.placements_lock);
            return REACH_ERROR;
        }

        if (g_reader.placements_event != nullptr)
        {
            SetEvent(g_reader.placements_event);
        }
        HANDLE wait_handle = nullptr;
        if (g_reader.placements_drained_event != nullptr)
        {
            (void)DuplicateHandle(GetCurrentProcess(), g_reader.placements_drained_event,
                                  GetCurrentProcess(), &wait_handle, SYNCHRONIZE, FALSE, 0);
        }
        ReleaseSRWLockExclusive(&g_reader.placements_lock);

        DWORD remaining = static_cast<DWORD>(deadline - now);
        DWORD slice = remaining < 15 ? remaining : 15;
        if (wait_handle != nullptr)
        {
            (void)WaitForSingleObject(wait_handle, slice);
            CloseHandle(wait_handle);
        }
        else
        {
            Sleep(slice < 2 ? slice : 2);
        }

        AcquireSRWLockExclusive(&g_reader.placements_lock);
    }

    reach_service_placement_queue *queue = g_reader.placements_view;

    queue->publish_sequence = queue->publish_sequence + 1;
    MemoryBarrier();

    uint32_t ring_count = queue->ring_count;
    if (ring_count > REACH_SERVICE_PLACEMENT_QUEUE_CAPACITY)
    {
        ring_count = REACH_SERVICE_PLACEMENT_QUEUE_CAPACITY;
    }
    uint32_t slot = 0;
    if (ring_count < REACH_SERVICE_PLACEMENT_QUEUE_CAPACITY)
    {
        slot = (queue->ring_start + ring_count) % REACH_SERVICE_PLACEMENT_QUEUE_CAPACITY;
        queue->ring_count = ring_count + 1;
    }
    else
    {
        slot = queue->ring_start % REACH_SERVICE_PLACEMENT_QUEUE_CAPACITY;
        queue->ring_start = (slot + 1) % REACH_SERVICE_PLACEMENT_QUEUE_CAPACITY;
    }

    uint64_t batch_sequence = queue->next_batch_sequence;
    if (batch_sequence == 0)
    {
        batch_sequence = 1;
    }
    queue->next_batch_sequence = batch_sequence + 1;

    reach_service_placement_batch *batch = &queue->batches[slot];
    batch->batch_sequence = batch_sequence;
    batch->count = count;
    batch->reserved = 0;
    for (uint32_t index = 0; index < count; ++index)
    {
        batch->placements[index] = placements[index];
    }

    MemoryBarrier();
    queue->publish_sequence = queue->publish_sequence + 1;
    HANDLE event = g_reader.placements_event;
    if (event != nullptr)
    {
        SetEvent(event);
    }
    ReleaseSRWLockExclusive(&g_reader.placements_lock);
    return REACH_OK;
}

reach_result reach_service_shared_set_window_hidden(uint64_t window, int32_t hidden)
{
    if (window == 0)
    {
        return REACH_INVALID_ARGUMENT;
    }
    if (!reach_service_shared_reader_connected())
    {
        return REACH_ERROR;
    }
    AcquireSRWLockExclusive(&g_reader.placements_lock);
    reach_service_placement_queue *queue =
        reach_shared_reader_open_placements_locked() ? g_reader.placements_view : nullptr;
    reach_result result = REACH_ERROR;
    if (queue != nullptr && queue->version == reach_service_protocol_version() &&
        queue->layout_size == sizeof(reach_service_placement_queue))
    {
        const uint64_t wanted = hidden ? 0 : window;
        for (volatile uint64_t &entry : queue->hidden_windows)
        {
            if (entry == wanted)
            {
                entry = hidden ? window : 0;
                result = REACH_OK;
                break;
            }
        }
        MemoryBarrier();
    }
    ReleaseSRWLockExclusive(&g_reader.placements_lock);
    return result;
}

reach_result reach_service_shared_publish_press_areas(const reach_service_press_area *areas,
                                                      uint32_t count)
{
    if ((areas == nullptr && count > 0) || count > REACH_SERVICE_MAX_PRESS_AREAS)
    {
        return REACH_INVALID_ARGUMENT;
    }
    if (!reach_service_shared_reader_connected())
    {
        return REACH_ERROR;
    }
    AcquireSRWLockExclusive(&g_reader.placements_lock);
    reach_service_placement_queue *queue =
        reach_shared_reader_open_placements_locked() ? g_reader.placements_view : nullptr;
    reach_result result = REACH_ERROR;
    if (queue != nullptr && queue->version == reach_service_protocol_version() &&
        queue->layout_size == sizeof(reach_service_placement_queue))
    {
        reach_service_press_hold *hold = &queue->press_hold;
        hold->publish_sequence = hold->publish_sequence + 1;
        MemoryBarrier();
        hold->area_count = count;
        for (uint32_t index = 0; index < count; ++index)
        {
            hold->areas[index] = areas[index];
        }
        MemoryBarrier();
        hold->publish_sequence = hold->publish_sequence + 1;
        SetEvent(g_reader.placements_event);
        result = REACH_OK;
    }
    ReleaseSRWLockExclusive(&g_reader.placements_lock);
    return result;
}

reach_result reach_service_shared_copy_windows(reach_service_window_snapshot *windows,
                                               uint32_t max_windows, uint32_t *out_window_count)
{
    if (out_window_count == nullptr || (max_windows > 0 && windows == nullptr))
    {
        return REACH_INVALID_ARGUMENT;
    }

    reach_shared_reader_lock();
    const uint32_t count = (uint32_t)g_reader.windows.size();
    if (count != 0 && count <= max_windows)
        std::memcpy(windows, g_reader.windows.data(), count * sizeof(*windows));
    reach_shared_reader_unlock();

    *out_window_count = count;
    return REACH_OK;
}

reach_result
reach_service_shared_copy_hotkeys_since(uint64_t last_consumed_event,
                                        reach_service_hotkey_record *records, uint32_t max_records,
                                        uint32_t *out_record_count, int32_t *out_missed,
                                        uint64_t *out_first_available, uint64_t *out_last_available)
{
    if (out_record_count == nullptr || out_missed == nullptr ||
        (max_records > 0 && records == nullptr))
    {
        return REACH_INVALID_ARGUMENT;
    }

    reach_shared_reader_lock();
    uint32_t queue_count = g_reader.cache.hotkey_queue_count;
    if (queue_count > REACH_SERVICE_HOTKEY_QUEUE_CAPACITY)
    {
        queue_count = REACH_SERVICE_HOTKEY_QUEUE_CAPACITY;
    }
    uint64_t first = g_reader.cache.first_hotkey_event_number;
    uint64_t last = g_reader.cache.last_hotkey_event_number;
    int32_t missed = queue_count > 0 && last_consumed_event != 0 && last_consumed_event + 1 < first;
    uint64_t next = missed ? first : last_consumed_event + 1;
    uint32_t out_count = 0;

    for (uint32_t offset = 0; offset < queue_count && out_count < max_records; ++offset)
    {
        uint32_t index =
            (g_reader.cache.hotkey_queue_start + offset) % REACH_SERVICE_HOTKEY_QUEUE_CAPACITY;
        const reach_service_hotkey_record &record = g_reader.cache.hotkeys[index];
        if (record.event_number >= next)
        {
            records[out_count++] = record;
        }
    }
    reach_shared_reader_unlock();

    *out_record_count = out_count;
    *out_missed = missed;
    if (out_first_available != nullptr)
    {
        *out_first_available = first;
    }
    if (out_last_available != nullptr)
    {
        *out_last_available = last;
    }
    return REACH_OK;
}

reach_result reach_service_shared_copy_game_mode(int32_t *out_active)
{
    if (out_active == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }

    reach_shared_reader_lock();
    *out_active = g_reader.cache.game_mode_active ? 1 : 0;
    reach_shared_reader_unlock();
    return REACH_OK;
}

reach_result
reach_service_shared_copy_window_manipulation(reach_service_window_manipulation *out_manipulation)
{
    if (out_manipulation == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }

    reach_shared_reader_lock();
    *out_manipulation = g_reader.cache.manipulation;
    reach_shared_reader_unlock();
    return REACH_OK;
}

int32_t reach_service_shared_window_hidden(uint64_t window)
{
    if (g_writer.placements_view == nullptr || window == 0)
    {
        return 0;
    }
    for (const volatile uint64_t &entry : g_writer.placements_view->hidden_windows)
    {
        if (entry == window)
        {
            return 1;
        }
    }
    return 0;
}

uint64_t reach_service_shared_copy_press_areas(reach_service_press_area *out_areas,
                                               uint32_t max_areas, uint32_t *out_count)
{
    if (g_writer.placements_view == nullptr || out_areas == nullptr || out_count == nullptr)
    {
        return 0;
    }
    const reach_service_press_hold *hold = &g_writer.placements_view->press_hold;
    const uint64_t sequence = hold->publish_sequence;
    MemoryBarrier();
    uint32_t count = hold->area_count;
    count = count < max_areas ? count : max_areas;
    count = count < REACH_SERVICE_MAX_PRESS_AREAS ? count : REACH_SERVICE_MAX_PRESS_AREAS;
    for (uint32_t index = 0; index < count; ++index)
    {
        out_areas[index] = hold->areas[index];
    }
    MemoryBarrier();
    *out_count = count;
    return (sequence & 1) == 0 && sequence == hold->publish_sequence ? sequence : 0;
}

reach_result reach_service_shared_writer_start(void)
{
    if (g_writer.view != nullptr)
    {
        return REACH_OK;
    }

    PSECURITY_DESCRIPTOR descriptor = nullptr;
    SECURITY_ATTRIBUTES security = reach_shared_security(&descriptor);
    g_writer.mapping = CreateFileMappingW(
        INVALID_HANDLE_VALUE, security.lpSecurityDescriptor != nullptr ? &security : nullptr,
        PAGE_READWRITE, 0, sizeof(reach_service_shared_state), REACH_SERVICE_STATE_NAME);
    if (descriptor != nullptr)
    {
        LocalFree(descriptor);
    }
    if (g_writer.mapping == nullptr)
    {
        return REACH_ERROR;
    }

    g_writer.view = static_cast<reach_service_shared_state *>(
        MapViewOfFile(g_writer.mapping, FILE_MAP_WRITE, 0, 0, sizeof(reach_service_shared_state)));
    if (g_writer.view == nullptr)
    {
        reach_service_shared_writer_stop();
        return REACH_ERROR;
    }

    descriptor = nullptr;
    security = reach_shared_security(&descriptor);
    g_writer.update_event =
        CreateEventW(security.lpSecurityDescriptor != nullptr ? &security : nullptr, FALSE, FALSE,
                     REACH_SERVICE_UPDATE_EVENT_NAME);
    if (descriptor != nullptr)
    {
        LocalFree(descriptor);
    }
    if (g_writer.update_event == nullptr)
    {
        reach_service_shared_writer_stop();
        return REACH_ERROR;
    }

    g_writer.next_hotkey_event = 1;
    std::memset(g_writer.view, 0, sizeof(*g_writer.view));
    g_writer.view->version = reach_service_protocol_version();
    g_writer.view->layout_size = sizeof(reach_service_shared_state);
    g_writer.view->writer_pid = GetCurrentProcessId();
    g_writer.view->publish_sequence = 2;

    descriptor = nullptr;
    security = reach_shared_security(&descriptor);
    g_writer.placements_mapping = CreateFileMappingW(
        INVALID_HANDLE_VALUE, security.lpSecurityDescriptor != nullptr ? &security : nullptr,
        PAGE_READWRITE, 0, sizeof(reach_service_placement_queue), REACH_SERVICE_PLACEMENTS_NAME);
    if (descriptor != nullptr)
    {
        LocalFree(descriptor);
    }
    if (g_writer.placements_mapping == nullptr)
    {
        reach_service_shared_writer_stop();
        return REACH_ERROR;
    }

    g_writer.placements_view = static_cast<reach_service_placement_queue *>(
        MapViewOfFile(g_writer.placements_mapping, FILE_MAP_READ | FILE_MAP_WRITE, 0, 0,
                      sizeof(reach_service_placement_queue)));
    if (g_writer.placements_view == nullptr)
    {
        reach_service_shared_writer_stop();
        return REACH_ERROR;
    }

    descriptor = nullptr;
    security = reach_shared_security(&descriptor);
    g_writer.placements_event =
        CreateEventW(security.lpSecurityDescriptor != nullptr ? &security : nullptr, FALSE, FALSE,
                     REACH_SERVICE_PLACEMENTS_EVENT_NAME);
    if (descriptor != nullptr)
    {
        LocalFree(descriptor);
    }
    if (g_writer.placements_event == nullptr)
    {
        reach_service_shared_writer_stop();
        return REACH_ERROR;
    }

    descriptor = nullptr;
    security = reach_shared_security(&descriptor);
    g_writer.placements_drained_event =
        CreateEventW(security.lpSecurityDescriptor != nullptr ? &security : nullptr, FALSE, FALSE,
                     REACH_SERVICE_PLACEMENTS_DRAINED_EVENT_NAME);
    if (descriptor != nullptr)
    {
        LocalFree(descriptor);
    }
    if (g_writer.placements_drained_event == nullptr)
    {
        reach_service_shared_writer_stop();
        return REACH_ERROR;
    }

    std::memset(g_writer.placements_view, 0, sizeof(*g_writer.placements_view));
    g_writer.placements_view->version = reach_service_protocol_version();
    g_writer.placements_view->layout_size = sizeof(reach_service_placement_queue);
    g_writer.placements_view->next_batch_sequence = 1;
    g_writer.placements_view->consumed_batch_sequence = 0;
    g_writer.placements_view->publish_sequence = 2;

    SetEvent(g_writer.update_event);
    return REACH_OK;
}

void reach_service_shared_writer_stop(void)
{
    g_writer.windows.close();
    if (g_writer.placements_view != nullptr)
    {
        UnmapViewOfFile(g_writer.placements_view);
        g_writer.placements_view = nullptr;
    }
    if (g_writer.placements_mapping != nullptr)
    {
        CloseHandle(g_writer.placements_mapping);
        g_writer.placements_mapping = nullptr;
    }
    if (g_writer.placements_event != nullptr)
    {
        CloseHandle(g_writer.placements_event);
        g_writer.placements_event = nullptr;
    }
    if (g_writer.placements_drained_event != nullptr)
    {
        CloseHandle(g_writer.placements_drained_event);
        g_writer.placements_drained_event = nullptr;
    }
    if (g_writer.view != nullptr)
    {
        UnmapViewOfFile(g_writer.view);
        g_writer.view = nullptr;
    }
    if (g_writer.mapping != nullptr)
    {
        CloseHandle(g_writer.mapping);
        g_writer.mapping = nullptr;
    }
    if (g_writer.update_event != nullptr)
    {
        CloseHandle(g_writer.update_event);
        g_writer.update_event = nullptr;
    }
}

static void reach_shared_writer_begin_publish(void)
{
    AcquireSRWLockExclusive(&g_writer.publish_lock);
    g_writer.view->publish_sequence = g_writer.view->publish_sequence + 1;
}

static void reach_shared_writer_end_publish(void)
{
    g_writer.view->publish_sequence = g_writer.view->publish_sequence + 1;
    ReleaseSRWLockExclusive(&g_writer.publish_lock);
    if (g_writer.update_event != nullptr)
    {
        SetEvent(g_writer.update_event);
    }
}

static int32_t reach_shared_window_snapshot_equal(const reach_service_window_snapshot *a,
                                                  const reach_service_window_snapshot *b)
{
    if (a == nullptr || b == nullptr)
    {
        return 0;
    }

    return a->window == b->window && a->process_id == b->process_id &&
           a->thread_id == b->thread_id && a->kind == b->kind &&
           a->include_in_switcher == b->include_in_switcher && a->visible == b->visible &&
           a->iconic == b->iconic && a->cloaked == b->cloaked && a->focused == b->focused &&
           a->enabled == b->enabled && a->maximized == b->maximized &&
           a->fullscreen == b->fullscreen && a->fullscreen_game == b->fullscreen_game &&
           a->owner_window == b->owner_window && a->topmost == b->topmost &&
           a->behind_desktop == b->behind_desktop && lstrcmpW(a->title, b->title) == 0 &&
           lstrcmpW(a->class_name, b->class_name) == 0 &&
           lstrcmpW(a->process_path, b->process_path) == 0 &&
           lstrcmpW(a->app_user_model_id, b->app_user_model_id) == 0 &&
           a->pinning_prevented == b->pinning_prevented &&
           lstrcmpW(a->relaunch_path, b->relaunch_path) == 0 &&
           lstrcmpW(a->relaunch_icon, b->relaunch_icon) == 0 &&
           lstrcmpW(a->relaunch_arguments, b->relaunch_arguments) == 0 &&
           lstrcmpW(a->integrity, b->integrity) == 0 &&
           lstrcmpW(a->classification_reason, b->classification_reason) == 0;
}

static int32_t reach_shared_windows_equal(const reach_service_window_snapshot *windows,
                                          uint32_t window_count)
{
    if (g_writer.view == nullptr || window_count > g_writer.windows.capacity ||
        g_writer.view->window_count != window_count)
    {
        return 0;
    }

    for (uint32_t index = 0; index < window_count; ++index)
    {
        if (!reach_shared_window_snapshot_equal(&g_writer.windows.view[index], &windows[index]))
        {
            return 0;
        }
    }
    return 1;
}

static bool reach_shared_store_windows(const reach_service_window_snapshot *windows,
                                       uint32_t window_count)
{
    auto &mapping = g_writer.windows;
    const size_t limit = SIZE_MAX / sizeof(*windows);
    if (window_count > limit)
        return false;
    const uint32_t capacity = (uint32_t)reach_buffer_capacity(
        mapping.capacity, window_count, limit < UINT32_MAX ? limit : UINT32_MAX);
    const uint32_t previous = g_writer.view->window_count;
    if (capacity == 0)
        mapping.close();
    else if (capacity != mapping.capacity)
    {
        LARGE_INTEGER stamp;
        QueryPerformanceCounter(&stamp);
        const uint64_t id = (uint64_t)stamp.QuadPart;
        wchar_t name[128];
        reach_shared_window_mapping_name(name, GetCurrentProcessId(), id);
        PSECURITY_DESCRIPTOR descriptor = nullptr;
        SECURITY_ATTRIBUTES security = reach_shared_security(&descriptor);
        const uint64_t bytes = (uint64_t)capacity * sizeof(*windows);
        HANDLE handle = CreateFileMappingW(
            INVALID_HANDLE_VALUE, security.lpSecurityDescriptor != nullptr ? &security : nullptr,
            PAGE_READWRITE, (DWORD)(bytes >> 32), (DWORD)bytes, name);
        if (handle != nullptr && GetLastError() == ERROR_ALREADY_EXISTS)
        {
            CloseHandle(handle);
            handle = nullptr;
        }
        if (descriptor != nullptr)
            LocalFree(descriptor);
        if (!mapping.bind(handle, FILE_MAP_WRITE, id, capacity) && window_count > mapping.capacity)
            return false;
    }
    if (window_count != 0)
        std::memcpy(mapping.view, windows, window_count * sizeof(*windows));
    if (window_count < previous && previous <= mapping.capacity)
        std::memset(mapping.view + window_count, 0, (previous - window_count) * sizeof(*windows));
    g_writer.view->window_mapping_id = mapping.id;
    g_writer.view->window_capacity = mapping.capacity;
    g_writer.view->window_count = window_count;
    return true;
}

reach_result reach_service_shared_publish_windows(const reach_service_window_snapshot *windows,
                                                  uint32_t window_count)
{
    if (g_writer.view == nullptr)
    {
        return REACH_ERROR;
    }
    if (window_count > 0 && windows == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }
    AcquireSRWLockExclusive(&g_writer.publish_lock);
    if (reach_shared_windows_equal(windows, window_count))
    {
        ReleaseSRWLockExclusive(&g_writer.publish_lock);
        return REACH_OK;
    }
    ++g_writer.view->publish_sequence;
    if (!reach_shared_store_windows(windows, window_count))
    {
        reach_shared_writer_end_publish();
        return REACH_ERROR;
    }
    ++g_writer.view->window_sequence;
    reach_shared_writer_end_publish();
    return REACH_OK;
}

reach_result reach_service_shared_bump_window_sequence(void)
{
    if (g_writer.view == nullptr)
    {
        return REACH_ERROR;
    }

    reach_shared_writer_begin_publish();
    ++g_writer.view->window_sequence;
    reach_shared_writer_end_publish();
    return REACH_OK;
}

reach_result reach_service_shared_publish_window_manipulation(
    const reach_service_window_manipulation *manipulation)
{
    if (g_writer.view == nullptr || manipulation == nullptr)
    {
        return REACH_ERROR;
    }

    reach_shared_writer_begin_publish();
    g_writer.view->manipulation = *manipulation;
    ++g_writer.view->manipulation_sequence;
    reach_shared_writer_end_publish();
    return REACH_OK;
}

reach_result reach_service_shared_finish_window_manipulation(
    const reach_service_window_manipulation *manipulation,
    const reach_service_window_snapshot *windows, uint32_t window_count)
{
    if (g_writer.view == nullptr || manipulation == nullptr ||
        (window_count > 0 && windows == nullptr))
    {
        return REACH_INVALID_ARGUMENT;
    }

    reach_shared_writer_begin_publish();
    if (!reach_shared_store_windows(windows, window_count))
    {
        reach_shared_writer_end_publish();
        return REACH_ERROR;
    }
    g_writer.view->manipulation = *manipulation;
    ++g_writer.view->window_sequence;
    ++g_writer.view->manipulation_sequence;
    reach_shared_writer_end_publish();
    return REACH_OK;
}

reach_result reach_service_shared_publish_game_mode(int32_t active)
{
    if (g_writer.view == nullptr)
    {
        return REACH_ERROR;
    }

    active = active ? 1 : 0;
    if (g_writer.view->game_mode_active == active)
    {
        return REACH_OK;
    }

    reach_shared_writer_begin_publish();
    g_writer.view->game_mode_active = active;
    ++g_writer.view->game_mode_sequence;
    reach_shared_writer_end_publish();
    return REACH_OK;
}

static reach_result reach_service_shared_append_record(uint32_t key, uint32_t action,
                                                       uint32_t modifiers, uint32_t ui_event)
{
    if (g_writer.view == nullptr)
    {
        return REACH_ERROR;
    }

    reach_shared_writer_begin_publish();
    uint32_t count = g_writer.view->hotkey_queue_count;
    if (count > REACH_SERVICE_HOTKEY_QUEUE_CAPACITY)
    {
        count = REACH_SERVICE_HOTKEY_QUEUE_CAPACITY;
    }
    uint32_t index = 0;
    if (count < REACH_SERVICE_HOTKEY_QUEUE_CAPACITY)
    {
        index = (g_writer.view->hotkey_queue_start + count) % REACH_SERVICE_HOTKEY_QUEUE_CAPACITY;
        g_writer.view->hotkey_queue_count = count + 1;
    }
    else
    {
        index = g_writer.view->hotkey_queue_start;
        g_writer.view->hotkey_queue_start =
            (g_writer.view->hotkey_queue_start + 1) % REACH_SERVICE_HOTKEY_QUEUE_CAPACITY;
    }

    reach_service_hotkey_record record = {};
    record.event_number = g_writer.next_hotkey_event++;
    record.tick_ms = GetTickCount64();
    record.key = key;
    record.action = action;
    record.modifiers = modifiers;
    record.ui_event = ui_event;
    g_writer.view->hotkeys[index] = record;

    g_writer.view->first_hotkey_event_number =
        g_writer.view->hotkeys[g_writer.view->hotkey_queue_start].event_number;
    g_writer.view->last_hotkey_event_number = record.event_number;
    ++g_writer.view->hotkey_sequence;
    reach_shared_writer_end_publish();
    return REACH_OK;
}

reach_result reach_service_shared_append_hotkey(uint32_t key, uint32_t action, uint32_t modifiers)
{
    return reach_service_shared_append_record(key, action, modifiers, 0);
}

reach_result reach_service_shared_append_gesture(uint32_t ui_event)
{
    return reach_service_shared_append_record(REACH_SERVICE_HOTKEY_GESTURE,
                                              REACH_SERVICE_HOTKEY_PRESSED, 0, ui_event);
}

void *reach_service_shared_placements_event(void)
{
    return g_writer.placements_event;
}

static uint32_t reach_shared_placement_category(const reach_service_window_placement *placement)
{
    if (placement->flags == REACH_SERVICE_PLACE_WORK_AREA)
    {
        return 0;
    }
    if ((placement->flags & REACH_SERVICE_PLACE_STACK_KINDS) != 0)
    {
        return 1;
    }
    if ((placement->flags & REACH_SERVICE_PLACE_EDGE_COLOR) != 0)
    {
        return 2;
    }
    return 3;
}

reach_result reach_service_shared_drain_placements(uint64_t *io_last_sequence,
                                                   reach_service_window_placement *out_placements,
                                                   uint32_t max_placements, uint32_t *out_count)
{
    if (io_last_sequence == nullptr || out_count == nullptr ||
        (max_placements > 0 && out_placements == nullptr))
    {
        return REACH_INVALID_ARGUMENT;
    }
    *out_count = 0;
    if (g_writer.placements_view == nullptr)
    {
        return REACH_ERROR;
    }

    reach_service_placement_queue snapshot = {};
    int32_t copied = 0;
    for (int attempt = 0; attempt < 32; ++attempt)
    {
        uint64_t before = g_writer.placements_view->publish_sequence;
        if ((before & 1u) != 0)
        {
            if (attempt < 16)
            {
                SwitchToThread();
            }
            else
            {
                Sleep(1);
            }
            continue;
        }
        MemoryBarrier();
        snapshot = *g_writer.placements_view;
        MemoryBarrier();
        uint64_t after = g_writer.placements_view->publish_sequence;
        if (before == after && (after & 1u) == 0 &&
            snapshot.version == reach_service_protocol_version() &&
            snapshot.layout_size == sizeof(reach_service_placement_queue))
        {
            copied = 1;
            break;
        }
        if (attempt >= 16)
        {
            Sleep(1);
        }
    }
    if (!copied)
    {
        return REACH_ERROR;
    }

    uint32_t ring_count = snapshot.ring_count;
    if (ring_count > REACH_SERVICE_PLACEMENT_QUEUE_CAPACITY)
    {
        ring_count = REACH_SERVICE_PLACEMENT_QUEUE_CAPACITY;
    }

    uint64_t latest = *io_last_sequence;
    uint32_t count = 0;
    for (uint32_t offset = 0; offset < ring_count; ++offset)
    {
        uint32_t slot = (snapshot.ring_start + offset) % REACH_SERVICE_PLACEMENT_QUEUE_CAPACITY;
        const reach_service_placement_batch &batch = snapshot.batches[slot];
        if (batch.batch_sequence <= latest)
        {
            continue;
        }
        uint32_t batch_count = batch.count;
        if (batch_count > REACH_SERVICE_MAX_PLACEMENTS)
        {
            batch_count = REACH_SERVICE_MAX_PLACEMENTS;
        }
        for (uint32_t index = 0; index < batch_count; ++index)
        {
            const reach_service_window_placement &placement = batch.placements[index];
            if (!reach_service_placement_valid(&placement))
            {
                continue;
            }
            uint32_t category = reach_shared_placement_category(&placement);
            uint32_t existing = count;
            for (uint32_t out_index = 0; out_index < count; ++out_index)
            {
                const reach_service_window_placement &prior = out_placements[out_index];
                if (reach_shared_placement_category(&prior) != category)
                {
                    continue;
                }
                if (category == 0)
                {
                    if (prior.x == placement.x && prior.y == placement.y &&
                        prior.width == placement.width && prior.height == placement.height)
                    {
                        existing = out_index;
                        break;
                    }
                }
                else if (prior.window == placement.window)
                {
                    existing = out_index;
                    break;
                }
            }
            if (existing < count)
            {
                if (category == 1)
                {
                    for (uint32_t shift = existing; shift + 1 < count; ++shift)
                    {
                        out_placements[shift] = out_placements[shift + 1];
                    }
                    out_placements[count - 1] = placement;
                }
                else
                {
                    out_placements[existing] = placement;
                }
            }
            else if (count < max_placements)
            {
                out_placements[count++] = placement;
            }
        }
        latest = batch.batch_sequence;
    }

    if (latest > *io_last_sequence)
    {
        *io_last_sequence = latest;
        g_writer.placements_view->consumed_batch_sequence = latest;
        MemoryBarrier();
        if (g_writer.placements_drained_event != nullptr)
        {
            SetEvent(g_writer.placements_drained_event);
        }
    }
    *out_count = count;
    return REACH_OK;
}
