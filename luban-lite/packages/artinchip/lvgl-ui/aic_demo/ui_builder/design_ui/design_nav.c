/* 设计稿页面之间的切换：dock 四个标签 = 四个页面。
 * 现在只有「车辆状态」做完了，其余先放占位页（英文，等对应设计稿页面做出来再替换）。 */
#include <stdio.h>
#include "design_page.h"
#include "aic_lang.h"

typedef struct {
    const char *name;                 /* 占位页显示的名字 */
    lv_obj_t *(*create)(void);        /* NULL = 占位页 */
    void (*destroy)(void);
} nav_page_t;

static const nav_page_t pages[DESIGN_DOCK_NUM] = {
    [DESIGN_DOCK_CONNECT]  = { "Phone link",   NULL, NULL },
    [DESIGN_DOCK_MUSIC]    = { "Music",        NULL, NULL },
    [DESIGN_DOCK_SETTINGS] = { "Settings",     NULL, NULL },
    [DESIGN_DOCK_STATUS]   = { "Vehicle status", design_page14_create, design_page14_destroy },
};

static int cur = -1;
static lv_obj_t *cur_obj;

static lv_obj_t *stub_create(int idx)
{
    lv_obj_t *page = design_page_new();
    design_chrome_add(page, idx);
    lv_obj_t *l = lv_label_create(page);
    lv_label_set_text_fmt(l, "%s\n(not built yet)", pages[idx].name);
    lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_font(l, aic_get_multi_lang_font(22), 0);
    lv_obj_set_style_text_color(l, lv_color_hex(0x9cd3dc), 0);
    lv_obj_center(l);
    return page;
}

void design_nav_goto(int idx)
{
    if (idx < 0 || idx >= DESIGN_DOCK_NUM || idx == cur)
        return;
    int old = cur;
    lv_obj_t *old_obj = cur_obj;

    cur_obj = pages[idx].create ? pages[idx].create() : stub_create(idx);
    cur = idx;
    lv_scr_load(cur_obj);
    if (old >= 0) {                       /* 先切屏再删旧页 */
        if (pages[old].destroy) pages[old].destroy();
        else lv_obj_delete(old_obj);
    }
    fprintf(stderr, "[design] page -> %d (%s)\n", idx, pages[idx].name);
}

void design_nav_start(void)
{
    design_nav_goto(DESIGN_DOCK_STATUS);
}

bool design_nav_active(void)
{
    return cur >= 0 && lv_screen_active() == cur_obj;
}

void design_nav_prev(void)
{
    design_nav_goto((cur + DESIGN_DOCK_NUM - 1) % DESIGN_DOCK_NUM);
}

void design_nav_next(void)
{
    design_nav_goto((cur + 1) % DESIGN_DOCK_NUM);
}

void design_nav_home(void)
{
    design_nav_goto(DESIGN_DOCK_STATUS);
}
