#include "reach/adapters/windows/app_adapters.h"
#include "user_launch_win32.h"

#include "reach/ports/file_handlers.h"

#include <objbase.h>
#include <shlobj.h>
#include <shlwapi.h>
#include <shobjidl_core.h>
#include <wrl/client.h>

#include <cstdio>
#include <memory>
#include <mutex>
#include <new>
#include <string>
#include <vector>

using Microsoft::WRL::ComPtr;

// WORKAROUND: Windows has no API to replace the prompt for files without a default app; Reach
// registers the class object of OpenWith.exe's Execute Unknown CLSID, with its undocumented
// launcher interface, so the shell hands the request to Reach instead of starting OpenWith.exe.
static const CLSID REACH_OPEN_WITH_CLSID = {
    0xe44e9428, 0xbdbc, 0x4987, {0xa0, 0x99, 0x40, 0xdc, 0x8f, 0xd2, 0x55, 0xe7}};
static const wchar_t *REACH_FILE_HANDLERS_WORKER_CLASS = L"ReachFileHandlersWorker";
static const UINT REACH_FILE_HANDLERS_CALL_MESSAGE = WM_APP + 1;
static const DWORD REACH_FILE_HANDLERS_STOP_WAIT_MS = 2000;

enum reach_file_handlers_call_kind
{
    REACH_FILE_HANDLERS_CALL_LIST = 1,
    REACH_FILE_HANDLERS_CALL_OPEN_HANDLER,
    REACH_FILE_HANDLERS_CALL_PICK_PROGRAM,
    REACH_FILE_HANDLERS_CALL_OPEN_PROGRAM,
    REACH_FILE_HANDLERS_CALL_SYSTEM_CHOOSER
};

struct reach_file_handlers_call
{
    reach_file_handlers_call_kind kind;
    const wchar_t *path;
    const wchar_t *program;
    uint64_t handler_id;
    reach_file_handler_list *list;
    wchar_t *out_program;
    size_t capacity;
    reach_result result;
    reach_file_open_outcome outcome;
    int32_t picked;
    int32_t completed;
    HANDLE done;
};

struct reach_file_handlers_state
{
    std::mutex mutex;
    HWND worker_window = nullptr;
    reach_file_open_request_callback_any_thread callback = nullptr;
    void *user = nullptr;
};

struct reach_file_handler_provider
{
    std::shared_ptr<reach_file_handlers_state> state;
    HANDLE thread = nullptr;
};

struct reach_file_handler_entry
{
    uint64_t id;
    ComPtr<IAssocHandler> handler;
};

struct reach_file_handlers_worker
{
    std::shared_ptr<reach_file_handlers_state> state;
    HWND window = nullptr;
    DWORD registration = 0;
    std::wstring listed_path;
    uint64_t next_handler_id = 0;
    std::vector<reach_file_handler_entry> handlers;
};

static thread_local reach_file_handlers_worker *g_fileHandlersWorker = nullptr;

MIDL_INTERFACE("6A283FE2-ECFA-4599-91C4-E80957137B26")
reach_open_with_launcher : public IUnknown
{
  public:
    virtual HRESULT STDMETHODCALLTYPE Launch(HWND owner, LPCWSTR path, int flags) = 0;
};

static const uint16_t *reach_file_handlers_text(const wchar_t *text)
{
    return reinterpret_cast<const uint16_t *>(text);
}

static const wchar_t *reach_file_handlers_wide(const uint16_t *text)
{
    return reinterpret_cast<const wchar_t *>(text);
}

static reach_file_open_outcome reach_file_handlers_outcome(reach_result result,
                                                           reach_app_launch_failure failure)
{
    if (result == REACH_OK)
    {
        return REACH_FILE_OPEN_OPENED;
    }
    return failure == REACH_APP_LAUNCH_FAILURE_CANCELLED ? REACH_FILE_OPEN_CANCELLED
                                                         : REACH_FILE_OPEN_FAILED;
}

