// src/view/home_view/dock_view.c — 左 dock 三按钮 + 右列三按钮：
// 选中态用 normal:icon 切 n/p 变体（电话无 p 变体，靠 dock_item 背景高亮），
// 点击转发 ui_state_vm（dock_tab/right_panel/settings_mode），显隐与页切换由 mode_ctrl 完成。
#include "dock_view.h"
#include "awtk.h"
#include "MVVM/viewModel/ui_state_vm.h"
#include "MVVM/viewModel/ac_vm.h"
#include "MVVM/viewModel/light_vm.h"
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

/* rc_ac/rc_light 底图随业务模式动态切换（选中态仍用对应 p 变体）。
 * rc_ac 按 ac_model_t.mode 索引（0:关 1:制冷 2:制热 4:除雾 5:通风）；
 * 3:除霜需求未指定专属图标，与其他未定义值一样回落"关"图标 */
typedef struct {
    const char* n;   // 未选中图标
    const char* p;   // 选中图标(pressed变体紫色)
} rc_icon_pair_t;

static const rc_icon_pair_t s_ac_icons[6] = {
    { "icon_fan_off_n",      "icon_fan_off_p" },      /* 0:关 */
    { "icon_ac_n",           "icon_ac_p" },           /* 1:制冷 */
    { "icon_warm_n",         "icon_warm_p" },         /* 2:制热 */
    { NULL, NULL },                                   /* 3:除霜（未指定，回落关） */
    { "icon_demist_front_n", "icon_demist_front_p" }, /* 4:除雾 */
    { "icon_vent_n",         "icon_vent_p" },         /* 5:通风 */
};

static const rc_icon_pair_t s_light_icons[LIGHT_MODE_MAX] = {
    { "icon_light_off_n",      "icon_light_off_p" },      /* OFF */
    { "icon_headlight_auto_n", "icon_headlight_auto_p" }, /* AUTO */
    { "icon_headlight_low_n",  "icon_headlight_low_p" },  /* LOW_BEAM */
    { "icon_parking_light_n",  "icon_parking_light_p" },  /* POSITION */
};

static const rc_icon_pair_t* rc_ac_icon(uint8_t mode) {
    if (mode >= (uint8_t)(sizeof(s_ac_icons) / sizeof(s_ac_icons[0])) ||
        s_ac_icons[mode].n == NULL) {
        return &s_ac_icons[0];   /* 错误状态、除霜模式未定义回落"关"、 */
    }
    return &s_ac_icons[mode];
}

static const rc_icon_pair_t* rc_light_icon(light_mode_e mode) {
    if (mode < LIGHT_MODE_OFF || mode >= LIGHT_MODE_MAX) {
        mode = LIGHT_MODE_OFF;
    }
    return &s_light_icons[mode];
}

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
    const ac_model_t* am = ac_vm_get_data();
    const light_model_t* lm = light_vm_get_data();
    int i = 0;
    bool_t on = FALSE;
    if (m == NULL) return;
    for (i = 0; i < 3; i++) {
        widget_t* btn = s_rc_btns[i];
        const rc_icon_pair_t* ic = NULL;
        if (btn == NULL) continue;
        on = FALSE;
        /* 设置按钮高亮跟 settings_mode 走；ac/light 高亮跟 right_panel 走且非 car 页 */
        if (i == 0) on = (m->right_panel == UI_RIGHT_AC);
        if (i == 1) on = (m->right_panel == UI_RIGHT_LIGHT);
        if (i == 2) on = m->settings_mode;
        /* ac/light 底图随业务模式切换，选中态用对应 p 变体；
         * pressed/focused 同步为当前模式 p 变体（覆盖 XML 内联的固定图标） */
        if (i == 0 && am != NULL) {
            ic = rc_ac_icon(am->mode);
        } else if (i == 1 && lm != NULL) {
            ic = rc_light_icon(lm->mode);
        }
        if (ic != NULL) {
            widget_set_style_str(btn, "normal:bg_image", on ? ic->p : ic->n);
            widget_set_style_str(btn, "pressed:bg_image", ic->p);
            widget_set_style_str(btn, "focused:bg_image", ic->p);
        } else {
            widget_set_style_str(btn, "normal:bg_image",
                                 on ? s_rc_items[i].icon_p : s_rc_items[i].icon_n);
        }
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

static void on_ac_change(void* ctx, const void* value) {
    (void)ctx;
    (void)value;
    refresh_right_col();
}

static void on_light_change(void* ctx, const void* value) {
    (void)ctx;
    (void)value;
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
    /* 顺序强制：先 xxx_vm_init() 再 MVVM_BIND——首次 init 会重置 emitter，
     * 反过来订阅会被静默清空，之后永远收不到事件 */
    ui_state_vm_init();
    /* ac/light VM 先于本视图订阅（本文件比 ac_view/light_view 先 init）；
     * 两处 init 均有 g_is_init 幂等保护，ac_view/light_view 里重复调用安全 */
    ac_vm_init();
    light_vm_init();
    MVVM_BIND(win, ui_state_vm_get_emitter(), on_ui_change);
    MVVM_BIND(win, ac_vm_get_emitter(), on_ac_change);
    MVVM_BIND(win, light_vm_get_emitter(), on_light_change);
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
