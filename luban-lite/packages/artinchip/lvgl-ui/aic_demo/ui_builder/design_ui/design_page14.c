/* 设计稿 1.4「车辆状态」（黑夜）—— 坐标取自 MasterGo 导出（容器 84:5715）。
 *
 * 数据只来自 proxy/vehicle_status.h；无有效数据显示 "--"。
 * 已知简化（等设计确认 / 素材补齐后再做）：
 *  - 数字是正体：设计稿是斜体，现有字库没有斜体
 *  - 汉字标签写死中文：还没接多语言文案表
 *  - 状态栏是整张静态图（时间、READY、图标都在图里），后面要换成动态控件
 *  - 单位恒为公制：英制切换还没接
 *  - dock 是静态图，焦点图标叠在上面
 */
#include <stdio.h>
#include <string.h>
#include "design_page.h"
#include "aic_ui.h"
#include "aic_lang.h"
#include "vehicle_status.h"

#define IMG(rel)   LVGL_IMAGE_PATH(design/rel)

#define COL_LABEL  lv_color_hex(0x1afcfc)   /* 左侧行标题 */
#define COL_UNIT   lv_color_hex(0x9cd3dc)   /* 单位 / 小标题 */
#define COL_VALUE  lv_color_hex(0xffffff)
#define COL_LEAD   lv_color_hex(0x53c0c8)   /* 引线 / 圆点 */
#define REFRESH_MS 500

#define F_TEXT   22   /* 汉字、单位 */
#define F_BIG    41   /* 左侧 / 底栏大数字（设计稿 56 高文本框） */
#define F_TIRE   36   /* 胎压数字（设计稿 47 高文本框） */

/* 一个"数值 + 单位"：refresh 时改文字并重新对位 */
typedef struct {
    lv_obj_t *value;
    lv_obj_t *unit;
    lv_obj_t *anchor;     /* 数值居中参照（NULL 则按 value 现在的 x 左对齐） */
    int       center_x;   /* anchor 模式：数值居中的 x；>=0 有效 */
    char      last[16];
} val_unit_t;

enum { ROW_VOLT, ROW_SOC, ROW_TEMP, ROW_NUM };
enum { TIRE_FRONT, TIRE_RR, TIRE_RL, TIRE_NUM };
enum { SUM_TRIP, SUM_SPEED, SUM_CONS, SUM_NUM };

static lv_obj_t *page;
static lv_timer_t *timer;
static val_unit_t rows[ROW_NUM];
static val_unit_t tires[TIRE_NUM];
static val_unit_t sums[SUM_NUM];

/* 设计稿新增的汉字 / 符号（温次平均能耗前轮右后左℃）不在内置 c_default_22 里，
 * 单独生成了 font_design_22.c（同一个 default.ttf、22px、4bpp），作为后备字库挂在当前语言字体后面。
 * 以后新增文案按同样办法补，或者统一进文案表重新生成 c_default_22。 */
extern const lv_font_t font_design_22;
static lv_font_t f_text22;       /* 当前语言 22 号字体的拷贝，fallback -> f_design22 */
static lv_font_t f_design22;     /* font_design_22 的拷贝，fallback -> 原字体自己的 fallback */

static const lv_font_t *font_of(int sz)
{
    const lv_font_t *base = aic_get_multi_lang_font(sz);
    if (sz != F_TEXT || !base)
        return base;
    if (!f_text22.get_glyph_dsc) {
        memcpy(&f_design22, &font_design_22, sizeof f_design22);
        f_design22.fallback = base->fallback;
        memcpy(&f_text22, base, sizeof f_text22);
        f_text22.fallback = &f_design22;
    }
    return &f_text22;
}

static const lv_font_t *font_num(int sz)
{
    const lv_font_t *f = aic_get_c_font(DEFAULT_TTF, sz);
    return f ? f : font_of(sz);
}

static lv_obj_t *mk_label(lv_obj_t *parent, const char *txt, const lv_font_t *font, lv_color_t col)
{
    lv_obj_t *l = lv_label_create(parent);
    lv_label_set_text(l, txt);
    lv_obj_set_style_text_font(l, font, 0);
    lv_obj_set_style_text_color(l, col, 0);
    return l;
}

