// src/MVVM/time_vm.h
#ifndef TIME_VM_H
#define TIME_VM_H

#include "MVVM/core/emitter.h"

BEGIN_C_DECLS

typedef struct {
    int32_t hour;
    int32_t minute;
    bool_t colon_visible;
    uint8_t fmt;      /* 当前制式 0=24h 1=12h（hour 已按制式转换，顶栏直接显示） */
    bool_t is_pm;     /* 12h 制的上/下午（原始 24h 时 >=12 为 PM）；24h 制恒 FALSE */
} time_data_t;

ret_t time_vm_init(void);

mvvm_emitter_t* time_vm_get_time_emitter(void);

ret_t time_vm_set_time(int32_t hour, int32_t minute);        // 24h 量纲直设（底层恒 24h）
ret_t time_vm_set_time_ex(int32_t hour, int32_t minute, bool_t is_pm);  // 制式感知设时：24h 制 hour=0-23；12h 制 hour=0-11（0 即钟面 12）+ is_pm

void time_vm_get_current(int32_t* hour, int32_t* minute);    // 已按制式转换的当前显示值
void time_vm_get_raw_time(int32_t* hour, int32_t* minute);   // 未转换的 0-23 原始时
void time_vm_get_display_time(int32_t* hour, int32_t* minute, bool_t* is_pm);  // 按当前制式取设置页显示值：24h→hour 0-23；12h→hour 0-11 + is_pm
void time_vm_poll_once(void);

END_C_DECLS

#endif