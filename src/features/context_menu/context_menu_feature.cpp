#include "context_menu_internal.h"
#include "context_menu_common.h"

#include <math.h>
#include <initializer_list>
#include <new>
#include "reach/core/metrics.h"
#include "reach/core/motion_presets.h"

void reach_context_menu_build_power_commands(uint32_t *out_commands, uint32_t *out_icon_ids,
                                             size_t *out_count)
{
    if (out_commands == nullptr || out_count == nullptr)
    {
        return;
    }

    static const uint32_t commands[] = {
        REACH_CONTEXT_MENU_COMMAND_SYSTEM_INFORMATION,
        REACH_CONTEXT_MENU_COMMAND_TASK_MANAGER,
        REACH_CONTEXT_MENU_COMMAND_DEVICE_MANAGER,
        REACH_CONTEXT_MENU_COMMAND_REACH_SETTINGS,
        REACH_CONTEXT_MENU_COMMAND_CONTROL_PANEL,
        REACH_CONTEXT_MENU_COMMAND_ENVIRONMENT_VARIABLES,
        REACH_CONTEXT_MENU_COMMAND_SERVICES,
        REACH_CONTEXT_MENU_COMMAND_POWER_SLEEP,
        REACH_CONTEXT_MENU_COMMAND_POWER_RESTART,
        REACH_CONTEXT_MENU_COMMAND_POWER_SHUTDOWN,
        REACH_CONTEXT_MENU_COMMAND_POWER_LOCK,
        REACH_CONTEXT_MENU_COMMAND_POWER_SIGN_OUT,
    };
    static const uint32_t icons[] = {
        REACH_VECTOR_ICON_INFO,     REACH_VECTOR_ICON_ACTIVITY, REACH_VECTOR_ICON_CHIP,
        REACH_VECTOR_ICON_SETTINGS, REACH_VECTOR_ICON_SLIDERS,  REACH_VECTOR_ICON_BRACES,
        REACH_VECTOR_ICON_LAYERS,   REACH_VECTOR_ICON_SLEEP,    REACH_VECTOR_ICON_RESTART,
        REACH_VECTOR_ICON_SHUTDOWN, REACH_VECTOR_ICON_LOCK,     REACH_VECTOR_ICON_SIGN_OUT,
    };
    size_t count = sizeof(commands) / sizeof(commands[0]);
    for (size_t index = 0; index < count; ++index)
    {
        out_commands[index] = commands[index];
        if (out_icon_ids != nullptr)
        {
            out_icon_ids[index] = icons[index];
        }
    }
    *out_count = count;
}

struct reach_context_menu_desktop_row
{
    uint32_t command;
    const char16_t *text;
    const char16_t *shortcut;
    uint32_t shortcut_icon;
};

static const reach_context_menu_desktop_row *reach_context_menu_find_desktop_row(uint32_t command)
{
    static const reach_context_menu_desktop_row rows[] = {
        {REACH_CONTEXT_MENU_COMMAND_DESKTOP_OPEN, u"Open", u"Enter", 0},
        {REACH_CONTEXT_MENU_COMMAND_DESKTOP_OPEN_WITH, u"Open with...", nullptr, 0},
        {REACH_CONTEXT_MENU_COMMAND_DESKTOP_SET_WALLPAPER, u"Set as wallpaper", nullptr, 0},
        {REACH_CONTEXT_MENU_COMMAND_DESKTOP_RECYCLE, u"Move to Recycle Bin", u"Del", 0},
        {REACH_CONTEXT_MENU_COMMAND_DESKTOP_PROPERTIES, u"Properties", nullptr, 0},
        {REACH_CONTEXT_MENU_COMMAND_DESKTOP_RENAME, u"Rename", u"F2", 0},
        {REACH_CONTEXT_MENU_COMMAND_DESKTOP_DUPLICATE, u"Duplicate", nullptr, 0},
        {REACH_CONTEXT_MENU_COMMAND_DESKTOP_CUT, u"Cut", u"Ctrl X", 0},
        {REACH_CONTEXT_MENU_COMMAND_DESKTOP_COPY, u"Copy", u"Ctrl C", 0},
        {REACH_CONTEXT_MENU_COMMAND_DESKTOP_NEW_FOLDER, u"New folder", nullptr, 0},
        {REACH_CONTEXT_MENU_COMMAND_DESKTOP_NEW_FILE, u"New text file", nullptr, 0},
        {REACH_CONTEXT_MENU_COMMAND_DESKTOP_PASTE, u"Paste", u"Ctrl V", 0},
        {REACH_CONTEXT_MENU_COMMAND_DESKTOP_UNDO, u"Undo", u"Ctrl Z", 0},
        {REACH_CONTEXT_MENU_COMMAND_DESKTOP_MORE, u"More options", nullptr,
         REACH_VECTOR_ICON_ARROW_RIGHT},
        {REACH_CONTEXT_MENU_COMMAND_DESKTOP_RUN_AS_ADMIN, u"Run as administrator", nullptr, 0},
        {REACH_CONTEXT_MENU_COMMAND_DESKTOP_OPEN_LOCATION, u"Open file location", nullptr, 0},
        {REACH_CONTEXT_MENU_COMMAND_DESKTOP_PRINT, u"Print", nullptr, 0},
        {REACH_CONTEXT_MENU_COMMAND_DESKTOP_COMPRESS, u"Compress to ZIP file", nullptr, 0},
        {REACH_CONTEXT_MENU_COMMAND_DESKTOP_CREATE_SHORTCUT, u"Create shortcut", nullptr, 0},
        {REACH_CONTEXT_MENU_COMMAND_DESKTOP_COPY_PATH, u"Copy as path", nullptr, 0},
        {REACH_CONTEXT_MENU_COMMAND_DESKTOP_SORT_NAME, u"Name", nullptr, 0},
        {REACH_CONTEXT_MENU_COMMAND_DESKTOP_SORT_TYPE, u"Type", nullptr, 0},
        {REACH_CONTEXT_MENU_COMMAND_DESKTOP_SORT_SIZE, u"Size", nullptr, 0},
        {REACH_CONTEXT_MENU_COMMAND_DESKTOP_SORT_DATE, u"Date", nullptr, 0},
        {REACH_CONTEXT_MENU_COMMAND_DESKTOP_ICONS_SMALL, u"Small", nullptr, 0},
        {REACH_CONTEXT_MENU_COMMAND_DESKTOP_ICONS_MEDIUM, u"Medium", nullptr, 0},
        {REACH_CONTEXT_MENU_COMMAND_DESKTOP_ICONS_LARGE, u"Large", nullptr, 0},
        {REACH_CONTEXT_MENU_COMMAND_DESKTOP_ALIGN_RIGHT, u"Align right", nullptr, 0},
        {REACH_CONTEXT_MENU_COMMAND_DESKTOP_ALIGN_LEFT, u"Align left", nullptr, 0},
        {REACH_CONTEXT_MENU_COMMAND_DESKTOP_SORT_BY, u"Sort by", nullptr,
         REACH_VECTOR_ICON_ARROW_RIGHT},
        {REACH_CONTEXT_MENU_COMMAND_DESKTOP_ICON_SIZE, u"Icon size", nullptr,
         REACH_VECTOR_ICON_ARROW_RIGHT}};
    for (const reach_context_menu_desktop_row &row : rows)
    {
        if (row.command == command)
        {
            return &row;
        }
    }
    return nullptr;
}

