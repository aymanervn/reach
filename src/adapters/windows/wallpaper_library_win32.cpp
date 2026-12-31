#include "reach/adapters/windows/config_adapters.h"
#include "reach/support/lazy_worker.h"

#include <windows.h>
#include <shlwapi.h>
#include <wincodec.h>
#include <wrl/client.h>

#include <cstdio>
#include <mutex>
#include <new>
#include <string>
#include <utility>
#include <vector>

using Microsoft::WRL::ComPtr;

static constexpr UINT REACH_WALLPAPER_PROBE_SIZE = 32;
static constexpr int REACH_WALLPAPER_MAX_SAME_NAME = 100;

struct reach_wallpaper_keep_request
{
    std::wstring source;
    std::vector<std::wstring> in_use;
    reach_wallpaper_library_callback_any_thread notify = nullptr;
    void *notify_user = nullptr;
};

struct reach_wallpaper_library
{
    reach_lazy_worker *worker = nullptr;
    std::mutex mutex;
    reach_wallpaper_keep_request request;
    int32_t requested = 0;
    reach_wallpaper_keep_result result = {};
    int32_t finished = 0;
};

static HRESULT reach_wallpaper_probe_pixels(const std::wstring &path)
{
    ComPtr<IWICImagingFactory> factory;
    ComPtr<IWICBitmapDecoder> decoder;
    ComPtr<IWICBitmapFrameDecode> frame;
    ComPtr<IWICBitmapSource> converted;
    ComPtr<IWICBitmapScaler> scaler;
    HRESULT hr = CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
                                  IID_PPV_ARGS(&factory));
    if (SUCCEEDED(hr))
    {
        hr = factory->CreateDecoderFromFilename(path.c_str(), nullptr, GENERIC_READ,
                                                WICDecodeMetadataCacheOnDemand, &decoder);
    }
    if (SUCCEEDED(hr))
    {
        hr = decoder->GetFrame(0, &frame);
    }
    if (SUCCEEDED(hr))
    {
        hr = WICConvertBitmapSource(GUID_WICPixelFormat32bppPBGRA, frame.Get(), &converted);
    }
    if (SUCCEEDED(hr))
    {
        hr = factory->CreateBitmapScaler(&scaler);
    }
    if (SUCCEEDED(hr))
    {
        hr = scaler->Initialize(converted.Get(), REACH_WALLPAPER_PROBE_SIZE,
                                REACH_WALLPAPER_PROBE_SIZE, WICBitmapInterpolationModeFant);
    }
    if (SUCCEEDED(hr))
    {
        std::vector<BYTE> pixels(REACH_WALLPAPER_PROBE_SIZE * REACH_WALLPAPER_PROBE_SIZE * 4u);
        hr = scaler->CopyPixels(nullptr, REACH_WALLPAPER_PROBE_SIZE * 4u, (UINT)pixels.size(),
                                pixels.data());
    }
    return hr;
}

static HRESULT reach_wallpaper_probe(const std::wstring &path)
{
    const HRESULT com = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    const HRESULT hr = reach_wallpaper_probe_pixels(path);
    if (SUCCEEDED(com))
    {
        CoUninitialize();
    }
    return hr;
}

static int32_t reach_wallpaper_format_needs_codec(const std::wstring &path)
{
    const wchar_t *extension = PathFindExtensionW(path.c_str());
    return lstrcmpiW(extension, L".heic") == 0 || lstrcmpiW(extension, L".heif") == 0 ||
           lstrcmpiW(extension, L".avif") == 0;
}

static int32_t reach_wallpaper_same_path(const std::wstring &a, const std::wstring &b)
{
    return CompareStringOrdinal(a.c_str(), -1, b.c_str(), -1, TRUE) == CSTR_EQUAL;
}

static std::wstring reach_wallpaper_library_folder(void)
{
    uint16_t config_path[260] = {};
    if (reach_windows_default_config_path(config_path, 260) != REACH_OK)
    {
        return {};
    }
    const std::wstring path = reinterpret_cast<const wchar_t *>(config_path);
    return path.substr(0, path.find_last_of(L'\\') + 1) + L"wallpapers\\";
}

