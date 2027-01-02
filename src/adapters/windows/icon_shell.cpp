#include "reach/adapters/windows/render_adapters.h"
#include "shortcut_win32.h"

#include "monochrome_icon.h"
#include "reach/ports/icon_provider.h"
#include "package_store_path.h"
#include "windows_icon_handle_internal.h"

#include <appmodel.h>
#include <commctrl.h>
#include <commoncontrols.h>
#include <shellapi.h>
#include <shlobj.h>
#include <shlwapi.h>
#include <shobjidl.h>
#include <wincodec.h>

#include <climits>
#include <cstdlib>
#include <cstdio>
#include <new>
#include <vector>

struct reach_icon_provider
{
    HWND listener;
    UINT shell_hook;
    ULONG subscription;
    reach_icon_changed_fn changed;
    void *user;
};

void reach_windows_window_icon_ref(uint64_t window, uint32_t pid, uint16_t *out, size_t count)
{
    _snwprintf_s(reinterpret_cast<wchar_t *>(out), count, _TRUNCATE, L"window-icon:%llu:%u",
                 static_cast<unsigned long long>(window), static_cast<unsigned>(pid));
}

static constexpr UINT REACH_ICON_FILE_CHANGED = WM_APP + 1;

static LRESULT CALLBACK reach_icon_listener(HWND hwnd, UINT message, WPARAM wp, LPARAM lp)
{
    auto *provider =
        reinterpret_cast<reach_icon_provider *>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (!provider || !provider->changed)
        return DefWindowProcW(hwnd, message, wp, lp);
    if (message == provider->shell_hook && wp == HSHELL_REDRAW && lp)
    {
        DWORD pid = 0;
        if (GetWindowThreadProcessId(reinterpret_cast<HWND>(lp), &pid) &&
            pid != GetCurrentProcessId())
        {
            uint16_t ref[80] = {};
            reach_windows_window_icon_ref(static_cast<uint64_t>(lp), pid, ref, 80);
            provider->changed(provider->user, ref);
        }
        return 0;
    }
    if (message == REACH_ICON_FILE_CHANGED)
    {
        PIDLIST_ABSOLUTE *items = nullptr;
        LONG event = 0;
        HANDLE lock = SHChangeNotification_Lock(reinterpret_cast<HANDLE>(wp),
                                                static_cast<DWORD>(lp), &items, &event);
        if (lock)
        {
            wchar_t path[MAX_PATH] = {};
            if (items)
            {
                auto item = items[(event & SHCNE_RENAMEITEM) ? 1 : 0];
                if (item && !SHGetPathFromIDListW(item, path))
                    path[0] = 0;
            }
            SHChangeNotification_Unlock(lock);
            if (path[0])
                provider->changed(provider->user, reinterpret_cast<const uint16_t *>(path));
        }
        return 0;
    }
    return DefWindowProcW(hwnd, message, wp, lp);
}

static void reach_icon_watch(reach_icon_provider *provider, reach_icon_changed_fn changed,
                             void *user)
{
    provider->changed = changed;
    provider->user = user;
    if (!changed || provider->listener)
        return;
    WNDCLASSW wc = {};
    wc.lpfnWndProc = reach_icon_listener;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.lpszClassName = L"ReachIconListener";
    if (!RegisterClassW(&wc) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS)
        return;
    provider->listener =
        CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, wc.lpszClassName, L"", WS_POPUP, 0, 0,
                        0, 0, nullptr, nullptr, wc.hInstance, nullptr);
    if (!provider->listener)
        return;
    SetWindowLongPtrW(provider->listener, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(provider));
    provider->shell_hook = RegisterWindowMessageW(L"SHELLHOOK");
    if (provider->shell_hook)
        RegisterShellHookWindow(provider->listener);
    SHChangeNotifyEntry target = {nullptr, TRUE};
    provider->subscription = SHChangeNotifyRegister(
        provider->listener, SHCNRF_NewDelivery | SHCNRF_ShellLevel,
        SHCNE_CREATE | SHCNE_UPDATEITEM | SHCNE_RENAMEITEM, REACH_ICON_FILE_CHANGED, 1, &target);
}