static void reach_file_handlers_describe(IAssocHandler *handler, reach_file_handler *out)
{
    LPWSTR text = nullptr;
    if (SUCCEEDED(handler->GetUIName(&text)) && text != nullptr)
    {
        reach_copy_utf16(out->name, REACH_FILE_HANDLER_NAME_CAPACITY,
                         reach_file_handlers_text(text));
    }
    CoTaskMemFree(text);
    text = nullptr;

    std::wstring icon;
    if (SUCCEEDED(handler->GetName(&text)) && text != nullptr && !PathIsRelativeW(text) &&
        PathFileExistsW(text))
    {
        icon = text;
    }
    CoTaskMemFree(text);
    text = nullptr;

    ComPtr<IObjectWithAppUserModelID> identity;
    if (icon.empty() && SUCCEEDED(handler->QueryInterface(IID_PPV_ARGS(&identity))) &&
        SUCCEEDED(identity->GetAppID(&text)) && text != nullptr)
    {
        icon = std::wstring(L"shell:AppsFolder\\") + text;
    }
    CoTaskMemFree(text);
    if (icon.size() < REACH_FILE_HANDLER_PATH_CAPACITY)
    {
        reach_copy_utf16(out->icon_ref, REACH_FILE_HANDLER_PATH_CAPACITY,
                         reach_file_handlers_text(icon.c_str()));
    }
    out->recommended = handler->IsRecommended() == S_OK;
}

static reach_result reach_file_handlers_list_on_worker(reach_file_handlers_worker *worker,
                                                       const wchar_t *path,
                                                       reach_file_handler_list *out_list)
{
    worker->listed_path.clear();
    worker->handlers.clear();
    out_list->count = 0;

    const wchar_t *extension = PathFindExtensionW(path);
    ComPtr<IEnumAssocHandlers> handlers;
    HRESULT result =
        SHAssocEnumHandlers(extension[0] != 0 ? extension : L"*", ASSOC_FILTER_NONE, &handlers);
    char line[128] = {};
    if (FAILED(result))
    {
        snprintf(line, sizeof(line), "open with: listing failed hr=0x%08X",
                 static_cast<unsigned>(result));
        reach_log_error(line);
        return REACH_ERROR;
    }
    while (out_list->count < REACH_FILE_HANDLER_LIST_CAPACITY)
    {
        ComPtr<IAssocHandler> handler;
        if (handlers->Next(1, &handler, nullptr) != S_OK || handler == nullptr)
        {
            break;
        }
        reach_file_handler description = {};
        reach_file_handlers_describe(handler.Get(), &description);
        if (description.name[0] != 0)
        {
            const uint64_t id = ++worker->next_handler_id;
            description.id = id;
            out_list->handlers[out_list->count++] = description;
            worker->handlers.push_back({id, handler});
        }
    }
    worker->listed_path = path;
    snprintf(line, sizeof(line), "open with: listed apps=%zu", out_list->count);
    reach_log_info(line);
    return REACH_OK;
}

static reach_file_open_outcome
reach_file_handlers_open_handler_on_worker(reach_file_handlers_worker *worker, const wchar_t *path,
                                           uint64_t handler_id)
{
    if (worker->listed_path != path || handler_id == 0)
    {
        return REACH_FILE_OPEN_FAILED;
    }
    ComPtr<IAssocHandler> handler;
    for (const reach_file_handler_entry &entry : worker->handlers)
    {
        if (entry.id == handler_id)
        {
            handler = entry.handler;
            break;
        }
    }
    if (handler == nullptr)
    {
        return REACH_FILE_OPEN_FAILED;
    }
    reach_app_launch_failure failure = REACH_APP_LAUNCH_FAILURE_NONE;
    reach_result result = reach_windows_open_with_handler_for_user(handler.Get(), path, &failure);
    return reach_file_handlers_outcome(result, failure);
}

