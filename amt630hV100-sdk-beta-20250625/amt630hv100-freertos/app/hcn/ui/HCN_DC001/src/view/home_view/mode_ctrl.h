// src/view/home_view/mode_ctrl.h — 壳模式协调：订阅 ui_state_vm，驱动可见性与焦点域
#ifndef MODE_CTRL_H
#define MODE_CTRL_H

#include "awtk.h"

BEGIN_C_DECLS

ret_t mode_ctrl_init(widget_t* win);
ret_t mode_ctrl_deinit(void);

END_C_DECLS
#endif
