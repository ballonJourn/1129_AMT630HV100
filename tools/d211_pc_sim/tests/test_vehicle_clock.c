/* 单元测试：proxy/vehicle_clock.c（状态栏时钟）和 proxy/vehicle_modebar.c（P E C S R 高亮规则）。 */
#include <stdio.h>
#include <string.h>
#include "vehicle_clock.h"
#include "vehicle_modebar.h"

static int fails = 0;
#define CHECK(c) do { if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); fails++; } } while (0)

static vehicle_clock_tm_t g_fake;
static bool g_fake_ok;
static bool fake_backend(vehicle_clock_tm_t *o) { if (!g_fake_ok) return false; *o = g_fake; return true; }
static void set(int y, int mo, int d, int h, int mi, int s) { g_fake = (vehicle_clock_tm_t){ y, mo, d, h, mi, s }; g_fake_ok = true; }
static const char *mer(void) { vehicle_clock_tm_t t; static const char *none = "(无)"; if (!vehicle_clock_get(&t)) return none; const char *m = vehicle_clock_meridiem(&t); return m ? m : none; }
static const char *fmt(bool h12) { static char b[32]; vehicle_clock_tm_t t; b[0] = 0; if (vehicle_clock_get(&t)) vehicle_clock_format(b, sizeof b, &t, h12); else vehicle_clock_format(b, sizeof b, NULL, h12); return b; }

