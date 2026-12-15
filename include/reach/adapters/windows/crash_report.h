#ifndef REACH_ADAPTERS_WINDOWS_CRASH_REPORT_H
#define REACH_ADAPTERS_WINDOWS_CRASH_REPORT_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

#define REACH_CRASH_REPORT_BUILD_ID_CAPACITY 48u

    int32_t reach_crash_report_build_id_any_thread(char *out_id, size_t capacity);

    void reach_crash_report_begin_run(void);

    void reach_crash_report_end_run(void);

#ifdef __cplusplus
}
#endif

#endif
