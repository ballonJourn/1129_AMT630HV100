#ifndef AUDIO_MANAGE_H
#define AUDIO_MANAGE_H

/* 声音:提示音(报警 / 按键音)+ 音量。移植自 AMT630 qiji-hmi 的 audio_manage / hcn_alarm_audio,
 * 硬件层换成 D211 片上 DSPK(RT-Thread 的 sound0)。总开关 dev_config.h 的 MW_AUDIO_ENABLE。
 * 蓝牙音乐 / 通话 / 收音通路这版没有。 */

#include <stdint.h>
#include <stdbool.h>
/* 必须先包含 dev_config.h:MW_AUDIO_ENABLE 在那里按 RT_USING_AUDIO 定义。
 * 之前这里先把它默认成 0,谁先包含本头文件谁就看到 0(audio_manage.c 编成空文件,板上链接报 undefined reference)。 */
#include "dev_config.h"
#include "audio_tone.h"
#include "audio_volume.h"


#ifdef __cplusplus
extern "C" {
#endif

#if MW_AUDIO_ENABLE
/** 板子:建 sound0 平台和音频线程。由 mw_init() 调用。0 = 成功 */
int  audio_manage_init(void);
/** 只装引擎、不建线程:PC 模拟器 / 单测用,调用者自己循环 audio_tone_step() */
int  audio_manage_attach(const audio_platform_t *p);
bool audio_manage_ready(void);

void audio_manage_key_chime(void);          /* 按键音(占位,不打断报警音) */
int  audio_manage_tone(uint16_t id);        /* AUDIO_TONE_*,本地提示音(音量跟 AUDIO_TONE_FOLLOWS_CH) */
int  audio_manage_tone_src(uint16_t id, uint8_t src);   /* 指定发声来源 AUDIO_SRC_*:用那一路的音量 */
int  audio_manage_tone_stop(void);
/** 调某一路音量后的示例音:用那一路自己的音量响一声,听得出各路各自的大小 */
int  audio_manage_volume_preview(audio_ch_e ch);
#else
static inline int  audio_manage_init(void) { return 0; }
static inline int  audio_manage_attach(const audio_platform_t *p) { (void)p; return 0; }
static inline bool audio_manage_ready(void) { return false; }
static inline void audio_manage_key_chime(void) { }
static inline int  audio_manage_tone(uint16_t id) { (void)id; return -1; }
static inline int  audio_manage_tone_src(uint16_t id, uint8_t src) { (void)id; (void)src; return -1; }
static inline int  audio_manage_tone_stop(void) { return -1; }
static inline int  audio_manage_volume_preview(audio_ch_e ch) { (void)ch; return -1; }
#endif

#ifdef __cplusplus
}
#endif
#endif /* AUDIO_MANAGE_H */
