#include "reach/adapters/windows/system_adapters.h"
#include "reach_update_release.h"

#include "reach/ports/app_update.h"

#include <windows.h>
#include <winhttp.h>

#include <atomic>
#include <new>
#include <string>

struct reach_app_update_state
{
    std::atomic<int32_t> cancelled;
    std::wstring etag;
};

static std::wstring reach_app_update_utf8_to_utf16(const char *text, size_t length)
{
    if (text == nullptr || length == 0)
    {
        return std::wstring();
    }
    int needed = MultiByteToWideChar(CP_UTF8, 0, text, (int)length, nullptr, 0);
    if (needed <= 0)
    {
        return std::wstring();
    }
    std::wstring result((size_t)needed, 0);
    MultiByteToWideChar(CP_UTF8, 0, text, (int)length, &result[0], needed);
    return result;
}

static void reach_app_update_store_utf16(uint16_t *dst, size_t capacity, const std::wstring &value)
{
    reach_copy_utf16(dst, capacity, reinterpret_cast<const uint16_t *>(value.c_str()));
}

static int32_t reach_app_update_query_status(HINTERNET request, DWORD *out_status)
{
    DWORD status = 0;
    DWORD size = sizeof(status);
    if (!WinHttpQueryHeaders(request, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                             WINHTTP_HEADER_NAME_BY_INDEX, &status, &size, WINHTTP_NO_HEADER_INDEX))
    {
        return 0;
    }
    *out_status = status;
    return 1;
}

static int32_t reach_app_update_status_ok(HINTERNET request)
{
    DWORD status = 0;
    return reach_app_update_query_status(request, &status) && status == HTTP_STATUS_OK;
}

static std::string reach_app_update_read_body(HINTERNET request)
{
    std::string body;
    for (;;)
    {
        DWORD available = 0;
        if (!WinHttpQueryDataAvailable(request, &available) || available == 0)
        {
            break;
        }
        size_t offset = body.size();
        body.resize(offset + available);
        DWORD read = 0;
        if (!WinHttpReadData(request, &body[offset], available, &read))
        {
            break;
        }
        body.resize(offset + read);
        if (read == 0)
        {
            break;
        }
    }
    return body;
}

