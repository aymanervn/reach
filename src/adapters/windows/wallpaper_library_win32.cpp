#include "reach/adapters/windows/config_adapters.h"
#include "reach/support/lazy_worker.h"
#include "wic_orientation_win32.h"

#include <windows.h>
#include <shellapi.h>
#include <shlwapi.h>
#include <shobjidl.h>
#include <wincodec.h>
#include <wrl/client.h>

#include <algorithm>
#include <cstdio>
#include <deque>
#include <memory>
#include <mutex>
#include <new>
#include <string>
#include <utility>
#include <vector>

using Microsoft::WRL::ComPtr;

static constexpr UINT REACH_WALLPAPER_PROBE_SIZE = 32;
static constexpr int REACH_WALLPAPER_MAX_SAME_NAME = 100;

enum reach_wallpaper_library_job_kind
{
    REACH_WALLPAPER_LIBRARY_KEEP,
    REACH_WALLPAPER_LIBRARY_REMOVE,
    REACH_WALLPAPER_LIBRARY_LIST
};

struct reach_wallpaper_library_job
{
    reach_wallpaper_library_job_kind kind;
    std::wstring path;
    reach_wallpaper_keep_reason reason;
    size_t monitor_index;
    uint64_t removals;
    std::vector<std::wstring> shown;
};

struct reach_wallpaper_library
{
    reach_lazy_worker *worker = nullptr;
    reach_wallpaper_library_callback_any_thread notify = nullptr;
    void *notify_user = nullptr;
    std::mutex mutex;
    std::deque<reach_wallpaper_library_job> jobs;
    std::deque<reach_wallpaper_library_job> adds;
    uint64_t removals = 0;
    int32_t closing = 0;
    int32_t worker_com_initialized = 0;
    std::deque<reach_wallpaper_keep_result> kept;
    std::unique_ptr<reach_wallpaper_listing> listing;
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

static std::wstring reach_wallpaper_canonical_path(const std::wstring &path)
{
    if (path.empty())
    {
        return {};
    }
    DWORD needed = GetFullPathNameW(path.c_str(), 0, nullptr, nullptr);
    if (needed == 0)
    {
        return {};
    }
    std::wstring result(needed, L'\0');
    DWORD written = GetFullPathNameW(path.c_str(), needed, result.data(), nullptr);
    if (written == 0 || written >= needed)
    {
        return {};
    }
    result.resize(written);
    return result;
}

static int32_t reach_wallpaper_library_holds(const std::wstring &folder, const std::wstring &path)
{
    const std::wstring canonical_folder = reach_wallpaper_canonical_path(folder);
    const std::wstring canonical_path = reach_wallpaper_canonical_path(path);
    if (canonical_folder.empty() || canonical_path.empty() || canonical_path.back() == L'\\')
    {
        return 0;
    }
    std::wstring expected_folder = canonical_folder;
    if (expected_folder.back() != L'\\')
    {
        expected_folder.push_back(L'\\');
    }
    const DWORD attributes = GetFileAttributesW(canonical_path.c_str());
    if (attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_DIRECTORY) != 0)
    {
        return 0;
    }
    const size_t slash = canonical_path.find_last_of(L'\\');
    if (slash == std::wstring::npos)
    {
        return 0;
    }
    return reach_wallpaper_same_path(canonical_path.substr(0, slash + 1), expected_folder);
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
        if (target.size() >= MAX_PATH)
        {
            return {};
        }
        if (!CopyFileW(source.c_str(), target.c_str(), TRUE))
        {
            if (GetLastError() == ERROR_FILE_EXISTS)
            {
                continue;
            }
            return {};
        }
        (void)SetFileAttributesW(target.c_str(), FILE_ATTRIBUTE_NORMAL);
        return target;
    }
    return {};
}

