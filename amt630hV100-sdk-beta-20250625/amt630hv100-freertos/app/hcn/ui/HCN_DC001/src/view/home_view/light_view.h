// src/view/home_view/light_view.h — 灯光面板：模式行 + 总关大按钮
#ifndef LIGHT_VIEW_H
#define LIGHT_VIEW_H

#include "awtk.h"

BEGIN_C_DECLS

ret_t light_view_init(widget_t* win);   // NULL 安全：旧 XML 下查不到控件即空操作
ret_t light_view_deinit(void);

END_C_DECLS
#endif
