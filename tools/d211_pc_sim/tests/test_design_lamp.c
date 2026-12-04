/* design_lamp_lit()：指示灯显隐的判断。核心约束：数据缺失（INT32_MIN）和 0 一样不亮，只有自检期间才全亮。 */
#include <stdio.h>
#include <stdint.h>
#include "design_lamp.h"

static int fails = 0;
#define CHECK(c) do { if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); fails++; } } while (0)

int main(void)
{
    /* 正常运行：> 0 亮，0 灭，无效值（INT32_MIN）灭，负数灭 */
    CHECK( design_lamp_lit(false, 1));
    CHECK( design_lamp_lit(false, 2));            /* 例如充电器状态、TCS 常亮/闪烁码 */
    CHECK(!design_lamp_lit(false, 0));
    CHECK(!design_lamp_lit(false, INT32_MIN));    /* VEH_INVALID_VALUE：用 "!= 0" 判断会在这里错亮 */
    CHECK(!design_lamp_lit(false, -1));
    /* 自检期间：不管数据是什么都亮（灯检） */
    CHECK( design_lamp_lit(true, 0));
    CHECK( design_lamp_lit(true, INT32_MIN));
    CHECK( design_lamp_lit(true, 1));
    if (fails) { printf("%d FAILED (design_lamp)\n", fails); return 1; }
    printf("ALL TESTS PASSED (design_lamp)\n");
    return 0;
}
