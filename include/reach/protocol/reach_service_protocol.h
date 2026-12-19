#ifndef REACH_SERVICE_PROTOCOL_H
#define REACH_SERVICE_PROTOCOL_H

#include "reach/core/ui_events.h"
#include "reach/support/layout.h"

#include <stdint.h>
static const wchar_t REACH_SERVICE_PIPE_NAME[] = L"\\\\.\\pipe\\ReachService";
static const wchar_t REACH_SERVICE_STATE_NAME[] = L"Local\\ReachServiceState";
static const wchar_t REACH_SERVICE_UPDATE_EVENT_NAME[] = L"Local\\ReachServiceUpdated";
static const wchar_t REACH_SERVICE_MOVES_NAME[] = L"Local\\ReachServiceMoves";
static const wchar_t REACH_SERVICE_MOVES_EVENT_NAME[] = L"Local\\ReachServiceMovesPending";

static const wchar_t REACH_SHELL_INSTANCE_MUTEX_NAME[] = L"Local\\Reach.Shell.Instance";

enum reach_service_command : uint32_t
{
    REACH_SERVICE_COMMAND_PING = 0,
    REACH_SERVICE_COMMAND_ACTIVATE = 1,
    REACH_SERVICE_COMMAND_MINIMIZE = 2,
    REACH_SERVICE_COMMAND_SNAP = 3,
    REACH_SERVICE_COMMAND_CLOSE = 4,
    REACH_SERVICE_COMMAND_RESTACK = 5,
};

enum reach_service_restack_flag : uint32_t
{
    REACH_SERVICE_RESTACK_RESTORE_TOP = 1u << 0,
};

enum reach_service_window_kind : uint32_t
{
    REACH_SERVICE_WINDOW_APP = 1,
    REACH_SERVICE_WINDOW_MINIMIZED_APP = 2,
    REACH_SERVICE_WINDOW_DIALOG = 3,
    REACH_SERVICE_WINDOW_HELPER = 4,
    REACH_SERVICE_WINDOW_SHELL = 5,
    REACH_SERVICE_WINDOW_SYSTEM = 6,
    REACH_SERVICE_WINDOW_UNKNOWN = 7,
    REACH_SERVICE_WINDOW_SYSTEM_PROMPT = 8,
};

enum reach_service_action_result_code : uint32_t
{
    REACH_SERVICE_ACTION_SUCCEEDED = 1,
    REACH_SERVICE_ACTION_FAILED_API_CALL = 2,
    REACH_SERVICE_ACTION_DID_NOT_CHANGE_STATE = 3,
    REACH_SERVICE_ACTION_STALE_WINDOW = 4,
    REACH_SERVICE_ACTION_ACCESS_DENIED = 5,
    REACH_SERVICE_ACTION_FOREGROUND_DENIED = 6,
    REACH_SERVICE_ACTION_TIMED_OUT = 7,
};

static const uint32_t REACH_SERVICE_MAX_WINDOWS = 192;
static const uint32_t REACH_SERVICE_HOTKEY_QUEUE_CAPACITY = 256;
static const uint32_t REACH_SERVICE_MAX_WINDOW_MOVES = 32;
static const uint32_t REACH_SERVICE_MOVE_QUEUE_CAPACITY = 8;

struct reach_service_request
{
    uint32_t version;
    uint32_t command;
    uint64_t window;
    uint32_t process_id;
    uint32_t thread_id;
    int32_t split_mode;
    wchar_t class_name[128];
    uint32_t lower_count;
    uint32_t raise_count;
    uint32_t restack_flags;
    uint64_t targets[REACH_SERVICE_MAX_WINDOWS];
};

struct reach_service_window_snapshot
{
    uint64_t window;
    uint32_t process_id;
    uint32_t thread_id;
    uint32_t kind;
    uint32_t include_in_switcher;
    wchar_t title[260];
    wchar_t class_name[128];
    wchar_t process_path[260];
    wchar_t app_user_model_id[260];
    wchar_t integrity[32];
    int32_t visible;
    int32_t iconic;
    int32_t cloaked;
    int32_t focused;
    int32_t enabled;
    int32_t maximized;
    int32_t fullscreen;
    int32_t fullscreen_game;
    uint64_t owner_window;
    int32_t topmost;
    int32_t behind_desktop;
    wchar_t classification_reason[160];
};

enum reach_service_hotkey_key : uint32_t
{
    REACH_SERVICE_HOTKEY_ALT = 1,
    REACH_SERVICE_HOTKEY_SHIFT = 2,
    REACH_SERVICE_HOTKEY_TAB = 3,
    REACH_SERVICE_HOTKEY_ESCAPE = 4,
    REACH_SERVICE_HOTKEY_LEFT_WIN = 5,
    REACH_SERVICE_HOTKEY_RIGHT_WIN = 6,
    REACH_SERVICE_HOTKEY_D = 7,
    REACH_SERVICE_HOTKEY_T = 8,
    REACH_SERVICE_HOTKEY_ARROW_LEFT = 9,
    REACH_SERVICE_HOTKEY_ARROW_RIGHT = 10,
    REACH_SERVICE_HOTKEY_ARROW_UP = 11,
    REACH_SERVICE_HOTKEY_ARROW_DOWN = 12,
    REACH_SERVICE_HOTKEY_V = 13,
    REACH_SERVICE_HOTKEY_S = 14,
    REACH_SERVICE_HOTKEY_GESTURE = 15,
    REACH_SERVICE_HOTKEY_WINDOWS_TAP = 16,
};

