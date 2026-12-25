#include "reach/adapters/windows/system_adapters.h"
#include "application_resolver_internal.h"
#include "callback_gate_win32.h"

#include "reach/ports/media_controls.h"
#include "reach/support/motion.h"

#include "windows_icon_handle_internal.h"

#include <shcore.h>
#include <shlobj.h>
#include <shlwapi.h>
#include <tlhelp32.h>
#include <windows.h>
#include <wincodec.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Media.Control.h>
#include <winrt/Windows.Storage.Streams.h>
#include <winrt/base.h>
#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <cwctype>
#include <math.h>
#include <mutex>
#include <new>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>

struct reach_media_session_entry
{
    winrt::Windows::Media::Control::GlobalSystemMediaTransportControlsSession session = nullptr;
    winrt::Windows::Media::Control::GlobalSystemMediaTransportControlsSessionPlaybackStatus status =
        winrt::Windows::Media::Control::GlobalSystemMediaTransportControlsSessionPlaybackStatus::
            Closed;
    uint64_t last_became_playing_seq = 0;
};

struct reach_media_session_subscription
{
    winrt::Windows::Media::Control::GlobalSystemMediaTransportControlsSession session = nullptr;
    winrt::event_token media_properties_token = {};
    winrt::event_token playback_info_token = {};
    winrt::event_token timeline_token = {};
};

struct reach_media_controls_adapter
{
    std::mutex mutex;
    std::condition_variable cv;
    std::thread watcher_thread;
    uint64_t media_generation;
    uint64_t selection_seq;
    int32_t watcher_started;
    int32_t sessions_synced;
    int32_t stop_requested;
    int32_t resubscribe_requested;
    std::vector<reach_media_session_entry> sessions;
    winrt::Windows::Media::Control::GlobalSystemMediaTransportControlsSession current_session =
        nullptr;
    winrt::Windows::Media::Control::GlobalSystemMediaTransportControlsSession selected_session =
        nullptr;
    std::unordered_map<std::wstring, std::wstring> icon_ref_cache;
    reach_callback_gate<reach_media_controls_change_callback_any_thread> callbacks;
};

static reach_result reach_media_controls_ensure_apartment(void)
{
    try
    {
        winrt::init_apartment(winrt::apartment_type::multi_threaded);
        return REACH_OK;
    }
    catch (winrt::hresult_error const &error)
    {
        return error.code() == RPC_E_CHANGED_MODE ? REACH_OK : REACH_ERROR;
    }
}

static int32_t reach_media_controls_playback_rank(
    winrt::Windows::Media::Control::GlobalSystemMediaTransportControlsSessionPlaybackStatus status)
{
    namespace media = winrt::Windows::Media::Control;
    switch (status)
    {
    case media::GlobalSystemMediaTransportControlsSessionPlaybackStatus::Playing:
        return 3;
    case media::GlobalSystemMediaTransportControlsSessionPlaybackStatus::Paused:
    case media::GlobalSystemMediaTransportControlsSessionPlaybackStatus::Changing:
        return 2;
    case media::GlobalSystemMediaTransportControlsSessionPlaybackStatus::Opened:
    case media::GlobalSystemMediaTransportControlsSessionPlaybackStatus::Stopped:
        return 1;
    case media::GlobalSystemMediaTransportControlsSessionPlaybackStatus::Closed:
    default:
        return 0;
    }
}

static winrt::Windows::Media::Control::GlobalSystemMediaTransportControlsSessionPlaybackStatus
reach_media_controls_read_session_status(
    winrt::Windows::Media::Control::GlobalSystemMediaTransportControlsSession const &session)
{
    namespace media = winrt::Windows::Media::Control;
    if (session == nullptr)
    {
        return media::GlobalSystemMediaTransportControlsSessionPlaybackStatus::Closed;
    }
    try
    {
        auto playback_info = session.GetPlaybackInfo();
        if (playback_info == nullptr)
        {
            return media::GlobalSystemMediaTransportControlsSessionPlaybackStatus::Closed;
        }
        return playback_info.PlaybackStatus();
    }
    catch (winrt::hresult_error const &)
    {
        return media::GlobalSystemMediaTransportControlsSessionPlaybackStatus::Closed;
    }
}

static winrt::Windows::Media::Control::GlobalSystemMediaTransportControlsSession
reach_media_controls_pick_winner_locked(const reach_media_controls_adapter *adapter)
{
    namespace media = winrt::Windows::Media::Control;
    media::GlobalSystemMediaTransportControlsSession best = nullptr;
    int32_t best_rank = 0;
    uint64_t best_seq = 0;
    int32_t best_is_current = 0;

    for (const reach_media_session_entry &entry : adapter->sessions)
    {
        if (entry.session == nullptr)
        {
            continue;
        }
        int32_t rank = reach_media_controls_playback_rank(entry.status);
        if (rank <= 0)
        {
            continue;
        }
        int32_t is_current =
            adapter->current_session != nullptr && entry.session == adapter->current_session ? 1
                                                                                             : 0;
        if (best == nullptr || rank > best_rank ||
            (rank == best_rank && entry.last_became_playing_seq > best_seq) ||
            (rank == best_rank && entry.last_became_playing_seq == best_seq && is_current &&
             !best_is_current))
        {
            best = entry.session;
            best_rank = rank;
            best_seq = entry.last_became_playing_seq;
            best_is_current = is_current;
        }
    }
    return best;
}

static winrt::Windows::Media::Control::GlobalSystemMediaTransportControlsSession
reach_media_controls_resolve_session(reach_media_controls_adapter *adapter)
{
    namespace media = winrt::Windows::Media::Control;
    if (adapter != nullptr)
    {
        std::lock_guard<std::mutex> lock(adapter->mutex);
        if (adapter->selected_session != nullptr)
        {
            return adapter->selected_session;
        }
        if (adapter->watcher_started && adapter->sessions_synced)
        {
            return nullptr;
        }
    }

    media::GlobalSystemMediaTransportControlsSessionManager manager =
        media::GlobalSystemMediaTransportControlsSessionManager::RequestAsync().get();
    media::GlobalSystemMediaTransportControlsSession current = manager.GetCurrentSession();
    auto sessions = manager.GetSessions();
    media::GlobalSystemMediaTransportControlsSession best = nullptr;
    int32_t best_rank = 0;
    int32_t best_is_current = 0;
    for (media::GlobalSystemMediaTransportControlsSession const &session : sessions)
    {
        if (session == nullptr)
        {
            continue;
        }
        int32_t rank =
            reach_media_controls_playback_rank(reach_media_controls_read_session_status(session));
        if (rank <= 0)
        {
            continue;
        }
        int32_t is_current = current != nullptr && session == current ? 1 : 0;
        if (best == nullptr || rank > best_rank ||
            (rank == best_rank && is_current && !best_is_current))
        {
            best = session;
            best_rank = rank;
            best_is_current = is_current;
        }
    }
    return best != nullptr ? best : current;
}

