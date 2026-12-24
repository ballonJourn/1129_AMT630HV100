#ifndef DESIGN_PAGE_H
#define DESIGN_PAGE_H

#include <stdbool.h>
#include "lvgl.h"

/* =====================================================================
 * MasterGo 新设计稿（1024x600，黑夜）的页面实现。
 * 页面由 tools/design_gen 从设计稿导出生成（scenes/），数据绑定见 design_hooks.c，
 * 素材放在 1024x600/assets/image/design/a/。
 * ===================================================================== */

/* ---- 共用 ---- */
/** 新建一屏 1024×600、带设计稿背景渐变的空页面 */
lv_obj_t *design_page_new(void);

/* ---- 页面切换（见 design_nav.c）---- */
void design_nav_start(void);          /* 进入主页并开始接管（ui_init 调用） */
void design_nav_preload(void);        /* 开机动画期间：只建主页不切屏 */
void design_nav_show_preloaded(void); /* 开机动画播完：切到预加载好的主页并开始接管 */
void design_nav_relayout(void);       /* 语言等变化后重建当前页 */
void design_nav_refresh_clock(void);  /* 只刷新当前页时钟文案（冒号闪烁） */
void design_nav_theme_changed(void);  /* 白天 / 黑夜切换后重建当前页（sim 调试页保持不换）*/
/** 屏幕上方短暂提示一行字（1.5 秒），用在「行驶中无法进入设置」「没有升级包」这类拒绝场景 */
void design_toast(const char *text);
void design_nav_debug_show(const char *name);   /* sim 调试：直接显示某页 */
bool design_nav_active(void);         /* 当前屏幕是不是设计稿页面 */

#endif
