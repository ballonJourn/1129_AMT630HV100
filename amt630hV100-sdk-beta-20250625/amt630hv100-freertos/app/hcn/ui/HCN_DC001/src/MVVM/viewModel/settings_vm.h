// src/MVVM/settings_vm.h
#ifndef SETTINGS_VM_H
#define SETTINGS_VM_H

#include "MVVM/core/emitter.h"

// settings_field_e / settings_lang_e / settings_unit_e / settings_display_e
// 全部在 model/settings_model.h 定义（model 层）；VM 层只 include 使用。
// settings_change_t 是 VM 层的事件 payload，定义在本头里。
#include "MVVM/model/settings_model.h"

BEGIN_C_DECLS

// 单 emitter 携带的事件载荷：field 标识变更字段，value 指向字段实际值。
typedef struct {
    settings_field_e field;
    const void*      value;
} settings_change_t;

ret_t settings_vm_init(void);
mvvm_emitter_t* settings_vm_get_emitter(void);   // 单一 emitter

// 统一 setter，取代旧的 5 个 per-field setter。
ret_t settings_vm_set(settings_field_e field, const void* value);

// 便捷 setter：带参数校验（音量钳制到 0-100，报警档位非法值拒绝）。
ret_t settings_vm_set_volume(uint8_t volume);
ret_t settings_vm_set_alarm(settings_alarm_e alarm);

// 增量包装：settings_view 使用的便捷接口（get 快照 + 带副作用的 setter）。
const settings_model_t* settings_vm_get_data(void);
ret_t settings_vm_set_lang(settings_lang_e lang);
ret_t settings_vm_set_display(settings_display_e display);   // 副作用：切换日夜主题
ret_t settings_vm_set_brightness(uint8_t level);             // 钳制 1-3，透传背光档位
ret_t settings_vm_set_bluetooth(bool_t on);
ret_t settings_vm_set_time_format(uint8_t fmt);   // 时间制式 0=24h 1=12h，>1 收敛为 12h
ret_t settings_vm_set_regen_level(uint8_t level); // 能量回馈等级 1-2，越界收敛
ret_t settings_vm_set_unit(settings_unit_e unit); // 单位制式（KM/MILE）

/* 驻车电源页动作：车速非 0（行驶中）拒绝下发，返回 RET_FAIL */
ret_t settings_vm_park_epb(void);     // P 键点击：EPB 驻车按钮 HMI_EPB_ParkButtonState=Pressed
ret_t settings_vm_shutdown_req(void); // 电源键长按：整车下电 HMI_ShutDownPowerSupplyCommand=1（发3帧回0）

settings_lang_e    settings_vm_get_language(void);
settings_unit_e    settings_vm_get_unit(void);
uint8_t            settings_vm_get_brightness(void);
settings_display_e settings_vm_get_display(void);
bool_t             settings_vm_get_bluetooth(void);

END_C_DECLS

#endif
