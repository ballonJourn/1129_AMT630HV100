// src/view/home_view/dock_view.h — 左dock + 右列按钮（选中态+点击驱动 ui_state）
#ifndef HOME_DOCK_VIEW_H
#define HOME_DOCK_VIEW_H

#include "awtk.h"

BEGIN_C_DECLS

ret_t dock_view_init(widget_t* win);
ret_t dock_view_deinit(void);

END_C_DECLS
#endif
