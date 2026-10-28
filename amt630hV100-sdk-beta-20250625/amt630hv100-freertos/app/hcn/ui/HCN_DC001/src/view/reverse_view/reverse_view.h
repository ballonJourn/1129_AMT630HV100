// src/view/reverse_view/reverse_view.h — 倒车页控制器：档位R开/关透明倒车页，刷新车速/单位
#ifndef REVERSE_VIEW_H
#define REVERSE_VIEW_H

#include "awtk.h"

BEGIN_C_DECLS

/* 锚 window_manager（生命周期=整机），须晚于 dashboard_vm_init 调用 */
ret_t reverse_view_init(void);
ret_t reverse_view_deinit(void);

END_C_DECLS
#endif
