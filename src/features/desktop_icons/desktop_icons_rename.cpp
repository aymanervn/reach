#include "desktop_icons_internal.h"

#include <algorithm>
#include <iterator>

static constexpr double reach_desktop_icons_paste_patience_seconds = 0.5;
static constexpr double reach_desktop_icons_paste_retry_seconds = 0.05;

size_t reach_desktop_icons_file_name(const uint16_t *path)
{
    size_t start = 0;
    for (size_t index = 0; path[index] != 0; ++index)
    {
        start = path[index] == '\\' ? index + 1 : start;
    }
    return start;
}

static size_t reach_desktop_icons_stem_length(const uint16_t *name, size_t length)
{
    for (size_t index = length; index > 1; --index)
    {
        if (name[index - 1] == '.')
        {
            return index - 1;
        }
    }
    return length;
}

static bool reach_desktop_icons_allows(uint16_t character)
{
    static const char16_t refused[] = u"\\/:*?\"<>|";
    return character >= ' ' &&
           std::find(std::begin(refused), std::end(refused), character) == std::end(refused);
}

void reach_desktop_icons_begin_rename(reach_desktop_icons *icons, size_t index)
{
    if (index >= icons->list.size() ||
        icons->list[index].item.kind == REACH_DESKTOP_ITEM_RECYCLE_BIN)
    {
        return;
    }
    const reach_desktop_item &item = icons->list[index].item;
    const size_t folder_length = reach_desktop_icons_file_name(item.path);
    const uint16_t *file_name = item.path + folder_length;
    const size_t name_length = reach_strlen_utf16(item.name);
    const size_t file_name_length = reach_strlen_utf16(file_name);
    const bool shows_file_name =
        name_length <= file_name_length &&
        std::equal(item.name, item.name + name_length, file_name) &&
        (name_length == file_name_length || file_name[name_length] == u'.');
    const uint16_t *text = shows_file_name ? item.name : file_name;
    const size_t length = reach_strlen_utf16(text);

    icons->edit_extension.assign(file_name + length, file_name + file_name_length);
    const size_t used = folder_length + icons->edit_extension.size();
    if (used >= REACH_DESKTOP_ITEM_TEXT_CAPACITY - 1)
    {
        return;
    }
    icons->editing = index;
    reach_text_edit_init(&icons->edit, std::min(REACH_DESKTOP_ITEM_TEXT_CAPACITY - 1 - used,
                                                (size_t)REACH_TEXT_EDIT_CAPACITY - 1));
    reach_text_edit_set_text(&icons->edit, text);
    icons->edit.selection_anchor = 0;
    icons->edit.caret =
        (int32_t)(item.folder || !icons->edit_extension.empty()
                      ? icons->edit.length
                      : reach_desktop_icons_stem_length(icons->edit.text, icons->edit.length));
    icons->current = icons->anchor = index;
    icons->layout_dirty = true;
}

static std::vector<uint16_t> reach_desktop_icons_typed_name(const reach_desktop_icons *icons)
{
    const uint16_t *start = icons->edit.text;
    const uint16_t *end = start + icons->edit.length;
    while (start < end && *start == ' ')
    {
        ++start;
    }
    while (end > start && (end[-1] == ' ' || (end[-1] == '.' && icons->edit_extension.empty())))
    {
        --end;
    }
    return {start, end};
}

void reach_desktop_icons_end_rename(reach_desktop_icons *icons, bool save)
{
    const size_t index = icons->editing;
    if (index == reach_desktop_icons_none)
    {
        return;
    }
    icons->editing = reach_desktop_icons_none;
    icons->paste_due = 0.0;
    icons->layout_dirty = true;
    const std::vector<uint16_t> typed = reach_desktop_icons_typed_name(icons);
    if (!save || typed.empty())
    {
        return;
    }
    reach_desktop_icon &icon = icons->list[index];
    const size_t folder_length = reach_desktop_icons_file_name(icon.item.path);
    if (typed.size() >= REACH_DESKTOP_ITEM_TEXT_CAPACITY ||
        folder_length + typed.size() + icons->edit_extension.size() >=
            REACH_DESKTOP_ITEM_TEXT_CAPACITY)
    {
        reach_desktop_icons_report_failure(icons, REACH_ITEM_MENU_ACTION_RENAME);
        return;
    }
    reach_desktop_item renamed = icon.item;
    uint16_t *end = renamed.path + folder_length;
    end = std::copy(typed.begin(), typed.end(), end);
    end = std::copy(icons->edit_extension.begin(), icons->edit_extension.end(), end);
    *end = 0;
    if (reach_utf16_equal(renamed.path, icon.item.path))
    {
        return;
    }
    for (size_t other = 0; other < icons->list.size(); ++other)
    {
        if (other != index && reach_path_equals(icons->list[other].item.path, renamed.path))
        {
            reach_desktop_icons_report_failure(icons, REACH_ITEM_MENU_ACTION_RENAME);
            return;
        }
    }
    std::fill(std::begin(renamed.name), std::end(renamed.name), 0);
    *std::copy(typed.begin(), typed.end(), renamed.name) = 0;
    reach_desktop_icons_run(icons, REACH_ITEM_MENU_ACTION_RENAME, {icon.item, renamed}, true);
    if (!icon.rename_pending)
    {
        reach_desktop_icons_remember_path(&icon);
    }
    icon.rename_pending = true;
    icon.item = renamed;
    icon.label = {};
}

