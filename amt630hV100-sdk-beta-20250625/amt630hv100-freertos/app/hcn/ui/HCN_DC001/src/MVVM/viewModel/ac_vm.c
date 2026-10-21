// src/MVVM/viewModel/ac_vm.c — 空调 VM：diff 转发 model 状态 + CAN 意图发送。
// 动作只发 CAN（mw 内部同步持久化参数），不写 model；UI 刷新由 model 轮询参数
// 实际变化驱动——设置不成功参数不变，UI 不变色。
#include "ac_vm.h"
#include "awtk.h"
#include "MVVM/model/ac_model.h"
#include "proxy/vehicle_data.h"   /* ON_PC_CACLE（PC 默认 1，目标机工程定义 0） */

/* ===== 空调控制 CAN 发送 =====
 * 值定义见 mw/can_module/hcn_can_tx.h：ac_mode 0~5（5=通风映射发 AcKeyState=0，
 * 仅风机工作）、blower 0:Off 1~3（通风模式下仅 1~3，0 被拒）、
 * intake 0:Fresh外循环 1:Recirc内循环。
 * hcn_can_tx.h 带 FreeRTOS 依赖（semphr.h/can.h），PC 桩环境无此头不可 include：
 * 本地声明原型，链接期解析——目标机 → mw/can_module 实现；PC → 本文件桩实现 */
extern void can_tx_set_ac_mode(uint8_t mode);
extern void can_tx_set_blower_level(uint8_t val);
extern void can_tx_set_intake_air(uint8_t val);
#if ON_PC_CACLE
void can_tx_set_ac_mode(uint8_t mode) { (void)mode; }
void can_tx_set_blower_level(uint8_t val) { (void)val; }
void can_tx_set_intake_air(uint8_t val) { (void)val; }
#endif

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

ret_t ac_vm_send_ac_mode(uint8_t val) {
    can_tx_set_ac_mode(val);
    return RET_OK;
}

ret_t ac_vm_send_blower_level(uint8_t val) {
    can_tx_set_blower_level(val);
    return RET_OK;
}

ret_t ac_vm_send_intake_air(uint8_t val) {
    can_tx_set_intake_air(val);
    return RET_OK;
}
