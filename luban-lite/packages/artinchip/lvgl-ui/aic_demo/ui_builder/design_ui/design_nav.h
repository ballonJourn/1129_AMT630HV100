#ifndef DESIGN_NAV_H
#define DESIGN_NAV_H

#include "design_page.h"
#include "button_manager.h"
#include "window_manager.h"

/* 按键（button_manager 已做完防抖 / 长短按分类，这里只管页面怎么动） */
void design_nav_click(click_e click);
/* window_manager_set_target() 的落点：业务逻辑想切到哪个窗口 */
void design_nav_window(window_e w);

#endif
