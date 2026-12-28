#include "reach/adapters/windows/system_adapters.h"

#include "reach/ports/file_picker.h"
#include "reach/support/lazy_worker.h"

#include <windows.h>
#include <objbase.h>
#include <shlobj.h>
#include <shobjidl_core.h>
#include <wrl/client.h>

#include <memory>
#include <mutex>
#include <new>
#include <string>

using Microsoft::WRL::ComPtr;

static constexpr UINT REACH_FILE_PICKER_CLOSE = WM_APP + 1;
static constexpr wchar_t REACH_FILE_PICKER_CLASS[] = L"ReachFilePicker";

struct reach_file_picker_choice
{
    HWND owner = nullptr;
    std::wstring title;
    std::wstring filter_label;
    std::wstring filter_pattern;
    reach_file_picker_folder folder = REACH_FILE_PICKER_FOLDER_DEFAULT;
};

struct reach_file_picker
{
    reach_lazy_worker *worker = nullptr;
    HANDLE idle = nullptr;
    HWND close_window = nullptr;
    std::mutex mutex;
    reach_file_picker_callback_any_thread notify = nullptr;
    void *notify_user = nullptr;
    reach_file_picker_choice choice;
    int32_t open = 0;
    int32_t closing = 0;
    std::wstring picked;
};

static LRESULT CALLBACK reach_file_picker_close_proc(HWND window, UINT message, WPARAM wparam,
                                                     LPARAM lparam)
{
    if (message == REACH_FILE_PICKER_CLOSE)
    {
        IFileOpenDialog *dialog =
            reinterpret_cast<IFileOpenDialog *>(GetWindowLongPtrW(window, GWLP_USERDATA));
        if (dialog != nullptr)
        {
            ComPtr<IOleWindow> shown;
            HWND dialog_window = nullptr;
            if (SUCCEEDED(dialog->QueryInterface(IID_PPV_ARGS(&shown))) &&
                SUCCEEDED(shown->GetWindow(&dialog_window)) && dialog_window != nullptr)
            {
                PostMessageW(dialog_window, WM_COMMAND, IDCANCEL, 0);
            }
            else
            {
                (void)dialog->Close(HRESULT_FROM_WIN32(ERROR_CANCELLED));
            }
        }
        return 0;
    }
    return DefWindowProcW(window, message, wparam, lparam);
}

static HWND reach_file_picker_create_close_window(void)
{
    WNDCLASSW window_class = {};
    window_class.lpfnWndProc = reach_file_picker_close_proc;
    window_class.hInstance = GetModuleHandleW(nullptr);
    window_class.lpszClassName = REACH_FILE_PICKER_CLASS;
    if (RegisterClassW(&window_class) == 0 && GetLastError() != ERROR_CLASS_ALREADY_EXISTS)
    {
        return nullptr;
    }
    return CreateWindowExW(0, REACH_FILE_PICKER_CLASS, nullptr, 0, 0, 0, 0, 0, HWND_MESSAGE,
                           nullptr, window_class.hInstance, nullptr);
}

static int32_t reach_file_picker_closing(reach_file_picker *picker)
{
    std::lock_guard<std::mutex> lock(picker->mutex);
    return picker->closing;
}

static void reach_file_picker_open_at(IFileOpenDialog *dialog, reach_file_picker_folder folder)
{
    if (folder != REACH_FILE_PICKER_FOLDER_SYSTEM_SOUNDS)
    {
        return;
    }
    wchar_t path[MAX_PATH] = {};
    const UINT length = GetSystemWindowsDirectoryW(path, MAX_PATH);
    ComPtr<IShellItem> item;
    if (length > 0 && length < MAX_PATH && wcscat_s(path, L"\\Media") == 0 &&
        SUCCEEDED(SHCreateItemFromParsingName(path, nullptr, IID_PPV_ARGS(&item))))
    {
        (void)dialog->SetFolder(item.Get());
    }
}

static std::wstring reach_file_picker_show(reach_file_picker *picker,
                                           const reach_file_picker_choice &choice)
{
    ComPtr<IFileOpenDialog> dialog;
    if (FAILED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER,
                                IID_PPV_ARGS(&dialog))))
    {
        reach_log_error("file picker: the dialog did not start");
        return {};
    }
    const COMDLG_FILTERSPEC filter = {choice.filter_label.c_str(), choice.filter_pattern.c_str()};
    FILEOPENDIALOGOPTIONS options = 0;
    (void)dialog->GetOptions(&options);
    (void)dialog->SetOptions(options | FOS_FORCEFILESYSTEM | FOS_FILEMUSTEXIST |
                             FOS_STRICTFILETYPES);
    (void)dialog->SetFileTypes(1, &filter);
    (void)dialog->SetTitle(choice.title.c_str());
    reach_file_picker_open_at(dialog.Get(), choice.folder);
    SetWindowLongPtrW(picker->close_window, GWLP_USERDATA,
                      reinterpret_cast<LONG_PTR>(dialog.Get()));
    const HRESULT shown = reach_file_picker_closing(picker) ? HRESULT_FROM_WIN32(ERROR_CANCELLED)
                                                            : dialog->Show(choice.owner);
    SetWindowLongPtrW(picker->close_window, GWLP_USERDATA, 0);
    ComPtr<IShellItem> item;
    LPWSTR path = nullptr;
    if (FAILED(shown) || FAILED(dialog->GetResult(&item)) ||
        FAILED(item->GetDisplayName(SIGDN_FILESYSPATH, &path)))
    {
        return {};
    }
    std::wstring picked = path;
    CoTaskMemFree(path);
    if (picked.size() >= MAX_PATH)
    {
        reach_log_error("file picker: the chosen path is too long");
        return {};
    }
    return picked;
}

