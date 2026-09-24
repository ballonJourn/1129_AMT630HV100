// src/MVVM/model/ui_state_model.h — 壳状态：dock选择/右面板/设置模式/搜索弹层
#ifndef UI_STATE_MODEL_H
#define UI_STATE_MODEL_H

#include "MVVM/core/emitter.h"

BEGIN_C_DECLS

// 左侧 dock 页签
typedef enum {
    UI_DOCK_MUSIC = 0,
    UI_DOCK_RADIO,
    UI_DOCK_PHONE,
    UI_DOCK_MAX,
} ui_dock_tab_e;

// 右侧面板页签
typedef enum {
    UI_RIGHT_CAR = 0,
    UI_RIGHT_AC,
    UI_RIGHT_LIGHT,
    UI_RIGHT_MAX,
} ui_right_panel_e;

// 变更字段标识，由 VM 层 diff 后转发给视图。
typedef enum {
    UI_FIELD_DOCK_TAB = 0,
    UI_FIELD_RIGHT_PANEL,
    UI_FIELD_SETTINGS_MODE,
    UI_FIELD_RADIO_SEARCH,
    UI_FIELD_MAX,
} ui_field_e;

typedef struct {
    ui_dock_tab_e    dock_tab;
    ui_right_panel_e right_panel;
    bool_t           settings_mode;
    bool_t           radio_search;
} ui_state_model_t;

ret_t                   ui_state_model_init(void);
mvvm_emitter_t*         ui_state_model_get_emitter(void);
const ui_state_model_t* ui_state_model_get_data(void);
ret_t                   ui_state_model_set(ui_field_e field, const void* value);

// 领域动作：页面/VM 不直接改内部状态，统一走这些接口。
ret_t ui_state_model_set_dock_tab(ui_dock_tab_e tab);       // 切页自动退出设置模式；切离收音机页收起搜索弹层
ret_t ui_state_model_step_dock(int dir);                    // 上一页(dir<0) / 下一页(dir>0)，循环
ret_t ui_state_model_set_right_panel(ui_right_panel_e p);  // 切右面板自动退出设置模式并收起收音机弹层
ret_t ui_state_model_set_settings_mode(bool_t on);         // 进设置模式自动收起收音机弹层
ret_t ui_state_model_set_radio_search(bool_t on);           // 仅收音机页可开搜索弹层

END_C_DECLS
#endif