const uint16_t *reach_context_menu_command_text(uint32_t command)
{
    if (const reach_context_menu_desktop_row *row = reach_context_menu_find_desktop_row(command))
    {
        return (const uint16_t *)row->text;
    }
    if (command == REACH_CONTEXT_MENU_COMMAND_OPEN_NEW)
    {
        return (const uint16_t *)u"Open Another Instance";
    }
    if (command == REACH_CONTEXT_MENU_COMMAND_OPEN_AS_ADMIN)
    {
        return (const uint16_t *)u"Open as admin";
    }
    if (command == REACH_CONTEXT_MENU_COMMAND_UNPIN)
    {
        return (const uint16_t *)u"Unpin app from dock";
    }
    if (command == REACH_CONTEXT_MENU_COMMAND_PIN)
    {
        return (const uint16_t *)u"Pin app to dock";
    }
    if (command == REACH_CONTEXT_MENU_COMMAND_CLOSE)
    {
        return (const uint16_t *)u"Close app";
    }
    if (command == REACH_CONTEXT_MENU_COMMAND_CLOSE_ALL)
    {
        return (const uint16_t *)u"Close all";
    }
    if (command == REACH_CONTEXT_MENU_COMMAND_POWER_LOCK)
    {
        return (const uint16_t *)u"Lock";
    }
    if (command == REACH_CONTEXT_MENU_COMMAND_POWER_SLEEP)
    {
        return (const uint16_t *)u"Sleep";
    }
    if (command == REACH_CONTEXT_MENU_COMMAND_POWER_RESTART)
    {
        return (const uint16_t *)u"Restart";
    }
    if (command == REACH_CONTEXT_MENU_COMMAND_POWER_SHUTDOWN)
    {
        return (const uint16_t *)u"Shutdown";
    }
    if (command == REACH_CONTEXT_MENU_COMMAND_POWER_SIGN_OUT)
    {
        return (const uint16_t *)u"Sign out";
    }
    if (command == REACH_CONTEXT_MENU_COMMAND_SYSTEM_INFORMATION)
    {
        return (const uint16_t *)u"System Information";
    }
    if (command == REACH_CONTEXT_MENU_COMMAND_TASK_MANAGER)
    {
        return (const uint16_t *)u"Task Manager";
    }
    if (command == REACH_CONTEXT_MENU_COMMAND_DEVICE_MANAGER)
    {
        return (const uint16_t *)u"Device Manager";
    }
    if (command == REACH_CONTEXT_MENU_COMMAND_REACH_SETTINGS)
    {
        return (const uint16_t *)u"Reach Settings";
    }
    if (command == REACH_CONTEXT_MENU_COMMAND_CONTROL_PANEL)
    {
        return (const uint16_t *)u"Control Panel";
    }
    if (command == REACH_CONTEXT_MENU_COMMAND_ENVIRONMENT_VARIABLES)
    {
        return (const uint16_t *)u"Environment Variables";
    }
    if (command == REACH_CONTEXT_MENU_COMMAND_SERVICES)
    {
        return (const uint16_t *)u"Services";
    }
    if (command == REACH_CONTEXT_MENU_COMMAND_EMPTY_RECYCLE_BIN)
    {
        return (const uint16_t *)u"Empty Recycle Bin";
    }
    if (command == REACH_CONTEXT_MENU_COMMAND_SAVE_WINDOW_LAYOUT)
    {
        return (const uint16_t *)u"Save layout";
    }
    if (command == REACH_CONTEXT_MENU_COMMAND_SWAP_WINDOW_SIDES)
    {
        return (const uint16_t *)u"Swap sides";
    }
    if (command == REACH_CONTEXT_MENU_COMMAND_SEPARATE_WINDOWS)
    {
        return (const uint16_t *)u"Separate windows";
    }
    return (const uint16_t *)u"";
}

int32_t reach_context_menu_command_shortcut(uint32_t command,
                                            reach_context_menu_shortcut *out_shortcut)
{
    if (out_shortcut == nullptr)
    {
        return 0;
    }
    *out_shortcut = {};
    if (command == REACH_CONTEXT_MENU_COMMAND_TASK_MANAGER)
    {
        out_shortcut->prefix = (const uint16_t *)u"Ctrl";
        out_shortcut->icon_id = REACH_VECTOR_ICON_SHIFT;
        out_shortcut->suffix = (const uint16_t *)u"Esc";
        return 1;
    }
    if (command == REACH_CONTEXT_MENU_COMMAND_POWER_LOCK)
    {
        out_shortcut->prefix = (const uint16_t *)u"Win L";
        return 1;
    }
    const reach_context_menu_desktop_row *row = reach_context_menu_find_desktop_row(command);
    if (row != nullptr && (row->shortcut != nullptr || row->shortcut_icon != 0))
    {
        out_shortcut->prefix = (const uint16_t *)row->shortcut;
        out_shortcut->icon_id = row->shortcut_icon;
        return 1;
    }
    return 0;
}

enum
{
    REACH_CONTEXT_MENU_PRESSABLE_BACKGROUND = 1,
    REACH_CONTEXT_MENU_PRESSABLE_ITEM = 2,
    REACH_CONTEXT_MENU_PRESSABLE_CLOSE = 3,
    REACH_CONTEXT_MENU_PRESSABLE_PREV_PAGE = 4,
    REACH_CONTEXT_MENU_PRESSABLE_NEXT_PAGE = 5,
    REACH_CONTEXT_MENU_PRESSABLE_SUBMENU_ITEM = 6
};

void reach_context_menu_sync_sampled_state(reach_context_menu *menu)
{
    if (menu == nullptr || !menu->state.window_list_open || !menu->layout_initialized)
    {
        return;
    }
    reach_context_menu_state *state = &menu->state;
    double now = reach_motion_now_seconds();
    state->bounds = reach_rect_motion_value_at(&menu->previews.body, now);
    state->bounds.x += menu->previews.envelope.x;
    state->bounds.y += menu->previews.envelope.y;
    state->item_viewport =
        reach_context_menu_preview_bounds_at(menu, &menu->previews.viewport, now);
    for (size_t index = 0; index < state->item_count; ++index)
        state->item_slots[index] = {};
    for (size_t visible = 0; visible < menu->previews.count; ++visible)
    {
        auto card = reach_context_menu_preview_card_at(menu, visible, now);
        state->item_slots[card.index] = card.preview;
    }
}

const reach_context_menu_state *reach_context_menu_state_ptr(const reach_context_menu *menu)
{
    return menu != nullptr ? &menu->state : nullptr;
}

int32_t reach_context_menu_is_open(const reach_context_menu *menu)
{
    return menu != nullptr && menu->state.open;
}

void reach_context_menu_force_close(reach_context_menu *menu)
{
    if (menu != nullptr)
    {
        menu->aim = {};
        reach_pressable_reset(&menu->pressable, nullptr);
        menu->pressable_identity = 0;
        menu->state.open = 0;
        menu->submenu.open = 0;
        menu->state.close_hovered_index = REACH_CONTEXT_MENU_NO_ITEM;
        menu->preview_page_start = 0;
        menu->nav_hovered = 0;
        reach_motion_set(&menu->hover, 0.0f);
        reach_motion_set(&menu->close_hover, 0.0f);
        reach_context_menu_stop_preview_reflow(menu);
        reach_context_menu_reset_preview_layout(menu);
        reach_feature_transition_reset(&menu->popup_transition);
    }
}

int32_t reach_context_menu_window_list_hold_shape(const reach_context_menu *menu,
                                                  reach_rect_union *out_shape)
{
    if (menu == nullptr || out_shape == nullptr || !menu->state.open ||
        !menu->state.window_list_open || !menu->request.anchored)
    {
        return 0;
    }
    const int32_t side_drop = menu->state.drop_direction == REACH_POPUP_DROP_LEFT ||
                              menu->state.drop_direction == REACH_POPUP_DROP_RIGHT;
    *out_shape = reach_context_menu_hover_shape(
        menu->previews.body_envelope, menu->request.anchor_button,
        side_drop ? menu->request.bar_edge_x : menu->request.bar_edge_y, menu->state.drop_direction,
        menu->hover_margin);
    return 1;
}

int32_t reach_context_menu_window_list_holds_pointer(const reach_context_menu *menu, float screen_x,
                                                     float screen_y)
{
    if (menu == nullptr || !menu->state.open || !menu->state.window_list_open)
    {
        return 0;
    }
    if (!menu->request.anchored)
    {
        return 1;
    }
    reach_rect_union shape = {};
    return reach_context_menu_window_list_hold_shape(menu, &shape) &&
           reach_rect_union_contains(&shape, screen_x, screen_y);
}

size_t reach_context_menu_window_list_target(const reach_context_menu *menu)
{
    return menu != nullptr && menu->state.open && menu->state.window_list_open
               ? menu->state.target_index
               : REACH_CONTEXT_MENU_NO_TARGET;
}

int32_t reach_context_menu_set_open(reach_context_menu *menu, int32_t open)
{
    if (menu == nullptr || open || !reach_context_menu_is_open(menu))
    {
        return 0;
    }
    menu->state.open = 0;
    menu->aim = {};
    if (menu->state.window_list_open)
    {
        reach_context_menu_sync_sampled_state(menu);
        reach_context_menu_stop_preview_reflow(menu);
        ++menu->preview_generation;
    }
    reach_pressable_reset(&menu->pressable, nullptr);
    menu->pressable_identity = 0;
    (void)reach_feature_transition_set_open(&menu->popup_transition, 0);
    return 1;
}