struct reach_icon_com_scope
{
    HRESULT hr;
    int32_t uninitialize;

    reach_icon_com_scope()
        : hr(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED)), uninitialize(SUCCEEDED(hr) ? 1 : 0)
    {
    }

    ~reach_icon_com_scope()
    {
        if (uninitialize)
        {
            CoUninitialize();
        }
    }
};

static int32_t reach_icon_copy_path(wchar_t *dst, DWORD dst_count, const wchar_t *src)
{
    if (dst == nullptr || dst_count == 0 || src == nullptr || src[0] == 0)
    {
        return 0;
    }
    return wcscpy_s(dst, dst_count, src) == 0;
}

static int32_t reach_icon_resolve_search_path(const wchar_t *path, wchar_t *resolved,
                                              DWORD resolved_count)
{
    if (path == nullptr || resolved == nullptr || resolved_count == 0)
    {
        return 0;
    }

    DWORD length = SearchPathW(nullptr, path, nullptr, resolved_count, resolved, nullptr);
    return length > 0 && length < resolved_count;
}

static int32_t reach_icon_path_exists(const wchar_t *path)
{
    return GetFileAttributesW(path) != INVALID_FILE_ATTRIBUTES;
}

static int32_t reach_icon_self_aumid_path(const wchar_t *path, wchar_t *out_path,
                                          DWORD out_path_count)
{
    if (path == nullptr || out_path == nullptr || out_path_count == 0 ||
        _wcsnicmp(path, L"shell:AppsFolder\\", 17) != 0)
    {
        return 0;
    }

    wchar_t self_aumid[APPLICATION_USER_MODEL_ID_MAX_LENGTH] = {};
    UINT32 aumid_length = ARRAYSIZE(self_aumid);
    if (GetCurrentApplicationUserModelId(&aumid_length, self_aumid) != ERROR_SUCCESS ||
        self_aumid[0] == 0 || lstrcmpiW(path + 17, self_aumid) != 0)
    {
        return 0;
    }

    DWORD module_length = GetModuleFileNameW(nullptr, out_path, out_path_count);
    if (module_length == 0 || module_length >= out_path_count)
    {
        out_path[0] = 0;
        return 0;
    }
    return 1;
}

static int32_t reach_icon_current_package_path(const wchar_t *path, wchar_t *out_path,
                                               DWORD out_path_count)
{
    wchar_t family_name[PACKAGE_FAMILY_NAME_MAX_LENGTH + 1] = {};
    const wchar_t *relative = nullptr;
    if (path == nullptr || path[0] == 0 || out_path == nullptr || out_path_count == 0 ||
        reach_icon_path_exists(path) ||
        !reach_package_store_path_split(path, family_name, ARRAYSIZE(family_name), &relative))
    {
        return 0;
    }

    UINT32 count = 0;
    UINT32 buffer_length = 0;
    if (GetPackagesByPackageFamily(family_name, &count, nullptr, &buffer_length, nullptr) !=
            ERROR_INSUFFICIENT_BUFFER ||
        count == 0 || buffer_length == 0)
    {
        return 0;
    }
    std::vector<PWSTR> full_names(count);
    std::vector<wchar_t> buffer(buffer_length);
    if (GetPackagesByPackageFamily(family_name, &count, full_names.data(), &buffer_length,
                                   buffer.data()) != ERROR_SUCCESS)
    {
        return 0;
    }

    for (UINT32 index = 0; index < count; ++index)
    {
        wchar_t root[MAX_PATH] = {};
        UINT32 root_length = MAX_PATH;
        if (GetPackagePathByFullName(full_names[index], &root_length, root) != ERROR_SUCCESS)
        {
            continue;
        }
        if (swprintf_s(out_path, out_path_count, L"%ls\\%ls", root, relative) > 0 &&
            reach_icon_path_exists(out_path))
        {
            return 1;
        }
    }
    out_path[0] = 0;
    return 0;
}

