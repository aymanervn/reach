#include "reach/support/util.h"

#include <atomic>
#include <stdarg.h>
#include <stdio.h>
#include <thread>

static reach_log_sink reach_log_active_sink = nullptr;
static std::atomic<std::thread::id> reach_ui_thread_id{};

void reach_ui_thread_bind(void)
{
    reach_ui_thread_id.store(std::this_thread::get_id());
}

int32_t reach_ui_thread_is_current(void)
{
    const std::thread::id bound = reach_ui_thread_id.load();
    return bound == std::thread::id() || bound == std::this_thread::get_id() ? 1 : 0;
}

void reach_log_set_sink(reach_log_sink sink)
{
    reach_log_active_sink = sink;
}

void reach_log_info(const char *message)
{
    if (message == nullptr)
    {
        return;
    }

    if (reach_log_active_sink != nullptr)
    {
        reach_log_active_sink("info", message);
        return;
    }

    fputs("[reach] ", stderr);
    fputs(message, stderr);
    fputc('\n', stderr);
}

void reach_log_error(const char *message)
{
    if (message == nullptr)
    {
        return;
    }

    if (reach_log_active_sink != nullptr)
    {
        reach_log_active_sink("error", message);
        return;
    }

    fputs("[reach:error] ", stderr);
    fputs(message, stderr);
    fputc('\n', stderr);
}

size_t reach_strlen_utf16(const uint16_t *text)
{
    if (text == nullptr)
    {
        return 0;
    }

    size_t length = 0;
    while (text[length] != 0)
    {
        ++length;
    }
    return length;
}

int32_t reach_utf16_compare(const uint16_t *a, const uint16_t *b)
{
    size_t index = 0;
    while (a[index] != 0 && a[index] == b[index])
    {
        ++index;
    }
    return a[index] == b[index] ? 0 : (a[index] < b[index] ? -1 : 1);
}

int32_t reach_utf16_equal(const uint16_t *a, const uint16_t *b)
{
    if (a == nullptr || b == nullptr)
    {
        return a == b;
    }

    size_t index = 0;
    while (a[index] != 0 || b[index] != 0)
    {
        if (a[index] != b[index])
        {
            return 0;
        }
        ++index;
    }
    return 1;
}

int32_t reach_utf16_equal_ascii_case_insensitive(const uint16_t *a, const uint16_t *b)
{
    if (a == nullptr || b == nullptr)
    {
        return a == b;
    }

    size_t index = 0;
    while (a[index] != 0 && b[index] != 0)
    {
        if (reach_ascii_lower(a[index]) != reach_ascii_lower(b[index]))
        {
            return 0;
        }
        ++index;
    }
    return a[index] == b[index];
}

int32_t reach_path_equals(const uint16_t *a, const uint16_t *b)
{
    if (a == nullptr || b == nullptr)
    {
        return a == b;
    }

    size_t index = 0;
    while (a[index] != 0 && b[index] != 0)
    {
        uint16_t left = a[index] == '/' ? '\\' : reach_ascii_lower(a[index]);
        uint16_t right = b[index] == '/' ? '\\' : reach_ascii_lower(b[index]);
        if (left != right)
        {
            return 0;
        }
        ++index;
    }
    return a[index] == b[index];
}

reach_result reach_copy_utf16(uint16_t *dst, size_t dst_count, const uint16_t *src)
{
    if (dst == nullptr || dst_count == 0 || src == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }

    size_t index = 0;
    while (index + 1 < dst_count && src[index] != 0)
    {
        dst[index] = src[index];
        ++index;
    }

    dst[index] = 0;
    return src[index] == 0 ? REACH_OK : REACH_ERROR;
}

reach_result reach_copy_ascii_to_utf16(uint16_t *dst, size_t dst_count, const char *src)
{
    if (dst == nullptr || dst_count == 0 || src == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }

    size_t index = 0;
    while (index + 1 < dst_count && src[index] != 0)
    {
        dst[index] = (uint16_t)(unsigned char)src[index];
        ++index;
    }

    dst[index] = 0;
    return src[index] == 0 ? REACH_OK : REACH_ERROR;
}

