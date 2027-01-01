#include "desktop_icons_internal.h"

#include "reach/features/common/popup.h"

#include <initializer_list>
#include <iterator>

static const uint16_t *reach_desktop_icons_extension(const reach_desktop_item &item)
{
    const uint16_t *extension = nullptr;
    const uint16_t *at = item.path + reach_desktop_icons_file_name(item.path);
    for (; *at != 0; ++at)
    {
        extension = *at == '.' ? at : extension;
    }
    return extension != nullptr ? extension : at;
}

static bool reach_desktop_icons_opens_with(const reach_desktop_item &item)
{
    const uint16_t *extension = reach_desktop_icons_extension(item);
    return !item.folder &&
           !reach_path_equals(extension, reinterpret_cast<const uint16_t *>(u".lnk")) &&
           !reach_path_equals(extension, reinterpret_cast<const uint16_t *>(u".exe"));
}

static std::vector<reach_desktop_item>
reach_desktop_icons_menu_files(const reach_desktop_icons *icons)
{
    std::vector<reach_desktop_item> files;
    for (const reach_desktop_item &item : icons->menu_items)
    {
        if (item.kind != REACH_DESKTOP_ITEM_RECYCLE_BIN)
        {
            files.push_back(item);
        }
    }
    return files;
}

static void reach_desktop_icons_show_menu(const reach_desktop_icons *icons, reach_menu_kind kind,
                                          const std::vector<uint32_t> &commands,
                                          uint32_t checked_mask = 0)
{
    if (icons->routes.open_menu == nullptr)
    {
        return;
    }
    reach_menu_request request = {};
    request.kind = kind;
    request.drop_direction = REACH_POPUP_DROP_DOWN;
    request.pointer_x = (float)icons->menu_point.x;
    request.pointer_y = (float)icons->menu_point.y;
    request.checked_mask = checked_mask;
    for (uint32_t command : commands)
    {
        if (request.command_count >= REACH_CONTEXT_MENU_MAX_ITEMS)
        {
            break;
        }
        request.commands[request.command_count++] = command;
    }
    icons->routes.open_menu(icons->routes.user, &request);
}

static void reach_desktop_icons_show_desktop_menu(const reach_desktop_icons *icons)
{
    std::vector<uint32_t> commands = {REACH_CONTEXT_MENU_COMMAND_DESKTOP_NEW_FOLDER,
                                      REACH_CONTEXT_MENU_COMMAND_DESKTOP_NEW_FILE};
    if (icons->routes.clipboard_has_files != nullptr &&
        icons->routes.clipboard_has_files(icons->routes.user))
    {
        commands.push_back(REACH_CONTEXT_MENU_COMMAND_DESKTOP_PASTE);
    }
    if (!icons->undo.empty())
    {
        commands.push_back(REACH_CONTEXT_MENU_COMMAND_DESKTOP_UNDO);
    }
    commands.insert(commands.end(), {REACH_CONTEXT_MENU_COMMAND_DESKTOP_SORT_BY,
                                     REACH_CONTEXT_MENU_COMMAND_DESKTOP_ICON_SIZE});
    reach_desktop_icons_show_menu(icons, REACH_MENU_KIND_POINTER, commands);
}

