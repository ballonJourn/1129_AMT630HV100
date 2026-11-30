/*
 * Copyright (C) 2026 ArtInChip Technology Co., Ltd.
 */

#include <rtthread.h>

#include "lvgl.h"
#include "screen_test.h"
#include "key_common.h"
#include "mw_wdt.h"
#include "vehicle_upgrade.h"
#include "vehicle_argument.h"

#if SCREEN_TEST_ENABLE

/* 色序：黑、红、蓝、绿、白。
 * 用 0xRRGGBB 存表、运行时再转 lv_color_t —— lv_color_hex() 不是常量表达式，
 * 不能用于静态初始化。 */
#define SCREEN_TEST_COLOR_NUM 5
static const uint32_t s_colors[SCREEN_TEST_COLOR_NUM] = {
    0x000000,   /* 黑 */
    0xFF0000,   /* 红 */
    0x0000FF,   /* 蓝 */
    0x00FF00,   /* 绿 */
    0xFFFFFF,   /* 白 */
};

static lv_obj_t *test_scr = NULL;

/* 隐藏的 U 盘升级入口：窗口期内连按 SET 5 次，检测到升级文件后复位进升级。
 * 参数与 view/setting_view/sw_version.c 的版本页入口保持一致 */
#define UPGRADE_SET_CLICK_COUNT       5
#define UPGRADE_SET_CLICK_WINDOW_MS   4000

static uint8_t   s_set_click_cnt;
static rt_tick_t s_set_click_start;

/* 目标颜色下标：按键回调(gpio/adc/can 按键线程上下文)只写它，
 * LVGL 线程的定时器再据此改背景色。单字写天然原子，无需加锁 */
static volatile uint32_t s_color_idx = SCREEN_TEST_COLOR_NUM - 1;  /* 上电白底 */

/* 连点达标后的升级请求：按键线程只置标志，文件检测与复位在 LVGL 线程执行
 * (gpio_key 线程仅 2KB 栈, 不适合跑 stat / system("reboot") 路径) */
static volatile rt_bool_t s_upgrade_req = RT_FALSE;

/* SET 连击计数：窗口内累计到 5 次后置升级请求 */
static void screen_test_set_click(void)
{
    rt_tick_t now = rt_tick_get();
    rt_tick_t window = rt_tick_from_millisecond(UPGRADE_SET_CLICK_WINDOW_MS);

    if (s_set_click_cnt == 0 || (now - s_set_click_start) > window) {
        s_set_click_start = now;
        s_set_click_cnt = 1;
        return;
    }

    if (++s_set_click_cnt < UPGRADE_SET_CLICK_COUNT)
        return;

    s_set_click_cnt = 0;
    s_upgrade_req = RT_TRUE;
}

static void screen_test_key_event(uint8_t id)
{
    if (id == UP_KEY_SHORT_PR) {
        s_color_idx = (s_color_idx + 1) % SCREEN_TEST_COLOR_NUM;
    } else if (id == MODE_KEY_SHORT_PR) {  /* 物理 down 键: 各按键源均发 MODE_KEY_SHORT_PR */
        s_color_idx = (s_color_idx + SCREEN_TEST_COLOR_NUM - 1) % SCREEN_TEST_COLOR_NUM;
    } else if (id == SET_KEY_SHORT_PR) {
        screen_test_set_click();
    }
}

static void screen_test_timer(lv_timer_t *timer)
{
    static uint32_t shown_idx = 0xFFFFFFFF;
    uint32_t idx = s_color_idx;

    /* LVGL 心跳：屏测流程没有开机动画/50ms 业务定时器，
     * 由本定时器接续打点，防止 CAN 拉起看门狗后 LVGL 心跳超时复位 */
    mw_wdt_feed(MW_WDT_HB_LVGL);

    if (idx != shown_idx) {
        shown_idx = idx;
        lv_obj_set_style_bg_color(test_scr, lv_color_hex(s_colors[idx]),
                                  LV_PART_MAIN | LV_STATE_DEFAULT);
    }

    if (s_upgrade_req) {
        s_upgrade_req = RT_FALSE;
        /* 只有 U 盘已挂载且根目录存在 bootcfg.txt 才复位；
         * 复位带 BL_UPGRADE reason，bootloader 据此进入 U 盘升级 */
        if (vehicle_has_upgrade_file())
            vehicle_reboot_for_upgrade();
    }
}

void screen_test_init(void)
{
    /* 屏测默认最大亮度：亮度档 1..5（0 为自动），5 即最大；
     * 接口会同时下发背光，退出自动模式 */
    vehicle_set_param_brightness(5);

    test_scr = lv_obj_create(NULL);
    lv_obj_set_scrollbar_mode(test_scr, LV_SCROLLBAR_MODE_OFF);
    lv_obj_set_size(test_scr, lv_disp_get_hor_res(NULL), lv_disp_get_ver_res(NULL));
    lv_obj_set_style_bg_color(test_scr, lv_color_hex(s_colors[s_color_idx]),
                              LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_bg_opa(test_scr, LV_OPA_COVER, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_scr_load(test_scr);

    /* 屏测不走自检/主界面, 正常流程里 logic.c 的按键回调注册不会执行,
     * 这里直接接管按键事件 (回调仅记录目标颜色, 真正改色在 LVGL 线程) */
    set_key_event_cb(screen_test_key_event);

    lv_timer_create(screen_test_timer, 50, NULL);
}

#endif /* SCREEN_TEST_ENABLE */
