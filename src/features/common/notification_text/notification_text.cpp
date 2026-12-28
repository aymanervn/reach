#include "reach/features/common/notification_text.h"

#include <chrono>
#include <iterator>
#include <math.h>
#include <stdio.h>

static const int64_t REACH_NOTIFICATION_MINUTE_MS = 60 * 1000;
static const int64_t REACH_NOTIFICATION_HOUR_MS = 60 * REACH_NOTIFICATION_MINUTE_MS;
static const int64_t REACH_NOTIFICATION_DAY_MS = 24 * REACH_NOTIFICATION_HOUR_MS;
static const size_t REACH_NOTIFICATION_AGE_TEXT_CAPACITY = 32;
static const float REACH_NOTIFICATION_BELL_SCALE = 0.875f;
static const float REACH_NOTIFICATION_BODY_GLYPH_ADVANCE = 0.55f;

static int32_t reach_notification_is_space(uint16_t value)
{
    return value <= 0x20 || (value >= 0x7F && value <= 0xA0) || value == 0x1680 ||
           (value >= 0x2000 && value <= 0x200A) || value == 0x2028 || value == 0x2029 ||
           value == 0x202F || value == 0x205F || value == 0x3000;
}

static void reach_notification_clean_text(uint16_t *text, size_t capacity)
{
    size_t length = 0;
    int32_t pending_space = 0;
    for (size_t index = 0; index < capacity && text[index] != 0; ++index)
    {
        uint16_t value = text[index];
        if (reach_notification_is_space(value))
        {
            pending_space = length > 0;
            continue;
        }
        if (pending_space)
        {
            text[length++] = ' ';
            pending_space = 0;
        }
        text[length++] = value;
    }
    text[length < capacity ? length : capacity - 1] = 0;
}

void reach_notification_clean_record(reach_notification_record *record)
{
    reach_notification_clean_text(record->app_name, REACH_NOTIFICATION_APP_NAME_CAPACITY);
    uint32_t kept = 0;
    for (uint32_t index = 0; index < record->line_count && index < REACH_NOTIFICATION_LINE_COUNT;
         ++index)
    {
        reach_notification_clean_text(record->lines[index], REACH_NOTIFICATION_LINE_CAPACITY);
        if (record->lines[index][0] == 0)
        {
            continue;
        }
        if (kept != index)
        {
            (void)reach_copy_utf16(record->lines[kept], REACH_NOTIFICATION_LINE_CAPACITY,
                                   record->lines[index]);
        }
        ++kept;
    }
    record->line_count = kept;
}

static int64_t reach_notification_age_ms(int64_t created_unix_ms)
{
    int64_t now = std::chrono::duration_cast<std::chrono::milliseconds>(
                      std::chrono::system_clock::now().time_since_epoch())
                      .count();
    return created_unix_ms > 0 && now > created_unix_ms ? now - created_unix_ms : 0;
}

void reach_notification_format_age(int64_t created_unix_ms, uint16_t *out, size_t capacity)
{
    int64_t age = reach_notification_age_ms(created_unix_ms);
    char text[REACH_NOTIFICATION_AGE_TEXT_CAPACITY] = "now";
    if (age >= REACH_NOTIFICATION_DAY_MS)
    {
        snprintf(text, sizeof(text), "%lldd ago", (long long)(age / REACH_NOTIFICATION_DAY_MS));
    }
    else if (age >= REACH_NOTIFICATION_HOUR_MS)
    {
        snprintf(text, sizeof(text), "%lldh ago", (long long)(age / REACH_NOTIFICATION_HOUR_MS));
    }
    else if (age >= REACH_NOTIFICATION_MINUTE_MS)
    {
        snprintf(text, sizeof(text), "%lldm ago", (long long)(age / REACH_NOTIFICATION_MINUTE_MS));
    }
    (void)reach_copy_ascii_to_utf16(out, capacity, text);
}

double reach_notification_next_age_change(int64_t created_unix_ms, double now_seconds)
{
    int64_t age = reach_notification_age_ms(created_unix_ms);
    int64_t step = age >= REACH_NOTIFICATION_DAY_MS    ? REACH_NOTIFICATION_DAY_MS
                   : age >= REACH_NOTIFICATION_HOUR_MS ? REACH_NOTIFICATION_HOUR_MS
                                                       : REACH_NOTIFICATION_MINUTE_MS;
    return created_unix_ms > 0 ? now_seconds + (double)(step - age % step) / 1000.0 : 0.0;
}

