#include "hotkeys.h"
#include "touchpad.h"

#include "../../adapters/windows/window_management/reach_service_shared_state_win32.h"

#include <stddef.h>
#include <stdint.h>
#include <windows.h>

struct reach_helper_hotkey_state
{
    HHOOK hook;
    HWINEVENTHOOK desktop_switch_hook;
    HANDLE thread;
    DWORD thread_id;

    int32_t alt_down;
    int32_t shift_down;
    int32_t alt_tab_active;

    int32_t left_win_down;
    int32_t right_win_down;
    int32_t windows_tap_armed;
    int32_t game_mode;

    uint64_t captured_win_chord_keys;
};

struct reach_helper_key_event
{
    uint32_t key;
    DWORD vk;
    int32_t down;
    int32_t up;
};

enum reach_helper_key_decision
{
    REACH_HELPER_KEY_CONTINUE = 0,
    REACH_HELPER_KEY_PASS = 1,
    REACH_HELPER_KEY_CONSUME = 2,
};

static reach_helper_hotkey_state g_hotkeys;
static reach_helper_hotkey_callbacks g_callbacks;

void reach_helper_hotkeys_configure(const reach_helper_hotkey_callbacks *callbacks)
{
    if (callbacks != nullptr)
    {
        g_callbacks = *callbacks;
    }
    else
    {
        g_callbacks = {};
    }
}

static LRESULT reach_helper_pass_key_event(int code, WPARAM wparam, LPARAM lparam)
{
    return CallNextHookEx(g_hotkeys.hook, code, wparam, lparam);
}

static int32_t reach_helper_is_key_down_message(WPARAM message)
{
    return message == WM_KEYDOWN || message == WM_SYSKEYDOWN;
}

static int32_t reach_helper_is_key_up_message(WPARAM message)
{
    return message == WM_KEYUP || message == WM_SYSKEYUP;
}

static int32_t reach_helper_virtual_key_down(int virtual_key)
{
    return (GetAsyncKeyState(virtual_key) & 0x8000) != 0;
}

static int32_t reach_helper_physical_alt_down(void)
{
    return reach_helper_virtual_key_down(VK_MENU) || reach_helper_virtual_key_down(VK_LMENU) ||
           reach_helper_virtual_key_down(VK_RMENU);
}

static uint32_t reach_helper_hotkey_key_from_vk(DWORD vk)
{
    switch (vk)
    {
    case VK_MENU:
    case VK_LMENU:
    case VK_RMENU:
        return REACH_SERVICE_HOTKEY_ALT;

    case VK_SHIFT:
    case VK_LSHIFT:
    case VK_RSHIFT:
        return REACH_SERVICE_HOTKEY_SHIFT;

    case VK_TAB:
        return REACH_SERVICE_HOTKEY_TAB;

    case VK_ESCAPE:
        return REACH_SERVICE_HOTKEY_ESCAPE;

    case VK_LWIN:
        return REACH_SERVICE_HOTKEY_LEFT_WIN;

    case VK_RWIN:
        return REACH_SERVICE_HOTKEY_RIGHT_WIN;

    default:
        for (size_t index = 0; index < REACH_SERVICE_WIN_CHORD_COUNT; ++index)
        {
            if (REACH_SERVICE_WIN_CHORDS[index].virtual_key == vk)
            {
                return REACH_SERVICE_WIN_CHORDS[index].hotkey;
            }
        }
        return 0;
    }
}

static int32_t reach_helper_hotkey_is_windows_key(uint32_t key)
{
    return key == REACH_SERVICE_HOTKEY_LEFT_WIN || key == REACH_SERVICE_HOTKEY_RIGHT_WIN;
}

static int32_t reach_helper_hotkey_is_modifier(uint32_t key)
{
    return key == REACH_SERVICE_HOTKEY_ALT || key == REACH_SERVICE_HOTKEY_SHIFT ||
           key == REACH_SERVICE_HOTKEY_LEFT_WIN || key == REACH_SERVICE_HOTKEY_RIGHT_WIN;
}

static int32_t reach_helper_windows_key_down(void)
{
    return g_hotkeys.left_win_down || g_hotkeys.right_win_down;
}

