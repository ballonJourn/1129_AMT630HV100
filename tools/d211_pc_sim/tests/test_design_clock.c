/* design_clock_text()（状态栏时钟文字）和 vehicle_get_time()（时间来源）的测试。 */
#include <stdio.h>
#include <string.h>
#include "design_clock.h"
#include "vehicle_time.h"

static int fails = 0;
#define CHECK(c) do { if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); fails++; } } while (0)

static const char *txt(bool valid, int h, int m, bool f24)
{
    static char b[16];
    design_clock_text(b, sizeof b, valid, h, m, f24);
    return b;
}

int main(void)
{
    /* 24 小时制：原样显示，午夜 00:00 是有效时间，不能显示成 --:-- */
    CHECK(!strcmp(txt(true, 15, 25, true), "15:25"));
    CHECK(!strcmp(txt(true, 0, 0, true),   "00:00"));
    CHECK(!strcmp(txt(true, 9, 5, true),   "09:05"));
    CHECK(!strcmp(txt(true, 23, 59, true), "23:59"));
    /* 12 小时制：0 点和 12 点都显示 12，下午减 12 */
    CHECK(!strcmp(txt(true, 0, 0, false),   "12:00"));
    CHECK(!strcmp(txt(true, 12, 0, false),  "12:00"));
    CHECK(!strcmp(txt(true, 13, 5, false),  "01:05"));
    CHECK(!strcmp(txt(true, 23, 59, false), "11:59"));
    CHECK(!strcmp(txt(true, 1, 30, false),  "01:30"));
    /* 无效时间，或者数值越界：--:-- */
    CHECK(!strcmp(txt(false, 15, 25, true), "--:--"));
    CHECK(!strcmp(txt(true, 24, 0, true),   "--:--"));
    CHECK(!strcmp(txt(true, -1, 0, true),   "--:--"));
    CHECK(!strcmp(txt(true, 10, 60, true),  "--:--"));
    /* 时间来源：测试覆盖值 / 强制无效 / 恢复读系统时间 */
    int h = -1, m = -1;
    vehicle_time_test_set(7, 8);
    CHECK(vehicle_get_time(&h, &m) && h == 7 && m == 8);
    vehicle_time_test_set(0, 0);
    CHECK(vehicle_get_time(&h, &m) && h == 0 && m == 0);       /* 午夜也是有效的 */
    vehicle_time_test_set(-2, 0);
    h = 55; m = 55;
    CHECK(!vehicle_get_time(&h, &m));
    vehicle_time_test_set(-1, 0);
    bool ok = vehicle_get_time(&h, &m);                         /* 主机时间有效：时分在范围内 */
    CHECK(ok && h >= 0 && h <= 23 && m >= 0 && m <= 59);
    CHECK(!vehicle_get_time(NULL, &m) && !vehicle_get_time(&h, NULL));
    if (fails) { printf("%d FAILED (design_clock)\n", fails); return 1; }
    printf("ALL TESTS PASSED (design_clock)\n");
    return 0;
}
