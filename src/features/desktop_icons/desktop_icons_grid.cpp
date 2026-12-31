#include "desktop_icons_internal.h"

#include <algorithm>
#include <cmath>
#include <iterator>

static constexpr float reach_desktop_icons_highlight_inset_dp = 2.0f;
static constexpr double reach_desktop_icons_aim_dwell_seconds = 0.18;

static bool reach_desktop_icons_blocked(const reach_desktop_icons *icons, reach_desktop_cell cell)
{
    const reach_rect_f32 rect =
        reach_desktop_icons_highlight_rect(icons, reach_desktop_icons_cell_rect(icons, cell));
    return std::any_of(icons->obstacles.begin(), icons->obstacles.end(),
                       [&](const reach_rect_f32 &obstacle)
                       { return reach_desktop_icons_overlap(rect, obstacle); });
}

struct reach_desktop_grid
{
    int32_t columns;
    int32_t rows;
    std::vector<uint8_t> taken;
    std::vector<uint8_t> interrupted;

    explicit reach_desktop_grid(const reach_desktop_icons *icons)
        : columns(icons->columns), rows(icons->rows),
          taken(static_cast<size_t>(icons->columns) * static_cast<size_t>(icons->rows)),
          interrupted(static_cast<size_t>(icons->columns))
    {
        for (int32_t column = 0; column < columns; ++column)
        {
            for (int32_t row = 0; row < rows; ++row)
            {
                const bool blocked = reach_desktop_icons_blocked(icons, {1, column, row});
                taken[at(column, row)] = blocked;
                if (blocked)
                {
                    interrupted[static_cast<size_t>(column)] = 1;
                }
            }
        }
    }

    size_t at(int32_t column, int32_t row) const
    {
        return static_cast<size_t>(column) * static_cast<size_t>(rows) + static_cast<size_t>(row);
    }

    bool available(reach_desktop_cell cell) const
    {
        return cell.placed && cell.column >= 0 && cell.row >= 0 && cell.column < columns &&
               cell.row < rows && !taken[at(cell.column, cell.row)];
    }

    void take(reach_desktop_cell cell)
    {
        if (available(cell))
        {
            taken[at(cell.column, cell.row)] = 1;
        }
    }

    reach_desktop_cell nearest(int32_t column, int32_t row) const
    {
        reach_desktop_cell best = {};
        int64_t best_distance = INT64_MAX;
        for (int32_t c = 0; c < columns; ++c)
        {
            for (int32_t r = 0; r < rows; ++r)
            {
                const int64_t dx = c - column;
                const int64_t dy = r - row;
                const int64_t distance = dx * dx + dy * dy;
                if (!taken[at(c, r)] && distance < best_distance)
                {
                    best = {1, c, r};
                    best_distance = distance;
                }
            }
        }
        return best;
    }

    reach_desktop_cell first() const
    {
        for (const bool any_column : {false, true})
        {
            for (size_t index = 0; index < taken.size(); ++index)
            {
                const reach_desktop_cell cell = cell_at(static_cast<ptrdiff_t>(index));
                if (!taken[index] && (any_column || !interrupted[static_cast<size_t>(cell.column)]))
                {
                    return cell;
                }
            }
        }
        return {};
    }

    reach_desktop_cell last() const
    {
        const auto open = std::find(taken.rbegin(), taken.rend(), uint8_t{0});
        return open == taken.rend() ? reach_desktop_cell{} : cell_at(taken.rend() - open - 1);
    }

    size_t open_count() const
    {
        return static_cast<size_t>(std::count(taken.begin(), taken.end(), uint8_t{0}));
    }

    reach_desktop_cell cell_at(ptrdiff_t index) const
    {
        return {1, static_cast<int32_t>(index / rows), static_cast<int32_t>(index % rows)};
    }
};