static const wchar_t *reach_icon_expand_env(const wchar_t *path, wchar_t *expanded,
                                            DWORD expanded_count)
{
    if (path == nullptr || expanded == nullptr || expanded_count == 0 ||
        wcschr(path, L'%') == nullptr)
    {
        return path;
    }

    DWORD length = ExpandEnvironmentStringsW(path, expanded, expanded_count);
    return length > 0 && length <= expanded_count ? expanded : path;
}

static int32_t reach_icon_split_resource_ref(const wchar_t *path, wchar_t *out_path,
                                             DWORD out_path_count, int *out_icon_index)
{
    if (path == nullptr || out_path == nullptr || out_path_count == 0 || out_icon_index == nullptr)
    {
        return 0;
    }

    *out_icon_index = 0;
    out_path[0] = 0;

    const wchar_t *comma = wcsrchr(path, L',');
    if (comma == nullptr || comma == path || comma[1] == 0)
    {
        return 0;
    }

    wchar_t *end = nullptr;
    long icon_index = wcstol(comma + 1, &end, 10);
    if (end == comma + 1 || *end != 0 || icon_index < INT_MIN || icon_index > INT_MAX)
    {
        return 0;
    }

    size_t path_count = (size_t)(comma - path);
    if (path_count == 0 || path_count >= out_path_count)
    {
        return 0;
    }

    wmemcpy(out_path, path, path_count);
    out_path[path_count] = 0;
    *out_icon_index = (int)icon_index;
    return 1;
}

static HBITMAP reach_icon_bitmap_from_shell_item_image_factory(const wchar_t *path, int32_t size_px)
{
    if (path == nullptr || path[0] == 0)
    {
        return nullptr;
    }

    IShellItemImageFactory *factory = nullptr;
    HRESULT hr = SHCreateItemFromParsingName(path, nullptr, IID_PPV_ARGS(&factory));

    if (FAILED(hr) || factory == nullptr)
    {
        return nullptr;
    }

    int32_t requested_size = size_px;
    if (requested_size < 64)
    {
        requested_size = 64;
    }

    SIZE size = {};
    size.cx = requested_size;
    size.cy = requested_size;

    HBITMAP bitmap = nullptr;
    hr = factory->GetImage(size, SIIGBF_BIGGERSIZEOK | SIIGBF_ICONONLY, &bitmap);

    factory->Release();

    return SUCCEEDED(hr) ? bitmap : nullptr;
}

static HICON reach_icon_from_shell_file_info(const wchar_t *path, int32_t size_px)
{
    if (path == nullptr || path[0] == 0)
    {
        return nullptr;
    }

    SHFILEINFOW info = {};
    UINT flags = SHGFI_ICON | (size_px > 32 ? SHGFI_LARGEICON : SHGFI_SMALLICON);
    DWORD_PTR result = SHGetFileInfoW(path, 0, &info, sizeof(info), flags);
    return result != 0 ? info.hIcon : nullptr;
}

static HICON reach_icon_from_system_image_list_size(const wchar_t *path, int image_list_size)
{
    if (path == nullptr || path[0] == 0)
    {
        return nullptr;
    }

    SHFILEINFOW info = {};
    DWORD_PTR result = SHGetFileInfoW(path, 0, &info, sizeof(info), SHGFI_SYSICONINDEX);
    if (result == 0 || info.iIcon < 0)
    {
        return nullptr;
    }

    IImageList *image_list = nullptr;
    HRESULT hr =
        SHGetImageList(image_list_size, IID_IImageList, reinterpret_cast<void **>(&image_list));
    if (FAILED(hr) || image_list == nullptr)
    {
        return nullptr;
    }

    HICON icon = nullptr;
    hr = image_list->GetIcon(info.iIcon, ILD_TRANSPARENT, &icon);
    image_list->Release();
    return SUCCEEDED(hr) ? icon : nullptr;
}

