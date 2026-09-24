// src/view/home_view/phone_view.c — 左面板电话页三态（来电/通话中/空闲）
// 数据源 proxy/bluetooth_data.h：vehicle_buluetooth_is_connected() /
// vehicle_buluetooth_is_calling()（当前固件侧恒 false，见 hcn_bt_is_Call）/
// vehicle_get_calling_data()（bt_call_t：btHfpState + btCallNumber1/btCallPerson1）。
// 模拟阶段：接听/挂断按钮仅切换显示（s_manual_active 覆盖标记），不驱动真实通话。
#include "phone_view.h"
#include "awtk.h"
#include "common.h"
#include "proxy/bluetooth_data.h"
#include "MVVM/core/binding.h"

#define PHONE_FAKE_NUMBER "137 9611 2548"   // 模拟号码：真实来电号码接入前的回退显示

static widget_t* s_incoming = NULL;   // lp_phone_incoming 来电容器
static widget_t* s_calling = NULL;    // lp_phone_calling  通话中容器
static widget_t* s_idle = NULL;       // lp_phone_idle     空闲容器
static widget_t* s_num = NULL;        // lp_phone_num      来电号码
static widget_t* s_call_num = NULL;   // lp_phone_call_num 通话中号码
static bool_t s_manual_active = FALSE; // 接听后的模拟通话态覆盖标记

/* 取显示号码：真实数据 btCallNumber1 优先，空则回退模拟号 */
static const char* phone_display_number(void) {
    const bt_call_t* call = vehicle_get_calling_data();
    if (call != NULL && call->btCallNumber1[0] != '\0') {
        return call->btCallNumber1;
    }
    return PHONE_FAKE_NUMBER;
}

/* 三态显隐互斥应用（overlay_set_active：隐藏同时解除拦截——三态页互相全幅叠放，
 * 本 SDK find_target 不查 visible，被隐藏态不解除拦截会吞掉显示态按钮的触摸） */
static void apply_phone_state(bool_t show_incoming, bool_t show_calling) {
    overlay_set_active(s_incoming, show_incoming);
    overlay_set_active(s_calling, show_calling);
    overlay_set_active(s_idle, !show_incoming && !show_calling);
    if (show_incoming && s_num != NULL) {
        widget_set_text_utf8(s_num, phone_display_number());
    }
    if (show_calling && s_call_num != NULL) {
        widget_set_text_utf8(s_call_num, phone_display_number());
    }
}

static ret_t on_accept(void* ctx, event_t* e) {
    (void)ctx;
    (void)e;
    /* 接听动作：模拟阶段仅切换到通话态显示 */
    s_manual_active = TRUE;
    apply_phone_state(FALSE, TRUE);
    return RET_OK;
}

static ret_t on_end(void* ctx, event_t* e) {
    (void)ctx;
    (void)e;
    /* 挂断动作：模拟阶段仅回到空闲态显示 */
    s_manual_active = FALSE;
    apply_phone_state(FALSE, FALSE);
    return RET_OK;
}

static ret_t on_timer(const timer_info_t* timer) {
    bool_t connected = vehicle_buluetooth_is_connected();
    bool_t calling = FALSE;
    bool_t active = FALSE;
    const bt_call_t* call = NULL;

    (void)timer;

    call = vehicle_get_calling_data();
    calling = connected && vehicle_buluetooth_is_calling();
    /* 通话中判定：手动覆盖标记（模拟接听）或真实 hfp 处于通话中 */
    active = connected && (s_manual_active ||
                           (call != NULL && call->btHfpState == ACTIVE_CALL));

    if (!calling && !active) {
        /* 无来电且非通话：清手动覆盖（真实挂断后回落空闲），回空闲态 */
        s_manual_active = FALSE;
    }
    apply_phone_state(calling && !active, active);
    return RET_REPEAT;
}

ret_t phone_view_init(widget_t* win) {
    widget_t* accept = NULL;
    widget_t* end = NULL;
    return_value_if_fail(win != NULL, RET_BAD_PARAMS);

    s_incoming = widget_lookup(win, "lp_phone_incoming", TRUE);
    s_calling = widget_lookup(win, "lp_phone_calling", TRUE);
    s_idle = widget_lookup(win, "lp_phone_idle", TRUE);
    s_num = widget_lookup(win, "lp_phone_num", TRUE);
    s_call_num = widget_lookup(win, "lp_phone_call_num", TRUE);
    s_manual_active = FALSE;

    accept = widget_lookup(win, "lp_phone_accept", TRUE);
    end = widget_lookup(win, "lp_phone_end", TRUE);
    MVVM_BIND_CLICK(accept, on_accept, NULL);
    MVVM_BIND_CLICK(end, on_end, NULL);

    widget_add_timer(win, on_timer, 500);
    return RET_OK;
}

ret_t phone_view_deinit(void) {
    /* 全部置 NULL：定时器随窗口销毁自动移除，这里防迟到回调访问已销毁控件 */
    s_incoming = NULL;
    s_calling = NULL;
    s_idle = NULL;
    s_num = NULL;
    s_call_num = NULL;
    s_manual_active = FALSE;
    return RET_OK;
}
