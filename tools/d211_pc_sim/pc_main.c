/* PC host for the D211 LVGL v9.1 UI (ui_builder). Not part of the product. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <SDL2/SDL.h>
#include "lvgl.h"
#include "ui_init.h"

extern void sim_demo_data_init(void);
extern int usr_param_init(void);     /* mw/set_param/set_param.c   (real code, RAM/JSON based) */
extern int mile_param_init(void);    /* mw/mileage_param/mile_param.c (real code, MILEAGE_PARAM_RAM_MODE=1) */   /* pc_stubs.c: fill fake vehicle data */

static void save_shot(const char *path)
{
    lv_draw_buf_t *s = lv_snapshot_take(lv_screen_active(), LV_COLOR_FORMAT_ARGB8888);
    if (!s) { fprintf(stderr, "snapshot failed\n"); return; }
    FILE *f = fopen(path, "wb");
    if (!f) { perror("fopen"); lv_draw_buf_destroy(s); return; }
    uint32_t w = s->header.w, h = s->header.h, stride = s->header.stride;
    fwrite(&w, 4, 1, f); fwrite(&h, 4, 1, f); fwrite(&stride, 4, 1, f);
    fwrite(s->data, 1, (size_t)stride * h, f);
    fclose(f);
    lv_draw_buf_destroy(s);
    printf("[sim] screenshot %ux%u -> %s\n", w, h, path);
}

int main(void)
{
    const char *shot = getenv("SIM_SHOT");              /* output raw file */
    int shot_ms = getenv("SIM_SHOT_MS") ? atoi(getenv("SIM_SHOT_MS")) : 3000;

    setvbuf(stdout, NULL, _IOLBF, 0); setvbuf(stderr, NULL, _IONBF, 0);
    fprintf(stderr, "[sim] lv_init\n");
    lv_init();
    lv_tick_set_cb(SDL_GetTicks);
    lv_display_t *disp = lv_sdl_window_create(1024, 600);
    lv_sdl_window_set_title(disp, "D211 UI (LVGL 9.1 PC sim)");
    lv_sdl_mouse_create();
    lv_sdl_keyboard_create();

    fprintf(stderr, "[sim] display ready, demo data\n");
    fprintf(stderr, "[sim] usr_param_init=%d\n", usr_param_init());
    fprintf(stderr, "[sim] mile_param_init=%d\n", mile_param_init());
    sim_demo_data_init();
    fprintf(stderr, "[sim] ui_init begin\n");
    ui_init();
    fprintf(stderr, "[sim] ui_init done\n");

    uint32_t start = SDL_GetTicks();
    int shot_done = 0;
    while (1) {
        uint32_t d = lv_timer_handler();
        if (shot && !shot_done && SDL_GetTicks() - start > (uint32_t)shot_ms) {
            save_shot(shot);
            shot_done = 1;
            if (getenv("SIM_EXIT_AFTER_SHOT")) break;
        }
        usleep((d > 0 && d < 20 ? d : 5) * 1000);
    }
    return 0;
}
