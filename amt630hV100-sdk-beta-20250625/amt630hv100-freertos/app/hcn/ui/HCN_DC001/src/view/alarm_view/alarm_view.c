// src/view/alarm_view/alarm_view.c — 报警弹窗控制器：订阅 alarm_model，开/关/切换全局非模态弹窗
// 集成约束：MVVM_BIND 只锚 home_page 控件，绝不绑 alarm_popup 窗口内控件
// （emitter 迭代中退订非当前节点有 UAF 风险）。
#include "alarm_view.h"
#include "awtk.h"
#include "MVVM/core/binding.h"
#include "MVVM/model/alarm_model.h"
#include "view/home_view/lamp_flash.h"
#include "view/home_view/common.h"   /* HOME_PAGE 窗口名常量 */

static widget_t* s_popup   = NULL;   /* 已开弹窗；窗口销毁(EVT_DESTROY)自清 */
static widget_t* s_card    = NULL;
static widget_t* s_text    = NULL;
static bool_t    s_flash_on_text = FALSE;   /* 紧急文字是否已登记闪烁 */
static bool_t    s_inited  = FALSE;
static uint32_t  s_sync_timer = TK_INVALID_ID;  /* 前台门禁同步轮询 */

#define ALARM_SYNC_POLL_MS 300

#define ALA_CARD_BORDER_NORMAL "#9E9E9E"
#define ALA_CARD_BORDER_ALARM  "#E53935"
#define ALA_TEXT_NORMAL        "#222222"
#define ALA_TEXT_ALARM         "#E53935"

static void apply_style(alarm_kind_e kind) {
    if (s_card == NULL || s_text == NULL) return;
    if (kind == ALA_EMERGENCY) {
        widget_set_style_str(s_card, "normal:border_color", ALA_CARD_BORDER_ALARM);
        widget_set_style_str(s_text, "normal:text_color", ALA_TEXT_ALARM);
    } else {
        widget_set_style_str(s_card, "normal:border_color", ALA_CARD_BORDER_NORMAL);
        widget_set_style_str(s_text, "normal:text_color", ALA_TEXT_NORMAL);
    }
}

/* 弹窗被外部关闭（主题切换强关等）时自清指针。
 * AWTK widget_destroy_sync 先对窗口自身派发 EVT_DESTROY、后销毁子控件，
 * 故此处 s_text 内存仍有效：若紧急闪烁仍登记则立即 unregister，
 * 消除 lamp_flash 数组悬垂项，不必等"下一次 unregister 或页面销毁链"兜底 */
static ret_t on_popup_destroy(void* ctx, event_t* e) {
    (void)ctx;
    if ((widget_t*)e->target != s_popup) return RET_OK;   /* 旧窗迟到的销毁事件不误清新弹窗 */
    if (s_flash_on_text && s_text != NULL) {
        lamp_flash_unregister(s_text);
    }
    s_flash_on_text = FALSE;
    s_popup = NULL;
    s_card = NULL;
    s_text = NULL;
    return RET_OK;
}

static void popup_close(void) {
    alarm_model_set_paused(TRUE);   /* 弹窗不在展示：计时冻结（回 home 实际展示后恢复走表） */
    if (s_flash_on_text) {
        lamp_flash_unregister(s_text);     /* 内部恢复常显；必须在窗口关闭前执行 */
        s_flash_on_text = FALSE;
    }
    if (s_popup != NULL) {
        widget_t* w = s_popup;
        s_popup = NULL;
        s_card = NULL;
        s_text = NULL;
        if (window_close(w) != RET_OK) {
            window_close_force(w);   /* 尚未 open 完成时的兜底（EVT_DESTROY 仍触发自清） */
        }
    }
}

/* 报警弹窗只在 home 前台时显示：其它页面（倒车/隐藏页/设备页等 normal 窗）
 * 打开时 wm 只画最顶 normal 窗+其上 overlay，预存的弹窗会被"活埋"在主窗
 * 之下（z 序在其后）反而不可见且不可控——不如主动收起，回 home 时经
 * TO_FOREGROUND 重同步再开。 */
