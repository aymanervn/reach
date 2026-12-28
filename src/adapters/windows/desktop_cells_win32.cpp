#include "desktop_cells_internal.h"
#include "utf16_file_internal.h"

#include "reach/adapters/windows/config_adapters.h"

#include <windows.h>
#include <shlwapi.h>

#include <algorithm>
#include <stdio.h>
#include <string>

static const wchar_t *REACH_DESKTOP_CELLS_HEADER = L"[positions]\r\n";

static bool reach_desktop_cells_path(wchar_t (&path)[MAX_PATH])
{
    return reach_windows_default_config_path(reinterpret_cast<uint16_t *>(path), MAX_PATH) ==
               REACH_OK &&
           PathRemoveFileSpecW(path) && PathAppendW(path, L"desktop-icons.ini");
}

static bool reach_desktop_cells_parse(const std::wstring &line, reach_desktop_placement *out)
{
    unsigned int index = 0;
    int column = 0;
    int row = 0;
    int text_start = -1;
    if (swscanf_s(line.c_str(), L"%u=%d,%d,%n", &index, &column, &row, &text_start) != 3 ||
        text_start < 0 || column < 0 || row < 0 || column >= REACH_DESKTOP_CELL_LIMIT ||
        row >= REACH_DESKTOP_CELL_LIMIT)
    {
        return false;
    }
    const std::wstring path = line.substr(static_cast<size_t>(text_start));
    if (path.size() >= REACH_DESKTOP_ITEM_TEXT_CAPACITY)
    {
        return false;
    }
    *out = {};
    out->kind = path.empty() ? REACH_DESKTOP_ITEM_RECYCLE_BIN : REACH_DESKTOP_ITEM_FILE;
    out->cell = {1, column, row};
    (void)reach_copy_utf16(out->path, REACH_DESKTOP_ITEM_TEXT_CAPACITY,
                           reinterpret_cast<const uint16_t *>(path.c_str()));
    return true;
}

reach_result reach_desktop_cells_load(reach_desktop_placement *out_placements, size_t capacity,
                                      size_t *out_count)
{
    *out_count = 0;
    wchar_t path[MAX_PATH] = {};
    std::wstring text;
    if (!reach_desktop_cells_path(path) || reach_utf16_file_read(path, &text) != REACH_OK)
    {
        return REACH_ERROR;
    }
    for (size_t start = 0; start < text.size() && *out_count < capacity;)
    {
        const size_t end = std::min(text.find_first_of(L"\r\n", start), text.size());
        if (reach_desktop_cells_parse(text.substr(start, end - start), &out_placements[*out_count]))
        {
            *out_count += 1;
        }
        start = end + 1;
    }
    return REACH_OK;
}

reach_result reach_desktop_cells_save(const reach_desktop_placement *placements, size_t count)
{
    wchar_t path[MAX_PATH] = {};
    if (!reach_desktop_cells_path(path))
    {
        return REACH_ERROR;
    }
    std::wstring text = REACH_DESKTOP_CELLS_HEADER;
    for (size_t index = 0; index < count; ++index)
    {
        const reach_desktop_placement &placement = placements[index];
        text += std::to_wstring(index) + L"=" + std::to_wstring(placement.cell.column) + L"," +
                std::to_wstring(placement.cell.row) + L"," +
                reinterpret_cast<const wchar_t *>(placement.path) + L"\r\n";
    }
    return reach_utf16_file_write_atomic(path, text);
}
