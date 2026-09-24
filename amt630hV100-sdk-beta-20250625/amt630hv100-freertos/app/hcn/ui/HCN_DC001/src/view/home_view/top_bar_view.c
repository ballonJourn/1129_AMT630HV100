// src/view/home_view/top_bar_view.c
#include "top_bar_view.h"
#include "awtk.h"
#include <string.h>
#include "MVVM/viewModel/time_vm.h"
#include "MVVM/viewModel/dashboard_vm.h"
#include "MVVM/model/dashboard_model.h"
#include "MVVM/core/binding.h"

typedef struct {
    widget_t* time_h;
    widget_t* colon;
    widget_t* time_m;
    widget_t* bt;
    widget_t* highbeam;
    widget_t* lowbeam;
    widget_t* ready;
    widget_t* arrow_l;
    widget_t* arrow_r;
    widget_t* epb;
    widget_t* hazard;
    widget_t* abs;
} top_bar_t;

static top_bar_t s_tb;
static bool_t s_inited = FALSE;

static const char* s_tb_names[] = {
    "tb_time_h", "tb_colon", "tb_time_m",
    "tb_bt", "tb_highbeam", "tb_lowbeam",
    "tb_ready", "tb_arrow_l", "tb_arrow_r",
    "tb_epb", "tb_hazard", "tb_abs",
};
static widget_t** s_tb_widgets[] = {
    &s_tb.time_h, &s_tb.colon, &s_tb.time_m,
    &s_tb.bt, &s_tb.highbeam, &s_tb.lowbeam,
    &s_tb.ready, &s_tb.arrow_l, &s_tb.arrow_r,
    &s_tb.epb, &s_tb.hazard, &s_tb.abs,
};

static void tb_apply_time(int32_t hour, int32_t minute, bool_t colon_visible) {
    char buf[8];
    if (s_tb.time_h != NULL) {
        tk_snprintf(buf, sizeof(buf), "%02d", (int)hour);
        widget_set_text_utf8(s_tb.time_h, buf);
    }
    if (s_tb.colon != NULL) {
        widget_set_visible(s_tb.colon, colon_visible, FALSE);
    }
    if (s_tb.time_m != NULL) {
        tk_snprintf(buf, sizeof(buf), "%02d", (int)minute);
        widget_set_text_utf8(s_tb.time_m, buf);
    }
}

static void on_time_changed(void* ctx, const void* value) {
    const time_data_t* t = (const time_data_t*)value;
    (void)ctx;
    if (t != NULL) tb_apply_time(t->hour, t->minute, t->colon_visible);
}

static void on_dash_changed(void* ctx, const void* value) {
    const dashboard_model_t* m = NULL;
    dashboard_vm_change_t* ch = (dashboard_vm_change_t*)value;
    (void)ctx;
    if (ch == NULL || ch->value == NULL) return;
    if (ch->field != DASHBOARD_FIELD_SIGNALS) return;

    // 不直接用 ch->value：signals 是整组快照，回读 model 保证各图标取自同一时刻的一致状态
    m = dashboard_model_get_data();
    if (s_tb.bt != NULL)       widget_set_visible(s_tb.bt, m->signals[VEH_BT], FALSE);
    if (s_tb.highbeam != NULL) widget_set_visible(s_tb.highbeam, m->signals[VEH_HIGH_BEAM], FALSE);
    if (s_tb.lowbeam != NULL)  widget_set_visible(s_tb.lowbeam, !m->signals[VEH_HIGH_BEAM] && m->signals[VEH_AUTO_BEAM], FALSE);
    if (s_tb.ready != NULL)    widget_set_visible(s_tb.ready, m->signals[VEH_READY], FALSE);
    if (s_tb.arrow_l != NULL)  widget_set_visible(s_tb.arrow_l, m->signals[VEH_READY], FALSE);
    if (s_tb.arrow_r != NULL)  widget_set_visible(s_tb.arrow_r, m->signals[VEH_READY], FALSE);
    if (s_tb.epb != NULL)      widget_set_visible(s_tb.epb, m->signals[VEH_READY] == FALSE, FALSE);
    if (s_tb.hazard != NULL)   widget_set_visible(s_tb.hazard, m->signals[VEH_BRAKE], FALSE);
    if (s_tb.abs != NULL)      widget_set_visible(s_tb.abs, m->signals[VEH_ABS], FALSE);
}

ret_t top_bar_view_init(widget_t* win) {
    uint32_t i = 0;
    int32_t hour = 0;
    int32_t minute = 0;
    return_value_if_fail(win != NULL, RET_BAD_PARAMS);
    if (s_inited) return RET_OK;
    memset(&s_tb, 0x00, sizeof(s_tb));

    for (i = 0; i < ARRAY_SIZE(s_tb_names); i++) {
        *s_tb_widgets[i] = widget_lookup(win, s_tb_names[i], TRUE);
    }

    // 初始快照
    time_vm_get_current(&hour, &minute);
    tb_apply_time(hour, minute, TRUE);

    MVVM_BIND(win, time_vm_get_time_emitter(), on_time_changed);
    MVVM_BIND(win, dashboard_vm_emitter(), on_dash_changed);
    s_inited = TRUE;
    return RET_OK;
}

ret_t top_bar_view_deinit(void) {
    // 不在此处清订阅：MVVM_BIND 已注册 EVT_DESTROY，随窗口销毁自动注销
    memset(&s_tb, 0x00, sizeof(s_tb));
    s_inited = FALSE;
    return RET_OK;
}
