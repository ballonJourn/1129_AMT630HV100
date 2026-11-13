/**
 *
 * @file hcn_audio_dump.h
 *
 * @brief 双路音频抓盘(FM 失真排查工具): ES7243E 采集原始 PCM + 投放功放 PCM
 *        同时落 U 盘 WAV, 供离线失真分析。CLI: audio dump <sec>|stop
 *        产物: /usb/am_dump_cap.wav + /usb/am_dump_pa.wav
 *
 *        钩子开销: 未激活时一次 volatile 读; 激活时 memcpy 进环形缓冲(满则
 *        丢弃计数), 音频路径零阻塞。宏 HCN_AUDIO_DUMP_ENABLE 关闭时本头
 *        提供空宏, 调用方零改动、零开销。
 *
 * @ingroup PackageName
 * (note: this needs exactly one @defgroup somewhere)
 *
 * @date	2026/11/12
 * @author och
 *
 */

#ifndef __HCN_AUDIO_DUMP_H__
#define __HCN_AUDIO_DUMP_H__

#include "config/hcn_config.h"

#if defined(HCN_AUDIO_DUMP_ENABLE)

void hcn_audio_dump_start(unsigned int seconds);   /* 0 = 默认 10s, 上限 120s */
void hcn_audio_dump_stop(void);
void hcn_audio_dump_note_format(unsigned int sr, unsigned int ch);
void hcn_audio_dump_feed_cap(const void *data, unsigned int len);
void hcn_audio_dump_feed_pa(const void *data, unsigned int len);

#else  /* !HCN_AUDIO_DUMP_ENABLE: 空实现, 调用方零改动 */

#define hcn_audio_dump_start(seconds)            ((void)(seconds))
#define hcn_audio_dump_stop()                    ((void)0)
#define hcn_audio_dump_note_format(sr, ch)       ((void)(sr), (void)(ch))
#define hcn_audio_dump_feed_cap(data, len)       ((void)(data), (void)(len))
#define hcn_audio_dump_feed_pa(data, len)        ((void)(data), (void)(len))

#endif

#endif /* __HCN_AUDIO_DUMP_H__ */
