#include "windows_adapters_internal.h"
#include "user_launch_win32.h"

#include "reach/ports/file_handlers.h"

#include <objbase.h>
#include <shlobj.h>
#include <shlwapi.h>
#include <shobjidl_core.h>
#include <wrl/client.h>

#include <algorithm>
#include <cstdio>
#include <memory>
#include <mutex>
#include <new>
#include <string>
#include <vector>

using Microsoft::WRL::ComPtr;

static const CLSID REACH_OPEN_WITH_CLSID = {
    0xe44e9428, 0xbdbc, 0x4987, {0xa0, 0x99, 0x40, 0xdc, 0x8f, 0xd2, 0x55, 0xe7}};
static const wchar_t *REACH_FILE_HANDLERS_UI_CLASS = L"ReachFileHandlersUi";
static const wchar_t *REACH_FILE_HANDLERS_WORKER_CLASS = L"ReachFileHandlersWorker";
static const UINT REACH_FILE_HANDLERS_READY_MESSAGE = WM_APP + 1;
static const UINT REACH_FILE_HANDLERS_LIST_MESSAGE = WM_APP + 2;
static const UINT REACH_FILE_HANDLERS_COMMAND_MESSAGE = WM_APP + 3;
static const ULONGLONG REACH_FILE_HANDLERS_REPEAT_GUARD_MS = 1000;
static const DWORD REACH_FILE_HANDLERS_STOP_WAIT_MS = 2000;

enum reach_file_handlers_command_kind
{
    REACH_FILE_HANDLERS_OPEN = 1,
    REACH_FILE_HANDLERS_CHOOSE_PROGRAM,
    REACH_FILE_HANDLERS_SYSTEM_CHOOSER
};

struct reach_file_handlers_command
{
    reach_file_handlers_command_kind kind;
    uint64_t request_id;
    size_t handler_index;
};

struct reach_file_handlers_state
{
    std::mutex mutex;
    HWND ui_window = nullptr;
    HWND worker_window = nullptr;
    std::unique_ptr<reach_file_open_request> pending;
};

struct reach_file_handler_provider
{
    std::shared_ptr<reach_file_handlers_state> state;
    HANDLE thread = nullptr;
    void (*request_ready)(void *user) = nullptr;
    void *user = nullptr;
};

struct reach_file_handlers_entry
{
    ComPtr<IAssocHandler> handler;
    reach_file_handler description = {};
};

