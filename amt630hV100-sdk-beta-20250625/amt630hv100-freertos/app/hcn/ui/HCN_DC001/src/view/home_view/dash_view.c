#include "dash_view.h"
#include "awtk.h"
#include "image_value/image_value.h"
#include "progress_circle/progress_circle.h"
#include "base/image_base.h"
#include "MVVM/viewModel/dashboard_vm.h"
#include "MVVM/model/dashboard_model.h"
#include "MVVM/viewModel/settings_vm.h"
#include "MVVM/core/binding.h"
#include "logic/hcn_selfcheck.h"
#include "common.h"

static widget_t* s_gear = NULL;
static widget_t* s_speed_img = NULL;
static widget_t* s_ring = NULL;        // dash_ring       右环：正功率顺时针弧（12 点位起）
static widget_t* s_ring_regen = NULL;  // dash_ring_regen 左环：负功率逆时针弧（回馈）
static widget_t* s_unit = NULL;
static widget_t* s_charge_anim = NULL;   // dash_charge_anim 充电光晕图（旋转模拟流光）
static widget_t* s_soc = NULL;           // dash_soc 充电 SOC% 大字
static widget_t* s_charge_status = NULL; // dash_charge_status Charging/完成
static int s_charge_state = -1;          // -1=未初始化 0=无 1=充电中 2=完成
static uint32_t s_rotate_timer = TK_INVALID_ID;
static float s_rotate_angle = 0;
static uint64_t s_last_rotate_ms = 0;

#define CHARGE_ROTATE_MS     50                        /* 旋转步进周期（帧率低时自动加大角度步长补偿） */
#define CHARGE_ROTATE_PER_MS (6.2831853f / 3000)       /* 3s/圈 */


static const char* gear_image(dashboard_gear_e g) {
    switch (g) {
    case DASHBOARD_GEAR_PARK:     return "icon_p";
    case DASHBOARD_GEAR_NEUTRAL:  return "icon_n";
    case DASHBOARD_GEAR_DRIVE:    return "icon_d";
    case DASHBOARD_GEAR_REVERSE:  return "icon_r";
    default: return "icon_invaild";
    }
}


int dash_speed_display(int32_t speed_km) {
    if (settings_vm_get_unit() == SETTINGS_UNIT_MILE) {
        return (int)(speed_km * 0.621371f + 0.5f);
    }
    return speed_km;
}

#define SPEED_RAMP_TICK_MS  50    /* 步进周期 */
#define SPEED_RAMP_STEPS    6     /* 步数预算 */

static int32_t  s_shown_speed = 0;        /* 当前显示值 */
static int32_t  s_target_speed = 0;       /* 目标（model 最新车速） */
static uint32_t s_ramp_timer = TK_INVALID_ID;
static uint32_t s_ramp_ticks = 0;         /* 本段渐进已走 tick 数 */

static void dash_render_speed(void) {
    if (s_speed_img != NULL) {
        image_value_set_value(s_speed_img, dash_speed_display(s_shown_speed));
    }
}

/* 功率弧渲染：速度与功率已分离——右环只跟正功率顺时针，左环只跟负功率逆时针
 * （回馈），按符号互斥显隐，0 时两环全隐。
 */
static int s_power_side = 0;   /* 当前显示侧：1=右环(正) -1=左环(负) 0=双隐 */

static void dash_render_power(int32_t power) {
    int side = (power > 0) ? 1 : ((power < 0) ? -1 : 0);

    if (s_charge_state == 1 || s_charge_state == 2) return;   /* 充电中功率环不让位回显 */
    int32_t mag = (power < 0) ? -power : power;
    int32_t full = (power < 0) ? (-POWER_MIN) : POWER_MAX;
    int32_t angle = 0;
    widget_t* ring = (side > 0) ? s_ring : ((side < 0) ? s_ring_regen : NULL);

    if (mag > full) mag = full;
    angle = (int32_t)((float_t)mag * ANGLE_MAX / full);

    if (side != s_power_side) {
        widget_t* out = (s_power_side > 0) ? s_ring
                      : ((s_power_side < 0) ? s_ring_regen : NULL);
        if (out != NULL) {
            widget_set_visible(out, FALSE, FALSE);
            progress_circle_set_value(out, 0);
        }
        s_power_side = side;
    }

    if (ring != NULL) {
        widget_set_visible(ring, side != 0, FALSE);
        // progress_circle_set_value(ring, (float_t)angle);
        widget_animate_value_to(ring, (float_t)angle, 200);
    }
}

