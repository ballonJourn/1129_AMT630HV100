// src/MVVM/viewModel/ac_vm.h
#ifndef AC_VM_H
#define AC_VM_H

// ac_field_e / ac_model_t 全部在 model/ac_model.h 定义（model 层）；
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

/* 领域动作 = 发 CAN 意图（仅发送，不改 model）：状态刷新一律经 ac_model
 * 轮询参数 → emit 驱动。值域见 ac_model.h 字段注释 */
ret_t ac_vm_send_ac_mode(uint8_t val);       /* 0:关 1:制冷 2:制热 3:除霜 4:除雾 5:通风 */
ret_t ac_vm_send_blower_level(uint8_t val);  /* 0:Off 1..AC_FAN_LEVELS */
ret_t ac_vm_send_intake_air(uint8_t val);    /* 0:Fresh外循环 1:Recirc内循环 */

END_C_DECLS
#endif
