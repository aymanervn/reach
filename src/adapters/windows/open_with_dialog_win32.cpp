#include "open_with_dialog_win32.h"

#include <wchar.h>

int32_t reach_open_with_dialog_class_matches(const wchar_t *class_name)
{
    return class_name != nullptr && lstrcmpW(class_name, L"Open With") == 0;
}

int32_t reach_open_with_dialog_identity_matches(const wchar_t *class_name,
                                                const wchar_t *process_path)
{
    if (!reach_open_with_dialog_class_matches(class_name) || process_path == nullptr)
    {
        return 0;
    }

    const wchar_t *base = wcsrchr(process_path, L'\\');
    base = base != nullptr ? base + 1 : process_path;
    return lstrcmpiW(base, L"OpenWith.exe") == 0;
}

static int32_t reach_open_with_dialog_rect_contains(const RECT *outer, const RECT *inner)
{
    return inner->left >= outer->left && inner->top >= outer->top && inner->right <= outer->right &&
           inner->bottom <= outer->bottom;
}

int32_t reach_open_with_dialog_placement(const RECT *window, const RECT *visible_area,
                                         const RECT *target_area, RECT *out_window)
{
    if (window == nullptr || visible_area == nullptr || target_area == nullptr ||
        out_window == nullptr)
    {
        return 0;
    }

    if (reach_open_with_dialog_rect_contains(visible_area, window))
    {
        return 0;
    }

    LONG width = window->right - window->left;
    LONG height = window->bottom - window->top;
    LONG left = target_area->left + (target_area->right - target_area->left - width) / 2;
    LONG top = target_area->top + (target_area->bottom - target_area->top - height) / 2;
    if (left < target_area->left)
    {
        left = target_area->left;
    }
    if (top < target_area->top)
    {
        top = target_area->top;
    }

    out_window->left = left;
    out_window->top = top;
    out_window->right = left + width;
    out_window->bottom = top + height;
    return 1;
}
