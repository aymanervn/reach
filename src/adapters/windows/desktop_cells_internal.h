#ifndef REACH_ADAPTERS_WINDOWS_DESKTOP_CELLS_INTERNAL_H
#define REACH_ADAPTERS_WINDOWS_DESKTOP_CELLS_INTERNAL_H

#include "reach/ports/desktop_items.h"

reach_result reach_desktop_cells_load(reach_desktop_placement *out_placements, size_t capacity,
                                      size_t *out_count);
reach_result reach_desktop_cells_save(const reach_desktop_placement *placements, size_t count);

#endif