static int32_t reach_file_handlers_pick_program_on_worker(wchar_t *out_program, size_t capacity)
{
    ComPtr<IFileOpenDialog> dialog;
    if (FAILED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER,
                                IID_PPV_ARGS(&dialog))))
    {
        reach_log_error("open with: the program browser did not start");
        return 0;
    }
    const COMDLG_FILTERSPEC programs = {L"Programs (*.exe)", L"*.exe"};
    FILEOPENDIALOGOPTIONS options = 0;
    (void)dialog->GetOptions(&options);
    (void)dialog->SetOptions(options | FOS_FORCEFILESYSTEM | FOS_FILEMUSTEXIST);
    (void)dialog->SetFileTypes(1, &programs);
    (void)dialog->SetTitle(L"Choose an app");
    ComPtr<IShellItem> folder;
    if (SUCCEEDED(SHGetKnownFolderItem(FOLDERID_ProgramFiles, KF_FLAG_DEFAULT, nullptr,
                                       IID_PPV_ARGS(&folder))))
    {
        (void)dialog->SetDefaultFolder(folder.Get());
    }
    ComPtr<IShellItem> item;
    LPWSTR path = nullptr;
    if (FAILED(dialog->Show(nullptr)) || FAILED(dialog->GetResult(&item)) ||
        FAILED(item->GetDisplayName(SIGDN_FILESYSPATH, &path)))
    {
        return 0;
    }
    const int32_t fits = wcslen(path) < capacity;
    if (fits)
    {
        wcscpy_s(out_program, capacity, path);
    }
    CoTaskMemFree(path);
    return fits;
}

static reach_file_open_outcome reach_file_handlers_open_program_on_worker(const wchar_t *path,
                                                                          const wchar_t *program)
{
    std::wstring arguments = L"\"" + std::wstring(path) + L"\"";
    reach_windows_user_launch launch = {};
    launch.path = program;
    launch.arguments = arguments.c_str();
    reach_app_launch_failure failure = REACH_APP_LAUNCH_FAILURE_NONE;
    reach_result result = reach_windows_launch_for_user(&launch, &failure);
    return reach_file_handlers_outcome(result, failure);
}

static reach_result reach_file_handlers_system_chooser_on_worker(const wchar_t *target)
{
    wchar_t dialog[MAX_PATH] = {};
    UINT length = GetSystemDirectoryW(dialog, MAX_PATH);
    if (length == 0 || length >= MAX_PATH || !PathAppendW(dialog, L"OpenWith.exe"))
    {
        reach_log_error("open with: the system dialog was not found");
        return REACH_ERROR;
    }

    std::wstring arguments = L"\"" + std::wstring(target) + L"\"";
    reach_windows_user_launch launch = {};
    launch.path = dialog;
    launch.arguments = arguments.c_str();
    if (reach_windows_launch_for_user(&launch, nullptr) != REACH_OK)
    {
        reach_log_error("open with: the system dialog did not start");
        return REACH_ERROR;
    }
    return REACH_OK;
}

static void reach_file_handlers_run_call(reach_file_handlers_worker *worker,
                                         reach_file_handlers_call *call)
{
    switch (call->kind)
    {
    case REACH_FILE_HANDLERS_CALL_LIST:
        call->result = reach_file_handlers_list_on_worker(worker, call->path, call->list);
        return;
    case REACH_FILE_HANDLERS_CALL_OPEN_HANDLER:
        call->outcome =
            reach_file_handlers_open_handler_on_worker(worker, call->path, call->handler_id);
        return;
    case REACH_FILE_HANDLERS_CALL_PICK_PROGRAM:
        call->picked =
            reach_file_handlers_pick_program_on_worker(call->out_program, call->capacity);
        return;
    case REACH_FILE_HANDLERS_CALL_OPEN_PROGRAM:
        call->outcome = reach_file_handlers_open_program_on_worker(call->path, call->program);
        return;
    case REACH_FILE_HANDLERS_CALL_SYSTEM_CHOOSER:
        call->result = reach_file_handlers_system_chooser_on_worker(call->path);
        return;
    }
}

