#include "reach/adapters/windows/package_identity.h"

#include "reach_identity_package.h"

#include <windows.h>
#include <wincrypt.h>
#include <ncrypt.h>
#include <objbase.h>
#include <shlobj.h>
#include <shlwapi.h>
#include <softpub.h>
#include <sddl.h>
#include <wintrust.h>
#include <unknwn.h>
#include <appxpackaging.h>

#include <winrt/base.h>
#include <winrt/Windows.ApplicationModel.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Management.Deployment.h>

#include <array>
#include <cstddef>
#include <cstdio>
#include <cstring>
#include <cwchar>
#include <map>
#include <string>
#include <thread>
#include <vector>

namespace deployment = winrt::Windows::Management::Deployment;

static const wchar_t *REACH_IDENTITY_PACKAGE_FILE = L"reach_identity.msix";
static const wchar_t *REACH_IDENTITY_STORE = L"TrustedPeople";
static const char *REACH_IDENTITY_CERTIFICATE_OID = "2.25.1904024407";
static const unsigned char REACH_IDENTITY_MARKER_MAGIC[16] = {
    'R', 'e', 'a', 'c', 'h', 'I', 'd', 'e', 'n', 't', 'i', 't', 'y', 'V', '1', 0};
static const DWORD REACH_IDENTITY_KEY_BITS = 2048;
static const WORD REACH_IDENTITY_VALID_YEARS = 10;
static const size_t REACH_IDENTITY_PATH_CAPACITY = 1024;
static const size_t REACH_IDENTITY_URL_CAPACITY = 2084;

using reach_identity_hash = std::array<BYTE, 20>;

typedef struct reach_signer_file_info
{
    DWORD cbSize;
    LPCWSTR pwszFileName;
    HANDLE hFile;
} reach_signer_file_info;

typedef struct reach_signer_subject_info
{
    DWORD cbSize;
    DWORD *pdwIndex;
    DWORD dwSubjectChoice;
    reach_signer_file_info *pSignerFileInfo;
} reach_signer_subject_info;

typedef struct reach_signer_cert_store_info
{
    DWORD cbSize;
    PCCERT_CONTEXT pSigningCert;
    DWORD dwCertPolicy;
    HCERTSTORE hCertStore;
} reach_signer_cert_store_info;

typedef struct reach_signer_cert
{
    DWORD cbSize;
    DWORD dwCertChoice;
    reach_signer_cert_store_info *pCertStoreInfo;
    HWND hwnd;
} reach_signer_cert;

typedef struct reach_signer_signature_info
{
    DWORD cbSize;
    ALG_ID algidHash;
    DWORD dwAttrChoice;
    void *pAttrAuthcode;
    PCRYPT_ATTRIBUTES psAuthenticated;
    PCRYPT_ATTRIBUTES psUnauthenticated;
} reach_signer_signature_info;

typedef struct reach_signer_context
{
    DWORD cbSize;
    DWORD cbBlob;
    BYTE *pbBlob;
} reach_signer_context;

typedef struct reach_signer_sign_ex2_params
{
    DWORD dwFlags;
    reach_signer_subject_info *pSubjectInfo;
    reach_signer_cert *pSigningCert;
    reach_signer_signature_info *pSignatureInfo;
    void *pProviderInfo;
    DWORD dwTimestampFlags;
    PCSTR pszAlgorithmOid;
    PCWSTR pwszTimestampURL;
    PCRYPT_ATTRIBUTES pCryptAttrs;
    void *pSipData;
    reach_signer_context **pSignerContext;
    void *pCryptoPolicy;
    void *pReserved;
} reach_signer_sign_ex2_params;

typedef struct reach_appx_sip_client_data
{
    reach_signer_sign_ex2_params *pSignerParams;
    IUnknown *pAppxSipState;
} reach_appx_sip_client_data;

typedef HRESULT(WINAPI *reach_signer_sign_ex2_fn)(DWORD, reach_signer_subject_info *,
                                                  reach_signer_cert *,
                                                  reach_signer_signature_info *, void *, DWORD,
                                                  PCSTR, PCWSTR, PCRYPT_ATTRIBUTES, void *,
                                                  reach_signer_context **, void *, void *);
typedef HRESULT(WINAPI *reach_signer_free_context_fn)(reach_signer_context *);

static const DWORD REACH_SIGNER_SUBJECT_FILE = 1;
static const DWORD REACH_SIGNER_CERT_STORE = 2;
static const DWORD REACH_SIGNER_CERT_POLICY_CHAIN_NO_ROOT = 8;
static const DWORD REACH_SIGNER_NO_ATTR = 0;

static void reach_identity_log(int32_t error, const char *what, HRESULT code)
{
    char line[256] = {};
    snprintf(line, sizeof(line), "identity: %s hr=0x%08lX", what, static_cast<unsigned long>(code));
    if (error)
    {
        reach_log_error(line);
    }
    else
    {
        reach_log_info(line);
    }
}

template <typename Work> static void reach_identity_on_mta(Work work)
{
    std::thread worker(
        [&work]()
        {
            HRESULT com = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
            work();
            if (SUCCEEDED(com))
            {
                CoUninitialize();
            }
        });
    worker.join();
}

static int32_t reach_identity_process_elevated(void)
{
    HANDLE token = nullptr;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token))
    {
        return 0;
    }
    TOKEN_ELEVATION elevation = {};
    DWORD size = 0;
    BOOL ok = GetTokenInformation(token, TokenElevation, &elevation, sizeof(elevation), &size);
    CloseHandle(token);
    return ok && elevation.TokenIsElevated != 0;
}

static int32_t reach_identity_package_path(const wchar_t *install_dir, wchar_t *path, size_t count)
{
    return install_dir != nullptr &&
           swprintf_s(path, count, L"%ls\\%ls", install_dir, REACH_IDENTITY_PACKAGE_FILE) > 0;
}

static int32_t reach_identity_is_app_subdir(const wchar_t *install_dir)
{
    if (install_dir == nullptr)
    {
        return 0;
    }
    size_t length = wcslen(install_dir);
    return length >= 4 && _wcsicmp(install_dir + length - 4, L"\\app") == 0;
}

static int32_t reach_identity_sibling_package_path(const wchar_t *install_dir, wchar_t *path,
                                                   size_t count, int32_t create_dir)
{
    if (!reach_identity_is_app_subdir(install_dir))
    {
        return 0;
    }
    wchar_t parent[REACH_IDENTITY_PATH_CAPACITY] = {};
    size_t length = wcslen(install_dir) - 4;
    if (length == 0 || length >= REACH_IDENTITY_PATH_CAPACITY)
    {
        return 0;
    }
    wcsncpy_s(parent, REACH_IDENTITY_PATH_CAPACITY, install_dir, length);
    wchar_t identity_dir[REACH_IDENTITY_PATH_CAPACITY] = {};
    if (swprintf_s(identity_dir, REACH_IDENTITY_PATH_CAPACITY, L"%ls\\identity", parent) <= 0)
    {
        return 0;
    }
    if (create_dir)
    {
        (void)CreateDirectoryW(identity_dir, nullptr);
    }
    return swprintf_s(path, count, L"%ls\\%ls", identity_dir, REACH_IDENTITY_PACKAGE_FILE) > 0;
}

