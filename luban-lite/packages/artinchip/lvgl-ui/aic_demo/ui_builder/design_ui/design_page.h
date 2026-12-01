#ifndef DESIGN_PAGE_H
#define DESIGN_PAGE_H

#include "lvgl.h"

/* =====================================================================
 * MasterGo 新设计稿（1024x600，黑夜）的页面实现。
 * 每页一个 .c：只调用 proxy 层取数据；坐标 / 颜色来自设计稿导出 JSON，
 * 图片素材放在 1024x600/assets/image/design/。
 *
 * 1.4 车辆状态：design_page14.c
 * ===================================================================== */

/** 创建 1.4 车辆状态页（重复调用返回同一个）。不加载，由调用方 lv_scr_load。 */
lv_obj_t *design_page14_create(void);
/** 已创建的页面对象，没创建返回 NULL */
lv_obj_t *design_page14_get(void);
/** 立即按 vehicle_status 重取一次数据并刷新（定时器每 500ms 也会调用） */
void design_page14_refresh(void);
/** 销毁页面并停掉定时器 */
void design_page14_destroy(void);

#endif