static lv_obj_t *mk_img(lv_obj_t *parent, const char *src, int x, int y)
{
    lv_obj_t *im = lv_image_create(parent);
    lv_image_set_src(im, src);
    lv_obj_set_pos(im, x, y);
    return im;
}

static lv_obj_t *mk_box(lv_obj_t *parent, int x, int y, int w, int h)
{
    lv_obj_t *o = lv_obj_create(parent);
    lv_obj_remove_style_all(o);
    lv_obj_set_pos(o, x, y);
    lv_obj_set_size(o, w, h);
    lv_obj_remove_flag(o, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
    return o;
}

/* 数值居中于 center_x（绝对坐标），单位贴在数值右侧；value/unit 的父层是 box */
static void place_value_unit(val_unit_t *vu, lv_obj_t *box)
{
    lv_obj_update_layout(vu->value);
    lv_obj_update_layout(vu->unit);
    int vw = lv_obj_get_width(vu->value);
    int vh = lv_obj_get_height(vu->value);
    int bx = lv_obj_get_x(box);
    int uw = lv_obj_get_width(vu->unit);
    int x = vu->center_x - bx - vw / 2;
    int max_x = (vu->center_x + 152 - 32) - bx - (vw + 3 + uw);   /* 长单位（kWh/100km）不能顶出面板：右边留 32 */
    if (x > max_x)
        x = max_x;
    lv_obj_set_pos(vu->value, x, 0);
    lv_obj_set_pos(vu->unit, x + vw + 3, vh - lv_obj_get_height(vu->unit) - 4);
}

/* 行内数值左对齐版本的对位：value 固定在 x=271，单位跟在右边 */
static void row_place(val_unit_t *vu)
{
    lv_obj_update_layout(vu->value);
    lv_obj_update_layout(vu->unit);
    int vw = lv_obj_get_width(vu->value);
    int vh = lv_obj_get_height(vu->value);
    lv_obj_set_pos(vu->unit, lv_obj_get_x(vu->value) + vw + 3, 8 + vh - lv_obj_get_height(vu->unit) - 4);
}

static void set_vu(val_unit_t *vu, const char *txt)
{
    if (!strcmp(vu->last, txt))
        return;
    snprintf(vu->last, sizeof vu->last, "%s", txt);
    lv_label_set_text(vu->value, txt);
    if (vu->anchor) {
        if (vu->center_x >= 0)
            place_value_unit(vu, vu->anchor);
        else
            row_place(vu);
    }
}

static void fmt_x10(char *o, size_t n, vehicle_val_t v)        /* 73.6 */
{
    if (!v.valid) { snprintf(o, n, "--"); return; }
    int a = v.value < 0 ? -v.value : v.value;
    snprintf(o, n, "%s%d.%d", v.value < 0 ? "-" : "", a / 10, a % 10);
}

static void fmt_x10_int(char *o, size_t n, vehicle_val_t v)    /* 36.0 -> 36 */
{
    if (!v.valid) { snprintf(o, n, "--"); return; }
    snprintf(o, n, "%d", (int)((v.value + (v.value >= 0 ? 5 : -5)) / 10));
}

static void fmt_int(char *o, size_t n, vehicle_val_t v)
{
    if (!v.valid) { snprintf(o, n, "--"); return; }
    snprintf(o, n, "%d", (int)v.value);
}

void design_page14_refresh(void)
{
    vehicle_status_t st;
    char t[16];

    if (!page)
        return;
    vehicle_status_get(&st);

    fmt_x10(t, sizeof t, st.battery_voltage_x10);   set_vu(&rows[ROW_VOLT], t);
    fmt_int(t, sizeof t, st.battery_soc);           set_vu(&rows[ROW_SOC], t);
    fmt_int(t, sizeof t, st.battery_temp);          set_vu(&rows[ROW_TEMP], t);

    fmt_int(t, sizeof t, st.tire_pressure[VEHICLE_STATUS_TIRE_FRONT]);       set_vu(&tires[TIRE_FRONT], t);
    fmt_int(t, sizeof t, st.tire_pressure[VEHICLE_STATUS_TIRE_REAR_RIGHT]);  set_vu(&tires[TIRE_RR], t);
    fmt_int(t, sizeof t, st.tire_pressure[VEHICLE_STATUS_TIRE_REAR_LEFT]);   set_vu(&tires[TIRE_RL], t);

    fmt_x10(t, sizeof t, st.trip_distance_x10);         set_vu(&sums[SUM_TRIP], t);
    fmt_x10_int(t, sizeof t, st.avg_speed_x10);         set_vu(&sums[SUM_SPEED], t);
    fmt_x10(t, sizeof t, st.avg_consumption_x10);       set_vu(&sums[SUM_CONS], t);
}

static void timer_cb(lv_timer_t *tm)
{
    (void)tm;
    design_page14_refresh();
}

/* ---- 左侧三行：图标 + 标题 + 数值/单位 + 下划线 ---- */
static void build_rows(lv_obj_t *parent)
{
    static const struct { const char *icon, *title, *unit; } def[ROW_NUM] = {
        { "icon_battery_v.png", "电池电压", "V"  },
        { "icon_battery.png",   "电量",     "%"  },
        { "icon_temp.png",      "电池温度", "℃" },
    };
    for (int i = 0; i < ROW_NUM; i++) {
        int y0 = 94 + 84 * i;
        char path[96];
        lv_obj_t *box = mk_box(parent, 56, y0, 330, 72);

        snprintf(path, sizeof path, LVGL_IMAGE_PATH(design/%s), def[i].icon);
        mk_img(box, path, 4, 12);                                   /* 设计稿 (60, y0+12) */
        lv_obj_t *t = mk_label(box, def[i].title, font_of(F_TEXT), COL_LABEL);
        lv_obj_set_pos(t, 64, 18);                                  /* (120, y0+18) */

        rows[i].value = mk_label(box, "--", font_num(F_BIG), COL_VALUE);
        rows[i].unit  = mk_label(box, def[i].unit, font_of(F_TEXT), COL_UNIT);
        rows[i].anchor = box;
        rows[i].center_x = -1;
        /* 数值左端对齐到 x=271（设计稿），单位贴在其右 */
        lv_obj_set_pos(rows[i].value, 271 - 56, 8);

        lv_obj_t *ln = mk_box(parent, 56, y0 + 72, 330, 1);         /* 下划线 */
        lv_obj_set_style_bg_color(ln, lv_color_hex(0x61a4a9), 0);
        lv_obj_set_style_bg_opa(ln, LV_OPA_70, 0);
    }
}

/* ---- 摩托图 + 三个轮胎标注 ---- */
static void add_polyline(lv_obj_t *parent, const lv_point_precise_t *pts, uint32_t n, int dot_x, int dot_y)
{
    lv_obj_t *ln = lv_line_create(parent);
    lv_line_set_points(ln, pts, n);
    lv_obj_set_style_line_width(ln, 1, 0);
    lv_obj_set_style_line_color(ln, COL_LEAD, 0);
    lv_obj_t *dot = mk_box(parent, dot_x - 3, dot_y - 3, 6, 6);
    lv_obj_set_style_radius(dot, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(dot, COL_LEAD, 0);
    lv_obj_set_style_bg_opa(dot, LV_OPA_COVER, 0);
}

static void build_tire(lv_obj_t *parent, int idx, const char *name, int cx, int top)
{
    /* 竖排居中：名称 / 数值 / kPa（设计稿文本框 29 / 47 / 28 高） */
    lv_obj_t *box = mk_box(parent, cx - 40, top, 80, 104);
    lv_obj_set_flex_flow(box, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(box, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    mk_label(box, name, font_of(F_TEXT), COL_UNIT);
    tires[idx].value = mk_label(box, "--", font_num(F_TIRE), COL_VALUE);
    tires[idx].unit  = mk_label(box, "kPa", font_of(F_TEXT), COL_UNIT);
    tires[idx].anchor = NULL;
}

static void build_scooter(lv_obj_t *parent)
{
    mk_img(parent, IMG(scooter_1_4.png), 446, 43);

    static const lv_point_precise_t p_front[] = { {506, 307}, {565, 307} };
    static const lv_point_precise_t p_rr[]    = { {843, 231}, {863, 212}, {923, 212} };
    static const lv_point_precise_t p_rl[]    = { {857, 347}, {893, 384}, {953, 384} };
    add_polyline(parent, p_front, 2, 506, 307);
    add_polyline(parent, p_rr, 3, 923, 212);
    add_polyline(parent, p_rl, 3, 953, 384);

    build_tire(parent, TIRE_FRONT, "前轮",   504, 186);   /* 设计稿容器 (470,186) 67 宽 */
    build_tire(parent, TIRE_RR,    "右后轮", 920, 100);   /* (887,100) */
    build_tire(parent, TIRE_RL,    "左后轮", 954, 272);   /* (921,272) */
}

/* ---- 底部汇总面板 ---- */
static void build_summary(lv_obj_t *parent)
{
    static const struct { const char *title, *unit; int dx; } def[SUM_NUM] = {
        { "本次里程", "km",        56 },
        { "平均速度", "km/h",     360 },
        { "平均能耗", "kWh/100km", 664 },
    };
    lv_obj_t *panel = mk_box(parent, 56, 416, 912, 100);
    lv_obj_set_style_radius(panel, 12, 0);
    lv_obj_set_style_bg_color(panel, lv_color_hex(0x172228), 0);
    lv_obj_set_style_bg_grad_color(panel, lv_color_hex(0x28353b), 0);
    lv_obj_set_style_bg_grad_dir(panel, LV_GRAD_DIR_HOR, 0);
    lv_obj_set_style_bg_opa(panel, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(panel, 2, 0);
    lv_obj_set_style_border_color(panel, lv_color_hex(0x7fadb9), 0);
    lv_obj_set_style_border_opa(panel, LV_OPA_COVER, 0);

    for (int i = 0; i < SUM_NUM; i++) {
        lv_obj_t *col = mk_box(parent, def[i].dx, 416, 304, 100);
        lv_obj_t *t = mk_label(col, def[i].title, font_of(F_TEXT), COL_UNIT);
        lv_obj_align(t, LV_ALIGN_TOP_MID, 0, 8);
        lv_obj_t *vbox = mk_box(parent, def[i].dx, 456, 304, 56);   /* 数值行：宽整栏，数值居中；直接挂页面，坐标即绝对坐标 */
        sums[i].value = mk_label(vbox, "--", font_num(F_BIG), COL_VALUE);
        sums[i].unit  = mk_label(vbox, def[i].unit, font_of(F_TEXT), COL_UNIT);
        sums[i].anchor = vbox;
        sums[i].center_x = def[i].dx + 152;
    }
    for (int i = 0; i < 2; i++) {                                /* 竖分隔线 */
        lv_obj_t *d = mk_box(parent, 359 + 304 * i, 438, 2, 56);
        lv_obj_set_style_bg_color(d, lv_color_hex(0x9bb3bb), 0);
        lv_obj_set_style_bg_opa(d, LV_OPA_50, 0);
    }
}

lv_obj_t *design_page14_get(void)
{
    return page;
}

lv_obj_t *design_page14_create(void)
{
    if (page)
        return page;
    memset(rows, 0, sizeof rows);
    memset(tires, 0, sizeof tires);
    memset(sums, 0, sizeof sums);

    page = lv_obj_create(NULL);
    lv_obj_remove_style_all(page);
    lv_obj_set_size(page, 1024, 600);
    lv_obj_remove_flag(page, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_bg_color(page, lv_color_hex(0x000000), 0);        /* 背景：黑 -> #00111a */
    lv_obj_set_style_bg_grad_color(page, lv_color_hex(0x00111a), 0);
    lv_obj_set_style_bg_grad_dir(page, LV_GRAD_DIR_VER, 0);
    lv_obj_set_style_bg_main_stop(page, 60, 0);
    lv_obj_set_style_bg_grad_stop(page, 255, 0);
    lv_obj_set_style_bg_opa(page, LV_OPA_COVER, 0);

    build_rows(page);
    build_scooter(page);
    build_summary(page);
    mk_img(page, IMG(status_bar_dark.png), 0, 0);
    mk_img(page, IMG(dock_dark.png), 0, 536);
    mk_img(page, IMG(dock_taiya_p.png), 737, 544);                      /* 焦点图标：轮胎/车辆状态 */

    for (int i = 0; i < ROW_NUM; i++) row_place(&rows[i]);
    timer = lv_timer_create(timer_cb, REFRESH_MS, NULL);
    design_page14_refresh();
    return page;
}

void design_page14_destroy(void)
{
    if (timer) { lv_timer_delete(timer); timer = NULL; }
    if (page)  { lv_obj_delete(page); page = NULL; }
}
