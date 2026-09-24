// src/view/home_view/home_page_key.c — 按键 → focus_mgr 桥
// UP/DOWN 在当前域内移动；SET 根域确认后按下钻规则进压栈域，压栈域内确认当前项；
// BACK 覆盖层(搜索弹层/设置)优先，再走 focus_mgr 弹栈。
#include "home_page_key.h"
#include "awtk.h"
#include "view/home_view/focus_mgr.h"
#include "view/home_view/settings_view.h"
#include "MVVM/viewModel/ui_state_vm.h"

// up/down：当前域内移动
ret_t home_page_deal_key_up(void) {
    return focus_mgr_move(FOCUS_DIR_UP);
}

ret_t home_page_deal_key_down(void) {
    return focus_mgr_move(FOCUS_DIR_DOWN);
}

// SET：压栈域→确认当前项；根域→确认后按状态下钻（enter_scope_at 带页首索引，
// 焦点不落在 slide_view 隐藏页——该 API 含链式有效可见检查）
ret_t home_page_deal_key_set(void) {
    focus_scope_e scope = focus_mgr_current_scope();
    const ui_state_model_t* m = NULL;

    if (scope != FOCUS_SCOPE_ROOT) {
        return focus_mgr_confirm();
    }

    /* 覆盖层快照必须先于 confirm：触摸打开设置/搜索弹层时焦点仍留在根域，
     * 此时 confirm 会再次点击 rc_settings/rs_search_btn 等入口，把 settings_mode/
     * radio_search 翻回 FALSE（一次 SET 产生"退出覆盖层+下钻"双动作），
     * 故覆盖层开着时跳过 confirm，直接走覆盖层自己的入口 */
    m = ui_state_vm_get_data();
    if (m != NULL && m->settings_mode) {
        /* 设置菜单域：显隐+焦点统一由 settings_view 管 */
        return settings_view_show_menu();
    }
    if (m != NULL && m->radio_search) {
        /* 收音机搜索弹层：焦点进搜索域（rs_search_btn 页首=0） */
        return focus_mgr_enter_scope_at(FOCUS_SCOPE_RADIO_SEARCH, 0);
    }

    focus_mgr_confirm();  /* 根域：点击 dock/右列按钮驱动 ui_state */

    m = ui_state_vm_get_data();
    if (m == NULL) {
        return RET_OK;
    }
    if (m->settings_mode) {
        /* 本次 confirm 点击 rc_settings 把设置打开（快照时还是关的）：
         * 设置已显示但焦点仍在根域，必须进菜单域，否则焦点会按下方分支
         * 落进被设置遮挡的左/右面板（面板控件 own-flag 与 slide_view 活动页
         * 均感知不到容器被隐藏，enter_scope_at 必成功） */
        return settings_view_show_menu();
    }
    if (m->right_panel != UI_RIGHT_CAR) {
        /* 右面板域：空调页首 rp_ac_off(0) / 灯光页首 rp_lt_auto(9)
         * （链序见 focus_mgr.c s_right_panel_names，索引 0..8 空调、9..12 灯光） */
        return focus_mgr_enter_scope_at(FOCUS_SCOPE_RIGHT_PANEL,
                                        m->right_panel == UI_RIGHT_AC ? 0 : 9);
    }
    /* dock 项 → 左面板域（页首索引：音乐 0 / 收音机 3 / 电话 6） */
    switch (m->dock_tab) {
    case UI_DOCK_MUSIC:
        return focus_mgr_enter_scope_at(FOCUS_SCOPE_LEFT_PANEL, 0);
    case UI_DOCK_RADIO:
        return focus_mgr_enter_scope_at(FOCUS_SCOPE_LEFT_PANEL, 3);
    case UI_DOCK_PHONE:
        return focus_mgr_enter_scope_at(FOCUS_SCOPE_LEFT_PANEL, 6);
    default:
        break;
    }
    return RET_OK;
}

// BACK：覆盖层优先（触摸打开弹层/设置时焦点可能仍留在原域，不能只看焦点域）
ret_t home_page_deal_key_back(void) {
    const ui_state_model_t* m = ui_state_vm_get_data();

    if (m != NULL && m->radio_search) {
        /* 收音机搜索弹层：mode_ctrl 负责隐藏+焦点回根 */
        return ui_state_vm_set_radio_search(FALSE);
    }
    if (m != NULL && m->settings_mode) {
        if (focus_mgr_current_scope() == FOCUS_SCOPE_SETTINGS_CARD) {
            /* 内容卡→菜单域（重显菜单+焦点回菜单） */
            return settings_view_show_menu();
        }
        settings_view_hide();
        /* mode_ctrl 负责恢复显隐+焦点回根 */
        ui_state_vm_set_settings_mode(FALSE);
        return RET_OK;
    }
    return focus_mgr_back();   /* 左/右面板域→根域；根域无操作 */
}