static reach_wallpaper_keep_result
reach_wallpaper_library_keep_blocking(const std::wstring &source,
                                      reach_wallpaper_keep_reason reason)
{
    reach_wallpaper_keep_result result = {};
    result.reason = reason;
    (void)reach_copy_utf16(result.source, 260, reinterpret_cast<const uint16_t *>(source.c_str()));
    const HRESULT probe = reach_wallpaper_probe_pixels(source);
    if (FAILED(probe))
    {
        char line[96] = {};
        snprintf(line, sizeof(line), "wallpaper: the picture did not open hr=0x%08X",
                 (unsigned)probe);
        reach_log_error(line);
        result.status =
            probe == WINCODEC_ERR_COMPONENTNOTFOUND && reach_wallpaper_format_needs_codec(source)
                ? REACH_WALLPAPER_KEEP_NEEDS_CODEC
                : REACH_WALLPAPER_KEEP_UNREADABLE;
        return result;
    }

    const std::wstring folder = reach_wallpaper_library_folder();
    std::wstring kept;
    if (!folder.empty())
    {
        kept = reach_wallpaper_library_holds(folder, source)
                   ? reach_wallpaper_canonical_path(source)
                   : reach_wallpaper_library_copy(folder, source);
    }
    if (kept.empty() ||
        reach_copy_utf16(result.path, 260, reinterpret_cast<const uint16_t *>(kept.c_str())) !=
            REACH_OK)
    {
        reach_log_error("wallpaper: the picture could not be copied");
        result.status = REACH_WALLPAPER_KEEP_COPY_FAILED;
        return result;
    }
    return result;
}

int32_t reach_windows_is_wallpaper_file(const uint16_t *path)
{
    if (path == nullptr || path[0] == 0)
    {
        return 0;
    }

    const wchar_t *extension = PathFindExtensionW(reinterpret_cast<const wchar_t *>(path));

    return lstrcmpiW(extension, L".jpg") == 0 || lstrcmpiW(extension, L".jpeg") == 0 ||
           lstrcmpiW(extension, L".jfif") == 0 || lstrcmpiW(extension, L".png") == 0 ||
           lstrcmpiW(extension, L".bmp") == 0 || lstrcmpiW(extension, L".webp") == 0 ||
           lstrcmpiW(extension, L".tif") == 0 || lstrcmpiW(extension, L".tiff") == 0 ||
           lstrcmpiW(extension, L".gif") == 0 || lstrcmpiW(extension, L".heic") == 0 ||
           lstrcmpiW(extension, L".heif") == 0 || lstrcmpiW(extension, L".avif") == 0 ||
           lstrcmpiW(extension, L".wdp") == 0 || lstrcmpiW(extension, L".jxr") == 0;
}

reach_wallpaper_keep_result reach_windows_keep_wallpaper(const uint16_t *source)
{
    if (source == nullptr || source[0] == 0)
    {
        reach_wallpaper_keep_result result = {};
        result.reason = REACH_WALLPAPER_KEEP_TO_SHOW;
        result.status = REACH_WALLPAPER_KEEP_UNREADABLE;
        return result;
    }
    const HRESULT com = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    const reach_wallpaper_keep_result result = reach_wallpaper_library_keep_blocking(
        reinterpret_cast<const wchar_t *>(source), REACH_WALLPAPER_KEEP_TO_SHOW);
    if (SUCCEEDED(com))
    {
        CoUninitialize();
    }
    return result;
}

