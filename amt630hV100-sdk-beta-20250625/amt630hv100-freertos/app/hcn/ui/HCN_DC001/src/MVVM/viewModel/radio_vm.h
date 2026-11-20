// src/MVVM/viewModel/radio_vm.h
#ifndef RADIO_VM_H
#define RADIO_VM_H

#include "MVVM/core/emitter.h"

// radio_band_e / radio_field_e / radio_model_t 及频段量纲宏
// 全部在 model/radio_model.h 定义（model 层）；VM 层只 include 使用。
// radio_change_t 是 VM 层的事件 payload，定义在本头里。
#include "MVVM/model/radio_model.h"

BEGIN_C_DECLS

// 单 emitter 携带的事件载荷：field 标识变更字段，value 指向字段实际值。
typedef struct {
    radio_field_e field;
    const void*   value;
} radio_change_t;

ret_t           radio_vm_init(void);
mvvm_emitter_t* radio_vm_get_emitter(void);   // 单一 emitter

// 领域动作转发（页面只跟 VM 打交道；真机动作直发协议帧，状态经 poll 快照回流）
ret_t radio_vm_tune(uint16_t freq);            // 滚轮调频（0x9401 设频，FM 夹 8750-10800）
ret_t radio_vm_scan_toggle(void);              // 搜索 开始/停止（SCAN/STOP 键）
ret_t radio_vm_scan_start(void);               // 搜索：直接开始（页签/搜索入口共用）
ret_t radio_vm_as_start(void);                 // AS(0x02) 全频段搜台并存储（长按 rs_go）
ret_t radio_vm_ps_start(void);                 // PS(0x03) 轮播存储台（短按 rs_go）
ret_t radio_vm_play_toggle(void);              // 播放/停止（预留 MCU 串口指令，与搜台无关）
ret_t radio_vm_station_select(int8_t index);   // 点选电台（0x9404 取预设台）
ret_t radio_vm_save_preset(uint8_t preset);    // 当前频点存为预设台（0x9403，长按列表项触发）
ret_t radio_vm_station_step(int8_t dir);       // 上一台(dir<0)/下一台(dir>0)（SEEK_DOWN/UP）
bool_t radio_vm_has_station(void);             // 有台判定：预设表非空槽(≠8750)项 ≥2
ret_t radio_vm_freq_step(int8_t dir);          // 无台手动步进：freq ±0.1（0x9401，边界夹取）

radio_band_e         radio_vm_get_band(void);
uint16_t             radio_vm_get_freq(void);
const radio_model_t* radio_vm_get_data(void);

const char* radio_vm_format_freq(uint16_t freq, radio_band_e band);  // "90.05" / "999"
const char* radio_vm_format_unit(radio_band_e band);                 // "MHz" / "kHz"

END_C_DECLS
#endif
