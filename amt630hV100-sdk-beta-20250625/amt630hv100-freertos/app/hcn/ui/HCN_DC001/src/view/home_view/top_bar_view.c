#include "top_bar_view.h"
#include "awtk.h"
#include <string.h>
#include "MVVM/viewModel/time_vm.h"
#include "MVVM/viewModel/dashboard_vm.h"
#include "MVVM/model/dashboard_model.h"
#include "MVVM/core/binding.h"
#include "proxy/vehicle_data.h"
#include "view/home_view/lamp_flash.h"
#include "logic/hcn_selfcheck.h"
#include "common.h"

typedef struct {
    widget_t* time_h;
    widget_t* colon;
    widget_t* time_m;
} top_bar_time_t;

static top_bar_time_t s_tb_time;
static bool_t s_inited = FALSE;
static widget_t* s_top_bar_win = NULL;   /* top_bar 常驻窗口（popup 生命周期=整机） */

/* ── 灯态：eval 返回值 ── */
typedef enum {
    LAMP_OFF,     /* 熄灭 */
    LAMP_ON,      /* 常亮 */
    LAMP_FLASH,   /* 闪烁 */
} lamp_state_e;

typedef lamp_state_e (*lamp_eval_fn)(int32_t raw, const dashboard_model_t* m);

typedef struct {
    const char*  widget; 
    veh_signal_e sig;
    lamp_eval_fn eval;
} tb_lamp_desc_t;



/* 通用：raw==1 亮（二值灯通式） */
static lamp_state_e eval_on1(int32_t raw, const dashboard_model_t* m) {
    (void)m;
    return (raw == 1) ? LAMP_ON : LAMP_OFF;
}

/* 近光：远光亮时让位（同槽互斥保护，原被注释逻辑收编） */
static lamp_state_e eval_lowbeam(int32_t raw, const dashboard_model_t* m) {
    if (raw == 1 && m->signals[SIG_BCM_HighBeam] != 1) return LAMP_ON;
    return LAMP_OFF;
}

/* EPB 警告黄P：0灭 1亮 2闪(500ms) */
static lamp_state_e eval_epb_warn(int32_t raw, const dashboard_model_t* m) {
    (void)m;
    if (raw == 1) return LAMP_ON;
    if (raw == 2) return LAMP_FLASH;
    return LAMP_OFF;
}

/* EPB 驻车红P（行21）：0灭 1亮 2闪(500ms，"增加指示灯闪烁") */
static lamp_state_e eval_epb_park(int32_t raw, const dashboard_model_t* m) {
    return eval_epb_warn(raw, m);
}

/* 系统故障：合成 rank 1/2/3 亮 */
static lamp_state_e eval_sys_fault(int32_t raw, const dashboard_model_t* m) {
    (void)raw;
    int32_t r = dashboard_rank_combined(m);
    return (r >= 1 && r <= 3) ? LAMP_ON : LAMP_OFF;
}

/* 降功率运行：合成 rank 2/3/4 亮 */
static lamp_state_e eval_limp(int32_t raw, const dashboard_model_t* m) {
    (void)raw;
    int32_t r = dashboard_rank_combined(m);
    return (r >= 2 && r <= 4) ? LAMP_ON : LAMP_OFF;
}

/* 安全带未系：未系&车速>5 闪；未系&≤5 常亮 */
static lamp_state_e eval_seatbelt(int32_t raw, const dashboard_model_t* m) {
    if (raw != 1) return LAMP_OFF;
    return (m->speed > 5) ? LAMP_FLASH : LAMP_ON;
}

/* EPS 故障黄灯：1 亮；2 由 tb_eps_red 红灯负责*/
static lamp_state_e eval_eps(int32_t raw, const dashboard_model_t* m) {
    (void)m;
    return (raw == 1) ? LAMP_ON : LAMP_OFF;
}

/* EPS 故障红灯：2 亮（icon_eps_fault_red） */
static lamp_state_e eval_eps_red(int32_t raw, const dashboard_model_t* m) {
    (void)m;
    return (raw == 2) ? LAMP_ON : LAMP_OFF;
}

