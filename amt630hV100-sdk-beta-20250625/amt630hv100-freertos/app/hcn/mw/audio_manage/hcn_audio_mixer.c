/**
 *******************************************************************************
 * @file    hcn_audio_mixer.c
 * @brief   提示音混音通道实现(设计方案第 5 章)
 * @author  och
 *
 * 数据流:提示音任务从 RomFS 块式读 WAV(流式,长文件不驻留)填单声道环形
 * 缓冲;主源写入播放设备前调用 audio_mixer_mix_into() 原位叠加,叠加时对
 * 主源施加 Ducking 闪避,输出过软限幅防削波。
 *******************************************************************************
 */
#include "audio_manage/hcn_audio_mixer.h"

#if defined(HCN_AUDIO_MANAGE_ENABLE)

#include <string.h>
#include "FreeRTOS.h"
#include "task.h"
#include "romfile.h"
#include "log/hcn_log.h"

/* ---------- 常量(设计方案 5.3 节) ---------- */
#define AMX_RING_SAMPLES     4096   /* 环形缓冲样本数(单声道,8KB) */
#define AMX_FILE_SAMPLES     512    /* 每次从文件读入的样本数(1KB) */
#define AMX_REFILL_MS        5      /* 供给任务轮询周期 */
#define AMX_TASK_STACK       (configMINIMAL_STACK_SIZE * 3)
#define AMX_TASK_PRIO        (configMAX_PRIORITIES / 2)

#define AMX_G_NEUT           16384  /* Q14 1.0x:正常主源增益 */
#define AMX_G_DUCK           6516   /* Q14 0.398x ≈ -8dB:Ducking 主源增益 */
#define AMX_ATT_STEP         22     /* attack 斜坡/样本(≈10ms 从 1.0 降到 duck) */
#define AMX_REL_STEP         1     /* release 斜坡/样本(≈224ms 回升) */
#define AMX_TONE_GAIN        16384  /* Q14 1.0x:提示音本体增益 */
#define AMX_PAN_M3DB         46341  /* Q16 0.707x:单声道扩双声道 -3dB */
#define AMX_LIMIT_KNEE       24576  /* 软限幅 knee(0.75FS,同 MIC 通道) */

/* ---------- 状态 ---------- */
static int16_t  s_ring[AMX_RING_SAMPLES];
static volatile uint32_t s_ridx;        /* 混音消费位置(样本) */
static volatile uint32_t s_widx;        /* 供给写入位置(样本) */
static volatile int s_playing;          /* 播放请求有效 */
static volatile int s_restart;         /* play API 置位:任务重新打开文件 */
static volatile char s_path[ROMFILE_NAME_MAX_LEN];
static volatile int s_loops;
static volatile TickType_t s_deadline;  /* max_ms 截止,0=不限 */
static volatile int s_env;              /* Q14 主源包络,初值 1.0x */
static int s_inited;
static uint32_t s_phase;               /* Q16 重采样相位(44100->主源) */static int32_t  s_prev;                /* 上一个已消费的提示音样本 */static uint32_t s_main_sr;             /* 当前主源采样率(变化时复位相位) */static uint32_t s_main_ch;             /* 当前主源声道数 */
static uint32_t amx_ring_used(void)
{
    return (s_widx - s_ridx) & (AMX_RING_SAMPLES - 1);
}

static uint32_t amx_ring_free(void)
{
    return AMX_RING_SAMPLES - 1 - amx_ring_used();
}

/* ---------- WAV 头解析(复刻 am.c tone 通道范式) ---------- */
struct amx_wave_format {
    uint16_t FormatTag;
    uint16_t Channels;
    uint32_t SamplesPerSec;
    uint32_t AvgBytesPerSec;
    uint16_t BlockAlign;
    uint16_t BitsPerSample;
};

