// src/view/home_view/dash_view.h — 中央仪表(挡位/速度/km·h)
#ifndef DASH_VIEW_H
#define DASH_VIEW_H

#include "awtk.h"

BEGIN_C_DECLS

ret_t dash_view_init(widget_t* win);
ret_t dash_view_deinit(void);

END_C_DECLS
#endif