static HICON reach_icon_from_system_image_list(const wchar_t *path, int32_t size_px)
{
    HICON icon = nullptr;
    if (size_px > 96)
    {
        icon = reach_icon_from_system_image_list_size(path, SHIL_JUMBO);
        if (icon != nullptr)
        {
            return icon;
        }
    }
    return reach_icon_from_system_image_list_size(path, SHIL_EXTRALARGE);
}

static HICON reach_icon_from_extract_icon(const wchar_t *path, int32_t size_px, int icon_index)
{
    if (path == nullptr || path[0] == 0)
    {
        return nullptr;
    }

    int32_t requested_size = size_px;
    if (requested_size < 64)
    {
        requested_size = 64;
    }
    if (requested_size > 256)
    {
        requested_size = 256;
    }

    HICON icon = nullptr;
    UINT icon_id = 0;

    UINT count = PrivateExtractIconsW(path, icon_index, requested_size, requested_size, &icon,
                                      &icon_id, 1, 0);

    return count > 0 && icon != nullptr ? icon : nullptr;
}

static HICON reach_icon_from_apps_folder_extract_icon(const wchar_t *path, int32_t size_px)
{
    if (path == nullptr || _wcsnicmp(path, L"shell:AppsFolder\\", 17) != 0)
    {
        return nullptr;
    }

    IShellItem *item = nullptr;
    if (FAILED(SHCreateItemFromParsingName(path, nullptr, IID_PPV_ARGS(&item))) || item == nullptr)
    {
        return nullptr;
    }

    IExtractIconW *extract = nullptr;
    HRESULT hr = item->BindToHandler(nullptr, BHID_SFUIObject, IID_PPV_ARGS(&extract));
    item->Release();
    if (FAILED(hr) || extract == nullptr)
    {
        return nullptr;
    }

    wchar_t icon_file[MAX_PATH] = {};
    int icon_index = 0;
    UINT flags = 0;
    hr = extract->GetIconLocation(0, icon_file, MAX_PATH, &icon_index, &flags);
    HICON result = nullptr;
    if (hr == S_OK)
    {
        int32_t requested_size = size_px;
        if (requested_size < 64)
        {
            requested_size = 64;
        }
        if (requested_size > 256)
        {
            requested_size = 256;
        }

        HICON large_icon = nullptr;
        HICON small_icon = nullptr;
        HRESULT extract_hr = extract->Extract(icon_file, icon_index, &large_icon, &small_icon,
                                              MAKELONG(requested_size, 16));
        if (small_icon != nullptr)
        {
            DestroyIcon(small_icon);
        }
        if (extract_hr == S_OK && large_icon != nullptr)
        {
            result = large_icon;
        }
        else
        {
            if (large_icon != nullptr)
            {
                DestroyIcon(large_icon);
            }
            if (extract_hr == S_FALSE && (flags & GIL_NOTFILENAME) == 0 && icon_file[0] != 0)
            {
                result = reach_icon_from_extract_icon(icon_file, size_px, icon_index);
            }
        }
    }

    extract->Release();
    return result;
}

uint64_t reach_windows_icon_load_resource_ref(const wchar_t *resource_ref, int32_t size_px)
{
    if (resource_ref == nullptr || resource_ref[0] == 0)
    {
        return 0;
    }

    wchar_t expanded[512] = {};
    const wchar_t *source = reach_icon_expand_env(resource_ref, expanded,
                                                  (DWORD)(sizeof(expanded) / sizeof(expanded[0])));
    wchar_t split_path[512] = {};
    int icon_index = 0;
    const wchar_t *icon_path =
        reach_icon_split_resource_ref(
            source, split_path, (DWORD)(sizeof(split_path) / sizeof(split_path[0])), &icon_index)
            ? split_path
            : source;
    HICON icon = reach_icon_from_extract_icon(icon_path, size_px, icon_index);
    return reach_windows_icon_id_from_hicon(icon);
}