static void reach_file_handlers_received(const char *route, const wchar_t *path,
                                         const wchar_t *name, int flags)
{
    const int32_t has_path = path != nullptr && path[0] != 0;
    const int32_t has_name = name != nullptr && name[0] != 0;
    char line[160] = {};
    snprintf(line, sizeof(line), "open with: received route=%s flags=0x%X path=%s", route,
             static_cast<unsigned>(flags), has_path ? "yes" : "no");
    reach_log_info(line);

    reach_file_handlers_worker *worker = g_fileHandlersWorker;
    if (worker == nullptr || (!has_path && !has_name))
    {
        return;
    }
    reach_file_open_request_callback_any_thread callback = nullptr;
    void *user = nullptr;
    {
        std::lock_guard<std::mutex> lock(worker->state->mutex);
        callback = worker->state->callback;
        user = worker->state->user;
    }
    if (callback != nullptr)
    {
        callback(user, reach_file_handlers_text(has_path ? path : name), has_path);
    }
}

class reach_open_with_command final : public IExecuteCommand,
                                      public IObjectWithSelection,
                                      public IInitializeCommand,
                                      public reach_open_with_launcher
{
  public:
    STDMETHODIMP QueryInterface(REFIID iid, void **out) override
    {
        if (out == nullptr)
        {
            return E_POINTER;
        }
        if (iid == __uuidof(IUnknown) || iid == __uuidof(IExecuteCommand))
        {
            *out = static_cast<IExecuteCommand *>(this);
        }
        else if (iid == __uuidof(IObjectWithSelection))
        {
            *out = static_cast<IObjectWithSelection *>(this);
        }
        else if (iid == __uuidof(IInitializeCommand))
        {
            *out = static_cast<IInitializeCommand *>(this);
        }
        else if (iid == __uuidof(reach_open_with_launcher))
        {
            *out = static_cast<reach_open_with_launcher *>(this);
        }
        else
        {
            *out = nullptr;
            return E_NOINTERFACE;
        }
        AddRef();
        return S_OK;
    }

    STDMETHODIMP_(ULONG) AddRef() override
    {
        return InterlockedIncrement(&references);
    }

    STDMETHODIMP_(ULONG) Release() override
    {
        ULONG remaining = InterlockedDecrement(&references);
        if (remaining == 0)
        {
            delete this;
        }
        return remaining;
    }

    STDMETHODIMP SetKeyState(DWORD) override
    {
        return S_OK;
    }
    STDMETHODIMP SetParameters(LPCWSTR) override
    {
        return S_OK;
    }
    STDMETHODIMP SetPosition(POINT) override
    {
        return S_OK;
    }
    STDMETHODIMP SetShowWindow(int) override
    {
        return S_OK;
    }
    STDMETHODIMP SetNoShowUI(BOOL) override
    {
        return S_OK;
    }
    STDMETHODIMP SetDirectory(LPCWSTR) override
    {
        return S_OK;
    }
    STDMETHODIMP Initialize(LPCWSTR, IPropertyBag *) override
    {
        return S_OK;
    }

    STDMETHODIMP SetSelection(IShellItemArray *items) override
    {
        if (items != nullptr)
        {
            items->AddRef();
        }
        if (selection != nullptr)
        {
            selection->Release();
        }
        selection = items;
        return S_OK;
    }

    STDMETHODIMP GetSelection(REFIID iid, void **out) override
    {
        if (out == nullptr)
        {
            return E_POINTER;
        }
        *out = nullptr;
        return selection != nullptr ? selection->QueryInterface(iid, out) : E_FAIL;
    }

    STDMETHODIMP Execute() override
    {
        IShellItem *item = nullptr;
        LPWSTR path = nullptr;
        LPWSTR name = nullptr;
        if (selection != nullptr && SUCCEEDED(selection->GetItemAt(0, &item)))
        {
            if (FAILED(item->GetDisplayName(SIGDN_FILESYSPATH, &path)))
            {
                (void)item->GetDisplayName(SIGDN_DESKTOPABSOLUTEPARSING, &name);
            }
            item->Release();
        }
        reach_file_handlers_received("execute", path, name, 0);
        CoTaskMemFree(name);
        CoTaskMemFree(path);
        return S_OK;
    }

    STDMETHODIMP Launch(HWND, LPCWSTR path, int flags) override
    {
        reach_file_handlers_received("launch", path, nullptr, flags);
        return S_OK;
    }

  private:
    ~reach_open_with_command()
    {
        if (selection != nullptr)
        {
            selection->Release();
        }
    }

    LONG references = 1;
    IShellItemArray *selection = nullptr;
};