reach_rect_f32 reach_desktop_icons_cell_rect(const reach_desktop_icons *icons,
                                             reach_desktop_cell cell)
{
    const int32_t column = icons->align_left ? cell.column : icons->columns - 1 - cell.column;
    return {std::round(icons->grid_origin.x + (float)column * icons->cell_width),
            std::round(icons->grid_origin.y + (float)cell.row * icons->cell_height),
            icons->cell_width, icons->cell_height};
}

reach_rect_f32 reach_desktop_icons_highlight_rect(const reach_desktop_icons *icons,
                                                  reach_rect_f32 cell)
{
    const float inset = std::round(reach_desktop_icons_highlight_inset_dp * icons->scale);
    return {cell.x + inset, cell.y + inset, cell.width - 2.0f * inset, cell.height - 2.0f * inset};
}

static void reach_desktop_icons_name_more(reach_desktop_icons *icons)
{
    const auto shown =
        std::count_if(icons->list.begin(), icons->list.end(),
                      [](const reach_desktop_icon &icon) { return icon.cell.placed; });
    uint16_t name[REACH_DESKTOP_ITEM_TEXT_CAPACITY] = {};
    (void)reach_format_utf16(name, std::size(name), "%zu more",
                             icons->total - static_cast<size_t>(shown));
    if (!reach_utf16_equal(name, icons->more.item.name))
    {
        (void)reach_copy_utf16(icons->more.item.name, std::size(icons->more.item.name), name);
        icons->more.label.measured = false;
    }
}

void reach_desktop_icons_place(reach_desktop_icons *icons)
{
    reach_desktop_grid grid(icons);
    size_t active = 0;
    for (const reach_desktop_icon &icon : icons->list)
    {
        active += icon.leaving ? 0 : 1;
    }
    const bool overflows = icons->total > icons->list.size() || active > grid.open_count();
    icons->more.cell = overflows ? grid.last() : reach_desktop_cell{};
    grid.take(icons->more.cell);
    std::vector<reach_desktop_cell> before;
    before.reserve(icons->list.size());
    for (reach_desktop_icon &icon : icons->list)
    {
        before.push_back(icon.cell);
        icon.cell = {};
    }
    for (const bool saved : {true, false})
    {
        for (reach_desktop_icon &icon : icons->list)
        {
            if (!icon.leaving && icon.saved == saved && grid.available(icon.home))
            {
                icon.cell = icon.home;
                grid.take(icon.cell);
            }
        }
    }
    for (size_t index = 0; index < icons->list.size(); ++index)
    {
        reach_desktop_icon &icon = icons->list[index];
        if (!icon.leaving && icon.home.placed && !icon.cell.placed && grid.available(before[index]))
        {
            icon.cell = before[index];
            grid.take(icon.cell);
        }
    }
    for (reach_desktop_icon &icon : icons->list)
    {
        if (!icon.leaving && icon.home.placed && !icon.cell.placed)
        {
            icon.cell = grid.nearest(icon.home.column, icon.home.row);
            grid.take(icon.cell);
        }
    }
    for (reach_desktop_icon &icon : icons->list)
    {
        if (!icon.leaving && !icon.home.placed)
        {
            icon.home = icon.cell = grid.first();
            grid.take(icon.cell);
        }
    }
    for (reach_desktop_icon &icon : icons->list)
    {
        if (icon.arriving && icon.cell.placed)
        {
            icon.home = icon.cell;
        }
        icon.arriving = false;
    }
    if (icons->more.cell.placed)
    {
        reach_desktop_icons_name_more(icons);
    }
    for (reach_desktop_icon &icon : icons->list)
    {
        if (icon.leaving)
        {
            icon.cell = {};
        }
    }
}

