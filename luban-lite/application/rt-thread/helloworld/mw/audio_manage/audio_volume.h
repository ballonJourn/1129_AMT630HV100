#ifndef AUDIO_VOLUME_H
#define AUDIO_VOLUME_H

/* 音量:导航 / 电话 / 媒体 三路各自独立(界面 0~10 档),落到硬件的是「当前正在发声的那一路」的音量
 * (sound0 的 AUDIO_MIXER_VOLUME,0~100,0 = 静音)。
 *
 * 这三路在 D211 上现在只有「本地提示音」能真的发声(蓝牙通话 / 音乐、亿联导航的音频通路还没有),
 * 但接口按「每路都有声源」设计好了:以后哪路的声源接进来,发声时带上自己的 AUDIO_SRC_*,
 * 硬件音量就自动取那一路的档位,界面和这里都不用改。
 *   - 本地提示音(按键音 / 报警音)AUDIO_SRC_DEFAULT:跟 AUDIO_TONE_FOLLOWS_CH(默认「媒体」);
 *   - 在音量页调某一路,会用那一路的音量播一声示例音,听得出每一路各自的大小。
 *
 * 档位 -> 百分比:每档 3dB,10 档 = 100%。驱动的 AUDIO_MIXER_VOLUME 是线性幅度,线性映射会让低档位太响,
 * 所以用对数表。这条曲线是估计值,没在板子上听过,要按实际喇叭响度标定(qiji-hmi 是用万用表测 mV 标的)。
 * 暂不做掉电记忆:要在用户参数里加字段,会改变参数存储布局,另行决定。 */

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define AUDIO_VOL_MAX       10      /* 必须等于 VEHICLE_VOLUME_MAX */
#define AUDIO_VOL_DEFAULT   8       /* 三路的开机默认档位 */

/* 三路,顺序必须和 vehicle_volume_ch_e 一致 */
typedef enum {
    AUDIO_CH_NAV = 0,
    AUDIO_CH_PHONE,
    AUDIO_CH_MEDIA,
    AUDIO_CH_NUM
} audio_ch_e;

/* 发声来源(提示音请求里的 src;0 = 本地提示音) */
#define AUDIO_SRC_DEFAULT   0u
#define AUDIO_SRC_NAV       1u
#define AUDIO_SRC_PHONE     2u
#define AUDIO_SRC_MEDIA     3u

/* 本地提示音(按键音 / 报警音)的音量跟哪一路 */
#define AUDIO_TONE_FOLLOWS_CH   AUDIO_CH_MEDIA

/** 档位 -> 硬件百分比(越界按边界钳位) */
uint8_t audio_volume_level_to_pct(int level);
const char *audio_volume_ch_name(audio_ch_e ch);        /* "nav" / "phone" / "media" */
audio_ch_e  audio_volume_src_to_ch(uint8_t src);        /* 来源 -> 路(DEFAULT 取 AUDIO_TONE_FOLLOWS_CH) */

/** 某一路的档位;ch 越界返回 -1 */
int  audio_volume_get_ch(audio_ch_e ch);
/** 设某一路 0~AUDIO_VOL_MAX;0 = 已受理,-1 = 越界。如果这一路正是当前发声的来源,同时下发给声卡 */
int  audio_volume_set_ch(audio_ch_e ch, int level);
/** 三路一起设(串口 hmi_vol <n> 用) */
int  audio_volume_set_all(int level);

/** 播放器每次开始播一个提示音时调用:记下发声来源,并把这一路的音量下发给声卡 */
void audio_volume_activate(uint8_t src);
/** 播放结束:回到默认来源(不下发) */
void audio_volume_deactivate(void);

#ifdef __cplusplus
}
#endif
#endif /* AUDIO_VOLUME_H */