class reach_open_with_factory final : public IClassFactory
{
  public:
    STDMETHODIMP QueryInterface(REFIID iid, void **out) override
    {
        if (out == nullptr)
        {
            return E_POINTER;
        }
        if (iid == __uuidof(IUnknown) || iid == __uuidof(IClassFactory))
        {
            *out = static_cast<IClassFactory *>(this);
            return S_OK;
        }
        *out = nullptr;
        return E_NOINTERFACE;
    }

    STDMETHODIMP_(ULONG) AddRef() override
    {
        return 2;
    }
    STDMETHODIMP_(ULONG) Release() override
    {
        return 1;
    }

    STDMETHODIMP CreateInstance(IUnknown *outer, REFIID iid, void **out) override
    {
        if (out == nullptr)
        {
            return E_POINTER;
        }
        *out = nullptr;
        if (outer != nullptr)
        {
            return CLASS_E_NOAGGREGATION;
        }
        reach_open_with_command *command = new (std::nothrow) reach_open_with_command();
        if (command == nullptr)
        {
            return E_OUTOFMEMORY;
        }
        HRESULT result = command->QueryInterface(iid, out);
        command->Release();
        return result;
    }

    STDMETHODIMP LockServer(BOOL) override
    {
        return S_OK;
    }
};

static reach_open_with_factory g_openWithFactory;

static LRESULT CALLBACK reach_file_handlers_worker_proc(HWND window, UINT message, WPARAM wparam,
                                                        LPARAM lparam)
{
    if (message == WM_CLOSE)
    {
        PostQuitMessage(0);
        return 0;
    }
    if (message == REACH_FILE_HANDLERS_CALL_MESSAGE)
    {
        reach_file_handlers_worker *worker = g_fileHandlersWorker;
        reach_file_handlers_call *call = reinterpret_cast<reach_file_handlers_call *>(lparam);
        if (call != nullptr)
        {
            if (worker != nullptr)
            {
                reach_file_handlers_run_call(worker, call);
                call->completed = 1;
            }
            if (call->done != nullptr)
            {
                SetEvent(call->done);
            }
        }
        return 0;
    }
    return DefWindowProcW(window, message, wparam, lparam);
}

static HWND reach_file_handlers_create_window(void)
{
    WNDCLASSW window_class = {};
    window_class.lpfnWndProc = reach_file_handlers_worker_proc;
    window_class.hInstance = GetModuleHandleW(nullptr);
    window_class.lpszClassName = REACH_FILE_HANDLERS_WORKER_CLASS;
    if (RegisterClassW(&window_class) == 0 && GetLastError() != ERROR_CLASS_ALREADY_EXISTS)
    {
        return nullptr;
    }
    return CreateWindowExW(0, REACH_FILE_HANDLERS_WORKER_CLASS, L"", 0, 0, 0, 0, 0, HWND_MESSAGE,
                           nullptr, GetModuleHandleW(nullptr), nullptr);
}

struct reach_file_handlers_thread_start
{
    std::shared_ptr<reach_file_handlers_state> state;
    HANDLE ready;
};

static void reach_file_handlers_register(reach_file_handlers_worker *worker)
{
    HRESULT result =
        CoRegisterClassObject(REACH_OPEN_WITH_CLSID, &g_openWithFactory, CLSCTX_LOCAL_SERVER,
                              REGCLS_MULTIPLEUSE, &worker->registration);
    char line[96] = {};
    snprintf(line, sizeof(line), "open with: register hr=0x%08X", static_cast<unsigned>(result));
    if (FAILED(result))
    {
        worker->registration = 0;
        reach_log_error(line);
        return;
    }
    reach_log_info(line);
}