/* ── 充电状态机（SIG_BCU_CurrentCharge：0 无 / 1 充电中 / 2 完成） ──
 * 充电中：原仪表元素（速度/单位/档位/功率环）全部让位，中央为光晕图匀速旋转
 * 模拟流光（单帧常驻缓存 ≈1MB，替代原 55 帧序列帧——板端 17MB 堆装不下逐帧
 * 解码的 1MB×55 位图缓存，实测 OOM）+ SOC% + 状态文字；
 * 完成：旋转冻结在当前角度，文字变"完成"；退出：恢复原仪表。
 * SOC 实时刷新（SIG_BCU_StateofCharge 0-100）。 */
static ret_t on_charge_rotate_tick(const timer_info_t* info) {
    uint64_t now = time_now_ms();
    (void)info;
    /* 按真实时间差步进：帧率低时不拖慢转速 */
    if (s_last_rotate_ms != 0) {
        s_rotate_angle += CHARGE_ROTATE_PER_MS * (float)(now - s_last_rotate_ms);
        while (s_rotate_angle >= 6.2831853f) s_rotate_angle -= 6.2831853f;
        if (s_charge_anim != NULL) {
            image_base_set_rotation(s_charge_anim, s_rotate_angle);
        }
    }
    s_last_rotate_ms = now;
    return RET_REPEAT;
}

static void charge_rotate_start(void) {
    s_rotate_angle = 0;
    s_last_rotate_ms = 0;
    if (s_charge_anim != NULL) image_base_set_rotation(s_charge_anim, 0);
    if (s_rotate_timer == TK_INVALID_ID) {
        s_rotate_timer = timer_add(on_charge_rotate_tick, NULL, CHARGE_ROTATE_MS);
    }
}

/* freeze=TRUE：完成态，冻结在当前角度；FALSE：退出，归零 */
static void charge_rotate_stop(bool_t freeze) {
    if (s_rotate_timer != TK_INVALID_ID) {
        timer_remove(s_rotate_timer);
        s_rotate_timer = TK_INVALID_ID;
    }
    s_last_rotate_ms = 0;
    if (!freeze && s_charge_anim != NULL) {
        s_rotate_angle = 0;
        image_base_set_rotation(s_charge_anim, 0);
    }
}

/* 充电光晕随 SOC 分档换图（控件 418×418 与图一致、在 dash_view 内居中，XML 已定）：
 * [0,10] 红（低电）、(10,20] 黄、(20,100] 绿；SOC 无效兜底绿色 */
static const char* charge_anim_image(int32_t soc) {
    if (soc < 0) {
        return "charging_green";
    }
    if (soc <= 10) {
        return "charging_red";
    }
    if (soc <= 20) {
        return "charging_yellow";
    }
    return "charging_green";
}

static void charge_soc_refresh(const dashboard_model_t* m) {
    if (s_charge_anim != NULL) {
        widget_set_prop_str(s_charge_anim, WIDGET_PROP_IMAGE,
                            charge_anim_image(m->signals[SIG_BCU_StateofCharge]));
    }
    if (s_soc != NULL) {
        char buf[16];
        tk_snprintf(buf, sizeof(buf), "%d%%", (int)m->signals[SIG_BCU_StateofCharge]);
        widget_set_text_utf8(s_soc, buf);
    }
}

