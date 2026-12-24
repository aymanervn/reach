#include "reach/adapters/windows/package_identity.h"

#include <windows.h>
#include <wincrypt.h>
#include <ncrypt.h>
#include <shlwapi.h>
#include <softpub.h>
#include <wintrust.h>
#include <unknwn.h>

#include <winrt/base.h>
#include <winrt/Windows.ApplicationModel.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Management.Deployment.h>

#include <cstdio>
#include <cwchar>
#include <string>
#include <thread>

namespace deployment = winrt::Windows::Management::Deployment;

static const wchar_t *REACH_IDENTITY_PACKAGE_FILE = L"reach_identity.msix";
static const wchar_t *REACH_IDENTITY_PACKAGE_NAME = L"Reach.Shell.Identity";
static const wchar_t *REACH_IDENTITY_SUBJECT = L"CN=Reach Local Identity";
static const wchar_t *REACH_IDENTITY_STORE = L"TrustedPeople";
static const DWORD REACH_IDENTITY_KEY_BITS = 2048;
static const WORD REACH_IDENTITY_VALID_YEARS = 10;
static const DWORD REACH_IDENTITY_URL_CAPACITY = 2084;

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

static int32_t reach_identity_package_path(const wchar_t *install_dir, wchar_t *path, size_t count)
{
    return install_dir != nullptr &&
           swprintf_s(path, count, L"%ls\\%ls", install_dir, REACH_IDENTITY_PACKAGE_FILE) > 0;
}