void reach_context_menu_reset(reach_context_menu *menu)
{
    if (menu == nullptr)
    {
        return;
    }
    menu->state.open = 0;
    menu->submenu = {};
    menu->state.at_pointer = 0;
    menu->left_room = 0.0f;
    menu->aim = {};
    reach_pressable_reset(&menu->pressable, nullptr);
    menu->pressable_identity = 0;
    menu->state.power_open = 0;
    menu->state.window_list_open = 0;
    menu->state.target_index = REACH_CONTEXT_MENU_NO_TARGET;
    menu->closing_windows.clear();
    menu->state.hovered_index = REACH_CONTEXT_MENU_NO_ITEM;
    menu->state.close_hovered_index = REACH_CONTEXT_MENU_NO_ITEM;
    menu->state.item_count = 0;
    menu->state.visible_count = 0;
    menu->state.page_start = 0;
    menu->state.paginated = 0;
    menu->preview_page_start = 0;
    menu->nav_hovered = 0;
    menu->request = {};
    menu->previews = {};
    ++menu->preview_generation;
    std::vector<uintptr_t>().swap(menu->request_windows);
    menu->titles.reset();
    menu->title_capacity = 0;
    menu->state.item_titles = nullptr;
    std::vector<uintptr_t>().swap(menu->preview_windows);
    menu->state.item_windows = nullptr;
    std::vector<reach_rect_f32>().swap(menu->slots);
    menu->state.item_slots = nullptr;
    std::vector<reach_rect_f32>().swap(menu->submenu_slots);
    menu->submenu.item_slots = nullptr;
    std::vector<reach_context_menu_preview_origin>().swap(menu->preview_origins);
    reach_motion_set(&menu->hover, 0.0f);
    reach_motion_set(&menu->close_hover, 0.0f);
    reach_context_menu_reset_preview_layout(menu);
    reach_feature_transition_reset(&menu->popup_transition);
}

reach_rect_f32 reach_context_menu_surface_bounds(const reach_context_menu *menu)
{
    if (menu->state.window_list_open && menu->layout_initialized)
    {
        return menu->previews.envelope;
    }
    reach_rect_f32 first = menu->state.bounds;
    first.x -= menu->left_room;
    first.width += menu->left_room;
    if (!menu->submenu.open)
    {
        return first;
    }
    const reach_rect_f32 second = menu->submenu.bounds;
    const float x = fminf(first.x, second.x);
    const float y = fminf(first.y, second.y);
    return {x, y, fmaxf(first.x + first.width, second.x + second.width) - x,
            fmaxf(first.y + first.height, second.y + second.height) - y};
}

void reach_context_menu_anchor_presentation(reach_context_menu *menu)
{
    reach_feature_transition_set_trigger(&menu->popup_transition,
                                         reach_context_menu_surface_bounds(menu),
                                         menu->state.notch_anchor_x);
}

static void reach_context_menu_present(reach_context_menu *menu,
                                       const reach_context_menu_open_context *ctx)
{
    reach_feature_transition_configure(&menu->popup_transition, ctx->dpi_scale,
                                       ctx->drop_direction);
    reach_context_menu_anchor_presentation(menu);
    menu->state.open = 1;
    (void)reach_feature_transition_set_open(&menu->popup_transition, 1);
}

uint32_t reach_context_menu_monitor(const void *capsule)
{
    const reach_context_menu *menu = static_cast<const reach_context_menu *>(capsule);
    return menu != nullptr ? menu->request.monitor : 0;
}

int32_t reach_context_menu_window_list_is_open(const reach_context_menu *menu)
{
    return menu != nullptr && menu->state.open && menu->state.window_list_open;
}

int32_t reach_context_menu_set_close_hovered(reach_context_menu *menu, size_t index)
{
    if (menu == nullptr || menu->state.close_hovered_index == index)
    {
        return 0;
    }
    menu->state.close_hovered_index = index;
    int32_t close_hovered = index < menu->state.item_count;
    reach_motion_animate_spec_to_at(&menu->close_hover, close_hovered ? 1.0f : 0.0f,
                                    close_hovered
                                        ? reach_motion_preset_spec(REACH_MOTION_PRESET_FADE_IN)
                                        : reach_motion_preset_spec(REACH_MOTION_PRESET_FADE_OUT),
                                    reach_motion_now_seconds());
    return 1;
}

int32_t reach_context_menu_set_hovered(reach_context_menu *menu, size_t index)
{
    if (menu == nullptr || menu->state.hovered_index == index)
    {
        return 0;
    }
    int32_t was_hovered = menu->state.hovered_index < menu->state.item_count;
    int32_t is_hovered = index < menu->state.item_count;
    menu->state.hovered_index = index;
    if (is_hovered != was_hovered)
    {
        reach_motion_animate_spec_to_at(
            &menu->hover, is_hovered ? 1.0f : 0.0f,
            is_hovered ? reach_motion_preset_spec(REACH_MOTION_PRESET_FADE_IN)
                       : reach_motion_preset_spec(REACH_MOTION_PRESET_FADE_OUT),
            reach_motion_now_seconds());
    }
    return 1;
}

static void reach_context_menu_place(reach_context_menu_state *state,
                                     const reach_context_menu_open_context *ctx, float anchor_ratio,
                                     float min_width = 0.0f)
{
    state->anchored = ctx->anchored;
    state->drop_direction = ctx->drop_direction;
    state->anchor_ratio = anchor_ratio;
    state->dpi_scale = ctx->dpi_scale;
    float scale = ctx->dpi_scale > 0.0f ? ctx->dpi_scale : 1.0f;
    float border_thickness = reach_border_thickness(scale);
    float item_height = reach_context_menu_row_height * scale;
    float padding = reach_context_menu_padding * scale;
    float margin = reach_context_menu_screen_margin * scale;
    float item_width = 0.0f;
    const float lead = reach_context_menu_has_icons(state->item_icon_ids, state->item_count)
                           ? reach_context_menu_icon_text_inset
                           : reach_context_menu_item_inset;
    for (size_t index = 0; index < state->item_count; ++index)
    {
        float text =
            ceilf(reach_text_width_or_estimate(
                &ctx->text_measure, reach_context_menu_command_text(state->item_commands[index]),
                reach_context_menu_text_size * scale, REACH_TEXT_WEIGHT_NORMAL, 0.55f)) +
            1.0f;
        reach_context_menu_shortcut shortcut = {};
        float shortcut_width = 0.0f;
        if (reach_context_menu_command_shortcut(state->item_commands[index], &shortcut))
        {
            float content_width = 0.0f;
            float part_gap = reach_context_menu_shortcut_part_gap * scale;
            if (shortcut.prefix != nullptr && shortcut.prefix[0] != 0)
            {
                content_width += ceilf(reach_text_width_or_estimate(
                                     &ctx->text_measure, shortcut.prefix,
                                     reach_context_menu_shortcut_text_size * scale,
                                     REACH_TEXT_WEIGHT_NORMAL, 0.55f)) +
                                 1.0f;
            }
            if (shortcut.icon_id != 0)
            {
                if (content_width > 0.0f)
                {
                    content_width += part_gap;
                }
                content_width += reach_context_menu_shortcut_icon_size * scale;
            }
            if (shortcut.suffix != nullptr && shortcut.suffix[0] != 0)
            {
                if (content_width > 0.0f)
                {
                    content_width += part_gap;
                }
                content_width += ceilf(reach_text_width_or_estimate(
                                     &ctx->text_measure, shortcut.suffix,
                                     reach_context_menu_shortcut_text_size * scale,
                                     REACH_TEXT_WEIGHT_NORMAL, 0.55f)) +
                                 1.0f;
            }
            if (content_width > 0.0f)
            {
                shortcut_width = reach_context_menu_shortcut_gap * scale + content_width;
            }
        }
        item_width = fmaxf(item_width,
                           (lead + reach_context_menu_item_inset) * scale + text + shortcut_width);
    }
    float popup_width = item_width + (padding + border_thickness) * 2.0f;
    if (state->power_open)
    {
        popup_width = ceilf(popup_width * reach_context_menu_power_width_ratio);
    }
    if (state->at_pointer != 0 && min_width > 0.0f)
    {
        popup_width = fmaxf(popup_width, roundf(min_width * scale));
    }
    float notch_height = reach_popup_notch_height_scaled(scale);
    const int32_t side_drop = ctx->drop_direction == REACH_POPUP_DROP_LEFT ||
                              ctx->drop_direction == REACH_POPUP_DROP_RIGHT;
    float separator_gap = reach_context_menu_separator_gap * scale;
    float content_height = item_height * (float)state->item_count;
    for (size_t index = 1; index < state->item_count; ++index)
    {
        if (reach_context_menu_separator_before(state->item_commands, index))
        {
            content_height += separator_gap;
        }
    }
    float popup_body_height = padding * 2.0f + content_height;
    float popup_height = popup_body_height + notch_height + border_thickness * 2.0f;
    if (side_drop)
    {
        popup_width += notch_height;
        popup_height = popup_body_height + border_thickness * 2.0f;
    }

    reach_rect_f32 placed = {};
    if (ctx->anchored)
    {
        reach_popup_anchor anchor = {};
        anchor.button = ctx->anchor_button;
        anchor.monitor = ctx->monitor;
        anchor.bar_edge_y = ctx->bar_edge_y;
        anchor.bar_edge_x = ctx->bar_edge_x;
        anchor.direction = ctx->drop_direction;
        anchor.bar_offset = state->power_open ? reach_popup_hidden_notch_bar_offset_scaled(scale)
                                              : reach_popup_bar_gap_scaled(scale);
        anchor.has_bar_offset = 1;
        if (state->power_open)
        {
            anchor.alignment = REACH_POPUP_ALIGN_MONITOR_LEFT;
            anchor.edge_gap = reach_popup_bar_gap_scaled(scale);
        }

        reach_popup_placement placement =
            reach_popup_place(&anchor, popup_width, popup_height, margin);
        placed = placement.bounds;
        state->notch_anchor_x = placement.notch_anchor_x;
    }
    else if (state->at_pointer)
    {
        placed = reach_popup_constrain_bounds(
            {ctx->pointer_x, ctx->pointer_y, popup_width, popup_height - notch_height},
            ctx->monitor, margin);
        placed.y -= notch_height;
        placed.height += notch_height;
        state->notch_anchor_x = ctx->pointer_x;
    }
    else
    {
        placed = {ctx->pointer_x - popup_width * anchor_ratio, ctx->pointer_y - popup_height,
                  popup_width, popup_height};
        placed = reach_popup_constrain_bounds(placed, ctx->monitor, margin);
        state->notch_anchor_x = ctx->pointer_x;
    }

    state->bounds = placed;
    float items_x = border_thickness + padding +
                    (ctx->drop_direction == REACH_POPUP_DROP_RIGHT ? notch_height : 0.0f);
    float items_right = state->bounds.width - border_thickness - padding -
                        (ctx->drop_direction == REACH_POPUP_DROP_LEFT ? notch_height : 0.0f);
    float items_y = border_thickness + padding +
                    (ctx->drop_direction == REACH_POPUP_DROP_DOWN ? notch_height : 0.0f);
    float items_bottom = state->bounds.height - border_thickness - padding -
                         (ctx->drop_direction == REACH_POPUP_DROP_UP ? notch_height : 0.0f);
    state->item_viewport = {items_x, items_y, items_right - items_x, items_bottom - items_y};
    if (state->item_viewport.width < 0.0f)
    {
        state->item_viewport.width = 0.0f;
    }
    if (state->item_viewport.height < 0.0f)
    {
        state->item_viewport.height = 0.0f;
    }
    float item_y = items_y;
    for (size_t index = 0; index < state->item_count; ++index)
    {
        if (reach_context_menu_separator_before(state->item_commands, index))
        {
            item_y += separator_gap;
        }
        state->item_slots[index] = {items_x, item_y, state->item_viewport.width, item_height};
        item_y += item_height;
    }
}

