#include "display_tint_release.h"
#include "reach/adapters/windows/render_adapters.h"
void reach_tool_release_display_tint(void)
{
    reach_display_tint_port tint = {};
    if (reach_windows_create_display_tint(&tint) == REACH_OK)
    {
        (void)tint.clear();
    }
}
