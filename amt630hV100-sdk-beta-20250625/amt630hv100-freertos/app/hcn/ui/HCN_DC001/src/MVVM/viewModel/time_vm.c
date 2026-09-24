// src/MVVM/time_vm.c
#include "time_vm.h"
#include "awtk.h"
#include "proxy/vehicle_time.h"
#include "proxy/vehicle_argument.h"

/* 时间轮询周期：colon 闪烁与分钟/制式变更的检测粒度 */
#define TIME_VM_POLL_MS (500)

static bool_t g_is_init = FALSE;
static mvvm_emitter_t g_time_em;
static time_data_t last_time = {0, 0, FALSE};
static uint8_t last_time_fmt = 0xFF;   // 制式缓存：切换 12/24h 时强制重发（旧 timer_refresh_500_ms 同策略）
static uint32_t g_timer_id = 0;

/* 12小时制转换：0→12, 1~12不变, 13~23减12（沿用旧 timer_refresh_500_ms 的
 * 转换规则，Task 15 遗留项：新 top_bar 顶栏时间跟随 12/24h 设置）。
 * 新 UI 无 AM/PM 指示控件，故仅转换小时数字 */
static int32_t convert_hour(int32_t hour, uint8_t fmt) {
    if (fmt != 1) return hour;
    if (hour == 0) return 12;
    if (hour > 12) return hour - 12;
    return hour;
}

static ret_t on_time_timer(const timer_info_t* info) {
    (void)info;
    time_vm_poll_once();
    return RET_REPEAT;
}

void time_vm_poll_once(void) {
    int32_t h = 0;
    int32_t m = 0;
    uint8_t fmt = 0;
    bool_t colon = FALSE;

    if (!g_is_init) return;

    h = vehicle_get_time_hour();
    m = vehicle_get_time_min();
    fmt = vehicle_get_param_time_format();
    colon = !last_time.colon_visible;

    h = convert_hour(h, fmt);

    if (fmt != last_time_fmt || h != last_time.hour || m != last_time.minute || colon != last_time.colon_visible) {
        last_time.hour = h;
        last_time.minute = m;
        last_time.colon_visible = colon;
        last_time_fmt = fmt;
        mvvm_emitter_emit(&g_time_em, &last_time);
    }
}

ret_t time_vm_init(void) {
    if (g_is_init) return RET_OK;
    mvvm_emitter_init(&g_time_em, "time");
    last_time.hour = 0;
    last_time.minute = 0;
    last_time.colon_visible = FALSE;
    last_time_fmt = 0xFF;
    g_timer_id = timer_add(on_time_timer, NULL, TIME_VM_POLL_MS);
    g_is_init = TRUE;
    time_vm_poll_once();
    return RET_OK;
}

mvvm_emitter_t* time_vm_get_time_emitter(void) { return &g_time_em; }

ret_t time_vm_set_time(int32_t hour, int32_t minute) {
    if (!g_is_init) return RET_OK;
    if (hour < 0 || hour > 23) return RET_FAIL;
    if (minute < 0 || minute > 59) return RET_FAIL;
    vehicle_set_time(hour, minute);
    time_vm_poll_once();
    return RET_OK;
}

void time_vm_get_current(int32_t* hour, int32_t* minute) {
    if (hour) *hour = last_time.hour;
    if (minute) *minute = last_time.minute;
}

void time_vm_get_raw_time(int32_t* hour, int32_t* minute) {
    // 时间设置滚轮始终按 24h 量纲显示/设置（设计稿滚轮 14/15/16），12h 只影响顶栏渲染，
    // 故直接读 proxy 原始值，不经 convert_hour
    if (hour) *hour = vehicle_get_time_hour();
    if (minute) *minute = vehicle_get_time_min();
}