int main(void)
{
    vehicle_clock_register_backend(fake_backend);

    /* 24H / 12H 的边界点：0:00、0:59、11:59、12:00、12:59、13:00、23:59（避坑表 92146） */
    set(2026, 12, 4, 0, 0, 0);    CHECK(!strcmp(fmt(false), "00:00")); CHECK(!strcmp(fmt(true), "12:00")); CHECK(!strcmp(mer(), "AM"));
    set(2026, 12, 4, 0, 59, 0);   CHECK(!strcmp(fmt(false), "00:59")); CHECK(!strcmp(fmt(true), "12:59"));
    set(2026, 12, 4, 11, 59, 0);  CHECK(!strcmp(fmt(false), "11:59")); CHECK(!strcmp(fmt(true), "11:59")); CHECK(!strcmp(mer(), "AM"));
    set(2026, 12, 4, 12, 0, 0);   CHECK(!strcmp(fmt(false), "12:00")); CHECK(!strcmp(fmt(true), "12:00")); CHECK(!strcmp(mer(), "PM"));
    set(2026, 12, 4, 12, 59, 0);  CHECK(!strcmp(fmt(true), "12:59"));
    set(2026, 12, 4, 13, 5, 0);   CHECK(!strcmp(fmt(false), "13:05")); CHECK(!strcmp(fmt(true), "1:05"));
    set(2026, 12, 4, 23, 59, 59); CHECK(!strcmp(fmt(false), "23:59")); CHECK(!strcmp(fmt(true), "11:59")); CHECK(!strcmp(mer(), "PM"));

    /* RTC 没设过：驱动起始点 2020-05-20、1970、来源失败 —— 都必须是 "--:--" */
    set(2020, 5, 20, 0, 0, 0);    CHECK(!strcmp(fmt(false), "--:--")); CHECK(!strcmp(fmt(true), "--:--")); CHECK(!strcmp(mer(), "(无)"));   /* 无效时没有 AM/PM */
    set(1970, 1, 1, 0, 0, 0);     CHECK(!strcmp(fmt(false), "--:--"));
    set(2024, 12, 31, 23, 59, 59);CHECK(!strcmp(fmt(false), "--:--"));          /* 刚好低于下限 */
    set(2025, 1, 1, 0, 0, 0);     CHECK(!strcmp(fmt(false), "00:00"));          /* 刚好等于下限 */
    g_fake_ok = false;            CHECK(!strcmp(fmt(false), "--:--"));

    /* 字段越界：不能把乱码时间显示出来 */
    set(2026, 13, 1, 1, 1, 1);    CHECK(!strcmp(fmt(false), "--:--"));
    set(2026, 0, 1, 1, 1, 1);     CHECK(!strcmp(fmt(false), "--:--"));
    set(2026, 6, 31, 1, 1, 1);    CHECK(!strcmp(fmt(false), "--:--"));          /* 6 月没有 31 号 */
    set(2026, 2, 29, 1, 1, 1);    CHECK(!strcmp(fmt(false), "--:--"));          /* 2026 不是闰年 */
    set(2028, 2, 29, 1, 1, 1);    CHECK(!strcmp(fmt(false), "01:01"));          /* 2028 是闰年 */
    set(2100, 1, 1, 1, 1, 1);     CHECK(!strcmp(fmt(false), "--:--"));          /* 超上限 2099 */
    set(2099, 12, 31, 1, 1, 1);   CHECK(!strcmp(fmt(false), "01:01"));          /* 刚好等于上限 */
    set(2026, 1, 1, 24, 0, 0);    CHECK(!strcmp(fmt(false), "--:--"));
    set(2026, 1, 1, -1, 0, 0);    CHECK(!strcmp(fmt(false), "--:--"));
    set(2026, 1, 1, 1, 60, 0);    CHECK(!strcmp(fmt(false), "--:--"));
    set(2026, 1, 1, 1, 1, 60);    CHECK(!strcmp(fmt(false), "--:--"));

    /* 取不到时不能写出参 */
    { vehicle_clock_tm_t t = { 7, 7, 7, 7, 7, 7 }; g_fake_ok = false; CHECK(!vehicle_clock_get(&t)); CHECK(t.year == 7 && t.hour == 7); }
    CHECK(!vehicle_clock_get(NULL));

    /* 缓冲区太小：不越界、一定以 0 结尾 */
    { char b[4] = "zzz"; set(2026, 1, 1, 15, 25, 0); vehicle_clock_tm_t t; vehicle_clock_get(&t);
      vehicle_clock_format(b, sizeof b, &t, false); CHECK(b[3] == 0 && !strncmp(b, "15:", 3));
      vehicle_clock_format(b, 0, &t, false); CHECK(b[0] == '1'); }

    /* 恢复默认来源（time()）：在这台机器上应该能取到合法时间 */
    vehicle_clock_register_backend(NULL);
    { vehicle_clock_tm_t t; CHECK(vehicle_clock_get(&t)); CHECK(vehicle_clock_is_valid(&t)); }

    /* ---- 模式条：挡位优先，其次模式，未知不猜 ---- */
    CHECK(vehicle_modebar_active(3, 0) == MODEBAR_R);          /* R 挡不管模式 */
    CHECK(vehicle_modebar_active(3, 99) == MODEBAR_R);
    CHECK(vehicle_modebar_active(0, 1) == MODEBAR_P);          /* P 挡不管模式 */
    CHECK(vehicle_modebar_active(1, 2) == MODEBAR_P);          /* N(驻车另一编码) 也是 P */
    CHECK(vehicle_modebar_active(2, 0) == MODEBAR_C);          /* D + normal */
    CHECK(vehicle_modebar_active(2, 1) == MODEBAR_E);
    CHECK(vehicle_modebar_active(2, 2) == MODEBAR_S);
    CHECK(vehicle_modebar_active(4, 1) == MODEBAR_E);          /* 挡位无效(GEAR_MAX)时看模式 */
    CHECK(vehicle_modebar_active(-5, 2) == MODEBAR_S);
    CHECK(vehicle_modebar_active(2, 3) == MODEBAR_NONE);       /* 模式越界 */
    CHECK(vehicle_modebar_active(2, -1) == MODEBAR_NONE);
    CHECK(vehicle_modebar_active(2, INT32_MIN) == MODEBAR_NONE);   /* 数据总线的"无数据" */
    CHECK(vehicle_modebar_active(INT32_MIN, INT32_MIN) == MODEBAR_NONE);
    CHECK(vehicle_modebar_active(4, 5) == MODEBAR_NONE);

    printf(fails ? "[clock+modebar] %d 项失败\n" : "[clock+modebar] 全部通过\n", fails);
    return fails ? 1 : 0;
}
