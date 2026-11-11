// src/MVVM/model/alarm_model.c
#include "alarm_model.h"
#include "awtk.h"
#include <string.h>

#define ALARM_TICK_MS 100

/* ── 激活条件函数集（精确匹配有效态；INVALID/UNMAPPED 恒不激活） ──
 * 每条 desc 一个带信号名的命名函数（信号名进函数体，避免表内再传参） */

static bool_t ala_lowbatt(const dashboard_model_t* m) {
    return m->signals[SIG_BCM_12V_LowBattery] == 1;
}
static bool_t ala_pull_over(const dashboard_model_t* m) {
    int32_t r = dashboard_rank_combined(m);
    return (r == 1 || r == 2);                        /* 行9：rank 1/2 紧急 */
}
static bool_t ala_sys_fault(const dashboard_model_t* m) {
    return dashboard_rank_combined(m) == 3;           /* 行9：rank 3 消息 */
}
static bool_t ala_charge_low(const dashboard_model_t* m) {
    int32_t soc = m->signals[SIG_BCU_StateofCharge];
    return (soc == 20 );                  /*=20%/事件 */
}
static bool_t ala_eps_1(const dashboard_model_t* m) {
    return m->signals[SIG_EPS_Fault] == 1;           
}
static bool_t ala_eps_2(const dashboard_model_t* m) {
    return m->signals[SIG_EPS_Fault] == 2;            
}
static bool_t ala_sun_sensor(const dashboard_model_t* m) {
    return m->signals[SIG_BCM_SunSensor] == 3;        /* 行14：=3 故障 */
}
static bool_t ala_brake_fluid(const dashboard_model_t* m) {
    return m->signals[SIG_Brake_FluidLow] == 1;       /* 行15：0xFF 暂不触发 */
}
static bool_t ala_door_l(const dashboard_model_t* m) {
    return m->signals[SIG_DCM_LeftDoorAjar] == 1 && m->speed > 5;    /* 行22 */
}
static bool_t ala_door_r(const dashboard_model_t* m) {
    return m->signals[SIG_DCM_RightDoorAjar] == 1 && m->speed > 5;   /* 行23 */
}
static bool_t ala_door_trunk(const dashboard_model_t* m) {
    return m->signals[SIG_BCM_RearTrunkAjar] == 1 && m->speed > 5;   /* 行24 */
}
static bool_t ala_rke_lowbatt(const dashboard_model_t* m) {
    return m->signals[SIG_BCM_Warning_RKE_LOW_BATT] == 1;            /* 行25 */
}
static bool_t ala_immo(const dashboard_model_t* m) {
    return m->signals[SIG_BCM_Indication_UID_CloserToStorage] == 1;  /* 行26 */
}
static bool_t ala_no_key(const dashboard_model_t* m) {
    return m->signals[SIG_BCM_WarningBrakeNoKeyFound] == 1;          /* 行27 */
}
static bool_t ala_key_in_car(const dashboard_model_t* m) {
    return m->signals[SIG_BCM_Warning_keyInReminder] == 1;           /* 行28 */
}
static bool_t ala_lock_tip(const dashboard_model_t* m) {
    return m->signals[SIG_BCM_DoorOpenLock] == 1;                    /* 行29 */
}
static bool_t ala_key_left(const dashboard_model_t* m) {
    return m->signals[SIG_BCM_WarningDoorClosedNokeyFound] == 1;     /* 行30 */
}
static bool_t ala_long_press_p(const dashboard_model_t* m) {
    return m->signals[SIG_EPB_LongPressToPark] == 1;                 /* 行33 */
}
static bool_t ala_park_on(const dashboard_model_t* m) {
    return m->signals[SIG_EPB_DrivingParkBrake] == 1;                /* 行34 */
}

