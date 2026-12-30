#ifndef REACH_SUPPORT_BUFFER_CAPACITY_H
#define REACH_SUPPORT_BUFFER_CAPACITY_H

#include <stddef.h>
#include <stdint.h>

static inline size_t reach_buffer_capacity(size_t current, size_t required, size_t limit)
{
    if (required <= current)
        return required <= current / 4 ? required * 2 : current;
    size_t growth = current / 2;
    size_t grown = growth > limit - current ? limit : current + growth;
    return required > grown ? required : grown;
}

#endif