static void reach_wallpaper_library_recycle(const std::wstring &path)
{
    const std::wstring canonical_path = reach_wallpaper_canonical_path(path);
    if (!reach_wallpaper_library_holds(reach_wallpaper_library_folder(), canonical_path))
    {
        return;
    }
    ComPtr<IFileOperation> operation;
    ComPtr<IShellItem> item;
    BOOL aborted = FALSE;
    HRESULT result = CoCreateInstance(CLSID_FileOperation, nullptr, CLSCTX_INPROC_SERVER,
                                      IID_PPV_ARGS(&operation));
    if (SUCCEEDED(result))
    {
        result = operation->SetOperationFlags(FOF_ALLOWUNDO | FOF_NOCONFIRMATION | FOF_SILENT |
                                              FOF_NOERRORUI | FOFX_RECYCLEONDELETE);
    }
    if (SUCCEEDED(result))
    {
        result = SHCreateItemFromParsingName(canonical_path.c_str(), nullptr, IID_PPV_ARGS(&item));
    }
    if (SUCCEEDED(result))
    {
        result = operation->DeleteItem(item.Get(), nullptr);
    }
    if (SUCCEEDED(result))
    {
        result = operation->PerformOperations();
    }
    if (operation != nullptr)
    {
        (void)operation->GetAnyOperationsAborted(&aborted);
    }
    if (FAILED(result) && result != HRESULT_FROM_WIN32(ERROR_CANCELLED) &&
        result != static_cast<HRESULT>(0x80270000) && !aborted)
    {
        reach_log_error("wallpaper: the picture could not be removed");
    }
}

static void reach_wallpaper_picture_size(const std::wstring &path, uint32_t *out_width,
                                         uint32_t *out_height)
{
    ComPtr<IWICImagingFactory> factory;
    ComPtr<IWICBitmapDecoder> decoder;
    ComPtr<IWICBitmapFrameDecode> frame;
    UINT width = 0;
    UINT height = 0;
    if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
                                IID_PPV_ARGS(&factory))) ||
        FAILED(factory->CreateDecoderFromFilename(path.c_str(), nullptr, GENERIC_READ,
                                                  WICDecodeMetadataCacheOnDemand, &decoder)) ||
        FAILED(decoder->GetFrame(0, &frame)) || FAILED(frame->GetSize(&width, &height)))
    {
        return;
    }
    if (reach_wic_transform_swaps_size(reach_wic_exif_transform(frame.Get())))
    {
        std::swap(width, height);
    }
    *out_width = width;
    *out_height = height;
}

static std::unique_ptr<reach_wallpaper_listing>
reach_wallpaper_library_list_blocking(const std::vector<std::wstring> &shown)
{
    std::unique_ptr<reach_wallpaper_listing> listing(new (std::nothrow) reach_wallpaper_listing());
    if (listing == nullptr)
    {
        return listing;
    }
    for (const std::wstring &path : shown)
    {
        reach_wallpaper_measure *measure = &listing->shown[listing->shown_count++];
        (void)reach_copy_utf16(measure->path, 260,
                               reinterpret_cast<const uint16_t *>(path.c_str()));
        reach_wallpaper_picture_size(path, &measure->width, &measure->height);
    }
    const std::wstring folder = reach_wallpaper_library_folder();
    std::vector<std::pair<FILETIME, std::wstring>> pictures;
    WIN32_FIND_DATAW found = {};
    HANDLE search =
        folder.empty() ? INVALID_HANDLE_VALUE : FindFirstFileW((folder + L"*").c_str(), &found);
    if (search == INVALID_HANDLE_VALUE)
    {
        return listing;
    }
    do
    {
        std::wstring path = folder + found.cFileName;
        if ((found.dwFileAttributes &
             (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_SYSTEM)) == 0 &&
            path.size() < MAX_PATH &&
            reach_windows_is_wallpaper_file(reinterpret_cast<const uint16_t *>(path.c_str())))
        {
            pictures.emplace_back(found.ftCreationTime, std::move(path));
        }
    } while (FindNextFileW(search, &found));
    FindClose(search);
    std::sort(pictures.begin(), pictures.end(),
              [](const auto &a, const auto &b)
              {
                  const LONG order = CompareFileTime(&a.first, &b.first);
                  return order != 0 ? order > 0 : a.second < b.second;
              });
    for (const auto &picture : pictures)
    {
        if (listing->count == REACH_WALLPAPER_LIBRARY_CAPACITY)
        {
            listing->has_more = 1;
            break;
        }
        if (reach_copy_utf16(listing->paths[listing->count], 260,
                             reinterpret_cast<const uint16_t *>(picture.second.c_str())) ==
            REACH_OK)
        {
            ++listing->count;
        }
    }
    return listing;
}

