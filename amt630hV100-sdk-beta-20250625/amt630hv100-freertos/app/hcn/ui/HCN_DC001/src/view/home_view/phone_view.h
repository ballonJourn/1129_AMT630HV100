// src/view/home_view/phone_view.h — 左面板电话页（三态：来电/通话/空闲，bt_model 驱动）
#ifndef HOME_PHONE_VIEW_H
#define HOME_PHONE_VIEW_H

#include "awtk.h"

BEGIN_C_DECLS

ret_t phone_view_init(widget_t* win);
ret_t phone_view_deinit(void);

END_C_DECLS
#endif