static int32_t reach_identity_file_url(const wchar_t *path, std::wstring *url)
{
    wchar_t buffer[REACH_IDENTITY_URL_CAPACITY] = {};
    DWORD length = REACH_IDENTITY_URL_CAPACITY;
    if (FAILED(UrlCreateFromPathW(path, buffer, &length, URL_ESCAPE_AS_UTF8)))
    {
        return 0;
    }
    *url = buffer;
    return 1;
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

static int32_t reach_identity_cert_is_ours(PCCERT_CONTEXT cert)
{
    wchar_t subject[256] = {};
    if (CertNameToStrW(X509_ASN_ENCODING, &cert->pCertInfo->Subject, CERT_X500_NAME_STR, subject,
                       256) <= 1)
    {
        return 0;
    }
    return lstrcmpW(subject, REACH_IDENTITY_SUBJECT) == 0;
}

static HCERTSTORE reach_identity_open_machine_store(void)
{
    return CertOpenStore(CERT_STORE_PROV_SYSTEM_W, 0, 0,
                         CERT_SYSTEM_STORE_LOCAL_MACHINE | CERT_STORE_OPEN_EXISTING_FLAG,
                         REACH_IDENTITY_STORE);
}

static reach_result reach_identity_remove_certificates(HCERTSTORE store)
{
    reach_result result = REACH_OK;
    PCCERT_CONTEXT cert = nullptr;
    while ((cert = CertEnumCertificatesInStore(store, cert)) != nullptr)
    {
        if (!reach_identity_cert_is_ours(cert))
        {
            continue;
        }
        PCCERT_CONTEXT doomed = CertDuplicateCertificateContext(cert);
        if (!CertDeleteCertificateFromStore(doomed))
        {
            reach_identity_log(1, "certificate remove failed", HRESULT_FROM_WIN32(GetLastError()));
            result = REACH_ERROR;
        }
    }
    return result;
}

static PCCERT_CONTEXT reach_identity_create_certificate(NCRYPT_KEY_HANDLE key,
                                                        const wchar_t *container)
{
    BYTE name_buffer[256] = {};
    DWORD name_size = sizeof(name_buffer);
    if (!CertStrToNameW(X509_ASN_ENCODING, REACH_IDENTITY_SUBJECT, CERT_X500_NAME_STR, nullptr,
                        name_buffer, &name_size, nullptr))
    {
        return nullptr;
    }
    CERT_NAME_BLOB subject = {name_size, name_buffer};

    LPSTR usages[] = {const_cast<LPSTR>(szOID_PKIX_KP_CODE_SIGNING)};
    CERT_ENHKEY_USAGE usage = {1, usages};
    BYTE usage_buffer[64] = {};
    DWORD usage_size = sizeof(usage_buffer);
    if (!CryptEncodeObject(X509_ASN_ENCODING, X509_ENHANCED_KEY_USAGE, &usage, usage_buffer,
                           &usage_size))
    {
        return nullptr;
    }
    CERT_EXTENSION extension = {
        const_cast<LPSTR>(szOID_ENHANCED_KEY_USAGE), FALSE, {usage_size, usage_buffer}};
    CERT_EXTENSIONS extensions = {1, &extension};

    CRYPT_KEY_PROV_INFO provider = {};
    provider.pwszContainerName = const_cast<LPWSTR>(container);
    provider.pwszProvName = const_cast<LPWSTR>(MS_KEY_STORAGE_PROVIDER);

    CRYPT_ALGORITHM_IDENTIFIER algorithm = {const_cast<LPSTR>(szOID_RSA_SHA256RSA), {}};

    SYSTEMTIME start = {};
    GetSystemTime(&start);
    SYSTEMTIME end = start;
    end.wYear = static_cast<WORD>(end.wYear + REACH_IDENTITY_VALID_YEARS);
    if (end.wMonth == 2 && end.wDay == 29)
    {
        end.wDay = 28;
    }

    return CertCreateSelfSignCertificate(key, &subject, 0, &provider, &algorithm, &start, &end,
                                         &extensions);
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

reach_result reach_windows_identity_sign_and_trust(const wchar_t *install_dir)
{
    wchar_t package_path[MAX_PATH] = {};
    if (!reach_identity_package_path(install_dir, package_path, MAX_PATH) ||
        GetFileAttributesW(package_path) == INVALID_FILE_ATTRIBUTES)
    {
        reach_identity_log(1, "package file missing", HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND));
        return REACH_ERROR;
    }

    HCERTSTORE store = reach_identity_open_machine_store();
    if (store == nullptr)
    {
        reach_identity_log(1, "trusted people store open failed",
                           HRESULT_FROM_WIN32(GetLastError()));
        return REACH_ERROR;
    }
    (void)reach_identity_remove_certificates(store);

    GUID guid = {};
    wchar_t container[64] = L"Reach.Identity.";
    if (FAILED(CoCreateGuid(&guid)) ||
        StringFromGUID2(guid, container + wcslen(container),
                        static_cast<int>(64 - wcslen(container))) == 0)
    {
        CertCloseStore(store, 0);
        return REACH_ERROR;
    }

    reach_result result = REACH_ERROR;
    NCRYPT_PROV_HANDLE provider = 0;
    NCRYPT_KEY_HANDLE key = 0;
    PCCERT_CONTEXT cert = nullptr;
    SECURITY_STATUS status = NCryptOpenStorageProvider(&provider, MS_KEY_STORAGE_PROVIDER, 0);
    if (status == ERROR_SUCCESS)
    {
        status = NCryptCreatePersistedKey(provider, &key, BCRYPT_RSA_ALGORITHM, container, 0, 0);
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
    else if ((cert = reach_identity_create_certificate(key, container)) == nullptr)
    {
        reach_identity_log(1, "certificate creation failed", HRESULT_FROM_WIN32(GetLastError()));
    }
    else if (!CertAddEncodedCertificateToStore(store, X509_ASN_ENCODING, cert->pbCertEncoded,
                                               cert->cbCertEncoded, CERT_STORE_ADD_REPLACE_EXISTING,
                                               nullptr))
    {
        reach_identity_log(1, "certificate trust failed", HRESULT_FROM_WIN32(GetLastError()));
    }
    else
    {
        HRESULT signed_result = reach_identity_sign_package(package_path, cert);
        if (FAILED(signed_result))
        {
            reach_identity_log(1, "package signing failed", signed_result);
            (void)reach_identity_remove_certificates(store);
        }
        else
        {
            result = REACH_OK;
        }
    }

    if (cert != nullptr)
    {
        CertFreeCertificateContext(cert);
    }
    if (key != 0)
    {
        SECURITY_STATUS deleted = NCryptDeleteKey(key, 0);
        if (deleted != ERROR_SUCCESS)
        {
            reach_identity_log(1, "signing key delete failed", deleted);
            NCryptFreeObject(key);
            (void)reach_identity_remove_certificates(store);
            result = REACH_ERROR;
        }
    }
    if (provider != 0)
    {
        NCryptFreeObject(provider);
    }
    CertCloseStore(store, 0);
    if (result == REACH_OK)
    {
        reach_identity_log(0, "package signed and trusted", S_OK);
    }
    return result;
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

static void reach_identity_remove_registrations(deployment::PackageManager const &manager)
{
    for (auto const &package :
         manager.FindPackagesForUser(L"", REACH_IDENTITY_PACKAGE_NAME, REACH_IDENTITY_SUBJECT))
    {
        auto operation = manager.RemovePackageAsync(package.Id().FullName()).get();
        if (FAILED(operation.ExtendedErrorCode()))
        {
            reach_identity_log(1, "registration remove failed",
                               static_cast<HRESULT>(operation.ExtendedErrorCode()));
        }
    }
}

reach_result reach_windows_identity_register(const wchar_t *install_dir)
{
    wchar_t package_path[MAX_PATH] = {};
    std::wstring package_url;
    std::wstring folder_url;
    if (!reach_identity_package_path(install_dir, package_path, MAX_PATH) ||
        !reach_identity_file_url(package_path, &package_url) ||
        !reach_identity_file_url(install_dir, &folder_url))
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
                reach_identity_remove_registrations(manager);

                deployment::AddPackageOptions options;
                options.ExternalLocationUri(winrt::Windows::Foundation::Uri(folder_url));
                auto operation =
                    manager
                        .AddPackageByUriAsync(winrt::Windows::Foundation::Uri(package_url), options)
                        .get();
                if (FAILED(operation.ExtendedErrorCode()))
                {
                    reach_identity_log(1, "registration failed",
                                       static_cast<HRESULT>(operation.ExtendedErrorCode()));
                    result = REACH_ERROR;
                }
            }
            catch (winrt::hresult_error const &error)
            {
                reach_identity_log(1, "registration failed", static_cast<HRESULT>(error.code()));
                result = REACH_ERROR;
            }
        });

    if (result == REACH_OK)
    {
        reach_identity_log(0, "identity registered", S_OK);
    }
    return result;
}