static int32_t reach_notification_icon_path(const uint16_t *aumid, uint16_t *out, size_t capacity)
{
    static const char prefix[] = "shell:AppsFolder\\";
    const size_t prefix_length = sizeof(prefix) - 1;
    if (aumid == nullptr || aumid[0] == 0 || reach_strlen_utf16(aumid) + prefix_length >= capacity)
    {
        return 0;
    }
    (void)reach_copy_ascii_to_utf16(out, capacity, prefix);
    (void)reach_copy_utf16(out + prefix_length, capacity - prefix_length, aumid);
    return 1;
}

reach_result reach_notification_push_icon(reach_render_command_buffer *commands,
                                          const reach_icon_service *icons, const uint16_t *aumid,
                                          int32_t icon_size_px, reach_rect_f32 bounds,
                                          const reach_theme *theme)
{
    uint16_t path[REACH_NOTIFICATION_AUMID_CAPACITY] = {};
    reach_render_command command = {};
    if (reach_notification_icon_path(aumid, path, REACH_NOTIFICATION_AUMID_CAPACITY))
    {
        command.icon_id = reach_icon_service_lookup(icons, path, icon_size_px);
        if (command.icon_id != 0)
        {
            command.type = REACH_RENDER_COMMAND_ICON;
            command.rect = bounds;
            command.color.a = 1.0f;
            return reach_render_command_buffer_push(commands, &command);
        }
        if (!reach_icon_service_failed(icons, path, icon_size_px))
        {
            return REACH_OK;
        }
    }
    const float size = bounds.width * REACH_NOTIFICATION_BELL_SCALE;
    command.type = REACH_RENDER_COMMAND_VECTOR_ICON;
    command.icon_id = REACH_VECTOR_ICON_BELL;
    command.rect = {bounds.x + (bounds.width - size) * 0.5f,
                    bounds.y + (bounds.height - size) * 0.5f, size, size};
    command.color = theme->text.secondary;
    return reach_render_command_buffer_push(commands, &command);
}

void reach_notification_prefetch_icon(reach_icon_service *icons, const uint16_t *aumid,
                                      int32_t icon_size_px)
{
    uint16_t path[REACH_NOTIFICATION_AUMID_CAPACITY] = {};
    if (reach_notification_icon_path(aumid, path, REACH_NOTIFICATION_AUMID_CAPACITY))
    {
        reach_icon_service_prefetch(icons, path, icon_size_px);
    }
}

void reach_notification_touch_icon(reach_icon_service *icons, const uint16_t *aumid,
                                   int32_t icon_size_px)
{
    uint16_t path[REACH_NOTIFICATION_AUMID_CAPACITY] = {};
    if (reach_notification_icon_path(aumid, path, REACH_NOTIFICATION_AUMID_CAPACITY))
    {
        reach_icon_service_touch(icons, path, icon_size_px);
    }
}

static int32_t reach_notification_splits_pair(const uint16_t *text, size_t at)
{
    return at > 0 && text[at - 1] >= 0xD800 && text[at - 1] <= 0xDBFF && text[at] >= 0xDC00 &&
           text[at] <= 0xDFFF;
}

static size_t reach_notification_fitting_length(const reach_text_measure_port *measure,
                                                uint16_t *text, size_t length, float text_size,
                                                float width)
{
    size_t low = 0;
    size_t high =
        length < REACH_NOTIFICATION_LINE_CAPACITY ? length : REACH_NOTIFICATION_LINE_CAPACITY - 1;
    while (low < high)
    {
        size_t middle = (low + high + 1) / 2;
        uint16_t next = text[middle];
        text[middle] = 0;
        float measured =
            reach_text_width_or_estimate(measure, text, text_size, REACH_TEXT_WEIGHT_NORMAL,
                                         REACH_NOTIFICATION_BODY_GLYPH_ADVANCE);
        text[middle] = next;
        if (measured <= width)
        {
            low = middle;
        }
        else
        {
            high = middle - 1;
        }
    }
    if (reach_notification_splits_pair(text, low))
    {
        --low;
    }
    if (low == 0 && length > 0)
    {
        low = reach_notification_splits_pair(text, 1) ? 2 : 1;
    }
    return low;
}

static void reach_notification_copy_line(uint16_t *out, const uint16_t *text, size_t length)
{
    if (length >= REACH_NOTIFICATION_LINE_CAPACITY)
    {
        length = REACH_NOTIFICATION_LINE_CAPACITY - 1;
        if (reach_notification_splits_pair(text, length))
        {
            --length;
        }
    }
    for (size_t index = 0; index < length; ++index)
    {
        out[index] = text[index];
    }
    out[length] = 0;
}

