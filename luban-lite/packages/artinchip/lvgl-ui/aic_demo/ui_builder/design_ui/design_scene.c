#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "design_scene.h"
#include "aic_ui.h"
#include "font_list.h"

extern const lv_font_t c_thai_22;

static bool has_thai(const char *s)
{
    for (; s && *s; s++)
        if ((uint8_t)*s == 0xE0 && ((uint8_t)s[1] == 0xB8 || (uint8_t)s[1] == 0xB9))
            return true;
    return false;
}

const lv_font_t *design_font(int size, int style, const char *text)
{
    if (has_thai(text))
        return &c_thai_22;
    const lv_font_t *best = NULL;
    long best_score = 1L << 30;
    for (int i = 0; i < design_font_table_n; i++) {
        const design_font_t *f = &design_font_table[i];
        long score = labs((long)f->size - size) * 4;                    /* 字号差 */
        if ((f->bi & 1) != (style & 1))        score += 4000;         /* 斜体不符最难看 */
        if ((f->bi >> 1) != (style >> 1))      score += 300;          /* 字重 / 字体不符 */
        if (score < best_score) { best_score = score; best = f->font; }
    }
    return best;
}

/* 文字按设计稿的对齐方式放：左对齐固定 x，居中 / 右对齐按框宽算；竖直在框里居中 */
static void place_text(lv_obj_t *l, const sc_item_t *it)
{
    lv_obj_update_layout(l);
    int lw = lv_obj_get_width(l), lh = lv_obj_get_height(l);
    int x = it->x;
    if (it->align == SC_CENTER)      x = it->x + (it->w - lw) / 2;
    else if (it->align == SC_RIGHT)  x = it->x + it->w - lw;
    lv_obj_set_pos(l, x, it->y + (it->h - lh) / 2);
}