static bool_t alarm_top_is_home(void) {
    widget_t* top = window_manager_get_top_main_window(window_manager());
    return (top != NULL && tk_str_eq(top->name, HOME_PAGE));
}

/* 无条件应用显示态（调用方已确保时机正确）：d=NULL 或弹窗未开时安全 */
static void show_display(const alarm_desc_t* d) {
    if (!s_inited) return;
    if (d == NULL) {
        popup_close();
        return;
    }
    if (s_popup == NULL) {
        s_popup = window_open("alarm_popup");
        return_if_fail(s_popup != NULL);   
        s_card = widget_lookup(s_popup, "ala_card", TRUE);
        s_text = widget_lookup(s_popup, "ala_text", TRUE);
        widget_on(s_popup, EVT_DESTROY, on_popup_destroy, NULL);
    }
    if (s_text != NULL) {
        widget_set_tr_text(s_text, (char*)d->tr_key);   /* 语言切换由 AWTK 自动重译 */
    }
    apply_style(d->kind);
    if (d->kind == ALA_EMERGENCY && !s_flash_on_text && s_text != NULL) {
        lamp_flash_register(s_text);      /* 紧急文字 500ms 闪烁 */
        s_flash_on_text = TRUE;
    } else if (d->kind != ALA_EMERGENCY && s_flash_on_text) {
        lamp_flash_unregister(s_text);
        s_flash_on_text = FALSE;
    }
    alarm_model_set_paused(FALSE);   /* 实际展示中：duration 计时走表 */
}

/* 事件入口（alarm emit / init 防御查询 / 同步轮询）：带前台门禁——报警只在 home 前台显示 */
static void apply_display(const alarm_desc_t* d) {
    if (!s_inited) return;
    if (d == NULL || !alarm_top_is_home()) {
        popup_close();
        return;
    }
    show_display(d);
}

/* 载荷 = const alarm_desc_t*（NULL=无报警），由 alarm_model emit 提供 */
static void on_alarm_changed(void* ctx, const void* value) {
    (void)ctx;
    apply_display((const alarm_desc_t*)value);
}

/* TO_FOREGROUND 依赖已放弃：实测常驻 overlay（top_bar restack）会干扰 wm 关闭
 * 动画完成时的派发区间，home 收不到 TO_FOREGROUND——恢复显示交给同步轮询。 */
static ret_t on_sync_poll(const timer_info_t* info) {
    (void)info;
    apply_display(alarm_model_get_display());   /* 幂等：开/关/维持皆是安全空转 */
    return RET_REPEAT;
}

static ret_t on_home_background(void* ctx, event_t* e) {
    (void)ctx; (void)e;
    popup_close();   /* home 被其它 normal 窗覆盖（进倒车等）：立即收起（轮询兜底） */
    return RET_OK;
}

ret_t alarm_view_init(widget_t* win) {
    return_value_if_fail(win != NULL, RET_BAD_PARAMS);
    if (s_inited) return RET_OK;
    s_inited = TRUE;
    MVVM_BIND(win, alarm_model_get_emitter(), on_alarm_changed);
    widget_on(win, EVT_WINDOW_TO_BACKGROUND, on_home_background, NULL);
    /* 前台门禁同步轮询：回 home 恢复显示 / 离 home 收起（TO_FOREGROUND 不可靠，见上） */
    s_sync_timer = timer_add(on_sync_poll, NULL, ALARM_SYNC_POLL_MS);
    /* 防御性初始态查询：emit 仅在变化时触发，init 时已有活跃报警则补开窗 */
    apply_display(alarm_model_get_display());
    return RET_OK;
}

ret_t alarm_view_deinit(void) {
    if (!s_inited) return RET_OK;
    if (s_sync_timer != TK_INVALID_ID) {
        timer_remove(s_sync_timer);
        s_sync_timer = TK_INVALID_ID;
    }
    popup_close();
    s_inited = FALSE;
    return RET_OK;
}
