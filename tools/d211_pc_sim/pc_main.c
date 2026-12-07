/* PC host for the D211 LVGL v9.1 UI (ui_builder). Not part of the product.
 *
 * Keyboard (maps to the cluster buttons, see view/button_manager.c):
 *   Up       -> UP key            Down   -> MODE key (acts as "down" in the UI)
 *   Enter/Space -> SET key        Backspace/Esc -> BACK key      H -> HOME key
 *   Holding SET or BACK for >= 600 ms gives the LONG press event.
 *   F5 -> screenshot to /tmp/sim_key_shot.png-ready raw file (see SIM_SHOT_DIR)
 *
 * Scripted run (headless friendly), env SIM_SCRIPT="ms:ACTION,ms:ACTION,..." with ACTION one of
 *   UP DOWN SET SETL BACK BACKL HOME  or  SHOT=<name>   (writes $SIM_SHOT_DIR/<name>.raw)
 *   SPEED=<n>  sets the demo speed;  PAGE=<name> shows one design page (debug);   and  EXIT
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <SDL2/SDL.h>
#include "lvgl.h"
#include "ui_init.h"
#include "key_common.h"
#include "vehicle_param.h"
#include "vehicle_time.h"
#include "vehicle_argument.h"
#include "vehicle_status.h"
#include "vehicle_bt.h"
#include "window_manager.h"
#include "design_page.h"
#include "audio_manage.h"

/* 网页点击转发（和 pc_web.c 同一个宏，默认开；WEB_POINTER=0 bash build.sh 关）。用法见 README「网页模式」 */
#ifndef SIM_WEB_POINTER
#define SIM_WEB_POINTER 1
#endif

extern void sim_demo_data_init(void);
extern void sim_audio_init(void);
extern void sim_audio_pump(void);
extern void sim_bt_demo_init(void);
extern void sim_settings_demo_init(void);
extern int  sim_bt_demo_action(const char *a);
extern int usr_param_init(void);
extern int mile_param_init(void);
extern void *g_sim_key_event_cb;           /* pc_stubs.c: set by set_key_event_cb() */

/* ---- web viewer (pc_web.c) ---- */
extern int  sim_web_start(int port);
extern int  sim_web_wants_frame(void);
extern int  sim_web_pop(char *name, int *down, int *speed);
extern void sim_web_publish(const uint16_t *fb, const char *state);

/* 把 vehicle_status 的一个量格式化成字符串：有效则 "123"/"12.3"，无效 "--"。div10=1 表示 ×10 的值 */
static void fmt_val(char *o, size_t n, vehicle_val_t v, int div10)
{
    if (!v.valid) { snprintf(o, n, "--"); return; }
    if (div10) snprintf(o, n, "%d.%d", (int)(v.value / 10), (int)(v.value < 0 ? -v.value : v.value) % 10);
    else       snprintf(o, n, "%d", (int)v.value);
}

/* 设计稿 1.4 接口的当前取值（调试显示用，不是界面） */
static void status_str(char *out, size_t n)
{
    vehicle_status_t st; char a[16], b[16], c[16], f[16], rr[16], rl[16], t[16], sp[16], co[16];
    vehicle_status_get(&st);
    fmt_val(a, sizeof a, st.battery_voltage_x10, 1); fmt_val(b, sizeof b, st.battery_soc, 0);
    fmt_val(c, sizeof c, st.battery_temp, 0);
    fmt_val(f, sizeof f, st.tire_pressure[VEHICLE_STATUS_TIRE_FRONT], 0);
    fmt_val(rr, sizeof rr, st.tire_pressure[VEHICLE_STATUS_TIRE_REAR_RIGHT], 0);
    fmt_val(rl, sizeof rl, st.tire_pressure[VEHICLE_STATUS_TIRE_REAR_LEFT], 0);
    fmt_val(t, sizeof t, st.trip_distance_x10, 1); fmt_val(sp, sizeof sp, st.avg_speed_x10, 1);
    fmt_val(co, sizeof co, st.avg_consumption_x10, 1);
    snprintf(out, n, "[1.4] bat=%sV soc=%s%% temp=%sC tire F/RR/RL=%s/%s/%s kPa trip=%skm avg=%skm/h cons=%s",
             a, b, c, f, rr, rl, t, sp, co);
}