static void reach_desktop_icons_show_first_menu(const reach_desktop_icons *icons)
{
    if (icons->menu_items.empty())
    {
        reach_desktop_icons_show_desktop_menu(icons);
        return;
    }
    std::vector<uint32_t> commands = {REACH_CONTEXT_MENU_COMMAND_DESKTOP_OPEN};
    if (icons->menu_items.size() > 1)
    {
        commands.insert(commands.end(), {REACH_CONTEXT_MENU_COMMAND_DESKTOP_RECYCLE,
                                         REACH_CONTEXT_MENU_COMMAND_DESKTOP_DUPLICATE,
                                         REACH_CONTEXT_MENU_COMMAND_DESKTOP_CUT,
                                         REACH_CONTEXT_MENU_COMMAND_DESKTOP_COPY});
    }
    else if (icons->menu_items[0].kind == REACH_DESKTOP_ITEM_RECYCLE_BIN)
    {
        commands.push_back(REACH_CONTEXT_MENU_COMMAND_EMPTY_RECYCLE_BIN);
    }
    else
    {
        if (reach_desktop_icons_opens_with(icons->menu_items[0]))
        {
            commands.push_back(REACH_CONTEXT_MENU_COMMAND_DESKTOP_OPEN_WITH);
        }
        if (!icons->menu_items[0].folder &&
            (icons->menu_items[0].menu_extras & REACH_ITEM_MENU_EXTRA_SET_WALLPAPER) != 0)
        {
            commands.push_back(REACH_CONTEXT_MENU_COMMAND_DESKTOP_SET_WALLPAPER);
        }
        commands.insert(commands.end(), {REACH_CONTEXT_MENU_COMMAND_DESKTOP_RECYCLE,
                                         REACH_CONTEXT_MENU_COMMAND_DESKTOP_PROPERTIES,
                                         REACH_CONTEXT_MENU_COMMAND_DESKTOP_RENAME,
                                         REACH_CONTEXT_MENU_COMMAND_DESKTOP_DUPLICATE,
                                         REACH_CONTEXT_MENU_COMMAND_DESKTOP_CUT,
                                         REACH_CONTEXT_MENU_COMMAND_DESKTOP_COPY});
    }
    if (!reach_desktop_icons_menu_files(icons).empty())
    {
        commands.push_back(REACH_CONTEXT_MENU_COMMAND_DESKTOP_MORE);
    }
    reach_desktop_icons_show_menu(icons, REACH_MENU_KIND_POINTER, commands);
}

static void reach_desktop_icons_show_more_menu(reach_desktop_icons *icons)
{
    const std::vector<reach_desktop_item> files = reach_desktop_icons_menu_files(icons);
    const uint32_t extras = files.size() == 1 && !files[0].folder ? files[0].menu_extras : 0;
    std::vector<uint32_t> commands;
    if ((extras & REACH_ITEM_MENU_EXTRA_RUN_AS_ADMIN) != 0)
    {
        commands.push_back(REACH_CONTEXT_MENU_COMMAND_DESKTOP_RUN_AS_ADMIN);
    }
    if ((extras & REACH_ITEM_MENU_EXTRA_OPEN_LOCATION) != 0)
    {
        commands.push_back(REACH_CONTEXT_MENU_COMMAND_DESKTOP_OPEN_LOCATION);
    }
    if ((extras & REACH_ITEM_MENU_EXTRA_PRINT) != 0)
    {
        commands.push_back(REACH_CONTEXT_MENU_COMMAND_DESKTOP_PRINT);
    }
    commands.insert(commands.end(), {REACH_CONTEXT_MENU_COMMAND_DESKTOP_COMPRESS,
                                     REACH_CONTEXT_MENU_COMMAND_DESKTOP_CREATE_SHORTCUT,
                                     REACH_CONTEXT_MENU_COMMAND_DESKTOP_COPY_PATH});
    reach_desktop_icons_show_menu(icons, REACH_MENU_KIND_SUBMENU, commands);
}

static void reach_desktop_icons_show_windows_menu(reach_desktop_icons *icons)
{
    reach_item_menu_request request = {};
    request.action = REACH_ITEM_MENU_ACTION_OPEN;
    request.items = icons->menu_items.data();
    request.count = icons->menu_items.size();
    request.x = icons->menu_point.x;
    request.y = icons->menu_point.y;
    if (icons->menu_items.empty())
    {
        reach_desktop_icons_expect_created(icons, nullptr);
        reach_desktop_icons_expect_arrivals(icons, (float)request.x - icons->bounds.x,
                                            (float)request.y - icons->bounds.y);
        request.can_undo = !icons->undo.empty();
        request.checked = icons->icon_size == REACH_CONFIG_DESKTOP_ICON_SIZE_SMALL
                              ? REACH_ITEM_MENU_REPLY_ICONS_SMALL
                          : icons->icon_size == REACH_CONFIG_DESKTOP_ICON_SIZE_LARGE
                              ? REACH_ITEM_MENU_REPLY_ICONS_LARGE
                              : REACH_ITEM_MENU_REPLY_ICONS_MEDIUM;
    }
    reach_item_menu_service_run(icons->item_menu, &request);
}

