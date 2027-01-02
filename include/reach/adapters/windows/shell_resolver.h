#ifndef REACH_ADAPTERS_WINDOWS_SHELL_RESOLVER_H
#define REACH_ADAPTERS_WINDOWS_SHELL_RESOLVER_H

#include <windows.h>
#include <shobjidl.h>

struct __declspec(uuid("de25675a-72de-44b4-9373-05170450c140")) reach_shell_resolver : IUnknown
{
    virtual HRESULT STDMETHODCALLTYPE shortcut(IShellItem *, PWSTR *) = 0;
    virtual HRESULT STDMETHODCALLTYPE shortcut_object(IShellLinkW *, IShellItem *, PWSTR *) = 0;
    virtual HRESULT STDMETHODCALLTYPE window_id(HWND, PWSTR *, BOOL *, BOOL *, BOOL *) = 0;
    virtual HRESULT STDMETHODCALLTYPE process_id(DWORD, PWSTR *, BOOL *, BOOL *, BOOL *) = 0;
    virtual HRESULT STDMETHODCALLTYPE process_shortcut(DWORD, IShellItem **) = 0;
    virtual HRESULT STDMETHODCALLTYPE best_shortcut(PCWSTR, IShellItem **) = 0;
    virtual HRESULT STDMETHODCALLTYPE best_for_path(PCWSTR, IShellItem **, PWSTR *) = 0;
};
static constexpr CLSID reach_resolver_class = {
    0x660b90c8, 0x73a9, 0x4b58, {0x8c, 0xae, 0x35, 0x5b, 0x7f, 0x55, 0x34, 0x1b}};

#endif
