#ifndef VEHICLE_CLOCK_H
#define VEHICLE_CLOCK_H

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>

/* 状态栏时钟（设计稿里的 "15:25"）。
 *
 * 取时间：默认读 C 库的 time()/localtime_r()。板上 RT-Thread 的 time() 由 RTC 驱动提供
 * （bsp/artinchip/drv/rtc），★我没法在板上验证这条路径★；RTC 没设过时返回的是起始时间点
 * （驱动里 AIC_RTC_EPOCH = 2020-05-20）或 1970，年份都小于 VEHICLE_CLOCK_MIN_YEAR，
 * 会被判成"无效"，界面显示 "--:--"，不会拿一个假时间糊弄人。
 *
 * 避坑表对应：92321（设置时间后断电不记忆）、92146（12H 要有上午下午）、92076（蓝牙校时，这里还没做）。 */

#define VEHICLE_CLOCK_MIN_YEAR 2025   /* 小于它一律当 RTC 没设过；产品不会早于这一年 */
#define VEHICLE_CLOCK_MAX_YEAR 2099

typedef struct {
    int year, month, day;      /* month 1..12, day 1..31 */
    int hour, minute, second;  /* 0..23, 0..59, 0..59 */
} vehicle_clock_tm_t;

typedef bool (*vehicle_clock_backend_t)(vehicle_clock_tm_t *out);

/** 换时间来源（模拟器、以后的蓝牙校时用）；传 NULL 恢复默认的 time()/localtime_r() */
void vehicle_clock_register_backend(vehicle_clock_backend_t fn);

/** 各字段都在合法范围内（含每月天数、闰年）且年份在 [MIN_YEAR, MAX_YEAR] */
bool vehicle_clock_is_valid(const vehicle_clock_tm_t *t);

/** 取当前时间；来源失败或时间不合法返回 false，不写 *out */
bool vehicle_clock_get(vehicle_clock_tm_t *out);

/** 格式化成状态栏时间文字。24H: "15:25"；12H: "3:25"（0 点是 "12:xx"，12 点也是 "12:xx"）。
 *  上午下午不在这个字符串里（状态栏这一格放不下，模拟器里试过 "12:05 AM" 会压到指示灯），
 *  用 vehicle_clock_meridiem() 另取，界面单独放。
 *  t 为 NULL 或不合法时输出 "--:--"。返回写入的字符数（不含结尾 0）。 */
int vehicle_clock_format(char *buf, size_t n, const vehicle_clock_tm_t *t, bool h12);

/** 12H 制的上午/下午："AM"（0:00 到 11:59）或 "PM"（12:00 到 23:59）；t 不合法返回 NULL */
const char *vehicle_clock_meridiem(const vehicle_clock_tm_t *t);

#endif
