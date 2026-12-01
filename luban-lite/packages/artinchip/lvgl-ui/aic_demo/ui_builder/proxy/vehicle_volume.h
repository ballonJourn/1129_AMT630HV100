#ifndef VEHICLE_VOLUME_H
#define VEHICLE_VOLUME_H

#include <stdint.h>
#include <stdbool.h>

/* 【PLACEHOLDER】三路音量接口 —— 设计稿 2.2「音量设置」：导航音量 / 电话音量 / 媒体音量。
 *
 * 现状：D211 没有任何音量接口；AMT630 只有一路全局音量(audio_manage_set_volume，0~40)。
 * 本文件只定接口，实现恒为"不可用"（取值 false、设置 -1）。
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