/* 蓝牙接口（连接 / 音乐 / 通话）的当前取值（调试显示用） */
static void bt_str(char *out, size_t n)
{
    vehicle_bt_state_t bs; vehicle_music_t mu; vehicle_call_t ca;
    static const char *MS[] = { "stopped", "playing", "paused" }, *CS[] = { "idle", "incoming", "outgoing", "active" };
    char music[160] = "--", call[160];
    bool conn = vehicle_bt_get_state(&bs) && bs.connected;
    if (vehicle_music_get(&mu))
        snprintf(music, sizeof music, "%s - %s · %s [%s] \"%s\"", mu.title, mu.artist, mu.album, MS[mu.state], mu.lyric);
    vehicle_call_get(&ca);
    snprintf(call, sizeof call, "%s%s%s num=%s loc=%s dur=%us last=%us", CS[ca.state], "", "", ca.number[0] ? ca.number : "--",
             ca.location[0] ? ca.location : "--", (unsigned)ca.duration_s, (unsigned)ca.last_duration_s);
    snprintf(out, n, "[bt] %s%s | music: %s | call: %s", conn ? "connected:" : "disconnected", conn ? bs.name : "", music, call);
}

static void state_str(char *out, size_t n)
{
    char st[300], bt[420];
    status_str(st, sizeof st);
    bt_str(bt, sizeof bt);
    snprintf(out, n, "window=%d | %s | %s", (int)window_manager_get(), st, bt);
}

static void log_state(const char *tag)
{
    { char st[300]; status_str(st, sizeof st); fprintf(stderr, "[sim] status(%s): %s\n", tag, st); }
    fprintf(stderr, "[sim] state(%s): window=%d\n", tag, (int)window_manager_get());
}

/* 按键走和板子一样的路径：key 回调 -> button_manager（防抖 / 长短按）-> design_nav_click */
static void send_key(uint8_t ev)
{
    log_state("before key");
    if (!g_sim_key_event_cb) { fprintf(stderr, "[sim] key 0x%02x dropped (no key callback yet)\n", ev); return; }
    ((void (*)(uint8_t))g_sim_key_event_cb)(ev);
    fprintf(stderr, "[sim] key event 0x%02x\n", ev);
}

/* 截整个显示：当前屏幕 + 顶层（lv_layer_top：提示条、故障弹窗等都画在这一层）。
 * 只截 lv_screen_active() 会漏掉顶层，页面上的提示看不到。 */
static lv_draw_buf_t *snapshot_all(void)
{
    lv_draw_buf_t *base = lv_snapshot_take(lv_screen_active(), LV_COLOR_FORMAT_ARGB8888);
    if (!base) return NULL;
    lv_draw_buf_t *top = lv_snapshot_take(lv_layer_top(), LV_COLOR_FORMAT_ARGB8888);
    if (top && top->header.w == base->header.w && top->header.h == base->header.h) {
        for (uint32_t y = 0; y < base->header.h; y++) {
            uint8_t *b = (uint8_t *)base->data + (size_t)y * base->header.stride;
            const uint8_t *t = (const uint8_t *)top->data + (size_t)y * top->header.stride;
            for (uint32_t x = 0; x < base->header.w; x++, b += 4, t += 4) {
                unsigned a = t[3];
                if (!a) continue;
                for (int c = 0; c < 3; c++) b[c] = (uint8_t)((t[c] * a + b[c] * (255 - a)) / 255);
            }
        }
    }
    if (top) lv_draw_buf_destroy(top);
    return base;
}

static void save_shot_raw(const char *path)
{
    lv_draw_buf_t *s = snapshot_all();
    if (!s) { fprintf(stderr, "snapshot failed\n"); return; }
    FILE *f = fopen(path, "wb");
    if (!f) { perror("fopen"); lv_draw_buf_destroy(s); return; }
    uint32_t w = s->header.w, h = s->header.h, stride = s->header.stride;
    fwrite(&w, 4, 1, f); fwrite(&h, 4, 1, f); fwrite(&stride, 4, 1, f);
    fwrite(s->data, 1, (size_t)stride * h, f);
    fclose(f); lv_draw_buf_destroy(s);
    fprintf(stderr, "[sim] screenshot %ux%u -> %s\n", w, h, path);
}

