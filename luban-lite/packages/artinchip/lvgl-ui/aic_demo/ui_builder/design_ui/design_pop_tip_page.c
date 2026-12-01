/* pop_tip 弹窗的呈现层（原 1024x600/pop_tip_page.c 的四个接口）。
 * 业务逻辑（CAN 故障位图 / 5s 自动消失 / 优先级）仍在 view/pop_tip_view/pop_tip_manager.c，一行没改；
 * 这里只负责画：设计稿的来电条风格——顶部居中的圆角深色条 + 文案。
 * bg / icon 参数是旧品牌图，已随旧界面删除，这里忽略。 */
#include <string.h>
#include "lvgl.h"
#include "aic_lang.h"

#define BAR_W 420
#define BAR_H 56

static lv_obj_t *bar;
static lv_obj_t *lab;

static void ensure(void)
{
    if (bar)
        return;
    bar = lv_obj_create(lv_layer_top());
    lv_obj_remove_style_all(bar);
    lv_obj_set_size(bar, BAR_W, BAR_H);
    lv_obj_align(bar, LV_ALIGN_TOP_MID, 0, 70);             /* 状态栏下面 */
    lv_obj_remove_flag(bar, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_style_radius(bar, 14, 0);
    lv_obj_set_style_bg_color(bar, lv_color_hex(0x1c2a31), 0);
    lv_obj_set_style_bg_opa(bar, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(bar, 2, 0);
    lv_obj_set_style_border_color(bar, lv_color_hex(0x7fadb9), 0);
    lab = lv_label_create(bar);
    lv_obj_set_style_text_font(lab, aic_get_multi_lang_font(22), 0);
    lv_obj_set_style_text_color(lab, lv_color_hex(0xffffff), 0);
    lv_obj_center(lab);
    lv_obj_add_flag(bar, LV_OBJ_FLAG_HIDDEN);
}

void pop_tip_page_show(const char *bg_src, const char *icon_src, const char *text)
{
    (void)bg_src; (void)icon_src;
    ensure();
    lv_label_set_text(lab, text ? text : "");
    lv_obj_center(lab);
    lv_obj_remove_flag(bar, LV_OBJ_FLAG_HIDDEN);
    lv_obj_move_foreground(bar);
}

void pop_tip_page_set_text(const char *text)
{
    ensure();
    lv_label_set_text(lab, text ? text : "");
    lv_obj_center(lab);
}

void pop_tip_page_hide(void)
{
    if (bar)
        lv_obj_add_flag(bar, LV_OBJ_FLAG_HIDDEN);
}

bool pop_tip_page_is_visible(void)
{
    return bar && !lv_obj_has_flag(bar, LV_OBJ_FLAG_HIDDEN);
}
