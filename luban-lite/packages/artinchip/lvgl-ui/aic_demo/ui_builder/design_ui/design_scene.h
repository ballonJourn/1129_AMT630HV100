#ifndef DESIGN_SCENE_H
#define DESIGN_SCENE_H

/* 设计稿页面的数据化描述 + 运行时构建。
 * 页面数据（scenes/scene_*.c）由 tools/design_gen 从 MasterGo 导出生成：按 z 序的一串条目，
 * 图（img）/ 原生圆角矩形（rect）/ 文字（text）。运行时按条目依次建 LVGL 控件，铺在同一屏上（不分层级）。
 * 每个条目带设计稿节点 id，业务代码用 id 找到控件改文字 / 显隐 / 位置。 */

#include <stdint.h>
#include <stdbool.h>
#include "lvgl.h"

typedef enum { SC_IMG = 0, SC_RECT = 1, SC_TEXT = 2, SC_ARC = 3 } sc_kind_e;
/* 条目的角色（运行时按数据驱动）：弧的底轨 / 进度，速度指针，电量格。
 * SC_ROLE_NEEDLE 的 cx,cy = 旋转中心（相对图左上角，可以落在图外；两个都是 0 = 按图中心转），见 design_hooks.c 的 gauge_attach */
enum { SC_ROLE_NONE = 0, SC_ROLE_ARC_TRACK = 1, SC_ROLE_ARC_FILL = 2, SC_ROLE_NEEDLE = 3, SC_ROLE_BATT_CELL = 4, SC_ROLE_CHEV_GRAY = 5, SC_ROLE_CHEV_GREEN = 6 };
typedef enum { SC_LEFT = 0, SC_CENTER = 1, SC_RIGHT = 2 } sc_align_e;

typedef struct {
    uint8_t  kind, align, opa, ellipse;
    uint8_t  has_fill, has_stroke, fill_a, stroke_a;
    uint8_t  sw, bi;
    uint16_t size;
    int16_t  x, y, w, h, radius;
    uint32_t fill, stroke, color;
    const char *text;      /* SC_TEXT */
    const char *src;       /* SC_IMG：相对 image/ 的路径 */
    const char *id;        /* 设计稿节点 id，如 "84:5878" */
    int16_t  cx, cy, cw, ch, cr;   /* SC_IMG：设计稿里被所在裁剪框（可圆角）裁掉的素材，按此框裁 */
    uint8_t  has_clip;
    uint8_t  role, grad_dir;       /* grad_dir：0 无 / 1 水平 / 2 竖直，渐变终点色 fill2 */
    uint32_t fill2;
} sc_item_t;

typedef struct {
    const char *name;
    const sc_item_t *items;
    int n;
} sc_page_t;

typedef struct {
    const sc_page_t *page;
    lv_obj_t  *root;
    lv_obj_t **objs;       /* 与 page->items 一一对应 */
} sc_inst_t;

/* 样式码 = 字重序号*2 + 斜体（字重序号 400→0 / 500→1 / 700→2 / 300→3 / 350→4），|0x80 = 拉丁字母也用思源（Noto）；见 tools/design_gen/genfonts.py */
typedef struct { int size; int bi; const lv_font_t *font; } design_font_t;
extern const design_font_t design_font_table[];
extern const int design_font_table_n;

/** 取字体：按字号 + 样式码就近取（斜体不符的惩罚最大，其次字重 / 字体，其次字号）；文本含泰文时用仓库自带的 c_thai_* */
const lv_font_t *design_font(int size, int style, const char *text);

/** 按名字找页面数据（scenes/scenes.c 生成），没有返回 NULL */
const sc_page_t *design_scene_find(const char *name);

/** 在 root 上按条目建控件，inst 记录控件指针（objs 内部分配，用 design_scene_free 释放） */
void design_scene_build(const sc_page_t *p, lv_obj_t *root, sc_inst_t *inst);
void design_scene_free(sc_inst_t *inst);

/** 按角色找第 nth 个条目下标；找不到 -1 */
int design_scene_find_role(const sc_inst_t *inst, int role, int nth);

/** 用设计稿节点 id 找条目下标 / 控件；找不到 -1 / NULL */
int       design_scene_index(const sc_inst_t *inst, const char *id);
lv_obj_t *design_scene_obj(const sc_inst_t *inst, const char *id);

/** 改文字（按设计稿的对齐方式重新定位，居中 / 右对齐的文字改完仍居中 / 靠右） */
void design_scene_set_text(const sc_inst_t *inst, const char *id, const char *text);
void design_scene_set_visible(const sc_inst_t *inst, const char *id, bool visible);
/* 把 donor 条目（文字）的内容 / 字体 / 颜色 / 透明度 / 位置整体套到 inst 里第 idx 个文字控件上（id 不变）。
 * 用于"同一组控件、不同变体页摆法不同"的场景，例如模式条 P/E/C/S/R。 */
void design_scene_restyle_text(const sc_inst_t *inst, int idx, const sc_item_t *donor);
void design_scene_set_text_color(const sc_inst_t *inst, const char *id, uint32_t rgb);
void design_scene_set_x(const sc_inst_t *inst, const char *id, int x);   /* 设计稿坐标系 */

#endif
