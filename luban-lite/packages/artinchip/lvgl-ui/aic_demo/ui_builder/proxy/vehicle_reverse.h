#ifndef VEHICLE_REVERSE_H
#define VEHICLE_REVERSE_H

#include <stdbool.h>

/* 【PLACEHOLDER】倒车影像接口 —— 设计稿 1.5「倒车」。
 *
 * 现状：D211 没有倒车页，也没有倒车状态接口；AMT630 的 AWTK 版有 reverse_page。
 * 待确认：倒车信号来源（CAN 挡位 R、还是独立的倒车检测 IO），以及倒车摄像头的取流方式（和行车记录仪共用 USB 预览？）。
 * 本文件只定接口，实现恒为"不可用"。
 */

/** 当前是否处于倒车；不可用返回 false，不写 *active */
bool vehicle_reverse_get(bool *active);

/** 开始 / 停止倒车影像预览；0:已受理 -1:不可用 */
int vehicle_reverse_preview_start(void);
int vehicle_reverse_preview_stop(void);

#endif