static reach_result reach_media_controls_with_selected_session(
    reach_media_controls_adapter *adapter,
    bool (*execute)(
        winrt::Windows::Media::Control::GlobalSystemMediaTransportControlsSession const &session))
{
    REACH_ASSERT(adapter != nullptr);
    REACH_ASSERT(execute != nullptr);
    if (adapter == nullptr || execute == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }
    if (reach_media_controls_ensure_apartment() != REACH_OK)
    {
        return REACH_ERROR;
    }

    try
    {
        namespace media = winrt::Windows::Media::Control;
        media::GlobalSystemMediaTransportControlsSession session =
            reach_media_controls_resolve_session(adapter);
        if (session == nullptr)
        {
            return REACH_ERROR;
        }
        return execute(session) ? REACH_OK : REACH_ERROR;
    }
    catch (winrt::hresult_error const &)
    {
        return REACH_ERROR;
    }
}

static reach_result reach_media_controls_with_selected_session_on_worker(
    reach_media_controls_adapter *adapter,
    bool (*execute)(
        winrt::Windows::Media::Control::GlobalSystemMediaTransportControlsSession const &session))
{
    REACH_ASSERT(adapter != nullptr);
    REACH_ASSERT(execute != nullptr);
    if (adapter == nullptr || execute == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }

    reach_result result = REACH_ERROR;
    try
    {
        std::thread worker(
            [adapter, execute, &result]()
            {
                result = reach_media_controls_with_selected_session(adapter, execute);
                winrt::uninit_apartment();
            });
        worker.join();
    }
    catch (...)
    {
        return REACH_ERROR;
    }

    return result;
}

static int32_t reach_media_controls_file_exists(const wchar_t *path)
{
    if (path == nullptr || path[0] == 0)
    {
        return 0;
    }
    DWORD attrs = GetFileAttributesW(path);
    return attrs != INVALID_FILE_ATTRIBUTES && (attrs & FILE_ATTRIBUTE_DIRECTORY) == 0 ? 1 : 0;
}

static std::wstring reach_media_controls_lower_key(const wchar_t *text)
{
    std::wstring result(text != nullptr ? text : L"");
    std::transform(result.begin(), result.end(), result.begin(),
                   [](wchar_t ch) { return (wchar_t)towlower(ch); });
    return result;
}

static int32_t reach_media_controls_try_apps_folder(const wchar_t *aumid, wchar_t *out_ref,
                                                    size_t out_capacity)
{
    wchar_t shell_ref[REACH_APPLICATION_TEXT_CAPACITY] = {};
    if (_wcsnicmp(aumid, L"shell:AppsFolder\\", 17) == 0)
    {
        wcsncpy_s(shell_ref, REACH_APPLICATION_TEXT_CAPACITY, aumid, _TRUNCATE);
    }
    else if (swprintf_s(shell_ref, REACH_APPLICATION_TEXT_CAPACITY, L"shell:AppsFolder\\%ls",
                        aumid) <= 0)
    {
        return 0;
    }

    IShellItem *item = nullptr;
    if (FAILED(SHCreateItemFromParsingName(shell_ref, nullptr, IID_PPV_ARGS(&item))) ||
        item == nullptr)
    {
        return 0;
    }
    item->Release();
    wcsncpy_s(out_ref, out_capacity, shell_ref, _TRUNCATE);
    return 1;
}

static int32_t reach_media_controls_try_enriched_aumid(const wchar_t *aumid, wchar_t *out_ref,
                                                       size_t out_capacity)
{
    reach_application app = {};
    reach_copy_utf16(app.identity.app_user_model_id, REACH_APPLICATION_TEXT_CAPACITY,
                     reinterpret_cast<const uint16_t *>(aumid));
    if (reach_windows_enrich_application(&app) != REACH_OK || app.launch.path[0] == 0)
    {
        return 0;
    }
    const wchar_t *resolved = reinterpret_cast<const wchar_t *>(app.launch.path);
    if (!reach_media_controls_file_exists(resolved))
    {
        return 0;
    }
    wcsncpy_s(out_ref, out_capacity, resolved, _TRUNCATE);
    return 1;
}

static int32_t reach_media_controls_try_known_folder_path(const wchar_t *aumid, wchar_t *out_ref,
                                                          size_t out_capacity)
{
    if (aumid[0] != L'{')
    {
        return 0;
    }
    const wchar_t *close = wcschr(aumid, L'}');
    if (close == nullptr || close[1] != L'\\' || close[2] == 0)
    {
        return 0;
    }
    size_t guid_length = (size_t)(close - aumid + 1);
    if (guid_length >= 64)
    {
        return 0;
    }
    wchar_t guid_text[64] = {};
    wmemcpy(guid_text, aumid, guid_length);
    guid_text[guid_length] = 0;

    KNOWNFOLDERID folder_id = {};
    if (FAILED(CLSIDFromString(guid_text, &folder_id)))
    {
        return 0;
    }

    PWSTR folder_path = nullptr;
    if (FAILED(SHGetKnownFolderPath(folder_id, KF_FLAG_DEFAULT, nullptr, &folder_path)) ||
        folder_path == nullptr)
    {
        return 0;
    }

    size_t base_length = wcslen(folder_path);
    int32_t has_trailing_slash = base_length > 0 && (folder_path[base_length - 1] == L'\\' ||
                                                     folder_path[base_length - 1] == L'/');
    wchar_t joined[REACH_APPLICATION_TEXT_CAPACITY] = {};
    int written = has_trailing_slash ? swprintf_s(joined, REACH_APPLICATION_TEXT_CAPACITY,
                                                  L"%ls%ls", folder_path, close + 2)
                                     : swprintf_s(joined, REACH_APPLICATION_TEXT_CAPACITY,
                                                  L"%ls\\%ls", folder_path, close + 2);
    CoTaskMemFree(folder_path);
    if (written <= 0 || !reach_media_controls_file_exists(joined))
    {
        return 0;
    }
    wcsncpy_s(out_ref, out_capacity, joined, _TRUNCATE);
    return 1;
}

static int32_t reach_media_controls_try_running_process_exe(const wchar_t *exe_name,
                                                            wchar_t *out_ref, size_t out_capacity)
{
    HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snapshot == INVALID_HANDLE_VALUE)
    {
        return 0;
    }

    int32_t found = 0;
    PROCESSENTRY32W entry = {};
    entry.dwSize = sizeof(entry);
    if (Process32FirstW(snapshot, &entry))
    {
        do
        {
            if (_wcsicmp(entry.szExeFile, exe_name) != 0)
            {
                continue;
            }
            HANDLE process =
                OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, entry.th32ProcessID);
            if (process == nullptr)
            {
                continue;
            }
            wchar_t path[REACH_APPLICATION_TEXT_CAPACITY] = {};
            DWORD count = REACH_APPLICATION_TEXT_CAPACITY;
            int32_t ok = QueryFullProcessImageNameW(process, 0, path, &count) != 0;
            CloseHandle(process);
            if (ok && reach_media_controls_file_exists(path))
            {
                wcsncpy_s(out_ref, out_capacity, path, _TRUNCATE);
                found = 1;
                break;
            }
        } while (Process32NextW(snapshot, &entry));
    }

    CloseHandle(snapshot);
    return found;
}