static int32_t reach_identity_resolve_package_path(const wchar_t *install_dir, wchar_t *path,
                                                   size_t count)
{
    wchar_t sibling[REACH_IDENTITY_PATH_CAPACITY] = {};
    if (reach_identity_sibling_package_path(install_dir, sibling, REACH_IDENTITY_PATH_CAPACITY,
                                            0) &&
        GetFileAttributesW(sibling) != INVALID_FILE_ATTRIBUTES)
    {
        wcsncpy_s(path, count, sibling, _TRUNCATE);
        return 1;
    }
    return reach_identity_package_path(install_dir, path, count);
}

static int32_t reach_identity_target_package_path(const wchar_t *install_dir, wchar_t *path,
                                                  size_t count)
{
    if (reach_identity_sibling_package_path(install_dir, path, count, 1))
    {
        return 1;
    }
    return reach_identity_package_path(install_dir, path, count);
}

static CRYPT_HASH_BLOB reach_identity_hash_blob(const reach_identity_hash &hash)
{
    CRYPT_HASH_BLOB blob = {};
    blob.cbData = static_cast<DWORD>(hash.size());
    blob.pbData = const_cast<BYTE *>(hash.data());
    return blob;
}

static PCCERT_CONTEXT reach_identity_find_certificate(HCERTSTORE store,
                                                      const reach_identity_hash &hash)
{
    CRYPT_HASH_BLOB blob = reach_identity_hash_blob(hash);
    return CertFindCertificateInStore(store, X509_ASN_ENCODING | PKCS_7_ASN_ENCODING, 0,
                                      CERT_FIND_SHA1_HASH, &blob, nullptr);
}

static int32_t reach_identity_staging_create(wchar_t *directory, wchar_t *package, size_t count)
{
    PWSTR program_data = nullptr;
    if (FAILED(
            SHGetKnownFolderPath(FOLDERID_ProgramData, KF_FLAG_DEFAULT, nullptr, &program_data)) ||
        program_data == nullptr)
    {
        reach_identity_log(1, "staging folder lookup failed", E_FAIL);
        return 0;
    }
    GUID guid = {};
    wchar_t guid_text[64] = {};
    int written =
        FAILED(CoCreateGuid(&guid)) ||
                StringFromGUID2(guid, guid_text,
                                static_cast<int>(sizeof(guid_text) / sizeof(wchar_t))) == 0
            ? 0
            : swprintf_s(directory, count, L"%ls\\ReachIdentity.%ls", program_data, guid_text);
    CoTaskMemFree(program_data);
    if (written <= 0)
    {
        return 0;
    }
    PSECURITY_DESCRIPTOR descriptor = nullptr;
    if (!ConvertStringSecurityDescriptorToSecurityDescriptorW(
            L"D:P(A;OICI;GA;;;SY)(A;OICI;GA;;;BA)", SDDL_REVISION_1, &descriptor, nullptr))
    {
        reach_identity_log(1, "staging security failed", HRESULT_FROM_WIN32(GetLastError()));
        return 0;
    }
    SECURITY_ATTRIBUTES attributes = {sizeof(attributes), descriptor, FALSE};
    BOOL created = CreateDirectoryW(directory, &attributes);
    DWORD error = GetLastError();
    LocalFree(descriptor);
    if (!created)
    {
        reach_identity_log(1, "staging folder failed", HRESULT_FROM_WIN32(error));
        return 0;
    }
    return swprintf_s(package, count, L"%ls\\reach_identity.msix", directory) > 0;
}

static void reach_identity_staging_remove(const wchar_t *directory, const wchar_t *package)
{
    if (package != nullptr && package[0] != 0)
    {
        DeleteFileW(package);
    }
    if (directory != nullptr && directory[0] != 0)
    {
        RemoveDirectoryW(directory);
    }
}

static int32_t reach_identity_write_file(const wchar_t *path, const unsigned char *data,
                                         size_t size)
{
    HANDLE file =
        CreateFileW(path, GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE)
    {
        reach_identity_log(1, "package staging open failed", HRESULT_FROM_WIN32(GetLastError()));
        return 0;
    }
    size_t written_total = 0;
    bool ok = true;
    while (written_total < size)
    {
        DWORD chunk = static_cast<DWORD>(size - written_total > 0x40000000u ? 0x40000000u
                                                                            : size - written_total);
        DWORD written = 0;
        if (!WriteFile(file, data + written_total, chunk, &written, nullptr) || written == 0)
        {
            reach_identity_log(1, "package staging write failed",
                               HRESULT_FROM_WIN32(GetLastError()));
            ok = false;
            break;
        }
        written_total += written;
    }
    if (ok && !FlushFileBuffers(file))
    {
        reach_identity_log(1, "package staging flush failed", HRESULT_FROM_WIN32(GetLastError()));
        ok = false;
    }
    CloseHandle(file);
    return ok;
}

static std::string reach_identity_normalized_path_utf8(const wchar_t *path)
{
    if (path == nullptr)
    {
        return std::string();
    }
    wchar_t full[REACH_IDENTITY_PATH_CAPACITY] = {};
    DWORD length =
        GetFullPathNameW(path, static_cast<DWORD>(REACH_IDENTITY_PATH_CAPACITY), full, nullptr);
    if (length == 0 || length >= REACH_IDENTITY_PATH_CAPACITY)
    {
        if (wcsncpy_s(full, path, _TRUNCATE) != 0)
        {
            return std::string();
        }
    }
    PathRemoveBackslashW(full);
    std::wstring normalized(full);
    for (wchar_t &character : normalized)
    {
        if (character >= L'A' && character <= L'Z')
        {
            character = static_cast<wchar_t>(character - L'A' + L'a');
        }
    }
    if (normalized.empty())
    {
        return std::string();
    }
    int bytes =
        WideCharToMultiByte(CP_UTF8, 0, normalized.c_str(), static_cast<int>(normalized.size()),
                            nullptr, 0, nullptr, nullptr);
    if (bytes <= 0)
    {
        return std::string();
    }
    std::string result(static_cast<size_t>(bytes), '\0');
    WideCharToMultiByte(CP_UTF8, 0, normalized.c_str(), static_cast<int>(normalized.size()),
                        result.data(), bytes, nullptr, nullptr);
    return result;
}

static int32_t reach_identity_same_folder(const wchar_t *left, const wchar_t *right)
{
    std::string left_normalized = reach_identity_normalized_path_utf8(left);
    std::string right_normalized = reach_identity_normalized_path_utf8(right);
    return !left_normalized.empty() && left_normalized == right_normalized;
}

static int32_t reach_identity_stream_read(IStream *stream, size_t limit,
                                          std::vector<unsigned char> *out)
{
    out->clear();
    unsigned char buffer[8192] = {};
    for (;;)
    {
        ULONG read = 0;
        HRESULT result = stream->Read(buffer, sizeof(buffer), &read);
        if (FAILED(result) || read > sizeof(buffer))
        {
            return 0;
        }
        if (read > 0)
        {
            if (out->size() >= limit || read > limit - out->size())
            {
                return 0;
            }
            out->insert(out->end(), buffer, buffer + read);
        }
        if (read == 0 || result == S_FALSE)
        {
            return 1;
        }
    }
}