static std::wstring reach_file_picker_pick_on_worker(reach_file_picker *picker,
                                                     const reach_file_picker_choice &choice)
{
    if (FAILED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE)))
    {
        return {};
    }
    std::wstring picked;
    HWND close_window = reach_file_picker_create_close_window();
    {
        std::lock_guard<std::mutex> lock(picker->mutex);
        picker->close_window = close_window;
    }
    if (close_window != nullptr)
    {
        picked = reach_file_picker_show(picker, choice);
    }
    {
        std::lock_guard<std::mutex> lock(picker->mutex);
        picker->close_window = nullptr;
    }
    if (close_window != nullptr)
    {
        DestroyWindow(close_window);
    }
    CoUninitialize();
    return picked;
}

static void reach_file_picker_run_on_worker(void *user)
{
    reach_file_picker *picker = static_cast<reach_file_picker *>(user);
    reach_file_picker_choice choice;
    {
        std::lock_guard<std::mutex> lock(picker->mutex);
        choice = picker->choice;
    }
    std::wstring picked = reach_file_picker_pick_on_worker(picker, choice);
    reach_file_picker_callback_any_thread notify = nullptr;
    void *notify_user = nullptr;
    {
        std::lock_guard<std::mutex> lock(picker->mutex);
        picker->open = 0;
        picker->picked = std::move(picked);
        if (!picker->closing && !picker->picked.empty())
        {
            notify = picker->notify;
            notify_user = picker->notify_user;
        }
        SetEvent(picker->idle);
    }
    if (notify != nullptr)
    {
        notify(notify_user);
    }
}

static reach_result reach_file_picker_open(void *userdata, const reach_file_picker_request *request,
                                           reach_file_picker_callback_any_thread notify, void *user)
{
    reach_file_picker *picker = static_cast<reach_file_picker *>(userdata);
    if (picker == nullptr || request == nullptr || request->title == nullptr ||
        request->filter_label == nullptr || request->filter_pattern == nullptr || notify == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }
    std::lock_guard<std::mutex> lock(picker->mutex);
    if (picker->open)
    {
        return REACH_OK;
    }
    picker->notify = notify;
    picker->notify_user = user;
    picker->choice.owner = reinterpret_cast<HWND>(request->owner);
    picker->choice.title = reinterpret_cast<const wchar_t *>(request->title);
    picker->choice.filter_label = reinterpret_cast<const wchar_t *>(request->filter_label);
    picker->choice.filter_pattern = reinterpret_cast<const wchar_t *>(request->filter_pattern);
    picker->choice.folder = request->folder;
    ResetEvent(picker->idle);
    if (reach_lazy_worker_wake_any_thread(picker->worker) != REACH_OK)
    {
        SetEvent(picker->idle);
        return REACH_ERROR;
    }
    picker->open = 1;
    return REACH_OK;
}

static int32_t reach_file_picker_take(void *userdata, uint16_t *out_path, size_t capacity)
{
    reach_file_picker *picker = static_cast<reach_file_picker *>(userdata);
    if (picker == nullptr || out_path == nullptr)
    {
        return 0;
    }
    std::lock_guard<std::mutex> lock(picker->mutex);
    if (picker->picked.empty() || picker->picked.size() >= capacity)
    {
        return 0;
    }
    reach_copy_utf16(out_path, capacity,
                     reinterpret_cast<const uint16_t *>(picker->picked.c_str()));
    picker->picked.clear();
    return 1;
}

static void reach_file_picker_close_dialog(reach_file_picker *picker)
{
    {
        std::lock_guard<std::mutex> lock(picker->mutex);
        picker->closing = 1;
        if (picker->close_window != nullptr)
        {
            PostMessageW(picker->close_window, REACH_FILE_PICKER_CLOSE, 0, 0);
        }
    }
    while (MsgWaitForMultipleObjects(1, &picker->idle, FALSE, INFINITE, QS_SENDMESSAGE) ==
           WAIT_OBJECT_0 + 1)
    {
        MSG message = {};
        (void)PeekMessageW(&message, nullptr, 0, 0, PM_NOREMOVE | PM_QS_SENDMESSAGE);
    }
}

static void reach_file_picker_destroy(void *userdata)
{
    reach_file_picker *picker = static_cast<reach_file_picker *>(userdata);
    if (picker == nullptr)
    {
        return;
    }
    if (picker->worker != nullptr)
    {
        reach_file_picker_close_dialog(picker);
        reach_lazy_worker_destroy(picker->worker);
    }
    if (picker->idle != nullptr)
    {
        CloseHandle(picker->idle);
    }
    delete picker;
}

reach_result reach_windows_create_file_picker(reach_file_picker_port *out_port)
{
    if (out_port == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }
    *out_port = {};
    reach_file_picker *picker = new (std::nothrow) reach_file_picker();
    if (picker == nullptr)
    {
        return REACH_ERROR;
    }
    reach_lazy_worker_ops ops = {};
    ops.run_on_worker = reach_file_picker_run_on_worker;
    picker->idle = CreateEventW(nullptr, TRUE, TRUE, nullptr);
    if (picker->idle == nullptr ||
        reach_lazy_worker_create(ops, picker, &picker->worker) != REACH_OK)
    {
        reach_file_picker_destroy(picker);
        return REACH_ERROR;
    }
    out_port->userdata = picker;
    out_port->open = reach_file_picker_open;
    out_port->take = reach_file_picker_take;
    out_port->destroy = reach_file_picker_destroy;
    return REACH_OK;
}
