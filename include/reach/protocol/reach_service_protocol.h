#ifndef REACH_SERVICE_PROTOCOL_H
#define REACH_SERVICE_PROTOCOL_H

#include "reach/core/ui_events.h"
#include "reach/support/util.h"

#include <stdint.h>
static const wchar_t REACH_SERVICE_PIPE_NAME[] = L"\\\\.\\pipe\\ReachService";
static const wchar_t REACH_SERVICE_STATE_NAME[] = L"Local\\ReachServiceState";
static const wchar_t REACH_SERVICE_UPDATE_EVENT_NAME[] = L"Local\\ReachServiceUpdated";
static const wchar_t REACH_SERVICE_PLACEMENTS_NAME[] = L"Local\\ReachServicePlacements";
static const wchar_t REACH_SERVICE_PLACEMENTS_EVENT_NAME[] =
    L"Local\\ReachServicePlacementsPending";
static const wchar_t REACH_SERVICE_PLACEMENTS_DRAINED_EVENT_NAME[] =
    L"Local\\ReachServicePlacementsDrained";

static const wchar_t REACH_SHELL_INSTANCE_MUTEX_NAME[] = L"Local\\Reach.Shell.Instance";

enum reach_service_command : uint32_t
{
    REACH_SERVICE_COMMAND_PING = 0,
    REACH_SERVICE_COMMAND_ACTIVATE = 1,
    REACH_SERVICE_COMMAND_MINIMIZE = 2,
    REACH_SERVICE_COMMAND_PLACE = 3,
    REACH_SERVICE_COMMAND_CLOSE = 4,
    REACH_SERVICE_COMMAND_RESTACK = 5,
    REACH_SERVICE_COMMAND_MEASURE = 6,
};

enum reach_service_restack_flag : uint32_t
{
    REACH_SERVICE_RESTACK_RESTORE_TOP = 1u << 0,
    REACH_SERVICE_RESTACK_KEEP_FOCUS = 1u << 1,
};

enum reach_service_placement_flag : uint32_t
{
    REACH_SERVICE_PLACE_POSITION = 1u << 0,
    REACH_SERVICE_PLACE_SPOT = 1u << 1,
    REACH_SERVICE_PLACE_FREE = 1u << 2,
    REACH_SERVICE_PLACE_MAXIMIZE = 1u << 3,
    REACH_SERVICE_PLACE_STACK_BEHIND = 1u << 4,
    REACH_SERVICE_PLACE_STACK_FRONT = 1u << 5,
    REACH_SERVICE_PLACE_END = 1u << 6,
    REACH_SERVICE_PLACE_CLEAR = 1u << 7,
    REACH_SERVICE_PLACE_DROPPED = 1u << 8,
    REACH_SERVICE_PLACE_EDGE_COLOR = 1u << 9,
    REACH_SERVICE_PLACE_SNAPPED = 1u << 10,
    REACH_SERVICE_PLACE_WORK_AREA = 1u << 11,
};

static const uint32_t REACH_SERVICE_PLACE_WINDOW_KINDS =
    REACH_SERVICE_PLACE_POSITION | REACH_SERVICE_PLACE_SPOT | REACH_SERVICE_PLACE_FREE |
    REACH_SERVICE_PLACE_MAXIMIZE;
static const uint32_t REACH_SERVICE_PLACE_STACK_KINDS =
    REACH_SERVICE_PLACE_STACK_BEHIND | REACH_SERVICE_PLACE_STACK_FRONT;

