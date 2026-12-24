#ifndef DESIGN_CLOCK_H
#define DESIGN_CLOCK_H

#include <stdio.h>
#include <stdbool.h>
#include <stddef.h>

/* 状态栏时钟的文字（纯函数，主机上可单测）。
 *   valid  时间是否有效；无效显示 "--:--"（所以 00:00 午夜不会被误当成"没有时间"）
 *   hour24 24 小时制的时（0-23），min 分
 *   colon  冒号是否显示（500ms 闪烁，隐藏时用空格占位）
 *   fmt24  true = 24 小时制；false = 12 小时制（0 点和 12 点显示 12，设计稿没有 AM/PM 的位置，所以不显示）*/
static inline void design_clock_text(char *buf, size_t n, bool valid, int hour24, int min, bool fmt24, bool colon)
{
    int h = hour24;
    if (!valid || hour24 < 0 || hour24 > 23 || min < 0 || min > 59) {
        snprintf(buf, n, colon ? "--:--" : "-- --");
        return;
    }
    if (!fmt24) {
        h = hour24 % 12;
        if (h == 0) h = 12;
    }
    snprintf(buf, n, colon ? "%02d:%02d" : "%02d %02d", h, min);
}

#endif