static void reach_helper_update_modifier_state(uint32_t key, int32_t pressed)
{
    switch (key)
    {
    case REACH_SERVICE_HOTKEY_ALT:
        g_hotkeys.alt_down = pressed;
        break;

    case REACH_SERVICE_HOTKEY_SHIFT:
        g_hotkeys.shift_down = pressed;
        break;

    case REACH_SERVICE_HOTKEY_LEFT_WIN:
        g_hotkeys.left_win_down = pressed;
        break;

    case REACH_SERVICE_HOTKEY_RIGHT_WIN:
        g_hotkeys.right_win_down = pressed;
        break;

    default:
        break;
    }
}

static void reach_helper_reconcile_modifier_state(void)
{
    g_hotkeys.alt_down = reach_helper_physical_alt_down();
    g_hotkeys.shift_down = reach_helper_virtual_key_down(VK_SHIFT) ||
                           reach_helper_virtual_key_down(VK_LSHIFT) ||
                           reach_helper_virtual_key_down(VK_RSHIFT);
    g_hotkeys.left_win_down = reach_helper_virtual_key_down(VK_LWIN);
    g_hotkeys.right_win_down = reach_helper_virtual_key_down(VK_RWIN);
}

static uint32_t reach_helper_hotkey_modifiers(void)
{
    uint32_t modifiers = 0;

    if (g_hotkeys.alt_down)
    {
        modifiers |= REACH_SERVICE_MODIFIER_ALT;
    }
    if (g_hotkeys.shift_down)
    {
        modifiers |= REACH_SERVICE_MODIFIER_SHIFT;
    }
    if (g_hotkeys.left_win_down)
    {
        modifiers |= REACH_SERVICE_MODIFIER_LEFT_WIN;
    }
    if (g_hotkeys.right_win_down)
    {
        modifiers |= REACH_SERVICE_MODIFIER_RIGHT_WIN;
    }

    return modifiers;
}

static void reach_helper_append_hotkey(uint32_t key, uint32_t action, uint32_t modifiers)
{
    (void)reach_service_shared_append_hotkey(key, action, modifiers);
}

static uint64_t reach_helper_hotkey_bit(uint32_t key)
{
    return key < 64 ? (1ull << key) : 0;
}

static int32_t reach_helper_is_owned_win_chord_key(uint32_t key)
{
    return reach_service_find_win_chord(key, reach_helper_hotkey_modifiers()) != nullptr;
}

static int32_t reach_helper_captured_win_chord_key_down(uint32_t key)
{
    uint64_t bit = reach_helper_hotkey_bit(key);
    return bit != 0 && (g_hotkeys.captured_win_chord_keys & bit) != 0;
}

static void reach_helper_set_captured_win_chord_key(uint32_t key)
{
    uint64_t bit = reach_helper_hotkey_bit(key);
    if (bit != 0)
    {
        g_hotkeys.captured_win_chord_keys |= bit;
    }
}

static void reach_helper_clear_captured_win_chord_key(uint32_t key)
{
    uint64_t bit = reach_helper_hotkey_bit(key);
    if (bit != 0)
    {
        g_hotkeys.captured_win_chord_keys &= ~bit;
    }
}

static void reach_helper_cancel_alt_tab(void)
{
    if (g_hotkeys.alt_tab_active)
    {
        g_hotkeys.alt_tab_active = 0;
        reach_helper_append_hotkey(REACH_SERVICE_HOTKEY_ESCAPE, REACH_SERVICE_HOTKEY_PRESSED,
                                   reach_helper_hotkey_modifiers());
    }
}

static void CALLBACK reach_helper_hotkeys_desktop_switched(HWINEVENTHOOK hook, DWORD event,
                                                           HWND hwnd, LONG object, LONG child,
                                                           DWORD thread, DWORD time)
{
    (void)hook;
    (void)event;
    (void)hwnd;
    (void)object;
    (void)child;
    (void)thread;
    (void)time;
    reach_helper_touchpad_cancel_switch();
    reach_helper_cancel_alt_tab();
    g_hotkeys.windows_tap_armed = 0;
    g_hotkeys.captured_win_chord_keys = 0;
    reach_helper_reconcile_modifier_state();
}

static int32_t reach_helper_mouse_button_down(void)
{
    return ((GetAsyncKeyState(VK_LBUTTON) | GetAsyncKeyState(VK_RBUTTON)) & 0x8000) != 0;
}

static int32_t reach_helper_game_mode_active(void)
{
    return g_callbacks.game_mode_active != nullptr && g_callbacks.game_mode_active();
}

