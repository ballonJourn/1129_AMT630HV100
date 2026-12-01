#ifndef DISPLAY__H_
#define DISPLAY__H_
/* 主题选项（值与 logic.c / 持久化约定一致，勿改）。设计稿现在只有黑夜稿，主题切换先不做真正的换肤。 */
typedef enum {
    DIAPLAY_AUTO_OPTION   = 0,
    DIAPLAY_DAY_OPTION    = 1,
    DIAPLAY_NIGHT_OPTION  = 2,
    DIAPLAY_OPTION_MAX,
} display_option_e;

void global_refresh_display(display_option_e option);
#endif
