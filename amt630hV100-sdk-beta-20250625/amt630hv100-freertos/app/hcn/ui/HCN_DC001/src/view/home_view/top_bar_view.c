// src/view/home_view/top_bar_view.c — 顶栏：时间三件套 + 信号灯群（灯位表循环驱动）
// 灯位表 s_lamp_maps 的枚举序与 vehicle_data.h veh_signal_e（top_bar 灯位从左到右）
// 及 home_page.xml tb_* 图标布局一一对应；on_dash_changed 回读 model signals 数组
// 循环驱动显隐。底层未接的信号在映射表（vehicle_data.c signalMaps[]）以 0xFF 预存，
// model 侧恒 0（灯灭），无需视图特判。
#include "top_bar_view.h"
#include "awtk.h"
#include <string.h>
#include "MVVM/viewModel/time_vm.h"
#include "MVVM/viewModel/dashboard_vm.h"
#include "MVVM/model/dashboard_model.h"
#include "MVVM/core/binding.h"
#include "proxy/vehicle_data.h"
#include "common.h"

typedef struct {
    widget_t* time_h;
    widget_t* colon;
    widget_t* time_m;
} top_bar_time_t;

static top_bar_time_t s_tb_time;
static bool_t s_inited = FALSE;

typedef struct {
    const char*  name;
    veh_signal_e sig;
} tb_lamp_map_t;
static const tb_lamp_map_t s_lamp_maps[] = {
    /* 行1：左簇（灯语） */
    { "tb_bt",        VEH_BT            },
    { "tb_highbeam",  VEH_HIGH_BEAM     },
    { "tb_lowbeam",   VEH_LOW_BEAM      },
    { "tb_auto",      VEH_AUTO_BEAM     },
    { "tb_hazard",    VEH_BRAKE         },
    /* 行1：READY 簇（两侧箭头为转向灯） */
    { "tb_arrow_l",   VEH_LEFT          },
    { "tb_ready",     VEH_READY         },
    { "tb_arrow_r",   VEH_RIGHT         },
    /* 行1：故障簇 */
    { "tb_charge",    VEH_CHARGE        },
    { "tb_hv",        VEH_HV_FAULT      },
    { "tb_brake",     VEH_BRAKE_FAULT   },
    { "tb_epb_on2",   VEH_EPB_WARNING   },
    { "tb_epb",       VEH_EPB_APPLIED   },
    { "tb_vehicle",   VEH_VEHICLE_FAULT },
    { "tb_abs",       VEH_ABS           },
    /* 行2 */
    { "tb_eps",       VEH_EPS           },
    { "tb_seatbelt",  VEH_BELT          },
    { "tb_battery",   VEH_BATT_FAULT    },
};
#define TB_LAMP_NUM (sizeof(s_lamp_maps) / sizeof(s_lamp_maps[0]))
static widget_t* s_lamp_widgets[TB_LAMP_NUM];
static widget_t* s_pack_bar = NULL;   /* tb_pack_low：顶栏电量进度条（BATTERY 驱动） */

/* 顶栏电量条：与底栏 bb_batt_bar 同数据同分档——battery 原始值(0-ELECTRI_MAX
 * 剩余续航 km) → 百分比 0-100 → 进度条值 + 分档色（换算/色值在 common.h） */
static void tb_render_pack(int32_t battery) {
    int32_t pct = electri_pct(battery);
    if (s_pack_bar == NULL) return;
    widget_set_prop_int(s_pack_bar, WIDGET_PROP_VALUE, pct);
    widget_set_style_str(s_pack_bar, "normal:fg_color", electri_bar_color(pct));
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
    if (ch->field != DASHBOARD_FIELD_SIGNALS && ch->field != DASHBOARD_FIELD_BATTERY) return;

    // 不直接用 ch->value：signals 是整组快照，回读 model 保证各图标取自同一时刻的一致状态。
    // 灯位表循环驱动：表序 = 枚举序 = 从左到右布局序，新增灯位只需扩表+扩枚举+扩映射
    m = dashboard_model_get_data();

    // 顶栏电量条：与底栏 bb_batt_bar 同源（battery 原始值 → 百分比 → 分档色）
    if (ch->field == DASHBOARD_FIELD_BATTERY) {
        tb_render_pack((int32_t)m->battery);
        return;
    }

    for (i = 0; i < TB_LAMP_NUM; i++) {
        bool_t on = m->signals[s_lamp_maps[i].sig];
        // /* 近光/远光同槽互斥：远光亮时近光让位（真机两信号同亮的保护，
        //  * PC 侧 mapped 信号回读恒真的 quirk 也靠它避开同槽叠图） */
        // if (s_lamp_maps[i].sig == VEH_LOW_BEAM && m->signals[VEH_HIGH_BEAM]) {
        //     on = FALSE;
        // }
        if (s_lamp_widgets[i] != NULL) {
            widget_set_visible(s_lamp_widgets[i], on, FALSE);
        }
    }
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
        s_lamp_widgets[i] = widget_lookup(win, s_lamp_maps[i].name, TRUE);
    }
    s_pack_bar = widget_lookup(win, "tb_pack_low", TRUE);

    // 初始快照
    time_vm_get_current(&hour, &minute);
    tb_apply_time(hour, minute, TRUE);
    tb_render_pack((int32_t)dashboard_model_get_data()->battery);   // 电量条初值+分档色

    MVVM_BIND(win, time_vm_get_time_emitter(), on_time_changed);
    MVVM_BIND(win, dashboard_vm_emitter(), on_dash_changed);
    s_inited = TRUE;
    return RET_OK;
}

ret_t top_bar_view_deinit(void) {
    // 不在此处清订阅：MVVM_BIND 已注册 EVT_DESTROY，随窗口销毁自动注销
    memset(&s_tb_time, 0x00, sizeof(s_tb_time));
    memset(s_lamp_widgets, 0x00, sizeof(s_lamp_widgets));
    s_pack_bar = NULL;
    s_inited = FALSE;
    return RET_OK;
}
