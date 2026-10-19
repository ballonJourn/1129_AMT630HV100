// src/view/home_view/car_view.h — rp_car_page 车身门覆盖图驱动
#ifndef CAR_VIEW_H
#define CAR_VIEW_H

#include "awtk.h"

BEGIN_C_DECLS

ret_t car_view_init(widget_t* win);         // NULL 安全：XML 查不到控件即空操作（对照 top_bar_view.h:9）
ret_t car_view_deinit(void);

END_C_DECLS
#endif