static uint64_t reach_icon_make_monochrome(uint64_t source_id)
{
    reach_windows_icon *entry = reach_windows_icon_retain(source_id);
    if (entry == nullptr)
    {
        return 0;
    }
    IWICImagingFactory *factory = nullptr;
    HRESULT hr = CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
                                  IID_PPV_ARGS(&factory));
    if (FAILED(hr) || factory == nullptr)
    {
        reach_windows_icon_release(entry);
        return 0;
    }

    IWICBitmap *wic_bitmap = nullptr;
    if (entry->kind == REACH_WINDOWS_ICON_KIND_HICON && entry->hicon != nullptr)
    {
        hr = factory->CreateBitmapFromHICON(entry->hicon, &wic_bitmap);
    }
    else if (entry->kind == REACH_WINDOWS_ICON_KIND_HBITMAP && entry->hbitmap != nullptr)
    {
        hr = factory->CreateBitmapFromHBITMAP(entry->hbitmap, nullptr, WICBitmapUseAlpha,
                                              &wic_bitmap);
    }
    else
    {
        hr = E_FAIL;
    }
    reach_windows_icon_release(entry);

    IWICFormatConverter *converter = nullptr;
    if (SUCCEEDED(hr) && wic_bitmap != nullptr)
    {
        hr = factory->CreateFormatConverter(&converter);
    }
    if (SUCCEEDED(hr) && converter != nullptr)
    {
        hr =
            converter->Initialize(wic_bitmap, GUID_WICPixelFormat32bppBGRA, WICBitmapDitherTypeNone,
                                  nullptr, 0.0f, WICBitmapPaletteTypeCustom);
    }

    UINT width = 0;
    UINT height = 0;
    if (SUCCEEDED(hr) && converter != nullptr)
    {
        hr = converter->GetSize(&width, &height);
    }

    uint64_t result_id = 0;
    if (SUCCEEDED(hr) && width > 0 && height > 0 && width <= 1024 && height <= 1024)
    {
        const UINT stride = width * 4;
        const size_t byte_count = (size_t)stride * (size_t)height;
        std::vector<uint8_t> src(byte_count);
        if (SUCCEEDED(converter->CopyPixels(nullptr, stride, (UINT)byte_count, src.data())))
        {
            BITMAPINFO bmi = {};
            bmi.bmiHeader.biSize = sizeof(bmi.bmiHeader);
            bmi.bmiHeader.biWidth = (LONG)width;
            bmi.bmiHeader.biHeight = -(LONG)height;
            bmi.bmiHeader.biPlanes = 1;
            bmi.bmiHeader.biBitCount = 32;
            bmi.bmiHeader.biCompression = BI_RGB;
            void *bits = nullptr;
            HBITMAP dib = CreateDIBSection(nullptr, &bmi, DIB_RGB_COLORS, &bits, nullptr, 0);
            if (dib != nullptr && bits != nullptr)
            {
                reach_monochrome_icon_mask_bgra(src.data(), static_cast<uint8_t *>(bits),
                                                (size_t)width * (size_t)height, 0);
                result_id = reach_windows_icon_id_from_hbitmap(dib);
                if (result_id == 0)
                {
                    DeleteObject(dib);
                }
            }
            else if (dib != nullptr)
            {
                DeleteObject(dib);
            }
        }
    }

    if (converter != nullptr)
        converter->Release();
    if (wic_bitmap != nullptr)
        wic_bitmap->Release();
    factory->Release();
    return result_id;
}