static const alarm_desc_t s_descs[] = {
    { SIG_MCU_FailureRank,                   1,   ALA_EMERGENCY, 0,     ala_pull_over,    "alarm_pull_over"  },
    { SIG_MCU_FailureRank,                   3,   ALA_MESSAGE,   3000,  ala_sys_fault,    "alarm_sys_fault"  },
    { SIG_BCU_StateofCharge,                 5,   ALA_MESSAGE,   3000,  ala_charge_low,   "alarm_charge_low" },
    { SIG_EPB_DrivingParkBrake,              9,   ALA_OPERATION, 30000, ala_park_on,      "alarm_park_on"    },
    { SIG_EPB_LongPressToPark,               10,  ALA_OPERATION, 0,     ala_long_press_p, "alarm_long_press_p" },
    { SIG_DCM_LeftDoorAjar,                  8,   ALA_OPERATION, 30000, ala_door_l,       "alarm_door_l"     },
    { SIG_DCM_RightDoorAjar,                 8,   ALA_OPERATION, 30000, ala_door_r,       "alarm_door_r"     },
    { SIG_BCM_RearTrunkAjar,                 8,   ALA_OPERATION, 30000, ala_door_trunk,   "alarm_door_trunk" },
    { SIG_BCM_Warning_RKE_LOW_BATT,          14,  ALA_MESSAGE,   3000,  ala_rke_lowbatt,  "alarm_rke_lowbatt" },
    { SIG_BCM_Warning_keyInReminder,         14,  ALA_OPERATION, 0,     ala_key_in_car,   "alarm_key_in_car" },
    { SIG_BCM_WarningDoorClosedNokeyFound,   15,  ALA_OPERATION, 30000, ala_key_left,     "alarm_key_left"   },
    { SIG_BCM_Indication_UID_CloserToStorage,16,  ALA_OPERATION, 0,     ala_immo,         "alarm_immo"       },
    { SIG_BCM_WarningBrakeNoKeyFound,        17,  ALA_MESSAGE,   0,     ala_no_key,       "alarm_no_key"     },  /* 长显 */
    { SIG_BCM_DoorOpenLock,                  18,  ALA_OPERATION, 0,     ala_lock_tip,     "alarm_lock_tip"   },
    { SIG_Brake_FluidLow,                    19,  ALA_MESSAGE,   3000,  ala_brake_fluid,  "alarm_brake_fluid" },
    { SIG_BCM_12V_LowBattery,                20,  ALA_MESSAGE,   3000,  ala_lowbatt,      "alarm_lowbatt"    },
    { SIG_EPS_Fault,                         20,  ALA_MESSAGE,   3000,  ala_eps_1,        "alarm_eps"        },
    { SIG_EPS_Fault,                         20,  ALA_MESSAGE,   3000,  ala_eps_2,        "alarm_eps"        },
    { SIG_BCM_SunSensor,                     21,  ALA_MESSAGE,   3000,  ala_sun_sensor,   "alarm_sun_sensor" },
};
#define ALA_DESC_NUM (sizeof(s_descs) / sizeof(s_descs[0]))

typedef struct {
    bool_t   active;
    bool_t   done;
    uint32_t remain_ms;  
    uint32_t seq;
} alarm_slot_t;

static bool_t             g_t_init = FALSE;
static alarm_slot_t       s_slots[ALA_DESC_NUM];
static const alarm_desc_t* s_display = NULL;   /* 当前显示项 */
static uint64_t           s_display_start = 0; /* 起显时刻 */
static bool_t             s_paused = FALSE;    /* 展示计时冻结（弹窗不在 home 前台，view 层驱动） */
static mvvm_emitter_t     g_em;
static uint32_t           g_timer_id = 0;
static uint32_t           s_seq_next = 1;

static void emit_display(void) {
    mvvm_emitter_emit(&g_em, s_display);  
}

static void arbitrate(void) {
    const alarm_desc_t* best = NULL;
    const alarm_slot_t* best_slot = NULL;
    for (uint32_t i = 0; i < ALA_DESC_NUM; i++) {
        const alarm_slot_t* s = &s_slots[i];
        if (!s->active || s->done) continue;
        if (best == NULL ||
            s_descs[i].priority < s_descs[best - s_descs].priority ||
            (s_descs[i].priority == s_descs[best - s_descs].priority &&
             s->seq > best_slot->seq)) {
            best = &s_descs[i];
            best_slot = s;
        }
    }
    if (best != s_display) {
        if (s_display != NULL) {
            /* 被顶者恢复显示时重新计时：remain 重置为全额 */
            uint32_t idx = (uint32_t)(s_display - s_descs);
            s_slots[idx].remain_ms = s_descs[idx].duration_ms;
        }
        if (best != NULL && best->duration_ms > 0) {
            uint32_t idx = (uint32_t)(best - s_descs);
            s_slots[idx].remain_ms = best->duration_ms;   /* 新显示项全额起算 */
            /* 冻结期间上显的项不带起显时刻（0），恢复时从全额 remain 重定基准 */
            s_display_start = s_paused ? 0 : time_now_ms();
        }
        s_display = best;
        emit_display();
    }
}

