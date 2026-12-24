#ifndef REACH_CORE_GEOMETRY_H
#define REACH_CORE_GEOMETRY_H

#include <math.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C"
{
#endif

    typedef struct reach_rect_f32
    {
        float x;
        float y;
        float width;
        float height;
    } reach_rect_f32;

    typedef struct reach_point_i32
    {
        int32_t x;
        int32_t y;
    } reach_point_i32;

    typedef struct reach_point_f32
    {
        float x;
        float y;
    } reach_point_f32;

    typedef struct reach_transform_f32
    {
        float scale_x;
        float scale_y;
        float offset_x;
        float offset_y;
    } reach_transform_f32;

#define REACH_RECT_UNION_CAPACITY 4

    typedef struct reach_rect_union
    {
        reach_rect_f32 rects[REACH_RECT_UNION_CAPACITY];
        uint32_t count;
    } reach_rect_union;

    static inline float reach_line_thickness(float pixels)
    {
        return pixels > 0.0f ? fmaxf(1.0f, roundf(pixels)) : 0.0f;
    }

    static inline int32_t reach_rect_contains(reach_rect_f32 rect, float x, float y)
    {
        return rect.width > 0.0f && rect.height > 0.0f && x >= rect.x && x < rect.x + rect.width &&
               y >= rect.y && y < rect.y + rect.height;
    }

    static inline int32_t reach_rect_contains_inclusive(reach_rect_f32 rect, float x, float y)
    {
        return rect.width > 0.0f && rect.height > 0.0f && x >= rect.x && x <= rect.x + rect.width &&
               y >= rect.y && y <= rect.y + rect.height;
    }

    static inline int32_t reach_rect_union_contains(const reach_rect_union *shape, float x, float y)
    {
        if (shape == 0)
        {
            return 0;
        }
        for (uint32_t index = 0; index < shape->count && index < REACH_RECT_UNION_CAPACITY; ++index)
        {
            if (reach_rect_contains(shape->rects[index], x, y))
            {
                return 1;
            }
        }
        return 0;
    }

    static inline int32_t reach_rect_identical(reach_rect_f32 a, reach_rect_f32 b)
    {
        return a.x == b.x && a.y == b.y && a.width == b.width && a.height == b.height;
    }

    static inline int32_t reach_rect_equal(reach_rect_f32 a, reach_rect_f32 b)
    {
        return fabsf(a.x - b.x) < 0.5f && fabsf(a.y - b.y) < 0.5f &&
               fabsf(a.width - b.width) < 0.5f && fabsf(a.height - b.height) < 0.5f;
    }

    static inline float reach_nested_radius(float outer_radius, float gap, float minimum)
    {
        return fmaxf(minimum, outer_radius - gap);
    }

#ifdef __cplusplus
}
#endif

#endif
