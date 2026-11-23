#include "phone_view.h"
#include "awtk.h"
#include "common.h"
#include "MVVM/model/bt_model.h"
#include "MVVM/viewModel/ui_state_vm.h"
#include "proxy/bluetooth_data.h"
#include "MVVM/core/binding.h"

static widget_t* s_incoming = NULL;   // lp_phone_incoming 来电容器
static widget_t* s_calling = NULL;    // lp_phone_calling  通话中容器
static widget_t* s_idle = NULL;       // lp_phone_idle     空闲容器
static widget_t* s_num = NULL;        // lp_phone_num      来电号码
static widget_t* s_name = NULL;       // lp_phone_name     来电联系人
static widget_t* s_call_num = NULL;   // lp_phone_call_num 通话中号码
static widget_t* s_call_tip = NULL;   // lp_phone_call_tip 通话中联系人名称
static widget_t* s_idle_tip = NULL;   // lp_phone_idle_tip 已连接/未连接提示
static bool_t s_prev_incoming = FALSE; // 来电上升沿基准（init 用当前快照播种）

#define STR_PHONE_UNKNOWN "phone_unknown"   /* 联系人名称为空时的占位词条（未知/Unknown） */

/* 空闲提示：连接态选词后按当前语言取词（连接态变化与语言切换两条路径都走这里） */
static void refresh_idle_tip(const bt_model_t* bt) {
    if (s_idle_tip == NULL || bt == NULL) return;
    widget_set_text_utf8(s_idle_tip,
        locale_info_tr(locale_info(), bt->connected ? "phone_connected" : "phone_idle"));
}

/* 联系人显示名：名称空 → 按当前语言取"未知/Unknown"占位 */
static const char* caller_display_name(const bt_model_t* bt) {
    if (bt->caller_name[0] != '\0') return bt->caller_name;
    return locale_info_tr(locale_info(), STR_PHONE_UNKNOWN);
}

/* 通话视图文本：tip=联系人名称（空显"未知"），num=号码 */
static void refresh_calling_text(const bt_model_t* bt) {
    if (bt == NULL) return;
    if (s_call_tip != NULL) {
        widget_set_text_utf8(s_call_tip, caller_display_name(bt));
    }
    if (s_call_num != NULL) {
        /* 号码为空也要清控件: 微信电话不显示号码, 否则残留上次通话的号码 */
        widget_set_text_utf8(s_call_num,
            bt->caller_number[0] != '\0' ? bt->caller_number : "");
    }
}

/* 来电视图文本：联系人（空显"未知"）/号码 */
static void refresh_incoming_text(const bt_model_t* bt) {
    if (bt == NULL) return;
    if (s_num != NULL) {
        /* 同上: 空号码清控件, 防残留上次通话号码 */
        widget_set_text_utf8(s_num,
            bt->caller_number[0] != '\0' ? bt->caller_number : "");
    }
    if (s_name != NULL) {
        widget_set_text_utf8(s_name, caller_display_name(bt));
    }
}

static void apply_phone_state(const bt_model_t* bt) {
    if (bt == NULL) return;
    overlay_set_active(s_incoming, bt->incoming);
    overlay_set_active(s_calling, bt->in_call);
    overlay_set_active(s_idle, !bt->incoming && !bt->in_call);
    refresh_idle_tip(bt);
    if (bt->incoming) refresh_incoming_text(bt);
    if (bt->in_call) refresh_calling_text(bt);
}


static void on_bt_model_change(void* ctx, const void* value) {
    const bt_model_t* bt = (const bt_model_t*)value;
    (void)ctx;
    if (bt == NULL) return;
    if (bt->incoming && !s_prev_incoming) {
        ui_state_vm_set_dock_tab(UI_DOCK_PHONE);
    }
    s_prev_incoming = bt->incoming;
    apply_phone_state(bt);
}

/* 语言切换：手动 set 的状态文本不归 tr_text 机制管，重取词一遍 */
static ret_t on_locale_changed(void* ctx, event_t* e) {
    (void)ctx;
    (void)e;
    apply_phone_state(bt_model_get_data());
    return RET_OK;
}

/* 接听：仅 HFP INCOMING 态有效（底层自行判定），结果等底层回报 */
static ret_t on_accept(void* ctx, event_t* e) {
    (void)ctx;
    (void)e;
    vehicle_calling_pick_up();
    return RET_OK;
}

/* 挂断/拒接：HFP >= OUTGOING 态有效（来电拒接与通话挂断共用） */
static ret_t on_hung_up(void* ctx, event_t* e) {
    (void)ctx;
    (void)e;
    vehicle_calling_hung_up();
    return RET_OK;
}

ret_t phone_view_init(widget_t* win) {
    widget_t* accept = NULL;
    widget_t* end = NULL;
    widget_t* call_end = NULL;
    return_value_if_fail(win != NULL, RET_BAD_PARAMS);

    s_incoming = widget_lookup(win, "lp_phone_incoming", TRUE);
    s_calling = widget_lookup(win, "lp_phone_calling", TRUE);
    s_idle = widget_lookup(win, "lp_phone_idle", TRUE);
    s_num = widget_lookup(win, "lp_phone_num", TRUE);
    s_name = widget_lookup(win, "lp_phone_name", TRUE);
    s_call_num = widget_lookup(win, "lp_phone_call_num", TRUE);
    s_call_tip = widget_lookup(win, "lp_phone_call_tip", TRUE);
    s_idle_tip = widget_lookup(win, "lp_phone_idle_tip", TRUE);

    accept = widget_lookup(win, "lp_phone_accept", TRUE);
    end = widget_lookup(win, "lp_phone_end", TRUE);
    call_end = widget_lookup(win, "lp_phone_call_icon", TRUE);   
    MVVM_BIND_CLICK(accept, on_accept, NULL);
    MVVM_BIND_CLICK(end, on_hung_up, NULL);
    MVVM_BIND_CLICK(call_end, on_hung_up, NULL);

    /* bt_model_init 在 home_page 先于本 init 执行（emitter 已建立），订阅安全；
     * 订阅随窗口 EVT_DESTROY 自动注销，与 settings_view 惯例一致 */
    MVVM_BIND(win, bt_model_get_emitter(), on_bt_model_change);
    widget_on(win, EVT_LOCALE_CHANGED, on_locale_changed, NULL);

    /* 上升沿基准用当前快照播种：开机即有来电不触发跳页（只对初始化后的新来电跳），
     * 且避开本 init 先于 mode_ctrl_init（ui_state_vm 未就绪）的时序问题 */
    s_prev_incoming = bt_model_get_data()->incoming;
    apply_phone_state(bt_model_get_data());   // 初值按当前快照
    return RET_OK;
}

ret_t phone_view_deinit(void) {
    /* 全部置 NULL：emitter 订阅随窗口 EVT_DESTROY 释放，这里防迟到回调访问已销毁控件 */
    s_incoming = NULL;
    s_calling = NULL;
    s_idle = NULL;
    s_num = NULL;
    s_name = NULL;
    s_call_num = NULL;
    s_call_tip = NULL;
    s_idle_tip = NULL;
    s_prev_incoming = FALSE;
    return RET_OK;
}
