/* PC 模拟器的蓝牙演示后端：通过 vehicle_bt_register_backend() 注册，验证 proxy/vehicle_bt 接口。
 * 仅模拟器使用，产品构建不含本文件。演示动作见 sim_bt_demo_action()。 */
#include <stdio.h>
#include <string.h>
#include <time.h>
#include "vehicle_bt.h"

static struct {
    bool     connected;          /* 手机是否连接 */
    int      cur;                /* 当前连着的是第几个已配对设备 */
    int      playing;            /* 1 播放 / 0 暂停 */
    int      call;               /* vehicle_call_state_e */
    time_t   call_start;
    uint32_t last_duration;
    int      track;
} g;

static const struct { const char *title, *artist, *album, *lyric; } TRACKS[] = {
    { "Die For You", "Justin Bieber", "Justice", "Just know that I would die for you" },
    { "Starboy",     "The Weeknd",    "Starboy", "Look what you've done" },
};
#define NTRACK ((int)(sizeof TRACKS / sizeof TRACKS[0]))
static const char *PAIRED[] = { "iphone15", "iphone16" };

static uint32_t call_secs(void) { return g.call == VEHICLE_CALL_ACTIVE ? (uint32_t)(time(NULL) - g.call_start) : 0; }

static bool be_state(vehicle_bt_state_t *o) { o->connected = g.connected; if (g.connected) snprintf(o->name, sizeof o->name, "%s", PAIRED[g.cur]); return true; }
static uint8_t be_count(void) { return 2; }
static bool be_paired(uint8_t i, vehicle_bt_device_t *o) { snprintf(o->name, sizeof o->name, "%s", PAIRED[i]); o->connected = g.connected && i == g.cur; return true; }
static int be_connect(uint8_t i) { g.connected = true; g.cur = i; return 0; }      /* 演示：连哪个就是哪个（同一时间只连一个） */
static int be_disconnect(void) { g.connected = false; return 0; }
static bool be_music(vehicle_music_t *o)
{
    if (!g.connected) return false;
    o->state = g.playing ? VEHICLE_MUSIC_PLAYING : VEHICLE_MUSIC_PAUSED;
    snprintf(o->title, sizeof o->title, "%s", TRACKS[g.track].title);
    snprintf(o->artist, sizeof o->artist, "%s", TRACKS[g.track].artist);
    snprintf(o->album, sizeof o->album, "%s", TRACKS[g.track].album);
    snprintf(o->lyric, sizeof o->lyric, "%s", TRACKS[g.track].lyric);
    o->duration_s = 200; o->position_s = 30;
    return true;
}
static int be_music_cmd(vehicle_music_cmd_e c)
{
    if (!g.connected) return -1;
    switch (c) {
    case VEHICLE_MUSIC_CMD_PLAYPAUSE: g.playing = !g.playing; fprintf(stderr, "[sim] music cmd PLAYPAUSE -> playing=%d\n", g.playing); break;
    case VEHICLE_MUSIC_CMD_PLAY: g.playing = 1; break;
    case VEHICLE_MUSIC_CMD_PAUSE: g.playing = 0; break;
    case VEHICLE_MUSIC_CMD_NEXT: g.track = (g.track + 1) % NTRACK; break;
    case VEHICLE_MUSIC_CMD_PREV: g.track = (g.track + NTRACK - 1) % NTRACK; break;
    }
    return 0;
}
static bool be_call(vehicle_call_t *o)
{
    o->last_duration_s = g.last_duration;
    if (g.call == VEHICLE_CALL_IDLE) return true;
    o->state = (vehicle_call_state_e)g.call;
    snprintf(o->number, sizeof o->number, "13796112548");
    snprintf(o->location, sizeof o->location, "中国 北京");
    o->duration_s = call_secs();
    return true;
}
static int be_call_cmd(vehicle_call_cmd_e c)
{
    fprintf(stderr, "[sim] call cmd %s (state=%d)\n", c == VEHICLE_CALL_CMD_ANSWER ? "ANSWER" : c == VEHICLE_CALL_CMD_HANGUP ? "HANGUP" : "OTHER", (int)g.call);
    if (c == VEHICLE_CALL_CMD_ANSWER && g.call == VEHICLE_CALL_INCOMING) { g.call = VEHICLE_CALL_ACTIVE; g.call_start = time(NULL); return 0; }
    if (c == VEHICLE_CALL_CMD_HANGUP && g.call != VEHICLE_CALL_IDLE) { g.last_duration = call_secs(); g.call = VEHICLE_CALL_IDLE; return 0; }
    return -1;
}

static const vehicle_bt_backend_t BE = { be_state, be_count, be_paired, be_connect, be_disconnect, be_music, be_music_cmd, be_call, be_call_cmd };

void sim_bt_demo_init(void) { g.connected = true; g.playing = 1; vehicle_bt_register_backend(&BE); }

/* 演示动作：来自脚本 / 网页按钮。返回 0 已处理 */
int sim_bt_demo_action(const char *a)
{
    if (!strcmp(a, "CALL_IN"))        { g.call = VEHICLE_CALL_INCOMING; return 0; }
    if (!strcmp(a, "CALL_ANSWER"))    return vehicle_call_cmd(VEHICLE_CALL_CMD_ANSWER);
    if (!strcmp(a, "CALL_HANGUP"))    return vehicle_call_cmd(VEHICLE_CALL_CMD_HANGUP);
    if (!strcmp(a, "MUSIC_PLAYPAUSE")) return vehicle_music_cmd(VEHICLE_MUSIC_CMD_PLAYPAUSE);
    if (!strcmp(a, "MUSIC_NEXT"))     return vehicle_music_cmd(VEHICLE_MUSIC_CMD_NEXT);
    if (!strcmp(a, "BT_TOGGLE"))      return g.connected ? vehicle_bt_disconnect() : vehicle_bt_connect((uint8_t)g.cur);
    return -1;
}
