// src/view/home_view/light_view.c — 灯光右面板视图：模式行 + 总关大按钮
#include "light_view.h"
#include "awtk.h"
#include "MVVM/viewModel/light_vm.h"
#include "MVVM/core/binding.h"

typedef struct {
    const char*  name;
    light_mode_e mode;
    const char*  icon_n;
    const char*  icon_p;
} lt_row_t;

static const lt_row_t s_rows[] = {
    { "rp_lt_auto",     LIGHT_MODE_AUTO,     "btn_headlight_auto_n", "btn_headlight_auto_p" },
    { "rp_lt_low",      LIGHT_MODE_LOW_BEAM, "btn_headlight_low_n",  "btn_headlight_low_p" },
    { "rp_lt_position", LIGHT_MODE_POSITION, "btn_parking_light_n",  "btn_parking_light_p" },
};

static widget_t* s_row_widgets[3];
static widget_t* s_big = NULL;

static void refresh_rows(void) {
    const light_model_t* m = light_vm_get_data();
    uint32_t i = 0;
    for (i = 0; i < 3; i++) {
        widget_t* w = s_row_widgets[i];
        bool_t on = FALSE;
        if (w == NULL) continue;
        on = (m->mode == s_rows[i].mode);
        widget_set_prop_str(w, WIDGET_PROP_STYLE, on ? "mode_row_on" : "mode_row");
        widget_set_style_str(w, "normal:bg_image", on ? s_rows[i].icon_p : s_rows[i].icon_n);
    }
    if (s_big != NULL) {
        // 大按钮：关闭态高亮（btn_light_off 图标本身带开关语义）
        bool_t off = (m->mode == LIGHT_MODE_OFF);
        widget_set_prop_str(s_big, WIDGET_PROP_STYLE, off ? "mode_row_on" : "mode_row");
        widget_set_style_str(s_big, "normal:bg_image", off ? "btn_light_off_p" : "btn_light_off_n");
    }
}

static ret_t on_row_clicked(void* ctx, event_t* e) {
    (void)e;
    return light_vm_set_mode((light_mode_e)(intptr_t)ctx);
}

static ret_t on_close_clicked(void* ctx, event_t* e) {
    (void)ctx;
    (void)e;
    return light_vm_set_mode(LIGHT_MODE_OFF);
}

static void on_light_change(void* ctx, const void* value) {
    (void)ctx;
    (void)value;
    refresh_rows();
}

ret_t light_view_init(widget_t* win) {
    uint32_t i = 0;
    return_value_if_fail(win != NULL, RET_BAD_PARAMS);
    for (i = 0; i < 3; i++) {
        s_row_widgets[i] = widget_lookup(win, s_rows[i].name, TRUE);
        if (s_row_widgets[i] != NULL) {
            MVVM_BIND_CLICK(s_row_widgets[i], on_row_clicked, (void*)(intptr_t)s_rows[i].mode);
        }
    }
    s_big = widget_lookup(win, "rp_lt_close", TRUE);
    if (s_big != NULL) MVVM_BIND_CLICK(s_big, on_close_clicked, NULL);

    light_vm_init();   // 先 init 再订阅：首次 init 会重置 emitter
    MVVM_BIND(win, light_vm_get_emitter(), on_light_change);
    refresh_rows();
    return RET_OK;
}

ret_t light_view_deinit(void) {
    uint32_t i = 0;
    for (i = 0; i < 3; i++) s_row_widgets[i] = NULL;
    s_big = NULL;
    return RET_OK;
}