/* 解析 RIFF/fmt/data 头;成功后文件定位于 data 块起始,返回 data 字节数,<0 失败 */
static int amx_parse_header(RomFile *file, uint16_t *samplerate)
{
    struct { char id[4]; uint32_t size; char format[4]; } riff;
    struct { char id[4]; uint32_t size; struct amx_wave_format fmt; } fmt;
    struct { char id[4]; uint32_t size; } data;
    int guard = 8;

    if (RomFileRead(file, &riff, sizeof(riff)) <= 0 ||
        memcmp(riff.id, "RIFF", 4) != 0 || memcmp(riff.format, "WAVE", 4) != 0)
        return -1;
    while (RomFileRead(file, &fmt, sizeof(fmt)) > 0) {
        if (memcmp(fmt.id, "fmt ", 4) == 0)
            break;
        RomFileSeek(file, (int)(fmt.size - sizeof(struct amx_wave_format)), SEEK_CUR);
        if (guard-- <= 0)
            return -1;
    }
    if (fmt.size > sizeof(struct amx_wave_format))
        RomFileSeek(file, (int)(fmt.size - sizeof(struct amx_wave_format)), SEEK_CUR);
    if (fmt.fmt.SamplesPerSec != 44100 || fmt.fmt.Channels != 1 ||
        fmt.fmt.BitsPerSample != 16) {
        /* 提示音资源约定 44100/16bit/mono;不符则拒播,防错速混音 */
        return -1;
    }
    guard = 8;
    while (RomFileRead(file, &data, sizeof(data)) > 0) {
        if (memcmp(data.id, "data", 4) == 0)
            break;
        RomFileSeek(file, (int)data.size, SEEK_CUR);
        if (guard-- <= 0)
            return -1;
    }
    *samplerate = 44100;
    return (int)data.size;
}

/* ---------- 供给任务:把 WAV 数据持续填进环形缓冲 ---------- */
static void amx_task(void *param)
{
    RomFile *file = NULL;
    uint32_t data_left = 0;
    int loops_left = 0;

    (void)param;
    for (;;) {
        if (!s_playing) {
            vTaskDelay(pdMS_TO_TICKS(20));
            continue;
        }

        if (s_restart) {                    /* 新请求:重开文件 */
            s_restart = 0;
            if (file) {
                RomFileClose(file);
                file = NULL;
            }
            portENTER_CRITICAL();
            char path[ROMFILE_NAME_MAX_LEN];
            memcpy(path, (const void *)s_path, sizeof(path));
            int req_loops = s_loops;
            TickType_t dl = s_deadline;
            portEXIT_CRITICAL();

            file = RomFileOpen(path);
            if (file == NULL) {
                hcn_log_warn("mixer tone open fail: %s", path);
                s_playing = 0;
                continue;
            }
            uint16_t sr;
            int sz = amx_parse_header(file, &sr);
            if (sz <= 0) {
                hcn_log_warn("mixer tone wav bad: %s", path);
                RomFileClose(file);
                file = NULL;
                s_playing = 0;
                continue;
            }
            data_left = (uint32_t)sz;
            loops_left = req_loops;
            s_ridx = s_widx = 0;            /* 清空在播内容 */
            (void)dl;
        }

        /* 时限检查 */
        if (s_deadline && xTaskGetTickCount() >= s_deadline) {
            s_playing = 0;
        }
        if (!s_playing) {
            if (file) { RomFileClose(file); file = NULL; }
            s_ridx = s_widx = 0;
            continue;
        }

        /* 填充:每次读 AMX_FILE_SAMPLES 样本,余量足则小睡 */
        if (file && amx_ring_free() >= AMX_FILE_SAMPLES && data_left > 0) {
            int16_t tmp[AMX_FILE_SAMPLES];
            size_t want_bytes = (data_left > sizeof(tmp)) ? sizeof(tmp) : data_left;
            int len = RomFileRead(file, tmp, want_bytes);
            if (len > 0) {
                int samples = len / (int)sizeof(int16_t);
                for (int i = 0; i < samples; i++) {
                    s_ring[s_widx & (AMX_RING_SAMPLES - 1)] = tmp[i];
                    s_widx++;
                }
                data_left -= (uint32_t)len;
            } else {
                data_left = 0;              /* IO 异常按 EOF 处理 */
            }
        }

        if (data_left == 0) {                /* 本遍播完 */
            if (loops_left > 1 || loops_left == 0) {
                if (loops_left > 1)
                    loops_left--;
                RomFileSeek(file, 0, SEEK_SET); /* 从头再来(loops=0 循环到 stop) */
                uint16_t sr;
                int sz = amx_parse_header(file, &sr);
                data_left = (sz > 0) ? (uint32_t)sz : 0;
                if (sz <= 0)
                    s_playing = 0;
            } else {                        /* loops==1 播完自然结束 */
                /* 等缓冲排空再收工 */
                if (amx_ring_used() == 0) {
                    s_playing = 0;
                    RomFileClose(file);
                    file = NULL;
                } else {
                    vTaskDelay(pdMS_TO_TICKS(AMX_REFILL_MS));
                }
                continue;
            }
        }
        vTaskDelay(pdMS_TO_TICKS(AMX_REFILL_MS));
    }
}