static HICON reach_icon_copy_window(const wchar_t *source, int32_t size)
{
    unsigned long long value = 0;
    unsigned pid = 0;
    if (swscanf_s(source, L"window-icon:%llu:%u", &value, &pid) != 2 || !value || !pid ||
        pid == GetCurrentProcessId())
        return nullptr;
    HWND hwnd = reinterpret_cast<HWND>(static_cast<uintptr_t>(value));
    DWORD owner = 0;
    if (!GetWindowThreadProcessId(hwnd, &owner) || owner != pid)
        return nullptr;
    const WPARAM kinds[] = {ICON_BIG, ICON_SMALL2, ICON_SMALL};
    for (WPARAM kind : kinds)
    {
        DWORD_PTR icon = 0;
        if (!SendMessageTimeoutW(hwnd, WM_GETICON, kind, GetDpiForWindow(hwnd),
                                 SMTO_ABORTIFHUNG | SMTO_ERRORONEXIT, 40, &icon))
            break;
        if (icon)
        {
            HICON copy = CopyIcon(reinterpret_cast<HICON>(icon));
            if (copy)
                return copy;
        }
    }
    const int large = size <= 16 ? GCLP_HICONSM : GCLP_HICON;
    auto icon = GetClassLongPtrW(hwnd, large);
    if (!icon)
        icon = GetClassLongPtrW(hwnd, large == GCLP_HICON ? GCLP_HICONSM : GCLP_HICON);
    return icon ? CopyIcon(reinterpret_cast<HICON>(icon)) : nullptr;
}

