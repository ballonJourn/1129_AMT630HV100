// src/view/home_view/ac_view.c — 空调右面板视图：模式行/风量/内外循环
#include "ac_view.h"
#include "awtk.h"
#include "MVVM/viewModel/ac_vm.h"
#include "MVVM/core/binding.h"

typedef struct {
    const char* name;
    ac_mode_e   mode;
    const char* icon_n;
    const char* icon_p;
} ac_row_t;

static const ac_row_t s_rows[] = {
    { "rp_ac_off",     AC_MODE_OFF,     "btn_fan_off_n", "btn_fan_off_p" },
    { "rp_ac_vent",    AC_MODE_VENT,    "btn_fan_n",     "btn_fan_p" },
    { "rp_ac_cool",    AC_MODE_COOL,    "btn_ac_n",      "btn_ac_p" },
    { "rp_ac_heat",    AC_MODE_HEAT,    "btn_warm_n",    "btn_warm_p" },
    { "rp_ac_defrost", AC_MODE_DEFROST, "btn_defrost_front_n", "btn_defrost_front_p" },
};

static widget_t* s_row_widgets[5];
static widget_t* s_fan[3];
static widget_t* s_air_ext = NULL;    /* 外循环 */
static widget_t* s_air_int = NULL;    /* 内循环 */

static void refresh_rows(void) {
    const ac_model_t* m = ac_vm_get_data();
    uint32_t i = 0;
    int j = 0;
    const char* fan_p[] = { "icon_wind_1_p", "icon_wind_2_p", "icon_wind_3_p" };
    const char* fan_n[] = { "icon_wind_1_n", "icon_wind_2_n", "icon_wind_3_n" };

    for (i = 0; i < 5; i++) {
        widget_t* w = s_row_widgets[i];
        bool_t on = FALSE;
        if (w == NULL) continue;
        on = (m->mode == s_rows[i].mode);
        widget_set_prop_str(w, WIDGET_PROP_STYLE, on ? "mode_row_on" : "mode_row");
        widget_set_style_str(w, "normal:bg_image", on ? s_rows[i].icon_p : s_rows[i].icon_n);
    }
    // 风量
    for (j = 0; j < 3; j++) {
        bool_t on = FALSE;
        if (s_fan[j] == NULL) continue;
        on = (m->fan_level == (j + 1)) && m->mode != AC_MODE_OFF;
        widget_set_style_str(s_fan[j], "normal:icon", on ? fan_p[j] : fan_n[j]);
        // widget_set_visible(s_fan[j], m->mode != AC_MODE_OFF, FALSE);
    }
    // 内外循环
    if (s_air_ext != NULL) {
        widget_set_style_str(s_air_ext, "normal:icon",
                             m->air_internal ? "icon_air_external_n" : "icon_air_external_p");
    }
    if (s_air_int != NULL) {
        widget_set_style_str(s_air_int, "normal:icon",
                             m->air_internal ? "icon_air_internal_p" : "icon_air_internal_n");
    }
}

static ret_t on_row_clicked(void* ctx, event_t* e) {
    (void)e;
    return ac_vm_set_mode((ac_mode_e)(intptr_t)ctx);
}

static ret_t on_fan_clicked(void* ctx, event_t* e) {
    int level = (int)(intptr_t)ctx;
    int dir = 0;
    const ac_model_t* m = NULL;
    (void)e;
    m = ac_vm_get_data();
    dir = level > (int)m->fan_level ? 1 : -1;
    // 直接点选目标档位：步进到目标；
    while ((int)ac_vm_get_data()->fan_level != level) {
        ac_vm_step_fan(dir);
    }
    return RET_OK;
}


static ret_t on_air_clicked(void* ctx, event_t* e) {
    bool_t want_internal = (ctx != NULL);
    const ac_model_t* m = ac_vm_get_data();
    (void)e;
    if ((m->air_internal ? TRUE : FALSE) != want_internal) {
        return ac_vm_toggle_air_cycle();
    }
    return RET_OK;
}

static void on_ac_change(void* ctx, const void* value) {
    (void)ctx;
    (void)value;
    refresh_rows();
}

ret_t ac_view_init(widget_t* win) {
    uint32_t i = 0;
    int j = 0;
    return_value_if_fail(win != NULL, RET_BAD_PARAMS);
    for (i = 0; i < 5; i++) {
        s_row_widgets[i] = widget_lookup(win, s_rows[i].name, TRUE);
        if (s_row_widgets[i] != NULL) {
            MVVM_BIND_CLICK(s_row_widgets[i], on_row_clicked, (void*)(intptr_t)s_rows[i].mode);
        }
    }
    s_fan[0] = widget_lookup(win, "rp_fan_1", TRUE);
    s_fan[1] = widget_lookup(win, "rp_fan_2", TRUE);
    s_fan[2] = widget_lookup(win, "rp_fan_3", TRUE);
    for (j = 0; j < 3; j++) {
        if (s_fan[j] != NULL) MVVM_BIND_CLICK(s_fan[j], on_fan_clicked, (void*)(intptr_t)(j + 1));
    }
    s_air_ext = widget_lookup(win, "rp_air_external", TRUE);
    if (s_air_ext != NULL) MVVM_BIND_CLICK(s_air_ext, on_air_clicked, NULL);          /* ctx=NULL → 目标态=外循环 */
    s_air_int = widget_lookup(win, "rp_air_internal", TRUE);
    if (s_air_int != NULL) MVVM_BIND_CLICK(s_air_int, on_air_clicked, (void*)1);      /* ctx 非 NULL → 目标态=内循环 */

    ac_vm_init();   // 先 init 再订阅：首次 init 会重置 emitter
    MVVM_BIND(win, ac_vm_get_emitter(), on_ac_change);
    refresh_rows();
    return RET_OK;
}

ret_t ac_view_deinit(void) {
    uint32_t i = 0;
    int j = 0;
    for (i = 0; i < 5; i++) s_row_widgets[i] = NULL;
    for (j = 0; j < 3; j++) s_fan[j] = NULL;
    s_air_ext = NULL;
    s_air_int = NULL;
    return RET_OK;
}
