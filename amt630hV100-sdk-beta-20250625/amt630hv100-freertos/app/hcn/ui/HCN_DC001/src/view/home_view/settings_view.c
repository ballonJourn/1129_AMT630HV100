// src/view/home_view/settings_view.c — 设置：左菜单 + 7 内容卡
// 逻辑层与新 XML（根节点 settings_view，Task 15 已落地设计稿）配套；
// 控件名 lookup 不到时 init 为安全空操作（s_root == NULL），仅作防御性兜底。
#include "settings_view.h"
#include "awtk.h"
#include "slide_view/slide_view.h"
#include "common.h"
#include "MVVM/viewModel/settings_vm.h"
#include "view/home_view/focus_mgr.h"
#include "MVVM/core/binding.h"

// ------------------------------------------------------------------
// 文件级常量表（C89：全部静态初始化，不用 designated initializer）
// ------------------------------------------------------------------

/* 菜单项控件名，下标即 st_page_e（与 focus_mgr 的 s_settings_menu_names 同序） */
static const char* const s_menu_names[ST_PAGE_MAX] = {
    "st_menu_lang", "st_menu_sound", "st_menu_bt",
    "st_menu_display", "st_menu_system", "st_menu_alarm", "st_menu_bright",
};

/* 内容卡标题 = 字符串资源名（用 locale_info_tr 查词后 set 文本） */
static const char* const s_page_titles[ST_PAGE_MAX] = {
    "st_lang_title", "st_sound_title", "st_bt_title", "st_display_title",
    "st_system_title", "st_alarm_title", "st_bright_title",
};

/* 互斥选项组：高亮 = opt_pill/opt_pill_on 样式切换 */
static const char* const s_lang_opts[] = { "st_lang_zh", "st_lang_en" };
static const char* const s_disp_opts[] = { "st_disp_day", "st_disp_night" };
static const char* const s_alarm_opts[] = { "st_alarm_off", "st_alarm_low", "st_alarm_high" };
static const char* const s_brt_opts[] = { "st_brt_1", "st_brt_2", "st_brt_3" };

/* 卡页首索引 → focus_mgr 卡域链(s_settings_card_names)的下标，链序为：
 * 0 st_lang_zh, 1 st_lang_en, 2 st_volume_slider, 3 st_bt_switch,
 * 4 st_bt_dev1, 5 st_bt_dev2, 6 st_disp_day, 7 st_disp_night,
 * 8 st_alarm_off, 9 st_alarm_low, 10 st_alarm_high,
 * 11 st_brt_1, 12 st_brt_2, 13 st_brt_3。
 * -1 = 系统页只有 label，卡内无可聚焦控件，开卡不进卡域（焦点留在菜单域）。 */
static const int32_t s_card_first[ST_PAGE_MAX] = { 0, 2, 3, 6, -1, 8, 11 };

typedef struct {
    const char* name;
    ret_t (*fn)(void*, event_t*);
} st_click_map_t;

/* 内容卡内各选项点击处理：每个动作一个薄壳，动作一目了然 */
static ret_t on_lang_zh(void* ctx, event_t* e) {
    (void)ctx; (void)e;
    return settings_vm_set_lang(SETTINGS_LANG_ZH);
}
static ret_t on_lang_en(void* ctx, event_t* e) {
    (void)ctx; (void)e;
    return settings_vm_set_lang(SETTINGS_LANG_EN);
}
static ret_t on_bt_toggle(void* ctx, event_t* e) {
    bool_t next = FALSE;
    (void)ctx; (void)e;
    next = settings_vm_get_data()->bluetooth ? FALSE : TRUE;
    return settings_vm_set_bluetooth(next);
}
static ret_t on_disp_day(void* ctx, event_t* e) {
    (void)ctx; (void)e;
    return settings_vm_set_display(SETTINGS_DISPLAY_DAY);
}
static ret_t on_disp_night(void* ctx, event_t* e) {
    (void)ctx; (void)e;
    return settings_vm_set_display(SETTINGS_DISPLAY_NIGHT);
}
static ret_t on_alarm_off(void* ctx, event_t* e) {
    (void)ctx; (void)e;
    return settings_vm_set_alarm(SETTINGS_ALARM_OFF);
}
static ret_t on_alarm_low(void* ctx, event_t* e) {
    (void)ctx; (void)e;
    return settings_vm_set_alarm(SETTINGS_ALARM_LOW);
}
static ret_t on_alarm_high(void* ctx, event_t* e) {
    (void)ctx; (void)e;
    return settings_vm_set_alarm(SETTINGS_ALARM_HIGH);
}
static ret_t on_brt_1(void* ctx, event_t* e) {
    (void)ctx; (void)e;
    return settings_vm_set_brightness(1);
}
static ret_t on_brt_2(void* ctx, event_t* e) {
    (void)ctx; (void)e;
    return settings_vm_set_brightness(2);
}
static ret_t on_brt_3(void* ctx, event_t* e) {
    (void)ctx; (void)e;
    return settings_vm_set_brightness(3);
}