static int32_t reach_identity_file_size(IAppxFile *file, size_t *out_size)
{
    UINT64 size = 0;
    if (FAILED(file->GetSize(&size)) || size > static_cast<UINT64>(static_cast<size_t>(-1)))
    {
        return 0;
    }
    *out_size = static_cast<size_t>(size);
    return 1;
}

static int32_t reach_identity_read_manifest(IAppxPackageReader *reader, int32_t use_file_size,
                                            size_t limit, std::vector<unsigned char> *out)
{
    IAppxFile *file = nullptr;
    if (FAILED(reader->GetFootprintFile(APPX_FOOTPRINT_FILE_TYPE_MANIFEST, &file)) ||
        file == nullptr)
    {
        return 0;
    }
    size_t bound = limit;
    int32_t ok = !use_file_size || reach_identity_file_size(file, &bound);
    if (ok)
    {
        IStream *stream = nullptr;
        ok = SUCCEEDED(file->GetStream(&stream)) && stream != nullptr &&
             reach_identity_stream_read(stream, bound, out) &&
             (!use_file_size || out->size() == bound);
        if (stream != nullptr)
        {
            stream->Release();
        }
    }
    file->Release();
    return ok;
}

template <typename Work>
static int32_t reach_identity_walk_payload(IAppxPackageReader *reader, Work work)
{
    IAppxFilesEnumerator *enumerator = nullptr;
    if (FAILED(reader->GetPayloadFiles(&enumerator)) || enumerator == nullptr)
    {
        return 0;
    }
    int32_t ok = 1;
    BOOL has_current = FALSE;
    if (FAILED(enumerator->GetHasCurrent(&has_current)))
    {
        ok = 0;
    }
    while (ok && has_current)
    {
        IAppxFile *file = nullptr;
        LPWSTR name = nullptr;
        IStream *stream = nullptr;
        if (FAILED(enumerator->GetCurrent(&file)) || file == nullptr ||
            FAILED(file->GetName(&name)) || name == nullptr || FAILED(file->GetStream(&stream)) ||
            stream == nullptr)
        {
            ok = 0;
        }
        else if (!work(file, name, stream))
        {
            ok = 0;
        }
        if (stream != nullptr)
        {
            stream->Release();
        }
        if (name != nullptr)
        {
            CoTaskMemFree(name);
        }
        if (file != nullptr)
        {
            file->Release();
        }
        if (ok)
        {
            has_current = FALSE;
            if (FAILED(enumerator->MoveNext(&has_current)))
            {
                ok = 0;
            }
        }
    }
    enumerator->Release();
    return ok;
}

static int32_t
reach_identity_read_payload_map(IAppxPackageReader *reader,
                                std::map<std::wstring, std::vector<unsigned char>> *out)
{
    return reach_identity_walk_payload(
        reader,
        [out](IAppxFile *file, const wchar_t *name, IStream *stream) -> bool
        {
            size_t size = 0;
            if (!reach_identity_file_size(file, &size))
            {
                return false;
            }
            std::vector<unsigned char> data;
            if (!reach_identity_stream_read(stream, size, &data) || data.size() != size)
            {
                return false;
            }
            std::wstring key(name);
            if (out->find(key) != out->end())
            {
                return false;
            }
            (*out)[std::move(key)] = std::move(data);
            return true;
        });
}

static int32_t
reach_identity_payload_matches(IAppxPackageReader *reader,
                               const std::map<std::wstring, std::vector<unsigned char>> &embedded)
{
    std::map<std::wstring, bool> seen;
    int32_t ok = reach_identity_walk_payload(
        reader,
        [&](IAppxFile *, const wchar_t *name, IStream *stream) -> bool
        {
            std::wstring key(name);
            auto expected = embedded.find(key);
            if (expected == embedded.end() || seen.find(key) != seen.end())
            {
                return false;
            }
            std::vector<unsigned char> data;
            if (!reach_identity_stream_read(stream, expected->second.size(), &data) ||
                data != expected->second)
            {
                return false;
            }
            seen[key] = true;
            return true;
        });
    return ok && seen.size() == embedded.size();
}

static int32_t reach_identity_package_payload_matches(const wchar_t *package_path)
{
    int32_t matched = 0;
    reach_identity_on_mta(
        [&]()
        {
            IStream *embedded_stream = nullptr;
            IStream *package_stream = nullptr;
            IAppxFactory *factory = nullptr;
            IAppxPackageReader *embedded_reader = nullptr;
            IAppxPackageReader *package_reader = nullptr;
            embedded_stream = SHCreateMemStream(reach_identity_package_bytes,
                                                static_cast<UINT>(reach_identity_package_size));
            if (embedded_stream == nullptr ||
                FAILED(SHCreateStreamOnFileEx(package_path, STGM_READ | STGM_SHARE_DENY_WRITE,
                                              FILE_ATTRIBUTE_NORMAL, FALSE, nullptr,
                                              &package_stream)) ||
                FAILED(CoCreateInstance(CLSID_AppxFactory, nullptr, CLSCTX_INPROC_SERVER,
                                        IID_PPV_ARGS(&factory))) ||
                FAILED(factory->CreatePackageReader(embedded_stream, &embedded_reader)) ||
                FAILED(factory->CreatePackageReader(package_stream, &package_reader)))
            {
                reach_identity_log(1, "package comparison open failed", E_FAIL);
            }
            else
            {
                std::vector<unsigned char> embedded_manifest;
                std::vector<unsigned char> package_manifest;
                std::map<std::wstring, std::vector<unsigned char>> embedded_payload;
                matched = reach_identity_read_manifest(embedded_reader, 1, 0, &embedded_manifest) &&
                          reach_identity_read_payload_map(embedded_reader, &embedded_payload) &&
                          reach_identity_read_manifest(package_reader, 0, embedded_manifest.size(),
                                                       &package_manifest) &&
                          package_manifest == embedded_manifest &&
                          reach_identity_payload_matches(package_reader, embedded_payload);
            }
            if (package_reader != nullptr)
            {
                package_reader->Release();
            }
            if (embedded_reader != nullptr)
            {
                embedded_reader->Release();
            }
            if (factory != nullptr)
            {
                factory->Release();
            }
            if (package_stream != nullptr)
            {
                package_stream->Release();
            }
            if (embedded_stream != nullptr)
            {
                embedded_stream->Release();
            }
        });
    return matched;
}

static int32_t reach_identity_certificate_hash(PCCERT_CONTEXT cert, reach_identity_hash *out_hash)
{
    DWORD length = static_cast<DWORD>(out_hash->size());
    return CertGetCertificateContextProperty(cert, CERT_SHA1_HASH_PROP_ID, out_hash->data(),
                                             &length) &&
           length == static_cast<DWORD>(out_hash->size());
}

static int32_t reach_identity_read_marker_string(const std::vector<unsigned char> &data,
                                                 size_t *offset, std::string *out)
{
    size_t start = *offset;
    while (*offset < data.size() && data[*offset] != 0)
    {
        ++(*offset);
    }
    if (*offset >= data.size())
    {
        return 0;
    }
    out->assign(reinterpret_cast<const char *>(data.data() + start), *offset - start);
    ++(*offset);
    return 1;
}

