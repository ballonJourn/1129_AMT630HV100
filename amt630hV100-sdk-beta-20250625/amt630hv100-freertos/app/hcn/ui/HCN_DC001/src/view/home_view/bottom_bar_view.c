// src/view/home_view/bottom_bar_view.c
#include "bottom_bar_view.h"
#include "awtk.h"
#include "MVVM/viewModel/dashboard_vm.h"
#include "MVVM/model/dashboard_model.h"
#include "MVVM/viewModel/settings_vm.h"
#include "MVVM/core/binding.h"
#include "common.h"

static widget_t* s_trip_value = NULL;
static widget_t* s_odo_value = NULL;
static widget_t* s_batt_pct = NULL;
static widget_t* s_range_value = NULL;
static widget_t* s_batt_bar = NULL;
static widget_t* s_range_unit = NULL;

static void bb_set_num(widget_t* w, double v, const char* fmt) {
    char buf[24];
    if (w == NULL) return;
    tk_snprintf(buf, sizeof(buf), fmt, v);
    widget_set_text_utf8(w, buf);
}

static void bb_batt_color(int32_t pct) {
    const char* color = NULL;
    if (s_batt_bar == NULL) return;
    if (pct <= ELECTRI_LOW) {
        color = "#E53935";                     /* 红：低电量 */
    } else if (pct <= ELECTRI_MIDDLE) {
        color = "#FBC02D";                     /* 黄：中电量 */
    } else {
        color = "#22C55E";                     /* 绿：高电量 */
    }
    widget_set_style_str(s_batt_bar, "normal:fg_color", color);
}

/* 电量/续航渲染：m->battery 为 0-ELECTRI_MAX(255) 原始值（剩余续航 km 量纲，
 * 非百分比）。百分比 = 原始值×100/ELECTRI_MAX（四舍五入）→ bb_batt_pct/bb_batt_bar；
 * 续航 bb_range_value = 原始值本身（km），英里制 ×0.621371，单位 bb_range_unit 跟随制式 */
static void bb_render_battery(const dashboard_model_t* m) {
    int32_t pct = 0;
    if (m == NULL) return;

    pct = ((int32_t)m->battery * 100 + ELECTRI_MAX / 2) / ELECTRI_MAX;
    if (pct > 100) pct = 100;

    bb_set_num(s_batt_pct, pct, "%.0f");
    if (s_batt_bar != NULL) {
        widget_set_prop_int(s_batt_bar, WIDGET_PROP_VALUE, pct);
        bb_batt_color(pct);
    }

    if (settings_vm_get_unit() == SETTINGS_UNIT_MILE) {
        bb_set_num(s_range_value, (double)m->battery * 0.621371, "%.0f");
        if (s_range_unit != NULL) widget_set_text_utf8(s_range_unit, "mile");
    } else {
        bb_set_num(s_range_value, (double)m->battery, "%.0f");
        if (s_range_unit != NULL) widget_set_text_utf8(s_range_unit, "km");
    }
}

static void on_batt_changed(void* ctx, const void* value) {
    dashboard_vm_change_t* ch = (dashboard_vm_change_t*)value;
    (void)ctx;
    if (ch == NULL || ch->field != DASHBOARD_FIELD_BATTERY || ch->value == NULL) return;

    bb_render_battery(dashboard_model_get_data());
}

static void on_settings_unit_change(void* ctx, const void* value) {
    settings_change_t* ch = (settings_change_t*)value;
    (void)ctx;
    if (ch == NULL || ch->field != SETTINGS_FIELD_UNIT) return;
    bb_render_battery(dashboard_model_get_data());   /* 制式切换：续航数值/单位重算 */
}

ret_t bottom_bar_view_init(widget_t* win) {
    const dashboard_model_t* m = NULL;
    return_value_if_fail(win != NULL, RET_BAD_PARAMS);
    s_trip_value = widget_lookup(win, "bb_trip_value", TRUE);
    s_odo_value = widget_lookup(win, "bb_odo_value", TRUE);
    s_batt_pct = widget_lookup(win, "bb_batt_pct", TRUE);
    s_range_value = widget_lookup(win, "bb_range_value", TRUE);
    s_batt_bar = widget_lookup(win, "bb_batt_bar", TRUE);
    s_range_unit = widget_lookup(win, "bb_range_unit", TRUE);

    MVVM_BIND(win, dashboard_vm_emitter(), on_batt_changed);
    /* settings_vm_init 在 home_page.c 中先于视图 init 执行，此处订阅安全 */
    MVVM_BIND(win, settings_vm_get_emitter(), on_settings_unit_change);

    
    m = dashboard_model_get_data();
    bb_render_battery(m);
    return RET_OK;
}

ret_t bottom_bar_view_deinit(void) {
    // 窗口销毁后里程推送
    s_trip_value = NULL;
    s_odo_value = NULL;
    s_batt_pct = NULL;
    s_range_value = NULL;
    s_batt_bar = NULL;
    s_range_unit = NULL;
    return RET_OK;
}

ret_t bottom_bar_refresh_trip(double trip_km) {
    bb_set_num(s_trip_value, trip_km, "%.1f");
    return RET_OK;
}

ret_t bottom_bar_refresh_odo(double odo_km) {
    bb_set_num(s_odo_value, odo_km, "%.0f");
    return RET_OK;
}
