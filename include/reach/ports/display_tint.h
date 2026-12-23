#ifndef REACH_PORTS_DISPLAY_TINT_H
#define REACH_PORTS_DISPLAY_TINT_H

#include <stdint.h>

#include "reach/support/util.h"

#ifdef __cplusplus
extern "C"
{
#endif

    typedef struct reach_display_tint_port
    {
        reach_result (*set_temperature)(int32_t kelvin);
        reach_result (*clear)(void);
    } reach_display_tint_port;

#ifdef __cplusplus
}
#endif

#endif