void reach_context_menu_open_power(reach_context_menu *menu,
                                   const reach_context_menu_open_context *ctx)
{
    if (menu == nullptr || ctx == nullptr)
    {
        return;
    }
    reach_context_menu_state *state = &menu->state;
    reach_context_menu_build_power_commands(state->item_commands, state->item_icon_ids,
                                            &state->item_count);
    state->power_open = 1;
    menu->submenu.open = 0;
    menu->left_room = 0.0f;
    state->window_list_open = 0;
    state->at_pointer = 0;
    reach_context_menu_reset_preview_layout(menu);
    menu->previews = {};
    ++menu->preview_generation;
    menu->request = ctx->request != nullptr ? *ctx->request : reach_menu_request{};
    menu->request.windows = nullptr;
    menu->slots.resize(state->item_count);
    state->item_slots = menu->slots.data();
    reach_context_menu_place(state, ctx, reach_context_menu_power_anchor_ratio);
    state->target_index = REACH_CONTEXT_MENU_NO_TARGET;
    state->hovered_index = REACH_CONTEXT_MENU_NO_ITEM;
    state->close_hovered_index = REACH_CONTEXT_MENU_NO_ITEM;
    reach_context_menu_present(menu, ctx);
    reach_motion_set(&menu->hover, 0.0f);
}

void reach_context_menu_command_action(const reach_menu_request *request,
                                       const uintptr_t *request_windows, uint32_t command,
                                       reach_capsule_action *out)
{
    if (request == nullptr || out == nullptr)
    {
        return;
    }

    out->flags |= REACH_FEATURE_ACTION_FLAG_CLOSE_SELF_FIRST;

    if (command >= REACH_CONTEXT_MENU_COMMAND_POWER_LOCK)
    {
        out->kind = REACH_FEATURE_ACTION_EXECUTE_MENU_COMMAND;
        out->id = command;
        return;
    }

    if (!reach_menu_request_allows(request, command))
    {
        out->kind = REACH_FEATURE_ACTION_NONE;
        return;
    }

    switch (command)
    {
    case REACH_CONTEXT_MENU_COMMAND_OPEN_NEW:
    case REACH_CONTEXT_MENU_COMMAND_OPEN_AS_ADMIN:
        if (request->path[0] == 0)
        {
            out->kind = REACH_FEATURE_ACTION_NONE;
            return;
        }
        out->kind = REACH_FEATURE_ACTION_OPEN_TARGET;
        out->target.kind = request->launch_kind != REACH_APPLICATION_LAUNCH_NONE ||
                                   request->app_user_model_id[0] != 0
                               ? REACH_FEATURE_TARGET_APP
                               : REACH_FEATURE_TARGET_PATH;
        out->target.path = request->path;
        out->target.arguments = request->arguments[0] != 0 ? request->arguments : nullptr;
        out->target.app_user_model_id = request->app_user_model_id;
        out->target.launch_kind = request->launch_kind;
        out->target.display_name = request->label;
        out->id = request->pin_id;
        out->flags |= REACH_FEATURE_ACTION_FLAG_NEW_INSTANCE;
        if (command == REACH_CONTEXT_MENU_COMMAND_OPEN_AS_ADMIN)
        {
            out->flags |= REACH_FEATURE_ACTION_FLAG_RUN_AS_ADMIN;
        }
        return;

    case REACH_CONTEXT_MENU_COMMAND_UNPIN:
        out->kind = REACH_FEATURE_ACTION_UNPIN_APP;
        out->id = request->pin_id;
        return;

    case REACH_CONTEXT_MENU_COMMAND_PIN:
        out->kind = REACH_FEATURE_ACTION_PIN_APP;
        out->window = request->window;
        out->target.kind = REACH_FEATURE_TARGET_APP;
        out->target.path = request->path;
        out->target.app_user_model_id = request->app_user_model_id;
        out->target.icon_ref = request->icon_ref;
        out->target.launch_kind = request->launch_kind;
        return;

    case REACH_CONTEXT_MENU_COMMAND_CLOSE:
        out->kind = REACH_FEATURE_ACTION_CLOSE_WINDOW;
        out->window = request->window;
        return;

    case REACH_CONTEXT_MENU_COMMAND_CLOSE_ALL:
        if (request->window_count == 0)
        {
            out->kind = REACH_FEATURE_ACTION_CLOSE_WINDOW;
            out->window = request->window;
            return;
        }
        out->kind = REACH_FEATURE_ACTION_CLOSE_WINDOWS;
        out->windows = request_windows;
        out->window_count = request->window_count;
        return;

    default:
        out->kind = REACH_FEATURE_ACTION_NONE;
        return;
    }
}

static void reach_context_menu_fill(reach_context_menu_state *state,
                                    const reach_context_menu_open_context *ctx)
{
    state->item_count = ctx->item_count < REACH_CONTEXT_MENU_MAX_ITEMS
                            ? ctx->item_count
                            : REACH_CONTEXT_MENU_MAX_ITEMS;
    for (size_t index = 0; index < state->item_count; ++index)
    {
        state->item_commands[index] = ctx->item_commands[index];
    }
    for (size_t index = 0; index < REACH_CONTEXT_MENU_MAX_ITEMS; ++index)
    {
        state->item_icon_ids[index] = 0;
    }
    for (size_t index = 0; ctx->request != nullptr && index < state->item_count; ++index)
    {
        const uint32_t command = state->item_commands[index];
        state->item_icon_ids[index] =
            command != 0 && ((ctx->request->checked_mask >> index) & 1u) != 0
                ? REACH_VECTOR_ICON_CHECK
                : REACH_VECTOR_ICON_NONE;
    }
}

static float reach_context_menu_left_room(const reach_context_menu_state *state,
                                          const reach_context_menu_open_context *ctx)
{
    int32_t has_submenu = 0;
    for (size_t index = 0; index < state->item_count; ++index)
    {
        has_submenu |= reach_context_menu_opens_submenu(state->item_commands[index]);
    }
    const float scale = state->dpi_scale > 0.0f ? state->dpi_scale : 1.0f;
    const float margin = reach_context_menu_screen_margin * scale;
    const float room = roundf(reach_context_menu_submenu_room * scale);
    const float right = state->bounds.x + state->bounds.width + room;
    return has_submenu && right > ctx->monitor.x + ctx->monitor.width - margin ? room : 0.0f;
}