/* 点击映射：init 时按名 lookup 并绑定，XML 未落地时 lookup NULL → 跳过 */
static const st_click_map_t s_clicks[] = {
    { "st_lang_zh",    on_lang_zh    },
    { "st_lang_en",    on_lang_en    },
    { "st_bt_switch",  on_bt_toggle  },
    { "st_disp_day",   on_disp_day   },
    { "st_disp_night", on_disp_night },
    { "st_alarm_off",  on_alarm_off  },
    { "st_alarm_low",  on_alarm_low  },
    { "st_alarm_high", on_alarm_high },
    { "st_brt_1",      on_brt_1      },
    { "st_brt_2",      on_brt_2      },
    { "st_brt_3",      on_brt_3      },
};

// ------------------------------------------------------------------
// 文件级状态
// ------------------------------------------------------------------

static widget_t* s_root = NULL;
static widget_t* s_menu_scroll = NULL;
static widget_t* s_card_title = NULL;
static widget_t* s_card_slider = NULL;
static widget_t* s_menu_items[ST_PAGE_MAX];
static st_page_e s_current_page = ST_PAGE_LANG;

// ------------------------------------------------------------------
// 内部辅助
// ------------------------------------------------------------------

/* 互斥组高亮：on_index 命中项换 on 样式，其余换普通样式。
 * 用 WIDGET_PROP_STYLE 整体换 style 名（主题里两态样式均已定义），lookup NULL 安全 */
static void pill_group(const char* const* names, uint32_t num, uint32_t on_index) {
    uint32_t i = 0;
    for (i = 0; i < num; i++) {
        widget_t* w = widget_lookup(s_root, names[i], TRUE);
        if (w == NULL) continue;
        widget_set_prop_str(w, WIDGET_PROP_STYLE, (i == on_index) ? "opt_pill_on" : "opt_pill");
    }
}

/* 全量刷一遍设置域：由 init 快照和 settings emitter 事件驱动。
 * 主题里本 SDK 无 tr() 宏，用 locale_info_tr(locale_info(), key)（与 update_view 一致） */
static void refresh_all(void) {
    const settings_model_t* m = NULL;
    widget_t* w = NULL;
    uint32_t brt_on = 1;
    const char* bt_state = NULL;

    if (s_root == NULL) return;
    m = settings_vm_get_data();

    /* 语言高亮：LANG_ZH=0/LANG_EN=1，枚举值即组内下标 */
    pill_group(s_lang_opts, (uint32_t)(sizeof(s_lang_opts) / sizeof(s_lang_opts[0])),
               (uint32_t)m->lang);
    /* 显示高亮：本 UI 只提供日/夜两项，NIGHT 落第 1 项，DAY/AUTO 兜底落第 0 项 */
    pill_group(s_disp_opts, (uint32_t)(sizeof(s_disp_opts) / sizeof(s_disp_opts[0])),
               (m->display == SETTINGS_DISPLAY_NIGHT) ? 1u : 0u);
    /* 报警高亮：OFF/LOW/HIGH 枚举值即组内下标（set 时已校验 0-2） */
    pill_group(s_alarm_opts, (uint32_t)(sizeof(s_alarm_opts) / sizeof(s_alarm_opts[0])),
               (uint32_t)m->alarm);
    /* 亮度高亮：三档 pill 对应 1/2/3，越界值收敛（<1→1 档，>3→3 档） */
    if (m->brightness >= 3) {
        brt_on = 2;
    } else if (m->brightness <= 1) {
        brt_on = 0;
    } else {
        brt_on = 1;
    }
    pill_group(s_brt_opts, (uint32_t)(sizeof(s_brt_opts) / sizeof(s_brt_opts[0])), brt_on);

    /* 蓝牙开关图标（normal+pressed 一起切：本 SDK pressed 态不继承 normal 的内联 icon，
     * 只切 normal 时按下瞬间会闪主题默认图，教训同 radio_view.c 播放键） */
    w = widget_lookup(s_root, "st_bt_switch", TRUE);
    if (w != NULL) {
        widget_set_style_str(w, "normal:icon", m->bluetooth ? "icon_switch_on" : "icon_switch_off");
        widget_set_style_str(w, "pressed:icon", m->bluetooth ? "icon_switch_on" : "icon_switch_off");
    }

    /* 音量滑块：widget_set_prop_int(WIDGET_PROP_VALUE) 走 slider_set_value，
     * 值变化会派发 EVT_VALUE_CHANGED → on_volume_changed 里与 model 比值后再回写，
     * 相同值不写，编程设值不会形成回环 */
    w = widget_lookup(s_root, "st_volume_slider", TRUE);
    if (w != NULL) {
        widget_set_prop_int(w, WIDGET_PROP_VALUE, (int32_t)m->volume);
    }

    /* 蓝牙设备列表：模拟数据阶段写死设备名；dev1 状态跟随开关，dev2 恒未连接 */
    w = widget_lookup(s_root, "st_bt_dev1_name", TRUE);
    if (w != NULL) widget_set_text_utf8(w, "iphone15");
    w = widget_lookup(s_root, "st_bt_dev2_name", TRUE);
    if (w != NULL) widget_set_text_utf8(w, "iphone16");

    bt_state = locale_info_tr(locale_info(),
                              m->bluetooth ? "st_connected" : "st_disconnected");
    w = widget_lookup(s_root, "st_bt_dev1_state", TRUE);
    if (w != NULL) widget_set_text_utf8(w, bt_state);
    w = widget_lookup(s_root, "st_bt_dev2_state", TRUE);
    if (w != NULL) widget_set_text_utf8(w, locale_info_tr(locale_info(), "st_disconnected"));
}

