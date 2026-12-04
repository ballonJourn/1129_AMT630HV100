#ifndef VEHICLE_MODEBAR_H
#define VEHICLE_MODEBAR_H

#include <stdint.h>

/* 主页中间 P E C S R 一排字母里，当前该放大的是哪一个。
 *
 * 之前的问题：设计稿每个主页变体里固定放大一个字母（ECO 页 E、运动页 S，其余页都是 C），
 * "蓝牙未连接"和"来电"两个变体不管实际模式，永远是 C。这里把判断抽成纯函数，界面照它画。
 *
 * 规则（★是我定的，请确认）：
 *   挡位 R(3)              → R
 *   挡位 P(0) 或 N(1)       → P     （design_types.h：N 是驻车的另一种编码）
 *   其余（D 或挡位无效）    → 看驾驶模式：0→C，1→E，2→S
 *   驾驶模式不在 0..2        → 不放大任何字母（★无数据时不猜，和指示灯"无数据不亮"一致）
 * 避坑表对应：92354（各档位无颜色区分）、91589（枚举越界不知道显示什么）。 */

typedef enum {
    MODEBAR_NONE = -1,
    MODEBAR_P = 0,
    MODEBAR_E,
    MODEBAR_C,
    MODEBAR_S,
    MODEBAR_R,
    MODEBAR_COUNT
} modebar_letter_e;

/** gear 用 gear_e 的数值（无效传 GEAR_MAX 或任意越界值）；mode_index 用 mode_index_e 的数值 */
modebar_letter_e vehicle_modebar_active(int32_t gear, int32_t mode_index);

#endif