void reach_desktop_icons_paste_text(reach_desktop_icons *icons)
{
    icons->paste_due = 0.0;
    if (icons->editing == reach_desktop_icons_none || icons->routes.read_text == nullptr)
    {
        return;
    }
    uint16_t text[REACH_TEXT_EDIT_CAPACITY] = {};
    if (icons->routes.read_text(icons->routes.user, text, std::size(text)) != REACH_OK)
    {
        const double now = reach_motion_now_seconds();
        if (now < icons->paste_until)
        {
            icons->paste_due = now + reach_desktop_icons_paste_retry_seconds;
        }
        else
        {
            reach_log_error("desktop icons: the clipboard could not be read");
        }
        return;
    }
    uint16_t previous = 0;
    for (const uint16_t *character = text; *character != 0; ++character)
    {
        const uint16_t ch = *character;
        if (!reach_desktop_icons_allows(ch))
        {
            previous = 0;
            continue;
        }
        const bool high = ch >= 0xD800 && ch <= 0xDBFF;
        const bool low = ch >= 0xDC00 && ch <= 0xDFFF;
        if (low)
        {
            if (previous >= 0xD800 && previous <= 0xDBFF)
            {
                (void)reach_text_edit_insert_char(&icons->edit, ch);
            }
            previous = 0;
            continue;
        }
        if (high)
        {
            const size_t limit =
                icons->edit.max_length > 0
                    ? std::min(icons->edit.max_length, (size_t)REACH_TEXT_EDIT_CAPACITY - 1)
                    : (size_t)REACH_TEXT_EDIT_CAPACITY - 1;
            if (character[1] < 0xDC00 || character[1] > 0xDFFF || icons->edit.length + 2 > limit)
            {
                previous = 0;
                continue;
            }
        }
        (void)reach_text_edit_insert_char(&icons->edit, ch);
        previous = ch;
    }
    icons->layout_dirty = true;
}

void reach_desktop_icons_edit_key(reach_desktop_icons *icons, const reach_ui_event *event)
{
    const reach_text_edit_modifiers modifiers = {
        (event->modifiers & REACH_UI_EVENT_MODIFIER_SHIFT) != 0, 0};
    const auto press = [&](reach_text_edit_key key)
    { (void)reach_text_edit_handle_key(&icons->edit, key, modifiers); };
    switch ((reach_desktop_key)event->id)
    {
    case REACH_DESKTOP_KEY_ENTER:
        reach_desktop_icons_end_rename(icons, true);
        break;
    case REACH_DESKTOP_KEY_ESCAPE:
        reach_desktop_icons_end_rename(icons, false);
        break;
    case REACH_DESKTOP_KEY_TEXT:
        if (reach_desktop_icons_allows((uint16_t)event->x))
        {
            (void)reach_text_edit_insert_char(&icons->edit, (uint16_t)event->x);
        }
        break;
    case REACH_DESKTOP_KEY_PASTE:
        icons->paste_until =
            reach_motion_now_seconds() + reach_desktop_icons_paste_patience_seconds;
        reach_desktop_icons_paste_text(icons);
        break;
    case REACH_DESKTOP_KEY_SELECT_ALL:
        reach_text_edit_select_all(&icons->edit);
        break;
    case REACH_DESKTOP_KEY_BACKSPACE:
        press(REACH_TEXT_EDIT_KEY_BACKSPACE);
        break;
    case REACH_DESKTOP_KEY_DELETE:
        press(REACH_TEXT_EDIT_KEY_DELETE);
        break;
    case REACH_DESKTOP_KEY_LEFT:
        press(REACH_TEXT_EDIT_KEY_LEFT);
        break;
    case REACH_DESKTOP_KEY_RIGHT:
        press(REACH_TEXT_EDIT_KEY_RIGHT);
        break;
    case REACH_DESKTOP_KEY_UP:
    case REACH_DESKTOP_KEY_HOME:
        press(REACH_TEXT_EDIT_KEY_HOME);
        break;
    case REACH_DESKTOP_KEY_DOWN:
    case REACH_DESKTOP_KEY_END:
        press(REACH_TEXT_EDIT_KEY_END);
        break;
    default:
        break;
    }
    icons->layout_dirty = true;
}
