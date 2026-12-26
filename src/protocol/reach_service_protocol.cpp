#include "reach/protocol/reach_service_protocol.h"

uint32_t reach_service_protocol_version(void)
{
    return 27;
}

int32_t reach_service_command_valid(uint32_t command)
{
    switch (command)
    {
    case REACH_SERVICE_COMMAND_PING:
    case REACH_SERVICE_COMMAND_ACTIVATE:
    case REACH_SERVICE_COMMAND_MINIMIZE:
    case REACH_SERVICE_COMMAND_PLACE:
    case REACH_SERVICE_COMMAND_CLOSE:
    case REACH_SERVICE_COMMAND_RESTACK:
    case REACH_SERVICE_COMMAND_MEASURE:
        return 1;
    default:
        return 0;
    }
}

int32_t reach_service_placement_valid(const reach_service_window_placement *placement)
{
    if (placement == nullptr)
    {
        return 0;
    }
    if (placement->flags == REACH_SERVICE_PLACE_WORK_AREA)
    {
        return placement->window == 0 && placement->width > 0 && placement->height > 0;
    }
    if (placement->window == 0)
    {
        return 0;
    }
    uint32_t kind =
        placement->flags & (REACH_SERVICE_PLACE_WINDOW_KINDS | REACH_SERVICE_PLACE_STACK_KINDS |
                            REACH_SERVICE_PLACE_CLEAR | REACH_SERVICE_PLACE_EDGE_COLOR);
    if (kind == 0 || (kind & (kind - 1)) != 0 ||
        (placement->flags & ~(kind | REACH_SERVICE_PLACE_END | REACH_SERVICE_PLACE_DROPPED |
                              REACH_SERVICE_PLACE_SNAPPED)) != 0 ||
        ((placement->flags & REACH_SERVICE_PLACE_SNAPPED) != 0 && kind != REACH_SERVICE_PLACE_SPOT))
    {
        return 0;
    }
    if ((kind & REACH_SERVICE_PLACE_SPOT) != 0)
    {
        return placement->width > 0 && placement->height > 0;
    }
    return placement->width >= 0 && placement->height >= 0;
}

static int32_t reach_service_placement_request_valid(const reach_service_request *request)
{
    if (request->placement_count == 0 || request->placement_count > REACH_SERVICE_MAX_PLACEMENTS ||
        request->lower_count != 0 || request->raise_count != 0 || request->restack_flags != 0)
    {
        return 0;
    }
    for (uint32_t index = 0; index < request->placement_count; ++index)
    {
        const reach_service_window_placement *placement = &request->placements[index];
        if (request->command == REACH_SERVICE_COMMAND_MEASURE
                ? placement->window == 0
                : !reach_service_placement_valid(placement))
        {
            return 0;
        }
    }
    return 1;
}

int32_t reach_service_request_valid(const reach_service_request *request)
{
    if (request == nullptr || request->version != reach_service_protocol_version() ||
        !reach_service_command_valid(request->command))
    {
        return 0;
    }

    if (request->command == REACH_SERVICE_COMMAND_PLACE ||
        request->command == REACH_SERVICE_COMMAND_MEASURE)
    {
        return reach_service_placement_request_valid(request);
    }
    if (request->placement_count != 0)
    {
        return 0;
    }

    if (request->command == REACH_SERVICE_COMMAND_RESTACK)
    {
        if (request->lower_count > REACH_SERVICE_MAX_WINDOWS ||
            request->raise_count > REACH_SERVICE_MAX_WINDOWS)
        {
            return 0;
        }
        uint32_t target_count = request->lower_count + request->raise_count;
        if (target_count == 0 || target_count > REACH_SERVICE_MAX_WINDOWS)
        {
            return 0;
        }
        if ((request->restack_flags &
             ~(REACH_SERVICE_RESTACK_RESTORE_TOP | REACH_SERVICE_RESTACK_KEEP_FOCUS)) != 0)
        {
            return 0;
        }
        return request->lower_count == 0 || request->window != 0;
    }

    if (request->lower_count != 0 || request->raise_count != 0 || request->restack_flags != 0)
    {
        return 0;
    }

    if (request->command == REACH_SERVICE_COMMAND_PING)
    {
        return 1;
    }

    return request->window != 0;
}