static const tb_lamp_desc_t s_lamps[] = {
    /* 行1：左簇 */
    { "tb_bt",        SIG_BT_Connected,                       eval_on1       },
    { "tb_highbeam",  SIG_BCM_HighBeam,                       eval_on1       },
    { "tb_lowbeam",   SIG_BCM_LowBeam,                        eval_lowbeam   },
    { "tb_auto",      SIG_BCM_AutoHeadlight,                  eval_on1       },
    { "tb_hazard",    SIG_BCM_PositionLight,                  eval_on1       }, 
    /* 行1：READY 簇 */
    { "tb_arrow_l",   SIG_BCM_TurnIndicatorLeft,              eval_on1       }, 
    { "tb_ready",     SIG_MCU_ReadyLight,                     eval_on1       },
    { "tb_arrow_r",   SIG_BCM_TurnIndicatorRight,             eval_on1       },
    /* 行1：故障簇 */
    { "tb_charge",    SIG_BCU_CC_Connect,                     eval_on1       }, 
    { "tb_hv",        SIG_BCU_HighVoltageCircuitOpenWarning,  eval_on1       }, 
    { "tb_brake",     SIG_Brake_FluidLow,                     eval_on1       }, 
    { "tb_epb_on2",   SIG_EPB_WarningLamp,                    eval_epb_warn  }, 
    { "tb_epb",       SIG_EPB_ParkLamp,                       eval_epb_park  }, 
    { "tb_vehicle",   SIG_MCU_FailureRank,                    eval_sys_fault },
    /* 行2 */
    { "tb_eps",       SIG_EPS_Fault,                          eval_eps       },  /* 1=黄灯 */
    { "tb_eps_red",   SIG_EPS_Fault,                          eval_eps_red   },  /* 2=红灯（同槽互斥） */
    { "tb_seatbelt",  SIG_BCM_SeatbeltBuckle,                 eval_seatbelt  },  
    { "tb_battery",   SIG_BCM_12V_LowBattery,                 eval_on1       },  
    { "tb_limp",      SIG_MCU_FailureRank_Limp,               eval_limp      },  
    { "tb_overheat",  SIG_MCU_Motor_ECU_HighTem,              eval_on1       },  
};
#define TB_LAMP_NUM (sizeof(s_lamps) / sizeof(s_lamps[0]))
static widget_t* s_lamp_widgets[TB_LAMP_NUM];
static widget_t* s_pack_bar = NULL;   /* tb_pack_low：顶栏电量进度条 */

/* 顶栏电量条：battery=电量百分比 0-100（VEH_TRAM_REMAIN_BATTARY），直刷进度条；
 * 分档色阈值 ELECTRI_LOW(10)/ELECTRI_MIDDLE(20) 本就是百分比量纲，原逻辑不变 */
static void tb_render_pack(int32_t battery) {
    if (s_pack_bar == NULL) return;
    widget_set_prop_int(s_pack_bar, WIDGET_PROP_VALUE, battery);
    widget_set_style_str(s_pack_bar, "normal:fg_color", electri_bar_color(battery));
}

static void tb_apply_time(int32_t hour, int32_t minute, bool_t colon_visible) {
    char buf[8];
    if (s_tb_time.time_h != NULL) {
        tk_snprintf(buf, sizeof(buf), "%02d", (int)hour);
        widget_set_text_utf8(s_tb_time.time_h, buf);
    }
    if (s_tb_time.colon != NULL) {
        widget_set_visible(s_tb_time.colon, colon_visible, FALSE);
    }
    if (s_tb_time.time_m != NULL) {
        tk_snprintf(buf, sizeof(buf), "%02d", (int)minute);
        widget_set_text_utf8(s_tb_time.time_m, buf);
    }
}

static void on_time_changed(void* ctx, const void* value) {
    const time_data_t* t = (const time_data_t*)value;
    (void)ctx;
    if (t != NULL) tb_apply_time(t->hour, t->minute, t->colon_visible);
}

static void on_dash_changed(void* ctx, const void* value) {
    dashboard_vm_change_t* ch = (dashboard_vm_change_t*)value;
    const dashboard_model_t* m = NULL;
    uint32_t i = 0;
    (void)ctx;
    if (ch == NULL || ch->value == NULL) return;
    /* SIGNALS=灯态源；SPEED=安全带闪/车门类条件；BATTERY=电量条 */
    if (ch->field != DASHBOARD_FIELD_SIGNALS &&
        ch->field != DASHBOARD_FIELD_SPEED    &&
        ch->field != DASHBOARD_FIELD_BATTERY) return;

    // 回读 model 取同刻一致快照（不直接用 ch->value）
    m = dashboard_model_get_data();

    if (ch->field == DASHBOARD_FIELD_BATTERY) {
        tb_render_pack((int32_t)m->battery);
        return;
    }

    /* 自检阶段（未到 CHECK_STATE_FINISHED）全灯常亮：整机自检观感，扫动期间
     * 不被 eval 数据（此时信号未就绪）熄灭；结束后按实际底层数据显示——
     * 恢复刷新由 dashboard_model 门禁解除时的首个强制 emit 保证 */
    bool_t checking = checkself_get_state() != (int)CHECK_STATE_FINISHED;
    for (i = 0; i < TB_LAMP_NUM; i++) {
        int32_t raw = m->signals[s_lamps[i].sig];
        lamp_state_e st = checking ? LAMP_ON : s_lamps[i].eval(raw, m);
        widget_t* w = s_lamp_widgets[i];
        if (w == NULL) continue;
        if (st == LAMP_FLASH) {
            lamp_flash_register(w);
        } else {
            lamp_flash_unregister(w);
            widget_set_visible(w, st == LAMP_ON, FALSE);
        }
    }

    /* 充电提醒：SOC≤10% 电量条闪烁。
      */
    int32_t soc = m->signals[SIG_BCU_StateofCharge];
    if (soc != VEH_INVALID_VALUE && s_pack_bar != NULL) {
        if (soc <= ELECTRI_LOW) {
            lamp_flash_register(s_pack_bar);
        } else {
            lamp_flash_unregister(s_pack_bar);
        }
    }
}

