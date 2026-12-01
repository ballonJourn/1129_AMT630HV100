/* 设计稿各页共用的部分：背景、状态栏、dock。 */
#include <stdio.h>
#include "design_page.h"
#include "aic_ui.h"

/* dock 四个标签的焦点图标（设计稿 y=544，x 依次 197 / 377 / 557 / 737，90×56） */
static const char *const focus_icon[DESIGN_DOCK_NUM] = {
    LVGL_IMAGE_PATH(design/dock_connect_p.png),
    LVGL_IMAGE_PATH(design/dock_music_p.png),
    LVGL_IMAGE_PATH(design/dock_settings_p.png),
    LVGL_IMAGE_PATH(design/dock_taiya_p.png),
};

lv_obj_t *design_page_new(void)
{
    lv_obj_t *page = lv_obj_create(NULL);
    lv_obj_remove_style_all(page);
    lv_obj_set_size(page, 1024, 600);
    lv_obj_remove_flag(page, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_bg_color(page, lv_color_hex(0x000000), 0);        /* 背景：黑 -> #00111a */
    lv_obj_set_style_bg_grad_color(page, lv_color_hex(0x00111a), 0);
    lv_obj_set_style_bg_grad_dir(page, LV_GRAD_DIR_VER, 0);
    lv_obj_set_style_bg_main_stop(page, 60, 0);
    lv_obj_set_style_bg_grad_stop(page, 255, 0);
    lv_obj_set_style_bg_opa(page, LV_OPA_COVER, 0);
    return page;
}

void design_chrome_add(lv_obj_t *page, int dock_slot)
{
    lv_obj_t *im;

    im = lv_image_create(page);
    lv_image_set_src(im, LVGL_IMAGE_PATH(design/status_bar_dark.png));
    lv_obj_set_pos(im, 0, 0);

    im = lv_image_create(page);
    lv_image_set_src(im, LVGL_IMAGE_PATH(design/dock_dark.png));
    lv_obj_set_pos(im, 0, 536);

    if (dock_slot >= 0 && dock_slot < DESIGN_DOCK_NUM) {
        im = lv_image_create(page);
        lv_image_set_src(im, focus_icon[dock_slot]);
        lv_obj_set_pos(im, 197 + 180 * dock_slot, 544);
    }
}
