/* mw/key_module/key_inject.c 的测试：名字到事件码的映射，必须和 button_manager_event() 里认的事件一致。 */
#include <stdio.h>
#include <string.h>
#include "key_inject.h"
#include "key_common.h"

static int fails = 0;
#define CHECK(c) do { if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); fails++; } } while (0)

static int ev(const char *n)
{
    uint8_t e = 0xFF;
    return key_inject_parse(n, &e) == 0 ? (int)e : -1;
}

int main(void)
{
    /* 每个界面按键都有对应事件码，和 button_manager.c 的 switch 一一对应 */
    CHECK(ev("up")    == UP_KEY_SHORT_PR);
    CHECK(ev("down")  == MODE_KEY_SHORT_PR);
    CHECK(ev("set")   == SET_KEY_SHORT_PR);
    CHECK(ev("back")  == BACK_KEY_SHORT_PR);
    CHECK(ev("home")  == HOME_KEY_SHORT_PR);
    CHECK(ev("setl")  == SET_KEY_LONG_PR);
    CHECK(ev("backl") == BACK_KEY_LONG_PR);
    /* 别名与大小写 */
    CHECK(ev("mode") == MODE_KEY_SHORT_PR);
    CHECK(ev("enter") == SET_KEY_SHORT_PR && ev("OK") == SET_KEY_SHORT_PR);
    CHECK(ev("UP") == UP_KEY_SHORT_PR && ev("Back") == BACK_KEY_SHORT_PR);
    /* 不认识的名字：返回 -1，且不写输出 */
    uint8_t e = 0x5A;
    CHECK(key_inject_parse("", &e) == -1 && e == 0x5A);
    CHECK(key_inject_parse("upp", &e) == -1 && e == 0x5A);
    CHECK(key_inject_parse("u", &e) == -1 && e == 0x5A);
    CHECK(key_inject_parse("set ", &e) == -1 && e == 0x5A);
    CHECK(key_inject_parse(NULL, &e) == -1);
    CHECK(key_inject_parse("up", NULL) == -1);
    CHECK(strstr(key_inject_usage(), "hmi_key") != NULL);
    if (fails) { printf("%d FAILED (key_inject)\n", fails); return 1; }
    printf("ALL TESTS PASSED (key_inject)\n");
    return 0;
}