/* ---- keyboard -> key events (short / long on release) ---- */
static uint32_t g_down_ms[SDL_NUM_SCANCODES];
static int key_to_events(SDL_Keycode k, uint8_t *shortev, uint8_t *longev)
{
    switch (k) {
    case SDLK_UP:        *shortev = UP_KEY_SHORT_PR;   *longev = UP_KEY_LONG_PR;   return 1;
    case SDLK_DOWN:      *shortev = MODE_KEY_SHORT_PR; *longev = MODE_KEY_LONG_PR; return 1;
    case SDLK_RETURN: case SDLK_SPACE:
                         *shortev = SET_KEY_SHORT_PR;  *longev = SET_KEY_LONG_PR;  return 1;
    case SDLK_BACKSPACE: case SDLK_ESCAPE:
                         *shortev = BACK_KEY_SHORT_PR; *longev = BACK_KEY_LONG_PR; return 1;
    case SDLK_h:         *shortev = HOME_KEY_SHORT_PR; *longev = HOME_KEY_SHORT_PR; return 1;
    }
    return 0;
}
static int kbd_watch(void *ud, SDL_Event *e)
{
    (void)ud;
    uint8_t se, le;
    if (e->type == SDL_KEYDOWN && !e->key.repeat && key_to_events(e->key.keysym.sym, &se, &le))
        g_down_ms[e->key.keysym.scancode] = SDL_GetTicks();
    else if (e->type == SDL_KEYUP && key_to_events(e->key.keysym.sym, &se, &le)) {
        uint32_t held = SDL_GetTicks() - g_down_ms[e->key.keysym.scancode];
        send_key(held >= 600 ? le : se);
    }
    return 0;
}

static void web_capture(void)
{
    static uint16_t fb[1024 * 600];
    lv_draw_buf_t *snap = snapshot_all();
    if (!snap) return;
    uint32_t w = snap->header.w, h = snap->header.h, stride = snap->header.stride;
    if (w == 1024 && h == 600) {
        for (uint32_t y = 0; y < h; y++) {
            const uint8_t *p = (const uint8_t *)snap->data + (size_t)y * stride;
            for (uint32_t x = 0; x < w; x++, p += 4)
                fb[y * w + x] = (uint16_t)(((p[2] & 0xF8) << 8) | ((p[1] & 0xFC) << 3) | (p[0] >> 3));
        }
        char st[900]; state_str(st, sizeof st);
        sim_web_publish(fb, st);
    }
    lv_draw_buf_destroy(snap);
}

/* ---- 注入式指针：和 SDL 鼠标并存，都是 LVGL 的指针输入设备 ----
 * 来源两个：无界面脚本的 TAP / HOLD；网页模式里浏览器发来的点击（SIM_WEB_POINTER）。
 * 都是为了点屏幕上的虚拟按键（custom.c 的 TOUCH_SCREEN）。 */
static int      g_ptr_x, g_ptr_y, g_ptr_down;
static uint32_t g_ptr_up_at;                       /* 到这个时刻自动松开 */

static void inject_ptr_read(lv_indev_t *indev, lv_indev_data_t *data)
{
    (void)indev;
    data->point.x = g_ptr_x;
    data->point.y = g_ptr_y;
    data->state   = g_ptr_down ? LV_INDEV_STATE_PRESSED : LV_INDEV_STATE_RELEASED;
}

static void ptr_press(int x, int y, int hold_ms)
{
    g_ptr_x = x; g_ptr_y = y; g_ptr_down = 1;
    g_ptr_up_at = hold_ms > 0 ? SDL_GetTicks() + (uint32_t)hold_ms : 0;
}

