#include "custom.h"
#include "lvgl.h"
#include "home_view_interface.h"
#include "vehicle_data.h"
#include "home_view_interface.h"
#include "button_manager.h"
#include "logic.h"
#include "window_manager.h"
#include "dev_config.h"
#include "vehicle_volume_audio.h"



#if defined(TOUCH_SCREEN)
/* 触摸屏虚拟按键（画在 lv_layer_top 上，换页不会被盖住）。宏 TOUCH_SCREEN 在 custom.h，默认关闭；
 * 按键走和实体按键同一条路径：button_manager_set_click() -> design_nav_click()。
 *   UP / DOWN / SET / BACK / HOME 五个键，右边缘竖排；短按 = 短按事件，按住 SET / BACK = 长按事件
 *   （长按 SET = 挂断，长按 BACK = 见 design_nav）。最上面的小键盘钮可以把整排收起来 / 展开。
 * 注意：短按用 LV_EVENT_SHORT_CLICKED，不能用 LV_EVENT_CLICKED —— 后者长按松手时也会触发，
 * 长按 SET 会变成「挂断 + 确认」两个动作。长按判定时间用 LVGL 默认值。 */
#define VK_KEY_W    64
#define VK_KEY_H    52
#define VK_GAP      6
#define VK_MARGIN   4          /* 离屏幕右边缘 */
#define VK_NUM      5

typedef struct {
    const char *text;
    click_e     click_short;
    click_e     click_long;    /* CLICK_END = 没有长按 */
} vk_def_t;

static const vk_def_t k_vk_defs[VK_NUM] = {
    { "UP",   CLICK_SHORT_UP,   CLICK_END       },
    { "DOWN", CLICK_SHORT_DOWN, CLICK_END       },
    { "SET",  CLICK_SHORT_SET,  CLICK_LONG_SET  },
    { "BACK", CLICK_SHORT_BACK, CLICK_LONG_BACK },
    { "HOME", CLICK_SHORT_HOME, CLICK_END       },
};

static lv_obj_t *s_vk_panel = NULL;

/* 板子上默认显示；PC 模拟器里可以用环境变量 SIM_NO_VKEYS 关掉（pc_stubs.c 提供同名强符号），
 * 方便截图时不带按键。 */
__attribute__((weak)) int virtual_button_enabled(void)
{
    return 1;
}

static void vk_key_event(lv_event_t *e)
{
    const vk_def_t *d = (const vk_def_t *)lv_event_get_user_data(e);
    lv_event_code_t code = lv_event_get_code(e);

    if (code == LV_EVENT_SHORT_CLICKED) {
        button_manager_set_click(d->click_short);
    } else if (code == LV_EVENT_LONG_PRESSED && d->click_long != CLICK_END) {
        button_manager_set_click(d->click_long);
    }
}

static void vk_toggle_event(lv_event_t *e)
{
    (void)e;
    if (!s_vk_panel)
        return;
    if (lv_obj_has_flag(s_vk_panel, LV_OBJ_FLAG_HIDDEN))
        lv_obj_remove_flag(s_vk_panel, LV_OBJ_FLAG_HIDDEN);
    else
        lv_obj_add_flag(s_vk_panel, LV_OBJ_FLAG_HIDDEN);
}

static lv_obj_t *vk_make_button(lv_obj_t *parent, const char *text, int w, int h)
{
    lv_obj_t *b = lv_button_create(parent);
    lv_obj_set_size(b, w, h);
    lv_obj_set_style_radius(b, 12, 0);
    lv_obj_set_style_bg_color(b, lv_color_hex(0x0b1a2b), 0);
    lv_obj_set_style_bg_opa(b, LV_OPA_60, 0);
    lv_obj_set_style_bg_color(b, lv_color_hex(0x1e88b8), LV_STATE_PRESSED);
    lv_obj_set_style_bg_opa(b, LV_OPA_90, LV_STATE_PRESSED);
    lv_obj_set_style_border_width(b, 1, 0);
    lv_obj_set_style_border_color(b, lv_color_white(), 0);
    lv_obj_set_style_border_opa(b, LV_OPA_40, 0);
    lv_obj_set_style_shadow_width(b, 0, 0);

    lv_obj_t *l = lv_label_create(b);
    lv_label_set_text(l, text);
    lv_obj_set_style_text_font(l, &lv_font_montserrat_16, 0);
    lv_obj_set_style_text_color(l, lv_color_white(), 0);
    lv_obj_center(l);
    return b;
}

void virtual_button_init()
{
    if (s_vk_panel || !virtual_button_enabled())
        return;

    lv_display_t *disp = lv_display_get_default();
    int hor = disp ? (int)lv_display_get_horizontal_resolution(disp) : 1024;
    int ver = disp ? (int)lv_display_get_vertical_resolution(disp)   : 600;
    int x   = hor - VK_MARGIN - VK_KEY_W;
    int h   = VK_NUM * VK_KEY_H + (VK_NUM - 1) * VK_GAP;
    int y0  = (ver - h) / 2;

    /* 面板本身透明、不吃点击，只有按键响应 */
    s_vk_panel = lv_obj_create(lv_layer_top());
    lv_obj_remove_style_all(s_vk_panel);
    lv_obj_set_size(s_vk_panel, VK_KEY_W, h);
    lv_obj_set_pos(s_vk_panel, x, y0);
    lv_obj_remove_flag(s_vk_panel, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);

    for (int i = 0; i < VK_NUM; i++) {
        lv_obj_t *b = vk_make_button(s_vk_panel, k_vk_defs[i].text, VK_KEY_W, VK_KEY_H);
        lv_obj_set_pos(b, 0, i * (VK_KEY_H + VK_GAP));
        lv_obj_add_event_cb(b, vk_key_event, LV_EVENT_SHORT_CLICKED, (void *)&k_vk_defs[i]);
        lv_obj_add_event_cb(b, vk_key_event, LV_EVENT_LONG_PRESSED,  (void *)&k_vk_defs[i]);
    }

    /* 收起 / 展开：放在整排按键上面；按键收起后它还在，不会找不回来 */
    lv_obj_t *t = vk_make_button(lv_layer_top(), LV_SYMBOL_KEYBOARD, VK_KEY_W, 36);
    lv_obj_set_pos(t, x, y0 - VK_GAP - 36);
    lv_obj_add_event_cb(t, vk_toggle_event, LV_EVENT_SHORT_CLICKED, NULL);
}
#endif

void custom_init()
{
    /* 开机动画已提前到 ui_init() 播放，动画播完由 boot_animation_finish_cb()
     * 回调进入 custom_init()，此处不再重复启动动画 */

    /* Add your codes here */
    home_logic_init();

#if MW_AUDIO_ENABLE
    vehicle_volume_audio_register();      /* 音量页接真实音量(mw/audio_manage) */
#endif

}

