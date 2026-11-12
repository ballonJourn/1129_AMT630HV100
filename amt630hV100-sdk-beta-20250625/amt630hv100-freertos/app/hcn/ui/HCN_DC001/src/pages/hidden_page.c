// src/pages/hidden_page.c — 隐藏功能页（全屏，无顶栏）

#include "awtk.h"
#include "../common/navigator.h"
#include "view/home_view/common.h"
#include "slide_view/slide_view.h"
#include  "mw_init/hcn_mw_common.h"
#include "proxy/vehicle_data.h"
/* 功能解锁密码（按钮点击设计图示值） */
#define PASSWORD "888888"

/* 输入缓冲上限 10 字符 */
#define HIDDEN_INPUT_MAX 10

static char s_input[HIDDEN_INPUT_MAX + 1];
static uint32_t s_input_len = 0;

/* 车速可选档位（km/h）与当前选中下标：固定四项列表*/
static const uint8_t s_speeds[4] = {20, 25, 40, 45};
static const char* const s_speed_names[4] = {
    "hd_speed_20", "hd_speed_25", "hd_speed_40", "hd_speed_45",
};
static int32_t s_cur_speed = 0;

static widget_t* s_body = NULL;       /* hd_body slide_view */
static widget_t* s_pwd_show = NULL;   /* hd_pwd_show 输入显示框 */
static widget_t* s_tip = NULL;        /* hd_tip 密码错误/过长提示 */
static uint32_t  s_tip_timer = 0;     /* 提示消失定时器 */
static widget_t* s_speed_btns[4] = {0}; /* hd_speed_20/25/40/45 */

/* ---------------- 密码页 ---------------- */

static void input_refresh(void) {
    if (s_pwd_show != NULL) {
        widget_set_text_utf8(s_pwd_show, s_input);
    }
}

static void input_append(const char* ch) {
    if (s_input_len >= HIDDEN_INPUT_MAX) return; /* 达到上限，继续点击忽略 */
    s_input[s_input_len++] = ch[0];
    s_input[s_input_len] = '\0';
    input_refresh();
}

static ret_t on_digit(void* ctx, event_t* e) {
    (void)e;
    input_append((const char*)ctx);
    return RET_OK;
}

static ret_t on_del(void* ctx, event_t* e) {
    (void)ctx;
    (void)e;
    if (s_input_len > 0) {
        s_input[--s_input_len] = '\0';
        input_refresh();
    }
    return RET_OK;
}

static ret_t on_clear(void* ctx, event_t* e) {
    (void)ctx;
    (void)e;
    s_input_len = 0;
    s_input[0] = '\0';
    input_refresh();
    return RET_OK;
}

/* # / * 键：作为输入字符参与比对（密码本身仍为纯数字时，输入含星号井号必不匹配） */
static ret_t on_symbol(void* ctx, event_t* e) {
    input_append((const char*)ctx);
    return RET_OK;
}

static ret_t on_tip_hide(const timer_info_t* info) {
    (void)info;
    if (s_tip != NULL) {
        widget_set_visible(s_tip, FALSE, FALSE);
    }
    s_tip_timer = 0;
    return RET_REMOVE;
}

static void tip_show(const char* tr_key) {
    if (s_tip == NULL) return;
    widget_set_tr_text(s_tip, tr_key);
    widget_set_visible(s_tip, TRUE, FALSE);
    if (s_tip_timer != 0) {
        timer_remove(s_tip_timer);
    }
    s_tip_timer = timer_add(on_tip_hide, NULL, 1500);
}

static void tip_hide(void) {
    if (s_tip_timer != 0) {
        timer_remove(s_tip_timer);
        s_tip_timer = 0;
    }
    if (s_tip != NULL) {
        widget_set_visible(s_tip, FALSE, FALSE);
    }
}

static void input_clear(void) {
    s_input_len = 0;
    s_input[0] = '\0';
    input_refresh();
}