/* ---------- 公开 API ---------- */
int audio_mixer_init(void)
{
    if (s_inited)
        return 0;
    s_ridx = s_widx = 0;
    s_playing = s_restart = 0;
    s_env = AMX_G_NEUT;
    if (xTaskCreate(amx_task, "am_mix", AMX_TASK_STACK, NULL,
                    AMX_TASK_PRIO, NULL) != pdPASS) {
        hcn_log_error("mixer task create fail");
        return -1;
    }
    s_inited = 1;
    return 0;
}

int audio_mixer_tone_play(const char *path, int loops, uint32_t max_ms)
{
    if (!s_inited || path == NULL || path[0] == '\0')
        return -1;
    if (strlen(path) >= ROMFILE_NAME_MAX_LEN)
        return -2;

    portENTER_CRITICAL();
    strncpy((char *)s_path, path, ROMFILE_NAME_MAX_LEN - 1);
    ((char *)s_path)[ROMFILE_NAME_MAX_LEN - 1] = '\0';
    s_loops = (loops >= 0) ? loops : 0;
    s_deadline = max_ms ? (xTaskGetTickCount() + pdMS_TO_TICKS(max_ms)) : 0;
    s_restart = 1;          /* 新请求打断旧请求(单通道互斥) */
    s_playing = 1;
    portEXIT_CRITICAL();
    return 0;
}

void audio_mixer_tone_stop(void)
{
    s_playing = 0;
}

int audio_mixer_tone_active(void)
{
    return (s_playing && amx_ring_used() > 0) ? 1 : 0;
}

/* 从环形缓冲取一个提示音样本;空则返回 0(叠加层欠载=静音,主源不受损) */
static int32_t amx_ring_pop(void)
{
    if (s_ridx == s_widx)
        return 0;
    int32_t v = s_ring[s_ridx & (AMX_RING_SAMPLES - 1)];
    s_ridx++;
    return v;
}

