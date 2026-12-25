#ifndef REACH_PORTS_PORT_CONTRACT_H
#define REACH_PORTS_PORT_CONTRACT_H

#include "reach/support/util.h"

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

    typedef void (*reach_port_fn_slot)(void);

    static inline int32_t reach_port_ops_present(const void *ops, size_t size)
    {
        REACH_ASSERT(ops != NULL);
        REACH_ASSERT(size % sizeof(reach_port_fn_slot) == 0);
        const reach_port_fn_slot *slots = (const reach_port_fn_slot *)ops;
        const size_t count = size / sizeof(reach_port_fn_slot);
        int32_t any = 0;
        int32_t all = count > 0;
        for (size_t index = 0; index < count; ++index)
        {
            if (slots[index] != NULL)
            {
                any = 1;
            }
            else
            {
                all = 0;
            }
        }
        REACH_ASSERT(!any || all);
        return any;
    }

#define REACH_PORT_PRESENT(port) reach_port_ops_present(&(port).ops, sizeof((port).ops))
#define REACH_PORT_PTR_PRESENT(port)                                                               \
    ((port) != NULL && reach_port_ops_present(&(port)->ops, sizeof((port)->ops)))
#define REACH_FLAT_PORT_PRESENT(port, first_op)                                                    \
    reach_port_ops_present(                                                                        \
        &(port).first_op,                                                                          \
        sizeof(port) - (size_t)((const uint8_t *)&(port).first_op - (const uint8_t *)&(port)))

#ifdef __cplusplus
}
#endif

#endif