static reach_helper_key_decision
reach_helper_handle_captured_chord_key(const reach_helper_key_event *event)
{
    if (!reach_helper_captured_win_chord_key_down(event->key))
    {
        return REACH_HELPER_KEY_CONTINUE;
    }
    if (event->up)
    {
        reach_helper_clear_captured_win_chord_key(event->key);
    }
    return REACH_HELPER_KEY_CONSUME;
}

static reach_helper_key_decision
reach_helper_handle_game_mode_key(const reach_helper_key_event *event)
{
    const int32_t game_mode = reach_helper_game_mode_active();
    if (g_hotkeys.game_mode != game_mode)
    {
        g_hotkeys.game_mode = game_mode;
        g_hotkeys.windows_tap_armed = 0;
    }
    if (!game_mode)
    {
        return REACH_HELPER_KEY_CONTINUE;
    }

    if (event->key == REACH_SERVICE_HOTKEY_ALT ||
        (event->key == REACH_SERVICE_HOTKEY_SHIFT &&
         (g_hotkeys.alt_tab_active || reach_helper_physical_alt_down())) ||
        (event->key == REACH_SERVICE_HOTKEY_TAB &&
         (g_hotkeys.alt_tab_active || reach_helper_physical_alt_down())) ||
        (event->key == REACH_SERVICE_HOTKEY_ESCAPE &&
         (g_hotkeys.alt_tab_active || reach_helper_touchpad_switching())))
    {
        return REACH_HELPER_KEY_CONTINUE;
    }

    if (event->key == REACH_SERVICE_HOTKEY_SHIFT)
    {
        g_hotkeys.windows_tap_armed = 0;
        reach_helper_update_modifier_state(event->key, event->down ? 1 : 0);
        return REACH_HELPER_KEY_PASS;
    }

    if (reach_helper_hotkey_is_windows_key(event->key))
    {
        g_hotkeys.windows_tap_armed = 0;
        reach_helper_update_modifier_state(event->key, event->down ? 1 : 0);
        return REACH_HELPER_KEY_PASS;
    }

    if (event->key == REACH_SERVICE_HOTKEY_TAB && event->down && !g_hotkeys.alt_down &&
        !reach_helper_physical_alt_down() && reach_helper_windows_key_down())
    {
        return REACH_HELPER_KEY_CONTINUE;
    }

    return REACH_HELPER_KEY_PASS;
}

static reach_helper_key_decision
reach_helper_handle_alt_tab_key(const reach_helper_key_event *event)
{
    if (event->key == REACH_SERVICE_HOTKEY_TAB && event->down && g_hotkeys.alt_down)
    {
        g_hotkeys.alt_tab_active = 1;
        reach_helper_append_hotkey(event->key, REACH_SERVICE_HOTKEY_PRESSED,
                                   reach_helper_hotkey_modifiers());
        return REACH_HELPER_KEY_CONSUME;
    }

    if (event->key == REACH_SERVICE_HOTKEY_ESCAPE && event->down && g_hotkeys.alt_tab_active)
    {
        g_hotkeys.alt_tab_active = 0;
        reach_helper_append_hotkey(event->key, REACH_SERVICE_HOTKEY_PRESSED,
                                   reach_helper_hotkey_modifiers());
        return REACH_HELPER_KEY_CONSUME;
    }

    if (event->key == REACH_SERVICE_HOTKEY_ESCAPE && event->down &&
        reach_helper_touchpad_switching())
    {
        reach_helper_append_hotkey(event->key, REACH_SERVICE_HOTKEY_PRESSED,
                                   reach_helper_hotkey_modifiers());
        return REACH_HELPER_KEY_PASS;
    }

    if (event->key == REACH_SERVICE_HOTKEY_ALT && event->up && g_hotkeys.alt_tab_active)
    {
        reach_helper_append_hotkey(event->key, REACH_SERVICE_HOTKEY_RELEASED,
                                   reach_helper_hotkey_modifiers());
        g_hotkeys.alt_tab_active = 0;
        reach_helper_update_modifier_state(event->key, 0);
        return REACH_HELPER_KEY_PASS;
    }

    if (g_hotkeys.alt_tab_active)
    {
        if (reach_helper_hotkey_is_modifier(event->key))
        {
            reach_helper_update_modifier_state(event->key, event->down ? 1 : 0);
        }
        return REACH_HELPER_KEY_PASS;
    }

    return REACH_HELPER_KEY_CONTINUE;
}

