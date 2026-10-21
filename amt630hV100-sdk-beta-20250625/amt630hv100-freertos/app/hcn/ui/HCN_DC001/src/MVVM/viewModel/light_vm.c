// src/MVVM/viewModel/light_vm.c
#include "light_vm.h"
#include "awtk.h"
#include "MVVM/model/light_model.h"
#include "proxy/vehicle_data.h"   /* ON_PC_CACLE（PC 默认 1，目标机工程定义 0） */

/* ===== 灯光按键 CAN 写穿透 =====
 * 值定义见 mw/can_module/hcn_can_tx.h：HMI_LightKeyState(3bit)
 * 0=Off 1=Position 2=LowBeam 3=Auto——与 light_mode_e 枚举序不同，显式映射 */
static uint8_t light_mode_to_key(light_mode_e mode) {
    switch (mode) {
    case LIGHT_MODE_POSITION: return 1;
    case LIGHT_MODE_LOW_BEAM: return 2;
    case LIGHT_MODE_AUTO:     return 3;
    default:                  return 0;   /* LIGHT_MODE_OFF */
    }
}


extern void can_tx_set_light_key(uint8_t val);
#if ON_PC_CACLE
void can_tx_set_light_key(uint8_t val) { (void)val; }   
#endif

static bool_t g_is_init = FALSE;

static mvvm_emitter_t g_emitter;
static light_change_t g_pending;   // emit 同步期间复用的 payload（与 ui_state_vm 同构）
static light_model_t g_last_seen;  // diff cache：避免 model emit 全量字段时重复通知

static void on_light_model_changed(void* ctx, const void* value) {
    (void)ctx;
    if (value == NULL) return;
    const light_model_t* cur = (const light_model_t*)value;

    if (cur->mode != g_last_seen.mode) {
        g_last_seen.mode = cur->mode;
        g_pending.field = LIGHT_FIELD_MODE;
        g_pending.value = &cur->mode;
        mvvm_emitter_emit(&g_emitter, &g_pending);
    }
}

ret_t light_vm_init(void) {
    if (g_is_init) return RET_OK;

    mvvm_emitter_init(&g_emitter, "light.vm");

    light_model_init();
    // 同步初始快照，避免 init 后 model 第一次 emit 触发一遍 VM 全字段通知。
    g_last_seen = *light_model_get_data();

    mvvm_emitter_on(light_model_get_emitter(), on_light_model_changed, NULL);

    g_is_init = TRUE;
    return RET_OK;
}

mvvm_emitter_t* light_vm_get_emitter(void) { return &g_emitter; }

const light_model_t* light_vm_get_data(void) { return light_model_get_data(); }

ret_t light_vm_set_mode(light_mode_e mode) {
    ret_t ret = RET_OK;
    return_value_if_fail(mode >= LIGHT_MODE_OFF && mode < LIGHT_MODE_MAX, RET_BAD_PARAMS);
    ret = light_model_set_mode(mode);
    if (ret == RET_OK) {
        can_tx_set_light_key(light_mode_to_key(mode));
    }
    return ret;
}
