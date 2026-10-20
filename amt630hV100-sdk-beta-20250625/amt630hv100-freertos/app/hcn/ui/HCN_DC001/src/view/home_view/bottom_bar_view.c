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

/* 电量条分档颜色：≤ELECTRI_LOW 红 / ≤ELECTRI_MIDDLE 黄 / 其余绿
 * （色值与阈值统一在 common.h electri_bar_color，与顶栏 tb_pack_low 同口径） */
static void bb_batt_color(int32_t pct) {
    if (s_batt_bar == NULL) return;
    widget_set_style_str(s_batt_bar, "normal:fg_color", electri_bar_color(pct));
}

/* 电量/续航渲染：m->range 为续航里程 0-ELECTRI_MAX(255) 原始值（km 量纲，
 * VEH_MILEAGE_ENDURANCE_A）。百分比 = 原始值×100/ELECTRI_MAX（四舍五入）→ bb_batt_pct/bb_batt_bar；
 * 续航 bb_range_value = 原始值本身（km），英里制 ×0.621371，单位 bb_range_unit 跟随制式。
 * 分档变色 electri_pct/electri_bar_color 原逻辑不动（2026-10-20 数据源由 battery 换为 range） */
static void bb_render_battery(const dashboard_model_t* m) {
    int32_t pct = 0;
    if (m == NULL) return;

    pct = electri_pct((int32_t)m->range);

    bb_set_num(s_batt_pct, pct, "%.0f");
    if (s_batt_bar != NULL) {
        widget_set_prop_int(s_batt_bar, WIDGET_PROP_VALUE, pct);
        bb_batt_color(pct);
    }

    if (settings_vm_get_unit() == SETTINGS_UNIT_MILE) {
        bb_set_num(s_range_value, (double)m->range * 0.621371, "%.0f");
        if (s_range_unit != NULL) widget_set_text_utf8(s_range_unit, "mile");
    } else {
        bb_set_num(s_range_value, (double)m->range, "%.0f");
        if (s_range_unit != NULL) widget_set_text_utf8(s_range_unit, "km");
    }
}

static void on_batt_changed(void* ctx, const void* value) {
    dashboard_vm_change_t* ch = (dashboard_vm_change_t*)value;
    (void)ctx;
    if (ch == NULL || ch->value == NULL) return;
    /* 电量（百分比，顶栏）与续航（km，本栏）已拆为两个 model 字段：
     * 任一变化都全量重渲本栏（本栏只消费 range，电量变化时重渲幂等） */
    if (ch->field != DASHBOARD_FIELD_BATTERY && ch->field != DASHBOARD_FIELD_RANGE) return;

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