static void reach_wallpaper_library_attach_on_worker(void *user)
{
    reach_wallpaper_library *library = static_cast<reach_wallpaper_library *>(user);
    const HRESULT hr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
    library->worker_com_initialized = SUCCEEDED(hr) ? 1 : 0;
}

static void reach_wallpaper_library_detach_on_worker(void *user)
{
    reach_wallpaper_library *library = static_cast<reach_wallpaper_library *>(user);
    if (library->worker_com_initialized)
    {
        CoUninitialize();
        library->worker_com_initialized = 0;
    }
}

static void reach_wallpaper_library_run_on_worker(void *user)
{
    reach_wallpaper_library *library = static_cast<reach_wallpaper_library *>(user);
    for (;;)
    {
        reach_wallpaper_library_job job = {};
        {
            std::lock_guard<std::mutex> lock(library->mutex);
            if (library->closing)
            {
                return;
            }
            std::deque<reach_wallpaper_library_job> &next =
                library->jobs.empty() ? library->adds : library->jobs;
            if (next.empty())
            {
                return;
            }
            job = std::move(next.front());
            next.pop_front();
        }
        if (job.kind == REACH_WALLPAPER_LIBRARY_REMOVE)
        {
            reach_wallpaper_library_recycle(job.path);
            continue;
        }
        if (job.kind == REACH_WALLPAPER_LIBRARY_KEEP)
        {
            reach_wallpaper_keep_result kept =
                reach_wallpaper_library_keep_blocking(job.path, job.reason);
            kept.monitor_index = job.monitor_index;
            std::lock_guard<std::mutex> lock(library->mutex);
            if (library->closing)
            {
                return;
            }
            library->kept.push_back(kept);
        }
        else
        {
            std::unique_ptr<reach_wallpaper_listing> listing =
                reach_wallpaper_library_list_blocking(job.shown);
            std::lock_guard<std::mutex> lock(library->mutex);
            if (library->closing)
            {
                return;
            }
            if (job.removals != library->removals)
            {
                continue;
            }
            library->listing = std::move(listing);
        }
        {
            std::lock_guard<std::mutex> lock(library->mutex);
            if (library->closing)
            {
                return;
            }
        }
        library->notify(library->notify_user);
    }
}

static reach_result reach_wallpaper_library_queue(reach_wallpaper_library *library,
                                                  reach_wallpaper_library_job job)
{
    if (library == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }
    {
        std::lock_guard<std::mutex> lock(library->mutex);
        if (job.kind == REACH_WALLPAPER_LIBRARY_REMOVE)
        {
            ++library->removals;
            library->listing.reset();
        }
        else if (job.kind == REACH_WALLPAPER_LIBRARY_LIST)
        {
            library->jobs.erase(
                std::remove_if(library->jobs.begin(), library->jobs.end(),
                               [](const reach_wallpaper_library_job &queued)
                               { return queued.kind == REACH_WALLPAPER_LIBRARY_LIST; }),
                library->jobs.end());
        }
        const int32_t adds =
            job.kind == REACH_WALLPAPER_LIBRARY_KEEP && job.reason == REACH_WALLPAPER_KEEP_TO_ADD;
        job.removals = library->removals;
        (adds ? library->adds : library->jobs).push_back(std::move(job));
    }
    return reach_lazy_worker_wake_any_thread(library->worker);
}

static reach_result reach_wallpaper_library_keep(void *userdata, const uint16_t *source,
                                                 reach_wallpaper_keep_reason reason,
                                                 size_t monitor_index)
{
    if (source == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }
    return reach_wallpaper_library_queue(static_cast<reach_wallpaper_library *>(userdata),
                                         {REACH_WALLPAPER_LIBRARY_KEEP,
                                          reinterpret_cast<const wchar_t *>(source),
                                          reason,
                                          monitor_index,
                                          0,
                                          {}});
}

