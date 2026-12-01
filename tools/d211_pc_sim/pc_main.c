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
 *   SPEED=<n>  sets the demo speed;  DESIGN14 shows the new-design page 1.4;  and  EXIT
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
#include "vehicle_status.h"
#include "vehicle_bt.h"
#include "window_manager.h"
#include "setting_menu.h"
#include "instrument.h"
#include "meter_view.h"
#include "template.h"
#include "design_page.h"
#include "ui_objects.h"
#include "home_page.h"

extern void sim_demo_data_init(void);
extern void sim_bt_demo_init(void);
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
    snprintf(out, n, "window=%d menu_level=%d l1=%d l2_instrument=%d l2_meter=%d | %s | %s",
             (int)window_manager_get(), (int)get_current_menu_level(), (int)get_l1_index(),
             (int)get_l2_instrument_index(), (int)get_l2_meter_index(), st, bt);
}

static void log_state(const char *tag)
{
    { char st[300]; status_str(st, sizeof st); fprintf(stderr, "[sim] status(%s): %s\n", tag, st); }
    fprintf(stderr, "[sim] state(%s): window=%d menu_level=%d l1=%d l2_instrument=%d l2_meter=%d fade_busy=%d\n", tag,
            (int)window_manager_get(), (int)get_current_menu_level(), (int)get_l1_index(),
            (int)get_l2_instrument_index(), (int)get_l2_meter_index(), (int)tpl_fade_busy());
}

static void send_key(uint8_t ev)
{
    /* 新设计稿页面还没接按键：BACK / HOME 回旧主页，其余按键忽略（不再漏给看不见的旧界面） */
    if (design_page14_get() && lv_screen_active() == design_page14_get()) {
        if (ev == BACK_KEY_SHORT_PR || ev == BACK_KEY_LONG_PR || ev == HOME_KEY_SHORT_PR) {
            lv_scr_load(home_page_get(&ui_manager)->obj);
            design_page14_destroy();
            fprintf(stderr, "[sim] design 1.4: key 0x%02x -> back to old home\n", ev);
        } else {
            fprintf(stderr, "[sim] design 1.4: key 0x%02x ignored (page has no key handling yet; BACK/HOME = old home)\n", ev);
        }
        return;
    }
    log_state("before key");
    if (!g_sim_key_event_cb) { fprintf(stderr, "[sim] key 0x%02x dropped (no key callback yet)\n", ev); return; }
    ((void (*)(uint8_t))g_sim_key_event_cb)(ev);
    fprintf(stderr, "[sim] key event 0x%02x\n", ev);
}

static void save_shot_raw(const char *path)
{
    lv_draw_buf_t *s = lv_snapshot_take(lv_screen_active(), LV_COLOR_FORMAT_ARGB8888);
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
    lv_draw_buf_t *snap = lv_snapshot_take(lv_screen_active(), LV_COLOR_FORMAT_ARGB8888);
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

static void web_events(void)
{
    static uint32_t down_ms[8]; static const char *names[] = { "UP", "MODE", "SET", "BACK", "HOME" };
    static const uint8_t se[] = { UP_KEY_SHORT_PR, MODE_KEY_SHORT_PR, SET_KEY_SHORT_PR, BACK_KEY_SHORT_PR, HOME_KEY_SHORT_PR };
    static const uint8_t le[] = { UP_KEY_LONG_PR,  MODE_KEY_LONG_PR,  SET_KEY_LONG_PR,  BACK_KEY_LONG_PR,  HOME_KEY_SHORT_PR };
    char name[8]; int down, speed;
    while (sim_web_pop(name, &down, &speed)) {
        if (!strcmp(name, "SPEED")) { vehicle_set_data(VEH_SPEED_CURRENT, speed); continue; }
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
static int run_step(const char *a)
{
    if (!strcmp(a, "UP"))    send_key(UP_KEY_SHORT_PR);
    else if (!strcmp(a, "DOWN"))  send_key(MODE_KEY_SHORT_PR);
    else if (!strcmp(a, "SET"))   send_key(SET_KEY_SHORT_PR);
    else if (!strcmp(a, "SETL"))  send_key(SET_KEY_LONG_PR);
    else if (!strcmp(a, "BACK"))  send_key(BACK_KEY_SHORT_PR);
    else if (!strcmp(a, "BACKL")) send_key(BACK_KEY_LONG_PR);
    else if (!strcmp(a, "HOME"))  send_key(HOME_KEY_SHORT_PR);
    else if (!strcmp(a, "DESIGN14")) lv_scr_load(design_page14_create());   /* 新设计稿 1.4 预览（开机动画结束后再用） */
    else if (!strncmp(a, "SPEED=", 6)) vehicle_set_data(VEH_SPEED_CURRENT, atoi(a + 6));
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
    /* 默认直接进新设计稿（旧工程的开机动画 / 自检约 3 秒，结束后立刻切走）；SIM_OLD_UI=1 才保留旧主页 */
    if (!getenv("SIM_OLD_UI")) parse_script("4000:DESIGN14");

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
    SDL_AddEventWatch(kbd_watch, NULL);

    if (web_port && sim_web_start(web_port) != 0) { fprintf(stderr, "[sim] web viewer failed to start (port busy?)\n"); return 1; }
    fprintf(stderr, "[sim] usr_param_init=%d\n", usr_param_init());
    fprintf(stderr, "[sim] mile_param_init=%d\n", mile_param_init());
    sim_demo_data_init();
    sim_bt_demo_init();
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
        for (int i = 0; i < g_nsteps; i++)
            if (!g_steps[i].done && now >= g_steps[i].at) { g_steps[i].done = 1; if (run_step(g_steps[i].act)) quit = 1; }
        SDL_Event ev; (void)ev;
        usleep((d > 0 && d < 20 ? d : 5) * 1000);
    }
    return 0;
}
