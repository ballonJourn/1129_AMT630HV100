// src/model/dashboard_model.c
#include "dashboard_model.h"
#include "awtk.h"
#include <string.h>
/* 自检门禁：自检扫动期间轮询不得覆盖 model */
#include "logic/hcn_selfcheck.h"

#define DASHBOARD_MODEL_POLL_MS 100

static bool_t             g_t_init = FALSE;
static dashboard_model_t  g_state;
static mvvm_emitter_t     g_em;
static uint32_t           g_timer_id = 0;

static dashboard_gear_e map_gear_from_raw(int32_t raw) {
    if (raw == 0) return DASHBOARD_GEAR_PARK;
    if (raw == 1) return DASHBOARD_GEAR_NEUTRAL;
    if (raw == 2) return DASHBOARD_GEAR_DRIVE;
    if (raw == 3) return DASHBOARD_GEAR_REVERSE;
    return DASHBOARD_GEAR_INVALID;
}

static bool_t state_changed(const dashboard_model_t* a,
                            const dashboard_model_t* b) {
    if (a->speed != b->speed)   return TRUE;
    if (a->rpm != b->rpm)       return TRUE;
    if (a->gear != b->gear)     return TRUE;
    if (a->power != b->power)   return TRUE;
    if (a->battery != b->battery) return TRUE;
    if (memcmp(a->signals, b->signals, sizeof(a->signals)) != 0) return TRUE;
    return FALSE;
}

static ret_t on_dashboard_model_timer(const timer_info_t* info) {
    (void)info;
    dashboard_model_poll_once();
    return RET_REPEAT;
}

/* 自检状态边沿检测：捕捉"非 FINISHED → FINISHED"跃迁（checkself 无事件，
 * 只能轮询；100ms 轮询周期内跃迁最多延迟一个周期被发现） */
static int s_prev_check_state = (int)CHECK_STATE_IDLE;

void dashboard_model_poll_once(void) {
    if (!g_t_init) return;

    /* 自检未结束时本模型由 hcn_selfcheck 直写扫动值（dashboard_model_set）。
     * 自检结束(CHECK_STATE_FINISHED)后恢复常态轮询，扫动值随首帧真实数据自然接管 */
    int check_state = checkself_get_state();
    if (check_state != (int)CHECK_STATE_FINISHED) {
        s_prev_check_state = check_state;
        return;
    }

    dashboard_model_t cur;
    bool_t just_finished = (s_prev_check_state != (int)CHECK_STATE_FINISHED);
    s_prev_check_state = check_state;

    cur.speed   = vehicle_get_data_speed();
    cur.rpm     = vehicle_get_data_rpm();
    cur.gear    = map_gear_from_raw(vehicle_get_data_gear());  // semantic mapping
    cur.power   = vehicle_get_data_power();
    cur.battery = vehicle_get_data_remain_battary();
    for (int i = 0; i < SIG_SIGNAL_MAX; i++) {
        cur.signals[i] = vehicle_get_data_signal_lamp((veh_signal_e)i);
    }

    /* 刚结束的首轮强制 emit 一次：顶栏信号灯等消费方依赖此事件退出"自检全亮"
     * 覆盖态、切回数据驱动——若真实数据与扫动尾值恰好全同，按变化 emit 会缺席，
     * 灯将滞留全亮。此后仍按变化才 emit */
    if (state_changed(&cur, &g_state) || just_finished) {
        g_state = cur;
        mvvm_emitter_emit(&g_em, &g_state);
    }
}

ret_t dashboard_model_init(void) {
    if (g_t_init) return RET_OK;

    mvvm_emitter_init(&g_em, "dashboard.model");

    memset(&g_state, 0, sizeof(g_state));
    g_state.gear = DASHBOARD_GEAR_INVALID;

    g_timer_id = timer_add(on_dashboard_model_timer, NULL,
                           DASHBOARD_MODEL_POLL_MS);
    g_t_init = TRUE;

    dashboard_model_poll_once();
    return RET_OK;
}

void dashboard_model_deinit(void) {
    if (!g_t_init) return;
    if (g_timer_id) {
        timer_remove(g_timer_id);
        g_timer_id = 0;
    }
    mvvm_emitter_deinit(&g_em);
    g_t_init = FALSE;
}

mvvm_emitter_t* dashboard_model_get_emitter(void) {
    return &g_em;
}

const dashboard_model_t* dashboard_model_get_data(void) {
    return &g_state;
}

static bool_t field_changed(dashboard_field_e f, const void* v) {
    switch (f) {
    case DASHBOARD_FIELD_SPEED:   return *(int32_t*)v          != g_state.speed;
    case DASHBOARD_FIELD_RPM:     return *(int32_t*)v          != g_state.rpm;
    case DASHBOARD_FIELD_GEAR:    return *(dashboard_gear_e*)v != g_state.gear;
    case DASHBOARD_FIELD_POWER:   return *(int32_t*)v          != g_state.power;
    case DASHBOARD_FIELD_BATTERY: return *(int32_t*)v          != g_state.battery;
    case DASHBOARD_FIELD_SIGNALS: return memcmp(v, g_state.signals,
                                                sizeof(g_state.signals)) != 0;
    default:                      return FALSE;
    }
}

static void apply_field(dashboard_field_e f, const void* v) {
    switch (f) {
    case DASHBOARD_FIELD_SPEED:   g_state.speed   = *(int32_t*)v;          break;
    case DASHBOARD_FIELD_RPM:     g_state.rpm     = *(int32_t*)v;          break;
    case DASHBOARD_FIELD_GEAR:    g_state.gear    = *(dashboard_gear_e*)v; break;
    case DASHBOARD_FIELD_POWER:   g_state.power   = *(int32_t*)v;          break;
    case DASHBOARD_FIELD_BATTERY: g_state.battery = *(int32_t*)v;          break;
    case DASHBOARD_FIELD_SIGNALS: memcpy(g_state.signals, v,
                                         sizeof(g_state.signals));        break;
    default:                      break;
    }
}

ret_t dashboard_model_set(dashboard_field_e field, const void* value) {
    return_value_if_fail(value != NULL, RET_BAD_PARAMS);
    return_value_if_fail(field < DASHBOARD_FIELD_MAX, RET_BAD_PARAMS);
    if (!field_changed(field, value)) return RET_OK;
    apply_field(field, value);
    mvvm_emitter_emit(&g_em, &g_state);
    return RET_OK;
}