#ifndef REACH_DESKTOP_HOST_INTERNAL_H
#define REACH_DESKTOP_HOST_INTERNAL_H

#include "reach/ports/desktop_host.h"
#include "reach/support/util.h"

#include <windows.h>

#include <atomic>
#include <mutex>
#include <vector>

struct reach_desktop_host
{
    std::atomic<HWND> progman_hwnd{nullptr};
    std::atomic<HWND> defview_workerw_hwnd{nullptr};
    std::atomic<HWND> defview_hwnd{nullptr};
    std::atomic<HWND> workerw_hwnd{nullptr};
    std::atomic<HWND> focus_barrier_hwnd{nullptr};
    std::atomic<HWND> primary_surface_hwnd{nullptr};
    std::mutex display_callback_mutex;
    reach_desktop_host_display_callback display_callback = nullptr;
    void *display_callback_user = nullptr;
    std::mutex wallpaper_child_callback_mutex;
    reach_desktop_host_wallpaper_child_callback wallpaper_child_callback = nullptr;
    void *wallpaper_child_callback_user = nullptr;
    HWINEVENTHOOK wpe_create_hook = nullptr;
    HWINEVENTHOOK wpe_destroy_hook = nullptr;
    HPOWERNOTIFY power_saving_notify = nullptr;
    HANDLE host_thread = nullptr;
    HANDLE host_ready_event = nullptr;
    std::atomic<DWORD> host_thread_id{0};
    std::atomic<int32_t> host_create_result{REACH_ERROR};
    int32_t sync_scheduled = 0;
    int32_t positioning_surfaces = 0;
    std::vector<HWND> surfaces;
};

void reach_desktop_host_publish_transparency_policy(void);
int32_t reach_desktop_host_process_path(HWND hwnd, wchar_t *path, DWORD path_count);
void reach_desktop_host_resize_wallpaper_children(reach_desktop_host *host);
void reach_desktop_host_unhook_winevent(HWINEVENTHOOK *hook);
void reach_desktop_host_untrack_open_with(void);
void reach_desktop_host_open_with_window_changed(HWND hwnd, DWORD event);
reach_result reach_desktop_host_sync_monitors(reach_desktop_host *host,
                                              const reach_rect_i32 *monitors, size_t count,
                                              size_t primary_index);
reach_result reach_desktop_host_sync_initial_monitors(reach_desktop_host *host);
reach_result reach_desktop_host_register_class(HINSTANCE instance, const wchar_t *class_name,
                                               WNDPROC proc);
void reach_desktop_host_virtual_screen(int *out_x, int *out_y, int *out_width, int *out_height);
void reach_desktop_host_notify_wallpaper_child_callback(reach_desktop_host *host, int32_t created);

#endif