struct reach_file_handlers_worker
{
    std::shared_ptr<reach_file_handlers_state> state;
    HWND window = nullptr;
    DWORD registration = 0;
    uint64_t request_id = 0;
    std::wstring path;
    std::vector<reach_file_handlers_entry> entries;
    ULONGLONG last_system_chooser_ms = 0;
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

static void reach_file_handlers_show_system_chooser(reach_file_handlers_worker *worker,
                                                    const std::wstring &target)
{
    ULONGLONG now = GetTickCount64();
    if (worker->last_system_chooser_ms != 0 &&
        now - worker->last_system_chooser_ms < REACH_FILE_HANDLERS_REPEAT_GUARD_MS)
    {
        reach_log_error("open with: repeated system dialog skipped");
        return;
    }
    worker->last_system_chooser_ms = now;

    wchar_t dialog[MAX_PATH] = {};
    UINT length = GetSystemDirectoryW(dialog, MAX_PATH);
    if (length == 0 || length >= MAX_PATH || !PathAppendW(dialog, L"OpenWith.exe"))
    {
        reach_log_error("open with: the system dialog was not found");
        return;
    }

    std::wstring arguments = L"\"" + target + L"\"";
    reach_windows_user_launch launch = {};
    launch.path = dialog;
    launch.arguments = arguments.c_str();
    if (reach_windows_launch_for_user(&launch, nullptr) != REACH_OK)
    {
        reach_log_error("open with: the system dialog did not start");
    }
}

static void reach_file_handlers_publish(reach_file_handlers_worker *worker, int32_t open_failed)
{
    std::unique_ptr<reach_file_open_request> request(new (std::nothrow) reach_file_open_request{});
    if (request == nullptr)
    {
        reach_file_handlers_show_system_chooser(worker, worker->path);
        return;
    }
    request->id = worker->request_id;
    request->previous_open_failed = open_failed;
    reach_copy_utf16(request->file_name, REACH_FILE_HANDLER_PATH_CAPACITY,
                     reach_file_handlers_text(PathFindFileNameW(worker->path.c_str())));
    request->handler_count =
        (std::min)(worker->entries.size(), static_cast<size_t>(REACH_FILE_HANDLER_CAPACITY));
    for (size_t index = 0; index < request->handler_count; ++index)
    {
        request->handlers[index] = worker->entries[index].description;
    }

    BOOL posted = FALSE;
    {
        std::lock_guard<std::mutex> lock(worker->state->mutex);
        worker->state->pending = std::move(request);
        posted = worker->state->ui_window != nullptr &&
                 PostMessageW(worker->state->ui_window, REACH_FILE_HANDLERS_READY_MESSAGE, 0, 0);
    }
    if (!posted)
    {
        reach_file_handlers_show_system_chooser(worker, worker->path);
    }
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

static HRESULT reach_file_handlers_collect(const std::wstring &path,
                                           std::vector<reach_file_handlers_entry> *out_entries)
{
    const wchar_t *extension = PathFindExtensionW(path.c_str());
    ComPtr<IEnumAssocHandlers> handlers;
    HRESULT result =
        SHAssocEnumHandlers(extension[0] != 0 ? extension : L"*", ASSOC_FILTER_NONE, &handlers);
    if (FAILED(result))
    {
        return result;
    }
    for (;;)
    {
        ComPtr<IAssocHandler> handler;
        if (handlers->Next(1, &handler, nullptr) != S_OK || handler == nullptr)
        {
            break;
        }
        reach_file_handlers_entry entry;
        reach_file_handlers_describe(handler.Get(), &entry.description);
        if (entry.description.name[0] != 0)
        {
            entry.handler = handler;
            out_entries->push_back(entry);
        }
    }
    std::stable_sort(
        out_entries->begin(), out_entries->end(),
        [](const reach_file_handlers_entry &left, const reach_file_handlers_entry &right)
        { return left.description.recommended > right.description.recommended; });
    return S_OK;
}

static void reach_file_handlers_list(reach_file_handlers_worker *worker, uint64_t request_id)
{
    if (request_id != worker->request_id)
    {
        return;
    }
    const std::wstring path = worker->path;
    std::vector<reach_file_handlers_entry> entries;
    HRESULT result = reach_file_handlers_collect(path, &entries);
    char line[128] = {};
    snprintf(line, sizeof(line), "open with: listed hr=0x%08X apps=%zu",
             static_cast<unsigned>(result), entries.size());
    reach_log_info(line);
    if (request_id != worker->request_id)
    {
        return;
    }
    if (FAILED(result))
    {
        reach_file_handlers_show_system_chooser(worker, path);
        return;
    }
    worker->entries = std::move(entries);
    reach_file_handlers_publish(worker, 0);
}

static void reach_file_handlers_finish_open(reach_file_handlers_worker *worker, uint64_t request_id,
                                            reach_result result, reach_app_launch_failure failure)
{
    char line[96] = {};
    snprintf(line, sizeof(line), "open with: opened result=%d failure=%d", static_cast<int>(result),
             static_cast<int>(failure));
    reach_log_info(line);
    if (result != REACH_OK && failure != REACH_APP_LAUNCH_FAILURE_CANCELLED &&
        request_id == worker->request_id)
    {
        reach_file_handlers_publish(worker, 1);
    }
}

static int32_t reach_file_handlers_pick_program(std::wstring *out_program)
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
    *out_program = path;
    CoTaskMemFree(path);
    return 1;
}

static void reach_file_handlers_run(reach_file_handlers_worker *worker,
                                    const reach_file_handlers_command &command)
{
    if (command.request_id != worker->request_id)
    {
        return;
    }
    const std::wstring path = worker->path;
    reach_app_launch_failure failure = REACH_APP_LAUNCH_FAILURE_NONE;
    if (command.kind == REACH_FILE_HANDLERS_SYSTEM_CHOOSER)
    {
        reach_file_handlers_show_system_chooser(worker, path);
    }
    else if (command.kind == REACH_FILE_HANDLERS_OPEN &&
             command.handler_index < worker->entries.size())
    {
        ComPtr<IAssocHandler> handler = worker->entries[command.handler_index].handler;
        reach_result result =
            reach_windows_open_with_handler_for_user(handler.Get(), path.c_str(), &failure);
        reach_file_handlers_finish_open(worker, command.request_id, result, failure);
    }
    else if (command.kind == REACH_FILE_HANDLERS_CHOOSE_PROGRAM)
    {
        std::wstring program;
        if (!reach_file_handlers_pick_program(&program))
        {
            if (command.request_id == worker->request_id)
            {
                reach_file_handlers_publish(worker, 0);
            }
            return;
        }
        std::wstring arguments = L"\"" + path + L"\"";
        reach_windows_user_launch launch = {};
        launch.path = program.c_str();
        launch.arguments = arguments.c_str();
        reach_result result = reach_windows_launch_for_user(&launch, &failure);
        reach_file_handlers_finish_open(worker, command.request_id, result, failure);
    }
}

static void reach_file_handlers_received(const char *route, const wchar_t *path,
                                         const wchar_t *name, int flags)
{
    reach_file_handlers_worker *worker = g_fileHandlersWorker;
    const int32_t has_path = path != nullptr && path[0] != 0;
    const int32_t has_name = name != nullptr && name[0] != 0;
    char line[160] = {};
    snprintf(line, sizeof(line), "open with: received route=%s flags=0x%X path=%s", route,
             static_cast<unsigned>(flags), has_path ? "yes" : "no");
    reach_log_info(line);
    if (worker == nullptr)
    {
        return;
    }
    if (!has_path)
    {
        if (has_name)
        {
            reach_file_handlers_show_system_chooser(worker, name);
        }
        return;
    }
    worker->path = path;
    worker->entries.clear();
    ++worker->request_id;
    (void)PostMessageW(worker->window, REACH_FILE_HANDLERS_LIST_MESSAGE,
                       static_cast<WPARAM>(worker->request_id), 0);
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
    reach_file_handlers_worker *worker = g_fileHandlersWorker;
    if (message == WM_CLOSE)
    {
        PostQuitMessage(0);
        return 0;
    }
    if (message == REACH_FILE_HANDLERS_LIST_MESSAGE && worker != nullptr)
    {
        reach_file_handlers_list(worker, static_cast<uint64_t>(wparam));
        return 0;
    }
    if (message == REACH_FILE_HANDLERS_COMMAND_MESSAGE)
    {
        std::unique_ptr<reach_file_handlers_command> command(
            reinterpret_cast<reach_file_handlers_command *>(lparam));
        if (worker != nullptr && command != nullptr)
        {
            reach_file_handlers_run(worker, *command);
        }
        return 0;
    }
    return DefWindowProcW(window, message, wparam, lparam);
}

static LRESULT CALLBACK reach_file_handlers_ui_proc(HWND window, UINT message, WPARAM wparam,
                                                    LPARAM lparam)
{
    if (message == WM_NCCREATE)
    {
        const CREATESTRUCTW *create = reinterpret_cast<const CREATESTRUCTW *>(lparam);
        SetWindowLongPtrW(window, GWLP_USERDATA,
                          reinterpret_cast<LONG_PTR>(create->lpCreateParams));
    }
    reach_file_handler_provider *provider =
        reinterpret_cast<reach_file_handler_provider *>(GetWindowLongPtrW(window, GWLP_USERDATA));
    if (message == REACH_FILE_HANDLERS_READY_MESSAGE && provider != nullptr &&
        provider->request_ready != nullptr)
    {
        REACH_ASSERT_UI_THREAD();
        provider->request_ready(provider->user);
        return 0;
    }
    return DefWindowProcW(window, message, wparam, lparam);
}

static HWND reach_file_handlers_create_window(const wchar_t *class_name, WNDPROC proc, void *param)
{
    WNDCLASSW window_class = {};
    window_class.lpfnWndProc = proc;
    window_class.hInstance = GetModuleHandleW(nullptr);
    window_class.lpszClassName = class_name;
    if (RegisterClassW(&window_class) == 0 && GetLastError() != ERROR_CLASS_ALREADY_EXISTS)
    {
        return nullptr;
    }
    return CreateWindowExW(0, class_name, L"", 0, 0, 0, 0, 0, HWND_MESSAGE, nullptr,
                           GetModuleHandleW(nullptr), param);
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

static void reach_file_handlers_drain(HWND window)
{
    MSG message = {};
    while (PeekMessageW(&message, window, REACH_FILE_HANDLERS_COMMAND_MESSAGE,
                        REACH_FILE_HANDLERS_COMMAND_MESSAGE, PM_REMOVE))
    {
        delete reinterpret_cast<reach_file_handlers_command *>(message.lParam);
    }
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
    worker.window = reach_file_handlers_create_window(REACH_FILE_HANDLERS_WORKER_CLASS,
                                                      reach_file_handlers_worker_proc, nullptr);
    {
        std::lock_guard<std::mutex> lock(worker.state->mutex);
        worker.state->worker_window = worker.window;
    }
    g_fileHandlersWorker = &worker;
    SetEvent(ready);

    if (SUCCEEDED(com) && worker.window != nullptr)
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
        reach_file_handlers_drain(worker.window);
        DestroyWindow(worker.window);
    }
    worker.entries.clear();
    if (SUCCEEDED(com))
    {
        CoUninitialize();
    }
    return 0;
}

static void reach_file_handlers_stop(reach_file_handler_provider *provider)
{
    if (provider == nullptr || provider->state == nullptr)
    {
        return;
    }
    HWND ui_window = nullptr;
    {
        std::lock_guard<std::mutex> lock(provider->state->mutex);
        ui_window = provider->state->ui_window;
        provider->state->ui_window = nullptr;
        provider->state->pending.reset();
        if (provider->state->worker_window != nullptr)
        {
            (void)PostMessageW(provider->state->worker_window, WM_CLOSE, 0, 0);
        }
    }
    if (ui_window != nullptr)
    {
        DestroyWindow(ui_window);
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
    provider->request_ready = nullptr;
    provider->user = nullptr;
    provider->state.reset();
}

static reach_result reach_file_handlers_start(reach_file_handler_provider *provider,
                                              void (*request_ready_on_ui_thread)(void *user),
                                              void *user)
{
    REACH_ASSERT_UI_THREAD();
    if (provider == nullptr || request_ready_on_ui_thread == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }
    if (provider->thread != nullptr)
    {
        return REACH_OK;
    }
    provider->state = std::make_shared<reach_file_handlers_state>();
    provider->request_ready = request_ready_on_ui_thread;
    provider->user = user;
    provider->state->ui_window = reach_file_handlers_create_window(
        REACH_FILE_HANDLERS_UI_CLASS, reach_file_handlers_ui_proc, provider);
    reach_file_handlers_thread_start start = {provider->state,
                                              CreateEventW(nullptr, TRUE, FALSE, nullptr)};
    if (provider->state->ui_window != nullptr && start.ready != nullptr)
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
    if (provider->thread == nullptr)
    {
        reach_log_error("open with: the worker did not start");
        reach_file_handlers_stop(provider);
        return REACH_ERROR;
    }
    return REACH_OK;
}

static int32_t reach_file_handlers_take_request(reach_file_handler_provider *provider,
                                                reach_file_open_request *out_request)
{
    if (provider == nullptr || provider->state == nullptr || out_request == nullptr)
    {
        return 0;
    }
    std::unique_ptr<reach_file_open_request> request;
    {
        std::lock_guard<std::mutex> lock(provider->state->mutex);
        request = std::move(provider->state->pending);
    }
    if (request == nullptr)
    {
        return 0;
    }
    *out_request = *request;
    return 1;
}

static reach_result reach_file_handlers_post(reach_file_handler_provider *provider,
                                             const reach_file_handlers_command &command)
{
    if (provider == nullptr || provider->state == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }
    std::unique_ptr<reach_file_handlers_command> posted(new (std::nothrow)
                                                            reach_file_handlers_command(command));
    if (posted == nullptr)
    {
        return REACH_ERROR;
    }
    std::lock_guard<std::mutex> lock(provider->state->mutex);
    if (provider->state->worker_window == nullptr ||
        !PostMessageW(provider->state->worker_window, REACH_FILE_HANDLERS_COMMAND_MESSAGE, 0,
                      reinterpret_cast<LPARAM>(posted.get())))
    {
        return REACH_ERROR;
    }
    (void)posted.release();
    return REACH_OK;
}

static reach_result reach_file_handlers_open(reach_file_handler_provider *provider,
                                             uint64_t request_id, size_t handler_index)
{
    return reach_file_handlers_post(provider,
                                    {REACH_FILE_HANDLERS_OPEN, request_id, handler_index});
}

static reach_result reach_file_handlers_choose_program(reach_file_handler_provider *provider,
                                                       uint64_t request_id)
{
    return reach_file_handlers_post(provider, {REACH_FILE_HANDLERS_CHOOSE_PROGRAM, request_id, 0});
}

static reach_result reach_file_handlers_system_chooser(reach_file_handler_provider *provider,
                                                       uint64_t request_id)
{
    return reach_file_handlers_post(provider, {REACH_FILE_HANDLERS_SYSTEM_CHOOSER, request_id, 0});
}

static void reach_file_handlers_destroy(reach_file_handler_provider *provider)
{
    reach_file_handlers_stop(provider);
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
    out_port->ops = {reach_file_handlers_start,          reach_file_handlers_stop,
                     reach_file_handlers_take_request,   reach_file_handlers_open,
                     reach_file_handlers_choose_program, reach_file_handlers_system_chooser,
                     reach_file_handlers_destroy};
    return REACH_OK;
}
