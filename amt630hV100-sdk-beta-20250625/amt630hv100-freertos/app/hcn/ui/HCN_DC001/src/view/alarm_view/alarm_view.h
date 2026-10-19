// src/view/alarm_view/alarm_view.h — 报警弹窗控制器
#ifndef ALARM_VIEW_H
#define ALARM_VIEW_H

#include "awtk.h"

BEGIN_C_DECLS

ret_t alarm_view_init(widget_t* win);   /* win = home_page（仅作 MVVM_BIND 锚点） */
ret_t alarm_view_deinit(void);          /* 若弹窗未关则强制关闭 */

END_C_DECLS
#endif