enum reach_service_manipulation_flag : uint32_t
{
    REACH_SERVICE_MANIPULATION_MOVE = 1u << 0,
    REACH_SERVICE_MANIPULATION_RESIZE = 1u << 1,
    REACH_SERVICE_MANIPULATION_CANCELLED = 1u << 2,
    REACH_SERVICE_MANIPULATION_FROM_MAXIMIZED = 1u << 3,
    REACH_SERVICE_MANIPULATION_FROM_SPOT = 1u << 4,
    REACH_SERVICE_MANIPULATION_AT_STOP = 1u << 5,
    REACH_SERVICE_MANIPULATION_RESIZABLE = 1u << 6,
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

static const uint32_t REACH_SERVICE_RESTACK_CHUNK = 256;
static const uint32_t REACH_SERVICE_HOTKEY_QUEUE_CAPACITY = 256;
static const uint32_t REACH_SERVICE_MAX_PLACEMENTS = 32;
static const uint32_t REACH_SERVICE_PLACEMENT_QUEUE_CAPACITY = 8;
static const uint32_t REACH_SERVICE_MAX_HIDDEN_WINDOWS = 8;
static const uint32_t REACH_SERVICE_MAX_PRESS_AREAS = 4;

struct reach_service_window_placement
{
    uint64_t window;
    uint64_t reference;
    int32_t x;
    int32_t y;
    int32_t width;
    int32_t height;
    uint32_t flags;
    uint32_t edge_color;
};

struct reach_service_placement_result
{
    uint64_t window;
    int32_t result;
    int32_t x;
    int32_t y;
    int32_t width;
    int32_t height;
    int32_t own_x;
    int32_t own_y;
    int32_t own_width;
    int32_t own_height;
    int32_t minimum_width;
    int32_t minimum_height;
    int32_t resizable;
};

struct reach_service_window_manipulation
{
    uint64_t window;
    int32_t active;
    uint32_t flags;
    uint32_t session;
    int32_t pointer_x;
    int32_t pointer_y;
    int32_t press_x;
    int32_t press_y;
    int32_t start_x;
    int32_t start_y;
    int32_t start_width;
    int32_t start_height;
    int32_t minimum_width;
    int32_t minimum_height;
    int32_t pointer_top;
};

struct reach_service_request
{
    uint32_t version;
    uint32_t command;
    uint64_t window;
    uint32_t process_id;
    uint32_t thread_id;
    wchar_t class_name[128];
    uint32_t lower_count;
    uint32_t raise_count;
    uint32_t restack_flags;
    uint32_t placement_count;
    reach_service_window_placement placements[REACH_SERVICE_MAX_PLACEMENTS];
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
    int32_t pinning_prevented;
    wchar_t relaunch_path[260];
    wchar_t relaunch_icon[260];
    wchar_t relaunch_arguments[260];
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
    REACH_SERVICE_HOTKEY_PRESS_HELD = 17,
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
    reach_service_window_manipulation manipulation;
    uint32_t window_count;
    uint32_t hotkey_queue_start;
    uint32_t hotkey_queue_count;
    int32_t game_mode_active;
    uint32_t reserved;
    uint64_t first_hotkey_event_number;
    uint64_t last_hotkey_event_number;
    uint64_t window_mapping_id;
    uint32_t window_capacity;
    reach_service_hotkey_record hotkeys[REACH_SERVICE_HOTKEY_QUEUE_CAPACITY];
};

struct reach_service_placement_batch
{
    uint64_t batch_sequence;
    uint32_t count;
    uint32_t reserved;
    reach_service_window_placement placements[REACH_SERVICE_MAX_PLACEMENTS];
};

struct reach_service_press_area
{
    int32_t left;
    int32_t top;
    int32_t right;
    int32_t bottom;
};

struct reach_service_press_hold
{
    volatile uint64_t publish_sequence;
    uint32_t area_count;
    uint32_t reserved;
    reach_service_press_area areas[REACH_SERVICE_MAX_PRESS_AREAS];
};

struct reach_service_placement_queue
{
    uint32_t version;
    uint32_t layout_size;
    volatile uint64_t publish_sequence;
    uint64_t next_batch_sequence;
    volatile uint64_t consumed_batch_sequence;
    uint32_t ring_start;
    uint32_t ring_count;
    reach_service_placement_batch batches[REACH_SERVICE_PLACEMENT_QUEUE_CAPACITY];
    volatile uint64_t hidden_windows[REACH_SERVICE_MAX_HIDDEN_WINDOWS];
    reach_service_press_hold press_hold;
};

struct reach_service_response
{
    uint32_t version;
    int32_t result;
    uint32_t action_result;
    uint32_t placement_count;
    reach_service_placement_result placements[REACH_SERVICE_MAX_PLACEMENTS];
};

uint32_t reach_service_protocol_version(void);
int32_t reach_service_command_valid(uint32_t command);
int32_t reach_service_placement_valid(const reach_service_window_placement *placement);
int32_t reach_service_request_valid(const reach_service_request *request);

#endif
