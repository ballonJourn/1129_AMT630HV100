/* 设计稿各页共用的背景。 */
#include "design_page.h"
#include "design_theme.h"

lv_obj_t *design_page_new(void)
{
    lv_obj_t *page = lv_obj_create(NULL);
    lv_obj_remove_style_all(page);
    lv_obj_set_size(page, 1024, 600);
    lv_obj_remove_flag(page, LV_OBJ_FLAG_SCROLLABLE);
    const design_palette_t *pal = design_palette();                    /* 背景：黑夜 黑 -> #00111a，白天 #e2ecfa -> #bcd3eb */
    lv_obj_set_style_bg_color(page, lv_color_hex(pal->bg_top), 0);
    lv_obj_set_style_bg_grad_color(page, lv_color_hex(pal->bg_bottom), 0);
    lv_obj_set_style_bg_grad_dir(page, LV_GRAD_DIR_VER, 0);
    lv_obj_set_style_bg_main_stop(page, pal->bg_main_stop, 0);
    lv_obj_set_style_bg_grad_stop(page, 255, 0);
    lv_obj_set_style_bg_opa(page, LV_OPA_COVER, 0);
    return page;
}