static void charge_apply(int state) {
    const dashboard_model_t* m = dashboard_model_get_data();
    bool_t active = (state == 1 || state == 2);

    if (state == s_charge_state) return;
    s_charge_state = state;

    if (s_charge_anim != NULL) widget_set_visible(s_charge_anim, active, FALSE);
    if (s_soc != NULL) widget_set_visible(s_soc, active, FALSE);
    if (s_charge_status != NULL) widget_set_visible(s_charge_status, active, FALSE);
    /* 功率环强制归隐（dash_render_power 已加充电防护） */
    if (active && s_ring != NULL) { widget_set_visible(s_ring, FALSE, FALSE); }
    if (active && s_ring_regen != NULL) { widget_set_visible(s_ring_regen, FALSE, FALSE); }

    if (active) {
        if (s_speed_img != NULL) widget_set_visible(s_speed_img, FALSE, FALSE);
        if (s_unit != NULL) widget_set_visible(s_unit, FALSE, FALSE);
        if (s_gear != NULL) widget_set_visible(s_gear, FALSE, FALSE);

        charge_soc_refresh(m);
        if (s_charge_status != NULL) {
            widget_set_tr_text(s_charge_status,
                (state == 1) ? "dash_charging" : "dash_charge_done");
        }
        if (state == 1) {
            charge_rotate_start();
        } else {
            charge_rotate_stop(TRUE);   /* 完成态：冻结在当前角度 */
        }
    } else {
        /* 退出充电：恢复原仪表 */
        charge_rotate_stop(FALSE);
        if (s_speed_img != NULL) widget_set_visible(s_speed_img, TRUE, FALSE);
        if (s_unit != NULL) widget_set_visible(s_unit, TRUE, FALSE);
        if (s_gear != NULL) widget_set_visible(s_gear, TRUE, FALSE);
        s_power_side = 99;   /* 强制 dash_render_power 重算显隐 */
        dash_render_power((int32_t)m->power);
        dash_render_speed();
    }
}

static void charge_sync(const dashboard_model_t* m) {
    int raw = m->signals[SIG_BCU_CurrentCharge];
    int state = (raw == 1 || raw == 2) ? raw : 0;

    if (state != 0) {
        charge_soc_refresh(m);   /* 充电中 SOC 实时刷新 */
    }
    charge_apply(state);
}

static ret_t on_ramp_tick(const timer_info_t* info) {
    int32_t gap = s_target_speed - s_shown_speed;
    int32_t left = 0;
    int32_t step = 0;
    (void)info;

    if (gap == 0) {
        return RET_REPEAT;   
    }

    s_ramp_ticks++;
    left = (int32_t)SPEED_RAMP_STEPS - (int32_t)s_ramp_ticks;
    if (left <= 1) {
        s_shown_speed = s_target_speed;
        s_ramp_ticks = 0;
        dash_render_speed();
        return RET_REPEAT;
    }

    step = ((gap > 0 ? gap : -gap) + left - 1) / left;   
    if (step < 1) step = 1;
    s_shown_speed += (gap > 0) ? step : -step;
    if ((gap > 0 && s_shown_speed > s_target_speed) ||
        (gap < 0 && s_shown_speed < s_target_speed)) {
        s_shown_speed = s_target_speed;  
        s_ramp_ticks = 0;
    }
    dash_render_speed();

    if (s_shown_speed == s_target_speed) {
        s_ramp_ticks = 0;
    }
    return RET_REPEAT;
}

/* 速度显示入口：instant=TRUE 直通（自检扫动节奏由 hcn_selfcheck 控制，
 * 渐进会拖影扫动效果），否则步进 */
static void dash_set_speed(int32_t target, bool_t instant) {
    if (s_speed_img == NULL) return;
    if (instant || target == s_shown_speed) {
        s_shown_speed = target;
        s_target_speed = target;
        s_ramp_ticks = 0;
        dash_render_speed();
        return;
    }
    if (target != s_target_speed) {
        s_ramp_ticks = 0; 
    }
    s_target_speed = target;
}

