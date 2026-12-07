#ifndef AUDIO_TONE_H
#define AUDIO_TONE_H

/* 提示音(WAV)播放器 —— 移植自 AMT630 qiji-hmi 的 audio_manage 提示音播放(audio_manage_tone_play)。
 *
 * 和 qiji-hmi 一致的语义:
 *   - 事件驱动、非阻塞:play() 只登记请求,真正的读文件 / 写声卡在音频线程里的 audio_tone_step() 做;
 *   - 覆盖式:新请求抢占当前播放和排队中的请求;
 *   - loops: 0 = 一直播到 stop / max_ms;N = 播 N 遍;max_ms: 单次请求时长上限,0 = 不限;
 *   - preemptible: 占位提示音(按键音)。正在播放不可抢占的提示音(报警)时,这类请求直接丢弃。
 * 和 qiji-hmi 不同的:硬件层(AD82128B 功放 / I2S1 / 混音通道 / 蓝牙下行)不搬,
 * 这里只通过 audio_platform_t 访问「声卡」,D211 板上实现是 RT-Thread 的 sound0(片上 DSPK),见 audio_manage.c。
 * 核心不依赖 RT-Thread,可以在 PC 上单测。 */

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdio.h>

#ifdef __cplusplus
extern "C" {
#endif

/* 提示音 ID:和 qiji-hmi hcn_alarm_manage.h 的 ALARM_WAV_* 数值一致,以后搬 alarm_manage 的规则表不用改 */
#define AUDIO_TONE_NONE         0u
#define AUDIO_TONE_600_1        1u   /* 600Hz 500on/500off 1 周期 */
#define AUDIO_TONE_744_6        2u   /* 744Hz 500on/500off 6 周期 */
#define AUDIO_TONE_LONG         3u   /* 长鸣(连续) */
#define AUDIO_TONE_SEATBELT     4u   /* 2Hz 短段循环(30s 上限) */
#define AUDIO_TONE_TURN         5u   /* 转向 click */
#define AUDIO_TONE_195_6        6u   /* 1.95Hz 400on/400off 6 循环 */
#define AUDIO_TONE_600_6        7u   /* 600Hz 500on/500off 6 循环 */
#define AUDIO_TONE_600_3        8u   /* 600Hz 500on/500off 3 循环 */
#define AUDIO_TONE_TURN_CLACK   9u   /* 转向 clack */
#define AUDIO_TONE_BTN_CHIME    10u  /* 按键操作音 */

#define AUDIO_TONE_IDLE_MS      10u  /* audio_tone_step() 空闲时建议的睡眠时间 */

/* 串口日志级别(printf,和 [design] page 那类日志同一个串口):
 *   0 = 不打(出错的 mw_loge 照常)
 *   1 = 默认:音量变化、报警类提示音的开始(不含按键音)
 *   2 = 全部:再加按键音、声卡打开 / 关闭和写了多少字节
 * 板上用 `hmi_audio_log [0|1|2]` 随时改。 */
#define AUDIO_LOG_DEFAULT       1
void audio_log_set_level(int level);   /* 钳位到 0~2 */
int  audio_log_get_level(void);

typedef struct {
    const char *path;        /* WAV 文件路径(内部会拷贝一份,不要求静态) */
    uint8_t     loops;       /* 0 = 循环直到 stop / max_ms;N = 播 N 遍 */
    uint32_t    max_ms;      /* 单次请求播放时长上限,0 = 不限 */
    uint8_t     preemptible; /* 1 = 占位提示音(按键音),不能打断不可抢占的提示音 */
    uint8_t     src;         /* 发声来源 AUDIO_SRC_*(audio_volume.h):决定用哪一路的音量;0 = 本地提示音 */
} audio_tone_req_t;

/* 声卡 / 时钟 / 锁,由平台提供。pcm_write 返回「调用者下次写之前该等多少毫秒」:
 * 阻塞式的真声卡返回 0(write 自己会阻塞);PC 模拟器的假声卡按数据时长返回,好让时间相关的逻辑和真机一致。 */
typedef struct {
    uint32_t (*now_ms)(void);                                     /* 单调毫秒时钟(必填) */
    int      (*pcm_open)(uint32_t samplerate, uint16_t channels); /* 0 = 成功;开声卡、开功放(必填) */
    uint32_t (*pcm_write)(const void *buf, size_t len);           /* 必填 */
    void     (*pcm_close)(void);                                  /* 必填 */
    void     (*set_volume)(uint8_t pct);                          /* 硬件音量 0~100;可为 NULL */
    void     (*lock)(void);                                       /* 可为 NULL(单线程) */
    void     (*unlock)(void);
} audio_platform_t;

typedef struct {
    uint32_t samplerate;
    uint16_t channels;
    uint16_t bits;
    long     data_offset;    /* data 块在文件里的偏移 */
    uint32_t data_size;      /* data 块字节数(已按文件实际大小截断) */
} audio_wav_t;

/** 解析 WAV 头(RIFF/WAVE、fmt、data;跳过 LIST 等其它块)。只收 16 位 PCM、1 或 2 声道。0 = 成功 */
int audio_wav_parse(FILE *f, audio_wav_t *out);

void audio_tone_init(const audio_platform_t *p);
const audio_platform_t *audio_tone_platform(void);

/** 登记一个提示音请求。0 = 已受理(含「被丢弃」);-1 = 参数非法 / 未初始化 */
int  audio_tone_play(const audio_tone_req_t *req);
/** 按 ID 播放,loops / max_ms / preemptible 取 qiji-hmi 报警规则里的默认值 */
int  audio_tone_play_id(uint16_t id);
int  audio_tone_play_id_src(uint16_t id, uint8_t src);   /* 指定发声来源(用那一路的音量) */
int  audio_tone_stop(void);
bool audio_tone_playing(void);          /* 正在播放或排队中 */
const char *audio_tone_path(uint16_t id);   /* ID -> WAV 路径,没有该资源返回 NULL */

/** 音频线程里循环调用:做不超过一块(4096B)的工作。返回建议的等待毫秒数(0 = 立即再调) */
uint32_t audio_tone_step(void);

#ifdef __cplusplus
}
#endif
#endif /* AUDIO_TONE_H */
