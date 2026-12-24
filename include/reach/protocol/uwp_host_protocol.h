#ifndef REACH_PROTOCOL_UWP_HOST_PROTOCOL_H
#define REACH_PROTOCOL_UWP_HOST_PROTOCOL_H

#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

    typedef enum reach_uwp_host_command
    {
        REACH_UWP_HOST_COMMAND_CLOAK = 1,
        REACH_UWP_HOST_COMMAND_VISIBILITY = 2,
        REACH_UWP_HOST_COMMAND_ALLOW_FOREGROUND = 3,
        REACH_UWP_HOST_COMMAND_CLOSED = 4
    } reach_uwp_host_command;

    typedef struct reach_uwp_host_request
    {
        uint64_t window;
        uint32_t command;
        int32_t enabled;
    } reach_uwp_host_request;

    typedef struct reach_uwp_host_response
    {
        int32_t result;
    } reach_uwp_host_response;

#ifdef __cplusplus
}
#endif

#endif