static void web_events(void)
{
    static uint32_t down_ms[8]; static const char *names[] = { "UP", "MODE", "SET", "BACK", "HOME" };
    static const uint8_t se[] = { UP_KEY_SHORT_PR, MODE_KEY_SHORT_PR, SET_KEY_SHORT_PR, BACK_KEY_SHORT_PR, HOME_KEY_SHORT_PR };
    static const uint8_t le[] = { UP_KEY_LONG_PR,  MODE_KEY_LONG_PR,  SET_KEY_LONG_PR,  BACK_KEY_LONG_PR,  HOME_KEY_SHORT_PR };
    char name[32]; int down, speed;      /* sim_web_pop 最多写 32 字节（原来是 8，"D:PAGE=xxx" 会写穿栈） */
    while (sim_web_pop(name, &down, &speed)) {
        if (!strcmp(name, "SPEED")) { vehicle_set_data(VEH_SPEED_CURRENT, speed); continue; }
#if SIM_WEB_POINTER
        if (!strcmp(name, "PTR")) {                    /* 网页点击：speed = (y << 16) | x，down = 按下 / 松开 */
            g_ptr_x = speed & 0xFFFF; g_ptr_y = (speed >> 16) & 0xFFFF; g_ptr_down = down; g_ptr_up_at = 0;
            continue;
        }
#endif
        if (!strncmp(name, "D:PAGE=", 7)) { design_nav_debug_show(name + 7); continue; }   /* 网页「跳到页面」 */
        if (!strncmp(name, "D:", 2)) { sim_bt_demo_action(name + 2); continue; }
        for (int i = 0; i < 5; i++) {
            if (strcmp(name, names[i])) continue;
            if (down) down_ms[i] = SDL_GetTicks();
            else send_key((SDL_GetTicks() - down_ms[i]) >= 600 ? le[i] : se[i]);
        }
    }
}

