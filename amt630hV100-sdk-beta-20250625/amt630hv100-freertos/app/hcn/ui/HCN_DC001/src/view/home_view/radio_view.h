// src/view/home_view/radio_view.h — 收音机：左面板显示 + 中央搜索弹层
#ifndef RADIO_VIEW_H
#define RADIO_VIEW_H

#include "awtk.h"

BEGIN_C_DECLS

ret_t radio_view_init(widget_t* win);   // NULL 安全：旧 XML 下查不到控件即空操作
ret_t radio_view_deinit(void);

END_C_DECLS
#endif
