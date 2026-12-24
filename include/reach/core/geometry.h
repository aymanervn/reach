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

    typedef struct reach_rect_i32
    {
        int32_t left;
        int32_t top;
        int32_t right;
        int32_t bottom;
    } reach_rect_i32;

    static inline int32_t reach_rect_i32_equal(reach_rect_i32 left, reach_rect_i32 right)
    {
        return left.left == right.left && left.top == right.top && left.right == right.right &&
               left.bottom == right.bottom;
    }

    static inline int32_t reach_rect_i32_width(reach_rect_i32 rect)
    {
        return rect.right - rect.left;
    }

    static inline int32_t reach_rect_i32_height(reach_rect_i32 rect)
    {
        return rect.bottom - rect.top;
    }

    static inline int32_t reach_rect_i32_empty(reach_rect_i32 rect)
    {
        return rect.right <= rect.left || rect.bottom <= rect.top;
    }

    static inline reach_rect_f32 reach_rect_i32_to_f32(reach_rect_i32 rect)
    {
        reach_rect_f32 result = {(float)rect.left, (float)rect.top,
                                 (float)reach_rect_i32_width(rect),
                                 (float)reach_rect_i32_height(rect)};
        return result;
    }

    static inline int32_t reach_near_i32(int32_t a, int32_t b, int32_t tolerance)
    {
        int32_t delta = a < b ? b - a : a - b;
        return delta <= tolerance;
    }

    static inline int32_t reach_rect_i32_near(reach_rect_i32 a, reach_rect_i32 b, int32_t tolerance)
    {
        return reach_near_i32(a.left, b.left, tolerance) &&
               reach_near_i32(a.top, b.top, tolerance) &&
               reach_near_i32(a.right, b.right, tolerance) &&
               reach_near_i32(a.bottom, b.bottom, tolerance);
    }

    static inline int32_t reach_rect_i32_contains(reach_rect_i32 rect, int32_t x, int32_t y)
    {
        return x >= rect.left && x < rect.right && y >= rect.top && y < rect.bottom;
    }

#ifdef __cplusplus
}
#endif

#endif
