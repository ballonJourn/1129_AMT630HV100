#include "awtk.h"
#include "common/navigator.h"

#include "view/view_manager.h"                  // view_manager_init + demonstration_stop
#include "logic/hcn_logic.h"                    // home_timer_init
#include "logic/hcn_selfcheck.h"                // selfcheck_init

#include "MVVM/viewModel/dashboard_vm.h"
#include "MVVM/viewModel/time_vm.h"
#include "MVVM/viewModel/settings_vm.h"
#include "MVVM/viewModel/ui_state_vm.h"
#include "MVVM/model/alarm_model.h"
#include "MVVM/model/bt_model.h"

#include "view/home_view/top_bar_view.h"
#include "view/home_view/bottom_bar_view.h"
#include "view/home_view/dash_view.h"
#include "view/home_view/dock_view.h"
#include "view/home_view/music_view.h"
#include "view/home_view/radio_view.h"
#include "view/home_view/phone_view.h"
#include "view/home_view/ac_view.h"
#include "view/home_view/light_view.h"
#include "view/home_view/car_view.h"
#include "view/home_view/settings_view.h"
#include "view/home_view/mode_ctrl.h"
#include "view/home_view/focus_mgr.h"
#include "view/home_view/lamp_flash.h"
#include "view/alarm_view/alarm_view.h"
#include "view/reverse_view/reverse_view.h"

/* 窗口销毁时清各视图模块 static 指针（订阅已随 EVT_DESTROY 注销，
 * 此处只清指针，防止窗口销毁后迟到的事件/回调访问已释放控件） */
static ret_t on_home_page_destroy(void* ctx, event_t* e) {
    (void)ctx;
    (void)e;
    /* top_bar 已抽取为全局常驻 overlay 窗口（单例，生命周期=整机），
     * 不随 home 销毁清理，也不再在此全清 */
    bottom_bar_view_deinit();
    dash_view_deinit();
    dock_view_deinit();
    music_view_deinit();
    radio_view_deinit();
    phone_view_deinit();
    ac_view_deinit();
    light_view_deinit();
    car_view_deinit();
    settings_view_deinit();
    mode_ctrl_deinit();
    focus_mgr_deinit();
    lamp_flash_deinit();
    alarm_view_deinit();  /* 先关报警弹窗再卸模型，顺序敏感 */
    reverse_view_deinit();  /* 关倒车页并摘 wm 级订阅 */
    alarm_model_deinit();
    bt_model_deinit();
    return RET_OK;
}

/**
 * 初始化窗口
 */
/* idle 回调：home 完全打开后（主循环空闲）再打开常驻顶栏窗口并初始化其视图。
 * 嵌套在 home_page_init（home 打开流程中）里 window_open 会失败（实测返回 NULL） */
static ret_t open_top_bar_on_idle(const idle_info_t* info) {
  widget_t* tb = NULL;
  (void)info;
  if (widget_child(window_manager(), "top_bar") != NULL) {
    return RET_REMOVE;   /* 已打开（主题切换等重复场景），幂等 */
  }
  tb = window_open("top_bar");
  return_value_if_fail(tb != NULL, RET_REMOVE);
  top_bar_view_init(tb);
  return RET_REMOVE;
}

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
  alarm_model_init();  /* 依赖 model emitter，必须晚于 dashboard_vm_init */
  bt_model_init();  /* 蓝牙快照 500ms 轮询：settings_view 订阅其 emitter，须先于其 init */
  lamp_flash_init();  /* 须先于视图 init（alarm_view 防御查询可能直接 register） */

  /* 顶栏为全局常驻 overlay 窗口（所有页面共享单例，见 top_bar.xml/top_bar_view.c）。
     不能在此处直接 window_open：home 自身的打开流程尚未完成（嵌套打开会失败，
     实测返回 NULL）——延迟到 idle（主循环空闲、home 完全就绪后）再打开。
     重复执行由"widget_child 判存在"保证幂等 */
  if (widget_child(window_manager(), "top_bar") == NULL) {
    idle_add(open_top_bar_on_idle, NULL);
  }
  bottom_bar_view_init(win);
  dash_view_init(win);
  dock_view_init(win);
  music_view_init(win);
  radio_view_init(win);
  phone_view_init(win);
  ac_view_init(win);
  light_view_init(win);
  car_view_init(win);
  settings_view_init(win);
  mode_ctrl_init(win);
  alarm_view_init(win);  /* 全局报警弹窗，锚 win 订阅 alarm_model */
  // reverse_view_init();  /* 倒车页控制器：须晚于 dashboard_vm_init/settings_vm_init */

  focus_mgr_init(win);
  focus_mgr_attach_click_sync(win);

  selfcheck_init();
  home_timer_init();

  widget_on(win, EVT_DESTROY, on_home_page_destroy, NULL);

  return RET_OK;
}