static void on_settings_change(void* ctx, const void* value) {
    (void)ctx;
    (void)value;
    refresh_all();
}

/* 菜单项点击：ctx = 页序号 */
static ret_t on_menu_item(void* ctx, event_t* e) {
    (void)e;
    return settings_view_open_page((st_page_e)(intptr_t)ctx);
}

/* 音量滑块 EVT_VALUE_CHANGED（不是点击）：拖动松手/键盘/编程设值后触发。
 * 仅当与 model 当前值不同才回写——refresh_all 编程设值同样走 slider_set_value
 * 触发本回调，比值相等直接忽略，避免"设值→事件→再设值"回环 */
static ret_t on_volume_changed(void* ctx, event_t* e) {
    widget_t* slider = (widget_t*)ctx;
    uint8_t v = 0;
    (void)e;
    if (slider == NULL) return RET_OK;
    /* 本 SDK widget_get_value 返回 float_t，取整后回写（model 内部再钳制 0-100） */
    v = (uint8_t)tk_roundi(widget_get_value(slider));
    if (v != settings_vm_get_data()->volume) {
        settings_vm_set_volume(v);
    }
    return RET_OK;
}

// ------------------------------------------------------------------
// 对外接口
// ------------------------------------------------------------------

ret_t settings_view_init(widget_t* win) {
    uint32_t i = 0;
    uint32_t n = 0;
    widget_t* slider = NULL;

    return_value_if_fail(win != NULL, RET_BAD_PARAMS);

    /* 重复 init 兜底：先把状态清干净再继续。
     * 订阅(MVVM_BIND/EVT_VALUE_CHANGED)不在此退订——同一窗口重复 init 会双订阅，
     * 但两个 handler 均幂等且订阅随窗口 EVT_DESTROY 释放，与 radio_view 惯例一致 */
    settings_view_deinit();

    s_root = widget_lookup(win, "settings_view", TRUE);
    if (s_root == NULL) {
        /* 防御性兜底（新 XML 已落地，正常构建查得到）：缺控件时设置域整体空操作，
         * 聚焦/模式控制不受影响 */
        return RET_OK;
    }

    s_menu_scroll = widget_lookup(s_root, "st_menu_scroll", TRUE);
    s_card_title  = widget_lookup(s_root, "st_card_title", TRUE);
    s_card_slider = widget_lookup(s_root, "st_card_slider", TRUE);
    slide_view_disable_drag(s_card_slider);   // 设置卡只能经菜单逻辑下钻切换

    for (i = 0; i < (uint32_t)ST_PAGE_MAX; i++) {
        s_menu_items[i] = widget_lookup(s_root, s_menu_names[i], TRUE);
        MVVM_BIND_CLICK(s_menu_items[i], on_menu_item, (void*)(intptr_t)i);
    }

    n = (uint32_t)(sizeof(s_clicks) / sizeof(s_clicks[0]));
    for (i = 0; i < n; i++) {
        widget_t* w = widget_lookup(s_root, s_clicks[i].name, TRUE);
        MVVM_BIND_CLICK(w, s_clicks[i].fn, NULL);
    }

    /* 先 init 再订阅：首次 init 会重置 emitter，顺序反了订阅被静默清空 */
    settings_vm_init();
    MVVM_BIND(win, settings_vm_get_emitter(), on_settings_change);

    slider = widget_lookup(s_root, "st_volume_slider", TRUE);
    if (slider != NULL) {
        widget_on(slider, EVT_VALUE_CHANGED, on_volume_changed, slider);
    }

    refresh_all();
    overlay_set_active(s_root, FALSE);   // 隐藏+解除拦截：否则吞掉覆盖区（含 rp_slider）触摸
    return RET_OK;
}

