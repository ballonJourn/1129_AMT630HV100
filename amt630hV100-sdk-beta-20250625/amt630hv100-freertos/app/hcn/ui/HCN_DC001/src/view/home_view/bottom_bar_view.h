// src/view/home_view/bottom_bar_view.h
#ifndef BOTTOM_BAR_VIEW_H
#define BOTTOM_BAR_VIEW_H

#include "awtk.h"

BEGIN_C_DECLS

ret_t bottom_bar_view_init(widget_t* win);
ret_t bottom_bar_view_deinit(void);

// 数据推送接口（hcn_global.c 里程更新处调用，替代旧 home_refresh_trip/odo，Task 15 接线）
ret_t bottom_bar_refresh_trip(double trip_km);
ret_t bottom_bar_refresh_odo(double odo_km);

END_C_DECLS
#endif