static void reach_wallpaper_library_prune(const std::wstring &folder,
                                          const reach_wallpaper_keep_request &request)
{
    WIN32_FIND_DATAW found = {};
    HANDLE search = FindFirstFileW((folder + L"*").c_str(), &found);
    if (search == INVALID_HANDLE_VALUE)
    {
        return;
    }
    do
    {
        const std::wstring path = folder + found.cFileName;
        int32_t keep = (found.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0 ||
                       reach_wallpaper_same_path(path, request.source);
        for (const std::wstring &in_use : request.in_use)
        {
            keep = keep || reach_wallpaper_same_path(path, in_use);
        }
        if (!keep)
        {
            (void)DeleteFileW(path.c_str());
        }
    } while (FindNextFileW(search, &found));
    FindClose(search);
}

static int32_t reach_wallpaper_same_file(const WIN32_FILE_ATTRIBUTE_DATA &a,
                                         const WIN32_FILE_ATTRIBUTE_DATA &b)
{
    return a.nFileSizeLow == b.nFileSizeLow && a.nFileSizeHigh == b.nFileSizeHigh &&
           CompareFileTime(&a.ftLastWriteTime, &b.ftLastWriteTime) == 0;
}

static std::wstring reach_wallpaper_library_copy(const std::wstring &folder,
                                                 const std::wstring &source)
{
    WIN32_FILE_ATTRIBUTE_DATA source_data = {};
    if (!GetFileAttributesExW(source.c_str(), GetFileExInfoStandard, &source_data) ||
        (!CreateDirectoryW(folder.c_str(), nullptr) && GetLastError() != ERROR_ALREADY_EXISTS))
    {
        return {};
    }
    const std::wstring extension = PathFindExtensionW(source.c_str());
    std::wstring name = PathFindFileNameW(source.c_str());
    name.resize(name.size() - extension.size());
    if (folder.size() + name.size() + extension.size() + 8 >= MAX_PATH)
    {
        name = L"wallpaper";
    }
    for (int number = 1; number <= REACH_WALLPAPER_MAX_SAME_NAME; ++number)
    {
        const std::wstring suffix = number == 1 ? L"" : L" (" + std::to_wstring(number) + L")";
        const std::wstring target = folder + name + suffix + extension;
        WIN32_FILE_ATTRIBUTE_DATA target_data = {};
        if (GetFileAttributesExW(target.c_str(), GetFileExInfoStandard, &target_data))
        {
            if (reach_wallpaper_same_file(source_data, target_data))
            {
                return target;
            }
            continue;
        }
        if (target.size() >= MAX_PATH || !CopyFileW(source.c_str(), target.c_str(), TRUE))
        {
            return {};
        }
        (void)SetFileAttributesW(target.c_str(), FILE_ATTRIBUTE_NORMAL);
        return target;
    }
    return {};
}

static reach_wallpaper_keep_result
reach_wallpaper_library_keep_blocking(const reach_wallpaper_keep_request &request)
{
    reach_wallpaper_keep_result result = {};
    const HRESULT probe = reach_wallpaper_probe(request.source);
    if (FAILED(probe))
    {
        char line[96] = {};
        snprintf(line, sizeof(line), "wallpaper: the picture did not open hr=0x%08X",
                 (unsigned)probe);
        reach_log_error(line);
        result.status = reach_wallpaper_format_needs_codec(request.source)
                            ? REACH_WALLPAPER_KEEP_NEEDS_CODEC
                            : REACH_WALLPAPER_KEEP_UNREADABLE;
        return result;
    }

    const std::wstring folder = reach_wallpaper_library_folder();
    std::wstring kept;
    if (!folder.empty())
    {
        reach_wallpaper_library_prune(folder, request);
        const std::wstring source_folder =
            request.source.substr(0, request.source.find_last_of(L'\\') + 1);
        kept = reach_wallpaper_same_path(source_folder, folder)
                   ? request.source
                   : reach_wallpaper_library_copy(folder, request.source);
    }
    if (kept.empty())
    {
        reach_log_error("wallpaper: the picture could not be copied");
        result.status = REACH_WALLPAPER_KEEP_COPY_FAILED;
        return result;
    }
    (void)reach_copy_utf16(result.path, 260, reinterpret_cast<const uint16_t *>(kept.c_str()));
    return result;
}

static reach_wallpaper_keep_request
reach_wallpaper_library_request(const uint16_t *source, const reach_config_snapshot *in_use)
{
    reach_wallpaper_keep_request request;
    request.source = reinterpret_cast<const wchar_t *>(source);
    request.in_use.emplace_back(reinterpret_cast<const wchar_t *>(in_use->wallpaper_path));
    for (const auto &path : in_use->monitor_wallpaper_paths)
    {
        request.in_use.emplace_back(reinterpret_cast<const wchar_t *>(path));
    }
    return request;
}

reach_wallpaper_keep_result reach_windows_keep_wallpaper(const uint16_t *source,
                                                         const reach_config_snapshot *in_use)
{
    return reach_wallpaper_library_keep_blocking(reach_wallpaper_library_request(source, in_use));
}

static void reach_wallpaper_library_run_on_worker(void *user)
{
    reach_wallpaper_library *library = static_cast<reach_wallpaper_library *>(user);
    reach_wallpaper_keep_request request;
    {
        std::lock_guard<std::mutex> lock(library->mutex);
        if (!library->requested)
        {
            return;
        }
        library->requested = 0;
        request = std::move(library->request);
    }
    const reach_wallpaper_keep_result result = reach_wallpaper_library_keep_blocking(request);
    {
        std::lock_guard<std::mutex> lock(library->mutex);
        library->result = result;
        library->finished = 1;
    }
    request.notify(request.notify_user);
}

static reach_result reach_wallpaper_library_keep(void *userdata, const uint16_t *source,
                                                 const reach_config_snapshot *in_use,
                                                 reach_wallpaper_library_callback_any_thread notify,
                                                 void *user)
{
    reach_wallpaper_library *library = static_cast<reach_wallpaper_library *>(userdata);
    if (library == nullptr || source == nullptr || source[0] == 0 || in_use == nullptr ||
        notify == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }
    reach_wallpaper_keep_request request = reach_wallpaper_library_request(source, in_use);
    request.notify = notify;
    request.notify_user = user;
    {
        std::lock_guard<std::mutex> lock(library->mutex);
        library->request = std::move(request);
        library->requested = 1;
        library->finished = 0;
    }
    return reach_lazy_worker_wake_any_thread(library->worker);
}

static int32_t reach_wallpaper_library_take(void *userdata, reach_wallpaper_keep_result *out_result)
{
    reach_wallpaper_library *library = static_cast<reach_wallpaper_library *>(userdata);
    if (library == nullptr || out_result == nullptr)
    {
        return 0;
    }
    std::lock_guard<std::mutex> lock(library->mutex);
    if (!library->finished)
    {
        return 0;
    }
    *out_result = library->result;
    library->finished = 0;
    return 1;
}

static void reach_wallpaper_library_destroy(void *userdata)
{
    reach_wallpaper_library *library = static_cast<reach_wallpaper_library *>(userdata);
    if (library != nullptr)
    {
        reach_lazy_worker_destroy(library->worker);
        delete library;
    }
}

reach_result reach_windows_create_wallpaper_library(reach_wallpaper_library_port *out_port)
{
    if (out_port == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }
    *out_port = {};
    reach_wallpaper_library *library = new (std::nothrow) reach_wallpaper_library();
    if (library == nullptr)
    {
        return REACH_ERROR;
    }
    reach_lazy_worker_ops ops = {};
    ops.run_on_worker = reach_wallpaper_library_run_on_worker;
    if (reach_lazy_worker_create(ops, library, &library->worker) != REACH_OK)
    {
        delete library;
        return REACH_ERROR;
    }
    out_port->userdata = library;
    out_port->keep = reach_wallpaper_library_keep;
    out_port->take = reach_wallpaper_library_take;
    out_port->destroy = reach_wallpaper_library_destroy;
    return REACH_OK;
}
