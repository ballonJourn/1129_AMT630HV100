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
static widget_t* s_trip_unit = NULL;   /* bb_trip_unit 里程单位文本（km/mile） */
static widget_t* s_odo_unit = NULL;    /* bb_odo_unit  里程单位文本（km/mile） */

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

/* 电量/续航渲染：电量直读 m->battery（百分比 0-100，VEH_TRAM_REMAIN_BATTARY，
 *  */
static void bb_render_battery(const dashboard_model_t* m) {
    int32_t pct = 0;
    if (m == NULL) return;

    pct = (int32_t)m->battery;

    bb_set_num(s_batt_pct, pct, "%.0f");
    if (s_batt_bar != NULL) {
        widget_set_prop_int(s_batt_bar, WIDGET_PROP_VALUE, pct);
        bb_batt_color(pct);
    }

    // if (settings_vm_get_unit() == SETTINGS_UNIT_MILE) {
    //     bb_set_num(s_range_value, (double)m->range * 0.621371, "%.0f");
    //     if (s_range_unit != NULL) widget_set_text_utf8(s_range_unit, "mile");
    // } else {
    //     bb_set_num(s_range_value, (double)m->range, "%.0f");
    //     if (s_range_unit != NULL) widget_set_text_utf8(s_range_unit, "km");
    // }
}

static void on_batt_changed(void* ctx, const void* value) {
    dashboard_vm_change_t* ch = (dashboard_vm_change_t*)value;
    (void)ctx;
    if (ch == NULL || ch->value == NULL) return;
    /* 电量（百分比，顶栏+本栏）与续航（km，本栏）已拆为两个 model 字段：
     * 任一变化都全量重渲本栏（电量变化时本栏重渲幂等） */
    if (ch->field != DASHBOARD_FIELD_BATTERY && ch->field != DASHBOARD_FIELD_RANGE) return;

    bb_render_battery(dashboard_model_get_data());
}

static void bb_render_unit_labels(void) {
    const char* u = (settings_vm_get_unit() == SETTINGS_UNIT_MILE) ? "mile" : "km";
    if (s_trip_unit != NULL) widget_set_text_utf8(s_trip_unit, u);
    if (s_odo_unit != NULL) widget_set_text_utf8(s_odo_unit, u);
}

static void on_settings_unit_change(void* ctx, const void* value) {
    settings_change_t* ch = (settings_change_t*)value;
    (void)ctx;
    if (ch == NULL || ch->field != SETTINGS_FIELD_UNIT) return;
    bb_render_battery(dashboard_model_get_data());   /* 制式切换：续航数值/单位重算 */
    bb_render_unit_labels();
}

ret_t bottom_bar_view_init(widget_t* win) {
    const dashboard_model_t* m = NULL;
    return_value_if_fail(win != NULL, RET_BAD_PARAMS);
    s_trip_value = widget_lookup(win, "bb_trip_value", TRUE);
    s_odo_value = widget_lookup(win, "bb_odo_value", TRUE);
    s_batt_pct = widget_lookup(win, "bb_batt_pct", TRUE);
    s_batt_bar = widget_lookup(win, "bb_batt_bar", TRUE);
    s_trip_unit = widget_lookup(win, "bb_trip_unit", TRUE);
    s_odo_unit = widget_lookup(win, "bb_odo_unit", TRUE);
    // s_range_value = widget_lookup(win, "bb_range_value", TRUE);
    // s_range_unit = widget_lookup(win, "bb_range_unit", TRUE);

    MVVM_BIND(win, dashboard_vm_emitter(), on_batt_changed);
    /* settings_vm_init 在 home_page.c 中先于视图 init 执行，此处订阅安全 */
    MVVM_BIND(win, settings_vm_get_emitter(), on_settings_unit_change);

    bb_render_unit_labels();   /* 初始单位文本 */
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
    s_trip_unit = NULL;
    s_odo_unit = NULL;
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
