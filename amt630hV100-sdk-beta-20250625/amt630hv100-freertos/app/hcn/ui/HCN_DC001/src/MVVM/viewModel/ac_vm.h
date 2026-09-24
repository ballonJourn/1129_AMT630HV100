// src/MVVM/viewModel/ac_vm.h
#ifndef AC_VM_H
#define AC_VM_H

// ac_mode_e / ac_field_e / ac_model_t 全部在 model/ac_model.h 定义（model 层）；
// VM 层只 include 使用。ac_change_t 是 VM 层的事件 payload，定义在本头里。
#include "MVVM/model/ac_model.h"

BEGIN_C_DECLS

// 单 emitter 携带的事件载荷：field 标识变更字段，value 指向字段实际值。
typedef struct {
    ac_field_e  field;
    const void* value;
} ac_change_t;

ret_t             ac_vm_init(void);
mvvm_emitter_t*   ac_vm_get_emitter(void);
const ac_model_t* ac_vm_get_data(void);

// 领域动作转发（页面只跟 VM 打交道）
ret_t ac_vm_set_mode(ac_mode_e mode);
ret_t ac_vm_step_fan(int dir);                     // 风量环形步进：dir<0 减一档 / dir>0 加一档
ret_t ac_vm_toggle_air_cycle(void);

END_C_DECLS
#endif
