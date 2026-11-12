// src/MVVM/model/ui_state_model.c
#include "MVVM/model/ui_state_model.h"
#include "awtk.h"
#include <string.h>

static ui_state_model_t g_model;
static mvvm_emitter_t g_emitter;
static bool_t g_is_init = FALSE;

ret_t ui_state_model_init(void) {
    if (g_is_init) return RET_OK;

    memset(&g_model, 0x00, sizeof(g_model));
    g_model.dock_tab = UI_DOCK_MUSIC;
    g_model.right_panel = UI_RIGHT_CAR;

    mvvm_emitter_init(&g_emitter, "ui_state.model");
    g_is_init = TRUE;
    return RET_OK;
}

mvvm_emitter_t* ui_state_model_get_emitter(void) { return &g_emitter; }

const ui_state_model_t* ui_state_model_get_data(void) { return &g_model; }

ret_t ui_state_model_set(ui_field_e field, const void* value) {
    return_value_if_fail(value != NULL && field < UI_FIELD_MAX, RET_BAD_PARAMS);

    switch (field) {
    case UI_FIELD_DOCK_TAB:      g_model.dock_tab = *(const ui_dock_tab_e*)value; break;
    case UI_FIELD_RIGHT_PANEL:   g_model.right_panel = *(const ui_right_panel_e*)value; break;
    case UI_FIELD_SETTINGS_MODE: g_model.settings_mode = *(const bool_t*)value; break;
    case UI_FIELD_RADIO_SEARCH:  g_model.radio_search = *(const bool_t*)value; break;
    default:                     return RET_BAD_PARAMS;
    }

    mvvm_emitter_emit(&g_emitter, &g_model);
    return RET_OK;
}

ret_t ui_state_model_set_dock_tab(ui_dock_tab_e tab) {
    ret_t ret = RET_OK;
    return_value_if_fail(tab >= UI_DOCK_MUSIC && tab < UI_DOCK_MAX, RET_BAD_PARAMS);

    // 不变量：切页自动退出设置模式。设置模式下 dock 仍可点，点按语义=离开设置并切页
    // （与右面板切换/展开收音机弹层同构）；否则 apply_left_panel 恢复 lp_slider 会与
    // 设置域叠放。settings_mode 先 emit（mode_ctrl 先恢复三区可见性），后 tab emit。
    if (g_model.settings_mode) {
        ui_state_model_set_settings_mode(FALSE);
    }

    ret = ui_state_model_set(UI_FIELD_DOCK_TAB, &tab);
    if (ret != RET_OK) return ret;

    // 不变量：离开收音机页必须收起搜索弹层，避免 radio_search 残留 TRUE。
    // 两次 emit 可接受：VM 层各字段 diff 后分别转发，顺序为 tab 先、search off 后。
    if (tab != UI_DOCK_RADIO && g_model.radio_search) {
        ui_state_model_set_radio_search(FALSE);
    }
    return ret;
}

ret_t ui_state_model_step_dock(int dir) {
    int next = (int)g_model.dock_tab + dir;
    next %= UI_DOCK_MAX;
    if (next < 0) next += UI_DOCK_MAX;  // C 取模向零截断，负向大步长需回正到 [0, MAX)
    return ui_state_model_set_dock_tab((ui_dock_tab_e)next);
}

ret_t ui_state_model_set_right_panel(ui_right_panel_e p) {
    return_value_if_fail(p >= UI_RIGHT_CAR && p < UI_RIGHT_MAX, RET_BAD_PARAMS);

    // 不变量：右面板切换自动退出设置模式（设置域盖住 rp_slider，切页即离开设置场景），
    // 并收起收音机弹层（弹层容器让开了右列，点按语义=关弹层并执行）。
    // 多次 emit 可接受：VM 层各字段 diff 后分别转发，顺序为先退设置/收弹层、后切页。
    if (g_model.settings_mode) {
        ui_state_model_set_settings_mode(FALSE);
    }
    if (g_model.radio_search) {
        ui_state_model_set_radio_search(FALSE);
    }
    return ui_state_model_set(UI_FIELD_RIGHT_PANEL, &p);
}

ret_t ui_state_model_set_settings_mode(bool_t on) {
    // 不变量：进设置模式先收起收音机弹层（两域叠放互斥；弹层容器让开了右列，
    // 点 rc_settings 语义=关弹层并进设置）。先收弹层（恢复三区/焦点回根域）再进设置。
    if (on && g_model.radio_search) {
        ui_state_model_set_radio_search(FALSE);
    }

    // 右列双"聚焦"）；先复位（rp_slider 落回车图页、rc 高亮清掉）再进设置。
    if (on && g_model.right_panel != UI_RIGHT_CAR) {
        ui_state_model_set_right_panel(UI_RIGHT_CAR);
    }
    return ui_state_model_set(UI_FIELD_SETTINGS_MODE, &on);
}

ret_t ui_state_model_set_radio_search(bool_t on) {
    if (on && g_model.dock_tab != UI_DOCK_RADIO) return RET_FAIL;  // 仅收音机可开搜索
    // 不变量：展开弹层自动退出设置模式（设置域与弹层叠放互斥，与右面板切换同构）。
    // settings_mode 先 emit（恢复三区可见性），后 search emit（再行遮蔽），终态正确。
    if (on && g_model.settings_mode) {
        ui_state_model_set_settings_mode(FALSE);
    }
    return ui_state_model_set(UI_FIELD_RADIO_SEARCH, &on);
}
