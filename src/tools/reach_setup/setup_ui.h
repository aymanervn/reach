#ifndef REACH_SETUP_UI_H
#define REACH_SETUP_UI_H

#include <stdint.h>
#include <windows.h>

#include <string>
#include <vector>

enum
{
    REACH_SETUP_UI_ELEMENT_NONE = 0,
    REACH_SETUP_UI_ELEMENT_SECONDARY = 1,
    REACH_SETUP_UI_ELEMENT_PRIMARY = 2,
    REACH_SETUP_UI_ELEMENT_COMPONENT_BASE = 100
};

struct reach_setup_ui;

struct reach_setup_component
{
    std::wstring heading;
    std::wstring description;
    int32_t icon;
    int32_t checked;
};

struct reach_setup_card
{
    std::wstring heading;
    std::wstring body;
};

struct reach_setup_ui_state
{
    std::wstring title;
    std::wstring subtitle;
    std::wstring primary_text;
    std::wstring secondary_text;
    std::wstring status;
    std::vector<reach_setup_card> cards;
    std::vector<reach_setup_component> components;
    int32_t primary_enabled;
    int32_t secondary_enabled;
    int32_t primary_shield;
    int32_t status_error;
    int32_t progress_visible;
    int32_t progress;
    int32_t busy;
    int32_t close_when_set;
    int32_t phase;
};

typedef void (*reach_setup_ui_click_fn)(reach_setup_ui *ui, int32_t element, void *user);

struct reach_setup_ui
{
    HINSTANCE instance;
    const reach_setup_ui_state *initial_state;
    reach_setup_ui_click_fn on_click;
    void *user;
    HWND window;
    int32_t phase;
};

int32_t reach_setup_ui_run(reach_setup_ui *ui);

void reach_setup_ui_set_state(reach_setup_ui *ui, const reach_setup_ui_state *state);

void reach_setup_ui_post_progress(reach_setup_ui *ui, int32_t percent, const wchar_t *status);

void reach_setup_ui_post_state(reach_setup_ui *ui, reach_setup_ui_state *state);

#endif