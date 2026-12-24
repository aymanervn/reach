#include "../src/adapters/windows/window_management/window_query_win32.h"

#include <stdio.h>

static int failures;

static void expect_true(int condition, const char *message)
{
    if (!condition)
    {
        ++failures;
        fprintf(stderr, "FAILED: %s\n", message);
    }
}

static const uint16_t *wide(const wchar_t *value)
{
    return reinterpret_cast<const uint16_t *>(value);
}

int main(void)
{
    expect_true(reach_window_identity_is_explorer_dialog(wide(L"C:\\Windows\\explorer.exe"),
                                                         wide(L"OperationStatusWindow")),
                "copy operation window is an Explorer dialog");
    expect_true(reach_window_identity_is_explorer_dialog(wide(L"c:\\windows\\EXPLORER.EXE"),
                                                         wide(L"#32770")),
                "standard Explorer dialog matching is case insensitive");
    expect_true(!reach_window_identity_is_explorer_dialog(wide(L"C:\\Windows\\explorer.exe"),
                                                          wide(L"CabinetWClass")),
                "Explorer folder windows are not dialogs");
    expect_true(!reach_window_identity_is_explorer_dialog(wide(L"C:\\Tools\\explorer.exe.backup"),
                                                          wide(L"OperationStatusWindow")),
                "similarly named executables are rejected");
    expect_true(
        !reach_window_identity_is_explorer_dialog(wide(L"C:\\Tools\\other.exe"), wide(L"#32770")),
        "dialogs from other applications are rejected");

    HWND no_owner = nullptr;
    HWND owner = reinterpret_cast<HWND>(static_cast<uintptr_t>(1));
    LONG_PTR dialog_style = WS_EX_DLGMODALFRAME | WS_EX_WINDOWEDGE | WS_EX_CONTROLPARENT;
    expect_true(
        reach_window_explorer_dialog_in_switcher(no_owner, wide(L"Delete File"), dialog_style),
        "an ownerless Explorer dialog is listed");
    expect_true(
        !reach_window_explorer_dialog_in_switcher(owner, wide(L"Delete File"), dialog_style),
        "an owned Explorer dialog is reached through its owner");
    expect_true(!reach_window_explorer_dialog_in_switcher(no_owner, wide(L""), dialog_style),
                "an untitled Explorer dialog is not listed");
    expect_true(!reach_window_explorer_dialog_in_switcher(no_owner, nullptr, dialog_style),
                "an Explorer dialog without a title is not listed");
    expect_true(!reach_window_explorer_dialog_in_switcher(no_owner, wide(L"Delete File"),
                                                          dialog_style | WS_EX_TOOLWINDOW),
                "an Explorer tool window is not listed");

    if (failures == 0)
    {
        printf("window query tests passed\n");
    }
    return failures == 0 ? 0 : 1;
}