static reach_helper_key_decision
reach_helper_handle_windows_key(const reach_helper_key_event *event)
{
    if (!reach_helper_hotkey_is_windows_key(event->key))
    {
        return REACH_HELPER_KEY_CONTINUE;
    }

    if (event->down)
    {
        if (!reach_helper_virtual_key_down((int)event->vk))
        {
            g_hotkeys.windows_tap_armed =
                !reach_helper_virtual_key_down(VK_LWIN) && !reach_helper_virtual_key_down(VK_RWIN);
        }
        reach_helper_update_modifier_state(event->key, 1);
        return REACH_HELPER_KEY_PASS;
    }

    if (g_hotkeys.windows_tap_armed)
    {
        g_hotkeys.windows_tap_armed = 0;
        reach_helper_append_hotkey(REACH_SERVICE_HOTKEY_WINDOWS_TAP, REACH_SERVICE_HOTKEY_PRESSED,
                                   0);
    }
    reach_helper_update_modifier_state(event->key, 0);
    return REACH_HELPER_KEY_PASS;
}

static reach_helper_key_decision
reach_helper_handle_owned_win_chord(const reach_helper_key_event *event)
{
    if (!event->down || !reach_helper_windows_key_down() ||
        !reach_helper_is_owned_win_chord_key(event->key))
    {
        return REACH_HELPER_KEY_CONTINUE;
    }

    reach_helper_set_captured_win_chord_key(event->key);
    reach_helper_append_hotkey(event->key, REACH_SERVICE_HOTKEY_PRESSED,
                               reach_helper_hotkey_modifiers());
    return REACH_HELPER_KEY_CONSUME;
}

static void reach_helper_handle_modifier_key(const reach_helper_key_event *event)
{
    reach_helper_update_modifier_state(event->key, event->down ? 1 : 0);
    if (event->key == REACH_SERVICE_HOTKEY_ALT && event->up)
    {
        reach_helper_append_hotkey(event->key, REACH_SERVICE_HOTKEY_RELEASED,
                                   reach_helper_hotkey_modifiers());
    }
}

static reach_helper_key_decision reach_helper_handle_key(const reach_helper_key_event *event)
{
    if (g_hotkeys.alt_tab_active && !reach_helper_physical_alt_down())
    {
        reach_helper_cancel_alt_tab();
    }

    reach_helper_key_decision decision = reach_helper_handle_captured_chord_key(event);
    if (decision != REACH_HELPER_KEY_CONTINUE)
    {
        return decision;
    }

    decision = reach_helper_handle_game_mode_key(event);
    if (decision != REACH_HELPER_KEY_CONTINUE)
    {
        return decision;
    }

    if (event->down && !reach_helper_hotkey_is_windows_key(event->key))
    {
        g_hotkeys.windows_tap_armed = 0;
    }
    if (!reach_helper_hotkey_is_modifier(event->key))
    {
        reach_helper_reconcile_modifier_state();
    }

    decision = reach_helper_handle_alt_tab_key(event);
    if (decision != REACH_HELPER_KEY_CONTINUE)
    {
        return decision;
    }

    decision = reach_helper_handle_windows_key(event);
    if (decision != REACH_HELPER_KEY_CONTINUE)
    {
        return decision;
    }

    decision = reach_helper_handle_owned_win_chord(event);
    if (decision != REACH_HELPER_KEY_CONTINUE)
    {
        return decision;
    }

    if (reach_helper_hotkey_is_modifier(event->key))
    {
        reach_helper_handle_modifier_key(event);
    }
    return REACH_HELPER_KEY_PASS;
}