/* dashboard 任意字段变化都会全量重估（车门类条件含 speed，SPEED 变化也必须驱动） */
static void on_model_changed(void* ctx, const void* value) {
    const dashboard_model_t* m = (const dashboard_model_t*)value;
    (void)ctx;
    if (!g_t_init) return;
    if (m == NULL) return;

    for (uint32_t i = 0; i < ALA_DESC_NUM; i++) {
        alarm_slot_t* s = &s_slots[i];
        bool_t now = s_descs[i].active_fn(m);
        if (now && !s->active) {
            /* 激活沿：入队重新计时（done 后需信号再变化才重新入队） */
            s->active = TRUE;
            s->done = FALSE;
            s->seq = s_seq_next++;
        } else if (!now && s->active) {
            /* 解除：立即退出展示候选；正在显示则仲裁补位（低级恢复显示） */
            s->active = FALSE;
        }
    }
    arbitrate();
}

static ret_t on_alarm_tick(const timer_info_t* info) {
    (void)info;
    if (s_paused) return RET_REPEAT;   /* 计时冻结*/
    if (s_display != NULL && s_display->duration_ms > 0) {
        uint32_t idx = (uint32_t)(s_display - s_descs);
        uint32_t elapsed = (uint32_t)(time_now_ms() - s_display_start);
        if (elapsed < s_display->duration_ms) {
            s_slots[idx].remain_ms = s_display->duration_ms - elapsed;   /* 真实剩余 */
        } else {
            //播完：移出展示，信号再次变化才重新入队；
            s_slots[idx].done = TRUE;
            s_display_start = 0;
            arbitrate();
        }
    }
    return RET_REPEAT;
}

void alarm_model_set_paused(bool_t paused) {
    uint64_t now = time_now_ms();
    if (paused == s_paused) return;
    if (s_display != NULL && s_display->duration_ms > 0) {
        uint32_t idx = (uint32_t)(s_display - s_descs);
        if (paused) {
            /* 冻结：把已流逝时间固化进 remain（起显时刻清 0 作"冻结中"标记） */
            uint32_t dur = s_display->duration_ms;
            uint32_t elapsed = (s_display_start != 0) ? (uint32_t)(now - s_display_start) : 0;
            s_slots[idx].remain_ms = (elapsed < dur) ? (dur - elapsed) : 0;
            s_display_start = 0;
        } else if (s_display_start == 0) {
            /* 恢复：重定起显基准 = 当前时刻 - 暂停前已流逝时长 */
            s_display_start = now - (uint64_t)(s_display->duration_ms - s_slots[idx].remain_ms);
        }
    }
    s_paused = paused;
}

ret_t alarm_model_init(void) {
    if (g_t_init) return RET_OK;
    memset(s_slots, 0x00, sizeof(s_slots));
    s_display = NULL;
    s_display_start = 0;
    s_paused = FALSE;
    s_seq_next = 1;
    mvvm_emitter_init(&g_em, "alarm.model");
    mvvm_emitter_on(dashboard_model_get_emitter(), on_model_changed, NULL);
    g_timer_id = timer_add(on_alarm_tick, NULL, ALARM_TICK_MS);
    if (g_timer_id == 0) {               
        log_warn("alarm_model: timer_add in [alarm_model_init] failed\n");
    }
    g_t_init = TRUE;
    return RET_OK;
}

void alarm_model_deinit(void) {
    if (!g_t_init) return;
    if (g_timer_id) {
        timer_remove(g_timer_id);
        g_timer_id = 0;
    }
    s_display = NULL;   /* deinit 后 get_display 不返回悬垂语义 */
    s_display_start = 0;
    mvvm_emitter_deinit(&g_em);
    g_t_init = FALSE;
}

mvvm_emitter_t* alarm_model_get_emitter(void) {
    return &g_em;
}

const alarm_desc_t* alarm_model_get_display(void) {
    return s_display;
}
