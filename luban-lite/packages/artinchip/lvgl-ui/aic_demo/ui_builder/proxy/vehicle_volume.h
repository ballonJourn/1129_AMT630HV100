#ifndef VEHICLE_VOLUME_H
#define VEHICLE_VOLUME_H

#include <stdint.h>
#include <stdbool.h>

/* 【PLACEHOLDER】三路音量接口 —— 设计稿 2.2「音量设置」：导航音量 / 电话音量 / 媒体音量。
 *
 * 现状：本文件只定接口，没有后端时恒为"不可用"（取值 false、设置 -1）。真实后端是 vehicle_volume_audio.c
 * （接中间层 mw/audio_manage，移植自 AMT630 qiji-hmi 的 audio_manage；AMT630 只有一路全局音量 0~40，
 * 这里三路各自独立：D211 现在只有本地提示音能发声，导航 / 电话 / 媒体的声源还没有，接口按「每路都有声源」做好了）。
 * 待确认：
 *   1. 量程：设计稿显示 8 和 10，下面暂按 0~10；沿用 AMT630 的 0~40 则改 VEHICLE_VOLUME_MAX。
 *   2. 三路音量要不要持久化：持久化需要在用户参数里加字段，会改变参数存储布局。
 *   3. 三路音量怎么落到硬件：导航/媒体/电话走不同的音频通路（A2DP / HFP / 本地提示音）。
 */
#define VEHICLE_VOLUME_MAX  (10)

typedef enum {
    VEHICLE_VOLUME_NAV = 0,    ///< 导航音量
    VEHICLE_VOLUME_PHONE,      ///< 电话音量
    VEHICLE_VOLUME_MEDIA,      ///< 媒体音量
    VEHICLE_VOLUME_CH_NUM
} vehicle_volume_ch_e;

/** 取某路音量 (0~VEHICLE_VOLUME_MAX)；不可用返回 false，不写 *level */
bool vehicle_volume_get(vehicle_volume_ch_e ch, int32_t *level);

/** 设某路音量；0:已受理 -1:不可用/参数非法 */
int vehicle_volume_set(vehicle_volume_ch_e ch, int32_t level);


/* 后端：中间层接上音频通路后注册，界面和本文件都不用改（和 vehicle_bt 一样）。未注册时仍是"不可用"。 */
typedef struct {
    bool (*get)(vehicle_volume_ch_e ch, int32_t *level);
    int  (*set)(vehicle_volume_ch_e ch, int32_t level);
} vehicle_volume_backend_t;
void vehicle_volume_register_backend(const vehicle_volume_backend_t *ops);

#endif
