// src/view/home_view/ac_view.h — 空调面板：模式行/风量/内外循环
#ifndef AC_VIEW_H
#define AC_VIEW_H

#include "awtk.h"

BEGIN_C_DECLS

ret_t ac_view_init(widget_t* win);   // NULL 安全：旧 XML 下查不到控件即空操作
ret_t ac_view_deinit(void);

END_C_DECLS
#endif
