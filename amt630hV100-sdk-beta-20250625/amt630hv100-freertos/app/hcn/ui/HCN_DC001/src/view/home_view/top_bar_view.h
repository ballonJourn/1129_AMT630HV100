// src/view/home_view/top_bar_view.h — 顶栏：时钟 + 状态图标
#ifndef TOP_BAR_VIEW_H
#define TOP_BAR_VIEW_H

#include "awtk.h"

BEGIN_C_DECLS

ret_t top_bar_view_init(widget_t* win);     // NULL 安全：旧 XML 下查不到控件即空操作
ret_t top_bar_view_deinit(void);
ret_t top_bar_view_set_visible(bool_t visible);  // 全屏页（update_page 等）临时隐藏/恢复顶栏

END_C_DECLS
#endif
