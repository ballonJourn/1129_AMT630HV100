/* 单元测试：proxy/vehicle_bt.c。假后端 + 恶意数据，检查"没有后端 / 后端出错"时界面是否安全。 */
#include <stdio.h>
#include <string.h>
#include "vehicle_bt.h"

static int fails = 0;
#define CHECK(c) do { if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); fails++; } } while (0)

/* ---- 假后端 ---- */
static bool g_state_ok = true, g_music_ok = true, g_call_ok = true;
static int  g_music_cmd = -99, g_call_cmd = -99, g_connect_idx = -99, g_disconnect = 0;
static uint8_t g_paired_n = 2;
static vehicle_bt_state_t g_state; static vehicle_music_t g_music; static vehicle_call_t g_call;

static bool    f_state(vehicle_bt_state_t *o)      { if (g_state_ok) *o = g_state; return g_state_ok; }
static uint8_t f_count(void)                       { return g_paired_n; }
static bool    f_paired(uint8_t i, vehicle_bt_device_t *o)
{ snprintf(o->name, sizeof o->name, "dev%d", i); o->connected = (i == 0); return true; }
static int     f_connect(uint8_t i)                { g_connect_idx = i; return 0; }
static int     f_disconnect(void)                  { g_disconnect++; return 0; }
static bool    f_music(vehicle_music_t *o)         { if (g_music_ok) *o = g_music; return g_music_ok; }
static int     f_music_cmd(vehicle_music_cmd_e c)  { g_music_cmd = c; return 0; }
static bool    f_call(vehicle_call_t *o)           { if (g_call_ok) *o = g_call; return g_call_ok; }
static int     f_call_cmd(vehicle_call_cmd_e c)    { g_call_cmd = c; return 0; }
static const vehicle_bt_backend_t BE = { f_state, f_count, f_paired, f_connect, f_disconnect, f_music, f_music_cmd, f_call, f_call_cmd };

