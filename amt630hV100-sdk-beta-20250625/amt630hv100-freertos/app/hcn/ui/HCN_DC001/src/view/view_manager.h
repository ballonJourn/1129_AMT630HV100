// src/view/view_manager.h — 全局按键分发
// 旧 UI 的 dock 页/窗口页概念(Task 15 切新UI)已删；Task 16 进一步移除
// menu_list_e/pages_index_e/menu_level_e/key_id_e/short_click_deal 与
// get/set_current_level（旧 set_view/music_page/dvr_page 等引用者均已删除）。
#ifndef VIEW_MANAGER
#define VIEW_MANAGER

#include "awtk.h"
#include <stdbool.h>

ret_t view_manager_init(widget_t* parent) ;

/* 演示模式（原 animation_ctrl.c 的 demonstration API；该旧模块 Task 16 已删，
 * 实现迁入 view_manager.c——home_page 开屏退出、长按切换仍需使用） */
ret_t demonstration_start();

ret_t demonstration_stop();

bool get_demonstration_state();

void deal_key_set_short_press();

void deal_key_back_short_press();

void deal_key_back_long_press();

void deal_key_up_short_press();

void deal_key_down_short_press();

void deal_key_super_long_press();

void set_ready_press_state(bool state ) ;

bool get_ready_press_state();

#endif
