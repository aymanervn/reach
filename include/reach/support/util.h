#ifndef REACH_UTIL_H
#define REACH_UTIL_H

#include <stddef.h>
#include <stdint.h>
#include <assert.h>

#ifdef __cplusplus
extern "C"
{
#endif

    typedef enum reach_result
    {
        REACH_OK = 0,
        REACH_ERROR = 1,
        REACH_INVALID_ARGUMENT = 2,
        REACH_NOT_IMPLEMENTED = 3,
        REACH_DEVICE_LOST = 4
    } reach_result;

#define REACH_ASSERT(expr) assert(expr)
#define REACH_ASSERT_UI_THREAD() REACH_ASSERT(reach_ui_thread_is_current())

    typedef void (*reach_log_sink)(const char *level, const char *message);

    void reach_ui_thread_bind(void);
    int32_t reach_ui_thread_is_current(void);
    void reach_log_set_sink(reach_log_sink sink);
    void reach_log_info(const char *message);
    void reach_log_error(const char *message);

    static inline float reach_clamp01(float value)
    {
        return value < 0.0f ? 0.0f : (value > 1.0f ? 1.0f : value);
    }

    static inline uint16_t reach_ascii_lower(uint16_t value)
    {
        return value >= 'A' && value <= 'Z' ? (uint16_t)(value - 'A' + 'a') : value;
    }

    static inline uint16_t reach_ascii_upper(uint16_t value)
    {
        return value >= 'a' && value <= 'z' ? (uint16_t)(value - 'a' + 'A') : value;
    }

    size_t reach_strlen_utf16(const uint16_t *text);
    int32_t reach_utf16_compare(const uint16_t *a, const uint16_t *b);
    int32_t reach_utf16_equal(const uint16_t *a, const uint16_t *b);
    int32_t reach_utf16_equal_ascii_case_insensitive(const uint16_t *a, const uint16_t *b);
    int32_t reach_path_equals(const uint16_t *a, const uint16_t *b);
    reach_result reach_copy_utf16(uint16_t *dst, size_t dst_count, const uint16_t *src);
    reach_result reach_copy_ascii_to_utf16(uint16_t *dst, size_t dst_count, const char *src);
    reach_result reach_append_utf16(uint16_t *dst, size_t dst_count, const uint16_t *src);
    reach_result reach_format_utf16(uint16_t *dst, size_t dst_count, const char *utf8_format, ...);
    void reach_format_time_utf16(uint16_t *dst, size_t dst_count, int32_t minute_of_day);
    void reach_copy_path_stem_utf16(uint16_t *dst, size_t dst_count, const uint16_t *path);

#ifdef __cplusplus
}
#endif

#endif
