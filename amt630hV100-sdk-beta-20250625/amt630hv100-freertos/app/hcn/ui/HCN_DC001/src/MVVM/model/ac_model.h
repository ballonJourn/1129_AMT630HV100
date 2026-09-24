// src/MVVM/model/ac_model.h — 空调数据域（模拟数据，接真数据只改本层）
#ifndef AC_MODEL_H
#define AC_MODEL_H

#include "MVVM/core/emitter.h"

BEGIN_C_DECLS

// 风量档位数：档位取值 1..AC_FAN_LEVELS
#define AC_FAN_LEVELS 3

typedef enum {
    AC_MODE_OFF = 0,
    AC_MODE_VENT,     // 通风
    AC_MODE_COOL,     // 制冷
    AC_MODE_HEAT,     // 制热
    AC_MODE_DEFROST,  // 除雾
    AC_MODE_MAX,
} ac_mode_e;

// 变更字段标识，由 VM 层 diff 后转发给视图。
typedef enum {
    AC_FIELD_MODE = 0,
    AC_FIELD_FAN,        // 风量 1..AC_FAN_LEVELS
    AC_FIELD_AIR_CYCLE,  // TRUE=内循环
    AC_FIELD_MAX,
} ac_field_e;

typedef struct {
    ac_mode_e mode;
    uint8_t   fan_level;    // 1..AC_FAN_LEVELS
    bool_t    air_internal; // TRUE=内循环
} ac_model_t;

ret_t              ac_model_init(void);
mvvm_emitter_t*    ac_model_get_emitter(void);
const ac_model_t*  ac_model_get_data(void);
ret_t              ac_model_set(ac_field_e field, const void* value);

// 领域动作：页面/VM 不直接改内部状态，统一走这些接口。
ret_t ac_model_set_mode(ac_mode_e mode);
ret_t ac_model_step_fan(int dir);            // 风量 1..AC_FAN_LEVELS 环形步进
ret_t ac_model_toggle_air_cycle(void);

END_C_DECLS
#endif