static ret_t on_confirm(void* ctx, event_t* e) {
    (void)ctx;
    (void)e;
    if (tk_str_eq(s_input, PASSWORD)) {
        /* 匹配成功：切车速设置页并复位输入 */
        tip_hide();
        input_clear();
        slide_view_set_active_ex(s_body, 1, FALSE);
    } else if (s_input_len > tk_strlen(PASSWORD)) {
        /* 超过密码长度：提示过长（输入含 #/* 等字符也算长度） */
        tip_show("hd_pwd_toolong");
        input_clear();
    } else {
        /* 不匹配：提示错误并清空重新输入 */
        tip_show("hd_pwd_wrong");
        input_clear();
    }
    return RET_OK;
}

/* ---------------- 车速设置页 ---------------- */

/* 预留接口：车速档位下发（TODO 对接外发/存储） */
static ret_t hidden_page_apply_speed(uint8_t speed) {
    log_debug("hidden_page: apply speed %u km/h (TODO)\n", (unsigned)speed);

    navigator_request_close(HIDDEN_PAGE);
    return RET_OK;
}

/* 档位刷新：顶部胶囊=当前值，固定四项列表当前项高亮（列表不重排） */
static void speed_refresh(void) {
    char buf[16];
    int32_t i = 0;
    for (i = 0; i < 4; i++) {
        if (s_speed_btns[i] != NULL) {
            widget_set_prop_str(s_speed_btns[i], WIDGET_PROP_STYLE,
                                (i == s_cur_speed) ? "opt_pill_on" : "opt_pill");
        }
    }
}

extern void can_tx_set_eco_mode(uint8_t val);
#if ON_PC_CACLE
void can_tx_set_eco_mode(uint8_t val){(void)val ; return ;}
#endif

/* 点击固定列表项：切选中高亮并走预留接口（列表顺序不变） */
static ret_t on_speed_pick(void* ctx, event_t* e) {
    (void)e;
    s_cur_speed = (int32_t)(intptr_t)ctx;
    speed_refresh();
    hidden_page_apply_speed(s_speeds[s_cur_speed]);

    //0=Inactive 1=20km/h 2=25km/h 3=50km/h
    if (s_cur_speed == 0) {
        can_tx_set_eco_mode(1) ;
    }else if(s_cur_speed == 1){
        can_tx_set_eco_mode(2) ;
    }else if(s_cur_speed == 3){
        can_tx_set_eco_mode(3) ;
    }

    return RET_OK;
}

static ret_t on_soc_btn_click(void* ctx, event_t* e) {
  pointer_event_t* evt = pointer_event_cast(e);
  // TODO: 在此添加控件事件处理程序代码
#if !ON_PC_CACLE
    if (hcn_usb_mode_get() != HCN_USB_MODE_UDISK) {
        hcn_usb_mode_set(HCN_USB_MODE_UDISK);
    }
#endif
    printf("on_soc_btn_click\n");
  return RET_OK;
}

static ret_t on_mcu_btn_click(void* ctx, event_t* e) {
  pointer_event_t* evt = pointer_event_cast(e);
  // TODO: 在此添加控件事件处理程序代码
#if !ON_PC_CACLE
    if (hcn_usb_mode_get() != HCN_USB_MODE_UDISK) {
        hcn_usb_mode_set(HCN_USB_MODE_UDISK);
    }
#endif
    printf("on_mcu_btn_click\n");
  return RET_OK;
}

static ret_t on_back(void* ctx, event_t* e) {
    (void)ctx;
    (void)e;
    return navigator_request_close(HIDDEN_PAGE);
}

static ret_t on_hidden_page_window_close(void* ctx, event_t* e) {
  // TODO: 在此添加控件事件处理程序代码
    printf("on_hidden_page_window_close\n");
    /* 提示定时器随窗口销毁 */
    if (s_tip_timer != 0) {
        timer_remove(s_tip_timer);
        s_tip_timer = 0;
    }
    s_tip = NULL;
#if !ON_PC_CACLE
    hcn_usb_mode_set(HCN_USB_MODE_CHARGE_ONLY);
#endif
  return RET_OK;
}

