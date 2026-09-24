// src/view/home_view/dock_view.c — 左 dock 三按钮 + 右列三按钮：
// 选中态用 normal:icon 切 n/p 变体（电话无 p 变体，靠 dock_item 背景高亮），
// 点击转发 ui_state_vm（dock_tab/right_panel/settings_mode），显隐与页切换由 mode_ctrl 完成。
#include "dock_view.h"
#include "awtk.h"
#include "MVVM/viewModel/ui_state_vm.h"
#include "MVVM/core/binding.h"

typedef struct {
    const char* btn;      // 按钮
    const char* icon_n;   // 未选中图标
    const char* icon_p;   // 选中图标(pressed变体紫色)
} dock_item_t;

static const dock_item_t s_dock_items[3] = {
    { "dk_music", "icon_music_n", "icon_music_p" },
    { "dk_radio", "icon_radio_n", "icon_radio_p" },
    { "dk_phone", "icon_phone_n", "icon_phone_p" },   /* 电话无p变体,选中靠高亮背景 */
};

static const dock_item_t s_rc_items[3] = {
    { "rc_ac", "icon_ac_n", "icon_ac_p" },
    { "rc_light", "icon_light_off_n", "icon_light_off_p" },
    { "rc_settings", "icon_settings_n", "icon_settings_p" },
};

static widget_t* s_dock_btns[3] = { NULL, NULL, NULL };
static widget_t* s_rc_btns[3] = { NULL, NULL, NULL };

static void refresh_dock(void) {
    const ui_state_model_t* m = ui_state_vm_get_data();
    int i = 0;
    bool_t on = FALSE;
    if (m == NULL) return;
    for (i = 0; i < 3; i++) {
        if (s_dock_btns[i] == NULL) continue;
        on = ((int)m->dock_tab == i);
        widget_set_style_str(s_dock_btns[i], "normal:bg_image",
                             on ? s_dock_items[i].icon_p : s_dock_items[i].icon_n);
    }
}

static void refresh_right_col(void) {
    const ui_state_model_t* m = ui_state_vm_get_data();
    int i = 0;
    bool_t on = FALSE;
    if (m == NULL) return;
    for (i = 0; i < 3; i++) {
        if (s_rc_btns[i] == NULL) continue;
        on = FALSE;
        /* 设置按钮高亮跟 settings_mode 走；ac/light 高亮跟 right_panel 走且非 car 页 */
        if (i == 0) on = (m->right_panel == UI_RIGHT_AC);
        if (i == 1) on = (m->right_panel == UI_RIGHT_LIGHT);
        if (i == 2) on = m->settings_mode;
        widget_set_style_str(s_rc_btns[i], "normal:bg_image",
                             on ? s_rc_items[i].icon_p : s_rc_items[i].icon_n);
    }
}

static ret_t on_dock_click(void* ctx, event_t* e) {
    int idx = (int)(intptr_t)ctx;
    const ui_state_model_t* m = ui_state_vm_get_data();
    (void)e;
    /* 收音机再点语义：已停收音机页时再点 dk_radio = 开/关展开弹层
     * （触摸与按键确认同走此 EVT_CLICK，开关经 ui_state 由 mode_ctrl 统一显隐/焦点） */
    if (idx == UI_DOCK_RADIO && m != NULL && m->dock_tab == UI_DOCK_RADIO) {
        return ui_state_vm_set_radio_search(!m->radio_search);
    }
    return ui_state_vm_set_dock_tab((ui_dock_tab_e)idx);
}

static ret_t on_rc_click(void* ctx, event_t* e) {
    int idx = (int)(intptr_t)ctx;
    const ui_state_model_t* m = ui_state_vm_get_data();
    (void)e;
    if (idx == 2) {
        /* 设置按钮：点击在开/关之间取反（进/出设置模式） */
        return ui_state_vm_set_settings_mode((m != NULL) ? !m->settings_mode : TRUE);
    }
    if (m == NULL) return RET_OK;
    /* ac/light 开关语义：未在该页切过去，已在该页回车图页（与 dock 收音机再点关弹层同构） */
    if (idx == 0) {
        return ui_state_vm_set_right_panel((m->right_panel == UI_RIGHT_AC) ? UI_RIGHT_CAR : UI_RIGHT_AC);
    }
    return ui_state_vm_set_right_panel((m->right_panel == UI_RIGHT_LIGHT) ? UI_RIGHT_CAR : UI_RIGHT_LIGHT);
}

static void on_ui_change(void* ctx, const void* value) {
    (void)ctx;
    (void)value;
    refresh_dock();
    refresh_right_col();
}

ret_t dock_view_init(widget_t* win) {
    int i = 0;
    return_value_if_fail(win != NULL, RET_BAD_PARAMS);
    for (i = 0; i < 3; i++) {
        s_dock_btns[i] = widget_lookup(win, s_dock_items[i].btn, TRUE);
        if (s_dock_btns[i] != NULL) {
            MVVM_BIND_CLICK(s_dock_btns[i], on_dock_click, (void*)(intptr_t)i);
        }
        s_rc_btns[i] = widget_lookup(win, s_rc_items[i].btn, TRUE);
        if (s_rc_btns[i] != NULL) {
            MVVM_BIND_CLICK(s_rc_btns[i], on_rc_click, (void*)(intptr_t)i);
        }
    }
    /* 顺序强制：先 ui_state_vm_init() 再 MVVM_BIND——首次 init 会重置 emitter，
     * 反过来订阅会被静默清空，之后永远收不到事件 */
    ui_state_vm_init();
    MVVM_BIND(win, ui_state_vm_get_emitter(), on_ui_change);
    refresh_dock();
    refresh_right_col();
    return RET_OK;
}

ret_t dock_view_deinit(void) {
    /* 清按钮指针：订阅已随窗口 EVT_DESTROY 注销，此处防迟到事件访问已销毁控件 */
    int i = 0;
    for (i = 0; i < 3; i++) {
        s_dock_btns[i] = NULL;
        s_rc_btns[i] = NULL;
    }
    return RET_OK;
}
