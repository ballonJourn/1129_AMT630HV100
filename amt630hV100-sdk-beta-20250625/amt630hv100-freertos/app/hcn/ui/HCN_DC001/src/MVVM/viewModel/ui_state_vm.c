// src/MVVM/viewModel/ui_state_vm.c
#include "ui_state_vm.h"
#include "awtk.h"
#include "MVVM/model/ui_state_model.h"

static bool_t g_is_init = FALSE;

static mvvm_emitter_t g_emitter;
static ui_state_change_t g_pending;      // emit 同步期间复用的 payload（与 radio_vm 同构）
static ui_state_model_t g_last_seen;     // diff cache：避免 model emit 全量字段时重复通知

static void emit_field(ui_field_e f, const void* v) {
    g_pending.field = f;
    g_pending.value = v;
    mvvm_emitter_emit(&g_emitter, &g_pending);
}

static void on_ui_state_model_changed(void* ctx, const void* value) {
    (void)ctx;
    if (value == NULL) return;
    const ui_state_model_t* cur = (const ui_state_model_t*)value;

    if (cur->dock_tab != g_last_seen.dock_tab) {
        g_last_seen.dock_tab = cur->dock_tab;
        emit_field(UI_FIELD_DOCK_TAB, &cur->dock_tab);
    }
    if (cur->right_panel != g_last_seen.right_panel) {
        g_last_seen.right_panel = cur->right_panel;
        emit_field(UI_FIELD_RIGHT_PANEL, &cur->right_panel);
    }
    if (cur->settings_mode != g_last_seen.settings_mode) {
        g_last_seen.settings_mode = cur->settings_mode;
        emit_field(UI_FIELD_SETTINGS_MODE, &cur->settings_mode);
    }
    if (cur->radio_search != g_last_seen.radio_search) {
        g_last_seen.radio_search = cur->radio_search;
        emit_field(UI_FIELD_RADIO_SEARCH, &cur->radio_search);
    }
}

ret_t ui_state_vm_init(void) {
    if (g_is_init) return RET_OK;

    mvvm_emitter_init(&g_emitter, "ui_state.vm");

    ui_state_model_init();
    // 同步初始快照，避免 init 后 model 第一次 emit 触发一遍 VM 全字段通知。
    g_last_seen = *ui_state_model_get_data();

    mvvm_emitter_on(ui_state_model_get_emitter(), on_ui_state_model_changed, NULL);

    g_is_init = TRUE;
    return RET_OK;
}

mvvm_emitter_t* ui_state_vm_get_emitter(void) { return &g_emitter; }

const ui_state_model_t* ui_state_vm_get_data(void) { return ui_state_model_get_data(); }

ret_t ui_state_vm_set_dock_tab(ui_dock_tab_e tab) {
    return_value_if_fail(tab < UI_DOCK_MAX, RET_BAD_PARAMS);
    return ui_state_model_set_dock_tab(tab);
}

ret_t ui_state_vm_step_dock(int dir) { return ui_state_model_step_dock(dir); }

ret_t ui_state_vm_set_right_panel(ui_right_panel_e p) { return ui_state_model_set_right_panel(p); }

ret_t ui_state_vm_set_settings_mode(bool_t on) { return ui_state_model_set_settings_mode(on); }

ret_t ui_state_vm_set_radio_search(bool_t on) { return ui_state_model_set_radio_search(on); }