int main(void)
{
    vehicle_bt_state_t st; vehicle_bt_device_t dev; vehicle_music_t mu; vehicle_call_t ca;

    /* 1. 没有后端：全部无效 / -1，输出清零，不崩 */
    vehicle_bt_register_backend(NULL);
    memset(&st, 0xAA, sizeof st); CHECK(!vehicle_bt_get_state(&st) && !st.connected && st.name[0] == 0);
    CHECK(!vehicle_bt_is_connected());
    CHECK(vehicle_bt_paired_count() == 0);
    memset(&dev, 0xAA, sizeof dev); CHECK(!vehicle_bt_get_paired(0, &dev) && dev.name[0] == 0 && !dev.connected);
    CHECK(vehicle_bt_connect(0) == -1 && vehicle_bt_disconnect() == -1);
    memset(&mu, 0xAA, sizeof mu); CHECK(!vehicle_music_get(&mu) && mu.title[0] == 0 && mu.state == VEHICLE_MUSIC_STOPPED);
    CHECK(vehicle_music_cmd(VEHICLE_MUSIC_CMD_NEXT) == -1);
    memset(&ca, 0xAA, sizeof ca); CHECK(!vehicle_call_get(&ca) && ca.state == VEHICLE_CALL_IDLE && ca.number[0] == 0);
    CHECK(vehicle_call_cmd(VEHICLE_CALL_CMD_HANGUP) == -1);
    CHECK(!vehicle_bt_get_state(NULL) && !vehicle_music_get(NULL) && !vehicle_call_get(NULL));   /* out 可为 NULL */

    /* 2. 正常数据（设计稿 3.1 / 3.2 / 2.3 的例子） */
    vehicle_bt_register_backend(&BE);
    memset(&g_state, 0, sizeof g_state); g_state.connected = true; strcpy(g_state.name, "iphone15");
    CHECK(vehicle_bt_get_state(&st) && st.connected && !strcmp(st.name, "iphone15") && vehicle_bt_is_connected());
    CHECK(vehicle_bt_paired_count() == 2);
    CHECK(vehicle_bt_get_paired(0, &dev) && !strcmp(dev.name, "dev0") && dev.connected);
    CHECK(vehicle_bt_get_paired(1, &dev) && !strcmp(dev.name, "dev1") && !dev.connected);
    CHECK(!vehicle_bt_get_paired(2, &dev) && dev.name[0] == 0);                  /* 越界 */
    CHECK(vehicle_bt_connect(1) == 0 && g_connect_idx == 1);
    g_connect_idx = -99; CHECK(vehicle_bt_connect(2) == -1 && g_connect_idx == -99);  /* 越界不进后端 */
    CHECK(vehicle_bt_disconnect() == 0 && g_disconnect == 1);

    memset(&g_music, 0, sizeof g_music); g_music.state = VEHICLE_MUSIC_PLAYING;
    strcpy(g_music.title, "Die For You"); strcpy(g_music.artist, "Justin Bieber"); strcpy(g_music.album, "Justice");
    strcpy(g_music.lyric, "Just know that I would die for you"); g_music.position_s = 30; g_music.duration_s = 200;
    CHECK(vehicle_music_get(&mu) && !strcmp(mu.title, "Die For You") && !strcmp(mu.artist, "Justin Bieber")
          && !strcmp(mu.album, "Justice") && mu.state == VEHICLE_MUSIC_PLAYING && mu.position_s == 30);
    CHECK(vehicle_music_cmd(VEHICLE_MUSIC_CMD_PLAYPAUSE) == 0 && g_music_cmd == VEHICLE_MUSIC_CMD_PLAYPAUSE);
    CHECK(vehicle_music_cmd(VEHICLE_MUSIC_CMD_PREV) == 0 && g_music_cmd == VEHICLE_MUSIC_CMD_PREV);
    g_music_cmd = -99; CHECK(vehicle_music_cmd((vehicle_music_cmd_e)99) == -1 && g_music_cmd == -99);   /* 非法命令不进后端 */

    memset(&g_call, 0, sizeof g_call); g_call.state = VEHICLE_CALL_INCOMING;
    strcpy(g_call.number, "13796112548"); strcpy(g_call.location, "中国 北京");
    CHECK(vehicle_call_get(&ca) && ca.state == VEHICLE_CALL_INCOMING && !strcmp(ca.number, "13796112548") && !strcmp(ca.location, "中国 北京"));
    g_call.state = VEHICLE_CALL_ACTIVE; g_call.duration_s = 2;
    CHECK(vehicle_call_get(&ca) && ca.state == VEHICLE_CALL_ACTIVE && ca.duration_s == 2);
    CHECK(vehicle_call_cmd(VEHICLE_CALL_CMD_ANSWER) == 0 && g_call_cmd == VEHICLE_CALL_CMD_ANSWER);

    /* 3. 挂断后：state=IDLE，但保留最近一次通话时长（设计稿 3.3 显示 00:02） */
    g_call.state = VEHICLE_CALL_IDLE; g_call.last_duration_s = 2; strcpy(g_call.number, "stale");
    CHECK(!vehicle_call_get(&ca) && ca.state == VEHICLE_CALL_IDLE && ca.last_duration_s == 2 && ca.number[0] == 0);

    /* 4. 后端给出异常数据：字符串没结尾、枚举越界、进度超过总时长、列表个数超限 */
    memset(&g_music, 'X', sizeof g_music);                      /* 全是 'X'，没有任何 '\0' */
    g_music.state = (vehicle_music_state_e)77; g_music.position_s = 500; g_music.duration_s = 100;
    CHECK(vehicle_music_get(&mu) && strlen(mu.title) == VEHICLE_BT_TEXT_LEN - 1 && strlen(mu.lyric) == sizeof(mu.lyric) - 1);
    CHECK(mu.state == VEHICLE_MUSIC_STOPPED && mu.position_s == 100);
    memset(&g_call, 'Y', sizeof g_call); g_call.state = (vehicle_call_state_e)42;
    CHECK(!vehicle_call_get(&ca) && ca.state == VEHICLE_CALL_IDLE);   /* 状态非法 -> 当作无通话 */
    memset(&g_state, 'Z', sizeof g_state); g_state.connected = true;
    CHECK(vehicle_bt_get_state(&st) && strlen(st.name) == VEHICLE_BT_TEXT_LEN - 1);
    g_paired_n = 200; CHECK(vehicle_bt_paired_count() == VEHICLE_BT_DEV_MAX);
    CHECK(!vehicle_bt_get_paired(VEHICLE_BT_DEV_MAX, &dev));

    /* 5. 后端返回"无效"：输出清零 */
    g_state_ok = g_music_ok = g_call_ok = false;
    memset(&st, 0xAA, sizeof st); CHECK(!vehicle_bt_get_state(&st) && !st.connected && st.name[0] == 0);
    memset(&mu, 0xAA, sizeof mu); CHECK(!vehicle_music_get(&mu) && mu.title[0] == 0 && mu.duration_s == 0);

    /* 6. 后端的某些回调为 NULL：当作不支持 */
    static const vehicle_bt_backend_t PART = { .get_music = f_music };
    vehicle_bt_register_backend(&PART); g_music_ok = true;
    CHECK(vehicle_music_get(&mu));
    CHECK(vehicle_music_cmd(VEHICLE_MUSIC_CMD_PLAY) == -1 && vehicle_bt_paired_count() == 0 && !vehicle_bt_get_state(&st));
    CHECK(vehicle_call_cmd(VEHICLE_CALL_CMD_HANGUP) == -1 && vehicle_bt_disconnect() == -1);

    printf(fails ? "BT TESTS FAILED: %d\n" : "ALL TESTS PASSED (vehicle_bt)\n", fails);
    return fails != 0;
}
