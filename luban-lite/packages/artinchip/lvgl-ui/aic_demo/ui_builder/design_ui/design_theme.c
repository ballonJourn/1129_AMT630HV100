#include <string.h>
#include "design_theme.h"
#include "vehicle_argument.h"

static const design_palette_t pal_night = {
    .accent = 0x1afcfc, .normal = 0xffffff, .toggle_off = 0x56666c, .panel_dim = 0x0f7781,
    .bg_top = 0x000000, .bg_bottom = 0x00111a, .bg_main_stop = 60,
};

/* 白天稿：背景是 #e2ecfa -> #d6e4f6（70%）-> #bdd4ec 的竖向渐变（LVGL 只有两端色，顶色保持到 100 再渐变，
 * 中间各点和设计稿整屏图相差 ≤ 6 个色阶）；文字 #102f4d，选中 / 强调 #0485a3 */
static const design_palette_t pal_day = {
    .accent = 0x0485a3, .normal = 0x102f4d, .toggle_off = 0x9db2c6, .panel_dim = 0x32c7e8,   /* 未选中行的边框：panel_focus 以 43% 不透明度画它，叠在白天底色上约等于设计稿的 #98def3 */
    .bg_top = 0xe2ecfa, .bg_bottom = 0xbcd3eb, .bg_main_stop = 100,
};

static design_theme_e cur = DESIGN_THEME_NIGHT;
static bool inited;

design_theme_e design_theme_from_display_mode(uint8_t mode)
{
    return mode == VEHICLE_DISPLAY_MODE_DAY ? DESIGN_THEME_DAY : DESIGN_THEME_NIGHT;
}

bool design_theme_poll(void)
{
    design_theme_e t = design_theme_from_display_mode(vehicle_get_cur_display_mode());
    if (inited && t == cur)
        return false;
    bool changed = inited;       /* 第一次读取只是初始化，页面还没建，不算「变了」*/
    inited = true;
    cur = t;
    return changed;
}

design_theme_e design_theme_get(void)
{
    if (!inited)
        design_theme_poll();
    return cur;
}

const design_palette_t *design_palette_of(design_theme_e t)
{
    return t == DESIGN_THEME_DAY ? &pal_day : &pal_night;
}

const design_palette_t *design_palette(void)
{
    return design_palette_of(design_theme_get());
}

int design_theme_parse(const char *s, uint8_t *mode)
{
    if (!s || !mode)
        return -1;
    if (!strcmp(s, "day") || !strcmp(s, "d") || !strcmp(s, "0"))        *mode = VEHICLE_DISPLAY_MODE_DAY;
    else if (!strcmp(s, "night") || !strcmp(s, "n") || !strcmp(s, "1")) *mode = VEHICLE_DISPLAY_MODE_NIGHT;
    else if (!strcmp(s, "auto") || !strcmp(s, "a") || !strcmp(s, "2"))  *mode = VEHICLE_DISPLAY_MODE_AUTO;
    else
        return -1;
    return 0;
}

const char *design_theme_mode_name(uint8_t mode)
{
    return mode == VEHICLE_DISPLAY_MODE_DAY ? "day" : mode == VEHICLE_DISPLAY_MODE_AUTO ? "auto" : "night";
}