static int32_t reach_identity_parse_marker(PCCERT_CONTEXT cert, std::string *out_install_dir)
{
    PCERT_EXTENSION extension = CertFindExtension(
        REACH_IDENTITY_CERTIFICATE_OID, cert->pCertInfo->cExtension, cert->pCertInfo->rgExtension);
    if (extension == nullptr || extension->Value.cbData < sizeof(REACH_IDENTITY_MARKER_MAGIC))
    {
        return 0;
    }
    std::vector<unsigned char> data(extension->Value.pbData,
                                    extension->Value.pbData + extension->Value.cbData);
    if (memcmp(data.data(), REACH_IDENTITY_MARKER_MAGIC, sizeof(REACH_IDENTITY_MARKER_MAGIC)) != 0)
    {
        return 0;
    }
    size_t offset = sizeof(REACH_IDENTITY_MARKER_MAGIC);
    std::string name;
    std::string publisher;
    std::string install_dir;
    if (!reach_identity_read_marker_string(data, &offset, &name) ||
        !reach_identity_read_marker_string(data, &offset, &publisher) ||
        !reach_identity_read_marker_string(data, &offset, &install_dir))
    {
        return 0;
    }
    if (offset != data.size() || name != reach_identity_package_name ||
        publisher != reach_identity_package_publisher)
    {
        return 0;
    }
    if (out_install_dir != nullptr)
    {
        *out_install_dir = install_dir;
    }
    return 1;
}

static LONG reach_identity_verify_package(const wchar_t *package_path, PCCERT_CONTEXT *out_signer)
{
    if (out_signer != nullptr)
    {
        *out_signer = nullptr;
    }
    WINTRUST_FILE_INFO file = {};
    file.cbStruct = sizeof(file);
    file.pcwszFilePath = package_path;
    GUID action = WINTRUST_ACTION_GENERIC_VERIFY_V2;
    WINTRUST_DATA data = {};
    data.cbStruct = sizeof(data);
    data.dwUIChoice = WTD_UI_NONE;
    data.fdwRevocationChecks = WTD_REVOKE_NONE;
    data.dwUnionChoice = WTD_CHOICE_FILE;
    data.pFile = &file;
    data.dwStateAction = WTD_STATEACTION_VERIFY;
    LONG verdict = WinVerifyTrust(static_cast<HWND>(INVALID_HANDLE_VALUE), &action, &data);
    if (out_signer != nullptr && data.hWVTStateData != nullptr)
    {
        CRYPT_PROVIDER_DATA *provider = WTHelperProvDataFromStateData(data.hWVTStateData);
        CRYPT_PROVIDER_SGNR *signer =
            provider != nullptr ? WTHelperGetProvSignerFromChain(provider, 0, FALSE, 0) : nullptr;
        if (signer != nullptr && signer->csCertChain > 0 && signer->pasCertChain != nullptr &&
            signer->pasCertChain[0].pCert != nullptr)
        {
            *out_signer = CertDuplicateCertificateContext(signer->pasCertChain[0].pCert);
        }
    }
    data.dwStateAction = WTD_STATEACTION_CLOSE;
    (void)WinVerifyTrust(static_cast<HWND>(INVALID_HANDLE_VALUE), &action, &data);
    return verdict;
}

static int32_t reach_identity_build_marker(const std::string &install_dir,
                                           std::vector<unsigned char> *out)
{
    out->insert(out->end(), REACH_IDENTITY_MARKER_MAGIC,
                REACH_IDENTITY_MARKER_MAGIC + sizeof(REACH_IDENTITY_MARKER_MAGIC));
    auto append_string = [&](const char *text)
    { out->insert(out->end(), text, text + strlen(text) + 1); };
    append_string(reach_identity_package_name);
    append_string(reach_identity_package_publisher);
    append_string(install_dir.c_str());
    return 1;
}

static PCCERT_CONTEXT reach_identity_create_certificate(NCRYPT_KEY_HANDLE key,
                                                        const std::string &install_dir)
{
    wchar_t subject_text[256] = {};
    if (MultiByteToWideChar(CP_UTF8, 0, reach_identity_package_publisher, -1, subject_text,
                            static_cast<int>(sizeof(subject_text) / sizeof(wchar_t))) == 0)
    {
        return nullptr;
    }
    BYTE name_buffer[512] = {};
    DWORD name_size = sizeof(name_buffer);
    if (!CertStrToNameW(X509_ASN_ENCODING, subject_text, CERT_X500_NAME_STR, nullptr, name_buffer,
                        &name_size, nullptr))
    {
        return nullptr;
    }
    CERT_NAME_BLOB subject = {name_size, name_buffer};

    LPSTR usages[] = {const_cast<LPSTR>(szOID_PKIX_KP_CODE_SIGNING)};
    CERT_ENHKEY_USAGE usage = {1, usages};
    BYTE usage_buffer[128] = {};
    DWORD usage_size = sizeof(usage_buffer);
    if (!CryptEncodeObject(X509_ASN_ENCODING, X509_ENHANCED_KEY_USAGE, &usage, usage_buffer,
                           &usage_size))
    {
        return nullptr;
    }
    std::vector<unsigned char> marker;
    reach_identity_build_marker(install_dir, &marker);
    CERT_EXTENSION extensions_array[2] = {};
    extensions_array[0].pszObjId = const_cast<LPSTR>(szOID_ENHANCED_KEY_USAGE);
    extensions_array[0].fCritical = FALSE;
    extensions_array[0].Value.cbData = usage_size;
    extensions_array[0].Value.pbData = usage_buffer;
    extensions_array[1].pszObjId = const_cast<LPSTR>(REACH_IDENTITY_CERTIFICATE_OID);
    extensions_array[1].fCritical = FALSE;
    extensions_array[1].Value.cbData = static_cast<DWORD>(marker.size());
    extensions_array[1].Value.pbData = marker.data();
    CERT_EXTENSIONS extensions = {2, extensions_array};
    CRYPT_ALGORITHM_IDENTIFIER algorithm = {const_cast<LPSTR>(szOID_RSA_SHA256RSA), {}};

    SYSTEMTIME start = {};
    GetSystemTime(&start);
    SYSTEMTIME end = start;
    end.wYear = static_cast<WORD>(end.wYear + REACH_IDENTITY_VALID_YEARS);
    if (end.wMonth == 2 && end.wDay == 29)
    {
        end.wDay = 28;
    }

    PCCERT_CONTEXT cert =
        CertCreateSelfSignCertificate(key, &subject, CERT_CREATE_SELFSIGN_NO_KEY_INFO, nullptr,
                                      &algorithm, &start, &end, &extensions);
    if (cert == nullptr)
    {
        return nullptr;
    }
    if (!CertSetCertificateContextProperty(cert, CERT_NCRYPT_KEY_HANDLE_PROP_ID, 0,
                                           reinterpret_cast<const void *>(key)))
    {
        CertFreeCertificateContext(cert);
        return nullptr;
    }
    return cert;
}