uint32_t reach_notification_wrap_body(const reach_notification_record *record,
                                      const reach_text_measure_port *measure, float text_size,
                                      float width, reach_notification_body *out)
{
    *out = {};
    uint16_t text[(REACH_NOTIFICATION_LINE_COUNT - 1) * REACH_NOTIFICATION_LINE_CAPACITY] = {};
    size_t length = 0;
    for (uint32_t line = 1; line < record->line_count && line < REACH_NOTIFICATION_LINE_COUNT;
         ++line)
    {
        if (length > 0)
        {
            if (length + 1 >= std::size(text))
            {
                break;
            }
            text[length++] = ' ';
        }
        for (const uint16_t *cursor = record->lines[line]; *cursor != 0; ++cursor)
        {
            if (length + 1 >= std::size(text))
            {
                break;
            }
            text[length++] = *cursor;
        }
    }
    if (length == 0)
    {
        return 0;
    }

    size_t end = reach_notification_fitting_length(measure, text, length, text_size, width);
    size_t next = end;
    for (size_t at = end + 1; end < length && at > 0; --at)
    {
        if (text[at - 1] == ' ')
        {
            end = at - 1;
            next = at;
            break;
        }
    }
    reach_notification_copy_line(out->lines[0], text, end);
    out->line_count = 1;
    if (next < length)
    {
        reach_notification_copy_line(out->lines[1], text + next, length - next);
        out->line_count = 2;
    }
    return out->line_count;
}

reach_result reach_notification_push_text(reach_render_command_buffer *commands,
                                          reach_rect_f32 rect, const uint16_t *text, float size,
                                          int32_t weight, int32_t alignment, reach_color color)
{
    if (text == nullptr || text[0] == 0 || rect.width <= 0.0f || rect.height <= 0.0f)
    {
        return REACH_OK;
    }
    reach_render_command command = {};
    command.type = REACH_RENDER_COMMAND_TEXT;
    command.rect = rect;
    command.text_size = size;
    command.text_weight = weight;
    command.text_alignment = alignment;
    command.text_ellipsis = 1;
    command.color = color;
    (void)reach_copy_utf16(command.text, REACH_NOTIFICATION_LINE_CAPACITY, text);
    return reach_render_command_buffer_push(commands, &command);
}

reach_result reach_notification_push_close_glyph(reach_render_command_buffer *commands,
                                                 reach_rect_f32 bounds, float glyph_size,
                                                 const reach_theme *theme)
{
    reach_render_command glyph = {};
    glyph.type = REACH_RENDER_COMMAND_VECTOR_ICON;
    glyph.icon_id = REACH_VECTOR_ICON_CLOSE;
    glyph.rect = {bounds.x + (bounds.width - glyph_size) * 0.5f,
                  bounds.y + (bounds.height - glyph_size) * 0.5f, glyph_size, glyph_size};
    glyph.color = theme->text.secondary;
    return reach_render_command_buffer_push(commands, &glyph);
}

reach_result reach_notification_push_close(reach_render_command_buffer *commands,
                                           reach_rect_f32 bounds, float radius, float glyph_size,
                                           const reach_theme *theme)
{
    reach_render_command shape = {};
    shape.type = REACH_RENDER_COMMAND_RECT;
    shape.rect = bounds;
    shape.radius = fminf(bounds.height * 0.5f, radius);
    shape.color = theme->fill.tertiary;
    const reach_result result = reach_render_command_buffer_push(commands, &shape);
    return result == REACH_OK
               ? reach_notification_push_close_glyph(commands, bounds, glyph_size, theme)
               : result;
}

uintptr_t reach_notification_find_window(reach_notification_service *notifications,
                                         const reach_window_tracking *windows,
                                         const uint16_t *aumid)
{
    if (aumid == nullptr || aumid[0] == 0)
    {
        return 0;
    }
    reach_application_identity identity = {};
    (void)reach_copy_utf16(identity.app_user_model_id, REACH_APPLICATION_TEXT_CAPACITY, aumid);
    const uintptr_t window = reach_window_tracking_find_app_window(windows, &identity);
    if (window != 0)
    {
        return window;
    }
    reach_notification_service_resolve_identity(notifications, aumid, &identity);
    return reach_window_tracking_find_app_window(windows, &identity);
}
