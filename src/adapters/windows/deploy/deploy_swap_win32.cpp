#include "reach/adapters/windows/deploy.h"

#include "deploy_internal.h"

#include "reach/adapters/windows/system_adapters.h"

#include <windows.h>
#include <aclapi.h>
#include <bcrypt.h>
#include <sddl.h>
#include <shlobj.h>
#include <shlwapi.h>

#include <string>
#include <vector>

static const wchar_t REACH_DEPLOY_APP_DIR_NAME[] = L"app";
static const wchar_t REACH_DEPLOY_APP_NEW_DIR_NAME[] = L"app.new";
static const wchar_t REACH_DEPLOY_APP_OLD_DIR_NAME[] = L"app.old";
static const wchar_t REACH_DEPLOY_APP_BROKEN_DIR_NAME[] = L"app.broken";
static const wchar_t REACH_DEPLOY_SWAP_STATE_FILE[] = L"swap.state";
static const wchar_t REACH_DEPLOY_STAGING_DIR_NAME[] = L"staging";
static const wchar_t REACH_DEPLOY_STAGING_SDDL[] = L"D:P(A;OICI;FA;;;SY)(A;OICI;FA;;;BA)";
static const wchar_t REACH_DEPLOY_TAR_EXE[] = L"C:\\Windows\\System32\\tar.exe";
static const wchar_t REACH_DEPLOY_UPDATE_ZIP_NAME[] = L"update.zip";
static const wchar_t REACH_DEPLOY_PAYLOAD_DIR_NAME[] = L"payload";
static const wchar_t REACH_DEPLOY_RETRIEVER_DIR_NAME[] = L"retriever";
static const wchar_t REACH_DEPLOY_RETRIEVER_NEW_DIR_NAME[] = L"retriever.new";
static const wchar_t REACH_DEPLOY_RETRIEVER_OLD_DIR_NAME[] = L"retriever.old";
static const wchar_t REACH_DEPLOY_RETRIEVER_EXE_NAME[] = L"retriever.exe";
static const wchar_t REACH_DEPLOY_INSTALLER_EXE_NAME[] = L"installer.exe";
static const wchar_t REACH_DEPLOY_UNINSTALLER_EXE_NAME[] = L"uninstallReach.exe";
static const wchar_t REACH_DEPLOY_EMBEDDED_PAYLOAD_ZIP_NAME[] = L"payload.zip";
static const wchar_t REACH_DEPLOY_REACH_EXE_NAME[] = L"reach.exe";
static const uint64_t REACH_DEPLOY_SLACK_BYTES = 32ull * 1024 * 1024;
static const DWORD REACH_DEPLOY_SHUTDOWN_TIMEOUT_MS = 3000;
static const DWORD REACH_DEPLOY_SERVICE_STOP_TIMEOUT_MS = 5000;
static const size_t REACH_DEPLOY_PATH_CAPACITY = 1024;

void reach_deploy_join(wchar_t *out, size_t capacity, const wchar_t *left, const wchar_t *right)
{
    if (out == nullptr || capacity == 0)
    {
        return;
    }
    out[0] = 0;
    if (left == nullptr || right == nullptr)
    {
        return;
    }
    if (swprintf_s(out, capacity, L"%ls\\%ls", left, right) < 0)
    {
        out[0] = 0;
    }
}

int32_t reach_deploy_path_starts_with(const wchar_t *path, const wchar_t *prefix)
{
    if (path == nullptr || prefix == nullptr || prefix[0] == 0)
    {
        return 0;
    }
    size_t length = wcslen(prefix);
    if (_wcsnicmp(path, prefix, length) != 0)
    {
        return 0;
    }
    return path[length] == 0 || path[length] == L'\\';
}

static int32_t reach_deploy_find_entry(HANDLE handle, WIN32_FIND_DATAW *entry)
{
    return handle != INVALID_HANDLE_VALUE && FindNextFileW(handle, entry);
}

