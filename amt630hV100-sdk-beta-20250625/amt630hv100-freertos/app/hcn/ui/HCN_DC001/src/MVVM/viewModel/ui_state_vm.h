// src/MVVM/viewModel/ui_state_vm.h
#ifndef UI_STATE_VM_H
#define UI_STATE_VM_H

// ui_dock_tab_e / ui_right_panel_e / ui_field_e / ui_state_model_t
// 全部在 model/ui_state_model.h 定义（model 层）；VM 层只 include 使用。
// ui_state_change_t 是 VM 层的事件 payload，定义在本头里。
#include "MVVM/model/ui_state_model.h"

BEGIN_C_DECLS

// 单 emitter 携带的事件载荷：field 标识变更字段，value 指向字段实际值。
typedef struct {
    ui_field_e   field;
    const void*  value;
} ui_state_change_t;

ret_t             ui_state_vm_init(void);
mvvm_emitter_t*   ui_state_vm_get_emitter(void);   // 单一 emitter
const ui_state_model_t* ui_state_vm_get_data(void);

// 领域动作转发（页面只跟 VM 打交道）
ret_t ui_state_vm_set_dock_tab(ui_dock_tab_e tab);
ret_t ui_state_vm_step_dock(int dir);              // 上一页(dir<0) / 下一页(dir>0)
ret_t ui_state_vm_set_right_panel(ui_right_panel_e p);
ret_t ui_state_vm_set_settings_mode(bool_t on);
ret_t ui_state_vm_set_radio_search(bool_t on);

END_C_DECLS
#endif
