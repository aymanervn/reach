#include "reach/adapters/windows/system_adapters.h"
#include "window_management/window_focus_win32.h"

#include <windows.h>

struct reach_input_language
{
    HWINEVENTHOOK hook;
    reach_input_language_changed_callback callback;
    void *user;
};

static reach_input_language reach_input_language_instance = {};

static HKL reach_input_language_layout(reach_window_id foreground_window)
{
    HWND window = reinterpret_cast<HWND>(foreground_window);
    DWORD thread = window != nullptr ? reach_window_input_thread(window) : 0;
    return GetKeyboardLayout(thread);
}

static reach_result reach_input_language_get_state(reach_input_language *language,
                                                   reach_window_id foreground_window,
                                                   reach_input_language_state *out_state)
{
    if (language == nullptr || out_state == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }

    *out_state = {};

    HKL layout = reach_input_language_layout(foreground_window);
    if (layout == nullptr)
    {
        return REACH_ERROR;
    }

    LANGID language_id = LOWORD(reinterpret_cast<UINT_PTR>(layout));
    LCID locale = MAKELCID(language_id, SORT_DEFAULT);

    wchar_t code[9] = {};
    if (GetLocaleInfoW(locale, LOCALE_SISO639LANGNAME, code, 9) == 0)
    {
        return REACH_ERROR;
    }

    for (size_t index = 0; index < 8 && code[index] != 0; ++index)
    {
        wchar_t character = code[index];
        if (character >= L'a' && character <= L'z')
        {
            character = (wchar_t)(character - L'a' + L'A');
        }
        out_state->code[index] = (uint16_t)character;
    }
    out_state->layout_id = (uint32_t)(UINT_PTR)layout;
    return REACH_OK;
}

static reach_result reach_input_language_cycle_next(reach_input_language *language,
                                                    reach_window_id foreground_window)
{
    if (language == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }

    HWND window = reinterpret_cast<HWND>(foreground_window);
    if (window == nullptr)
    {
        return REACH_ERROR;
    }

    return PostMessageW(window, WM_INPUTLANGCHANGEREQUEST, INPUTLANGCHANGE_FORWARD, 0)
               ? REACH_OK
               : REACH_ERROR;
}

static void CALLBACK reach_input_language_window_created(HWINEVENTHOOK hook, DWORD event, HWND hwnd,
                                                         LONG object_id, LONG child_id,
                                                         DWORD thread, DWORD time)
{
    (void)hook;
    (void)child_id;
    (void)thread;
    (void)time;

    reach_input_language *language = &reach_input_language_instance;
    if (event != EVENT_OBJECT_CREATE || object_id != OBJID_WINDOW || hwnd == nullptr ||
        language->callback == nullptr)
    {
        return;
    }

    wchar_t class_name[16] = {};
    if (GetClassNameW(hwnd, class_name, 16) > 0 && wcscmp(class_name, L"MSCTFIME UI") == 0)
    {
        language->callback(language->user);
    }
}

static reach_result
reach_input_language_start_watching(reach_input_language *language,
                                    reach_input_language_changed_callback callback, void *user)
{
    if (language == nullptr || callback == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }

    language->callback = callback;
    language->user = user;
    if (language->hook == nullptr)
    {
        language->hook = SetWinEventHook(EVENT_OBJECT_CREATE, EVENT_OBJECT_CREATE, nullptr,
                                         reach_input_language_window_created, 0, 0,
                                         WINEVENT_OUTOFCONTEXT | WINEVENT_SKIPOWNPROCESS);
    }
    return language->hook != nullptr ? REACH_OK : REACH_ERROR;
}

static void reach_input_language_stop_watching(reach_input_language *language)
{
    if (language == nullptr)
    {
        return;
    }

    if (language->hook != nullptr)
    {
        UnhookWinEvent(language->hook);
        language->hook = nullptr;
    }
    language->callback = nullptr;
    language->user = nullptr;
}

static void reach_input_language_destroy(reach_input_language *language)
{
    reach_input_language_stop_watching(language);
}

reach_result reach_windows_create_input_language(reach_input_language_port *out_port)
{
    if (out_port == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }

    *out_port = {};
    out_port->language = &reach_input_language_instance;
    out_port->ops.get_state = reach_input_language_get_state;
    out_port->ops.cycle_next = reach_input_language_cycle_next;
    out_port->ops.start_watching = reach_input_language_start_watching;
    out_port->ops.stop_watching = reach_input_language_stop_watching;
    out_port->ops.destroy = reach_input_language_destroy;
    return REACH_OK;
}
