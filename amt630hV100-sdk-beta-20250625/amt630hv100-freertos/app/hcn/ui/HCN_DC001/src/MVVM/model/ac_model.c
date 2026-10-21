// src/MVVM/model/ac_model.c — 空调状态镜像：轮询 usr_param（经 proxy getter），
// 逐字段 diff、有变化才 emit。写入方只有 mw（can_tx_set_xxx 同步持久化参数），
// 本层只读——点击后的刷新一律由"参数实际变化"驱动，保证看状态刷新。
#include "MVVM/model/ac_model.h"
#include "awtk.h"
#include "proxy/vehicle_data.h"

#define AC_MODEL_POLL_MS 500

static bool_t         g_is_init = FALSE;
static ac_model_t     g_state;
static mvvm_emitter_t g_em;
static uint32_t       g_timer_id = 0;

/* 轮询采集 → 逐字段 diff → 有变化才 emit（稳态零写入，同 bt_model 口径） */
static ret_t on_ac_poll(const timer_info_t* info) {
    (void)info;
    bool_t changed = FALSE;
    uint8_t mode = 0;
    uint8_t fan = 0;
    bool_t internal = FALSE;

    if (!g_is_init) return RET_REPEAT;

    mode = vehicle_get_param_ac_mode();
    fan = vehicle_get_param_blower_level();
    internal = (vehicle_get_param_intake_air() == 1);

    if (mode != g_state.mode) {
        g_state.mode = mode;
        changed = TRUE;
    }
    if (fan != g_state.fan_level) {
        g_state.fan_level = fan;
        changed = TRUE;
    }
    if (internal != g_state.air_internal) {
        g_state.air_internal = internal;
        changed = TRUE;
    }
    if (changed) {
        mvvm_emitter_emit(&g_em, &g_state);
    }
    return RET_REPEAT;
}

ret_t ac_model_init(void) {
    if (g_is_init) return RET_OK;

    mvvm_emitter_init(&g_em, "ac.model");
    memset(&g_state, 0x00, sizeof(g_state));

    g_timer_id = timer_add(on_ac_poll, NULL, AC_MODEL_POLL_MS);
    if (g_timer_id == 0) {
        log_warn("ac_model: timer_add failed\n");
    }

    /* 置位须在首采之前（on_ac_poll 有 !g_is_init 早退），首采立即出快照 */
    g_is_init = TRUE;
    on_ac_poll(NULL);
    return RET_OK;
}

void ac_model_deinit(void) {
    if (!g_is_init) return;
    if (g_timer_id) {
        timer_remove(g_timer_id);
        g_timer_id = 0;
    }
    mvvm_emitter_deinit(&g_em);
    g_is_init = FALSE;
}

mvvm_emitter_t* ac_model_get_emitter(void) { return &g_em; }

const ac_model_t* ac_model_get_data(void) { return &g_state; }
