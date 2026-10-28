// src/view/home_view/dash_view.h — 中央仪表(挡位/速度/km·h)
#ifndef DASH_VIEW_H
#define DASH_VIEW_H

#include "awtk.h"

BEGIN_C_DECLS

ret_t dash_view_init(widget_t* win);
ret_t dash_view_deinit(void);

/* 车速显示值换算：km 原始值 → 当前单位制显示值（mile 时 ×0.621371 四舍五入）。
 * 主页 dash_view 与倒车页 reverse_view 共用，单位制取 settings_vm_get_unit() */
int dash_speed_display(int32_t speed_km);

END_C_DECLS
#endif