enum reach_service_hotkey_action : uint32_t
{
    REACH_SERVICE_HOTKEY_RELEASED = 0,
    REACH_SERVICE_HOTKEY_PRESSED = 1,
};

enum reach_service_hotkey_modifier : uint32_t
{
    REACH_SERVICE_MODIFIER_ALT = 1u << 0,
    REACH_SERVICE_MODIFIER_SHIFT = 1u << 1,
    REACH_SERVICE_MODIFIER_LEFT_WIN = 1u << 2,
    REACH_SERVICE_MODIFIER_RIGHT_WIN = 1u << 3,
};

typedef struct reach_service_win_chord
{
    uint32_t virtual_key;
    uint32_t hotkey;
    uint32_t ui_event;
    uint32_t required_modifiers;
} reach_service_win_chord;

static const reach_service_win_chord REACH_SERVICE_WIN_CHORDS[] = {
    {0x09, REACH_SERVICE_HOTKEY_TAB, REACH_UI_EVENT_WORKSPACE_PREVIOUS,
     REACH_SERVICE_MODIFIER_SHIFT},
    {0x09, REACH_SERVICE_HOTKEY_TAB, REACH_UI_EVENT_WORKSPACE_NEXT, 0},
    {0x44, REACH_SERVICE_HOTKEY_D, REACH_UI_EVENT_MINIMIZE_ALL, 0},
    {0x54, REACH_SERVICE_HOTKEY_T, REACH_UI_EVENT_OPEN_TERMINAL, 0},
    {0x25, REACH_SERVICE_HOTKEY_ARROW_LEFT, REACH_UI_EVENT_SNAP_LEFT, 0},
    {0x27, REACH_SERVICE_HOTKEY_ARROW_RIGHT, REACH_UI_EVENT_SNAP_RIGHT, 0},
    {0x26, REACH_SERVICE_HOTKEY_ARROW_UP, REACH_UI_EVENT_SNAP_TOP, 0},
    {0x28, REACH_SERVICE_HOTKEY_ARROW_DOWN, REACH_UI_EVENT_SNAP_BOTTOM, 0},
    {0x56, REACH_SERVICE_HOTKEY_V, REACH_UI_EVENT_CLIPBOARD_TOGGLE, 0},
    {0x53, REACH_SERVICE_HOTKEY_S, REACH_UI_EVENT_SCREENSHOT_TOGGLE, REACH_SERVICE_MODIFIER_SHIFT},
};

static const size_t REACH_SERVICE_WIN_CHORD_COUNT =
    sizeof(REACH_SERVICE_WIN_CHORDS) / sizeof(REACH_SERVICE_WIN_CHORDS[0]);

static inline const reach_service_win_chord *reach_service_find_win_chord(uint32_t hotkey,
                                                                          uint32_t modifiers)
{
    for (size_t index = 0; index < REACH_SERVICE_WIN_CHORD_COUNT; ++index)
    {
        const reach_service_win_chord *entry = &REACH_SERVICE_WIN_CHORDS[index];
        if (entry->hotkey == hotkey &&
            (modifiers & entry->required_modifiers) == entry->required_modifiers)
        {
            return entry;
        }
    }
    return nullptr;
}

struct reach_service_hotkey_record
{
    uint64_t event_number;
    uint64_t tick_ms;
    uint32_t key;
    uint32_t action;
    uint32_t modifiers;
    uint32_t ui_event;
};

struct reach_service_shared_state
{
    uint32_t version;
    uint32_t layout_size;
    uint32_t writer_pid;
    volatile uint64_t publish_sequence;
    uint64_t window_sequence;
    uint64_t hotkey_sequence;
    uint64_t game_mode_sequence;
    uint64_t manipulation_sequence;
    uint64_t manipulation_window;
    uint32_t window_count;
    uint32_t hotkey_queue_start;
    uint32_t hotkey_queue_count;
    int32_t game_mode_active;
    int32_t manipulation_active;
    uint64_t first_hotkey_event_number;
    uint64_t last_hotkey_event_number;
    reach_service_window_snapshot windows[REACH_SERVICE_MAX_WINDOWS];
    reach_service_hotkey_record hotkeys[REACH_SERVICE_HOTKEY_QUEUE_CAPACITY];
};

struct reach_service_window_move
{
    uint64_t window;
    int32_t x;
    int32_t y;
};

struct reach_service_move_batch
{
    uint64_t batch_sequence;
    uint32_t count;
    uint32_t reserved;
    reach_service_window_move moves[REACH_SERVICE_MAX_WINDOW_MOVES];
};

struct reach_service_move_queue
{
    uint32_t version;
    uint32_t layout_size;
    volatile uint64_t publish_sequence;
    uint64_t next_batch_sequence;
    uint32_t ring_start;
    uint32_t ring_count;
    reach_service_move_batch batches[REACH_SERVICE_MOVE_QUEUE_CAPACITY];
};

struct reach_service_response
{
    uint32_t version;
    int32_t result;
    uint32_t action_result;
};

uint32_t reach_service_protocol_version(void);
int32_t reach_service_command_valid(uint32_t command);
int32_t reach_service_request_valid(const reach_service_request *request);

#endif