void reach_desktop_icons_open_menu(reach_desktop_icons *icons, const reach_pointer_event *event,
                                   float x, float y)
{
    const size_t pressed = icons->pressed;
    icons->menu_armed = false;
    icons->pressed = reach_desktop_icons_none;
    if (reach_desktop_icons_index_at(icons, x, y) != pressed ||
        (pressed != reach_desktop_icons_none && !icons->list[pressed].selected))
    {
        return;
    }
    icons->menu_items.clear();
    icons->menu_point = {event->x, event->y};
    if (pressed != reach_desktop_icons_none)
    {
        icons->menu_items.push_back(icons->list[pressed].item);
        for (size_t index = 0; index < icons->list.size(); ++index)
        {
            if (index != pressed && icons->list[index].selected && icons->list[index].cell.placed)
            {
                icons->menu_items.push_back(icons->list[index].item);
            }
        }
    }
    if ((event->modifiers & REACH_UI_EVENT_MODIFIER_SHIFT) != 0)
    {
        reach_desktop_icons_show_windows_menu(icons);
        return;
    }
    reach_desktop_icons_show_first_menu(icons);
}

static void reach_desktop_icons_open_menu_items(reach_desktop_icons *icons)
{
    if (icons->menu_items.size() > 1)
    {
        reach_desktop_icons_run(icons, REACH_ITEM_MENU_ACTION_LAUNCH, icons->menu_items);
    }
    else if (icons->menu_items.size() == 1 && icons->routes.open_target != nullptr)
    {
        reach_capsule_action action = {};
        reach_desktop_icons_open(icons->menu_items[0], &action);
        icons->routes.open_target(icons->routes.user, &action.target);
    }
}

static void reach_desktop_icons_run_at_menu(reach_desktop_icons *icons,
                                            reach_item_menu_action action,
                                            const std::vector<reach_desktop_item> &files)
{
    reach_item_menu_request request = {};
    request.action = action;
    request.items = files.data();
    request.count = files.size();
    request.x = icons->menu_point.x;
    request.y = icons->menu_point.y;
    reach_item_menu_service_run(icons->item_menu, &request);
}

