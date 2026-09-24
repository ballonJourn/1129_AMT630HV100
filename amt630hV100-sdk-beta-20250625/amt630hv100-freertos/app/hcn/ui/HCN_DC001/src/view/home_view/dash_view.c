// src/view/home_view/dash_view.c
#include "dash_view.h"
#include "awtk.h"
#include "MVVM/viewModel/dashboard_vm.h"
#include "MVVM/model/dashboard_model.h"
#include "MVVM/viewModel/settings_vm.h"
#include "MVVM/core/binding.h"

static widget_t* s_gear = NULL;
static widget_t* s_speed = NULL;
static widget_t* s_unit = NULL;

static const char* gear_text(dashboard_gear_e g) {
    switch (g) {
    case DASHBOARD_GEAR_PARK:     return "P";
    case DASHBOARD_GEAR_NEUTRAL:  return "N";
    case DASHBOARD_GEAR_DRIVE:    return "D";
    case DASHBOARD_GEAR_REVERSE:  return "R";
    default: return "";
    }
}

/* 中央仪表速度/单位跟随 settings unit（Task 15 遗留项）：
 * 英里制换算 1km≈0.621371mi，+0.5 四舍五入；单位标注同步 "mph"/"km/h"。
 * 刷新路径双保险：速度 50ms 级高频刷新每次直读单值快照（低开销），
 * 单位制式切换（低频）另由 settings emitter 驱动立即重刷——
 * 覆盖静止/巡航时速度不变、单位文本滞留旧制式的窗口期 */
static int dash_speed_value(const dashboard_model_t* m) {
    if (settings_vm_get_unit() == SETTINGS_UNIT_MILE) {
        return (int)(m->speed * 0.621371f + 0.5f);
    }
    return (int)m->speed;
}

static void dash_refresh_speed(const dashboard_model_t* m) {
    char buf[8];
    if (s_speed != NULL) {
        tk_snprintf(buf, sizeof(buf), "%d", dash_speed_value(m));
        widget_set_text_utf8(s_speed, buf);
    }
    if (s_unit != NULL) {
        widget_set_text_utf8(s_unit,
            (settings_vm_get_unit() == SETTINGS_UNIT_MILE) ? "mph" : "km/h");
    }
}

/* 单位制式切换事件（settings emitter）：立即按新制式重刷速度/单位文本 */
static void on_settings_unit_change(void* ctx, const void* value) {
    settings_change_t* ch = (settings_change_t*)value;
    (void)ctx;
    if (ch == NULL || ch->field != SETTINGS_FIELD_UNIT) return;
    dash_refresh_speed(dashboard_model_get_data());
}

static void on_dash_changed(void* ctx, const void* value) {
    dashboard_vm_change_t* ch = (dashboard_vm_change_t*)value;
    const dashboard_model_t* m = NULL;
    (void)ctx;
    if (ch == NULL || ch->value == NULL) return;
    m = dashboard_model_get_data();

    if (ch->field == DASHBOARD_FIELD_SPEED) {
        dash_refresh_speed(m);
    }
    if (ch->field == DASHBOARD_FIELD_GEAR && s_gear != NULL) {
        widget_set_text_utf8(s_gear, gear_text(m->gear));
    }
}

ret_t dash_view_init(widget_t* win) {
    const dashboard_model_t* m = NULL;
    return_value_if_fail(win != NULL, RET_BAD_PARAMS);
    s_gear = widget_lookup(win, "dash_gear", TRUE);
    s_speed = widget_lookup(win, "dash_speed", TRUE);
    s_unit = widget_lookup(win, "dash_unit", TRUE);

    MVVM_BIND(win, dashboard_vm_emitter(), on_dash_changed);
    /* settings_vm_init 在 home_page.c 中先于视图 init 执行，此处订阅安全 */
    MVVM_BIND(win, settings_vm_get_emitter(), on_settings_unit_change);

    // 初始快照
    m = dashboard_model_get_data();
    if (s_gear != NULL) widget_set_text_utf8(s_gear, gear_text(m->gear));
    dash_refresh_speed(m);
    return RET_OK;
}

ret_t dash_view_deinit(void) {
    s_gear = NULL;   // deinit 清指针：窗口销毁后 VM 事件仍可能到来
    s_speed = NULL;
    s_unit = NULL;
    return RET_OK;
}
