#ifndef VEHICLE_ADAS_H
#define VEHICLE_ADAS_H

#include <stdint.h>
#include <stdbool.h>

/* 【PLACEHOLDER】主页上的 "车距" 和 "0°" —— 设计稿 1.1（各模式主页都有，1.5 倒车页也有 "6"）。
 *
 * ★ 这两项的含义我没有确认，名字是按设计稿文字猜的，请设计师 / 你核对：
 *     "车距"  数值 5       —— 猜测是前车距离（ADAS？单位 m？）
 *     "0°"                 —— 猜测是倾角 / 坡度 / 转向角（哪一种？）
 * 现状：D211 数据总线里没有对应的槽位。本文件只占位，实现恒为"不可用"。
 */

/** 前车距离；不可用返回 false，不写 *out（单位待定） */
bool vehicle_adas_get_follow_distance(int32_t *out);

/** 角度（°，可为负）；不可用返回 false，不写 *out（含义待定：倾角/坡度/转向角） */
bool vehicle_adas_get_angle(int32_t *out);

#endif