static bool reach_desktop_icons_view_command(reach_desktop_icons *icons, uint32_t command)
{
    switch (command)
    {
    case REACH_CONTEXT_MENU_COMMAND_DESKTOP_MORE:
        reach_desktop_icons_show_more_menu(icons);
        return true;
    case REACH_CONTEXT_MENU_COMMAND_DESKTOP_SORT_BY:
        reach_desktop_icons_show_menu(icons, REACH_MENU_KIND_SUBMENU,
                                      {REACH_CONTEXT_MENU_COMMAND_DESKTOP_SORT_NAME,
                                       REACH_CONTEXT_MENU_COMMAND_DESKTOP_SORT_TYPE,
                                       REACH_CONTEXT_MENU_COMMAND_DESKTOP_SORT_SIZE,
                                       REACH_CONTEXT_MENU_COMMAND_DESKTOP_SORT_DATE});
        return true;
    case REACH_CONTEXT_MENU_COMMAND_DESKTOP_ICON_SIZE:
    {
        const std::vector<uint32_t> view = {REACH_CONTEXT_MENU_COMMAND_DESKTOP_ICONS_SMALL,
                                            REACH_CONTEXT_MENU_COMMAND_DESKTOP_ICONS_MEDIUM,
                                            REACH_CONTEXT_MENU_COMMAND_DESKTOP_ICONS_LARGE,
                                            REACH_CONTEXT_MENU_COMMAND_DESKTOP_ALIGN_RIGHT,
                                            REACH_CONTEXT_MENU_COMMAND_DESKTOP_ALIGN_LEFT};
        const uint32_t size = icons->icon_size == REACH_CONFIG_DESKTOP_ICON_SIZE_SMALL
                                  ? REACH_CONTEXT_MENU_COMMAND_DESKTOP_ICONS_SMALL
                              : icons->icon_size == REACH_CONFIG_DESKTOP_ICON_SIZE_LARGE
                                  ? REACH_CONTEXT_MENU_COMMAND_DESKTOP_ICONS_LARGE
                                  : REACH_CONTEXT_MENU_COMMAND_DESKTOP_ICONS_MEDIUM;
        uint32_t checked_mask = 0;
        for (size_t index = 0; index < view.size(); ++index)
        {
            const bool checked =
                view[index] == size ||
                (view[index] == REACH_CONTEXT_MENU_COMMAND_DESKTOP_ALIGN_RIGHT &&
                 !icons->align_left) ||
                (view[index] == REACH_CONTEXT_MENU_COMMAND_DESKTOP_ALIGN_LEFT && icons->align_left);
            checked_mask |= checked ? 1u << index : 0u;
        }
        reach_desktop_icons_show_menu(icons, REACH_MENU_KIND_SUBMENU, view, checked_mask);
        return true;
    }
    case REACH_CONTEXT_MENU_COMMAND_DESKTOP_SORT_NAME:
        reach_desktop_icons_sort(icons, REACH_ITEM_MENU_REPLY_SORT_NAME);
        return true;
    case REACH_CONTEXT_MENU_COMMAND_DESKTOP_SORT_TYPE:
        reach_desktop_icons_sort(icons, REACH_ITEM_MENU_REPLY_SORT_TYPE);
        return true;
    case REACH_CONTEXT_MENU_COMMAND_DESKTOP_SORT_SIZE:
        reach_desktop_icons_sort(icons, REACH_ITEM_MENU_REPLY_SORT_SIZE);
        return true;
    case REACH_CONTEXT_MENU_COMMAND_DESKTOP_SORT_DATE:
        reach_desktop_icons_sort(icons, REACH_ITEM_MENU_REPLY_SORT_DATE);
        return true;
    case REACH_CONTEXT_MENU_COMMAND_DESKTOP_ICONS_SMALL:
        reach_desktop_icons_resize(icons, REACH_CONFIG_DESKTOP_ICON_SIZE_SMALL);
        return true;
    case REACH_CONTEXT_MENU_COMMAND_DESKTOP_ICONS_MEDIUM:
        reach_desktop_icons_resize(icons, REACH_CONFIG_DESKTOP_ICON_SIZE_MEDIUM);
        return true;
    case REACH_CONTEXT_MENU_COMMAND_DESKTOP_ICONS_LARGE:
        reach_desktop_icons_resize(icons, REACH_CONFIG_DESKTOP_ICON_SIZE_LARGE);
        return true;
    case REACH_CONTEXT_MENU_COMMAND_DESKTOP_ALIGN_RIGHT:
        reach_desktop_icons_choose_side(icons, REACH_CONFIG_DESKTOP_ICONS_SIDE_RIGHT);
        return true;
    case REACH_CONTEXT_MENU_COMMAND_DESKTOP_ALIGN_LEFT:
        reach_desktop_icons_choose_side(icons, REACH_CONFIG_DESKTOP_ICONS_SIDE_LEFT);
        return true;
    default:
        return false;
    }
}

