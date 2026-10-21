// src/view/home_view/ac_view.c — 空调右面板视图：模式行/风量/内外循环
// 纯状态驱动（MVVM）：订阅 ac_vm emitter，选中高亮只随 model 快照（usr_param
// 轮询镜像）刷新——点击仅发 CAN 意图（ac_vm_send_*），设置不成功状态不变、
// UI 不变色。初值按当前快照（上电 CAN 侧自行恢复并发送）。
#include "ac_view.h"
#include "awtk.h"
#include "MVVM/viewModel/ac_vm.h"
#include "MVVM/core/binding.h"

typedef struct {
    const char* name;
    uint8_t     key;   /* HCN_PARAM_AC_MODE 参数值（注意与旧 ac_mode_e 序不同） */
    const char* icon_n;
    const char* icon_p;
} ac_row_t;

static const ac_row_t s_rows[] = {
    { "rp_ac_off",     0, "btn_fan_off_n",      "btn_fan_off_p" },
    { "rp_ac_vent",    5, "btn_fan_n",          "btn_fan_p" },   /* 通风 */
    { "rp_ac_cool",    1, "btn_ac_n",           "btn_ac_p" },    /* 制冷 */
    { "rp_ac_heat",    2, "btn_warm_n",         "btn_warm_p" },  /* 制热 */
    { "rp_ac_demist",  4, "btn_defrost_front_n", "btn_defrost_front_p" }, /* 除雾 */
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

    if (m == NULL) return;

    for (i = 0; i < 5; i++) {
        widget_t* w = s_row_widgets[i];
        bool_t on = FALSE;
        if (w == NULL) continue;
        on = (m->mode == s_rows[i].key);
        widget_set_prop_str(w, WIDGET_PROP_STYLE, on ? "mode_row_on" : "mode_row");
        widget_set_style_str(w, "normal:bg_image", on ? s_rows[i].icon_p : s_rows[i].icon_n);
    }
    /* 风量：0:Off 1~3，直值刷新 */
    for (j = 0; j < 3; j++) {
        bool_t on = FALSE;
        if (s_fan[j] == NULL) continue;
        on = (m->fan_level == (uint8_t)(j + 1));
        widget_set_style_str(s_fan[j], "normal:icon", on ? fan_p[j] : fan_n[j]);
    }
    /* 内外循环：选中侧亮 _p 图 */
    if (s_air_ext != NULL) {
        widget_set_style_str(s_air_ext, "normal:icon",
                             m->air_internal ? "icon_air_external_n" : "icon_air_external_p");
    }
    if (s_air_int != NULL) {
        widget_set_style_str(s_air_int, "normal:icon",
                             m->air_internal ? "icon_air_internal_p" : "icon_air_internal_n");
    }
}

/* 点击 = 仅发 CAN 意图：不直接刷新，状态实际变化由 model 轮询 emit 驱动 */
static ret_t on_row_clicked(void* ctx, event_t* e) {
    (void)e;
    return ac_vm_send_ac_mode((uint8_t)(intptr_t)ctx);
}

static ret_t on_fan_clicked(void* ctx, event_t* e) {
    (void)e;
    return ac_vm_send_blower_level((uint8_t)(intptr_t)ctx);   /* 1~3（矩阵 0 被拒，UI 不发 0） */
}

static ret_t on_air_clicked(void* ctx, event_t* e) {
    bool_t want_internal = (ctx != NULL);
    const ac_model_t* m = ac_vm_get_data();
    (void)e;
    /* 已是目标态不重复发（保持原交互） */
    if ((m->air_internal ? TRUE : FALSE) != want_internal) {
        return ac_vm_send_intake_air(want_internal ? 1 : 0);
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
            MVVM_BIND_CLICK(s_row_widgets[i], on_row_clicked, (void*)(intptr_t)s_rows[i].key);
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