reach_result reach_append_utf16(uint16_t *dst, size_t dst_count, const uint16_t *src)
{
    if (dst == nullptr || dst_count == 0 || src == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }

    size_t length = 0;
    while (length < dst_count && dst[length] != 0)
    {
        ++length;
    }
    if (length == dst_count)
    {
        return REACH_INVALID_ARGUMENT;
    }
    return reach_copy_utf16(dst + length, dst_count - length, src);
}

static size_t reach_decode_utf8(const char *text, uint32_t *out_code_point)
{
    const auto *bytes = reinterpret_cast<const unsigned char *>(text);
    static const uint32_t minimums[] = {0, 0x80, 0x800, 0x10000};
    const size_t extra = bytes[0] < 0x80             ? 0
                         : (bytes[0] & 0xE0) == 0xC0 ? 1
                         : (bytes[0] & 0xF0) == 0xE0 ? 2
                         : (bytes[0] & 0xF8) == 0xF0 ? 3
                                                     : 4;
    *out_code_point = 0xFFFD;
    if (extra == 4)
    {
        return 1;
    }

    uint32_t value = extra == 0 ? bytes[0] : bytes[0] & (0x3Fu >> extra);
    for (size_t index = 1; index <= extra; ++index)
    {
        if ((bytes[index] & 0xC0) != 0x80)
        {
            return index;
        }
        value = (value << 6) | (bytes[index] & 0x3Fu);
    }
    if (value >= minimums[extra] && value <= 0x10FFFF && (value < 0xD800 || value > 0xDFFF))
    {
        *out_code_point = value;
    }
    return extra + 1;
}

reach_result reach_format_utf16(uint16_t *dst, size_t dst_count, const char *utf8_format, ...)
{
    if (dst == nullptr || dst_count == 0 || utf8_format == nullptr)
    {
        return REACH_INVALID_ARGUMENT;
    }

    dst[0] = 0;
    char text[512] = {};
    va_list arguments;
    va_start(arguments, utf8_format);
    const int length = vsnprintf(text, sizeof(text), utf8_format, arguments);
    va_end(arguments);
    if (length < 0)
    {
        return REACH_ERROR;
    }

    size_t read = 0;
    size_t written = 0;
    while (text[read] != 0)
    {
        uint32_t code_point = 0;
        read += reach_decode_utf8(text + read, &code_point);
        const size_t units = code_point > 0xFFFF ? 2 : 1;
        if (written + units >= dst_count)
        {
            dst[written] = 0;
            return REACH_ERROR;
        }
        if (units == 2)
        {
            code_point -= 0x10000;
            dst[written++] = (uint16_t)(0xD800 + (code_point >> 10));
            dst[written++] = (uint16_t)(0xDC00 + (code_point & 0x3FF));
        }
        else
        {
            dst[written++] = (uint16_t)code_point;
        }
    }
    dst[written] = 0;
    return (size_t)length < sizeof(text) ? REACH_OK : REACH_ERROR;
}

void reach_format_time_utf16(uint16_t *dst, size_t dst_count, int32_t minute_of_day)
{
    const int32_t normalized = ((minute_of_day % 1440) + 1440) % 1440;
    const int32_t hour = normalized / 60;
    (void)reach_format_utf16(dst, dst_count, "%d:%02d %s", hour % 12 == 0 ? 12 : hour % 12,
                             normalized % 60, hour >= 12 ? "PM" : "AM");
}

void reach_copy_path_stem_utf16(uint16_t *dst, size_t dst_count, const uint16_t *path)
{
    if (dst == nullptr || dst_count == 0)
    {
        return;
    }

    dst[0] = 0;
    if (path == nullptr)
    {
        return;
    }

    const uint16_t *name = path;
    for (const uint16_t *cursor = path; *cursor != 0; ++cursor)
    {
        if (*cursor == '\\' || *cursor == '/')
        {
            name = cursor + 1;
        }
    }

    size_t name_length = reach_strlen_utf16(name);
    size_t end = name_length;
    for (size_t index = name_length; index > 0; --index)
    {
        if (name[index - 1] == '.')
        {
            end = index - 1;
            break;
        }
    }
    if (end == 0)
    {
        end = name_length;
    }

    size_t write = 0;
    while (write + 1 < dst_count && write < end)
    {
        dst[write] = name[write];
        ++write;
    }
    dst[write] = 0;
}