static reach_result reach_icon_load(reach_icon_provider *provider,
                                    const reach_icon_request *request, reach_icon_handle *out_icon)
{
    REACH_ASSERT(provider != nullptr);
    REACH_ASSERT(request != nullptr);
    REACH_ASSERT(out_icon != nullptr);
    if (provider == nullptr || request == nullptr || out_icon == nullptr || request->path[0] == 0)
    {
        return REACH_INVALID_ARGUMENT;
    }

    reach_icon_com_scope com_scope;

    const wchar_t *raw_path = reinterpret_cast<const wchar_t *>(request->path);
    if (wcsncmp(raw_path, L"window-icon:", 12) == 0)
    {
        *out_icon = {};
        out_icon->id =
            reach_windows_icon_id_from_hicon(reach_icon_copy_window(raw_path, request->size_px));
        return out_icon->id ? REACH_OK : REACH_ERROR;
    }
    wchar_t expanded_path[512] = {};
    const wchar_t *requested_path = reach_icon_expand_env(
        raw_path, expanded_path, (DWORD)(sizeof(expanded_path) / sizeof(expanded_path[0])));
    wchar_t resource_ref_path[512] = {};
    wchar_t resolved[260] = {};
    reach_windows_shortcut_info shortcut_info = {};
    const wchar_t *icon_path = requested_path;
    int icon_index = 0;
    int32_t resource_ref = reach_icon_split_resource_ref(
        requested_path, resource_ref_path,
        (DWORD)(sizeof(resource_ref_path) / sizeof(resource_ref_path[0])), &icon_index);
    int32_t shortcut = 0;
    if (resource_ref)
    {
        icon_path = resource_ref_path;
    }
    else
    {
        shortcut = lstrcmpiW(PathFindExtensionW(requested_path), L".lnk") == 0 &&
                   reach_windows_read_shortcut(requested_path, &shortcut_info);
        if (shortcut && shortcut_info.icon_path[0] != 0)
        {
            icon_path = shortcut_info.icon_path;
            icon_index = shortcut_info.icon_index;
        }
        else if (shortcut && shortcut_info.target_path[0] != 0)
        {
            icon_path = shortcut_info.target_path;
        }
        else if (reach_icon_resolve_search_path(requested_path, resolved, 260))
        {
            icon_path = resolved;
        }
        else
        {
            (void)reach_icon_copy_path(resolved, 260, requested_path);
            icon_path = resolved;
        }
    }

    wchar_t package_path[MAX_PATH] = {};
    if (reach_icon_self_aumid_path(icon_path, package_path, MAX_PATH) ||
        reach_icon_current_package_path(icon_path, package_path, MAX_PATH))
    {
        icon_path = package_path;
    }

    uint64_t icon_id = 0;
    HICON hicon = nullptr;
    const wchar_t *extension = PathFindExtensionW(icon_path);
    int32_t is_exe = lstrcmpiW(extension, L".exe") == 0;
    // WORKAROUND: the shell item, image list and file-info paths ignore a "file,index" index, so an
    // indexed reference is extracted first.
    int32_t indexed = resource_ref || (shortcut && shortcut_info.icon_path[0] != 0) || is_exe;
    if (indexed)
    {
        hicon = reach_icon_from_extract_icon(icon_path, request->size_px, icon_index);
        icon_id = reach_windows_icon_id_from_hicon(hicon);
    }

    if (icon_id == 0)
    {
        hicon = reach_icon_from_apps_folder_extract_icon(icon_path, request->size_px);
        icon_id = reach_windows_icon_id_from_hicon(hicon);
    }

    HBITMAP bitmap = nullptr;
    if (icon_id == 0)
    {
        bitmap = reach_icon_bitmap_from_shell_item_image_factory(icon_path, request->size_px);
        if (bitmap != nullptr)
        {
            icon_id = reach_windows_icon_id_from_hbitmap(bitmap);
        }
    }

    if (icon_id == 0)
    {
        hicon = reach_icon_from_system_image_list(icon_path, request->size_px);
        icon_id = reach_windows_icon_id_from_hicon(hicon);
    }
    if (icon_id == 0)
    {
        hicon = reach_icon_from_shell_file_info(icon_path, request->size_px);
        icon_id = reach_windows_icon_id_from_hicon(hicon);
    }
    if (icon_id == 0 && !indexed)
    {
        hicon = reach_icon_from_extract_icon(icon_path, request->size_px, icon_index);
        icon_id = reach_windows_icon_id_from_hicon(hicon);
    }
    if (icon_id == 0 && icon_path != requested_path)
    {
        bitmap = reach_icon_bitmap_from_shell_item_image_factory(requested_path, request->size_px);
        icon_id = reach_windows_icon_id_from_hbitmap(bitmap);
    }
    if (icon_id == 0 && icon_path != requested_path)
    {
        hicon = reach_icon_from_shell_file_info(requested_path, request->size_px);
        icon_id = reach_windows_icon_id_from_hicon(hicon);
    }
    if (icon_id == 0)
    {
        return REACH_ERROR;
    }

    if (request->monochrome)
    {
        uint64_t mono_id = reach_icon_make_monochrome(icon_id);
        if (mono_id != 0)
        {
            reach_windows_icon_id_release(icon_id);
            icon_id = mono_id;
        }
    }

    *out_icon = {};
    out_icon->id = icon_id;
    reach_copy_utf16(out_icon->debug_name, 260, reinterpret_cast<const uint16_t *>(icon_path));
    return REACH_OK;
}

static reach_result reach_icon_release(reach_icon_provider *provider, reach_icon_handle icon)
{
    (void)provider;
    reach_windows_icon_id_release(icon.id);
    return REACH_OK;
}

static void reach_icon_destroy(reach_icon_provider *provider)
{
    if (!provider)
        return;
    provider->changed = nullptr;
    if (provider->subscription)
        SHChangeNotifyDeregister(provider->subscription);
    if (provider->listener)
    {
        DeregisterShellHookWindow(provider->listener);
        DestroyWindow(provider->listener);
    }
    delete provider;
}

reach_result reach_windows_create_icon_provider(reach_icon_provider_port *out_port)
{
    REACH_ASSERT(out_port != nullptr);
    if (out_port == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }

    *out_port = {};
    reach_icon_provider *provider = new (std::nothrow) reach_icon_provider();
    if (provider == nullptr)
    {
        return REACH_ERROR;
    }

    out_port->provider = provider;
    out_port->ops.watch = reach_icon_watch;
    out_port->ops.load = reach_icon_load;
    out_port->ops.release = reach_icon_release;
    out_port->ops.destroy = reach_icon_destroy;
    return REACH_OK;
}
