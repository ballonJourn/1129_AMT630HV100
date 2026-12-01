#include "window_manager.h"
#include "design_nav.h"

/* 窗口 = 设计稿页面（见 design_ui/design_nav.c）。业务逻辑仍然按窗口说话：
 * window_manager_set_target(WINDOW_DVR / WINDOW_MAIN / WINDOW_MENU ...)，页面怎么换由 design_nav 管。 */
static window_e active_window = WINDOW_MAIN;

void window_manager_set_target(window_e new_window)
{
    design_nav_window(new_window);
}

/* design_nav 换页后回报当前窗口 */
void window_manager_notify(window_e w)
{
    active_window = w;
}

window_e window_manager_get()
{
    return active_window;
}

bool window_manager_is_active(window_e id)
{
    return active_window == id;
}