static DWORD WINAPI reach_file_handlers_thread_main(void *param)
{
    reach_file_handlers_worker worker;
    HANDLE ready = nullptr;
    {
        reach_file_handlers_thread_start *start =
            static_cast<reach_file_handlers_thread_start *>(param);
        worker.state = start->state;
        ready = start->ready;
    }
    HRESULT com = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    worker.window = SUCCEEDED(com) ? reach_file_handlers_create_window() : nullptr;
    g_fileHandlersWorker = &worker;
    {
        std::lock_guard<std::mutex> lock(worker.state->mutex);
        worker.state->worker_window = worker.window;
    }
    SetEvent(ready);

    if (worker.window != nullptr)
    {
        reach_file_handlers_register(&worker);
        MSG message = {};
        while (GetMessageW(&message, nullptr, 0, 0) > 0)
        {
            TranslateMessage(&message);
            DispatchMessageW(&message);
        }
    }

    if (worker.registration != 0)
    {
        (void)CoRevokeClassObject(worker.registration);
    }
    {
        std::lock_guard<std::mutex> lock(worker.state->mutex);
        worker.state->worker_window = nullptr;
    }
    g_fileHandlersWorker = nullptr;
    if (worker.window != nullptr)
    {
        DestroyWindow(worker.window);
    }
    worker.handlers.clear();
    if (SUCCEEDED(com))
    {
        CoUninitialize();
    }
    return 0;
}

static int32_t reach_file_handlers_call_worker(reach_file_handler_provider *provider,
                                               reach_file_handlers_call *call)
{
    if (provider == nullptr || provider->state == nullptr || call == nullptr)
    {
        return 0;
    }
    HWND window = nullptr;
    {
        std::lock_guard<std::mutex> lock(provider->state->mutex);
        window = provider->state->worker_window;
    }
    if (window == nullptr)
    {
        return 0;
    }
    call->completed = 0;
    call->done = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    if (call->done == nullptr)
    {
        return 0;
    }
    if (!PostMessageW(window, REACH_FILE_HANDLERS_CALL_MESSAGE, 0, reinterpret_cast<LPARAM>(call)))
    {
        CloseHandle(call->done);
        call->done = nullptr;
        return 0;
    }
    HANDLE waits[2] = {call->done, provider->thread};
    const DWORD wait_count = provider->thread != nullptr ? 2 : 1;
    (void)WaitForMultipleObjects(wait_count, waits, FALSE, INFINITE);
    CloseHandle(call->done);
    call->done = nullptr;
    return call->completed;
}

static void reach_file_handlers_stop_watching(reach_file_handler_provider *provider)
{
    if (provider == nullptr || provider->state == nullptr)
    {
        return;
    }
    {
        std::lock_guard<std::mutex> lock(provider->state->mutex);
        provider->state->callback = nullptr;
        provider->state->user = nullptr;
        if (provider->state->worker_window != nullptr)
        {
            (void)PostMessageW(provider->state->worker_window, WM_CLOSE, 0, 0);
        }
    }
    if (provider->thread != nullptr)
    {
        if (WaitForSingleObject(provider->thread, REACH_FILE_HANDLERS_STOP_WAIT_MS) !=
            WAIT_OBJECT_0)
        {
            reach_log_error("open with: the worker is still busy at shutdown");
        }
        CloseHandle(provider->thread);
        provider->thread = nullptr;
    }
    provider->state.reset();
}

static reach_result
reach_file_handlers_start_watching(reach_file_handler_provider *provider,
                                   reach_file_open_request_callback_any_thread callback, void *user)
{
    if (provider == nullptr || callback == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }
    if (provider->thread != nullptr)
    {
        return REACH_OK;
    }
    provider->state = std::make_shared<reach_file_handlers_state>();
    provider->state->callback = callback;
    provider->state->user = user;
    reach_file_handlers_thread_start start = {provider->state,
                                              CreateEventW(nullptr, TRUE, FALSE, nullptr)};
    if (start.ready != nullptr)
    {
        provider->thread =
            CreateThread(nullptr, 0, reach_file_handlers_thread_main, &start, 0, nullptr);
    }
    if (provider->thread != nullptr)
    {
        WaitForSingleObject(start.ready, INFINITE);
    }
    if (start.ready != nullptr)
    {
        CloseHandle(start.ready);
    }
    HWND window = nullptr;
    {
        std::lock_guard<std::mutex> lock(provider->state->mutex);
        window = provider->state->worker_window;
    }
    if (provider->thread == nullptr || window == nullptr)
    {
        reach_log_error("open with: the worker did not start");
        reach_file_handlers_stop_watching(provider);
        return REACH_ERROR;
    }
    return REACH_OK;
}

