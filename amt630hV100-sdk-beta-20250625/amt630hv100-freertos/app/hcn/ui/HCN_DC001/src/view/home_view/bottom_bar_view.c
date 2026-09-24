// src/view/home_view/bottom_bar_view.c
#include "bottom_bar_view.h"
#include "awtk.h"
#include "MVVM/viewModel/dashboard_vm.h"
#include "MVVM/model/dashboard_model.h"
#include "MVVM/core/binding.h"

static widget_t* s_trip_value = NULL;
static widget_t* s_odo_value = NULL;
static widget_t* s_batt_pct = NULL;
static widget_t* s_range_value = NULL;
static widget_t* s_batt_bar = NULL;

static void bb_set_num(widget_t* w, double v, const char* fmt) {
    char buf[24];
    if (w == NULL) return;
    tk_snprintf(buf, sizeof(buf), fmt, v);
    widget_set_text_utf8(w, buf);
}

static void on_batt_changed(void* ctx, const void* value) {
    dashboard_vm_change_t* ch = (dashboard_vm_change_t*)value;
    const dashboard_model_t* m = NULL;
    int32_t pct = 0;
    (void)ctx;
    if (ch == NULL || ch->field != DASHBOARD_FIELD_BATTERY || ch->value == NULL) return;
    m = dashboard_model_get_data();
    pct = m->battery;           // 0-100
    bb_set_num(s_batt_pct, pct, "%.0f");
    bb_set_num(s_range_value, pct, "%.0f");  // 续航=电量% × 系数,模拟数据先同值
    if (s_batt_bar != NULL) widget_set_prop_int(s_batt_bar, WIDGET_PROP_VALUE, pct);
}

ret_t bottom_bar_view_init(widget_t* win) {
    return_value_if_fail(win != NULL, RET_BAD_PARAMS);
    s_trip_value = widget_lookup(win, "bb_trip_value", TRUE);
    s_odo_value = widget_lookup(win, "bb_odo_value", TRUE);
    s_batt_pct = widget_lookup(win, "bb_batt_pct", TRUE);
    s_range_value = widget_lookup(win, "bb_range_value", TRUE);
    s_batt_bar = widget_lookup(win, "bb_batt_bar", TRUE);

    MVVM_BIND(win, dashboard_vm_emitter(), on_batt_changed);
    return RET_OK;
}

ret_t bottom_bar_view_deinit(void) {
    // 窗口销毁后里程推送(bottom_bar_refresh_*)仍可能到来，指针置空防 use-after-free
    s_trip_value = NULL;
    s_odo_value = NULL;
    s_batt_pct = NULL;
    s_range_value = NULL;
    s_batt_bar = NULL;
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
