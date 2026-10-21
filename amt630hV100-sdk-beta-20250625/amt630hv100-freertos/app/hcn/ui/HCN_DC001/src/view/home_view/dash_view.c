#include "dash_view.h"
#include "awtk.h"
#include "image_value/image_value.h"
#include "progress_circle/progress_circle.h"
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


static const char* gear_text(dashboard_gear_e g) {
    switch (g) {
    case DASHBOARD_GEAR_PARK:     return "P";
    case DASHBOARD_GEAR_NEUTRAL:  return "N";
    case DASHBOARD_GEAR_DRIVE:    return "D";
    case DASHBOARD_GEAR_REVERSE:  return "R";
    default: return "--";  
    }
}


static int dash_display_value(int32_t speed_km) {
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
        image_value_set_value(s_speed_img, dash_display_value(s_shown_speed));
    }
}

/* 功率弧渲染：速度与功率已分离——右环只跟正功率顺时针，左环只跟负功率逆时针
 * （回馈），按符号互斥显隐，0 时两环全隐。
 */
static int s_power_side = 0;   /* 当前显示侧：1=右环(正) -1=左环(负) 0=双隐 */

static void dash_render_power(int32_t power) {
    int side = (power > 0) ? 1 : ((power < 0) ? -1 : 0);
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
        widget_set_text_utf8(s_gear, gear_text(m->gear));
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

    MVVM_BIND(win, dashboard_vm_emitter(), on_dash_changed);
    /* settings_vm_init 在 home_page.c 中先于视图 init 执行，此处订阅安全 */
    MVVM_BIND(win, settings_vm_get_emitter(), on_settings_unit_change);

    /* 常驻步进定时器 */
    s_ramp_timer = timer_add(on_ramp_tick, NULL, SPEED_RAMP_TICK_MS);

    m = dashboard_model_get_data();
    if (s_gear != NULL) widget_set_text_utf8(s_gear, gear_text(m->gear));
    dash_set_speed((int32_t)m->speed, TRUE);
    dash_render_power((int32_t)m->power);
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
    s_power_side = 0;
    s_shown_speed = 0;
    s_target_speed = 0;
    s_ramp_ticks = 0;
    return RET_OK;
}
