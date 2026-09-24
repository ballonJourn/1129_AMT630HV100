// src/view/home_view/home_view_interface.h — 新 home 外壳视图模块聚合头
// 只聚合现存的新视图模块；旧 UI 模块（power/signal/speed/clock 等）各自被
// 需要它的 .c 直接 include，Task 16 删除旧模块后此处不再改动。
#ifndef VIEW_INTERFACE__H
#define VIEW_INTERFACE__H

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

#endif