static reach_result reach_file_handlers_list(reach_file_handler_provider *provider,
                                             const uint16_t *path,
                                             reach_file_handler_list *out_list)
{
    if (path == nullptr || out_list == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }
    out_list->count = 0;
    reach_file_handlers_call call = {};
    call.kind = REACH_FILE_HANDLERS_CALL_LIST;
    call.path = reach_file_handlers_wide(path);
    call.list = out_list;
    call.result = REACH_ERROR;
    return reach_file_handlers_call_worker(provider, &call) ? call.result : REACH_ERROR;
}

static reach_file_open_outcome
reach_file_handlers_open_handler(reach_file_handler_provider *provider, const uint16_t *path,
                                 uint64_t handler_id)
{
    if (path == nullptr)
    {
        return REACH_FILE_OPEN_FAILED;
    }
    reach_file_handlers_call call = {};
    call.kind = REACH_FILE_HANDLERS_CALL_OPEN_HANDLER;
    call.path = reach_file_handlers_wide(path);
    call.handler_id = handler_id;
    call.outcome = REACH_FILE_OPEN_FAILED;
    return reach_file_handlers_call_worker(provider, &call) ? call.outcome : REACH_FILE_OPEN_FAILED;
}

static int32_t reach_file_handlers_pick_program(reach_file_handler_provider *provider,
                                                uint16_t *out_program, size_t capacity)
{
    if (out_program == nullptr || capacity == 0)
    {
        return 0;
    }
    out_program[0] = 0;
    reach_file_handlers_call call = {};
    call.kind = REACH_FILE_HANDLERS_CALL_PICK_PROGRAM;
    call.out_program = reinterpret_cast<wchar_t *>(out_program);
    call.capacity = capacity;
    return reach_file_handlers_call_worker(provider, &call) && call.picked;
}

static reach_file_open_outcome
reach_file_handlers_open_program(reach_file_handler_provider *provider, const uint16_t *path,
                                 const uint16_t *program)
{
    if (path == nullptr || program == nullptr)
    {
        return REACH_FILE_OPEN_FAILED;
    }
    reach_file_handlers_call call = {};
    call.kind = REACH_FILE_HANDLERS_CALL_OPEN_PROGRAM;
    call.path = reach_file_handlers_wide(path);
    call.program = reach_file_handlers_wide(program);
    call.outcome = REACH_FILE_OPEN_FAILED;
    return reach_file_handlers_call_worker(provider, &call) ? call.outcome : REACH_FILE_OPEN_FAILED;
}

static reach_result reach_file_handlers_system_chooser(reach_file_handler_provider *provider,
                                                       const uint16_t *target)
{
    if (target == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }
    reach_file_handlers_call call = {};
    call.kind = REACH_FILE_HANDLERS_CALL_SYSTEM_CHOOSER;
    call.path = reach_file_handlers_wide(target);
    call.result = REACH_ERROR;
    return reach_file_handlers_call_worker(provider, &call) ? call.result : REACH_ERROR;
}

static void reach_file_handlers_destroy(reach_file_handler_provider *provider)
{
    reach_file_handlers_stop_watching(provider);
    delete provider;
}

extern "C" reach_result reach_windows_create_file_handlers(reach_file_handlers_port *out_port)
{
    if (out_port == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }
    *out_port = {};
    reach_file_handler_provider *provider = new (std::nothrow) reach_file_handler_provider();
    if (provider == nullptr)
    {
        return REACH_ERROR;
    }
    out_port->provider = provider;
    out_port->ops = {reach_file_handlers_start_watching, reach_file_handlers_stop_watching,
                     reach_file_handlers_list,           reach_file_handlers_open_handler,
                     reach_file_handlers_pick_program,   reach_file_handlers_open_program,
                     reach_file_handlers_system_chooser, reach_file_handlers_destroy};
    return REACH_OK;
}