static void build_one(lv_obj_t *root, const sc_item_t *it, lv_obj_t **out)
{
    lv_obj_t *o = NULL;
    switch (it->kind) {
    case SC_IMG: {
        char path[200];
        snprintf(path, sizeof path, LVGL_DIR "image/%s", it->src);
        lv_obj_t *parent = root;
        int ox = it->x, oy = it->y;
        if (it->has_clip) {                       /* 裁剪框（可圆角）：图放进去，超出的部分被裁掉 */
            lv_obj_t *c = lv_obj_create(root);
            lv_obj_remove_style_all(c);
            lv_obj_remove_flag(c, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
            lv_obj_set_pos(c, it->cx, it->cy);
            lv_obj_set_size(c, it->cw, it->ch);
            lv_obj_set_style_radius(c, it->cr, 0);
            lv_obj_set_style_clip_corner(c, true, 0);
            parent = c; ox -= it->cx; oy -= it->cy;
        }
        o = lv_image_create(parent);
        lv_image_set_src(o, path);
        lv_obj_set_pos(o, ox, oy);
        if (it->opa != 255) lv_obj_set_style_image_opa(o, it->opa, 0);
        break;
    }
    case SC_RECT:
        o = lv_obj_create(root);
        lv_obj_remove_style_all(o);
        lv_obj_remove_flag(o, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
        lv_obj_set_pos(o, it->x, it->y);
        lv_obj_set_size(o, it->w, it->h);
        lv_obj_set_style_radius(o, it->ellipse ? LV_RADIUS_CIRCLE : it->radius, 0);
        if (it->has_fill) {
            lv_obj_set_style_bg_color(o, lv_color_hex(it->fill), 0);
            if (it->grad_dir) {
                lv_obj_set_style_bg_grad_color(o, lv_color_hex(it->fill2), 0);
                lv_obj_set_style_bg_grad_dir(o, it->grad_dir == 1 ? LV_GRAD_DIR_HOR : LV_GRAD_DIR_VER, 0);
            }
            lv_obj_set_style_bg_opa(o, (uint32_t)it->fill_a * it->opa / 255, 0);
        }
        if (it->has_stroke && it->sw) {
            lv_obj_set_style_border_width(o, it->sw, 0);
            lv_obj_set_style_border_color(o, lv_color_hex(it->stroke), 0);
            lv_obj_set_style_border_opa(o, (uint32_t)it->stroke_a * it->opa / 255, 0);
        }
        break;
    case SC_ARC:      /* 速度弧：270°，左下 135° 顺时针到右下 45°；底轨整段显示，进度只显示指示条 */
        o = lv_arc_create(root);
        lv_obj_remove_style_all(o);
        lv_obj_remove_flag(o, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_set_pos(o, it->x, it->y);
        lv_obj_set_size(o, it->w, it->h);
        lv_arc_set_bg_angles(o, 135, 45);
        lv_arc_set_range(o, 0, 1000);
        lv_arc_set_value(o, 0);
        lv_obj_set_style_arc_width(o, it->sw, LV_PART_MAIN);
        lv_obj_set_style_arc_width(o, it->sw, LV_PART_INDICATOR);
        lv_obj_set_style_arc_rounded(o, false, LV_PART_MAIN);
        lv_obj_set_style_arc_rounded(o, false, LV_PART_INDICATOR);
        if (it->role == SC_ROLE_ARC_TRACK) {
            lv_obj_set_style_arc_color(o, lv_color_hex(it->color), LV_PART_MAIN);
            lv_obj_set_style_arc_opa(o, it->opa, LV_PART_MAIN);
            lv_obj_set_style_arc_opa(o, LV_OPA_TRANSP, LV_PART_INDICATOR);
        } else {
            lv_obj_set_style_arc_opa(o, LV_OPA_TRANSP, LV_PART_MAIN);
            lv_obj_set_style_arc_color(o, lv_color_hex(it->color), LV_PART_INDICATOR);
            lv_obj_set_style_arc_opa(o, it->opa, LV_PART_INDICATOR);
        }
        break;
    case SC_TEXT:
        o = lv_label_create(root);
        lv_label_set_text(o, it->text);
        lv_obj_set_style_text_font(o, design_font(it->size, it->bi, it->text), 0);
        lv_obj_set_style_text_color(o, lv_color_hex(it->color), 0);
        if (it->opa != 255) lv_obj_set_style_text_opa(o, it->opa, 0);
        place_text(o, it);
        break;
    }
    *out = o;
}

void design_scene_build(const sc_page_t *p, lv_obj_t *root, sc_inst_t *inst)
{
    inst->page = p;
    inst->root = root;
    inst->objs = (lv_obj_t **)calloc((size_t)p->n, sizeof(lv_obj_t *));
    for (int i = 0; i < p->n; i++)
        build_one(root, &p->items[i], &inst->objs[i]);
}

void design_scene_free(sc_inst_t *inst)
{
    free(inst->objs);
    inst->objs = NULL;
    inst->page = NULL;
    inst->root = NULL;
}

int design_scene_find_role(const sc_inst_t *inst, int role, int nth)
{
    if (!inst || !inst->page)
        return -1;
    for (int i = 0; i < inst->page->n; i++)
        if (inst->page->items[i].role == role && nth-- == 0)
            return i;
    return -1;
}

int design_scene_index(const sc_inst_t *inst, const char *id)
{
    if (!inst || !inst->page)
        return -1;
    for (int i = 0; i < inst->page->n; i++)
        if (inst->page->items[i].id && !strcmp(inst->page->items[i].id, id))
            return i;
    return -1;
}

lv_obj_t *design_scene_obj(const sc_inst_t *inst, const char *id)
{
    int i = design_scene_index(inst, id);
    return i < 0 ? NULL : inst->objs[i];
}

void design_scene_set_text(const sc_inst_t *inst, const char *id, const char *text)
{
    int i = design_scene_index(inst, id);
    if (i < 0 || inst->page->items[i].kind != SC_TEXT)
        return;
    lv_obj_t *o = inst->objs[i];
    /* 变更检测（做法同 CarCYD widgets.cpp 的 set_text）：文字没变就不碰 LVGL。
     * lv_label_set_text 在 LVGL 9.1 里无条件标脏，每 200ms 的 bind 对 7 个文本全设一遍会整块重绘 */
    const char *cur = lv_label_get_text(o);
    if (cur != NULL && strcmp(cur, text) == 0)
        return;
    lv_label_set_text(o, text);
    lv_obj_set_style_text_font(o, design_font(inst->page->items[i].size, inst->page->items[i].bi, text), 0);
    place_text(o, &inst->page->items[i]);
}

void design_scene_set_visible(const sc_inst_t *inst, const char *id, bool visible)
{
    lv_obj_t *o = design_scene_obj(inst, id);
    if (!o) return;
    if (visible == !lv_obj_has_flag(o, LV_OBJ_FLAG_HIDDEN)) return;   /* 变更检测（CarCYD set_visible） */
    if (visible) lv_obj_remove_flag(o, LV_OBJ_FLAG_HIDDEN);
    else         lv_obj_add_flag(o, LV_OBJ_FLAG_HIDDEN);
}

void design_scene_set_text_color(const sc_inst_t *inst, const char *id, uint32_t rgb)
{
    lv_obj_t *o = design_scene_obj(inst, id);
    if (o && !lv_color_eq(lv_obj_get_style_text_color(o, LV_PART_MAIN), lv_color_hex(rgb)))   /* 变更检测（CarCYD set_text_color） */
        lv_obj_set_style_text_color(o, lv_color_hex(rgb), 0);
}

void design_scene_set_x(const sc_inst_t *inst, const char *id, int x)
{
    lv_obj_t *o = design_scene_obj(inst, id);
    if (o && lv_obj_get_x(o) != x) lv_obj_set_x(o, x);
}

void design_scene_restyle_text(const sc_inst_t *inst, int idx, const sc_item_t *donor)
{
    lv_obj_t *o;
    if (!inst || !inst->objs || !donor || donor->kind != SC_TEXT || idx < 0 || idx >= inst->page->n) return;
    o = inst->objs[idx];
    if (!o || inst->page->items[idx].kind != SC_TEXT) return;
    lv_label_set_text(o, donor->text);
    lv_obj_set_style_text_font(o, design_font(donor->size, donor->bi, donor->text), 0);
    lv_obj_set_style_text_color(o, lv_color_hex(donor->color), 0);
    lv_obj_set_style_text_opa(o, donor->opa, 0);
    place_text(o, donor);
}
