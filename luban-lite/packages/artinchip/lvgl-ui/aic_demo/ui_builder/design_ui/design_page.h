#ifndef DESIGN_PAGE_H
#define DESIGN_PAGE_H

#include <stdbool.h>
#include "lvgl.h"

/* =====================================================================
 * MasterGo 新设计稿（1024x600，黑夜）的页面实现。
 * 每页一个 .c：只调用 proxy 层取数据；坐标 / 颜色来自设计稿导出 JSON，
 * 图片素材放在 1024x600/assets/image/design/。
 *
 * 1.4 车辆状态：design_page14.c
 * ===================================================================== */

/* ---- 共用 ---- */
enum { DESIGN_DOCK_CONNECT, DESIGN_DOCK_MUSIC, DESIGN_DOCK_SETTINGS, DESIGN_DOCK_STATUS, DESIGN_DOCK_NUM };

/** 新建一屏 1024×600、带设计稿背景渐变的空页面 */
lv_obj_t *design_page_new(void);
/** 在页面上加状态栏和 dock；dock_slot 是高亮的标签（DESIGN_DOCK_*），-1 不高亮 */
void design_chrome_add(lv_obj_t *page, int dock_slot);

/* ---- 页面切换（dock 四个标签 = 四个页面）---- */
void design_nav_start(void);          /* 进入「车辆状态」并开始接管 */
void design_nav_goto(int idx);
void design_nav_prev(void);           /* dock 向左一个 */
void design_nav_next(void);           /* dock 向右一个 */
void design_nav_home(void);           /* 回「车辆状态」 */
bool design_nav_active(void);         /* 当前屏幕是不是设计稿页面 */

/** 创建 1.4 车辆状态页（重复调用返回同一个）。不加载，由调用方 lv_scr_load。 */
lv_obj_t *design_page14_create(void);
/** 已创建的页面对象，没创建返回 NULL */
lv_obj_t *design_page14_get(void);
/** 立即按 vehicle_status 重取一次数据并刷新（定时器每 500ms 也会调用） */
void design_page14_refresh(void);
/** 销毁页面并停掉定时器 */
void design_page14_destroy(void);

#endif