static int32_t reach_media_controls_try_app_paths_root(HKEY root, const wchar_t *exe_name,
                                                       wchar_t *out_ref, size_t out_capacity)
{
    wchar_t subkey[REACH_APPLICATION_TEXT_CAPACITY + 80] = {};
    if (swprintf_s(subkey, _countof(subkey),
                   L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\App Paths\\%ls", exe_name) <= 0)
    {
        return 0;
    }

    HKEY key = nullptr;
    if (RegOpenKeyExW(root, subkey, 0, KEY_QUERY_VALUE, &key) != ERROR_SUCCESS)
    {
        return 0;
    }

    DWORD type = 0;
    DWORD bytes = 0;
    LONG query = RegQueryValueExW(key, nullptr, nullptr, &type, nullptr, &bytes);
    if (query != ERROR_SUCCESS || (type != REG_SZ && type != REG_EXPAND_SZ) ||
        bytes < sizeof(wchar_t))
    {
        RegCloseKey(key);
        return 0;
    }

    std::vector<wchar_t> raw(bytes / sizeof(wchar_t) + 1);
    query = RegQueryValueExW(key, nullptr, nullptr, &type, reinterpret_cast<BYTE *>(raw.data()),
                             &bytes);
    RegCloseKey(key);
    if (query != ERROR_SUCCESS)
    {
        return 0;
    }
    raw.back() = 0;

    std::wstring value(raw.data());
    if (type == REG_EXPAND_SZ)
    {
        DWORD required = ExpandEnvironmentStringsW(value.c_str(), nullptr, 0);
        if (required > 0)
        {
            std::vector<wchar_t> expanded(required);
            if (ExpandEnvironmentStringsW(value.c_str(), expanded.data(), required) > 0)
            {
                value.assign(expanded.data());
            }
        }
    }

    size_t start = value.find_first_not_of(L" \t\"");
    if (start == std::wstring::npos)
    {
        return 0;
    }
    size_t end = value.find_last_not_of(L" \t\"");
    std::wstring trimmed = value.substr(start, end - start + 1);
    if (!reach_media_controls_file_exists(trimmed.c_str()))
    {
        return 0;
    }
    wcsncpy_s(out_ref, out_capacity, trimmed.c_str(), _TRUNCATE);
    return 1;
}

static void reach_media_controls_resolve_icon_ref(reach_media_controls_adapter *adapter,
                                                  const uint16_t *aumid_utf16, uint16_t *out_ref,
                                                  size_t out_capacity)
{
    if (out_ref == nullptr || out_capacity == 0)
    {
        return;
    }
    out_ref[0] = 0;
    if (aumid_utf16 == nullptr || aumid_utf16[0] == 0)
    {
        return;
    }

    const wchar_t *aumid = reinterpret_cast<const wchar_t *>(aumid_utf16);
    std::wstring cache_key = reach_media_controls_lower_key(aumid);
    if (adapter != nullptr)
    {
        std::lock_guard<std::mutex> lock(adapter->mutex);
        auto found = adapter->icon_ref_cache.find(cache_key);
        if (found != adapter->icon_ref_cache.end())
        {
            reach_copy_utf16(out_ref, out_capacity,
                             reinterpret_cast<const uint16_t *>(found->second.c_str()));
            return;
        }
    }

    wchar_t resolved[REACH_APPLICATION_TEXT_CAPACITY] = {};
    int32_t ok =
        reach_media_controls_try_apps_folder(aumid, resolved, REACH_APPLICATION_TEXT_CAPACITY);
    if (!ok)
    {
        ok = reach_media_controls_try_enriched_aumid(aumid, resolved,
                                                     REACH_APPLICATION_TEXT_CAPACITY);
    }
    if (!ok && reach_media_controls_file_exists(aumid))
    {
        wcsncpy_s(resolved, REACH_APPLICATION_TEXT_CAPACITY, aumid, _TRUNCATE);
        ok = 1;
    }
    if (!ok)
    {
        ok = reach_media_controls_try_known_folder_path(aumid, resolved,
                                                        REACH_APPLICATION_TEXT_CAPACITY);
    }
    if (!ok && wcschr(aumid, L'\\') == nullptr && wcschr(aumid, L'/') == nullptr)
    {
        const wchar_t *ext = PathFindExtensionW(aumid);
        if (ext != nullptr && _wcsicmp(ext, L".exe") == 0)
        {
            ok = reach_media_controls_try_running_process_exe(aumid, resolved,
                                                              REACH_APPLICATION_TEXT_CAPACITY);
            if (!ok)
            {
                ok = reach_media_controls_try_app_paths_root(HKEY_CURRENT_USER, aumid, resolved,
                                                             REACH_APPLICATION_TEXT_CAPACITY) ||
                     reach_media_controls_try_app_paths_root(HKEY_LOCAL_MACHINE, aumid, resolved,
                                                             REACH_APPLICATION_TEXT_CAPACITY);
            }
        }
    }

    if (ok && resolved[0] != 0)
    {
        if (adapter != nullptr)
        {
            std::lock_guard<std::mutex> lock(adapter->mutex);
            adapter->icon_ref_cache[std::move(cache_key)] = resolved;
        }
        reach_copy_utf16(out_ref, out_capacity, reinterpret_cast<const uint16_t *>(resolved));
    }
}

static uint64_t reach_media_controls_generation(reach_media_controls_adapter *adapter)
{
    if (adapter == nullptr)
    {
        return 0;
    }
    std::lock_guard<std::mutex> lock(adapter->mutex);
    return adapter->media_generation;
}

static void reach_media_controls_copy_hstring(uint16_t *dst, size_t dst_count,
                                              winrt::hstring const &src)
{
    if (dst == nullptr || dst_count == 0)
    {
        return;
    }

    wchar_t const *text = src.c_str();
    size_t index = 0;
    while (index + 1 < dst_count && text != nullptr && text[index] != 0)
    {
        dst[index] = static_cast<uint16_t>(text[index]);
        ++index;
    }
    dst[index] = 0;
}

static reach_media_playback_state reach_media_controls_playback_state_from_winrt(
    winrt::Windows::Media::Control::GlobalSystemMediaTransportControlsSessionPlaybackStatus status)
{
    namespace media = winrt::Windows::Media::Control;
    switch (status)
    {
    case media::GlobalSystemMediaTransportControlsSessionPlaybackStatus::Playing:
        return REACH_MEDIA_PLAYBACK_PLAYING;
    case media::GlobalSystemMediaTransportControlsSessionPlaybackStatus::Paused:
        return REACH_MEDIA_PLAYBACK_PAUSED;
    case media::GlobalSystemMediaTransportControlsSessionPlaybackStatus::Stopped:
        return REACH_MEDIA_PLAYBACK_STOPPED;
    default:
        return REACH_MEDIA_PLAYBACK_UNKNOWN;
    }
}

static void reach_media_controls_notify_changed(reach_media_controls_adapter *adapter)
{
    if (adapter != nullptr)
    {
        reach_callback_gate_call(adapter->callbacks);
    }
}

static void reach_media_controls_advance_generation_locked(reach_media_controls_adapter *adapter)
{
    ++adapter->media_generation;
    if (adapter->media_generation == 0)
    {
        adapter->media_generation = 1;
    }
}

static reach_color reach_media_controls_cover_accent_from_pixels(const std::vector<BYTE> &pixels,
                                                                 UINT width, UINT height)
{
    reach_color accent = {};
    size_t pixel_count = (size_t)width * (size_t)height;
    if (pixels.empty() || pixel_count == 0)
    {
        return accent;
    }

    size_t step = pixel_count / 4096;
    if (step < 1)
    {
        step = 1;
    }

    double red_sum = 0.0;
    double green_sum = 0.0;
    double blue_sum = 0.0;
    double weight_sum = 0.0;

    for (size_t pixel_index = 0; pixel_index < pixel_count; pixel_index += step)
    {
        size_t byte_index = pixel_index * 4;
        double alpha = (double)pixels[byte_index + 3] / 255.0;
        if (alpha < 0.12)
        {
            continue;
        }

        double blue = (double)pixels[byte_index] / 255.0;
        double green = (double)pixels[byte_index + 1] / 255.0;
        double red = (double)pixels[byte_index + 2] / 255.0;
        if (alpha > 0.0)
        {
            red = fmin(1.0, red / alpha);
            green = fmin(1.0, green / alpha);
            blue = fmin(1.0, blue / alpha);
        }

        double max_channel = fmax(red, fmax(green, blue));
        double min_channel = fmin(red, fmin(green, blue));
        double saturation = max_channel - min_channel;
        double weight = alpha * (0.65 + saturation);
        red_sum += red * weight;
        green_sum += green * weight;
        blue_sum += blue * weight;
        weight_sum += weight;
    }

    if (weight_sum <= 0.0)
    {
        return accent;
    }

    double red = red_sum / weight_sum;
    double green = green_sum / weight_sum;
    double blue = blue_sum / weight_sum;
    double luma = red * 0.2126 + green * 0.7152 + blue * 0.0722;
    if (luma < 0.32)
    {
        double lift = 0.32 - luma;
        red = fmin(1.0, red + lift);
        green = fmin(1.0, green + lift);
        blue = fmin(1.0, blue + lift);
    }
    else if (luma > 0.72)
    {
        double scale = 0.72 / luma;
        red *= scale;
        green *= scale;
        blue *= scale;
    }

    accent.r = (float)red;
    accent.g = (float)green;
    accent.b = (float)blue;
    accent.a = 0.92f;
    return accent;
}

static void reach_media_controls_trim_side_bars(std::vector<BYTE> *pixels, UINT *width, UINT height)
{
    constexpr int32_t tolerance = 12;
    const UINT full_width = *width;
    if (full_width <= height)
    {
        return;
    }
    const UINT side = (full_width - height) / 2;
    const UINT blended_edge = std::max(3u, height / 20);
    if (side <= blended_edge * 2)
    {
        return;
    }

    const UINT flat = side - blended_edge;
    const BYTE *bar = pixels->data();
    for (UINT y = 0; y < height; ++y)
    {
        const BYTE *row = pixels->data() + (size_t)y * full_width * 4;
        for (UINT x = 0; x < flat; ++x)
        {
            const BYTE *left = row + (size_t)x * 4;
            const BYTE *right = row + (size_t)(full_width - 1 - x) * 4;
            for (int32_t channel = 0; channel < 4; ++channel)
            {
                if (abs((int32_t)left[channel] - (int32_t)bar[channel]) > tolerance ||
                    abs((int32_t)right[channel] - (int32_t)bar[channel]) > tolerance)
                {
                    return;
                }
            }
        }
    }

    std::vector<BYTE> square((size_t)height * height * 4);
    for (UINT y = 0; y < height; ++y)
    {
        memcpy(square.data() + (size_t)y * height * 4,
               pixels->data() + ((size_t)y * full_width + side) * 4, (size_t)height * 4);
    }
    *pixels = std::move(square);
    *width = height;
}

static HBITMAP reach_media_controls_hbitmap_from_stream(IStream *stream, reach_color *out_accent)
{
    if (stream == nullptr)
    {
        return nullptr;
    }
    if (out_accent != nullptr)
    {
        *out_accent = {};
    }

    winrt::com_ptr<IWICImagingFactory> factory;
    HRESULT hr = CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
                                  IID_PPV_ARGS(factory.put()));
    if (FAILED(hr))
    {
        return nullptr;
    }

    winrt::com_ptr<IWICBitmapDecoder> decoder;
    hr = factory->CreateDecoderFromStream(stream, nullptr, WICDecodeMetadataCacheOnLoad,
                                          decoder.put());
    if (FAILED(hr))
    {
        return nullptr;
    }

    winrt::com_ptr<IWICBitmapFrameDecode> frame;
    hr = decoder->GetFrame(0, frame.put());
    if (FAILED(hr))
    {
        return nullptr;
    }

    UINT width = 0;
    UINT height = 0;
    hr = frame->GetSize(&width, &height);
    if (FAILED(hr) || width == 0 || height == 0 || width > 1024 || height > 1024)
    {
        return nullptr;
    }

    winrt::com_ptr<IWICFormatConverter> converter;
    hr = factory->CreateFormatConverter(converter.put());
    if (FAILED(hr))
    {
        return nullptr;
    }

    hr = converter->Initialize(frame.get(), GUID_WICPixelFormat32bppPBGRA, WICBitmapDitherTypeNone,
                               nullptr, 0.0, WICBitmapPaletteTypeMedianCut);
    if (FAILED(hr))
    {
        return nullptr;
    }

    std::vector<BYTE> pixels(width * height * 4);
    hr = converter->CopyPixels(nullptr, width * 4, static_cast<UINT>(pixels.size()), pixels.data());
    if (FAILED(hr))
    {
        return nullptr;
    }
    reach_media_controls_trim_side_bars(&pixels, &width, height);
    if (out_accent != nullptr)
    {
        *out_accent = reach_media_controls_cover_accent_from_pixels(pixels, width, height);
    }

    BITMAPINFO info = {};
    info.bmiHeader.biSize = sizeof(info.bmiHeader);
    info.bmiHeader.biWidth = static_cast<LONG>(width);
    info.bmiHeader.biHeight = -static_cast<LONG>(height);
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 32;
    info.bmiHeader.biCompression = BI_RGB;

    void *bits = nullptr;
    HBITMAP bitmap = CreateDIBSection(nullptr, &info, DIB_RGB_COLORS, &bits, nullptr, 0);
    if (bitmap == nullptr || bits == nullptr)
    {
        return nullptr;
    }

    memcpy(bits, pixels.data(), pixels.size());
    return bitmap;
}

static uint64_t reach_media_controls_cover_icon_from_thumbnail(
    winrt::Windows::Storage::Streams::IRandomAccessStreamReference const &thumbnail,
    reach_color *out_accent, SIZE *out_size)
{
    if (thumbnail == nullptr)
    {
        return 0;
    }

    try
    {
        winrt::Windows::Storage::Streams::IRandomAccessStreamWithContentType stream =
            thumbnail.OpenReadAsync().get();
        if (stream == nullptr)
        {
            return 0;
        }

        winrt::com_ptr<IStream> com_stream;
        HRESULT hr = CreateStreamOverRandomAccessStream(stream.as<IUnknown>().get(),
                                                        IID_PPV_ARGS(com_stream.put()));
        if (FAILED(hr))
        {
            return 0;
        }

        HBITMAP bitmap = reach_media_controls_hbitmap_from_stream(com_stream.get(), out_accent);
        BITMAP info = {};
        if (bitmap != nullptr && GetObjectW(bitmap, sizeof(info), &info) != 0)
        {
            *out_size = {info.bmWidth, info.bmHeight};
        }
        return bitmap != nullptr ? reach_windows_icon_id_from_hbitmap(bitmap) : 0;
    }
    catch (winrt::hresult_error const &)
    {
        return 0;
    }
}

static reach_media_timeline reach_media_controls_read_timeline(
    winrt::Windows::Media::Control::GlobalSystemMediaTransportControlsSession const &session,
    winrt::Windows::Foundation::IReference<double> const &rate)
{
    typedef std::chrono::duration<double> seconds;
    constexpr double longest_track_seconds = 24.0 * 60.0 * 60.0;
    reach_media_timeline result = {};
    auto timeline = session.GetTimelineProperties();
    if (timeline == nullptr || timeline.LastUpdatedTime().time_since_epoch().count() <= 0)
    {
        return result;
    }
    const double duration = seconds(timeline.EndTime() - timeline.StartTime()).count();
    if (duration <= 0.0 || duration > longest_track_seconds)
    {
        return result;
    }
    const double age = seconds(winrt::clock::now() - timeline.LastUpdatedTime()).count();
    result.duration_seconds = duration;
    result.position_seconds =
        std::clamp(seconds(timeline.Position() - timeline.StartTime()).count(), 0.0, duration);
    result.sampled_seconds = reach_motion_now_seconds() - std::max(0.0, age);
    result.rate = rate != nullptr && rate.Value() > 0.0 ? rate.Value() : 1.0;
    return result;
}

static reach_result reach_media_controls_read_state(reach_media_controls_adapter *adapter,
                                                    reach_media_controls_state *out_state)
{
    REACH_ASSERT(adapter != nullptr);
    REACH_ASSERT(out_state != nullptr);
    if (adapter == nullptr || out_state == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }
    if (reach_media_controls_ensure_apartment() != REACH_OK)
    {
        return REACH_ERROR;
    }

    try
    {
        uint64_t generation = reach_media_controls_generation(adapter);
        namespace media = winrt::Windows::Media::Control;
        media::GlobalSystemMediaTransportControlsSession session =
            reach_media_controls_resolve_session(adapter);
        if (session == nullptr)
        {
            *out_state = {};
            out_state->media_generation = generation;
            return REACH_OK;
        }

        media::GlobalSystemMediaTransportControlsSessionMediaProperties properties =
            session.TryGetMediaPropertiesAsync().get();
        if (properties == nullptr)
        {
            return REACH_ERROR;
        }
        reach_media_controls_state state = {};
        reach_media_controls_copy_hstring(state.title, 260, properties.Title());
        reach_media_controls_copy_hstring(state.artist, 260, properties.Artist());
        reach_media_controls_copy_hstring(state.album, 260, properties.AlbumTitle());
        reach_media_controls_copy_hstring(state.source_app_user_model_id,
                                          REACH_APPLICATION_TEXT_CAPACITY,
                                          session.SourceAppUserModelId());
        reach_media_controls_resolve_icon_ref(adapter, state.source_app_user_model_id,
                                              state.icon_ref, REACH_APPLICATION_TEXT_CAPACITY);
        auto playback_info = session.GetPlaybackInfo();
        if (playback_info == nullptr)
        {
            return REACH_ERROR;
        }
        auto controls = playback_info.Controls();

        state.playback =
            reach_media_controls_playback_state_from_winrt(playback_info.PlaybackStatus());
        if (controls != nullptr)
        {
            state.previous_enabled = controls.IsPreviousEnabled() ? 1 : 0;
            state.play_pause_enabled = controls.IsPlayPauseToggleEnabled() ? 1 : 0;
            state.next_enabled = controls.IsNextEnabled() ? 1 : 0;
        }
        state.timeline = reach_media_controls_read_timeline(session, playback_info.PlaybackRate());
        state.has_media = 1;
        state.media_generation = generation;
        if (reach_media_controls_generation(adapter) != generation)
        {
            return REACH_ERROR;
        }

        *out_state = state;
        return REACH_OK;
    }
    catch (winrt::hresult_error const &)
    {
        return REACH_ERROR;
    }
}

static reach_result reach_media_controls_read_cover(reach_media_controls_adapter *adapter,
                                                    uint64_t media_generation,
                                                    reach_media_cover *out_cover)
{
    REACH_ASSERT(adapter != nullptr);
    REACH_ASSERT(out_cover != nullptr);
    if (adapter == nullptr || out_cover == nullptr || media_generation == 0)
    {
        return REACH_INVALID_ARGUMENT;
    }
    *out_cover = {};
    out_cover->media_generation = media_generation;
    if (reach_media_controls_generation(adapter) != media_generation)
    {
        return REACH_OK;
    }
    if (reach_media_controls_ensure_apartment() != REACH_OK)
    {
        out_cover->current = 1;
        return REACH_ERROR;
    }

    try
    {
        namespace media = winrt::Windows::Media::Control;
        media::GlobalSystemMediaTransportControlsSession session =
            reach_media_controls_resolve_session(adapter);
        if (session == nullptr)
        {
            out_cover->current =
                reach_media_controls_generation(adapter) == media_generation ? 1 : 0;
            return REACH_OK;
        }

        media::GlobalSystemMediaTransportControlsSessionMediaProperties properties =
            session.TryGetMediaPropertiesAsync().get();
        if (reach_media_controls_generation(adapter) != media_generation)
        {
            return REACH_OK;
        }
        if (properties == nullptr)
        {
            out_cover->current = 1;
            return REACH_ERROR;
        }

        reach_color accent = {};
        SIZE size = {};
        uint64_t cover_icon_id =
            reach_media_controls_cover_icon_from_thumbnail(properties.Thumbnail(), &accent, &size);
        if (reach_media_controls_generation(adapter) != media_generation)
        {
            if (cover_icon_id != 0)
            {
                reach_windows_icon_id_release(cover_icon_id);
            }
            return REACH_OK;
        }

        out_cover->cover_icon_id = cover_icon_id;
        out_cover->cover_width = size.cx;
        out_cover->cover_height = size.cy;
        out_cover->cover_accent = accent;
        out_cover->current = 1;
        return REACH_OK;
    }
    catch (winrt::hresult_error const &)
    {
        out_cover->current = reach_media_controls_generation(adapter) == media_generation ? 1 : 0;
        return REACH_ERROR;
    }
}

static reach_result reach_media_controls_get_state_on_worker(reach_media_controls_adapter *adapter,
                                                             reach_media_controls_state *out_state)
{
    REACH_ASSERT(adapter != nullptr);
    REACH_ASSERT(out_state != nullptr);
    if (adapter == nullptr || out_state == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }

    reach_result result = REACH_ERROR;
    try
    {
        std::thread worker(
            [adapter, out_state, &result]()
            {
                result = reach_media_controls_read_state(adapter, out_state);
                winrt::uninit_apartment();
            });
        worker.join();
    }
    catch (...)
    {
        return REACH_ERROR;
    }

    return result;
}

static reach_result reach_media_controls_get_cover_on_worker(reach_media_controls_adapter *adapter,
                                                             uint64_t media_generation,
                                                             reach_media_cover *out_cover)
{
    REACH_ASSERT(adapter != nullptr);
    REACH_ASSERT(out_cover != nullptr);
    if (adapter == nullptr || out_cover == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }
    *out_cover = {};
    out_cover->media_generation = media_generation;

    reach_result result = REACH_ERROR;
    try
    {
        std::thread worker(
            [adapter, media_generation, out_cover, &result]()
            {
                result = reach_media_controls_read_cover(adapter, media_generation, out_cover);
                winrt::uninit_apartment();
            });
        worker.join();
    }
    catch (...)
    {
        out_cover->current = reach_media_controls_generation(adapter) == media_generation ? 1 : 0;
        return REACH_ERROR;
    }

    return result;
}

static void reach_media_controls_request_resubscribe(reach_media_controls_adapter *adapter)
{
    if (adapter == nullptr)
    {
        return;
    }

    {
        std::lock_guard<std::mutex> lock(adapter->mutex);
        adapter->resubscribe_requested = 1;
    }
    adapter->cv.notify_one();
}

static void reach_media_controls_on_media_properties_changed(
    reach_media_controls_adapter *adapter,
    winrt::Windows::Media::Control::GlobalSystemMediaTransportControlsSession const &sender)
{
    if (adapter == nullptr || sender == nullptr)
    {
        return;
    }

    int32_t should_notify = 0;
    {
        std::lock_guard<std::mutex> lock(adapter->mutex);
        if (adapter->stop_requested)
        {
            return;
        }
        if (adapter->selected_session != nullptr && sender == adapter->selected_session)
        {
            reach_media_controls_advance_generation_locked(adapter);
            should_notify = 1;
        }
    }
    if (should_notify)
    {
        reach_media_controls_notify_changed(adapter);
    }
}

static void reach_media_controls_on_timeline_changed(
    reach_media_controls_adapter *adapter,
    winrt::Windows::Media::Control::GlobalSystemMediaTransportControlsSession const &sender)
{
    if (adapter == nullptr || sender == nullptr)
    {
        return;
    }

    {
        std::lock_guard<std::mutex> lock(adapter->mutex);
        if (adapter->stop_requested || sender != adapter->selected_session)
        {
            return;
        }
    }
    reach_media_controls_notify_changed(adapter);
}

static void reach_media_controls_on_playback_info_changed(
    reach_media_controls_adapter *adapter,
    winrt::Windows::Media::Control::GlobalSystemMediaTransportControlsSession const &sender)
{
    if (adapter == nullptr || sender == nullptr)
    {
        return;
    }

    namespace media = winrt::Windows::Media::Control;
    auto status = reach_media_controls_read_session_status(sender);
    int32_t should_notify = 0;
    {
        std::lock_guard<std::mutex> lock(adapter->mutex);
        if (adapter->stop_requested)
        {
            return;
        }
        for (reach_media_session_entry &entry : adapter->sessions)
        {
            if (entry.session == sender)
            {
                if (entry.status !=
                        media::GlobalSystemMediaTransportControlsSessionPlaybackStatus::Playing &&
                    status ==
                        media::GlobalSystemMediaTransportControlsSessionPlaybackStatus::Playing)
                {
                    ++adapter->selection_seq;
                    entry.last_became_playing_seq = adapter->selection_seq;
                }
                entry.status = status;
                break;
            }
        }
        media::GlobalSystemMediaTransportControlsSession next_selected =
            reach_media_controls_pick_winner_locked(adapter);
        int32_t selection_changed = next_selected != adapter->selected_session ? 1 : 0;
        if (selection_changed)
        {
            adapter->selected_session = next_selected;
            reach_media_controls_advance_generation_locked(adapter);
        }
        should_notify = selection_changed || (adapter->selected_session != nullptr &&
                                              sender == adapter->selected_session);
    }
    if (should_notify)
    {
        reach_media_controls_notify_changed(adapter);
    }
}

static void reach_media_controls_on_current_session_changed(
    reach_media_controls_adapter *adapter,
    winrt::Windows::Media::Control::GlobalSystemMediaTransportControlsSessionManager const &manager)
{
    if (adapter == nullptr || manager == nullptr)
    {
        return;
    }

    namespace media = winrt::Windows::Media::Control;
    media::GlobalSystemMediaTransportControlsSession current = nullptr;
    try
    {
        current = manager.GetCurrentSession();
    }
    catch (winrt::hresult_error const &)
    {
        return;
    }

    int32_t should_notify = 0;
    {
        std::lock_guard<std::mutex> lock(adapter->mutex);
        if (adapter->stop_requested)
        {
            return;
        }
        adapter->current_session = current;
        media::GlobalSystemMediaTransportControlsSession next_selected =
            reach_media_controls_pick_winner_locked(adapter);
        if (next_selected != adapter->selected_session)
        {
            adapter->selected_session = next_selected;
            reach_media_controls_advance_generation_locked(adapter);
            should_notify = 1;
        }
    }
    if (should_notify)
    {
        reach_media_controls_notify_changed(adapter);
    }
}

static void
reach_media_controls_unsubscribe_all(std::vector<reach_media_session_subscription> *subscriptions)
{
    if (subscriptions == nullptr)
    {
        return;
    }
    for (reach_media_session_subscription &sub : *subscriptions)
    {
        if (sub.session == nullptr)
        {
            continue;
        }
        try
        {
            sub.session.MediaPropertiesChanged(sub.media_properties_token);
            sub.session.PlaybackInfoChanged(sub.playback_info_token);
            sub.session.TimelinePropertiesChanged(sub.timeline_token);
        }
        catch (winrt::hresult_error const &)
        {
        }
    }
    subscriptions->clear();
}

static void reach_media_controls_sync_sessions(
    reach_media_controls_adapter *adapter,
    winrt::Windows::Media::Control::GlobalSystemMediaTransportControlsSessionManager const &manager,
    std::vector<reach_media_session_subscription> *subscriptions, int32_t initial_sync)
{
    namespace media = winrt::Windows::Media::Control;
    if (adapter == nullptr || manager == nullptr || subscriptions == nullptr)
    {
        return;
    }

    struct snapshot_item
    {
        media::GlobalSystemMediaTransportControlsSession session = nullptr;
        media::GlobalSystemMediaTransportControlsSessionPlaybackStatus status =
            media::GlobalSystemMediaTransportControlsSessionPlaybackStatus::Closed;
    };

    std::vector<snapshot_item> snapshot;
    media::GlobalSystemMediaTransportControlsSession current = nullptr;
    try
    {
        current = manager.GetCurrentSession();
        auto raw_sessions = manager.GetSessions();
        snapshot.reserve(raw_sessions.Size());
        for (media::GlobalSystemMediaTransportControlsSession const &session : raw_sessions)
        {
            if (session == nullptr)
            {
                continue;
            }
            snapshot.push_back({session, reach_media_controls_read_session_status(session)});
        }
    }
    catch (winrt::hresult_error const &)
    {
        return;
    }

    for (size_t index = subscriptions->size(); index > 0; --index)
    {
        reach_media_session_subscription &sub = (*subscriptions)[index - 1];
        int32_t still_present = 0;
        for (const snapshot_item &item : snapshot)
        {
            if (item.session == sub.session)
            {
                still_present = 1;
                break;
            }
        }
        if (!still_present)
        {
            try
            {
                sub.session.MediaPropertiesChanged(sub.media_properties_token);
                sub.session.PlaybackInfoChanged(sub.playback_info_token);
                sub.session.TimelinePropertiesChanged(sub.timeline_token);
            }
            catch (winrt::hresult_error const &)
            {
            }
            subscriptions->erase(subscriptions->begin() + (ptrdiff_t)(index - 1));
        }
    }

    std::vector<snapshot_item> newly_added;
    for (const snapshot_item &item : snapshot)
    {
        int32_t subscribed = 0;
        for (const reach_media_session_subscription &sub : *subscriptions)
        {
            if (sub.session == item.session)
            {
                subscribed = 1;
                break;
            }
        }
        if (!subscribed)
        {
            newly_added.push_back(item);
        }
    }

    int32_t selection_changed = 0;
    {
        std::lock_guard<std::mutex> lock(adapter->mutex);
        std::vector<reach_media_session_entry> next_entries;
        next_entries.reserve(snapshot.size());
        for (const snapshot_item &item : snapshot)
        {
            uint64_t seq = 0;
            int32_t existed = 0;
            media::GlobalSystemMediaTransportControlsSessionPlaybackStatus prev_status =
                media::GlobalSystemMediaTransportControlsSessionPlaybackStatus::Closed;
            for (const reach_media_session_entry &existing : adapter->sessions)
            {
                if (existing.session == item.session)
                {
                    seq = existing.last_became_playing_seq;
                    prev_status = existing.status;
                    existed = 1;
                    break;
                }
            }
            if (item.status ==
                    media::GlobalSystemMediaTransportControlsSessionPlaybackStatus::Playing &&
                ((!existed && !initial_sync) ||
                 (existed &&
                  prev_status !=
                      media::GlobalSystemMediaTransportControlsSessionPlaybackStatus::Playing)))
            {
                ++adapter->selection_seq;
                seq = adapter->selection_seq;
            }
            next_entries.push_back({item.session, item.status, seq});
        }
        adapter->sessions = std::move(next_entries);
        adapter->current_session = current;
        adapter->sessions_synced = 1;
        media::GlobalSystemMediaTransportControlsSession next_selected =
            reach_media_controls_pick_winner_locked(adapter);
        if (next_selected != adapter->selected_session)
        {
            adapter->selected_session = next_selected;
            reach_media_controls_advance_generation_locked(adapter);
            selection_changed = 1;
        }
    }

    for (const snapshot_item &item : newly_added)
    {
        try
        {
            reach_media_session_subscription sub = {};
            sub.session = item.session;
            sub.media_properties_token = sub.session.MediaPropertiesChanged(
                [adapter](media::GlobalSystemMediaTransportControlsSession const &sender,
                          media::MediaPropertiesChangedEventArgs const &)
                { reach_media_controls_on_media_properties_changed(adapter, sender); });
            sub.playback_info_token = sub.session.PlaybackInfoChanged(
                [adapter](media::GlobalSystemMediaTransportControlsSession const &sender,
                          media::PlaybackInfoChangedEventArgs const &)
                { reach_media_controls_on_playback_info_changed(adapter, sender); });
            sub.timeline_token = sub.session.TimelinePropertiesChanged(
                [adapter](media::GlobalSystemMediaTransportControlsSession const &sender,
                          media::TimelinePropertiesChangedEventArgs const &)
                { reach_media_controls_on_timeline_changed(adapter, sender); });
            subscriptions->push_back(sub);
            if (reach_media_controls_read_session_status(sub.session) != item.status)
            {
                reach_media_controls_on_playback_info_changed(adapter, sub.session);
            }
        }
        catch (winrt::hresult_error const &)
        {
        }
    }

    if (initial_sync || selection_changed)
    {
        reach_media_controls_notify_changed(adapter);
    }
}

static void reach_media_controls_watcher_thread_main(reach_media_controls_adapter *adapter)
{
    if (adapter == nullptr)
    {
        return;
    }
    if (reach_media_controls_ensure_apartment() != REACH_OK)
    {
        return;
    }

    try
    {
        namespace media = winrt::Windows::Media::Control;
        media::GlobalSystemMediaTransportControlsSessionManager manager =
            media::GlobalSystemMediaTransportControlsSessionManager::RequestAsync().get();
        std::vector<reach_media_session_subscription> subscriptions;
        winrt::event_token sessions_token = manager.SessionsChanged(
            [adapter](media::GlobalSystemMediaTransportControlsSessionManager const &,
                      media::SessionsChangedEventArgs const &)
            { reach_media_controls_request_resubscribe(adapter); });

        winrt::event_token current_session_token = manager.CurrentSessionChanged(
            [adapter](media::GlobalSystemMediaTransportControlsSessionManager const &sender,
                      media::CurrentSessionChangedEventArgs const &)
            { reach_media_controls_on_current_session_changed(adapter, sender); });

        reach_media_controls_sync_sessions(adapter, manager, &subscriptions, 1);

        std::unique_lock<std::mutex> lock(adapter->mutex);
        for (;;)
        {
            adapter->cv.wait(lock, [adapter]()
                             { return adapter->stop_requested || adapter->resubscribe_requested; });

            if (adapter->stop_requested)
            {
                break;
            }

            if (adapter->resubscribe_requested)
            {
                adapter->resubscribe_requested = 0;
                lock.unlock();
                reach_media_controls_sync_sessions(adapter, manager, &subscriptions, 0);
                lock.lock();
            }
        }

        lock.unlock();
        reach_media_controls_unsubscribe_all(&subscriptions);
        try
        {
            manager.CurrentSessionChanged(current_session_token);
            manager.SessionsChanged(sessions_token);
        }
        catch (winrt::hresult_error const &)
        {
        }
        {
            std::lock_guard<std::mutex> clear_lock(adapter->mutex);
            adapter->sessions.clear();
            adapter->current_session = nullptr;
            adapter->selected_session = nullptr;
            adapter->sessions_synced = 0;
        }
    }
    catch (winrt::hresult_error const &)
    {
        std::lock_guard<std::mutex> clear_lock(adapter->mutex);
        adapter->sessions.clear();
        adapter->current_session = nullptr;
        adapter->selected_session = nullptr;
        adapter->sessions_synced = 0;
    }

    winrt::uninit_apartment();
}

static bool reach_media_controls_execute_previous(
    winrt::Windows::Media::Control::GlobalSystemMediaTransportControlsSession const &session)
{
    return session.TrySkipPreviousAsync().get();
}

static bool reach_media_controls_execute_play_pause(
    winrt::Windows::Media::Control::GlobalSystemMediaTransportControlsSession const &session)
{
    return session.TryTogglePlayPauseAsync().get();
}

static bool reach_media_controls_execute_next(
    winrt::Windows::Media::Control::GlobalSystemMediaTransportControlsSession const &session)
{
    return session.TrySkipNextAsync().get();
}

static reach_result reach_media_controls_get_state(void *userdata,
                                                   reach_media_controls_state *out_state)
{
    return reach_media_controls_get_state_on_worker(
        static_cast<reach_media_controls_adapter *>(userdata), out_state);
}

static reach_result reach_media_controls_get_cover(void *userdata, uint64_t media_generation,
                                                   reach_media_cover *out_cover)
{
    return reach_media_controls_get_cover_on_worker(
        static_cast<reach_media_controls_adapter *>(userdata), media_generation, out_cover);
}

static void reach_media_controls_release_cover(void *userdata, uint64_t cover_icon_id)
{
    (void)userdata;
    reach_windows_icon_id_release(cover_icon_id);
}

static reach_result reach_media_controls_previous_track(void *userdata)
{
    return reach_media_controls_with_selected_session_on_worker(
        static_cast<reach_media_controls_adapter *>(userdata),
        reach_media_controls_execute_previous);
}

static reach_result reach_media_controls_play_pause(void *userdata)
{
    return reach_media_controls_with_selected_session_on_worker(
        static_cast<reach_media_controls_adapter *>(userdata),
        reach_media_controls_execute_play_pause);
}

static reach_result reach_media_controls_next_track(void *userdata)
{
    return reach_media_controls_with_selected_session_on_worker(
        static_cast<reach_media_controls_adapter *>(userdata), reach_media_controls_execute_next);
}

static reach_result reach_media_controls_start_watching(
    void *userdata, reach_media_controls_change_callback_any_thread callback, void *callback_user)
{
    reach_media_controls_adapter *adapter = static_cast<reach_media_controls_adapter *>(userdata);
    if (adapter == nullptr || callback == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }

    {
        reach_callback_gate_open(adapter->callbacks, callback, callback_user);
        std::lock_guard<std::mutex> lock(adapter->mutex);
        if (adapter->watcher_started)
        {
            return REACH_OK;
        }

        adapter->stop_requested = 0;
        adapter->resubscribe_requested = 0;
    }

    try
    {
        adapter->watcher_thread = std::thread(reach_media_controls_watcher_thread_main, adapter);
    }
    catch (...)
    {
        reach_callback_gate_close(adapter->callbacks);
        return REACH_ERROR;
    }

    {
        std::lock_guard<std::mutex> lock(adapter->mutex);
        adapter->watcher_started = 1;
    }
    return REACH_OK;
}

static void reach_media_controls_stop_watching(void *userdata)
{
    reach_media_controls_adapter *adapter = static_cast<reach_media_controls_adapter *>(userdata);
    if (adapter == nullptr)
    {
        return;
    }

    reach_callback_gate_close(adapter->callbacks);
    {
        std::lock_guard<std::mutex> lock(adapter->mutex);
        adapter->stop_requested = 1;
        adapter->resubscribe_requested = 0;
    }
    adapter->cv.notify_one();

    if (adapter->watcher_thread.joinable())
    {
        adapter->watcher_thread.join();
    }

    {
        std::lock_guard<std::mutex> lock(adapter->mutex);
        adapter->watcher_started = 0;
        adapter->stop_requested = 0;
        adapter->resubscribe_requested = 0;
    }
}

static void reach_media_controls_destroy(void *userdata)
{
    reach_media_controls_adapter *adapter = static_cast<reach_media_controls_adapter *>(userdata);
    if (adapter == nullptr)
    {
        return;
    }
    reach_media_controls_stop_watching(adapter);
    delete adapter;
}

extern "C" reach_result reach_windows_create_media_controls(reach_media_controls_port *out_port)
{
    REACH_ASSERT(out_port != nullptr);
    if (out_port == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }

    *out_port = {};
    reach_media_controls_adapter *adapter = new (std::nothrow) reach_media_controls_adapter();
    if (adapter == nullptr)
    {
        return REACH_ERROR;
    }
    adapter->media_generation = 1;

    out_port->userdata = adapter;
    out_port->get_state = reach_media_controls_get_state;
    out_port->get_cover = reach_media_controls_get_cover;
    out_port->release_cover = reach_media_controls_release_cover;
    out_port->previous_track = reach_media_controls_previous_track;
    out_port->play_pause = reach_media_controls_play_pause;
    out_port->next_track = reach_media_controls_next_track;
    out_port->start_watching = reach_media_controls_start_watching;
    out_port->stop_watching = reach_media_controls_stop_watching;
    out_port->destroy = reach_media_controls_destroy;
    return REACH_OK;
}
