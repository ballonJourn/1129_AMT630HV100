// src/view/home_view/mode_ctrl.c — 壳模式协调：订阅 ui_state_vm，驱动三区可见性切换与焦点域联动
// 控件名与已落地的新 home_page.xml(Task 15) 一一对应；lookup 不到时的 NULL 分支
// 仅作防御性兜底（XML 改名/缺控件时不致崩溃），正常构建下不会走到。
// 页序约定：lp_slider(垂直) 音乐0/收音机1/电话2；rp_slider(水平) 车图0/空调1/灯光2。
#include "mode_ctrl.h"
#include "awtk.h"
#include "slide_view/slide_view.h"
#include "common.h"
#include "MVVM/viewModel/ui_state_vm.h"
#include "view/home_view/focus_mgr.h"
#include "MVVM/core/binding.h"

static widget_t* s_left_panel = NULL;    // lp_slider  左面板 slide_view
static widget_t* s_dash = NULL;          // dash_view  中央仪表视图
static widget_t* s_right_panel = NULL;   // rp_slider  右面板 slide_view
static widget_t* s_settings = NULL;      // settings_view 设置域（settings_view 模块也管其显隐，
                                         // 两处同向设置幂等，重复写无害）
static widget_t* s_search = NULL;        // radio_search_view 收音机搜索弹层（全屏遮罩）

static void force_dash_repaint_for_ring(void);

static void apply_left_panel(ui_dock_tab_e tab) {
    if (s_left_panel == NULL) return;    // 旧 XML 无该控件：安全空操作
   
    slide_view_set_active_ex(s_left_panel, (uint32_t)tab, FALSE);
    // dock 切页本身即左面板使用场景，切页时顺带保证可见+可命中（幂等，与 settings 退出路径互斥一致）
    overlay_set_active(s_left_panel, TRUE);
    force_dash_repaint_for_ring();
}

static void apply_right_panel(ui_right_panel_e p) {
    if (s_right_panel == NULL) return;   // 旧 XML 无该控件：安全空操作
    slide_view_set_active_ex(s_right_panel, (uint32_t)p, FALSE);   // 直接切换不出动画
    force_dash_repaint_for_ring();
}


static void force_dash_repaint_for_ring(void) {
    if (s_dash != NULL) {
        widget_invalidate_force(s_dash, NULL);
    }
}

static void apply_settings_mode(bool_t on) {
    if (s_settings == NULL) return;      // 旧 XML 无设置域：整体空操作（含焦点回退，避免操作不存在的域）

    if (s_left_panel != NULL) overlay_set_active(s_left_panel, !on);
    if (s_dash != NULL) overlay_set_active(s_dash, !on);
    /* 设置域盖住 rp_slider 左半（688..944 重叠）：进设置一并隐藏，退出恢复 */
    if (s_right_panel != NULL) overlay_set_active(s_right_panel, !on);
    overlay_set_active(s_settings, on);

    if (on) {
        // 不在此进焦点域：按键桥会调 settings_view_show_menu 统一进入菜单域，避免双写下钻
    } else {
        focus_mgr_back();   // 退出设置：焦点回根域
    }
}

static void apply_radio_search(bool_t on) {
    if (s_search == NULL) return;        // 旧 XML 无搜索弹层：整体空操作（含焦点进出）

    overlay_set_active(s_search, on);   // 显隐+拦截一体：弹层容器(x=90..932)只在打开时挡触摸
    /* 弹层自包含（左半收音机页已复刻进弹层 rs_radio_page）：展开时中央仪表与左右面板
     * 一并隐藏，收起恢复——与设置模式同一套联动；两侧同帧同步执行，顺序不影响终态 */
    if (s_left_panel != NULL) overlay_set_active(s_left_panel, !on);
    if (s_dash != NULL) overlay_set_active(s_dash, !on);
    if (s_right_panel != NULL) overlay_set_active(s_right_panel, !on);

    if (on) {
        focus_mgr_enter_scope(FOCUS_SCOPE_RADIO_SEARCH);
    } else {
        focus_mgr_back();
    }
}

static void on_ui_state_change(void* ctx, const void* value) {
    const ui_state_change_t* ch = (const ui_state_change_t*)value;

    (void)ctx;
    if (ch == NULL || ch->value == NULL) return;

    switch (ch->field) {
    case UI_FIELD_DOCK_TAB:
        apply_left_panel(*(const ui_dock_tab_e*)ch->value);
        break;
    case UI_FIELD_RIGHT_PANEL:
        apply_right_panel(*(const ui_right_panel_e*)ch->value);
        break;
    case UI_FIELD_SETTINGS_MODE:
        apply_settings_mode(*(const bool_t*)ch->value);
        break;
    case UI_FIELD_RADIO_SEARCH:
        apply_radio_search(*(const bool_t*)ch->value);
        break;
    default:
        break;
    }
}

ret_t mode_ctrl_init(widget_t* win) {
    const ui_state_model_t* m = NULL;

    return_value_if_fail(win != NULL, RET_BAD_PARAMS);

    s_left_panel = widget_lookup(win, "lp_slider", TRUE);
    s_dash = widget_lookup(win, "dash_view", TRUE);
    s_right_panel = widget_lookup(win, "rp_slider", TRUE);
    s_settings = widget_lookup(win, "settings_view", TRUE);
    s_search = widget_lookup(win, "radio_search_view", TRUE);

    // XML 为设计器预览常写 visible=true：运行时初始态恒隐藏且解除拦截
    // （本 SDK find_target 不查 visible，隐藏不解除拦截会吞掉 dock 以外全部触摸）
    overlay_set_active(s_search, FALSE);

    // 手势翻页禁用：左右面板只能经逻辑切页（按钮/按键桥），手指滑动打不乱 model
    slide_view_disable_drag(s_left_panel);
    slide_view_disable_drag(s_right_panel);

    // 顺序强制：先 ui_state_vm_init() 再 MVVM_BIND——首次 init 会重置 emitter，
    // 反过来订阅会被静默清空，之后永远收不到事件。
    ui_state_vm_init();
    MVVM_BIND(win, ui_state_vm_get_emitter(), on_ui_state_change);

    // 初始快照：settings_mode/radio_search 初始恒 FALSE，无需处理。
    // 注意末字段 emit 携带的是 model 内字段地址，这里直接读快照值，不经事件。
    m = ui_state_vm_get_data();
    if (m != NULL) {
        apply_left_panel(m->dock_tab);
        apply_right_panel(m->right_panel);
    }

    return RET_OK;
}

ret_t mode_ctrl_deinit(void) {
    // 全部置 NULL：防窗口销毁后事件迟到时访问野指针（订阅随窗口 EVT_DESTROY 自动注销，
    // 这里是双保险），下次 init 由 home_page 重新 lookup。
    s_left_panel = NULL;
    s_dash = NULL;
    s_right_panel = NULL;
    s_settings = NULL;
    s_search = NULL;
    return RET_OK;
}