static int32_t reach_identity_same_folder(const wchar_t *a, const wchar_t *b)
{
    wchar_t left[MAX_PATH] = {};
    wchar_t right[MAX_PATH] = {};
    if (wcscpy_s(left, a) != 0 || wcscpy_s(right, b) != 0)
    {
        return 0;
    }
    PathRemoveBackslashW(left);
    PathRemoveBackslashW(right);
    return lstrcmpiW(left, right) == 0;
}

static int32_t reach_identity_find_registration(const wchar_t *install_dir, int32_t same_folder)
{
    if (install_dir == nullptr)
    {
        return 0;
    }
    int32_t found = 0;
    reach_identity_on_mta(
        [&]()
        {
            try
            {
                deployment::PackageManager manager;
                for (auto const &package : manager.FindPackagesForUser(
                         L"", REACH_IDENTITY_PACKAGE_NAME, REACH_IDENTITY_SUBJECT))
                {
                    if (reach_identity_same_folder(package.EffectiveExternalPath().c_str(),
                                                   install_dir) == same_folder)
                    {
                        found = 1;
                    }
                }
            }
            catch (winrt::hresult_error const &error)
            {
                reach_identity_log(1, "registration query failed",
                                   static_cast<HRESULT>(error.code()));
            }
        });
    return found;
}

int32_t reach_windows_identity_registered(const wchar_t *install_dir)
{
    return reach_identity_find_registration(install_dir, 1);
}

int32_t reach_windows_identity_registered_elsewhere(const wchar_t *install_dir)
{
    return reach_identity_find_registration(install_dir, 0);
}

int32_t reach_windows_identity_signed(const wchar_t *install_dir)
{
    wchar_t package_path[MAX_PATH] = {};
    if (!reach_identity_package_path(install_dir, package_path, MAX_PATH))
    {
        return 0;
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
    data.dwStateAction = WTD_STATEACTION_CLOSE;
    (void)WinVerifyTrust(static_cast<HWND>(INVALID_HANDLE_VALUE), &action, &data);
    return verdict != TRUST_E_NOSIGNATURE && verdict != TRUST_E_SUBJECT_FORM_UNKNOWN &&
           verdict != TRUST_E_PROVIDER_UNKNOWN &&
           GetFileAttributesW(package_path) != INVALID_FILE_ATTRIBUTES;
}

reach_result reach_windows_identity_remove(void)
{
    reach_result result = REACH_OK;
    reach_identity_on_mta(
        [&]()
        {
            try
            {
                deployment::PackageManager manager;
                reach_identity_remove_registrations(manager);
            }
            catch (winrt::hresult_error const &error)
            {
                reach_identity_log(1, "registration remove failed",
                                   static_cast<HRESULT>(error.code()));
                result = REACH_ERROR;
            }
        });

    if (!reach_identity_process_elevated())
    {
        return result;
    }
    HCERTSTORE store = reach_identity_open_machine_store();
    if (store == nullptr)
    {
        return result;
    }
    if (reach_identity_remove_certificates(store) != REACH_OK)
    {
        result = REACH_ERROR;
    }
    CertCloseStore(store, 0);
    return result;
}