/* ---- scripted run ---- */
typedef struct { uint32_t at; char act[160]; int done; } step_t;
static step_t g_steps[256]; static int g_nsteps;
static void parse_script(const char *s)
{
    char *dup = strdup(s), *save = NULL;
    for (char *tok = strtok_r(dup, ",", &save); tok && g_nsteps < 256; tok = strtok_r(NULL, ",", &save)) {
        char *c = strchr(tok, ':'); if (!c) continue;
        *c = 0; g_steps[g_nsteps].at = (uint32_t)atoi(tok);
        snprintf(g_steps[g_nsteps].act, sizeof g_steps[g_nsteps].act, "%s", c + 1);
        g_nsteps++;
    }
    free(dup);
}
/* 脚本动作 LAMP=<名字>=<值>：设置指示灯的数据源，验证灯的显隐（例：LAMP=left=1） */
static int sim_lamp(const char *spec)
{
    static const struct { const char *name; veh_data_e id; } t[] = {
        { "left", VEH_INDICATOR_TURN_LEFT }, { "right", VEH_INDICATOR_TURN_RIGHT },
        { "high", VEH_LIGHT_HIGH_BEAM },     { "low",   VEH_LIGHT_LOW_BEAM },
        { "loc",  VEH_LIGHT_LOCATION },      { "abs",   VEH_LIGHT_ABS },
        { "brake", VEH_LIGHT_BRAKE },        { "ready", VEH_LIGHT_READY },
        { "wifi", VEH_LIGHT_WIFI },          { "cc",    VEH_CRUISE_MAIN_SWITCH },
        { "gps",  VEH_LIGHT_GPS },
        { "charge", VEH_CHARGER_STATUS },
    };
    const char *eq = strchr(spec, '=');
    if (!eq) return -1;
    for (size_t i = 0; i < sizeof t / sizeof t[0]; i++) {
        if ((size_t)(eq - spec) == strlen(t[i].name) && !strncmp(spec, t[i].name, eq - spec)) {
            vehicle_set_data(t[i].id, atoi(eq + 1));
            return 0;
        }
    }
    return -1;
}
/* 脚本动作 TIME=HH:MM | off | real：固定 / 无效 / 恢复读系统时间；TFMT=12|24：时间制式 */
static void sim_time(const char *spec)
{
    int h, m;
    if (!strcmp(spec, "off"))       vehicle_time_test_set(-2, 0);
    else if (!strcmp(spec, "real")) vehicle_time_test_set(-1, 0);
    else if (sscanf(spec, "%d:%d", &h, &m) == 2) vehicle_time_test_set(h, m);
}
/* 脚本动作 THEME=day|night|auto：设用户的主题选项（同串口 hmi_theme）；LIGHT=day|night：模拟光感算出的实际模式（自动主题时才生效） */
extern void global_refresh_display(int option);
static void sim_theme(const char *spec)
{
    if (!strcmp(spec, "day"))        vehicle_set_param_display(VEHICLE_DISPLAY_MODE_DAY);
    else if (!strcmp(spec, "night")) vehicle_set_param_display(VEHICLE_DISPLAY_MODE_NIGHT);
    else if (!strcmp(spec, "auto"))  vehicle_set_param_display(VEHICLE_DISPLAY_MODE_AUTO);
    global_refresh_display(0);
}
static void sim_light(const char *spec)
{
    vehicle_set_data(VEH_CUR_DISPALY_MODE, !strcmp(spec, "day") ? 0 : 1);
    global_refresh_display(0);
}
static int run_step(const char *a)
{
    if (!strcmp(a, "UP"))    send_key(UP_KEY_SHORT_PR);
    else if (!strcmp(a, "DOWN"))  send_key(MODE_KEY_SHORT_PR);
    else if (!strcmp(a, "SET"))   send_key(SET_KEY_SHORT_PR);
    else if (!strcmp(a, "SETL"))  send_key(SET_KEY_LONG_PR);
    else if (!strcmp(a, "BACK"))  send_key(BACK_KEY_SHORT_PR);
    else if (!strcmp(a, "BACKL")) send_key(BACK_KEY_LONG_PR);
    else if (!strcmp(a, "HOME"))  send_key(HOME_KEY_SHORT_PR);
    else if (!strncmp(a, "THEME=", 6)) sim_theme(a + 6);
    else if (!strncmp(a, "LIGHT=", 6)) sim_light(a + 6);
    else if (!strncmp(a, "PAGE=", 5)) design_nav_debug_show(a + 5);   /* 直接显示某页，仅调试 */
    else if (!strncmp(a, "TONE=", 5))  { int id = 0, src = 0; if (sscanf(a + 5, "%d:%d", &id, &src) >= 1) audio_manage_tone_src((uint16_t)id, (uint8_t)src); }   /* TONE=<id>[:<来源 0默认 1导航 2电话 3媒体>] */
    else if (!strcmp(a, "TONESTOP"))   audio_manage_tone_stop();
    else if (!strncmp(a, "AUDIOLOG=", 9)) audio_log_set_level(atoi(a + 9));            /* 声音串口日志级别 0~2 */
    else if (!strncmp(a, "VOL=", 4))   { int ch, lv; if (sscanf(a + 4, "%d:%d", &ch, &lv) == 2) audio_volume_set_ch((audio_ch_e)ch, lv); else audio_volume_set_all(atoi(a + 4)); }   /* VOL=<0~10> 三路一起;VOL=<路 0导航 1电话 2媒体>:<档位> */
    else if (!strncmp(a, "TAP=", 4))  { int x, y; if (sscanf(a + 4, "%d:%d", &x, &y) == 2) ptr_press(x, y, 150); }          /* 点屏幕一下 */
    else if (!strncmp(a, "HOLD=", 5)) { int x, y, ms; if (sscanf(a + 5, "%d:%d:%d", &x, &y, &ms) == 3) ptr_press(x, y, ms); } /* 按住屏幕 ms 毫秒（长按） */
    else if (!strncmp(a, "FAULT_MCU=", 10))  vehicle_set_data(VEH_MCU_DTC, atoi(a + 10));      /* 故障信息页演示 */
    else if (!strncmp(a, "FAULT_BMS1=", 11)) vehicle_set_data(VEH_BAT_DTC_P1, atoi(a + 11));
    else if (!strncmp(a, "FAULT_BMS2=", 11)) vehicle_set_data(VEH_BAT_DTC_P2, atoi(a + 11));
    else if (!strncmp(a, "SPEED=", 6)) vehicle_set_data(VEH_SPEED_CURRENT, atoi(a + 6));
    else if (!strncmp(a, "LAMP=", 5) && sim_lamp(a + 5) == 0) { }
    else if (!strncmp(a, "TIME=", 5)) sim_time(a + 5);
    else if (!strncmp(a, "MODE=", 5)) vehicle_set_data(VEH_DRIVE_MODE, !strcmp(a + 5, "eco") ? 1 : !strcmp(a + 5, "sport") ? 2 : 0);
    else if (!strncmp(a, "TFMT=", 5)) vehicle_set_param_time_format(atoi(a + 5) == 24 ? 1 : 0);
    else if (!strncmp(a, "SHOT=", 5)) {
        log_state(a + 5);
        const char *dir = getenv("SIM_SHOT_DIR") ? getenv("SIM_SHOT_DIR") : "/tmp";
        char p[300]; snprintf(p, sizeof p, "%s/%s.raw", dir, a + 5); save_shot_raw(p);
    }
    else if (!strcmp(a, "EXIT")) return 1;
    else if (sim_bt_demo_action(a) == 0) fprintf(stderr, "[sim] demo action %s\n", a);
    else fprintf(stderr, "[sim] unknown script action '%s'\n", a);
    return 0;
}

