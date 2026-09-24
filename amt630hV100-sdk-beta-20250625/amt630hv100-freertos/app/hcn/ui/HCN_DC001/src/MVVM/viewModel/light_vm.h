// src/MVVM/viewModel/light_vm.h
#ifndef LIGHT_VM_H
#define LIGHT_VM_H

// light_mode_e / light_field_e / light_model_t 全部在 model/light_model.h 定义（model 层）；
// VM 层只 include 使用。light_change_t 是 VM 层的事件 payload，定义在本头里。
#include "MVVM/model/light_model.h"

BEGIN_C_DECLS

// 单 emitter 携带的事件载荷：field 标识变更字段，value 指向字段实际值。
typedef struct {
    light_field_e field;
    const void*   value;
} light_change_t;

ret_t                light_vm_init(void);
mvvm_emitter_t*      light_vm_get_emitter(void);   // 单一 emitter，页面只跟 VM 打交道
const light_model_t* light_vm_get_data(void);

// 领域动作转发（页面只跟 VM 打交道）
ret_t light_vm_set_mode(light_mode_e mode);  // mode 取值见 light_mode_e

END_C_DECLS
#endif