static HRESULT reach_identity_sign_package(const wchar_t *package_path, PCCERT_CONTEXT cert)
{
    HMODULE mssign = LoadLibraryExW(L"mssign32.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (mssign == nullptr)
    {
        return HRESULT_FROM_WIN32(GetLastError());
    }
    auto sign = reinterpret_cast<reach_signer_sign_ex2_fn>(GetProcAddress(mssign, "SignerSignEx2"));
    auto free_context = reinterpret_cast<reach_signer_free_context_fn>(
        GetProcAddress(mssign, "SignerFreeSignerContext"));
    if (sign == nullptr || free_context == nullptr)
    {
        FreeLibrary(mssign);
        return HRESULT_FROM_WIN32(ERROR_PROC_NOT_FOUND);
    }

    reach_signer_file_info file = {sizeof(file), package_path, nullptr};
    DWORD index = 0;
    reach_signer_subject_info subject = {sizeof(subject), &index, REACH_SIGNER_SUBJECT_FILE, &file};
    reach_signer_cert_store_info store_info = {sizeof(store_info), cert,
                                               REACH_SIGNER_CERT_POLICY_CHAIN_NO_ROOT, nullptr};
    reach_signer_cert signer = {sizeof(signer), REACH_SIGNER_CERT_STORE, &store_info, nullptr};
    reach_signer_signature_info signature = {sizeof(signature), CALG_SHA_256, REACH_SIGNER_NO_ATTR,
                                             nullptr,           nullptr,      nullptr};
    reach_signer_context *context = nullptr;
    reach_signer_sign_ex2_params params = {};
    params.pSubjectInfo = &subject;
    params.pSigningCert = &signer;
    params.pSignatureInfo = &signature;
    params.pSignerContext = &context;
    reach_appx_sip_client_data sip = {&params, nullptr};
    params.pSipData = &sip;

    HRESULT result = sign(0, &subject, &signer, &signature, nullptr, 0, nullptr, nullptr, nullptr,
                          &sip, &context, nullptr, nullptr);
    if (sip.pAppxSipState != nullptr)
    {
        sip.pAppxSipState->Release();
    }
    if (context != nullptr)
    {
        free_context(context);
    }
    FreeLibrary(mssign);
    return result;
}

static HCERTSTORE reach_identity_open_machine_store(int32_t read_only)
{
    DWORD flags = CERT_SYSTEM_STORE_LOCAL_MACHINE | CERT_STORE_OPEN_EXISTING_FLAG;
    if (read_only)
    {
        flags |= CERT_STORE_READONLY_FLAG;
    }
    return CertOpenStore(CERT_STORE_PROV_SYSTEM_W, 0, 0, flags, REACH_IDENTITY_STORE);
}

static int32_t reach_identity_delete_certificate_hash(HCERTSTORE store,
                                                      const reach_identity_hash &hash)
{
    PCCERT_CONTEXT found = reach_identity_find_certificate(store, hash);
    if (found == nullptr)
    {
        return 1;
    }
    if (!CertDeleteCertificateFromStore(found))
    {
        reach_identity_log(1, "certificate remove failed", HRESULT_FROM_WIN32(GetLastError()));
        return 0;
    }
    return 1;
}

static int32_t reach_identity_machine_trusted(const reach_identity_hash &hash)
{
    HCERTSTORE store = reach_identity_open_machine_store(1);
    if (store == nullptr)
    {
        reach_identity_log(1, "trusted people store open failed",
                           HRESULT_FROM_WIN32(GetLastError()));
        return 0;
    }
    PCCERT_CONTEXT found = reach_identity_find_certificate(store, hash);
    int32_t found_trusted = found != nullptr ? 1 : 0;
    if (found != nullptr)
    {
        CertFreeCertificateContext(found);
    }
    CertCloseStore(store, 0);
    return found_trusted;
}

static int32_t reach_identity_package_signer(const wchar_t *package_path,
                                             const std::string &normalized_install_dir,
                                             const reach_identity_hash *expected_hash,
                                             int32_t require_trust, reach_identity_hash *out_hash)
{
    PCCERT_CONTEXT signer = nullptr;
    LONG verdict = reach_identity_verify_package(package_path, &signer);
    int32_t ok = 0;
    if (signer != nullptr)
    {
        reach_identity_hash hash = {};
        std::string marker_install_dir;
        ok = reach_identity_certificate_hash(signer, &hash) &&
             reach_identity_parse_marker(signer, &marker_install_dir) &&
             marker_install_dir == normalized_install_dir &&
             (expected_hash == nullptr || hash == *expected_hash) &&
             (!require_trust || verdict == ERROR_SUCCESS);
        if (ok && out_hash != nullptr)
        {
            *out_hash = hash;
        }
        CertFreeCertificateContext(signer);
    }
    return ok;
}

int32_t reach_windows_identity_machine_ready(const wchar_t *install_dir)
{
    wchar_t package_path[REACH_IDENTITY_PATH_CAPACITY] = {};
    if (!reach_identity_resolve_package_path(install_dir, package_path,
                                             REACH_IDENTITY_PATH_CAPACITY) ||
        GetFileAttributesW(package_path) == INVALID_FILE_ATTRIBUTES)
    {
        return 0;
    }
    std::string normalized_install_dir = reach_identity_normalized_path_utf8(install_dir);
    if (normalized_install_dir.empty())
    {
        return 0;
    }
    reach_identity_hash signer_hash = {};
    if (!reach_identity_package_signer(package_path, normalized_install_dir, nullptr, 1,
                                       &signer_hash) ||
        !reach_identity_machine_trusted(signer_hash))
    {
        return 0;
    }
    return reach_identity_package_payload_matches(package_path);
}

static HRESULT reach_identity_sign_staged(const wchar_t *staged_path,
                                          const std::string &normalized_install_dir,
                                          reach_identity_hash *out_hash,
                                          std::vector<BYTE> *out_encoded)
{
    NCRYPT_PROV_HANDLE provider = 0;
    NCRYPT_KEY_HANDLE key = 0;
    PCCERT_CONTEXT cert = nullptr;
    HRESULT result = E_FAIL;
    SECURITY_STATUS status = NCryptOpenStorageProvider(&provider, MS_KEY_STORAGE_PROVIDER, 0);
    if (status == ERROR_SUCCESS)
    {
        status = NCryptCreatePersistedKey(provider, &key, BCRYPT_RSA_ALGORITHM, nullptr, 0, 0);
    }
    if (status == ERROR_SUCCESS)
    {
        DWORD bits = REACH_IDENTITY_KEY_BITS;
        status = NCryptSetProperty(key, NCRYPT_LENGTH_PROPERTY, reinterpret_cast<PBYTE>(&bits),
                                   sizeof(bits), 0);
    }
    if (status == ERROR_SUCCESS)
    {
        status = NCryptFinalizeKey(key, 0);
    }
    if (status != ERROR_SUCCESS)
    {
        reach_identity_log(1, "key creation failed", status);
    }
    else if ((cert = reach_identity_create_certificate(key, normalized_install_dir)) == nullptr)
    {
        reach_identity_log(1, "certificate creation failed", HRESULT_FROM_WIN32(GetLastError()));
    }
    else if (!reach_identity_certificate_hash(cert, out_hash))
    {
        reach_identity_log(1, "certificate hash read failed", HRESULT_FROM_WIN32(GetLastError()));
    }
    else
    {
        out_encoded->assign(cert->pbCertEncoded, cert->pbCertEncoded + cert->cbCertEncoded);
        result = reach_identity_sign_package(staged_path, cert);
        if (FAILED(result))
        {
            reach_identity_log(1, "package signing failed", result);
        }
    }
    if (cert != nullptr)
    {
        CertFreeCertificateContext(cert);
    }
    if (key != 0)
    {
        (void)NCryptFreeObject(key);
    }
    if (provider != 0)
    {
        NCryptFreeObject(provider);
    }
    reach_identity_log(0, "signing private key released", S_OK);
    if (SUCCEEDED(result) &&
        !reach_identity_package_signer(staged_path, normalized_install_dir, out_hash, 0, nullptr))
    {
        reach_identity_log(1, "signed package signer mismatch", E_FAIL);
        result = E_FAIL;
    }
    return result;
}

static int32_t reach_identity_read_staged(const wchar_t *path, std::vector<unsigned char> *out)
{
    HANDLE file = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING,
                              FILE_ATTRIBUTE_NORMAL | FILE_FLAG_SEQUENTIAL_SCAN, nullptr);
    if (file == INVALID_HANDLE_VALUE)
    {
        reach_identity_log(1, "signed package open failed", HRESULT_FROM_WIN32(GetLastError()));
        return 0;
    }
    unsigned char buffer[8192] = {};
    int32_t ok = 1;
    for (;;)
    {
        DWORD read = 0;
        if (!ReadFile(file, buffer, sizeof(buffer), &read, nullptr))
        {
            reach_identity_log(1, "signed package read failed", HRESULT_FROM_WIN32(GetLastError()));
            ok = 0;
            break;
        }
        if (read == 0)
        {
            break;
        }
        out->insert(out->end(), buffer, buffer + read);
    }
    CloseHandle(file);
    return ok;
}

