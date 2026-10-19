// src/view/alarm_view/alarm_view.c — 报警弹窗控制器：订阅 alarm_model，开/关/切换全局非模态弹窗
// 集成约束：MVVM_BIND 只锚 home_page 控件，绝不绑 alarm_popup 窗口内控件
// （emitter 迭代中退订非当前节点有 UAF 风险）。
#include "alarm_view.h"
#include "awtk.h"
#include "MVVM/core/binding.h"
#include "MVVM/model/alarm_model.h"
#include "view/home_view/lamp_flash.h"

static widget_t* s_popup   = NULL;   /* 已开弹窗；窗口销毁(EVT_DESTROY)自清 */
static widget_t* s_card    = NULL;
static widget_t* s_text    = NULL;
static bool_t    s_flash_on_text = FALSE;   /* 紧急文字是否已登记闪烁 */
static bool_t    s_inited  = FALSE;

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

static void apply_display(const alarm_desc_t* d) {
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
}

/* 载荷 = const alarm_desc_t*（NULL=无报警），由 alarm_model emit 提供 */
static void on_alarm_changed(void* ctx, const void* value) {
    (void)ctx;
    apply_display((const alarm_desc_t*)value);
}

static ret_t on_home_foreground(void* ctx, event_t* e) {
    (void)ctx; (void)e;
    apply_display(alarm_model_get_display());   /* 外部强关弹窗后回前台重新同步 */
    return RET_OK;
}

ret_t alarm_view_init(widget_t* win) {
    return_value_if_fail(win != NULL, RET_BAD_PARAMS);
    if (s_inited) return RET_OK;
    s_inited = TRUE;
    MVVM_BIND(win, alarm_model_get_emitter(), on_alarm_changed);
    widget_on(win, EVT_WINDOW_TO_FOREGROUND, on_home_foreground, NULL);  /* 随控件销毁自动清理 */
    /* 防御性初始态查询：emit 仅在变化时触发，init 时已有活跃报警则补开窗 */
    apply_display(alarm_model_get_display());
    return RET_OK;
}

ret_t alarm_view_deinit(void) {
    if (!s_inited) return RET_OK;
    popup_close();
    s_inited = FALSE;
    return RET_OK;
}