void reach_desktop_icons_line_up(reach_desktop_icons *icons, const std::vector<size_t> &order)
{
    reach_desktop_grid grid(icons);
    size_t active = 0;
    for (const size_t index : order)
    {
        active += icons->list[index].leaving ? 0 : 1;
    }
    icons->more.cell = active > grid.open_count() ? grid.last() : reach_desktop_cell{};
    grid.take(icons->more.cell);
    const reach_desktop_cell last = {grid.columns > 0 && grid.rows > 0, grid.columns - 1,
                                     grid.rows - 1};
    for (const size_t index : order)
    {
        reach_desktop_icon &icon = icons->list[index];
        if (icon.leaving)
        {
            icon.cell = {};
            continue;
        }
        icon.cell = grid.first();
        icon.home = icon.cell.placed ? icon.cell : last;
        icon.saved = icon.home.placed != 0;
        grid.take(icon.cell);
    }
}

reach_desktop_cell reach_desktop_icons_cell_at(const reach_desktop_icons *icons, float x, float y)
{
    if (icons->columns <= 0 || icons->rows <= 0)
    {
        return {};
    }
    const auto at = [](float distance, float size, int32_t count)
    { return std::clamp((int32_t)std::floor(distance / size), 0, count - 1); };
    const int32_t visual = at(x - icons->grid_origin.x, icons->cell_width, icons->columns);
    return {1, icons->align_left ? visual : icons->columns - 1 - visual,
            at(y - icons->grid_origin.y, icons->cell_height, icons->rows)};
}

void reach_desktop_icons_aim(reach_desktop_icons *icons)
{
    reach_desktop_grid grid(icons);
    grid.take(icons->more.cell);
    int32_t left = icons->columns;
    int32_t top = icons->rows;
    int32_t right = -1;
    int32_t bottom = -1;
    for (reach_desktop_icon &icon : icons->list)
    {
        icon.target = {};
        if (!icon.selected)
        {
            grid.take(icon.cell);
        }
        else if (icon.cell.placed)
        {
            left = std::min(left, icon.cell.column);
            top = std::min(top, icon.cell.row);
            right = std::max(right, icon.cell.column);
            bottom = std::max(bottom, icon.cell.row);
        }
    }
    int32_t columns = 0;
    int32_t rows = 0;
    if (left <= right && top <= bottom)
    {
        columns = std::clamp((int32_t)std::lround((icons->align_left ? icons->drag_offset.x
                                                                     : -icons->drag_offset.x) /
                                                  icons->cell_width),
                             -left, icons->columns - 1 - right);
        rows = std::clamp((int32_t)std::lround(icons->drag_offset.y / icons->cell_height), -top,
                          icons->rows - 1 - bottom);
        for (reach_desktop_icon &icon : icons->list)
        {
            const reach_desktop_cell wanted = {1, icon.cell.column + columns, icon.cell.row + rows};
            if (icon.selected && icon.cell.placed && grid.available(wanted))
            {
                icon.target = wanted;
                grid.take(wanted);
            }
        }
        for (reach_desktop_icon &icon : icons->list)
        {
            if (icon.selected && icon.cell.placed && !icon.target.placed)
            {
                icon.target = grid.nearest(icon.cell.column + columns, icon.cell.row + rows);
                grid.take(icon.target);
            }
        }
    }
    bool any_moved = false;
    for (const reach_desktop_icon &icon : icons->list)
    {
        any_moved |= icon.target.placed &&
                     (icon.target.column != icon.cell.column || icon.target.row != icon.cell.row);
    }
    if (!any_moved || icons->drop_target != reach_desktop_icons_none ||
        icons->external_drop_spot != REACH_DESKTOP_DROP_NONE)
    {
        icons->aim_has_delta = false;
        icons->aim_due = 0.0;
        icons->aim_shown = false;
        reach_motion_set(&icons->aim_opacity, 0.0f);
    }
    else if (!icons->aim_has_delta || icons->aim_dx != columns || icons->aim_dy != rows)
    {
        icons->aim_has_delta = true;
        icons->aim_dx = columns;
        icons->aim_dy = rows;
        icons->aim_shown = false;
        reach_motion_set(&icons->aim_opacity, 0.0f);
        icons->aim_due = reach_motion_now_seconds() + reach_desktop_icons_aim_dwell_seconds;
    }
}