static reach_result reach_app_update_check(void *userdata, const uint16_t *owner,
                                           const uint16_t *repo, reach_app_update_info *out_info)
{
    REACH_ASSERT(owner != nullptr);
    REACH_ASSERT(repo != nullptr);
    REACH_ASSERT(out_info != nullptr);
    if (owner == nullptr || repo == nullptr || out_info == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }
    *out_info = {};

    const wchar_t *owner_w = reinterpret_cast<const wchar_t *>(owner);
    const wchar_t *repo_w = reinterpret_cast<const wchar_t *>(repo);
    reach_app_update_state *state = static_cast<reach_app_update_state *>(userdata);

    std::wstring path = std::wstring(L"/repos/") + owner_w + L"/" + repo_w + L"/releases/latest";
    std::wstring headers =
        L"Accept: application/vnd.github+json\r\nX-GitHub-Api-Version: 2022-11-28\r\n";
    if (state != nullptr && !state->etag.empty())
    {
        headers += L"If-None-Match: ";
        headers += state->etag;
        headers += L"\r\n";
    }

    HINTERNET session = WinHttpOpen(L"reach-updater/1.0", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
                                    WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    if (session == nullptr)
    {
        return REACH_ERROR;
    }

    reach_result result = REACH_ERROR;
    HINTERNET connection =
        WinHttpConnect(session, L"api.github.com", INTERNET_DEFAULT_HTTPS_PORT, 0);
    if (connection != nullptr)
    {
        HINTERNET request =
            WinHttpOpenRequest(connection, L"GET", path.c_str(), nullptr, WINHTTP_NO_REFERER,
                               WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE);
        if (request != nullptr)
        {
            if (WinHttpSendRequest(request, headers.c_str(), (DWORD)-1L, WINHTTP_NO_REQUEST_DATA, 0,
                                   0, 0) &&
                WinHttpReceiveResponse(request, nullptr))
            {
                DWORD status = 0;
                if (reach_app_update_query_status(request, &status) &&
                    status == HTTP_STATUS_NOT_MODIFIED && state != nullptr && !state->etag.empty())
                {
                    out_info->not_modified = 1;
                    result = REACH_OK;
                }
                else if (status == HTTP_STATUS_OK)
                {
                    wchar_t etag[256] = {};
                    DWORD etag_size = sizeof(etag);
                    if (WinHttpQueryHeaders(request, WINHTTP_QUERY_ETAG,
                                            WINHTTP_HEADER_NAME_BY_INDEX, etag, &etag_size,
                                            WINHTTP_NO_HEADER_INDEX) &&
                        state != nullptr)
                    {
                        state->etag = etag;
                    }

                    std::string body = reach_app_update_read_body(request);
                    if (!body.empty())
                    {
                        reach_windows_app_update_release release = {};
                        if (reach_windows_app_update_parse_release(body, &release))
                        {
                            reach_app_update_store_utf16(
                                out_info->version, REACH_APP_UPDATE_VERSION_CAPACITY,
                                reach_app_update_utf8_to_utf16(release.tag.c_str(),
                                                               release.tag.size()));
                            reach_app_update_store_utf16(
                                out_info->asset_name, REACH_APP_UPDATE_NAME_CAPACITY,
                                reach_app_update_utf8_to_utf16(release.asset_name.c_str(),
                                                               release.asset_name.size()));
                            reach_app_update_store_utf16(
                                out_info->download_url, REACH_APP_UPDATE_URL_CAPACITY,
                                reach_app_update_utf8_to_utf16(release.asset_url.c_str(),
                                                               release.asset_url.size()));
                            reach_app_update_store_utf16(
                                out_info->digest, REACH_APP_UPDATE_DIGEST_CAPACITY,
                                reach_app_update_utf8_to_utf16(release.digest.c_str(),
                                                               release.digest.size()));
                            reach_app_update_store_utf16(
                                out_info->release_notes, REACH_APP_UPDATE_RELEASE_NOTES_CAPACITY,
                                reach_app_update_utf8_to_utf16(release.body.c_str(),
                                                               release.body.size()));
                            out_info->asset_size = release.asset_size;
                            out_info->has_release = 1;
                            result = REACH_OK;
                        }
                    }
                }
            }
            WinHttpCloseHandle(request);
        }
        WinHttpCloseHandle(connection);
    }
    WinHttpCloseHandle(session);
    return result;
}

static int32_t reach_app_update_digest_matches(const uint16_t *path, const uint16_t *digest)
{
    char ascii[REACH_APP_UPDATE_DIGEST_CAPACITY] = {};
    for (size_t index = 0; index + 1 < REACH_APP_UPDATE_DIGEST_CAPACITY && digest[index] != 0;
         ++index)
    {
        if (digest[index] >= 128)
        {
            return 0;
        }
        ascii[index] = (char)digest[index];
    }
    return reach_windows_app_update_file_matches_digest(reinterpret_cast<const wchar_t *>(path),
                                                        ascii);
}

static reach_result reach_app_update_download(void *userdata, const uint16_t *url,
                                              const uint16_t *digest, const uint16_t *dest_path,
                                              reach_app_update_download_progress_on_worker progress,
                                              void *progress_user)
{
    reach_app_update_state *state = static_cast<reach_app_update_state *>(userdata);
    REACH_ASSERT(url != nullptr);
    REACH_ASSERT(digest != nullptr);
    REACH_ASSERT(dest_path != nullptr);
    if (url == nullptr || digest == nullptr || dest_path == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }
    if (state != nullptr)
    {
        state->cancelled = 0;
    }

    const wchar_t *url_w = reinterpret_cast<const wchar_t *>(url);
    URL_COMPONENTS components = {};
    components.dwStructSize = sizeof(components);
    wchar_t host[256] = {};
    wchar_t path[2048] = {};
    components.lpszHostName = host;
    components.dwHostNameLength = ARRAYSIZE(host);
    components.lpszUrlPath = path;
    components.dwUrlPathLength = ARRAYSIZE(path);
    if (!WinHttpCrackUrl(url_w, 0, 0, &components) || components.nScheme != INTERNET_SCHEME_HTTPS)
    {
        return REACH_ERROR;
    }

    std::wstring part_path = std::wstring(reinterpret_cast<const wchar_t *>(dest_path)) + L".part";

    HINTERNET session = WinHttpOpen(L"reach-updater/1.0", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
                                    WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    if (session == nullptr)
    {
        return REACH_ERROR;
    }

    reach_result result = REACH_ERROR;
    HINTERNET connection = WinHttpConnect(session, host, components.nPort, 0);
    if (connection != nullptr)
    {
        HINTERNET request =
            WinHttpOpenRequest(connection, L"GET", path, nullptr, WINHTTP_NO_REFERER,
                               WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE);
        if (request != nullptr)
        {
            DWORD redirect = WINHTTP_OPTION_REDIRECT_POLICY_DISALLOW_HTTPS_TO_HTTP;
            WinHttpSetOption(request, WINHTTP_OPTION_REDIRECT_POLICY, &redirect, sizeof(redirect));
            if (WinHttpSendRequest(request, WINHTTP_NO_ADDITIONAL_HEADERS, 0,
                                   WINHTTP_NO_REQUEST_DATA, 0, 0, 0) &&
                WinHttpReceiveResponse(request, nullptr) && reach_app_update_status_ok(request))
            {
                uint64_t total = 0;
                DWORD content_length = 0;
                DWORD length_size = sizeof(content_length);
                if (WinHttpQueryHeaders(request,
                                        WINHTTP_QUERY_CONTENT_LENGTH | WINHTTP_QUERY_FLAG_NUMBER,
                                        WINHTTP_HEADER_NAME_BY_INDEX, &content_length, &length_size,
                                        WINHTTP_NO_HEADER_INDEX))
                {
                    total = content_length;
                }

                HANDLE file = CreateFileW(part_path.c_str(), GENERIC_WRITE, 0, nullptr,
                                          CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
                if (file != INVALID_HANDLE_VALUE)
                {
                    uint64_t received = 0;
                    int32_t failed = 0;
                    for (;;)
                    {
                        if (state != nullptr && state->cancelled.load() != 0)
                        {
                            failed = 1;
                            break;
                        }
                        DWORD available = 0;
                        if (!WinHttpQueryDataAvailable(request, &available) || available == 0)
                        {
                            break;
                        }
                        std::string chunk;
                        chunk.resize(available);
                        DWORD read = 0;
                        if (!WinHttpReadData(request, &chunk[0], available, &read) || read == 0)
                        {
                            break;
                        }
                        DWORD written = 0;
                        if (!WriteFile(file, chunk.data(), read, &written, nullptr) ||
                            written != read)
                        {
                            failed = 1;
                            break;
                        }
                        received += read;
                        if (progress != nullptr)
                        {
                            progress(progress_user, received, total);
                        }
                    }
                    CloseHandle(file);
                    if (!failed &&
                        reach_app_update_digest_matches(
                            reinterpret_cast<const uint16_t *>(part_path.c_str()), digest) &&
                        MoveFileExW(part_path.c_str(), reinterpret_cast<const wchar_t *>(dest_path),
                                    MOVEFILE_REPLACE_EXISTING))
                    {
                        result = REACH_OK;
                    }
                    else
                    {
                        DeleteFileW(part_path.c_str());
                    }
                }
            }
            WinHttpCloseHandle(request);
        }
        WinHttpCloseHandle(connection);
    }
    WinHttpCloseHandle(session);
    return result;
}

static void reach_app_update_cancel(void *userdata)
{
    reach_app_update_state *state = static_cast<reach_app_update_state *>(userdata);
    if (state != nullptr)
    {
        state->cancelled = 1;
    }
}

static void reach_app_update_destroy(void *userdata)
{
    reach_app_update_state *state = static_cast<reach_app_update_state *>(userdata);
    delete state;
}

reach_result reach_windows_create_app_update(reach_app_update_port *out_port)
{
    REACH_ASSERT(out_port != nullptr);
    if (out_port == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }
    *out_port = {};
    reach_app_update_state *state = new (std::nothrow) reach_app_update_state();
    if (state == nullptr)
    {
        return REACH_ERROR;
    }
    state->cancelled = 0;
    out_port->userdata = state;
    out_port->check = reach_app_update_check;
    out_port->download = reach_app_update_download;
    out_port->cancel = reach_app_update_cancel;
    out_port->destroy = reach_app_update_destroy;
    return REACH_OK;
}