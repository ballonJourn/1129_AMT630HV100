#ifndef DESIGN_MODE_H
#define DESIGN_MODE_H

#include "design_types.h"

/* 驾驶模式 -> 主页变体（设计稿里 ECO / 舒适 / 运动 各一页，模式条上被选中的字母不同）。
 * 未知的模式值按舒适处理。 */
static inline const char *design_mode_page(int mode_index)
{
    switch (mode_index) {
    case MODE_ECO:   return "home_eco";
    case MODE_SPORT: return "home_sport";
    default:         return "home_comfort";
    }
}

#endif