ret_t settings_view_show_menu(void) {
    uint32_t i = 0;
    if (s_root == NULL) return RET_FAIL;

    overlay_set_active(s_root, TRUE);
    if (s_card_slider != NULL) {
        slide_view_set_active_ex(s_card_slider, 0, FALSE);   // 归位菜单页：直接切换不出动画
    }
    /* 菜单项高亮跟随上次停留页 */
    for (i = 0; i < (uint32_t)ST_PAGE_MAX; i++) {
        if (s_menu_items[i] == NULL) continue;
        widget_set_prop_str(s_menu_items[i], WIDGET_PROP_STYLE,
                            (i == (uint32_t)s_current_page) ? "st_menu_item_on" : "st_menu_item");
    }
    return focus_mgr_enter_scope(FOCUS_SCOPE_SETTINGS_MENU);
}

ret_t settings_view_open_page(st_page_e page) {
    const char* title = NULL;
    if (s_root == NULL || (int32_t)page < 0 || page >= ST_PAGE_MAX) {
        return RET_BAD_PARAMS;
    }
    s_current_page = page;

    if (s_card_title != NULL) {
        title = locale_info_tr(locale_info(), s_page_titles[page]);
        widget_set_text_utf8(s_card_title, title);
    }
    if (s_card_slider != NULL) {
        slide_view_set_active_ex(s_card_slider, (uint32_t)page, FALSE);   // 直接切换不出动画
    }
    /* 系统页无卡内控件：不进卡域，焦点留在菜单域 */
    if (s_card_first[page] < 0) {
        return RET_OK;
    }
    /* enter_scope_at：从页首索引环形找第一个可聚焦项（slide_view 非活动页控件
     * 会被"链式有效可见"检查跳过），无可聚焦项返回 RET_FAIL 不进入 */
    return focus_mgr_enter_scope_at(FOCUS_SCOPE_SETTINGS_CARD, s_card_first[page]);
}

ret_t settings_view_hide(void) {
    if (s_root == NULL) return RET_FAIL;
    overlay_set_active(s_root, FALSE);   // 隐藏+解除拦截
    /* 不动焦点：退出设置模式的弹出由 mode_ctrl/按键桥统一负责 */
    return RET_OK;
}

/* 系统页 SN/版本文本刷新：沿用旧 set_view/device.c 的 refresh_sn/ver/mcu 逻辑
 * （入参判空 + 控件查不到即空操作），控件名换成新 XML 的 st_sys_*；
 * 不在 init 时缓存控件指针——s_root 销毁后迟到调用靠判空兜底 */
static ret_t settings_view_refresh_sys_text(const char* name, const char* text) {
    widget_t* w = NULL;
    if (s_root == NULL || text == NULL) return RET_OK;
    w = widget_lookup(s_root, name, TRUE);
    if (w == NULL) return RET_OK;
    return widget_set_text_utf8(w, text);
}

ret_t settings_view_refresh_sn(const char* sn) {
    return settings_view_refresh_sys_text("st_sys_sn", sn);
}

ret_t settings_view_refresh_ver(const char* ver) {
    return settings_view_refresh_sys_text("st_sys_ver", ver);
}

ret_t settings_view_refresh_mcu(const char* mcu) {
    return settings_view_refresh_sys_text("st_sys_mcu", mcu);
}

ret_t settings_view_deinit(void) {
    uint32_t i = 0;
    s_root = NULL;
    s_menu_scroll = NULL;
    s_card_title = NULL;
    s_card_slider = NULL;
    for (i = 0; i < (uint32_t)ST_PAGE_MAX; i++) s_menu_items[i] = NULL;
    s_current_page = ST_PAGE_LANG;
    return RET_OK;
}
