#ifndef HB_COMMON_H
#define HB_COMMON_H

#include "awtk.h"
#include "slide_view/slide_view.h"
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>

#define SPEED_MAX (100)        //最大速度
#define ANGLE_MAX (135)        //最大角度
#define RPM_MAX (199)          //最大转速
#define POWER_MAX (100)        //最大功率
#define ELECTRI_MAX (255)      //最大续航里程 km
#define ELECTRI_LOW (10)       //低电量阈值
#define ELECTRI_MIDDLE (20)    //中电量阈值

/* 电量原始值(0-ELECTRI_MAX 剩余续航 km) → 百分比 0-100（四舍五入，越界钳制）。
 * 消费方：bottom_bar bb_batt_pct/bb_batt_bar 与 top_bar tb_pack_low 电量条 */
static inline int32_t electri_pct(int32_t raw) {
    int32_t pct = (raw * 100 + ELECTRI_MAX / 2) / ELECTRI_MAX;
    return pct > 100 ? 100 : pct;
}

/* 电量百分比 → 进度条填充色：≤ELECTRI_LOW 红 / ≤ELECTRI_MIDDLE 黄 / 其余绿
 * （运行时热改） */
static inline const char* electri_bar_color(int32_t pct) {
    if (pct <= ELECTRI_LOW) return "#E53935";
    if (pct <= ELECTRI_MIDDLE) return "#FBC02D";
    return "#22C55E";
}


#define STATE_NORMAL  "normal"
#define STATE_SELECTE "selected"

/* 保留窗口名：home_page + 后门页 device/update；
 * link/setting/dvr/cp 等旧窗口名已随 Task 16 模块删除一并移除 */
#define HOME_PAGE    "home_page"
#define DEVICE_PAGE  "device_page"
#define UPDATE_PAGE  "update_page"


typedef enum {
    KM_H     ,
    MPH      ,
    UNIT_MAX ,
}unit_e;

typedef enum {
    DRV_MODE_E   ,
    DRV_MODE_N   ,
    DRV_MODE_S   ,
    DRV_MODE_MAX ,
}drv_mode_e;

typedef enum {
    GEAR_N   ,
    GEAR_D   ,
    GEAR_R   ,
    GEAR_MAX ,
}gear_e;

/* 本 SDK 的 widget_find_target_default（普通 view 容器命中测试）只查
 * sensitive/enable 与坐标范围、不查 visible（visible/活动页检查仅存在于
 * window_manager 选窗层与 slide_view 覆写）。因此运行时隐藏的叠放大视图
 * （弹层/面板/状态页）若保持 sensitive+enable，仍会吞掉其覆盖区内兄弟控件的
 * 触摸——表现为"按键正常、点击无效"。overlay_set_active：显隐与拦截开关一体，
 * 隐藏同时 sensitive=FALSE，显示时恢复。适用于 settings_view/radio_search_view/
 * lp_slider/dash_view/电话三态页等叠放容器；小尺寸非交互控件（图标/文本）
 * 不与可点控件争区，无需走此路径。 */
static inline ret_t overlay_set_active(widget_t* w, bool_t on) {
    if (w == NULL) return RET_OK;
    widget_set_sensitive(w, on);
    return widget_set_visible(w, on, FALSE);
}

/* 手势翻页禁用：slide_view 在 MOVE 位移超过 drag_threshold 时才进入拖拽
 * （slide_view.c：tk_abs(delta) > drag_threshold → dragged=TRUE 随手指搬页），
 * 门限置为远超屏幕尺寸的值后手势滑动永远无法翻页，切页只剩逻辑路径
 * （slide_view_set_active_ex，点击/按键桥）。pointer_up 的翻页/回滚判定同用
 * 该门限，但仅在 dragged=TRUE 时执行，不受影响；页内 scroll_view 列表滚动、
 * text_selector 滚轮、slider 拖动有各自的独立拖拽逻辑，不受此门限影响。 */
#define SLIDE_VIEW_DRAG_OFF_THRESHOLD 1000000

static inline void slide_view_disable_drag(widget_t* w) {
    if (w == NULL) return;
    // slide_view_set_drag_threshold(w, SLIDE_VIEW_DRAG_OFF_THRESHOLD);
}

#endif