bool reach_desktop_icons_menu_command(reach_desktop_icons *icons, uint32_t command)
{
    if (!icons->enabled || command < REACH_CONTEXT_MENU_COMMAND_DESKTOP_OPEN ||
        command > REACH_CONTEXT_MENU_COMMAND_DESKTOP_SET_WALLPAPER)
    {
        return false;
    }
    const std::vector<reach_desktop_item> files = reach_desktop_icons_menu_files(icons);
    const float x = (float)icons->menu_point.x - icons->bounds.x;
    const float y = (float)icons->menu_point.y - icons->bounds.y;
    switch (command)
    {
    case REACH_CONTEXT_MENU_COMMAND_DESKTOP_OPEN:
        reach_desktop_icons_open_menu_items(icons);
        return true;
    case REACH_CONTEXT_MENU_COMMAND_DESKTOP_OPEN_WITH:
        if (files.size() == 1 && icons->routes.open_with != nullptr)
        {
            icons->routes.open_with(icons->routes.user, files[0].path);
        }
        return true;
    case REACH_CONTEXT_MENU_COMMAND_DESKTOP_RECYCLE:
        reach_desktop_icons_delete(icons, files, false);
        return true;
    case REACH_CONTEXT_MENU_COMMAND_DESKTOP_PROPERTIES:
        reach_desktop_icons_run_at_menu(icons, REACH_ITEM_MENU_ACTION_PROPERTIES, files);
        return true;
    case REACH_CONTEXT_MENU_COMMAND_DESKTOP_RENAME:
        if (files.size() == 1)
        {
            reach_desktop_icons_begin_rename(icons,
                                             reach_desktop_icons_find(icons->list, files[0]));
        }
        return true;
    case REACH_CONTEXT_MENU_COMMAND_DESKTOP_DUPLICATE:
        reach_desktop_icons_copy_to(icons, files, x, y);
        return true;
    case REACH_CONTEXT_MENU_COMMAND_DESKTOP_CUT:
    case REACH_CONTEXT_MENU_COMMAND_DESKTOP_COPY:
        if (!files.empty())
        {
            reach_desktop_icons_run(icons,
                                    command == REACH_CONTEXT_MENU_COMMAND_DESKTOP_CUT
                                        ? REACH_ITEM_MENU_ACTION_CUT
                                        : REACH_ITEM_MENU_ACTION_COPY,
                                    files);
        }
        return true;
    case REACH_CONTEXT_MENU_COMMAND_DESKTOP_NEW_FOLDER:
        reach_desktop_icons_expect_created(icons, REACH_ITEM_MENU_NEW_FOLDER_NAME);
        reach_desktop_icons_expect_arrivals(icons, x, y);
        reach_desktop_icons_run(icons, REACH_ITEM_MENU_ACTION_NEW_FOLDER, {});
        return true;
    case REACH_CONTEXT_MENU_COMMAND_DESKTOP_NEW_FILE:
        reach_desktop_icons_expect_created(icons, REACH_ITEM_MENU_NEW_FILE_NAME);
        reach_desktop_icons_expect_arrivals(icons, x, y);
        reach_desktop_icons_run(icons, REACH_ITEM_MENU_ACTION_NEW_FILE, {});
        return true;
    case REACH_CONTEXT_MENU_COMMAND_DESKTOP_PASTE:
        reach_desktop_icons_expect_arrivals(icons, x, y);
        reach_desktop_icons_run(icons, REACH_ITEM_MENU_ACTION_PASTE, {});
        return true;
    case REACH_CONTEXT_MENU_COMMAND_DESKTOP_UNDO:
        reach_desktop_icons_request_undo(icons);
        return true;
    case REACH_CONTEXT_MENU_COMMAND_DESKTOP_RUN_AS_ADMIN:
        reach_desktop_icons_run_at_menu(icons, REACH_ITEM_MENU_ACTION_RUN_AS_ADMIN, files);
        return true;
    case REACH_CONTEXT_MENU_COMMAND_DESKTOP_OPEN_LOCATION:
        reach_desktop_icons_run_at_menu(icons, REACH_ITEM_MENU_ACTION_OPEN_LOCATION, files);
        return true;
    case REACH_CONTEXT_MENU_COMMAND_DESKTOP_PRINT:
        reach_desktop_icons_run_at_menu(icons, REACH_ITEM_MENU_ACTION_PRINT, files);
        return true;
    case REACH_CONTEXT_MENU_COMMAND_DESKTOP_COMPRESS:
        reach_desktop_icons_expect_arrivals(icons, x, y);
        reach_desktop_icons_run_at_menu(icons, REACH_ITEM_MENU_ACTION_COMPRESS, files);
        return true;
    case REACH_CONTEXT_MENU_COMMAND_DESKTOP_CREATE_SHORTCUT:
        reach_desktop_icons_expect_arrivals(icons, x, y);
        reach_desktop_icons_run_at_menu(icons, REACH_ITEM_MENU_ACTION_CREATE_SHORTCUT, files);
        return true;
    case REACH_CONTEXT_MENU_COMMAND_DESKTOP_COPY_PATH:
        reach_desktop_icons_run_at_menu(icons, REACH_ITEM_MENU_ACTION_COPY_PATH, files);
        return true;
    case REACH_CONTEXT_MENU_COMMAND_DESKTOP_SET_WALLPAPER:
        reach_desktop_icons_run_at_menu(icons, REACH_ITEM_MENU_ACTION_SET_WALLPAPER, files);
        return true;
    default:
        return reach_desktop_icons_view_command(icons, command);
    }
}
