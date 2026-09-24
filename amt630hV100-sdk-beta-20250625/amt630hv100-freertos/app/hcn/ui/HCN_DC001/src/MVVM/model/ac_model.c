// src/MVVM/model/ac_model.c
#include "MVVM/model/ac_model.h"
#include "awtk.h"
#include <string.h>

static ac_model_t g_model;
static mvvm_emitter_t g_emitter;
static bool_t g_is_init = FALSE;

ret_t ac_model_init(void) {
    if (g_is_init) return RET_OK;

    memset(&g_model, 0x00, sizeof(g_model));
    g_model.mode = AC_MODE_OFF;
    g_model.fan_level = 2;
    g_model.air_internal = FALSE;

    mvvm_emitter_init(&g_emitter, "ac.model");
    g_is_init = TRUE;
    return RET_OK;
}

mvvm_emitter_t* ac_model_get_emitter(void) { return &g_emitter; }

const ac_model_t* ac_model_get_data(void) { return &g_model; }

ret_t ac_model_set(ac_field_e field, const void* value) {
    return_value_if_fail(value != NULL && field < AC_FIELD_MAX, RET_BAD_PARAMS);

    switch (field) {
    case AC_FIELD_MODE:      g_model.mode = *(const ac_mode_e*)value; break;
    case AC_FIELD_FAN:       g_model.fan_level = *(const uint8_t*)value; break;
    case AC_FIELD_AIR_CYCLE: g_model.air_internal = *(const bool_t*)value; break;
    default:                 return RET_BAD_PARAMS;
    }

    mvvm_emitter_emit(&g_emitter, &g_model);
    return RET_OK;
}

ret_t ac_model_set_mode(ac_mode_e mode) {
    return_value_if_fail(mode >= AC_MODE_OFF && mode < AC_MODE_MAX, RET_BAD_PARAMS);
    return ac_model_set(AC_FIELD_MODE, &mode);
}

ret_t ac_model_step_fan(int dir) {
    // 风量域 1..AC_FAN_LEVELS 环形步进：先归一化到 0-based 再步进，最后回到 1..AC_FAN_LEVELS。
    // 防御：raw set 不校验范围，可能写入 0 等域外值——钳到 1 后进环。
    // init 默认 fan_level=2，正常路径首步 dir>0→3、dir<0→1。
    int cur = (int)g_model.fan_level;
    if (cur < 1) cur = 1;

    int next = cur - 1 + dir;
    next %= AC_FAN_LEVELS;
    if (next < 0) next += AC_FAN_LEVELS;  // C 取模向零截断，负向需回正到 [0, AC_FAN_LEVELS)
    uint8_t v = (uint8_t)(next + 1);
    return ac_model_set(AC_FIELD_FAN, &v);
}

ret_t ac_model_toggle_air_cycle(void) {
    bool_t v = !g_model.air_internal;
    return ac_model_set(AC_FIELD_AIR_CYCLE, &v);
}
