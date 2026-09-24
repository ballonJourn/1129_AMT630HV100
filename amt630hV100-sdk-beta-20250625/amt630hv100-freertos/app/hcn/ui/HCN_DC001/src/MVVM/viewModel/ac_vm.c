// src/MVVM/viewModel/ac_vm.c
#include "ac_vm.h"
#include "awtk.h"
#include "MVVM/model/ac_model.h"

static bool_t g_is_init = FALSE;

static mvvm_emitter_t g_emitter;
static ac_change_t g_pending;      // emit 同步期间复用的 payload（与 ui_state_vm 同构）
static ac_model_t g_last_seen;     // diff cache：避免 model emit 全量字段时重复通知

static void emit_field(ac_field_e f, const void* v) {
    g_pending.field = f;
    g_pending.value = v;
    mvvm_emitter_emit(&g_emitter, &g_pending);
}

static void on_ac_model_changed(void* ctx, const void* value) {
    (void)ctx;
    if (value == NULL) return;
    const ac_model_t* cur = (const ac_model_t*)value;

    if (cur->mode != g_last_seen.mode) {
        g_last_seen.mode = cur->mode;
        emit_field(AC_FIELD_MODE, &cur->mode);
    }
    if (cur->fan_level != g_last_seen.fan_level) {
        g_last_seen.fan_level = cur->fan_level;
        emit_field(AC_FIELD_FAN, &cur->fan_level);
    }
    if (cur->air_internal != g_last_seen.air_internal) {
        g_last_seen.air_internal = cur->air_internal;
        emit_field(AC_FIELD_AIR_CYCLE, &cur->air_internal);
    }
}

ret_t ac_vm_init(void) {
    if (g_is_init) return RET_OK;

    mvvm_emitter_init(&g_emitter, "ac.vm");

    ac_model_init();
    // 同步初始快照，避免 init 后 model 第一次 emit 触发一遍 VM 全字段通知。
    g_last_seen = *ac_model_get_data();

    mvvm_emitter_on(ac_model_get_emitter(), on_ac_model_changed, NULL);

    g_is_init = TRUE;
    return RET_OK;
}

mvvm_emitter_t* ac_vm_get_emitter(void) { return &g_emitter; }

const ac_model_t* ac_vm_get_data(void) { return ac_model_get_data(); }

ret_t ac_vm_set_mode(ac_mode_e mode) {
    return_value_if_fail(mode < AC_MODE_MAX, RET_BAD_PARAMS);
    return ac_model_set_mode(mode);
}

ret_t ac_vm_step_fan(int dir) { return ac_model_step_fan(dir); }

ret_t ac_vm_toggle_air_cycle(void) { return ac_model_toggle_air_cycle(); }
