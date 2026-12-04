#ifndef VEHICLE_TIME__H
#define VEHICLE_TIME__H

#include <stdbool.h>

/* 系统时间（RTC，按本地时间存）。有效返回 true，写 24 小时制的时 / 分。
 * 年份小于 VEHICLE_TIME_MIN_YEAR 视为 RTC 没有设过时间（掉电后默认值），返回 false，界面显示 "--:--"。
 * 板子上用 msh 命令 date 设置：date 2026-12-04 10:30:00 */
#define VEHICLE_TIME_MIN_YEAR  2020

bool vehicle_get_time(int *hour, int *min);

/* 仅测试用（模拟器 / 单测）：hour >= 0 固定成 hour:min，-1 恢复读系统时间，-2 强制无效 */
void vehicle_time_test_set(int hour, int min);

#endif
