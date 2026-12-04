#ifndef DESIGN_THEME_H
#define DESIGN_THEME_H

/* 白天 / 黑夜主题（FR-018、FR-020、SR-006）。
 *
 * 数据来源全在中间层，这里不另起一套光感：
 *   用户选项（白天 / 黑夜 / 自动，掉电保存）  vehicle_get_param_display() / vehicle_set_param_display()
 *   实际生效的模式（自动时由光感 ADC 算出）    vehicle_get_cur_display_mode()
 * 本模块只把「实际生效的模式」翻译成设计稿主题，并在变化时通知页面重建；
 * 白天页面缺素材时 design_scene_find 自动退回黑夜版。 */

#include <stdint.h>
#include <stdbool.h>

typedef enum { DESIGN_THEME_NIGHT = 0, DESIGN_THEME_DAY = 1 } design_theme_e;

/* 一个主题里 hooks 要用到的几个运行时颜色（其余颜色都在 scenes 数据里）。取值来自设计稿的白天 / 黑夜稿 */
typedef struct {
    uint32_t accent;        /* 选中项文字 / 已连接 / 面板选中边框（黑夜 #1afcfc，白天 #0485a3）*/
    uint32_t normal;        /* 普通文字（黑夜白，白天 #102f4d）*/
    uint32_t toggle_off;    /* 开关关闭时的底色 */
    uint32_t panel_dim;     /* 面板未选中的边框 */
    uint32_t bg_top, bg_bottom;           /* 页面底色竖向渐变：顶 -> 底，顶色保持到 bg_main_stop（0..255）再渐变 */
    uint8_t  bg_main_stop;
} design_palette_t;

/** 中间层的显示模式（VEHICLE_DISPLAY_MODE_DAY / NIGHT；AUTO 按黑夜处理，调用方应传实际生效值）-> 主题 */
design_theme_e design_theme_from_display_mode(uint8_t mode);

/** 当前主题（第一次调用时读中间层）*/
design_theme_e design_theme_get(void);

/** 读中间层的实际显示模式，主题变了返回 true（调用方负责重建当前页）。LVGL 线程里调 */
bool design_theme_poll(void);

/** 串口命令的参数：day|d|0、night|n|1、auto|a|2 -> VEHICLE_DISPLAY_MODE_*；不认得返回 -1 */
int design_theme_parse(const char *s, uint8_t *mode);
const char *design_theme_mode_name(uint8_t mode);

const design_palette_t *design_palette(void);
const design_palette_t *design_palette_of(design_theme_e t);

#endif