void reach_context_menu_open_for_item(reach_context_menu *menu, size_t target_index,
                                      const reach_context_menu_open_context *ctx)
{
    if (menu == nullptr || ctx == nullptr)
    {
        return;
    }
    reach_context_menu_state *state = &menu->state;
    reach_context_menu_fill(state, ctx);
    menu->submenu.open = 0;
    menu->aim = {};
    state->power_open = 0;
    state->window_list_open = 0;
    state->at_pointer = ctx->request != nullptr && ctx->request->kind == REACH_MENU_KIND_POINTER;
    reach_context_menu_reset_preview_layout(menu);
    menu->previews = {};
    ++menu->preview_generation;
    menu->request = ctx->request != nullptr ? *ctx->request : reach_menu_request{};
    if (!menu->request.windows)
        menu->request.window_count = 0;
    menu->request_windows.resize(menu->request.window_count);
    for (size_t index = 0; index < menu->request.window_count; ++index)
    {
        menu->request_windows[index] = menu->request.windows[index].window;
    }
    menu->request.windows = nullptr;
    menu->slots.resize(state->item_count);
    state->item_slots = menu->slots.data();
    reach_context_menu_place(state, ctx, reach_context_menu_item_anchor_ratio,
                             state->at_pointer ? reach_context_menu_pointer_min_width : 0.0f);
    menu->left_room = reach_context_menu_left_room(state, ctx);
    state->target_index = target_index;
    state->hovered_index = REACH_CONTEXT_MENU_NO_ITEM;
    state->close_hovered_index = REACH_CONTEXT_MENU_NO_ITEM;
    reach_context_menu_present(menu, ctx);
    reach_motion_set(&menu->hover, 0.0f);
}

void reach_context_menu_open_submenu(reach_context_menu *menu,
                                     const reach_context_menu_open_context *ctx)
{
    if (menu == nullptr || ctx == nullptr || !menu->state.open || !menu->state.at_pointer ||
        menu->submenu_row >= menu->state.item_count || ctx->item_count == 0)
    {
        return;
    }
    const reach_rect_f32 parent = menu->state.bounds;
    const reach_rect_f32 row = menu->state.item_slots[menu->submenu_row];
    reach_context_menu_state *submenu = &menu->submenu;
    *submenu = {};
    submenu->at_pointer = 1;
    submenu->hovered_index = REACH_CONTEXT_MENU_NO_ITEM;
    reach_context_menu_fill(submenu, ctx);
    menu->submenu_slots.resize(submenu->item_count);
    submenu->item_slots = menu->submenu_slots.data();
    reach_context_menu_place(submenu, ctx, reach_context_menu_item_anchor_ratio,
                             reach_context_menu_submenu_min_width);

    const float scale = submenu->dpi_scale > 0.0f ? submenu->dpi_scale : 1.0f;
    const float border = reach_border_thickness(scale);
    const float margin = reach_context_menu_screen_margin * scale;
    const float notch_height = reach_popup_notch_height_scaled(scale);
    const float width = submenu->bounds.width;
    const float right = parent.width - border;
    const float x = roundf(menu->left_room > 0.0f ? border - width : right);
    const float top = ctx->monitor.y + margin - notch_height - parent.y;
    const float bottom =
        ctx->monitor.y + ctx->monitor.height - margin - submenu->bounds.height - parent.y;
    const float first_y = submenu->item_count > 0 ? submenu->item_slots[0].y : 0.0f;
    const float y = roundf(fmaxf(top, fminf(bottom, row.y - first_y)));
    const float min_x = ctx->monitor.x + margin;
    const float max_x = ctx->monitor.x + ctx->monitor.width - margin - width;
    submenu->bounds.x = fmaxf(min_x, fminf(max_x, parent.x + x));
    submenu->bounds.y = parent.y + y;
    submenu->open = 1;
    reach_context_menu_anchor_presentation(menu);
}

static int32_t reach_context_menu_take_row(reach_context_menu *menu, size_t index)
{
    menu->aim.deadline = 0.0;
    int32_t changed = reach_context_menu_set_hovered(menu, index);
    if (menu->submenu.open && index == menu->submenu_row)
    {
        return changed;
    }
    changed |= menu->submenu.open;
    menu->submenu.open = 0;
    if (index < menu->state.item_count &&
        reach_context_menu_opens_submenu(menu->state.item_commands[index]) &&
        menu->routes.open_submenu != nullptr)
    {
        menu->submenu_row = index;
        menu->routes.open_submenu(menu->routes.user, menu->state.item_commands[index]);
    }
    reach_context_menu_anchor_presentation(menu);
    return changed | menu->submenu.open;
}

static reach_rect_f32 reach_context_menu_grow(reach_rect_f32 rect, float margin)
{
    return {rect.x - margin, rect.y - margin, rect.width + margin * 2.0f,
            rect.height + margin * 2.0f};
}

reach_rect_union reach_context_menu_hover_shape(reach_rect_f32 popup_bounds,
                                                reach_rect_f32 anchor_slot, float bar_edge,
                                                int32_t drop_direction, float margin)
{
    if (drop_direction == REACH_POPUP_DROP_RIGHT || drop_direction == REACH_POPUP_DROP_LEFT)
    {
        const int32_t right_drop = drop_direction == REACH_POPUP_DROP_RIGHT;
        reach_rect_union side_shape = {};
        reach_rect_f32 popup = reach_context_menu_grow(popup_bounds, margin);
        if (right_drop)
        {
            if (popup.x < bar_edge)
            {
                popup.width = fmaxf(0.0f, popup.x + popup.width - bar_edge);
                popup.x = bar_edge;
            }
        }
        else if (popup.x + popup.width > bar_edge)
        {
            popup.width = fmaxf(0.0f, bar_edge - popup.x);
        }
        side_shape.rects[side_shape.count++] = popup;
        reach_rect_f32 slot = reach_context_menu_grow(anchor_slot, margin);
        if (right_drop)
            slot.width = fmaxf(slot.width, bar_edge - slot.x);
        else if (slot.x > bar_edge)
        {
            slot.width += slot.x - bar_edge;
            slot.x = bar_edge;
        }
        else
            slot.width = fmaxf(slot.width, bar_edge - slot.x);
        side_shape.rects[side_shape.count++] = slot;
        float side_left = right_drop ? fminf(bar_edge, popup_bounds.x)
                                     : fminf(popup_bounds.x + popup_bounds.width, bar_edge);
        float side_right = right_drop ? fmaxf(bar_edge, popup_bounds.x)
                                      : fmaxf(popup_bounds.x + popup_bounds.width, bar_edge);
        float side_top = fminf(popup_bounds.y, anchor_slot.y) - margin;
        float side_bottom =
            fmaxf(popup_bounds.y + popup_bounds.height, anchor_slot.y + anchor_slot.height) +
            margin;
        side_shape.rects[side_shape.count++] = {side_left, side_top, side_right - side_left,
                                                side_bottom - side_top};
        return side_shape;
    }
    float corridor_left = fminf(popup_bounds.x, anchor_slot.x);
    float corridor_right =
        fmaxf(popup_bounds.x + popup_bounds.width, anchor_slot.x + anchor_slot.width);
    float corridor_top =
        drop_direction == REACH_POPUP_DROP_DOWN ? bar_edge : popup_bounds.y + popup_bounds.height;
    float corridor_bottom = drop_direction == REACH_POPUP_DROP_DOWN ? popup_bounds.y : bar_edge;
    reach_rect_union shape = {};
    reach_rect_f32 popup = reach_context_menu_grow(popup_bounds, margin);
    if (drop_direction == REACH_POPUP_DROP_DOWN && popup.y < bar_edge)
    {
        popup.height = fmaxf(0.0f, popup.y + popup.height - bar_edge);
        popup.y = bar_edge;
    }
    else if (drop_direction != REACH_POPUP_DROP_DOWN && popup.y + popup.height > bar_edge)
    {
        popup.height = fmaxf(0.0f, bar_edge - popup.y);
    }
    shape.rects[shape.count++] = popup;
    reach_rect_f32 slot = reach_context_menu_grow(anchor_slot, margin);
    if (drop_direction == REACH_POPUP_DROP_DOWN)
    {
        slot.height = fmaxf(slot.height, bar_edge - slot.y);
    }
    else if (bar_edge < slot.y)
    {
        slot.height += slot.y - bar_edge;
        slot.y = bar_edge;
    }
    shape.rects[shape.count++] = slot;
    shape.rects[shape.count++] = {corridor_left - margin, corridor_top,
                                  corridor_right - corridor_left + margin * 2.0f,
                                  corridor_bottom - corridor_top};
    return shape;
}