static LRESULT CALLBACK reach_helper_keyboard_proc(int code, WPARAM wparam, LPARAM lparam)
{
    if (code != HC_ACTION)
    {
        return reach_helper_pass_key_event(code, wparam, lparam);
    }

    const KBDLLHOOKSTRUCT *keyboard = reinterpret_cast<const KBDLLHOOKSTRUCT *>(lparam);
    if (keyboard == nullptr)
    {
        return reach_helper_pass_key_event(code, wparam, lparam);
    }

    const int32_t key_down = reach_helper_is_key_down_message(wparam);
    const int32_t key_up = reach_helper_is_key_up_message(wparam);
    if (!key_down && !key_up)
    {
        return reach_helper_pass_key_event(code, wparam, lparam);
    }

    reach_helper_key_event event = {};
    event.vk = keyboard->vkCode;
    event.key = reach_helper_hotkey_key_from_vk(keyboard->vkCode);
    event.down = key_down;
    event.up = key_up;

    if (keyboard->vkCode == VK_ESCAPE && key_down && g_callbacks.escape_down != nullptr)
    {
        g_callbacks.escape_down();
    }
    if (keyboard->vkCode == VK_ESCAPE && key_down && !g_hotkeys.alt_tab_active &&
        !reach_helper_touchpad_switching() && reach_helper_mouse_button_down())
    {
        reach_helper_append_hotkey(REACH_SERVICE_HOTKEY_ESCAPE, REACH_SERVICE_HOTKEY_PRESSED,
                                   reach_helper_hotkey_modifiers());
    }

    const int32_t injected = (keyboard->flags & LLKHF_INJECTED) != 0;
    const int32_t ends_alt_tab =
        g_hotkeys.alt_tab_active && event.key == REACH_SERVICE_HOTKEY_ALT && event.up;
    if (injected && !ends_alt_tab)
    {
        return reach_helper_pass_key_event(code, wparam, lparam);
    }

    if (reach_helper_handle_key(&event) == REACH_HELPER_KEY_CONSUME)
    {
        return 1;
    }
    return reach_helper_pass_key_event(code, wparam, lparam);
}

int32_t reach_helper_on_hotkey_thread(void)
{
    return g_hotkeys.thread_id == GetCurrentThreadId();
}

static DWORD WINAPI reach_helper_hotkey_thread(void *param)
{
    (void)param;

    MSG message = {};
    PeekMessageW(&message, nullptr, WM_USER, WM_USER, PM_NOREMOVE);

    g_hotkeys.thread_id = GetCurrentThreadId();
    g_hotkeys.hook =
        SetWindowsHookExW(WH_KEYBOARD_LL, reach_helper_keyboard_proc, GetModuleHandleW(nullptr), 0);
    g_hotkeys.desktop_switch_hook =
        SetWinEventHook(EVENT_SYSTEM_DESKTOPSWITCH, EVENT_SYSTEM_DESKTOPSWITCH, nullptr,
                        reach_helper_hotkeys_desktop_switched, 0, 0, WINEVENT_OUTOFCONTEXT);
    reach_helper_touchpad_start();

    while (GetMessageW(&message, nullptr, 0, 0) > 0)
    {
        DispatchMessageW(&message);
    }
    reach_helper_touchpad_stop();

    if (g_hotkeys.desktop_switch_hook != nullptr)
    {
        UnhookWinEvent(g_hotkeys.desktop_switch_hook);
        g_hotkeys.desktop_switch_hook = nullptr;
    }

    if (g_hotkeys.hook != nullptr)
    {
        UnhookWindowsHookEx(g_hotkeys.hook);
        g_hotkeys.hook = nullptr;
    }

    return 0;
}

reach_result reach_helper_start_hotkeys(void)
{
    if (g_hotkeys.thread != nullptr)
    {
        return REACH_OK;
    }

    g_hotkeys.thread = CreateThread(nullptr, 0, reach_helper_hotkey_thread, nullptr, 0, nullptr);
    for (int attempt = 0; g_hotkeys.thread != nullptr &&
                          (g_hotkeys.thread_id == 0 || g_hotkeys.hook == nullptr) && attempt < 20;
         ++attempt)
    {
        Sleep(10);
    }

    if (g_hotkeys.thread == nullptr || g_hotkeys.hook == nullptr)
    {
        reach_helper_stop_hotkeys();
        return REACH_ERROR;
    }

    return REACH_OK;
}

void reach_helper_stop_hotkeys(void)
{
    if (g_hotkeys.thread != nullptr)
    {
        if (g_hotkeys.thread_id != 0)
        {
            PostThreadMessageW(g_hotkeys.thread_id, WM_QUIT, 0, 0);
        }

        WaitForSingleObject(g_hotkeys.thread, 1000);
        CloseHandle(g_hotkeys.thread);
        g_hotkeys.thread = nullptr;
    }

    g_hotkeys = {};
}