static void on_settings_unit_change(void* ctx, const void* value) {
    settings_change_t* ch = (settings_change_t*)value;
    (void)ctx;
    if (ch == NULL || ch->field != SETTINGS_FIELD_UNIT) return;

    if (s_unit != NULL) {
        widget_set_text_utf8(s_unit,
            (settings_vm_get_unit() == SETTINGS_UNIT_MILE) ? "mph" : "km/h");
    }
    dash_render_speed();   /* 制式切换按当前显示值立即重算（mph 四舍五入随值变化） */
}

static void on_dash_changed(void* ctx, const void* value) {
    dashboard_vm_change_t* ch = (dashboard_vm_change_t*)value;
    const dashboard_model_t* m = NULL;
    (void)ctx;
    if (ch == NULL || ch->value == NULL) return;
    m = dashboard_model_get_data();

    if (ch->field == DASHBOARD_FIELD_SPEED) {
        dash_set_speed((int32_t)m->speed,
                       checkself_get_state() != (int)CHECK_STATE_FINISHED);
    }
    if (ch->field == DASHBOARD_FIELD_POWER) {
        dash_render_power((int32_t)m->power);
    }
    if (ch->field == DASHBOARD_FIELD_GEAR && s_gear != NULL) {
        widget_set_prop_str(s_gear, WIDGET_PROP_IMAGE, gear_image(m->gear));
    }
    if (ch->field == DASHBOARD_FIELD_SIGNALS) {
        charge_sync(m);
    }
}

ret_t dash_view_init(widget_t* win) {
    const dashboard_model_t* m = NULL;
    return_value_if_fail(win != NULL, RET_BAD_PARAMS);
    s_gear = widget_lookup(win, "dash_gear", TRUE);
    s_speed_img = widget_lookup(win, "dash_speed_img", TRUE);
    s_ring = widget_lookup(win, "dash_ring", TRUE);
    s_ring_regen = widget_lookup(win, "dash_ring_regen", TRUE);
    s_unit = widget_lookup(win, "dash_unit", TRUE);
    s_charge_anim = widget_lookup(win, "dash_charge_anim", TRUE);
    s_soc = widget_lookup(win, "dash_soc", TRUE);
    s_charge_status = widget_lookup(win, "dash_charge_status", TRUE);

    MVVM_BIND(win, dashboard_vm_emitter(), on_dash_changed);
    /* settings_vm_init 在 home_page.c 中先于视图 init 执行，此处订阅安全 */
    MVVM_BIND(win, settings_vm_get_emitter(), on_settings_unit_change);

    /* 常驻步进定时器 */
    s_ramp_timer = timer_add(on_ramp_tick, NULL, SPEED_RAMP_TICK_MS);

    m = dashboard_model_get_data();
    if (s_gear != NULL) widget_set_prop_str(s_gear, WIDGET_PROP_IMAGE, gear_image(m->gear));
    dash_set_speed((int32_t)m->speed, TRUE);
    dash_render_power((int32_t)m->power);
    /* 充电防御初始态：开机即充电中/完成则直接进入对应显示 */
    s_charge_state = -1;
    charge_sync(m);
    return RET_OK;
}

ret_t dash_view_deinit(void) {
    // 定时器随窗口销毁移除，防迟到 tick 访问已释放控件
    if (s_ramp_timer != TK_INVALID_ID) {
        timer_remove(s_ramp_timer);
        s_ramp_timer = TK_INVALID_ID;
    }
    s_gear = NULL;
    s_speed_img = NULL;
    s_ring = NULL;
    s_ring_regen = NULL;
    s_unit = NULL;
    if (s_rotate_timer != TK_INVALID_ID) {
        timer_remove(s_rotate_timer);
        s_rotate_timer = TK_INVALID_ID;
    }
    s_charge_anim = NULL;
    s_soc = NULL;
    s_charge_status = NULL;
    s_charge_state = -1;
    s_power_side = 0;
    s_shown_speed = 0;
    s_target_speed = 0;
    s_ramp_ticks = 0;
    return RET_OK;
}