int32_t reach_context_menu_reanchor(reach_context_menu *menu,
                                    const reach_context_menu_open_context *ctx)
{
    if (menu == nullptr || ctx == nullptr || !ctx->anchored || !menu->state.open ||
        !menu->state.anchored)
    {
        return 0;
    }
    reach_rect_f32 before = menu->state.bounds;
    int32_t changed = 0;
    if (menu->state.window_list_open)
    {
        changed = reach_context_menu_arrange_previews(menu, ctx);
    }
    else
    {
        reach_context_menu_place(&menu->state, ctx, menu->state.anchor_ratio);
    }
    reach_feature_transition_configure(&menu->popup_transition, menu->state.dpi_scale,
                                       ctx->drop_direction);
    reach_context_menu_anchor_presentation(menu);
    return changed || !reach_rect_equal(before, menu->state.bounds);
}

static void reach_context_menu_capsule_reset(void *capsule)
{
    reach_context_menu_reset(static_cast<reach_context_menu *>(capsule));
}

static int32_t reach_context_menu_capsule_is_open(const void *capsule)
{
    return reach_context_menu_is_open(static_cast<const reach_context_menu *>(capsule));
}

static int32_t reach_context_menu_capsule_wants_pointer_move(const void *capsule)
{
    return reach_context_menu_is_open(static_cast<const reach_context_menu *>(capsule));
}

static float reach_context_menu_hidden_notch_height(const reach_context_menu_state *state)
{
    const float scale = state->dpi_scale > 0.0f ? state->dpi_scale : 1.0f;
    return state->at_pointer ? reach_popup_notch_height_scaled(scale) : 0.0f;
}

static int32_t reach_context_menu_point_in_bounds(const reach_context_menu *menu, int32_t x,
                                                  int32_t y)
{
    if (menu == nullptr)
        return 0;
    reach_rect_f32 bounds = {0, 0, menu->state.bounds.width, menu->state.bounds.height};
    if (menu->state.window_list_open && menu->layout_initialized)
        bounds = reach_rect_motion_value_at(&menu->previews.body, reach_motion_now_seconds());
    else if (menu->state.at_pointer)
    {
        const float notch = reach_context_menu_hidden_notch_height(&menu->state);
        bounds.y += notch;
        bounds.height -= notch;
    }
    return x >= bounds.x && x <= bounds.x + bounds.width && y >= bounds.y &&
           y <= bounds.y + bounds.height;
}

static int32_t reach_context_menu_submenu_hit(const reach_context_menu *menu, int32_t x, int32_t y,
                                              size_t *out_index)
{
    *out_index = REACH_CONTEXT_MENU_NO_ITEM;
    const reach_context_menu_state *submenu = &menu->submenu;
    if (!submenu->open)
    {
        return 0;
    }
    x -= (int32_t)lroundf(submenu->bounds.x - menu->state.bounds.x);
    y -= (int32_t)lroundf(submenu->bounds.y - menu->state.bounds.y);
    const float notch = reach_context_menu_hidden_notch_height(submenu);
    *out_index =
        reach_context_menu_hit_test_items(submenu->item_slots, submenu->item_count, x, y).index;
    return (float)y >= notch && reach_rect_contains_inclusive({0.0f, notch, submenu->bounds.width,
                                                               submenu->bounds.height - notch},
                                                              (float)x, (float)y);
}

static int32_t reach_context_menu_point_in_item_viewport(const reach_context_menu_state *state,
                                                         int32_t x, int32_t y)
{
    return state != nullptr && (float)x >= state->item_viewport.x &&
           (float)x <= state->item_viewport.x + state->item_viewport.width &&
           (float)y >= state->item_viewport.y &&
           (float)y <= state->item_viewport.y + state->item_viewport.height;
}

static uint64_t reach_context_menu_pressable_target(const reach_context_menu *menu, int32_t x,
                                                    int32_t y, reach_pointer_button button)
{
    if (menu == nullptr)
    {
        return REACH_PRESSABLE_TARGET_NONE;
    }
    size_t submenu_index = REACH_CONTEXT_MENU_NO_ITEM;
    const int32_t in_submenu = reach_context_menu_submenu_hit(menu, x, y, &submenu_index);
    if (button == REACH_POINTER_BUTTON_SECONDARY)
    {
        return in_submenu || reach_context_menu_point_in_bounds(menu, x, y)
                   ? ((uint64_t)REACH_CONTEXT_MENU_PRESSABLE_BACKGROUND << 32)
                   : REACH_PRESSABLE_TARGET_NONE;
    }
    if (in_submenu)
    {
        return submenu_index != REACH_CONTEXT_MENU_NO_ITEM
                   ? ((uint64_t)REACH_CONTEXT_MENU_PRESSABLE_SUBMENU_ITEM << 32) | submenu_index
                   : ((uint64_t)REACH_CONTEXT_MENU_PRESSABLE_BACKGROUND << 32);
    }
    if (menu->state.window_list_open)
    {
        int32_t nav = reach_context_menu_hit_test_nav(menu, x, y);
        if (nav < 0)
        {
            return ((uint64_t)REACH_CONTEXT_MENU_PRESSABLE_PREV_PAGE << 32);
        }
        if (nav > 0)
        {
            return ((uint64_t)REACH_CONTEXT_MENU_PRESSABLE_NEXT_PAGE << 32);
        }
    }
    if (menu->state.window_list_open &&
        reach_context_menu_point_in_item_viewport(&menu->state, x, y))
    {
        reach_context_menu_hit_result close_hit =
            reach_context_menu_hit_test_close_buttons(menu, x, y);
        if (close_hit.hit)
        {
            return ((uint64_t)REACH_CONTEXT_MENU_PRESSABLE_CLOSE << 32) | close_hit.index;
        }
    }
    reach_context_menu_hit_result hit = {};
    if (reach_context_menu_point_in_item_viewport(&menu->state, x, y))
    {
        hit = reach_context_menu_hit_test_menu_items(menu, x, y);
    }
    if (hit.hit)
    {
        return ((uint64_t)REACH_CONTEXT_MENU_PRESSABLE_ITEM << 32) | hit.index;
    }
    return reach_context_menu_point_in_bounds(menu, x, y)
               ? ((uint64_t)REACH_CONTEXT_MENU_PRESSABLE_BACKGROUND << 32)
               : REACH_PRESSABLE_TARGET_NONE;
}

static uint64_t reach_context_menu_pressable_identity(const reach_context_menu *menu,
                                                      uint64_t target)
{
    if (menu == nullptr || target == REACH_PRESSABLE_TARGET_NONE)
    {
        return 0;
    }
    size_t index = (size_t)(target & UINT32_MAX);
    uint64_t kind = target >> 32;
    if (kind == REACH_CONTEXT_MENU_PRESSABLE_PREV_PAGE ||
        kind == REACH_CONTEXT_MENU_PRESSABLE_NEXT_PAGE)
    {
        return kind;
    }
    if (kind == REACH_CONTEXT_MENU_PRESSABLE_SUBMENU_ITEM)
    {
        return menu->submenu.open && index < menu->submenu.item_count
                   ? menu->submenu.item_commands[index]
                   : 0;
    }
    if (kind == REACH_CONTEXT_MENU_PRESSABLE_BACKGROUND || index >= menu->state.item_count)
    {
        return 0;
    }
    return menu->state.window_list_open ? (uint64_t)menu->state.item_windows[index]
                                        : (uint64_t)menu->state.item_commands[index];
}

static void reach_context_menu_apply_pressable_result(const reach_pressable_result *result,
                                                      reach_capsule_pointer_result *out)
{
    if (result == nullptr || out == nullptr)
    {
        return;
    }
    out->redraw |= result->redraw;
    out->capture = result->capture;
    out->sync_pointer_subscriptions = result->sync_pointer_subscriptions;
}

static void reach_context_menu_move_over_rows(reach_context_menu *menu, int32_t x, int32_t y,
                                              reach_capsule_pointer_result *out)
{
    const int32_t heading = reach_context_menu_heads_for_submenu(menu, (float)x, (float)y);
    size_t submenu_index = REACH_CONTEXT_MENU_NO_ITEM;
    const int32_t in_submenu = reach_context_menu_submenu_hit(menu, x, y, &submenu_index);
    if (menu->submenu.open && menu->submenu.hovered_index != submenu_index)
    {
        menu->submenu.hovered_index = submenu_index;
        out->redraw = 1;
    }
    const size_t row = reach_context_menu_point_in_item_viewport(&menu->state, x, y)
                           ? reach_context_menu_hit_test_items(menu->state.item_slots,
                                                               menu->state.item_count, x, y)
                                 .index
                           : REACH_CONTEXT_MENU_NO_ITEM;
    if (menu->submenu.open &&
        (in_submenu || row == REACH_CONTEXT_MENU_NO_ITEM || row == menu->submenu_row))
    {
        menu->aim.deadline = 0.0;
        return;
    }
    if (heading)
    {
        menu->held_row = row;
        menu->aim.deadline = reach_motion_now_seconds() + reach_context_menu_aim_hold_seconds;
        return;
    }
    const reach_rect_f32 before = reach_context_menu_surface_bounds(menu);
    out->redraw |= reach_context_menu_take_row(menu, row);
    out->relayout |= !reach_rect_equal(before, reach_context_menu_surface_bounds(menu));
}