static int32_t reach_identity_replace_package(const wchar_t *install_dir,
                                              const wchar_t *package_path,
                                              const std::vector<unsigned char> &data)
{
    GUID guid = {};
    wchar_t guid_text[64] = {};
    if (FAILED(CoCreateGuid(&guid)) ||
        StringFromGUID2(guid, guid_text, static_cast<int>(sizeof(guid_text) / sizeof(wchar_t))) ==
            0)
    {
        return 0;
    }
    wchar_t temp_path[REACH_IDENTITY_PATH_CAPACITY] = {};
    if (swprintf_s(temp_path, L"%ls\\reach_identity.%ls.tmp", install_dir, guid_text) <= 0)
    {
        return 0;
    }
    HANDLE file = CreateFileW(temp_path, GENERIC_WRITE | DELETE, 0, nullptr, CREATE_NEW,
                              FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE)
    {
        reach_identity_log(1, "package install temp open failed",
                           HRESULT_FROM_WIN32(GetLastError()));
        return 0;
    }
    size_t written_total = 0;
    int32_t ok = 1;
    while (written_total < data.size())
    {
        DWORD chunk = static_cast<DWORD>(
            data.size() - written_total > 0x40000000u ? 0x40000000u : data.size() - written_total);
        DWORD written = 0;
        if (!WriteFile(file, data.data() + written_total, chunk, &written, nullptr) || written == 0)
        {
            reach_identity_log(1, "package install temp write failed",
                               HRESULT_FROM_WIN32(GetLastError()));
            ok = 0;
            break;
        }
        written_total += written;
    }
    if (ok && !FlushFileBuffers(file))
    {
        reach_identity_log(1, "package install temp flush failed",
                           HRESULT_FROM_WIN32(GetLastError()));
        ok = 0;
    }
    if (ok)
    {
        size_t name_length = wcslen(package_path);
        size_t rename_size =
            offsetof(FILE_RENAME_INFO, FileName) + (name_length + 1) * sizeof(wchar_t);
        std::vector<unsigned char> rename_buffer(rename_size, 0);
        FILE_RENAME_INFO *rename = reinterpret_cast<FILE_RENAME_INFO *>(rename_buffer.data());
        rename->ReplaceIfExists = TRUE;
        rename->RootDirectory = nullptr;
        rename->FileNameLength = static_cast<DWORD>(name_length * sizeof(wchar_t));
        memcpy(rename->FileName, package_path, name_length * sizeof(wchar_t));
        if (!SetFileInformationByHandle(file, FileRenameInfo, rename_buffer.data(),
                                        static_cast<DWORD>(rename_buffer.size())))
        {
            reach_identity_log(1, "signed package install failed",
                               HRESULT_FROM_WIN32(GetLastError()));
            ok = 0;
        }
    }
    CloseHandle(file);
    if (!ok)
    {
        DeleteFileW(temp_path);
    }
    return ok;
}

reach_result reach_windows_identity_provision_machine(const wchar_t *install_dir)
{
    if (install_dir == nullptr || install_dir[0] == 0)
    {
        return REACH_INVALID_ARGUMENT;
    }
    if (!reach_identity_process_elevated())
    {
        reach_identity_log(1, "machine provisioning requires elevation", E_ACCESSDENIED);
        return REACH_ERROR;
    }
    if (reach_windows_identity_machine_ready(install_dir))
    {
        reach_identity_log(0, "existing signed package reused", S_OK);
        return REACH_OK;
    }
    std::string normalized_install_dir = reach_identity_normalized_path_utf8(install_dir);
    wchar_t package_path[REACH_IDENTITY_PATH_CAPACITY] = {};
    wchar_t staging_dir[REACH_IDENTITY_PATH_CAPACITY] = {};
    wchar_t staged_path[REACH_IDENTITY_PATH_CAPACITY] = {};
    if (normalized_install_dir.empty() ||
        !reach_identity_target_package_path(install_dir, package_path,
                                            REACH_IDENTITY_PATH_CAPACITY) ||
        !reach_identity_staging_create(staging_dir, staged_path, REACH_IDENTITY_PATH_CAPACITY))
    {
        return REACH_ERROR;
    }
    reach_result result = REACH_ERROR;
    if (!reach_identity_write_file(staged_path, reach_identity_package_bytes,
                                   reach_identity_package_size))
    {
        reach_identity_staging_remove(staging_dir, staged_path);
        return REACH_ERROR;
    }

    reach_identity_hash cert_hash = {};
    std::vector<BYTE> cert_encoded;
    if (FAILED(reach_identity_sign_staged(staged_path, normalized_install_dir, &cert_hash,
                                          &cert_encoded)))
    {
        reach_identity_staging_remove(staging_dir, staged_path);
        return REACH_ERROR;
    }

    HCERTSTORE store = reach_identity_open_machine_store(0);
    if (store == nullptr)
    {
        reach_identity_log(1, "trusted people store open failed",
                           HRESULT_FROM_WIN32(GetLastError()));
        reach_identity_staging_remove(staging_dir, staged_path);
        return REACH_ERROR;
    }
    int32_t added_certificate = 0;
    PCCERT_CONTEXT existing = reach_identity_find_certificate(store, cert_hash);
    if (existing != nullptr)
    {
        CertFreeCertificateContext(existing);
    }
    else
    {
        PCCERT_CONTEXT added = nullptr;
        if (!CertAddEncodedCertificateToStore(store, X509_ASN_ENCODING, cert_encoded.data(),
                                              static_cast<DWORD>(cert_encoded.size()),
                                              CERT_STORE_ADD_REPLACE_EXISTING, &added))
        {
            reach_identity_log(1, "certificate trust failed", HRESULT_FROM_WIN32(GetLastError()));
        }
        else
        {
            added_certificate = 1;
            if (added != nullptr)
            {
                CertFreeCertificateContext(added);
            }
        }
    }

    PCCERT_CONTEXT trusted = reach_identity_find_certificate(store, cert_hash);
    int32_t trusted_present = trusted != nullptr ? 1 : 0;
    if (trusted != nullptr)
    {
        CertFreeCertificateContext(trusted);
    }
    reach_identity_hash trusted_hash = {};
    if (trusted_present &&
        reach_identity_package_signer(staged_path, normalized_install_dir, &cert_hash, 1,
                                      &trusted_hash) &&
        trusted_hash == cert_hash && reach_identity_package_payload_matches(staged_path))
    {
        std::vector<unsigned char> signed_bytes;
        if (reach_identity_read_staged(staged_path, &signed_bytes) &&
            reach_identity_replace_package(install_dir, package_path, signed_bytes))
        {
            result = REACH_OK;
        }
    }
    else
    {
        reach_identity_log(1, "signed package verification failed", E_FAIL);
    }
    if (result != REACH_OK && added_certificate)
    {
        (void)reach_identity_delete_certificate_hash(store, cert_hash);
    }
    CertCloseStore(store, 0);
    reach_identity_staging_remove(staging_dir, staged_path);
    if (result == REACH_OK)
    {
        (void)reach_windows_identity_cleanup(install_dir);
        reach_identity_log(0, "package signed and trusted", S_OK);
    }
    return result;
}

