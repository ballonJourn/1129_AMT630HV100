// src/MVVM/model/light_model.h — 灯光数据域（模拟数据，接真数据只改本层）
#ifndef LIGHT_MODEL_H
#define LIGHT_MODEL_H

#include "MVVM/core/emitter.h"

BEGIN_C_DECLS

typedef enum {
    LIGHT_MODE_OFF = 0,
    LIGHT_MODE_AUTO,      // 自动
    LIGHT_MODE_LOW_BEAM,  // 近光
    LIGHT_MODE_POSITION,  // 位置灯
    LIGHT_MODE_MAX,
} light_mode_e;

// 变更字段标识，由 VM 层 diff 后转发给视图。
typedef enum {
    LIGHT_FIELD_MODE = 0,
    LIGHT_FIELD_MAX,
} light_field_e;

typedef struct {
    light_mode_e mode;
} light_model_t;

ret_t                light_model_init(void);
mvvm_emitter_t*      light_model_get_emitter(void);
const light_model_t* light_model_get_data(void);

// 领域动作：页面/VM 不直接改内部状态，统一走这些接口。
ret_t light_model_set_mode(light_mode_e mode);

END_C_DECLS
#endif
