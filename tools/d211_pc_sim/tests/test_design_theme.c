/* design_theme：串口参数解析、中间层显示模式 -> 主题、主题变化检测、两套调色板。 */
#include <stdio.h>
#include <string.h>
#include "design_theme.h"
#include "vehicle_argument.h"

static uint8_t stub_mode = VEHICLE_DISPLAY_MODE_NIGHT;
uint8_t vehicle_get_cur_display_mode(void) { return stub_mode; }

static int fails = 0;
#define CHECK(c) do { if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); fails++; } } while (0)

int main(void)
{
    uint8_t m = 99;

    /* hmi_theme 的参数 */
    CHECK(design_theme_parse("day", &m) == 0 && m == VEHICLE_DISPLAY_MODE_DAY);
    CHECK(design_theme_parse("night", &m) == 0 && m == VEHICLE_DISPLAY_MODE_NIGHT);
    CHECK(design_theme_parse("auto", &m) == 0 && m == VEHICLE_DISPLAY_MODE_AUTO);
    CHECK(design_theme_parse("d", &m) == 0 && m == VEHICLE_DISPLAY_MODE_DAY);
    CHECK(design_theme_parse("2", &m) == 0 && m == VEHICLE_DISPLAY_MODE_AUTO);
    m = 99;
    CHECK(design_theme_parse("Day", &m) != 0 && m == 99);      /* 区分大小写，认不得就不改 */
    CHECK(design_theme_parse("", &m) != 0);
    CHECK(design_theme_parse(NULL, &m) != 0);
    CHECK(design_theme_parse("day", NULL) != 0);
    CHECK(!strcmp(design_theme_mode_name(VEHICLE_DISPLAY_MODE_DAY), "day"));
    CHECK(!strcmp(design_theme_mode_name(VEHICLE_DISPLAY_MODE_AUTO), "auto"));
    CHECK(!strcmp(design_theme_mode_name(77), "night"));

    /* 模式 -> 主题：自动没有解析成实际模式时按黑夜（和现在的外观一致） */
    CHECK(design_theme_from_display_mode(VEHICLE_DISPLAY_MODE_DAY) == DESIGN_THEME_DAY);
    CHECK(design_theme_from_display_mode(VEHICLE_DISPLAY_MODE_NIGHT) == DESIGN_THEME_NIGHT);
    CHECK(design_theme_from_display_mode(VEHICLE_DISPLAY_MODE_AUTO) == DESIGN_THEME_NIGHT);

    /* 第一次读取只是初始化，不算变化；之后变了才返回 true，且只返回一次 */
    stub_mode = VEHICLE_DISPLAY_MODE_DAY;
    CHECK(design_theme_get() == DESIGN_THEME_DAY);
    CHECK(!design_theme_poll());
    stub_mode = VEHICLE_DISPLAY_MODE_NIGHT;
    CHECK(design_theme_poll());
    CHECK(design_theme_get() == DESIGN_THEME_NIGHT);
    CHECK(!design_theme_poll());
    stub_mode = VEHICLE_DISPLAY_MODE_DAY;
    CHECK(design_theme_poll() && design_theme_get() == DESIGN_THEME_DAY);

    /* 调色板：白天深色字浅色底，黑夜白字深色底；两套都不能留空 */
    const design_palette_t *d = design_palette_of(DESIGN_THEME_DAY), *n = design_palette_of(DESIGN_THEME_NIGHT);
    CHECK(d != n && design_palette() == d);
    CHECK(d->normal == 0x102f4d && d->accent == 0x0485a3);
    CHECK(n->normal == 0xffffff && n->accent == 0x1afcfc);
    CHECK(d->bg_top == 0xe2ecfa && n->bg_top == 0x000000);
    CHECK(d->toggle_off != d->accent && n->toggle_off != n->accent);

    if (fails) { printf("%d FAILED (design_theme)\n", fails); return 1; }
    printf("ALL TESTS PASSED (design_theme)\n");
    return 0;
}