/* 常驻顶层轮询：top_bar 窗口不在 wm children 末尾（最顶）时 restack 回去。
 * 不用 WINDOW_OPEN/TO_FOREGROUND 事件钩子——wm 上的监听收不到其他窗口的事件
 * （window_manager_dispatch_window_event 只向目标窗口子树内传播） */
static ret_t on_zorder_poll(const timer_info_t* timer) {
    if (s_top_bar_win != NULL && s_top_bar_win->parent != NULL) {
        uint32_t nr = widget_count_children(s_top_bar_win->parent);
        uint32_t idx = widget_index_of(s_top_bar_win);
        if (idx != nr - 1) {
            log_debug("top_bar zorder: idx=%u nr=%u -> restack\n", idx, nr);
            widget_restack(s_top_bar_win, 0xffffff);
            /* widget_restack 只挪 children 顺序、不触发重绘：被上层页面盖过的区域
             * 保持脏像素（如时间只剩会自刷新的闪烁冒号），回到顶层后强制整窗重绘 */
            widget_invalidate_force(s_top_bar_win, NULL);
        }
    }
    return RET_REPEAT;
}

ret_t top_bar_view_init(widget_t* win) {
    uint32_t i = 0;
    int32_t hour = 0;
    int32_t minute = 0;
    return_value_if_fail(win != NULL, RET_BAD_PARAMS);
    if (s_inited) return RET_OK;
    memset(&s_tb_time, 0x00, sizeof(s_tb_time));
    memset(s_lamp_widgets, 0x00, sizeof(s_lamp_widgets));

    s_tb_time.time_h = widget_lookup(win, "tb_time_h", TRUE);
    s_tb_time.colon = widget_lookup(win, "tb_colon", TRUE);
    s_tb_time.time_m = widget_lookup(win, "tb_time_m", TRUE);
    for (i = 0; i < TB_LAMP_NUM; i++) {
        s_lamp_widgets[i] = widget_lookup(win, s_lamps[i].widget, TRUE);
    }
    s_pack_bar = widget_lookup(win, "tb_pack_low", TRUE);
    s_top_bar_win = win;

    // 初始快照
    // 灯态首帧由自检扫动的 dashboard_model_set(SPEED) 触发 apply（boot 约 1s 处）；XML 故障灯默认 visible= 上电短暂全亮属自检观感，勿改为 init 显式全灭（改变上电观感需产品确认）
    time_vm_get_current(&hour, &minute);
    tb_apply_time(hour, minute, TRUE);
    tb_render_pack((int32_t)dashboard_model_get_data()->battery);   // 电量条初值+分档色

    MVVM_BIND(win, time_vm_get_time_emitter(), on_time_changed);
    MVVM_BIND(win, dashboard_vm_emitter(), on_dash_changed);

    /* 常驻顶层轮询：wm 事件派发为窗口子树内向传播，wm 上的监听收不到其他
     * 窗口的 OPEN/TO_FOREGROUND，故用 200ms 轮询兜底——top_bar 不在 wm children
     * 末尾（最顶）即 restack 回去，任何页面打开/切换后最多 200ms 恢复顶栏 */
    timer_add(on_zorder_poll, NULL, 200);
    s_inited = TRUE;
    return RET_OK;
}

ret_t top_bar_view_deinit(void) {
    // 不在此处清订阅：MVVM_BIND 已注册 EVT_DESTROY，随窗口销毁自动注销
    memset(&s_tb_time, 0x00, sizeof(s_tb_time));
    memset(s_lamp_widgets, 0x00, sizeof(s_lamp_widgets));
    s_pack_bar = NULL;
    s_top_bar_win = NULL;
    s_inited = FALSE;
    return RET_OK;
}
