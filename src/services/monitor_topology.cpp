#include "reach/services/monitor_topology.h"

#include "reach/services/monitor_refresh_retry.h"
#include "reach/support/motion.h"

#include <vector>

static const double REACH_MONITOR_TOPOLOGY_CONFIRM_DELAY_SECONDS = 0.15;

void reach_monitor_refresh_retry_reset(reach_monitor_refresh_retry *retry)
{
    REACH_ASSERT_UI_THREAD();
    retry->failures = 0;
    retry->scheduled = 0;
}

int32_t reach_monitor_refresh_retry_defer(reach_monitor_refresh_retry *retry)
{
    REACH_ASSERT_UI_THREAD();
    ++retry->failures;
    if (retry->failures > 2)
    {
        retry->scheduled = 0;
        return 0;
    }

    retry->next_attempt_seconds = reach_motion_now_seconds() + 0.15 * (double)retry->failures;
    retry->scheduled = 1;
    return 1;
}

int32_t reach_monitor_refresh_retry_due(const reach_monitor_refresh_retry *retry)
{
    REACH_ASSERT_UI_THREAD();
    return retry->scheduled && reach_motion_now_seconds() >= retry->next_attempt_seconds;
}

uint32_t reach_monitor_refresh_retry_wait_ms(const reach_monitor_refresh_retry *retry)
{
    REACH_ASSERT_UI_THREAD();
    double remaining_ms = (retry->next_attempt_seconds - reach_motion_now_seconds()) * 1000.0;
    return remaining_ms > 1.0 ? (uint32_t)remaining_ms : 1u;
}

void reach_monitor_topology_cancel(reach_monitor_topology *topology)
{
    REACH_ASSERT_UI_THREAD();
    topology->hint_active = 0;
    topology->confirmation_scheduled = 0;
    topology->confirmation_attempted = 0;
}

void reach_monitor_topology_request(reach_monitor_topology *topology)
{
    REACH_ASSERT_UI_THREAD();
    topology->hint_active = 1;
    topology->confirmation_scheduled = 0;
    topology->confirmation_attempted = 0;
}

void reach_monitor_topology_confirm_later(reach_monitor_topology *topology)
{
    REACH_ASSERT_UI_THREAD();
    topology->confirmation_due_seconds =
        reach_motion_now_seconds() + REACH_MONITOR_TOPOLOGY_CONFIRM_DELAY_SECONDS;
    topology->confirmation_scheduled = 1;
    topology->confirmation_attempted = 1;
}

int32_t reach_monitor_topology_confirmation_due(const reach_monitor_topology *topology)
{
    REACH_ASSERT_UI_THREAD();
    return topology->confirmation_scheduled &&
           reach_motion_now_seconds() >= topology->confirmation_due_seconds;
}

uint32_t reach_monitor_topology_confirmation_wait_ms(const reach_monitor_topology *topology)
{
    REACH_ASSERT_UI_THREAD();
    double remaining_ms =
        (topology->confirmation_due_seconds - reach_motion_now_seconds()) * 1000.0;
    return remaining_ms > 1.0 ? (uint32_t)remaining_ms : 1u;
}

static int32_t reach_monitor_topology_info_equal(const reach_monitor_info &left,
                                                 const reach_monitor_info &right)
{
    return left.id == right.id && left.primary == right.primary && left.dpi_x == right.dpi_x &&
           left.dpi_y == right.dpi_y && left.refresh_rate_hz == right.refresh_rate_hz &&
           reach_rect_i32_equal(left.bounds, right.bounds) &&
           reach_rect_i32_equal(left.work_area, right.work_area);
}

reach_monitor_topology_result reach_monitor_topology_refresh(reach_monitor_port *port)
{
    REACH_ASSERT_UI_THREAD();
    if (port == nullptr || port->list == nullptr || port->ops.refresh == nullptr ||
        port->ops.count == nullptr || port->ops.get == nullptr)
    {
        return REACH_MONITOR_TOPOLOGY_FAILED;
    }

    std::vector<reach_monitor_info> previous;
    size_t previous_count = port->ops.count(port->list);
    previous.reserve(previous_count);
    for (size_t index = 0; index < previous_count; ++index)
    {
        const reach_monitor_info *monitor = port->ops.get(port->list, index);
        if (monitor == nullptr)
        {
            return REACH_MONITOR_TOPOLOGY_FAILED;
        }
        previous.push_back(*monitor);
    }

    if (port->ops.refresh(port->list) != REACH_OK)
    {
        return REACH_MONITOR_TOPOLOGY_FAILED;
    }

    size_t current_count = port->ops.count(port->list);
    if (current_count == 0)
    {
        return REACH_MONITOR_TOPOLOGY_FAILED;
    }
    if (previous_count != current_count)
    {
        return REACH_MONITOR_TOPOLOGY_CHANGED;
    }

    std::vector<int32_t> matched(current_count, 0);
    for (const reach_monitor_info &old_monitor : previous)
    {
        int32_t found = 0;
        for (size_t index = 0; index < current_count; ++index)
        {
            const reach_monitor_info *current = port->ops.get(port->list, index);
            if (current == nullptr)
            {
                return REACH_MONITOR_TOPOLOGY_FAILED;
            }
            if (!matched[index] && reach_monitor_topology_info_equal(old_monitor, *current))
            {
                matched[index] = 1;
                found = 1;
                break;
            }
        }
        if (!found)
        {
            return REACH_MONITOR_TOPOLOGY_CHANGED;
        }
    }
    return REACH_MONITOR_TOPOLOGY_UNCHANGED;
}
