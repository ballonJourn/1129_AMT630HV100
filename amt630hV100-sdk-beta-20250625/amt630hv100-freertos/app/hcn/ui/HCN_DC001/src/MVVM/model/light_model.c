// src/MVVM/model/light_model.c
#include "MVVM/model/light_model.h"
#include "awtk.h"
#include <string.h>

static light_model_t g_model;
static mvvm_emitter_t g_emitter;
static bool_t g_is_init = FALSE;

ret_t light_model_init(void) {
    if (g_is_init) return RET_OK;

    memset(&g_model, 0x00, sizeof(g_model));
    /* 上电默认自动档：rp_lt_auto 选中高亮（不发 CAN——CAN 侧按自身上电恢复流程） */
    g_model.mode = LIGHT_MODE_AUTO;

    mvvm_emitter_init(&g_emitter, "light.model");
    g_is_init = TRUE;
    return RET_OK;
}

mvvm_emitter_t* light_model_get_emitter(void) { return &g_emitter; }

const light_model_t* light_model_get_data(void) { return &g_model; }

ret_t light_model_set_mode(light_mode_e mode) {
    return_value_if_fail(mode >= LIGHT_MODE_OFF && mode < LIGHT_MODE_MAX, RET_BAD_PARAMS);
    if (g_model.mode == mode) return RET_OK;  // 无变化不 emit

    g_model.mode = mode;
    mvvm_emitter_emit(&g_emitter, &g_model);


    return RET_OK;
}