static std::wstring reach_identity_wide(const char *text)
{
    std::wstring out;
    if (text == nullptr)
    {
        return out;
    }
    int length = MultiByteToWideChar(CP_UTF8, 0, text, -1, nullptr, 0);
    if (length <= 1)
    {
        return out;
    }
    out.resize(static_cast<size_t>(length - 1));
    MultiByteToWideChar(CP_UTF8, 0, text, -1, out.data(), length);
    return out;
}

static int32_t reach_identity_file_url(const wchar_t *path, std::wstring *url)
{
    wchar_t buffer[REACH_IDENTITY_URL_CAPACITY] = {};
    DWORD length = static_cast<DWORD>(REACH_IDENTITY_URL_CAPACITY);
    if (FAILED(UrlCreateFromPathW(path, buffer, &length, URL_ESCAPE_AS_UTF8)))
    {
        return 0;
    }
    *url = buffer;
    return 1;
}

static int32_t
reach_identity_version_matches(winrt::Windows::ApplicationModel::PackageVersion const &version)
{
    return version.Major == reach_identity_package_version_major &&
           version.Minor == reach_identity_package_version_minor &&
           version.Build == reach_identity_package_version_build &&
           version.Revision == reach_identity_package_version_revision;
}

static winrt::Windows::ApplicationModel::Package
reach_identity_registration(deployment::PackageManager &manager)
{
    for (auto const &package :
         manager.FindPackagesForUser(L"", reach_identity_wide(reach_identity_package_name),
                                     reach_identity_wide(reach_identity_package_publisher)))
    {
        return package;
    }
    return nullptr;
}

static bool reach_identity_matches(const winrt::Windows::ApplicationModel::Package &package,
                                   const wchar_t *install_dir)
{
    return package && reach_identity_version_matches(package.Id().Version()) &&
           reach_identity_same_folder(package.EffectiveExternalPath().c_str(), install_dir);
}

static HRESULT reach_identity_add_package(deployment::PackageManager &manager,
                                          const std::wstring &package_url,
                                          const std::wstring &folder_url)
{
    try
    {
        deployment::AddPackageOptions options;
        options.ExternalLocationUri(winrt::Windows::Foundation::Uri(folder_url));
        auto operation =
            manager.AddPackageByUriAsync(winrt::Windows::Foundation::Uri(package_url), options)
                .get();
        HRESULT code = static_cast<HRESULT>(operation.ExtendedErrorCode());
        if (FAILED(code))
        {
            reach_identity_log(1, "registration failed", code);
        }
        return code;
    }
    catch (winrt::hresult_error const &error)
    {
        reach_identity_log(1, "registration failed", static_cast<HRESULT>(error.code()));
        return static_cast<HRESULT>(error.code());
    }
}

reach_result reach_windows_identity_register(const wchar_t *install_dir, int32_t allow_move,
                                             int32_t *move_deferred)
{
    if (move_deferred == nullptr || install_dir == nullptr || install_dir[0] == 0)
    {
        return REACH_INVALID_ARGUMENT;
    }
    *move_deferred = 0;
    if (!reach_windows_identity_machine_ready(install_dir))
    {
        reach_identity_log(1, "signed identity package not ready", E_FAIL);
        return REACH_ERROR;
    }
    wchar_t package_path[REACH_IDENTITY_PATH_CAPACITY] = {};
    std::wstring package_url;
    std::wstring folder_url;
    if (!reach_identity_resolve_package_path(install_dir, package_path,
                                             REACH_IDENTITY_PATH_CAPACITY) ||
        !reach_identity_file_url(package_path, &package_url) ||
        !reach_identity_file_url(install_dir, &folder_url))
    {
        reach_identity_log(1, "registration path failed", HRESULT_FROM_WIN32(GetLastError()));
        return REACH_INVALID_ARGUMENT;
    }

    reach_result result = REACH_OK;
    reach_identity_on_mta(
        [&]()
        {
            try
            {
                deployment::PackageManager manager;
                auto current = reach_identity_registration(manager);
                if (reach_identity_matches(current, install_dir))
                {
                    return;
                }
                std::wstring previous;
                if (current && reach_identity_version_matches(current.Id().Version()))
                {
                    previous = current.EffectiveExternalPath().c_str();
                    if (previous.empty() || !allow_move)
                    {
                        *move_deferred = 1;
                        result = REACH_ERROR;
                        return;
                    }
                    auto removed = manager.RemovePackageAsync(current.Id().FullName()).get();
                    winrt::check_hresult(removed.ExtendedErrorCode());
                }
                HRESULT added = reach_identity_add_package(manager, package_url, folder_url);
                if (FAILED(added))
                {
                    if (!previous.empty() &&
                        reach_windows_identity_machine_ready(previous.c_str()) &&
                        reach_identity_resolve_package_path(previous.c_str(), package_path,
                                                            REACH_IDENTITY_PATH_CAPACITY) &&
                        reach_identity_file_url(package_path, &package_url) &&
                        reach_identity_file_url(previous.c_str(), &folder_url))
                    {
                        HRESULT restored =
                            reach_identity_add_package(manager, package_url, folder_url);
                        reach_identity_log(FAILED(restored), "previous registration restore",
                                           restored);
                    }
                    result = REACH_ERROR;
                    return;
                }
                if (!reach_identity_matches(reach_identity_registration(manager), install_dir))
                {
                    reach_identity_log(1, "registration verification failed", E_FAIL);
                    result = REACH_ERROR;
                    return;
                }
                reach_identity_log(0, "identity registered", S_OK);
            }
            catch (winrt::hresult_error const &error)
            {
                reach_identity_log(1, "registration failed", static_cast<HRESULT>(error.code()));
                result = REACH_ERROR;
            }
        });
    return result;
}