static void reach_context_menu_capsule_handle_pointer(void *capsule,
                                                      const reach_pointer_event *source,
                                                      reach_capsule_pointer_result *out)
{
    if (out == nullptr)
    {
        return;
    }
    *out = {};

    reach_context_menu *menu = static_cast<reach_context_menu *>(capsule);
    reach_context_menu_sync_sampled_state(menu);
    if (menu == nullptr || source == nullptr || !menu->state.open ||
        source->coordinate_space != REACH_POINTER_COORDINATE_SURFACE_LOCAL)
    {
        return;
    }
    reach_pointer_event local = *source;
    if (!menu->state.window_list_open)
    {
        const reach_rect_f32 surface = reach_context_menu_surface_bounds(menu);
        local.x -= (int32_t)lroundf(menu->state.bounds.x - surface.x);
        local.y -= (int32_t)lroundf(menu->state.bounds.y - surface.y);
    }
    const reach_pointer_event *event = &local;

    if (event->kind == REACH_POINTER_EVENT_DOWN && event->owner_trigger)
    {
        int32_t keep_open =
            (menu->state.power_open && event->button == REACH_POINTER_BUTTON_PRIMARY) ||
            (!menu->state.power_open && !menu->state.window_list_open &&
             event->button == REACH_POINTER_BUTTON_SECONDARY);
        out->handled = 1;
        out->continue_source_sequence = 1;
        if (!keep_open)
        {
            out->action.kind = REACH_FEATURE_ACTION_CLOSE_SELF;
        }
        return;
    }

    if (event->kind == REACH_POINTER_EVENT_DOWN &&
        event->surface_relation == REACH_POINTER_SURFACE_OUTSIDE)
    {
        out->handled = 1;
        out->action.kind = REACH_FEATURE_ACTION_CLOSE_SELF;
        out->cancel_source_sequence = event->button == REACH_POINTER_BUTTON_PRIMARY;
        out->continue_source_sequence = event->button != REACH_POINTER_BUTTON_PRIMARY;
        return;
    }
    if ((event->kind == REACH_POINTER_EVENT_DOWN || event->kind == REACH_POINTER_EVENT_UP) &&
        event->button == REACH_POINTER_BUTTON_MIDDLE)
    {
        return;
    }

    switch (event->kind)
    {
    case REACH_POINTER_EVENT_DOWN:
    {
        uint64_t target =
            reach_context_menu_pressable_target(menu, event->x, event->y, event->button);
        reach_pressable_result result = {};
        reach_pressable_press(&menu->pressable, event->button, target,
                              REACH_PRESSABLE_FEEDBACK_NONE, nullptr, &result);
        reach_context_menu_apply_pressable_result(&result, out);
        if (result.capture == 1)
        {
            menu->pressable_identity = event->button == REACH_POINTER_BUTTON_PRIMARY
                                           ? reach_context_menu_pressable_identity(menu, target)
                                           : 0;
        }
        out->handled = target != REACH_PRESSABLE_TARGET_NONE;
        break;
    }

    case REACH_POINTER_EVENT_UP:
    {
        int32_t was_tracking = reach_pressable_tracking(&menu->pressable);
        uint64_t identity = menu->pressable_identity;
        reach_pressable_result result = {};
        reach_pressable_release(
            &menu->pressable, event->button,
            reach_context_menu_pressable_target(menu, event->x, event->y, event->button), nullptr,
            &result);
        reach_context_menu_apply_pressable_result(&result, out);
        menu->pressable_identity = 0;
        out->handled = was_tracking;
        if (!result.activated)
        {
            break;
        }
        if (event->button == REACH_POINTER_BUTTON_SECONDARY)
        {
            out->action.kind = REACH_FEATURE_ACTION_CLOSE_SELF;
            break;
        }
        uint64_t kind = result.activated_target >> 32;
        size_t index = (size_t)(result.activated_target & UINT32_MAX);
        if (kind == REACH_CONTEXT_MENU_PRESSABLE_PREV_PAGE ||
            kind == REACH_CONTEXT_MENU_PRESSABLE_NEXT_PAGE)
        {
            if (menu->state.window_list_open && menu->previews.paginated)
            {
                size_t next_start = menu->previews.page_start;
                if (kind == REACH_CONTEXT_MENU_PRESSABLE_PREV_PAGE && menu->previews.page_start > 0)
                {
                    next_start = menu->previews.prev_start;
                }
                else if (kind == REACH_CONTEXT_MENU_PRESSABLE_NEXT_PAGE &&
                         menu->previews.page_start + menu->previews.count < menu->state.item_count)
                {
                    next_start = menu->previews.next_start;
                }
                if (next_start != menu->previews.page_start)
                {
                    menu->preview_page_start = next_start;
                    menu->state.hovered_index = REACH_CONTEXT_MENU_NO_ITEM;
                    menu->state.close_hovered_index = REACH_CONTEXT_MENU_NO_ITEM;
                    reach_context_menu_arrange_previews(menu, &menu->preview_context);
                    menu->nav_hovered = reach_context_menu_hit_test_nav(menu, event->x, event->y);
                    out->redraw = 1;
                    out->relayout = 1;
                }
            }
            break;
        }
        if (kind == REACH_CONTEXT_MENU_PRESSABLE_BACKGROUND)
        {
            out->action.kind = REACH_FEATURE_ACTION_CLOSE_SELF;
            break;
        }
        if (identity == 0 ||
            identity != reach_context_menu_pressable_identity(menu, result.activated_target))
        {
            break;
        }
        if (kind == REACH_CONTEXT_MENU_PRESSABLE_SUBMENU_ITEM)
        {
            reach_context_menu_command_action(&menu->request, menu->request_windows.data(),
                                              menu->submenu.item_commands[index], &out->action);
            break;
        }
        if (!menu->state.window_list_open &&
            reach_context_menu_opens_submenu(menu->state.item_commands[index]))
        {
            out->redraw |= reach_context_menu_take_row(menu, index);
            out->relayout = 1;
            break;
        }
        if (menu->state.window_list_open)
        {
            out->action.window = menu->state.item_windows[index];
            if (kind == REACH_CONTEXT_MENU_PRESSABLE_CLOSE)
            {
                out->action.kind = REACH_FEATURE_ACTION_CLOSE_WINDOW;
                if (reach_context_menu_window_list_close(menu, out->action.window) == 0)
                {
                    out->action.flags |= REACH_FEATURE_ACTION_FLAG_CLOSE_SELF_FIRST;
                }
                else
                {
                    out->redraw = 1;
                    out->relayout = 1;
                }
            }
            else
            {
                out->action.kind = REACH_FEATURE_ACTION_FOCUS_WINDOW;
            }
        }
        else
        {
            reach_context_menu_command_action(&menu->request, menu->request_windows.data(),
                                              menu->state.item_commands[index], &out->action);
        }
        break;
    }

    case REACH_POINTER_EVENT_MOVE:
    {
        reach_pressable_result pressable_result = {};
        reach_pressable_update(
            &menu->pressable,
            reach_context_menu_pressable_target(menu, event->x, event->y,
                                                reach_pressable_button(&menu->pressable)),
            &pressable_result);
        reach_context_menu_apply_pressable_result(&pressable_result, out);
        out->handled = 1;
        if (!menu->state.window_list_open)
        {
            reach_context_menu_move_over_rows(menu, event->x, event->y, out);
            break;
        }
        int32_t next_nav = reach_context_menu_hit_test_nav(menu, event->x, event->y);
        int32_t nav_changed = next_nav != menu->nav_hovered;
        menu->nav_hovered = next_nav;
        reach_context_menu_hit_result hit = {};
        reach_context_menu_hit_result close_hit = {};
        if (next_nav == 0 &&
            reach_context_menu_point_in_item_viewport(&menu->state, event->x, event->y))
        {
            hit = reach_context_menu_hit_test_menu_items(menu, event->x, event->y);
            close_hit = reach_context_menu_hit_test_close_buttons(menu, event->x, event->y);
        }
        size_t hovered = hit.hit ? hit.index : REACH_CONTEXT_MENU_NO_ITEM;
        out->redraw |= nav_changed;
        out->redraw |= reach_context_menu_set_hovered(menu, hovered);
        out->redraw |= reach_context_menu_set_close_hovered(
            menu, close_hit.hit ? close_hit.index : REACH_CONTEXT_MENU_NO_ITEM);
        break;
    }

    case REACH_POINTER_EVENT_LEAVE:
    case REACH_POINTER_EVENT_CANCEL:
    {
        reach_pressable_result result = {};
        if (event->kind == REACH_POINTER_EVENT_LEAVE)
        {
            reach_pressable_update(&menu->pressable, REACH_PRESSABLE_TARGET_NONE, &result);
        }
        else
        {
            reach_pressable_cancel(&menu->pressable, nullptr, &result);
            menu->pressable_identity = 0;
        }
        reach_context_menu_apply_pressable_result(&result, out);
        int32_t nav_changed = menu->nav_hovered != 0;
        menu->nav_hovered = 0;
        out->handled = 1;
        out->redraw |= nav_changed;
        if (menu->submenu.open)
        {
            menu->aim.deadline = 0.0;
            menu->submenu.hovered_index = REACH_CONTEXT_MENU_NO_ITEM;
            out->redraw = 1;
            break;
        }
        out->redraw |= reach_context_menu_set_hovered(menu, REACH_CONTEXT_MENU_NO_ITEM);
        out->redraw |= reach_context_menu_set_close_hovered(menu, REACH_CONTEXT_MENU_NO_ITEM);
        break;
    }

    case REACH_POINTER_EVENT_WHEEL:
    {
        if (menu->state.window_list_open)
        {
            out->handled = 1;
            if (menu->previews.paginated && event->wheel_delta != 0)
            {
                size_t next_start = menu->previews.page_start;
                if (event->wheel_delta < 0 &&
                    menu->previews.page_start + menu->previews.count < menu->state.item_count)
                {
                    next_start = menu->previews.next_start;
                }
                else if (event->wheel_delta > 0 && menu->previews.page_start > 0)
                {
                    next_start = menu->previews.prev_start;
                }
                if (next_start != menu->previews.page_start)
                {
                    menu->preview_page_start = next_start;
                    menu->state.hovered_index = REACH_CONTEXT_MENU_NO_ITEM;
                    menu->state.close_hovered_index = REACH_CONTEXT_MENU_NO_ITEM;
                    reach_context_menu_arrange_previews(menu, &menu->preview_context);
                    out->redraw = 1;
                    out->relayout = 1;
                }
            }
        }
        break;
    }
    default:
        break;
    }
}

