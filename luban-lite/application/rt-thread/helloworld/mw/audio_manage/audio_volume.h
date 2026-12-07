#ifndef AUDIO_VOLUME_H
#define AUDIO_VOLUME_H

/* 用户音量(界面 0~10 档)和硬件音量(sound0 的 AUDIO_MIXER_VOLUME,0~100,0 = 静音)的换算。
 *
 * 没有蓝牙音频通路之前,导航 / 电话 / 媒体三路共用这一个音量(qiji-hmi 的 audio_manage 也是一路全局音量,0~40)。
 * 档位 -> 百分比:每档 3dB,10 档 = 100%。驱动的 AUDIO_MIXER_VOLUME 是线性幅度,线性映射会让低档位太响,
 * 所以用对数表。这条曲线是估计值,没在板子上听过,要按实际喇叭响度标定(qiji-hmi 是用万用表测 mV 标的)。
 * 暂不做掉电记忆:要在用户参数里加字段,会改变参数存储布局,另行决定。 */

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define AUDIO_VOL_MAX       10      /* 必须等于 VEHICLE_VOLUME_MAX */
#define AUDIO_VOL_DEFAULT   8       /* 设计稿音量页默认显示 8 */

/** 档位 -> 硬件百分比(越界按边界钳位) */
uint8_t audio_volume_level_to_pct(int level);
/** 当前档位 */
int  audio_volume_get(void);
/** 设档位 0~AUDIO_VOL_MAX;0 = 已受理,-1 = 越界。同时下发给声卡 */
int  audio_volume_set(int level);
/** 把当前音量再下发一次(声卡每次打开后调用) */
void audio_volume_apply(void);

#ifdef __cplusplus
}
#endif
#endif /* AUDIO_VOLUME_H */
