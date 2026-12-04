/* design_mode_page()：驾驶模式 -> 主页变体名。 */
#include <stdio.h>
#include <string.h>
#include "design_mode.h"

static int fails = 0;
#define CHECK(c) do { if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); fails++; } } while (0)

int main(void)
{
    CHECK(!strcmp(design_mode_page(MODE_ECO),    "home_eco"));
    CHECK(!strcmp(design_mode_page(MODE_SPORT),  "home_sport"));
    CHECK(!strcmp(design_mode_page(MODE_NORMAL), "home_comfort"));
    /* 未知 / 无效的模式值按舒适处理，不能返回 NULL */
    CHECK(!strcmp(design_mode_page(3),  "home_comfort"));
    CHECK(!strcmp(design_mode_page(-1), "home_comfort"));
    CHECK(!strcmp(design_mode_page((int)0x80000000), "home_comfort"));
    if (fails) { printf("%d FAILED (design_mode)\n", fails); return 1; }
    printf("ALL TESTS PASSED (design_mode)\n");
    return 0;
}
