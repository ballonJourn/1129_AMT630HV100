// src/pages/home_page.c — 新UI外壳：VM → 视图模块 → 焦点框架 → 按键/自检/旧链路定时器
// 初始化顺序（强约束）：
//   1) demonstration_stop 退出演示模式
//   2) view_manager_init 注册全局按键分发（原由旧 home_view_init 调用，新外壳接管）
//   3) 4 个 vm_init（dashboard/time/settings/ui_state）——必须先于各视图的 MVVM_BIND
//   4) 11 个 view_init（各视图模块自转，内部查不到控件即安全空操作）
//   5) focus_mgr_init/attach_click_sync 焦点框架
//   6) selfcheck_init 自检（按键门禁 + 结束后启动里程计算任务）
//   7) home_timer_init 旧链路定时器（参数恢复/里程推送/时钟与自动主题，Task 15 改线后仍依赖）
#include "awtk.h"
#include "common/navigator.h"

#include "view/view_manager.h"                  // view_manager_init + demonstration_stop
#include "logic/hcn_logic.h"                    // home_timer_init
#include "logic/hcn_selfcheck.h"                // selfcheck_init

#include "MVVM/viewModel/dashboard_vm.h"
#include "MVVM/viewModel/time_vm.h"
#include "MVVM/viewModel/settings_vm.h"
#include "MVVM/viewModel/ui_state_vm.h"

#include "view/home_view/top_bar_view.h"
#include "view/home_view/bottom_bar_view.h"
#include "view/home_view/dash_view.h"
#include "view/home_view/dock_view.h"
#include "view/home_view/music_view.h"
#include "view/home_view/radio_view.h"
#include "view/home_view/phone_view.h"
#include "view/home_view/ac_view.h"
#include "view/home_view/light_view.h"
#include "view/home_view/settings_view.h"
#include "view/home_view/mode_ctrl.h"
#include "view/home_view/focus_mgr.h"

/* 窗口销毁时清各视图模块 static 指针（订阅已随 EVT_DESTROY 注销，
 * 此处只清指针，防止窗口销毁后迟到的事件/回调访问已释放控件） */
static ret_t on_home_page_destroy(void* ctx, event_t* e) {
    (void)ctx;
    (void)e;
    top_bar_view_deinit();
    bottom_bar_view_deinit();
    dash_view_deinit();
    dock_view_deinit();
    music_view_deinit();
    radio_view_deinit();
    phone_view_deinit();
    ac_view_deinit();
    light_view_deinit();
    settings_view_deinit();
    mode_ctrl_deinit();
    focus_mgr_deinit();
    return RET_OK;
}

/**
 * 初始化窗口
 */
ret_t home_page_init(widget_t* win, void* ctx) {
  (void)ctx;
  return_value_if_fail(win != NULL, RET_BAD_PARAMS);

  demonstration_stop();

  view_manager_init(win);

  /* VM 先于视图绑定：各视图 MVVM_BIND 依赖 vm_init 已重建 emitter */
  dashboard_vm_init();
  time_vm_init();
  settings_vm_init();
  ui_state_vm_init();

  top_bar_view_init(win);
  bottom_bar_view_init(win);
  dash_view_init(win);
  dock_view_init(win);
  music_view_init(win);
  radio_view_init(win);
  phone_view_init(win);
  ac_view_init(win);
  light_view_init(win);
  settings_view_init(win);
  mode_ctrl_init(win);

  focus_mgr_init(win);
  focus_mgr_attach_click_sync(win);

  selfcheck_init();
  home_timer_init();

  widget_on(win, EVT_DESTROY, on_home_page_destroy, NULL);

  return RET_OK;
}