/* 预览下一个提示音样本(不消费);空则返回 last(插值用) */static int32_t amx_ring_peek(int32_t last){    if (s_ridx == s_widx)        return last;    return s_ring[s_ridx & (AMX_RING_SAMPLES - 1)];}/* 提示音混音补偿增益(Q14, audio_manage 按用户音量 vs 固定格换算写入) */static volatile uint32_t s_tone_gain = AMX_TONE_GAIN;
void audio_mixer_set_tone_gain(uint32_t gain_q14)
{
    s_tone_gain = gain_q14;
}
/* 软限幅:knee 以下线性,以上二次曲线压回(与 MIC 通道同款) */
static inline int32_t amx_soft_limit(int32_t v)
{
    int32_t a = (v >= 0) ? v : -v;

    /* 输入钳位:主源+提示音的叠加和可超 32767(如 FM 峰值 ~18k + 按键音
     * ~23k -> 和 40k+),而下方二次曲线按 a<=32767 设计——超幅输入会使
     * t/soft/out 发散(out 可达 5 万+),(int16_t) 强转回绕成极性翻转毛刺,
     * 听感为按键音叠加瞬间的"咔"爆音。钳位后超幅区退化为硬削顶,仅发生
     * 在叠加瞬间,远优于回绕;a<=32767 的正常域行为不变。 */
    if (a > 32767) {
        return (v >= 0) ? 32767 : -32767;
    }

    if (a > AMX_LIMIT_KNEE) {
        int32_t t = (int32_t)(((int64_t)(a - AMX_LIMIT_KNEE) << 15) /
                              (32767 - AMX_LIMIT_KNEE));
        int32_t soft = (int32_t)(((int64_t)t * t) >> 15);
        int32_t out = AMX_LIMIT_KNEE +
                      (int32_t)(((int64_t)(32767 - AMX_LIMIT_KNEE) * soft) >> 15);
        v = (v >= 0) ? out : -out;
    }
    return v;
}

void audio_mixer_mix_into(int16_t *buf, uint32_t bytes,
                          uint32_t samplerate, uint32_t channels)
{
    uint32_t frames;
    uint32_t i;
    uint32_t step;

    if (!s_inited)
        return;
    if (samplerate == 0 || (channels != 1 && channels != 2))
        return;                 /* 异常格式不混(防御) */
    frames = bytes / (2 * channels);
    if (frames == 0)
        return;

    /* 主源格式变化(源切换/重配)时复位重采样相位 */
    if (samplerate != s_main_sr || channels != s_main_ch) {
        s_main_sr = samplerate;
        s_main_ch = channels;
        s_phase = 0;
        s_prev = 0;
    }

    /* 提示音 44100Hz -> 主源采样率 的重采样步进(Q16) */
    step = (uint32_t)(((uint64_t)44100 << 16) / samplerate);

    for (i = 0; i < frames; i++) {
        int32_t t;
        int32_t l, r;

        /* Ducking 包络:提示音活动时压主源,空闲时回升(线性斜坡) */
        if (s_playing && amx_ring_used() > 0) {
            s_env -= AMX_ATT_STEP;
            if (s_env < AMX_G_DUCK)
                s_env = AMX_G_DUCK;
        } else {
            s_env += AMX_REL_STEP;
            if (s_env > AMX_G_NEUT)
                s_env = AMX_G_NEUT;
        }

        /* 提示音样本:按相位消费 44100Hz 环形流并线性插值到主源采样率 */
        s_phase += step;
        while (s_phase >= 0x10000) {
            s_prev = amx_ring_pop();
            s_phase -= 0x10000;
        }
        t = (int32_t)(((int64_t)(s_prev +
            (((amx_ring_peek(s_prev) - s_prev) * (int32_t)s_phase) >> 16)) *
            s_tone_gain) >> 14);

        /* 声道映射:立体声 -3dB 扩展,单声道直加 */
        if (channels == 2) {
            t = (int32_t)(((int64_t)t * AMX_PAN_M3DB) >> 16);
            l = (int32_t)(((int64_t)buf[2 * i] * s_env) >> 14) + t;
            r = (int32_t)(((int64_t)buf[2 * i + 1] * s_env) >> 14) + t;
            buf[2 * i]     = (int16_t)amx_soft_limit(l);
            buf[2 * i + 1] = (int16_t)amx_soft_limit(r);
        } else {
            l = (int32_t)(((int64_t)buf[i] * s_env) >> 14) + t;
            buf[i] = (int16_t)amx_soft_limit(l);
        }
    }
}


#endif /* HCN_AUDIO_MANAGE_ENABLE */