static void reach_context_menu_capsule_tick(void *capsule, double delta_seconds,
                                            reach_feature_tick_result *out)
{
    reach_context_menu *menu = static_cast<reach_context_menu *>(capsule);
    if (menu == nullptr || out == nullptr)
    {
        return;
    }
    if (menu->aim.deadline > 0.0 && reach_motion_now_seconds() >= menu->aim.deadline)
    {
        menu->aim.deadline = 0.0;
        if (menu->submenu.open)
        {
            (void)reach_context_menu_take_row(menu, menu->held_row);
            out->redraw = out->relayout = out->request_update = 1;
        }
        else if (menu->routes.aim_expired != nullptr)
        {
            menu->routes.aim_expired(menu->routes.user);
        }
    }
    if (menu->layout_cleanup_pending && !reach_motion_active(&menu->reflow))
    {
        reach_context_menu_stop_preview_reflow(menu);
        reach_context_menu_settle_previews(menu);
        out->redraw = out->request_update = 1;
    }
    int32_t popup_was_visible = reach_feature_transition_visible(&menu->popup_transition);
    if (reach_feature_transition_tick(&menu->popup_transition, delta_seconds))
    {
        out->redraw = 1;
        out->request_update = reach_feature_transition_needs_update(&menu->popup_transition);
    }
    if (popup_was_visible && !reach_feature_transition_visible(&menu->popup_transition) &&
        !menu->state.open)
    {
        reach_context_menu_reset(menu);
    }
    reach_context_menu_sync_sampled_state(menu);
}

static int32_t reach_context_menu_capsule_needs_frame(const void *capsule)
{
    const reach_context_menu *menu = static_cast<const reach_context_menu *>(capsule);
    return menu != nullptr && reach_feature_transition_needs_update(&menu->popup_transition);
}

static int32_t reach_context_menu_capsule_presentation_visible(const void *capsule)
{
    const reach_context_menu *menu = static_cast<const reach_context_menu *>(capsule);
    return menu != nullptr && reach_feature_transition_visible(&menu->popup_transition);
}

static int32_t reach_context_menu_capsule_pointer_sequence_active(const void *capsule)
{
    const reach_context_menu *menu = static_cast<const reach_context_menu *>(capsule);
    return menu != nullptr && reach_pressable_tracking(&menu->pressable);
}

static void reach_context_menu_capsule_surface_geometry(const void *capsule,
                                                        reach_feature_surface_geometry *out)
{
    if (out == nullptr)
    {
        return;
    }
    *out = {};
    const reach_context_menu *menu = static_cast<const reach_context_menu *>(capsule);
    if (menu != nullptr)
    {
        out->visible_bounds = reach_context_menu_surface_bounds(menu);
        out->envelope_bounds = out->visible_bounds;
        out->has_input_bounds = menu->state.window_list_open && menu->layout_initialized;
        out->input_bounds = menu->previews.body;
        out->notch_anchor_x = menu->state.notch_anchor_x;
        out->notch_side = reach_popup_notch_side(menu->state.drop_direction);
        reach_feature_transition_presentation(&menu->popup_transition, out);
        if (menu->layout_cleanup_pending)
            out->deadline_seconds =
                fmax(out->deadline_seconds, reach_motion_deadline(&menu->reflow));
        if (menu->aim.deadline > 0.0 &&
            (out->deadline_seconds <= 0.0 || menu->aim.deadline < out->deadline_seconds))
            out->deadline_seconds = menu->aim.deadline;
    }
}

static size_t reach_context_menu_capsule_input_regions_at(const void *capsule, double now_seconds,
                                                          reach_rect_f32 *out_regions,
                                                          size_t max_regions)
{
    const reach_context_menu *menu = static_cast<const reach_context_menu *>(capsule);
    if (menu == nullptr || out_regions == nullptr || max_regions == 0)
    {
        return 0;
    }
    if (menu->state.window_list_open && menu->layout_initialized)
    {
        out_regions[0] = reach_rect_motion_value_at(&menu->previews.body, now_seconds);
        return 1;
    }
    const reach_rect_f32 surface = reach_context_menu_surface_bounds(menu);
    size_t count = 0;
    for (const reach_context_menu_state *panel : {&menu->state, &menu->submenu})
    {
        if (panel == &menu->state || panel->open)
        {
            if (count >= max_regions)
            {
                break;
            }
            const float notch = reach_context_menu_hidden_notch_height(panel);
            out_regions[count++] = {panel->bounds.x - surface.x,
                                    panel->bounds.y - surface.y + notch, panel->bounds.width,
                                    panel->bounds.height - notch};
        }
    }
    return count;
}

const reach_feature_capsule_ops *reach_context_menu_capsule_ops(void)
{
    static const reach_feature_capsule_ops ops = []
    {
        reach_feature_capsule_ops value = {};
        value.reset = reach_context_menu_capsule_reset;
        value.tick = reach_context_menu_capsule_tick;
        value.is_open = reach_context_menu_capsule_is_open;
        value.needs_frame = reach_context_menu_capsule_needs_frame;
        value.wants_pointer_move = reach_context_menu_capsule_wants_pointer_move;
        value.handle_pointer = reach_context_menu_capsule_handle_pointer;
        value.pointer_sequence_active = reach_context_menu_capsule_pointer_sequence_active;
        value.surface_geometry = reach_context_menu_capsule_surface_geometry;
        value.input_regions_at = reach_context_menu_capsule_input_regions_at;
        value.presentation_visible = reach_context_menu_capsule_presentation_visible;
        return value;
    }();
    return &ops;
}

reach_result reach_context_menu_create(reach_context_menu **out_menu)
{
    if (out_menu == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }
    reach_context_menu *menu = new (std::nothrow) reach_context_menu();
    if (menu == nullptr)
    {
        return REACH_ERROR;
    }
    reach_feature_transition_init(&menu->popup_transition, REACH_FEATURE_TRANSITION_FROM_BELOW);
    reach_pressable_init(&menu->pressable);
    reach_context_menu_reset(menu);
    *out_menu = menu;
    return REACH_OK;
}

void reach_context_menu_destroy(reach_context_menu *menu)
{
    delete menu;
}

void reach_context_menu_set_routes(reach_context_menu *menu,
                                   const reach_context_menu_routes *routes)
{
    if (menu != nullptr)
    {
        menu->routes = routes != nullptr ? *routes : reach_context_menu_routes{};
    }
}