static int32_t reach_deploy_remove_entries(const wchar_t *dir)
{
    int32_t ok = 1;
    std::wstring pattern = dir;
    pattern += L"\\*";

    WIN32_FIND_DATAW entry = {};
    HANDLE handle = FindFirstFileW(pattern.c_str(), &entry);
    if (handle == INVALID_HANDLE_VALUE)
    {
        return GetLastError() == ERROR_FILE_NOT_FOUND;
    }

    do
    {
        if (lstrcmpW(entry.cFileName, L".") == 0 || lstrcmpW(entry.cFileName, L"..") == 0)
        {
            continue;
        }

        std::wstring child = dir;
        child += L"\\";
        child += entry.cFileName;

        if (entry.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
        {
            ok = reach_deploy_remove_tree_checked(child.c_str()) && ok;
        }
        else if (!DeleteFileW(child.c_str()))
        {
            ok = 0;
        }
    } while (reach_deploy_find_entry(handle, &entry));

    FindClose(handle);
    return ok && RemoveDirectoryW(dir);
}

int32_t reach_deploy_remove_tree_checked(const wchar_t *path)
{
    if (path == nullptr || path[0] == 0)
    {
        return 0;
    }

    DWORD attributes = GetFileAttributesW(path);
    if (attributes == INVALID_FILE_ATTRIBUTES)
    {
        return GetLastError() == ERROR_FILE_NOT_FOUND;
    }
    if ((attributes & FILE_ATTRIBUTE_DIRECTORY) == 0)
    {
        return DeleteFileW(path) != 0 || GetLastError() == ERROR_FILE_NOT_FOUND;
    }
    return reach_deploy_remove_entries(path);
}

void reach_deploy_remove_tree(const wchar_t *path)
{
    (void)reach_deploy_remove_tree_checked(path);
}

int32_t reach_deploy_copy_tree(const wchar_t *source_dir, const wchar_t *dest_dir)
{
    if (source_dir == nullptr || dest_dir == nullptr)
    {
        return 0;
    }

    if (!CreateDirectoryW(dest_dir, nullptr) && GetLastError() != ERROR_ALREADY_EXISTS)
    {
        return 0;
    }

    std::wstring pattern = source_dir;
    pattern += L"\\*";

    WIN32_FIND_DATAW entry = {};
    HANDLE handle = FindFirstFileW(pattern.c_str(), &entry);
    if (handle == INVALID_HANDLE_VALUE)
    {
        return GetLastError() == ERROR_FILE_NOT_FOUND;
    }

    int32_t ok = 1;
    do
    {
        if (lstrcmpW(entry.cFileName, L".") == 0 || lstrcmpW(entry.cFileName, L"..") == 0)
        {
            continue;
        }

        std::wstring source_child = source_dir;
        source_child += L"\\";
        source_child += entry.cFileName;

        std::wstring dest_child = dest_dir;
        dest_child += L"\\";
        dest_child += entry.cFileName;

        if (entry.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
        {
            ok = reach_deploy_copy_tree(source_child.c_str(), dest_child.c_str()) && ok;
        }
        else if (!CopyFileW(source_child.c_str(), dest_child.c_str(), FALSE))
        {
            ok = 0;
        }
    } while (reach_deploy_find_entry(handle, &entry));

    FindClose(handle);
    return ok;
}

int32_t reach_deploy_directory_size_bytes(const wchar_t *dir, uint64_t *out_bytes)
{
    if (dir == nullptr || out_bytes == nullptr)
    {
        return 0;
    }
    *out_bytes = 0;

    std::wstring pattern = dir;
    pattern += L"\\*";

    WIN32_FIND_DATAW entry = {};
    HANDLE handle = FindFirstFileW(pattern.c_str(), &entry);
    if (handle == INVALID_HANDLE_VALUE)
    {
        return GetLastError() == ERROR_FILE_NOT_FOUND;
    }

    int32_t ok = 1;
    do
    {
        if (lstrcmpW(entry.cFileName, L".") == 0 || lstrcmpW(entry.cFileName, L"..") == 0)
        {
            continue;
        }

        std::wstring child = dir;
        child += L"\\";
        child += entry.cFileName;

        if (entry.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
        {
            uint64_t nested = 0;
            ok = reach_deploy_directory_size_bytes(child.c_str(), &nested) && ok;
            *out_bytes += nested;
        }
        else
        {
            ULARGE_INTEGER size = {};
            size.LowPart = entry.nFileSizeLow;
            size.HighPart = entry.nFileSizeHigh;
            *out_bytes += size.QuadPart;
        }
    } while (reach_deploy_find_entry(handle, &entry));

    FindClose(handle);
    return ok;
}

int32_t reach_deploy_free_space_bytes(const wchar_t *path, uint64_t *out_bytes)
{
    if (path == nullptr || out_bytes == nullptr)
    {
        return 0;
    }

    std::wstring probe = path;
    while (!probe.empty() && GetFileAttributesW(probe.c_str()) == INVALID_FILE_ATTRIBUTES)
    {
        size_t slash = probe.find_last_of(L'\\');
        if (slash == std::wstring::npos || slash <= 2)
        {
            if (probe.size() >= 2 && probe[1] == L':')
            {
                probe = probe.substr(0, 2) + L"\\";
            }
            break;
        }
        probe.resize(slash);
    }

    ULARGE_INTEGER free_bytes = {};
    if (!GetDiskFreeSpaceExW(probe.c_str(), &free_bytes, nullptr, nullptr))
    {
        return 0;
    }
    *out_bytes = free_bytes.QuadPart;
    return 1;
}

int32_t reach_deploy_file_sha256_hex(const wchar_t *path, char out_hex[65])
{
    if (path == nullptr || out_hex == nullptr)
    {
        return 0;
    }
    out_hex[0] = 0;

    HANDLE file = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING,
                              FILE_FLAG_SEQUENTIAL_SCAN, nullptr);
    if (file == INVALID_HANDLE_VALUE)
    {
        return 0;
    }

    BCRYPT_ALG_HANDLE algorithm = nullptr;
    BCRYPT_HASH_HANDLE hash = nullptr;
    int32_t ok = 0;
    if (BCRYPT_SUCCESS(
            BCryptOpenAlgorithmProvider(&algorithm, BCRYPT_SHA256_ALGORITHM, nullptr, 0)) &&
        BCRYPT_SUCCESS(BCryptCreateHash(algorithm, &hash, nullptr, 0, nullptr, 0, 0)))
    {
        uint8_t digest[32] = {};
        std::vector<uint8_t> buffer(64 * 1024);
        ok = 1;
        for (;;)
        {
            DWORD read = 0;
            if (!ReadFile(file, buffer.data(), (DWORD)buffer.size(), &read, nullptr))
            {
                ok = 0;
                break;
            }
            if (read == 0)
            {
                break;
            }
            if (!BCRYPT_SUCCESS(BCryptHashData(hash, buffer.data(), read, 0)))
            {
                ok = 0;
                break;
            }
        }
        if (ok && !BCRYPT_SUCCESS(BCryptFinishHash(hash, digest, sizeof(digest), 0)))
        {
            ok = 0;
        }
        if (ok)
        {
            static const char digits[] = "0123456789abcdef";
            for (size_t index = 0; index < sizeof(digest); ++index)
            {
                out_hex[index * 2] = digits[digest[index] >> 4];
                out_hex[index * 2 + 1] = digits[digest[index] & 0xF];
            }
            out_hex[64] = 0;
        }
    }
    if (hash != nullptr)
    {
        BCryptDestroyHash(hash);
    }
    if (algorithm != nullptr)
    {
        BCryptCloseAlgorithmProvider(algorithm, 0);
    }
    CloseHandle(file);
    return ok;
}

reach_result reach_deploy_default_root(wchar_t *out_root, size_t capacity)
{
    if (out_root == nullptr || capacity == 0)
    {
        return REACH_INVALID_ARGUMENT;
    }

    PWSTR program_files = nullptr;
    if (FAILED(SHGetKnownFolderPath(FOLDERID_ProgramFiles, 0, nullptr, &program_files)))
    {
        return REACH_ERROR;
    }

    std::wstring root = program_files;
    root += L"\\ReachDesktop";
    CoTaskMemFree(program_files);

    wcsncpy_s(out_root, capacity, root.c_str(), _TRUNCATE);
    return out_root[0] != 0 ? REACH_OK : REACH_ERROR;
}

reach_result reach_deploy_create_admin_staging(const wchar_t *root_dir, wchar_t *out_staging,
                                               size_t capacity)
{
    if (root_dir == nullptr || out_staging == nullptr || capacity == 0)
    {
        return REACH_INVALID_ARGUMENT;
    }

    wchar_t staging[REACH_DEPLOY_PATH_CAPACITY] = {};
    reach_deploy_join(staging, REACH_DEPLOY_PATH_CAPACITY, root_dir, REACH_DEPLOY_STAGING_DIR_NAME);
    if (staging[0] == 0)
    {
        return REACH_ERROR;
    }

    if (SHCreateDirectoryExW(nullptr, root_dir, nullptr) != ERROR_SUCCESS &&
        GetLastError() != ERROR_ALREADY_EXISTS)
    {
        return REACH_ERROR;
    }

    reach_deploy_remove_tree_checked(staging);
    if (!CreateDirectoryW(staging, nullptr) && GetLastError() != ERROR_ALREADY_EXISTS)
    {
        return REACH_ERROR;
    }

    PSECURITY_DESCRIPTOR descriptor = nullptr;
    if (!ConvertStringSecurityDescriptorToSecurityDescriptorW(
            REACH_DEPLOY_STAGING_SDDL, SDDL_REVISION_1, &descriptor, nullptr))
    {
        return REACH_ERROR;
    }

    BOOL dacl_present = FALSE;
    BOOL dacl_defaulted = FALSE;
    PACL acl = nullptr;
    if (!GetSecurityDescriptorDacl(descriptor, &dacl_present, &acl, &dacl_defaulted) ||
        !dacl_present || acl == nullptr)
    {
        LocalFree(descriptor);
        return REACH_ERROR;
    }

    auto info = static_cast<SECURITY_INFORMATION>(PROTECTED_DACL_SECURITY_INFORMATION |
                                                  DACL_SECURITY_INFORMATION);
    DWORD result = SetNamedSecurityInfoW(const_cast<wchar_t *>(staging), SE_FILE_OBJECT, info,
                                         nullptr, nullptr, acl, nullptr);
    LocalFree(descriptor);
    if (result != ERROR_SUCCESS)
    {
        return REACH_ERROR;
    }

    wcsncpy_s(out_staging, capacity, staging, _TRUNCATE);
    return out_staging[0] != 0 ? REACH_OK : REACH_ERROR;
}

static int32_t reach_deploy_canonical_path(const wchar_t *path, std::wstring *out)
{
    HANDLE file = CreateFileW(const_cast<wchar_t *>(path), 0,
                              FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
                              OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, nullptr);
    if (file == INVALID_HANDLE_VALUE)
    {
        return 0;
    }

    wchar_t buffer[2048] = {};
    DWORD length = GetFinalPathNameByHandleW(file, buffer, ARRAYSIZE(buffer), FILE_NAME_OPENED);
    CloseHandle(file);
    if (length == 0 || length >= ARRAYSIZE(buffer))
    {
        return 0;
    }

    std::wstring result = buffer;
    if (result.compare(0, 4, L"\\\\?\\") == 0 || result.compare(0, 4, L"\\??\\") == 0)
    {
        result = result.substr(4);
    }
    *out = result;
    return 1;
}

static int32_t reach_deploy_directory_entries_safe(const wchar_t *dir,
                                                   const std::wstring &canonical_dir)
{
    std::wstring pattern = dir;
    pattern += L"\\*";

    WIN32_FIND_DATAW entry = {};
    HANDLE handle = FindFirstFileW(pattern.c_str(), &entry);
    if (handle == INVALID_HANDLE_VALUE)
    {
        return GetLastError() == ERROR_FILE_NOT_FOUND;
    }

    int32_t ok = 1;
    do
    {
        if (lstrcmpW(entry.cFileName, L".") == 0 || lstrcmpW(entry.cFileName, L"..") == 0)
        {
            continue;
        }
        if (entry.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT)
        {
            ok = 0;
            break;
        }

        std::wstring child = dir;
        child += L"\\";
        child += entry.cFileName;

        std::wstring canonical_child;
        if (!reach_deploy_canonical_path(child.c_str(), &canonical_child) ||
            !reach_deploy_path_starts_with(canonical_child.c_str(), canonical_dir.c_str()))
        {
            ok = 0;
            break;
        }

        if (entry.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
        {
            ok = reach_deploy_directory_entries_safe(child.c_str(), canonical_child) && ok;
        }
    } while (ok && reach_deploy_find_entry(handle, &entry));

    FindClose(handle);
    return ok;
}

reach_result reach_deploy_extract_zip_safe(const wchar_t *zip_path, const wchar_t *dest_dir)
{
    if (zip_path == nullptr || zip_path[0] == 0 || dest_dir == nullptr || dest_dir[0] == 0)
    {
        return REACH_INVALID_ARGUMENT;
    }

    if (!CreateDirectoryW(dest_dir, nullptr) && GetLastError() != ERROR_ALREADY_EXISTS)
    {
        return REACH_ERROR;
    }

    std::wstring args = L"-xf \"";
    args += zip_path;
    args += L"\" -C \"";
    args += dest_dir;
    args += L"\"";

    DWORD exit_code = 1;
    if (reach_deploy_run_process(REACH_DEPLOY_TAR_EXE, args.c_str(), nullptr, 1, 1, &exit_code) !=
            REACH_OK ||
        exit_code != 0)
    {
        reach_log_error("zip extraction failed");
        reach_deploy_remove_tree(dest_dir);
        return REACH_ERROR;
    }

    std::wstring canonical;
    if (!reach_deploy_canonical_path(dest_dir, &canonical) ||
        !reach_deploy_directory_entries_safe(dest_dir, canonical))
    {
        reach_log_error("zip extraction rejected unsafe entries");
        reach_deploy_remove_tree(dest_dir);
        return REACH_ERROR;
    }

    return REACH_OK;
}

static int32_t reach_deploy_file_usable(const wchar_t *path)
{
    DWORD attributes = GetFileAttributesW(path);
    return attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_DIRECTORY) == 0;
}

static void reach_deploy_digest_ascii(const uint16_t *digest, char *out_ascii, size_t capacity)
{
    out_ascii[0] = 0;
    if (digest == nullptr)
    {
        return;
    }
    size_t index = 0;
    for (; index + 1 < capacity && digest[index] != 0 && digest[index] < 128; ++index)
    {
        out_ascii[index] = (char)digest[index];
    }
    out_ascii[index] = 0;
}

reach_result reach_deploy_extract_embedded_payload(HMODULE module, uint16_t resource_id,
                                                   const wchar_t *dest_dir)
{
    if (module == nullptr || dest_dir == nullptr || dest_dir[0] == 0)
    {
        return REACH_INVALID_ARGUMENT;
    }

    HRSRC resource = FindResourceW(module, MAKEINTRESOURCEW(resource_id), RT_RCDATA);
    if (resource == nullptr)
    {
        reach_log_error("embedded payload resource missing");
        return REACH_ERROR;
    }

    HGLOBAL resource_memory = LoadResource(module, resource);
    if (resource_memory == nullptr)
    {
        reach_log_error("embedded payload load failed");
        return REACH_ERROR;
    }

    DWORD resource_size = SizeofResource(module, resource);
    const uint8_t *resource_bytes = static_cast<const uint8_t *>(LockResource(resource_memory));
    if (resource_size == 0 || resource_bytes == nullptr)
    {
        reach_log_error("embedded payload empty");
        return REACH_ERROR;
    }

    if (SHCreateDirectoryExW(nullptr, dest_dir, nullptr) != ERROR_SUCCESS &&
        GetLastError() != ERROR_ALREADY_EXISTS)
    {
        reach_log_error("embedded payload destination failed");
        return REACH_ERROR;
    }

    wchar_t payload_zip[REACH_DEPLOY_PATH_CAPACITY] = {};
    reach_deploy_join(payload_zip, REACH_DEPLOY_PATH_CAPACITY, dest_dir,
                      REACH_DEPLOY_EMBEDDED_PAYLOAD_ZIP_NAME);
    if (payload_zip[0] == 0)
    {
        return REACH_ERROR;
    }

    HANDLE file = CreateFileW(payload_zip, GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
                              FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE)
    {
        reach_log_error("embedded payload write failed");
        return REACH_ERROR;
    }

    int32_t ok = 0;
    DWORD written = 0;
    if (WriteFile(file, resource_bytes, resource_size, &written, nullptr) &&
        written == resource_size)
    {
        ok = 1;
    }
    CloseHandle(file);
    if (!ok)
    {
        reach_log_error("embedded payload write failed");
        DeleteFileW(payload_zip);
        return REACH_ERROR;
    }

    reach_result result = reach_deploy_extract_zip_safe(payload_zip, dest_dir);
    DeleteFileW(payload_zip);
    if (result != REACH_OK)
    {
        reach_deploy_remove_tree(dest_dir);
        return REACH_ERROR;
    }

    wchar_t app_exe[REACH_DEPLOY_PATH_CAPACITY] = {};
    wchar_t app_dir[REACH_DEPLOY_PATH_CAPACITY] = {};
    wchar_t uninstaller_exe[REACH_DEPLOY_PATH_CAPACITY] = {};
    wchar_t retriever_dir[REACH_DEPLOY_PATH_CAPACITY] = {};
    wchar_t retriever_exe[REACH_DEPLOY_PATH_CAPACITY] = {};
    reach_deploy_join(app_dir, REACH_DEPLOY_PATH_CAPACITY, dest_dir, REACH_DEPLOY_APP_DIR_NAME);
    reach_deploy_join(app_exe, REACH_DEPLOY_PATH_CAPACITY, app_dir, REACH_DEPLOY_REACH_EXE_NAME);
    reach_deploy_join(uninstaller_exe, REACH_DEPLOY_PATH_CAPACITY, dest_dir,
                      REACH_DEPLOY_UNINSTALLER_EXE_NAME);
    reach_deploy_join(retriever_dir, REACH_DEPLOY_PATH_CAPACITY, dest_dir,
                      REACH_DEPLOY_RETRIEVER_DIR_NAME);
    reach_deploy_join(retriever_exe, REACH_DEPLOY_PATH_CAPACITY, retriever_dir,
                      REACH_DEPLOY_RETRIEVER_EXE_NAME);
    if (!reach_deploy_file_usable(app_exe) || !reach_deploy_file_usable(uninstaller_exe) ||
        !reach_deploy_file_usable(retriever_exe))
    {
        reach_log_error("embedded payload incomplete");
        reach_deploy_remove_tree(dest_dir);
        return REACH_ERROR;
    }

    return REACH_OK;
}

reach_result reach_deploy_stage_update_from_zip(const wchar_t *root_dir, const wchar_t *temp_zip,
                                                wchar_t *out_installer_exe, size_t capacity)
{
    if (root_dir == nullptr || root_dir[0] == 0 || temp_zip == nullptr || temp_zip[0] == 0 ||
        out_installer_exe == nullptr || capacity == 0)
    {
        return REACH_INVALID_ARGUMENT;
    }

    LARGE_INTEGER zip_size = {};
    HANDLE zip_file = CreateFileW(temp_zip, GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING,
                                  FILE_ATTRIBUTE_NORMAL, nullptr);
    if (zip_file == INVALID_HANDLE_VALUE || !GetFileSizeEx(zip_file, &zip_size))
    {
        if (zip_file != INVALID_HANDLE_VALUE)
        {
            CloseHandle(zip_file);
        }
        return REACH_ERROR;
    }
    CloseHandle(zip_file);

    uint64_t free_bytes = 0;
    if (!reach_deploy_free_space_bytes(root_dir, &free_bytes) ||
        free_bytes < zip_size.QuadPart * 3 + REACH_DEPLOY_SLACK_BYTES)
    {
        reach_log_error("staging refused reason=not_enough_space");
        return REACH_ERROR;
    }

    wchar_t staging[REACH_DEPLOY_PATH_CAPACITY] = {};
    if (reach_deploy_create_admin_staging(root_dir, staging, REACH_DEPLOY_PATH_CAPACITY) !=
        REACH_OK)
    {
        return REACH_ERROR;
    }

    wchar_t update_zip[REACH_DEPLOY_PATH_CAPACITY] = {};
    reach_deploy_join(update_zip, REACH_DEPLOY_PATH_CAPACITY, staging,
                      REACH_DEPLOY_UPDATE_ZIP_NAME);
    if (!CopyFileW(temp_zip, update_zip, FALSE))
    {
        reach_log_error("staging copy failed");
        reach_deploy_remove_tree(staging);
        return REACH_ERROR;
    }

    reach_app_update_port port = {};
    if (reach_windows_create_app_update(&port) != REACH_OK)
    {
        reach_deploy_remove_tree(staging);
        return REACH_ERROR;
    }

    reach_app_update_info info = {};
    reach_result result = REACH_ERROR;
    do
    {
        if (port.check(port.userdata, reinterpret_cast<const uint16_t *>(L"aymanervn"),
                       reinterpret_cast<const uint16_t *>(L"reach"), &info) != REACH_OK ||
            info.digest[0] == 0)
        {
            reach_log_error("staging refused reason=release_digest_unavailable");
            break;
        }

        char digest[REACH_APP_UPDATE_DIGEST_CAPACITY] = {};
        reach_deploy_digest_ascii(info.digest, digest, sizeof(digest));
        if (!reach_windows_app_update_file_matches_digest(update_zip, digest))
        {
            reach_log_error("staging refused reason=digest_mismatch");
            break;
        }

        wchar_t payload[REACH_DEPLOY_PATH_CAPACITY] = {};
        reach_deploy_join(payload, REACH_DEPLOY_PATH_CAPACITY, staging,
                          REACH_DEPLOY_PAYLOAD_DIR_NAME);
        if (reach_deploy_extract_zip_safe(update_zip, payload) != REACH_OK)
        {
            break;
        }

        wchar_t installer_exe[REACH_DEPLOY_PATH_CAPACITY] = {};
        reach_deploy_join(installer_exe, REACH_DEPLOY_PATH_CAPACITY, payload,
                          REACH_DEPLOY_INSTALLER_EXE_NAME);
        if (!reach_deploy_file_usable(installer_exe))
        {
            reach_log_error("staging refused reason=payload_incomplete");
            break;
        }

        wcsncpy_s(out_installer_exe, capacity, installer_exe, _TRUNCATE);
        result = out_installer_exe[0] != 0 ? REACH_OK : REACH_ERROR;
    } while (false);

    port.destroy(port.userdata);
    if (result != REACH_OK)
    {
        reach_deploy_remove_tree(staging);
    }
    return result;
}

static int32_t reach_deploy_write_swap_state(const wchar_t *path)
{
    HANDLE file =
        CreateFileW(path, GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE)
    {
        return 0;
    }

    char marker[] = "app.new";
    DWORD written = 0;
    int32_t ok = WriteFile(file, marker, sizeof(marker) - 1, &written, nullptr) &&
                 written == sizeof(marker) - 1;
    CloseHandle(file);
    return ok;
}

reach_deploy_swap_status reach_deploy_swap_app_directory(const wchar_t *root_dir,
                                                         const wchar_t *source_app_dir)
{
    if (root_dir == nullptr || root_dir[0] == 0 || source_app_dir == nullptr ||
        source_app_dir[0] == 0)
    {
        return REACH_DEPLOY_SWAP_FAILED;
    }

    wchar_t app[REACH_DEPLOY_PATH_CAPACITY] = {};
    wchar_t app_new[REACH_DEPLOY_PATH_CAPACITY] = {};
    wchar_t app_old[REACH_DEPLOY_PATH_CAPACITY] = {};
    wchar_t state_file[REACH_DEPLOY_PATH_CAPACITY] = {};
    reach_deploy_join(app, REACH_DEPLOY_PATH_CAPACITY, root_dir, REACH_DEPLOY_APP_DIR_NAME);
    reach_deploy_join(app_new, REACH_DEPLOY_PATH_CAPACITY, root_dir, REACH_DEPLOY_APP_NEW_DIR_NAME);
    reach_deploy_join(app_old, REACH_DEPLOY_PATH_CAPACITY, root_dir, REACH_DEPLOY_APP_OLD_DIR_NAME);
    reach_deploy_join(state_file, REACH_DEPLOY_PATH_CAPACITY, root_dir,
                      REACH_DEPLOY_SWAP_STATE_FILE);

    if (SHCreateDirectoryExW(nullptr, root_dir, nullptr) != ERROR_SUCCESS &&
        GetLastError() != ERROR_ALREADY_EXISTS)
    {
        reach_log_error("swap failed reason=root_create");
        return REACH_DEPLOY_SWAP_FAILED;
    }

    uint64_t source_size = 0;
    uint64_t free_bytes = 0;
    if (!reach_deploy_directory_size_bytes(source_app_dir, &source_size) ||
        !reach_deploy_free_space_bytes(root_dir, &free_bytes) ||
        free_bytes < source_size + REACH_DEPLOY_SLACK_BYTES)
    {
        reach_log_error("swap refused reason=not_enough_space");
        return REACH_DEPLOY_SWAP_NO_SPACE;
    }

    reach_deploy_remove_tree_checked(app_new);
    if (!reach_deploy_copy_tree(source_app_dir, app_new))
    {
        reach_log_error("swap failed reason=copy");
        reach_deploy_remove_tree(app_new);
        return REACH_DEPLOY_SWAP_FAILED;
    }

    if (!reach_deploy_write_swap_state(state_file))
    {
        reach_log_error("swap failed reason=state_write");
        reach_deploy_remove_tree(app_new);
        return REACH_DEPLOY_SWAP_FAILED;
    }

    int32_t app_exists = GetFileAttributesW(app) != INVALID_FILE_ATTRIBUTES;
    if (app_exists)
    {
        reach_deploy_remove_tree_checked(app_old);
        if (GetFileAttributesW(app_old) != INVALID_FILE_ATTRIBUTES ||
            !MoveFileExW(app, app_old, MOVEFILE_REPLACE_EXISTING))
        {
            reach_log_error("swap locked reason=app_old");
            reach_deploy_remove_tree(app_new);
            DeleteFileW(state_file);
            return REACH_DEPLOY_SWAP_LOCKED;
        }

        if (!MoveFileExW(app_new, app, MOVEFILE_REPLACE_EXISTING))
        {
            reach_log_error("swap failed reason=move_new");
            if (!MoveFileExW(app_old, app, MOVEFILE_REPLACE_EXISTING))
            {
                reach_log_error("swap rollback failed");
            }
            reach_deploy_remove_tree(app_new);
            DeleteFileW(state_file);
            return REACH_DEPLOY_SWAP_FAILED;
        }
    }
    else if (!MoveFileExW(app_new, app, MOVEFILE_REPLACE_EXISTING))
    {
        reach_log_error("swap failed reason=fresh_move");
        reach_deploy_remove_tree(app_new);
        DeleteFileW(state_file);
        return REACH_DEPLOY_SWAP_FAILED;
    }

    DeleteFileW(state_file);
    return REACH_DEPLOY_SWAP_OK;
}

static void reach_deploy_restore_retriever_old(const wchar_t *retriever_dir,
                                               const wchar_t *retriever_old, int32_t old_existed)
{
    if (!old_existed)
    {
        reach_deploy_remove_tree(retriever_dir);
        return;
    }
    reach_deploy_remove_tree_checked(retriever_dir);
    if (!MoveFileExW(retriever_old, retriever_dir, MOVEFILE_REPLACE_EXISTING))
    {
        reach_log_error("retriever rollback failed");
    }
}

reach_deploy_swap_status reach_deploy_swap_retriever_if_changed(const wchar_t *root_dir,
                                                                const wchar_t *source_retriever_exe,
                                                                int32_t enable_service,
                                                                const wchar_t *user_sid,
                                                                int32_t *out_changed)
{
    if (root_dir == nullptr || root_dir[0] == 0 || source_retriever_exe == nullptr ||
        source_retriever_exe[0] == 0 || out_changed == nullptr)
    {
        return REACH_DEPLOY_SWAP_FAILED;
    }
    *out_changed = 0;

    wchar_t retriever_dir[REACH_DEPLOY_PATH_CAPACITY] = {};
    wchar_t installed_exe[REACH_DEPLOY_PATH_CAPACITY] = {};
    reach_deploy_join(retriever_dir, REACH_DEPLOY_PATH_CAPACITY, root_dir,
                      REACH_DEPLOY_RETRIEVER_DIR_NAME);
    reach_deploy_join(installed_exe, REACH_DEPLOY_PATH_CAPACITY, retriever_dir,
                      REACH_DEPLOY_RETRIEVER_EXE_NAME);

    int32_t installed_exists = reach_deploy_file_usable(installed_exe);
    char source_hash[65] = {};
    char installed_hash[65] = {};
    int32_t identical = installed_exists &&
                        reach_deploy_file_sha256_hex(source_retriever_exe, source_hash) &&
                        reach_deploy_file_sha256_hex(installed_exe, installed_hash) &&
                        lstrcmpA(source_hash, installed_hash) == 0;

    if (identical)
    {
        int32_t svc_installed = 0;
        int32_t running = 0;
        int32_t auto_start = 0;
        int32_t owned = 0;
        (void)reach_deploy_retriever_query_state(&svc_installed, &running, &auto_start, &owned,
                                                 root_dir);
        if (svc_installed && !enable_service && auto_start)
        {
            (void)reach_deploy_retriever_install(installed_exe, 0, user_sid);
        }
        else if (!svc_installed && enable_service)
        {
            if (reach_deploy_retriever_install(installed_exe, 1, user_sid) == REACH_OK)
            {
                (void)reach_deploy_retriever_start();
            }
        }
        return REACH_DEPLOY_SWAP_OK;
    }

    *out_changed = 1;
    (void)reach_deploy_retriever_stop(REACH_DEPLOY_SERVICE_STOP_TIMEOUT_MS);

    wchar_t retriever_new[REACH_DEPLOY_PATH_CAPACITY] = {};
    wchar_t retriever_old[REACH_DEPLOY_PATH_CAPACITY] = {};
    wchar_t staged_exe[REACH_DEPLOY_PATH_CAPACITY] = {};
    reach_deploy_join(retriever_new, REACH_DEPLOY_PATH_CAPACITY, root_dir,
                      REACH_DEPLOY_RETRIEVER_NEW_DIR_NAME);
    reach_deploy_join(retriever_old, REACH_DEPLOY_PATH_CAPACITY, root_dir,
                      REACH_DEPLOY_RETRIEVER_OLD_DIR_NAME);
    reach_deploy_join(staged_exe, REACH_DEPLOY_PATH_CAPACITY, retriever_new,
                      REACH_DEPLOY_RETRIEVER_EXE_NAME);

    reach_deploy_remove_tree_checked(retriever_new);
    if (!CreateDirectoryW(retriever_new, nullptr) ||
        !CopyFileW(source_retriever_exe, staged_exe, FALSE))
    {
        reach_log_error("retriever swap failed reason=stage");
        reach_deploy_remove_tree(retriever_new);
        return REACH_DEPLOY_SWAP_FAILED;
    }

    int32_t old_existed = GetFileAttributesW(retriever_dir) != INVALID_FILE_ATTRIBUTES;
    if (old_existed)
    {
        reach_deploy_remove_tree_checked(retriever_old);
        if (!MoveFileExW(retriever_dir, retriever_old, MOVEFILE_REPLACE_EXISTING))
        {
            reach_log_error("retriever swap locked reason=retriever_old");
            reach_deploy_remove_tree(retriever_new);
            return REACH_DEPLOY_SWAP_LOCKED;
        }
    }

    if (!MoveFileExW(retriever_new, retriever_dir, MOVEFILE_REPLACE_EXISTING))
    {
        reach_log_error("retriever swap failed reason=move_new");
        reach_deploy_restore_retriever_old(retriever_dir, retriever_old, old_existed);
        reach_deploy_remove_tree(retriever_new);
        return REACH_DEPLOY_SWAP_FAILED;
    }

    if (reach_deploy_retriever_install(installed_exe, enable_service, user_sid) != REACH_OK)
    {
        reach_log_error("retriever swap failed reason=service_install");
        reach_deploy_restore_retriever_old(retriever_dir, retriever_old, old_existed);
        return REACH_DEPLOY_SWAP_FAILED;
    }

    if (enable_service)
    {
        if (reach_deploy_retriever_start() != REACH_OK)
        {
            reach_log_error("retriever swap failed reason=service_start");
            reach_deploy_restore_retriever_old(retriever_dir, retriever_old, old_existed);
            return REACH_DEPLOY_SWAP_FAILED;
        }
    }

    return REACH_DEPLOY_SWAP_OK;
}

reach_deploy_swap_status reach_deploy_rollback_app(const wchar_t *root_dir)
{
    if (root_dir == nullptr || root_dir[0] == 0)
    {
        return REACH_DEPLOY_SWAP_FAILED;
    }

    wchar_t app[REACH_DEPLOY_PATH_CAPACITY] = {};
    wchar_t app_old[REACH_DEPLOY_PATH_CAPACITY] = {};
    wchar_t app_broken[REACH_DEPLOY_PATH_CAPACITY] = {};
    wchar_t old_exe[REACH_DEPLOY_PATH_CAPACITY] = {};
    reach_deploy_join(app, REACH_DEPLOY_PATH_CAPACITY, root_dir, REACH_DEPLOY_APP_DIR_NAME);
    reach_deploy_join(app_old, REACH_DEPLOY_PATH_CAPACITY, root_dir, REACH_DEPLOY_APP_OLD_DIR_NAME);
    reach_deploy_join(app_broken, REACH_DEPLOY_PATH_CAPACITY, root_dir,
                      REACH_DEPLOY_APP_BROKEN_DIR_NAME);
    reach_deploy_join(old_exe, REACH_DEPLOY_PATH_CAPACITY, app_old, REACH_DEPLOY_REACH_EXE_NAME);

    if (!reach_deploy_file_usable(old_exe))
    {
        reach_log_error("rollback refused reason=no_app_old");
        return REACH_DEPLOY_SWAP_FAILED;
    }

    (void)reach_deploy_stop_all_reach(0, REACH_DEPLOY_SHUTDOWN_TIMEOUT_MS);

    reach_deploy_remove_tree_checked(app_broken);
    if (GetFileAttributesW(app_broken) != INVALID_FILE_ATTRIBUTES)
    {
        reach_log_error("rollback failed reason=app_broken_locked");
        return REACH_DEPLOY_SWAP_FAILED;
    }

    int32_t app_exists = GetFileAttributesW(app) != INVALID_FILE_ATTRIBUTES;
    if (app_exists && !MoveFileExW(app, app_broken, MOVEFILE_REPLACE_EXISTING))
    {
        reach_log_error("rollback failed reason=app_move");
        return REACH_DEPLOY_SWAP_FAILED;
    }

    if (!MoveFileExW(app_old, app, MOVEFILE_REPLACE_EXISTING))
    {
        reach_log_error("rollback failed reason=app_old_move");
        if (app_exists)
        {
            (void)MoveFileExW(app_broken, app, MOVEFILE_REPLACE_EXISTING);
        }
        return REACH_DEPLOY_SWAP_FAILED;
    }

    reach_deploy_remove_tree(app_broken);
    return REACH_DEPLOY_SWAP_OK;
}