reach_result reach_windows_identity_reregister(const wchar_t *install_dir)
{
    if (install_dir == nullptr || install_dir[0] == 0)
    {
        return REACH_INVALID_ARGUMENT;
    }
    if (!reach_windows_identity_machine_ready(install_dir))
    {
        reach_identity_log(1, "signed identity package not ready", E_FAIL);
        return REACH_ERROR;
    }

    wchar_t package_path[REACH_IDENTITY_PATH_CAPACITY] = {};
    std::wstring package_url;
    std::wstring folder_url;
    if (!reach_identity_resolve_package_path(install_dir, package_path,
                                             REACH_IDENTITY_PATH_CAPACITY) ||
        !reach_identity_file_url(package_path, &package_url) ||
        !reach_identity_file_url(install_dir, &folder_url))
    {
        reach_identity_log(1, "reregistration path failed", HRESULT_FROM_WIN32(GetLastError()));
        return REACH_INVALID_ARGUMENT;
    }

    reach_result result = REACH_OK;
    reach_identity_on_mta(
        [&]()
        {
            try
            {
                deployment::PackageManager manager;
                auto current = reach_identity_registration(manager);
                if (current)
                {
                    auto removed = manager.RemovePackageAsync(current.Id().FullName()).get();
                    winrt::check_hresult(removed.ExtendedErrorCode());
                }
                HRESULT added = reach_identity_add_package(manager, package_url, folder_url);
                if (FAILED(added))
                {
                    result = REACH_ERROR;
                    return;
                }
                if (!reach_identity_matches(reach_identity_registration(manager), install_dir))
                {
                    reach_identity_log(1, "reregistration verification failed", E_FAIL);
                    result = REACH_ERROR;
                    return;
                }
                reach_identity_log(0, "identity reregistered", S_OK);
            }
            catch (winrt::hresult_error const &error)
            {
                reach_identity_log(1, "reregistration failed", static_cast<HRESULT>(error.code()));
                result = REACH_ERROR;
            }
        });
    return result;
}

static int32_t reach_identity_hash_present(const std::vector<reach_identity_hash> &hashes,
                                           const reach_identity_hash &hash)
{
    for (reach_identity_hash const &entry : hashes)
    {
        if (entry == hash)
        {
            return 1;
        }
    }
    return 0;
}

static int32_t reach_identity_collect_marked(HCERTSTORE store, const std::string &install_dir,
                                             const reach_identity_hash *active_hash,
                                             int32_t has_active,
                                             std::vector<reach_identity_hash> *out_hashes)
{
    PCCERT_CONTEXT cert = nullptr;
    for (;;)
    {
        SetLastError(ERROR_SUCCESS);
        cert = CertEnumCertificatesInStore(store, cert);
        if (cert == nullptr)
        {
            DWORD error = GetLastError();
            return error == ERROR_SUCCESS || error == CRYPT_E_NOT_FOUND ||
                           error == ERROR_NO_MORE_FILES
                       ? 1
                       : 0;
        }
        std::string marker_install_dir;
        if (!reach_identity_parse_marker(cert, &marker_install_dir) ||
            marker_install_dir != install_dir)
        {
            continue;
        }
        reach_identity_hash cert_hash = {};
        if (!reach_identity_certificate_hash(cert, &cert_hash))
        {
            continue;
        }
        if (has_active && cert_hash == *active_hash)
        {
            continue;
        }
        if (!reach_identity_hash_present(*out_hashes, cert_hash))
        {
            out_hashes->push_back(cert_hash);
        }
    }
}

static reach_result reach_identity_delete_hashes(HCERTSTORE store,
                                                 const std::vector<reach_identity_hash> &hashes)
{
    reach_result result = REACH_OK;
    for (reach_identity_hash const &hash : hashes)
    {
        if (!reach_identity_delete_certificate_hash(store, hash))
        {
            result = REACH_ERROR;
        }
    }
    return result;
}

reach_result reach_windows_identity_cleanup(const wchar_t *install_dir)
{
    if (install_dir == nullptr || install_dir[0] == 0)
    {
        return REACH_INVALID_ARGUMENT;
    }
    if (!reach_identity_process_elevated())
    {
        return REACH_ERROR;
    }
    wchar_t package_path[REACH_IDENTITY_PATH_CAPACITY] = {};
    std::string normalized = reach_identity_normalized_path_utf8(install_dir);
    if (normalized.empty() || !reach_identity_resolve_package_path(install_dir, package_path,
                                                                   REACH_IDENTITY_PATH_CAPACITY))
    {
        return REACH_INVALID_ARGUMENT;
    }
    reach_identity_hash active = {};
    if (!reach_identity_package_signer(package_path, normalized, nullptr, 1, &active) ||
        !reach_identity_machine_trusted(active))
    {
        reach_identity_log(0, "stale identity cleanup skipped", S_OK);
        return REACH_OK;
    }
    HCERTSTORE store = reach_identity_open_machine_store(0);
    if (store == nullptr)
    {
        reach_identity_log(1, "trusted people store open failed",
                           HRESULT_FROM_WIN32(GetLastError()));
        return REACH_ERROR;
    }
    std::vector<reach_identity_hash> hashes;
    reach_result result = reach_identity_collect_marked(store, normalized, &active, 1, &hashes)
                              ? reach_identity_delete_hashes(store, hashes)
                              : REACH_ERROR;
    CertCloseStore(store, 0);
    return result;
}

reach_result reach_windows_identity_remove(const wchar_t *install_dir)
{
    if (install_dir == nullptr || install_dir[0] == 0)
    {
        return REACH_INVALID_ARGUMENT;
    }
    reach_result result = REACH_OK;
    reach_identity_on_mta(
        [&]()
        {
            try
            {
                deployment::PackageManager manager;
                auto registered = reach_identity_registration(manager);
                if (registered && reach_identity_same_folder(
                                      registered.EffectiveExternalPath().c_str(), install_dir))
                {
                    auto removed = manager.RemovePackageAsync(registered.Id().FullName()).get();
                    winrt::check_hresult(removed.ExtendedErrorCode());
                }
            }
            catch (winrt::hresult_error const &error)
            {
                reach_identity_log(1, "registration remove failed",
                                   static_cast<HRESULT>(error.code()));
                result = REACH_ERROR;
            }
        });

    if (!reach_identity_process_elevated() || result != REACH_OK)
    {
        return result;
    }
    std::string normalized = reach_identity_normalized_path_utf8(install_dir);
    if (normalized.empty())
    {
        return REACH_INVALID_ARGUMENT;
    }
    HCERTSTORE store = reach_identity_open_machine_store(0);
    if (store == nullptr)
    {
        reach_identity_log(1, "trusted people store open failed",
                           HRESULT_FROM_WIN32(GetLastError()));
        return REACH_ERROR;
    }
    std::vector<reach_identity_hash> hashes;
    if (!reach_identity_collect_marked(store, normalized, nullptr, 0, &hashes) ||
        reach_identity_delete_hashes(store, hashes) != REACH_OK)
    {
        result = REACH_ERROR;
    }
    CertCloseStore(store, 0);
    return result;
}