static reach_result reach_wallpaper_library_remove(void *userdata, const uint16_t *path)
{
    if (path == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }
    return reach_wallpaper_library_queue(static_cast<reach_wallpaper_library *>(userdata),
                                         {REACH_WALLPAPER_LIBRARY_REMOVE,
                                          reinterpret_cast<const wchar_t *>(path),
                                          REACH_WALLPAPER_KEEP_TO_ADD,
                                          0,
                                          0,
                                          {}});
}

static reach_result reach_wallpaper_library_list(void *userdata, const uint16_t *const *shown,
                                                 size_t shown_count)
{
    if ((shown == nullptr && shown_count > 0) || shown_count > REACH_MAX_WALLPAPER_MONITORS)
    {
        return REACH_INVALID_ARGUMENT;
    }
    reach_wallpaper_library_job job = {REACH_WALLPAPER_LIBRARY_LIST};
    for (size_t index = 0; index < shown_count; ++index)
    {
        if (shown[index] == nullptr)
        {
            continue;
        }
        const std::wstring path = reinterpret_cast<const wchar_t *>(shown[index]);
        if (!path.empty() && std::find(job.shown.begin(), job.shown.end(), path) == job.shown.end())
        {
            job.shown.push_back(path);
        }
    }
    return reach_wallpaper_library_queue(static_cast<reach_wallpaper_library *>(userdata),
                                         std::move(job));
}

static int32_t reach_wallpaper_library_take_kept(void *userdata,
                                                 reach_wallpaper_keep_result *out_result)
{
    reach_wallpaper_library *library = static_cast<reach_wallpaper_library *>(userdata);
    if (library == nullptr || out_result == nullptr)
    {
        return 0;
    }
    std::lock_guard<std::mutex> lock(library->mutex);
    if (library->kept.empty())
    {
        return 0;
    }
    *out_result = library->kept.front();
    library->kept.pop_front();
    return 1;
}

static int32_t reach_wallpaper_library_take_listing(void *userdata,
                                                    reach_wallpaper_listing *out_listing)
{
    reach_wallpaper_library *library = static_cast<reach_wallpaper_library *>(userdata);
    if (library == nullptr || out_listing == nullptr)
    {
        return 0;
    }
    std::lock_guard<std::mutex> lock(library->mutex);
    if (library->listing == nullptr)
    {
        return 0;
    }
    *out_listing = *library->listing;
    library->listing.reset();
    return 1;
}

static void reach_wallpaper_library_destroy(void *userdata)
{
    reach_wallpaper_library *library = static_cast<reach_wallpaper_library *>(userdata);
    if (library != nullptr)
    {
        {
            std::lock_guard<std::mutex> lock(library->mutex);
            library->closing = 1;
            library->jobs.clear();
            library->adds.clear();
        }
        reach_lazy_worker_destroy(library->worker);
        delete library;
    }
}

reach_result
reach_windows_create_wallpaper_library(reach_wallpaper_library_callback_any_thread notify,
                                       void *notify_user, reach_wallpaper_library_port *out_port)
{
    if (out_port == nullptr || notify == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }
    *out_port = {};
    reach_wallpaper_library *library = new (std::nothrow) reach_wallpaper_library();
    if (library == nullptr)
    {
        return REACH_ERROR;
    }
    library->notify = notify;
    library->notify_user = notify_user;
    reach_lazy_worker_ops ops = {};
    ops.attach_on_worker = reach_wallpaper_library_attach_on_worker;
    ops.detach_on_worker = reach_wallpaper_library_detach_on_worker;
    ops.run_on_worker = reach_wallpaper_library_run_on_worker;
    if (reach_lazy_worker_create(ops, library, &library->worker) != REACH_OK)
    {
        delete library;
        return REACH_ERROR;
    }
    out_port->userdata = library;
    out_port->keep = reach_wallpaper_library_keep;
    out_port->remove = reach_wallpaper_library_remove;
    out_port->list = reach_wallpaper_library_list;
    out_port->take_kept = reach_wallpaper_library_take_kept;
    out_port->take_listing = reach_wallpaper_library_take_listing;
    out_port->destroy = reach_wallpaper_library_destroy;
    return REACH_OK;
}