int main(void)
{
    setvbuf(stdout, NULL, _IOLBF, 0); setvbuf(stderr, NULL, _IONBF, 0);
    if (getenv("SIM_SCRIPT")) parse_script(getenv("SIM_SCRIPT"));

    const char *web_env = getenv("SIM_WEB");
    int web_port = web_env ? atoi(web_env) : 0;
    int web_fps  = getenv("SIM_WEB_FPS") ? atoi(getenv("SIM_WEB_FPS")) : 10;
    if (web_fps < 1) web_fps = 1;
    uint32_t last_cap = 0;
    fprintf(stderr, "[sim] lv_init\n");
    lv_init();
    lv_tick_set_cb(SDL_GetTicks);
    lv_display_t *disp = lv_sdl_window_create(1024, 600);
    lv_sdl_window_set_title(disp, "D211 UI (LVGL 9.1 PC sim)  keys: Up/Down/Enter/Backspace/H");
    lv_sdl_mouse_create();
    { lv_indev_t *ip = lv_indev_create(); lv_indev_set_type(ip, LV_INDEV_TYPE_POINTER); lv_indev_set_read_cb(ip, inject_ptr_read); }
    SDL_AddEventWatch(kbd_watch, NULL);

    if (web_port && sim_web_start(web_port) != 0) { fprintf(stderr, "[sim] web viewer failed to start (port busy?)\n"); return 1; }
    fprintf(stderr, "[sim] usr_param_init=%d\n", usr_param_init());
    vehicle_set_param_display(VEHICLE_DISPLAY_MODE_NIGHT);   /* 出厂默认是白天（set_param.c），sim 默认黑夜，和以前的截图一致；THEME= 切 */
    fprintf(stderr, "[sim] mile_param_init=%d\n", mile_param_init());
    sim_demo_data_init();
    sim_bt_demo_init();
    sim_settings_demo_init();
    sim_audio_init();               /* 假声卡:提示音播放器 + 音量(custom_init 里把 vehicle_volume 接上) */
    fprintf(stderr, "[sim] ui_init begin\n");
    ui_init();
    fprintf(stderr, "[sim] ui_init done\n");
    fprintf(stderr, "[sim] keys: Up=UP  Down=MODE(down)  Enter/Space=SET  Backspace/Esc=BACK  H=HOME  (hold >=600ms = long press)\n");

    uint32_t start = SDL_GetTicks();
    int quit = 0;
    while (!quit) {
        uint32_t d = lv_timer_handler();
        uint32_t now = SDL_GetTicks() - start;
        if (web_port) {
            web_events();
            if (sim_web_wants_frame() && now - last_cap >= (uint32_t)(1000 / web_fps)) { last_cap = now; web_capture(); }
        }
        sim_audio_pump();
        if (g_ptr_down && g_ptr_up_at && SDL_GetTicks() >= g_ptr_up_at) { g_ptr_down = 0; g_ptr_up_at = 0; }
        for (int i = 0; i < g_nsteps; i++)
            if (!g_steps[i].done && now >= g_steps[i].at) { g_steps[i].done = 1; if (run_step(g_steps[i].act)) quit = 1; }
        SDL_Event ev; (void)ev;
        usleep((d > 0 && d < 20 ? d : 5) * 1000);
    }
    return 0;
}