/* ---------------- 窗口初始化（navigator 自动调用） ---------------- */

static ret_t visit_init_child(void* ctx, const void* iter) {
    (void)ctx;
    widget_t* widget = WIDGET(iter);
    const char* name = widget->name;

    if (name != NULL && *name != '\0') {
        if (tk_str_eq(name, "hd_pwd_show")) {
            s_pwd_show = widget;
        } else if (tk_str_eq(name, "hd_tip")) {
            s_tip = widget;
        } else if (tk_str_eq(name, "hd_back")) {
            widget_on(widget, EVT_CLICK, on_back, ctx);
        } else if (tk_str_eq(name, "hd_body")) {
            s_body = widget;
        } else if (tk_str_eq(name, "hd_speed_20")) {
            s_speed_btns[0] = widget;
        } else if (tk_str_eq(name, "hd_speed_25")) {
            s_speed_btns[1] = widget;
        } else if (tk_str_eq(name, "hd_speed_40")) {
            s_speed_btns[2] = widget;
        } else if (tk_str_eq(name, "hd_speed_45")) {
            s_speed_btns[3] = widget;
        } else if (tk_str_eq(name, "soc_btn")) {
            /* visit_init_child 的 ctx 即 win（widget_foreach(win, visit_init_child, win)） */
            widget_on(widget, EVT_CLICK, on_soc_btn_click, ctx);
        } else if (tk_str_eq(name, "mcu_btn")) {
            widget_on(widget, EVT_CLICK, on_mcu_btn_click, ctx);
        } else if (tk_str_eq(name, "hidden_page")) {
            widget_on(widget, EVT_WINDOW_CLOSE, on_hidden_page_window_close, ctx);
    }
    }

    return RET_OK;
}

ret_t hidden_page_init(widget_t* win, void* ctx) {
    static const char* digits[] = {
        "1", "2", "3", "4", "5", "6", "7", "8", "9", "0",
    };
    char name[32];
    uint32_t i = 0;
    return_value_if_fail(win != NULL, RET_BAD_PARAMS);

    s_input_len = 0;
    s_input[0] = '\0';
    s_cur_speed = 0;

    widget_foreach(win, visit_init_child, win);
    tip_hide();   /* 每次打开隐藏残留提示 */


    /* 数字键 1-9/0 统一回调，ctx=键面字符 */
    for (i = 0; i < 10; i++) {
        widget_t* w = NULL;
        tk_snprintf(name, sizeof(name), "hd_key_%c", (i == 9) ? '0' : (char)('1' + i));
        w = widget_lookup(win, name, TRUE);
        if (w != NULL) {
            widget_on(w, EVT_CLICK, on_digit, (void*)digits[i]);
        }
    }
    tk_snprintf(name, sizeof(name), "hd_key_hash");
    widget_on(widget_lookup(win, name, TRUE), EVT_CLICK, on_symbol, (void*)"#");
    tk_snprintf(name, sizeof(name), "hd_key_star");
    widget_on(widget_lookup(win, name, TRUE), EVT_CLICK, on_symbol, (void*)"*");
    widget_on(widget_lookup(win, "hd_key_del", TRUE), EVT_CLICK, on_del, NULL);
    widget_on(widget_lookup(win, "hd_key_clr", TRUE), EVT_CLICK, on_clear, NULL);
    widget_on(widget_lookup(win, "hd_key_ok", TRUE), EVT_CLICK, on_confirm, NULL);
    /* 固定四项列表：点击只切选中（ctx=档位下标），列表不重排 */
    for (i = 0; i < 4; i++) {
        widget_t* w = widget_lookup(win, s_speed_names[i], TRUE);
        if (w != NULL) {
            widget_on(w, EVT_CLICK, on_speed_pick, (void*)(intptr_t)i);
        }
    }

    /* 每次打开归位密码页（s_body 查到后切回），显示框清空 */
    input_refresh();
    if (s_body != NULL) {
        slide_view_set_active_ex(s_body, 0, FALSE);
    }
    speed_refresh();
    return RET_OK;
}
