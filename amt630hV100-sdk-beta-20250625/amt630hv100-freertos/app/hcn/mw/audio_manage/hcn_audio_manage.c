/**
*
* @file hcn_audio_manage.c
*
* @brief 音频管理中间件实现:统一管控蓝牙音乐/通话下行、通话上行 MIC 录音、
*        收音环回。复用 audio_dev_* 高层接口、fscbt_push_mic_data 上行接口、
*        aw88082/ad82128b 功放接口。
*        硬件拓扑:I2S1 播放->AD82128B;I2S0 采集<-两颗 ES7243E
*        (MIC/收音,GPIO 硬件切换器选择,高电平 MIC/低电平收音)。
*
*        宏控制(三层,均只需确保各个开关任意组合本文件可独立编译):
*          1. HCN_AUDIO_MANAGE_ENABLE - 模块总开关;关闭时整文件为空,
*             对应头文件(hcn_audio_manage.h)的类型/接口也不导出,调用方
*             hcn_mw_init 亦被同宏保护,故无悬空引用。
*          2. AUDIO_REPLAY          - 下行播放能力(I2S1->功放;BT 音乐/通话
*             下行、收音出音;音量/静音/功放均在此)。
*          3. AUDIO_RECORD          - 上行采集能力(ES7243E->I2S0;通话上行
*             MIC、收音采录、mux 切换均在此)。
*          AUDIO_REPLAY / AUDIO_RECORD 均在 board.h 定义。
*
* @ingroup PackageName
* (note: this needs exactly one @defgroup somewhere)
*
* @date	2026/08/21
* @author och
*
*/
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <stdbool.h>
#include "FreeRTOS.h"
#include "task.h"
#include "semphr.h"
#include "board.h"
#include "audio.h"
#include "config/hcn_config.h"
#include "hal_gpio/hal_gpio.h"
#include "log/hcn_log.h"
#include "fsc_bt.h"
#include "fscbt_interface.h"
#include "audio_manage/hcn_audio_manage.h"

/* ========================================================================
 * 模块总开关:仅在 HCN_AUDIO_MANAGE_ENABLE 时编译全部实现。
 * 关闭时整文件为空(公共函数的唯一调用方 hcn_mw_init.c 亦被同宏保护)。
 * ======================================================================== */
#if defined(HCN_AUDIO_MANAGE_ENABLE)

/* ---------- 下行/上行能力子开关(由 board.h 的 AUDIO_REPLAY/AUDIO_RECORD 决定) ---------- */
#if defined(AUDIO_REPLAY)
#define AM_REPLAY_EN 1
#else
#define AM_REPLAY_EN 0
#endif

#if defined(AUDIO_RECORD)
#define AM_RECORD_EN 1
#else
#define AM_RECORD_EN 0
#endif

#define AM_ULINK_BUF_COUNT   2     ///< 上行录音 ping-pong 缓冲数
#define AM_ULINK_FRAME_SIZE  1024  ///< 上行每帧字节(参考 wavrecord RECORD_REQ_SIZE)

/* ====== 功放抽象(下行,仅 AUDIO_REPLAY):按配置宏选择 ====== */
/* AD82128B:芯片寄存器初始化延迟到 AM_PA_START()(要求 I2S BCLK/LRCK 已稳定,
 * 由 audio_manage_start 先 audio_dev_configure 再 am_pa_open 保证)。 */
#if AM_REPLAY_EN
#if defined(HCN_AUDIO_PA_TYPE)
#if   HCN_AUDIO_PA_TYPE == HCN_AUDIO_PA_AD82128B
#define AM_PA_INIT()      ad82128b_init()
#define AM_PA_START()     ad82128b_pa_start()
#define AM_PA_STOP()      ad82128b_pa_stop()
#define AM_PA_VOL(v)      ad82128b_set_volume(v)
#define AM_PA_MUTE(m)     ad82128b_set_mute(m)      /* 硬件静音寄存器(reg 0x02 bit6) */
#define AM_PA_SR(r)       ad82128b_set_samplerate(r) /* 88.2/96k 双速置位(reg 0x01 bit5) */
#define AM_PA_RETRY_PREP()  do { } while (0)  /* AD82128B 上电初始化时序自带,无需预处理 */
#else
#define AM_PA_INIT()      aw88082_init()
#define AM_PA_START()     aw_pa_start()
#define AM_PA_STOP()      aw_pa_stop()
#define AM_PA_VOL(v)      aw_set_volume(v)
#define AM_PA_MUTE(m)     do { } while (0)   /* AW88082 无独立静音接口,由音量 0 实现 */
#define AM_PA_SR(r)       do { } while (0)   /* AW88082 采样率由内部检测自适应 */
/* 参照 hcn_bt_parse.c open_audio():AW88082 直接 start 会失败,须
 * 先延时稳定 -> stop 复位 -> 再延时,然后才允许 start(重试机制见 am_pa_open) */
#define AM_PA_RETRY_PREP()  do { \
    vTaskDelay(pdMS_TO_TICKS(200)); \
    AM_PA_STOP(); \
    vTaskDelay(pdMS_TO_TICKS(100)); \
} while (0)
#endif
#else
#define AM_PA_INIT()      aw88082_init()
#define AM_PA_START()     aw_pa_start()
#define AM_PA_STOP()      aw_pa_stop()
#define AM_PA_VOL(v)      aw_set_volume(v)
#define AM_PA_MUTE(m)     do { } while (0)   /* AW88082 无独立静音接口,由音量 0 实现 */
#define AM_PA_SR(r)       do { } while (0)   /* AW88082 采样率由内部检测自适应 */
/* 参照 hcn_bt_parse.c open_audio():AW88082 直接 start 会失败,须
 * 先延时稳定 -> stop 复位 -> 再延时,然后才允许 start(重试机制见 am_pa_open) */
#define AM_PA_RETRY_PREP()  do { \
    vTaskDelay(pdMS_TO_TICKS(200)); \
    AM_PA_STOP(); \
    vTaskDelay(pdMS_TO_TICKS(100)); \
} while (0)
#endif
#endif /* AM_REPLAY_EN */

/* ====== AW88082 开 PA 前的 BCLK 预热(AD82128B 无需) ======
 * AW88082 的 PLL 以 I2S BCLK 为参考时钟(aw_pa_start->aw_syspll_check
 * 读 reg0x01 bit0);而 I2S BCLK 要等首次 audio_dev_write 触发
 * audio_replay_start->.start->ark_i2s_startup 才输出,audio_dev_configure
 * 只 set_params 不起 BCLK。am_pa_open 若在 write 前调用,PLL 锁不上
 * (build_log: reg0x01 恒 0x0020)。故 AW88082 分支在开 PA 前先写一帧静音。 */
#if AM_REPLAY_EN
#if defined(HCN_AUDIO_PA_TYPE) && (HCN_AUDIO_PA_TYPE == HCN_AUDIO_PA_AD82128B)
#define AM_PA_PRIME_BCLK()  do { } while (0)   /* AD82128B 自带上电时序,无需预热 */
#else
#define AM_PA_PRIME_BCLK()  am_prime_i2s_bclk()
#endif
#endif /* AM_REPLAY_EN */

/* ====== ADC 抽象(上行,仅 AUDIO_RECORD):ES7243E 双实例切换 ====== */
#if AM_RECORD_EN
#if defined(AUDIO_CODEC_ADC_IC) && (AUDIO_CODEC_ADC_IC == AUDIO_CODEC_ADC_ES7243E)
#define AM_ADC_SELECT(idx)  es7243e_select(idx)   /* 切换 ES7243E 实例并重新初始化 */
#else
#define AM_ADC_SELECT(idx)  do { } while (0)      /* 单 codec/无 codec 无需切换 */
#endif
#endif /* AM_RECORD_EN */

/* ====== 模块内部状态(单例) ====== */
static SemaphoreHandle_t   g_mutex = NULL;       ///< 保护源切换/配置
static audio_src_e         g_active_src = AUDIO_SRC_NONE;

#if AM_REPLAY_EN
static struct audio_device *g_play_audio = NULL; ///< I2S1 播放设备(->AD82128B,惰性 open)
static audio_format_t      g_cur_fmt = {0};
static uint8_t             g_volume = 0;
static uint8_t             g_mute = 0;
static int                 g_pa_ref = 0;          ///< 功放引用计数(仅下行计入)
#endif /* AM_REPLAY_EN */

#if AM_RECORD_EN
static struct audio_device *g_record_audio = NULL; ///< I2S0 录音设备(<-ES7243E)
static audio_uplink_src_e  g_uplink_src = UPLINK_SRC_NONE; ///< 当前上行源(MIC/收音互斥)
static int                 g_mux_is_mic = 1;     ///< 切换器当前通道:1=MIC 0=收音

/* 上行录音 ping-pong 缓冲池 */
static uint8_t            *g_ulink_buf[AM_ULINK_BUF_COUNT] = {NULL};
static int                 g_ulink_idx = 0;
#endif /* AM_RECORD_EN */

/* ============== 功放辅助(下行) ============== */
#if AM_REPLAY_EN

#if !defined(HCN_AUDIO_PA_TYPE) || (HCN_AUDIO_PA_TYPE != HCN_AUDIO_PA_AD82128B)
/* AW88082 专用:开 PA 前先写一帧静音,触发 audio_replay_start->ark_i2s_startup,
 * 使 I2S BCLK/LRCK 起振,供 AW88082 PLL 锁定参考时钟。
 * 即便 replay 队列为空,框架仍会发零帧并启动 DMA 持续输出 BCLK,
 * 故写一块静音即可。AD82128B 不需要,本函数仅 AW88082 分支编译。 */
static void am_prime_i2s_bclk(void)
{
    static uint8_t silence[AUDIO_REPLAY_MP_BLOCK_SIZE];

    if (g_play_audio == NULL) {
        return;
    }
    memset(silence, 0, sizeof(silence));
    audio_dev_write(g_play_audio, silence, sizeof(silence));
    hcn_log_info("prime i2s bclk for aw88082 pll");
}
#endif

static int am_pa_open(void)
{
    if (g_pa_ref > 0) { g_pa_ref++; return 0; }

    /* 参照 hcn_bt_parse.c open_audio():AW88082 直接 start 会失败,
     * 须按"延时->stop->延时->start"时序并重试(预处理由 AM_PA_RETRY_PREP 实现) */
    int ret = -1;
    uint8_t try_times = 2;
    do {
        AM_PA_RETRY_PREP();
        ret = AM_PA_START();
        if (ret == 0) {
            g_pa_ref = 1;
        } else {
            hcn_log_error("pa start failed, try_times=%d", try_times);
        }
        try_times--;
    } while ((try_times > 0) && (ret != 0));

    return ret;
}

static void am_pa_close(void)
{
    if (g_pa_ref > 0) g_pa_ref--;
    if (g_pa_ref <= 0) {
        g_pa_ref = 0;
        vTaskDelay(pdMS_TO_TICKS(20));  /* 参照 hcn_bt_parse.c stop_audio:停前留缓冲排空 */
        AM_PA_STOP();
    }
}

static void am_pa_apply_volume(void)
{
    uint32_t reg = 0;
    if (!g_mute && g_volume > 0) {
        /* 0-100 线性映射到 0-0xFF
         * AD82128B: 0x00~0xFF 对应 -103.5~+24dB,0.5dB/step;
         * AW88082: 0 等效静音 */
        reg = ((uint32_t)g_volume * 0xFF) / 100;
    }
    /* AD82128B 走硬件静音寄存器;AW88082 回退类型靠 reg=0 静音 */
    AM_PA_MUTE(g_mute ? 1 : 0);
    AM_PA_VOL(reg);
}
#endif /* AM_REPLAY_EN */

/* ============== ES7243E 输入通道切换(上行) ============== */
/* mux GPIO:高电平选 MIC,低电平选收音(见 hcn_config.h) */
#if AM_RECORD_EN
static void am_adc_mux_set(int mic)
{
    hal_gpio_set_output(HCN_AUDIO_ADC_MUX_GPIO,
                        mic ? HCN_AUDIO_ADC_MUX_MIC : HCN_AUDIO_ADC_MUX_RADIO);
}

/* 切换器恢复默认 MIC 通道(无录音进行时调用,无需消抖延时) */
static void am_adc_mux_default(void)
{
    if (g_mux_is_mic != 1) {
        AM_ADC_SELECT(ES7243E_IDX_MIC);
        am_adc_mux_set(1);
        g_mux_is_mic = 1;
        hcn_log_info("adc mux -> mic(default)");
    }
}

/* ============== 上行录音缓冲池 ============== */
static uint8_t *am_ulink_get_buffer(int size)
{
    int idx = g_ulink_idx % AM_ULINK_BUF_COUNT;
    if (g_ulink_buf[idx] == NULL) {
        g_ulink_buf[idx] = pvPortMalloc(size);
        if (g_ulink_buf[idx] == NULL) {
            hcn_log_error("ulink buf malloc fail");
            return NULL;
        }
    }
    g_ulink_idx++;
    return g_ulink_buf[idx];
}

static void am_ulink_free_buffers(void)
{
    int i;
    for (i = 0; i < AM_ULINK_BUF_COUNT; i++) {
        if (g_ulink_buf[i]) {
            vPortFree(g_ulink_buf[i]);
            g_ulink_buf[i] = NULL;
        }
    }
    g_ulink_idx = 0;
}

/* ============== 上行录音回调(参考 wavrecord_callback) ==============
 * 每帧录满触发:按当前上行源分发已满数据,并设置下一帧接收 buffer。
 * - MIC  :推给蓝牙通话上行;
 * - 收音 :环回写 I2S1 播放设备(经功放出声)。
 */
static int am_record_callback(struct audio_device *audio)
{
    int ret = -1;

    if (audio && audio->record) {
        int size = audio->record->buf_info.total_size;
        if (size > 0) {
            uint8_t *filled = audio->record->buf_info.buffer;  /* 刚录满的帧 */
            uint8_t *nextbuf = am_ulink_get_buffer(size);
            if (nextbuf) {
                if (filled) {
                    if (g_uplink_src == UPLINK_SRC_RADIO) {
                        /* 收音环回:录满帧直接写播放设备(需下行已启且有播放设备) */
#if AM_REPLAY_EN
                        if (g_active_src == AUDIO_SRC_RADIO && g_play_audio)
                            audio_dev_write(g_play_audio, filled, (unsigned short)size);
#endif
                    } else {
                        /* 通话 MIC:推给蓝牙上行 */
                        fscbt_push_mic_data(filled, (unsigned short)size);
                    }
                }
                /* 设置下一帧接收 buffer(无需拷贝) */
                audio_dev_record_set_param(audio, nextbuf, size);
                ret = 0;
            }
        } else {
            hcn_log_warn("record invalid size:%d", size);
        }
    }
    return ret;
}

/* ============== 上行开关(内部,调用方持 g_mutex) ============== */
static int am_uplink_open(audio_uplink_src_e src, const audio_format_t *fmt)
{
    int want_mic = (src == UPLINK_SRC_MIC);

    /* 已在录,先停 */
    if (g_record_audio) {
        audio_dev_record_stop(g_record_audio);
        audio_dev_close(g_record_audio, AUDIO_FLAG_RECORD);
        g_record_audio = NULL;
    }

    /* 通道变化:切 ES7243E 实例 + 硬件 mux,等待稳定消抖
     * (mux 已在目标通道时跳过,避免通话起播白白延迟 500ms) */
    if (g_mux_is_mic != want_mic) {
        AM_ADC_SELECT(want_mic ? ES7243E_IDX_MIC : ES7243E_IDX_RADIO);
        am_adc_mux_set(want_mic);
        g_mux_is_mic = want_mic;
        vTaskDelay(pdMS_TO_TICKS(HCN_AUDIO_MUX_SETTLE_MS));
    }
    g_uplink_src = src;

    g_record_audio = audio_dev_open(AUDIO_FLAG_RECORD);
    if (g_record_audio == NULL) {
        hcn_log_error("open record audio fail");
        g_uplink_src = UPLINK_SRC_NONE;
        return -1;
    }

    struct audio_caps caps = {0};
    caps.main_type               = AUDIO_TYPE_INPUT;
    caps.sub_type                = AUDIO_DSP_PARAM;
    caps.udata.config.samplerate = fmt->samplerate;
    caps.udata.config.channels   = fmt->channels;
    caps.udata.config.samplebits = fmt->samplebits;
    audio_dev_configure(g_record_audio, &caps);

    audio_dev_register_record_callback(g_record_audio, am_record_callback);

    uint8_t *buf = am_ulink_get_buffer(AM_ULINK_FRAME_SIZE);
    if (buf == NULL || audio_dev_record_set_param(g_record_audio, buf, AM_ULINK_FRAME_SIZE) != 0) {
        hcn_log_error("record set param fail");
        audio_dev_close(g_record_audio, AUDIO_FLAG_RECORD);
        g_record_audio = NULL;
        g_uplink_src = UPLINK_SRC_NONE;
        return -1;
    }

    audio_dev_record_start(g_record_audio);
    hcn_log_info("uplink start src=%d sr=%d ch=%d", src, fmt->samplerate, fmt->channels);
    return 0;
}

static void am_uplink_close(void)
{
    if (g_record_audio) {
        audio_dev_record_stop(g_record_audio);
        audio_dev_close(g_record_audio, AUDIO_FLAG_RECORD);
        g_record_audio = NULL;
    }
    am_ulink_free_buffers();
    g_uplink_src = UPLINK_SRC_NONE;
}
#endif /* AM_RECORD_EN */

/* ============== 下行开关(内部,调用方持 g_mutex) ============== */
static int am_stop_locked(audio_src_e src)
{
    if (g_active_src != src) {
        hcn_log_warn("stop src=%d not active(active=%d)", src, g_active_src);
        return 0;
    }

#if AM_REPLAY_EN
    if (g_play_audio) {
        audio_dev_close(g_play_audio, AUDIO_FLAG_REPLAY);
        g_play_audio = NULL;
    }
#endif

    if (src == AUDIO_SRC_RADIO) {
        /* 收音停:释放上行环回采集,切换器恢复默认 MIC */
#if AM_RECORD_EN
        am_uplink_close();
        am_adc_mux_default();
#endif
    }

#if AM_REPLAY_EN
    am_pa_close();
#endif
    g_active_src = AUDIO_SRC_NONE;

    hcn_log_info("stop src=%d", src);
    return 0;
}

static int am_start_locked(audio_src_e src, const audio_format_t *fmt)
{
    /* 优先级:通话 > 音乐 > 收音。通话进行中收音不允许启动 */
    if (src == AUDIO_SRC_RADIO && g_active_src == AUDIO_SRC_BT_CALL) {
        hcn_log_warn("radio start rejected: bt call active");
        return -1;
    }

    /* 互斥:停旧源(收音被停时其上行采集与 mux 一并释放) */
    if (g_active_src != AUDIO_SRC_NONE)
        am_stop_locked(g_active_src);

#if AM_REPLAY_EN
    /* 播放设备若已开,先关再按新格式重配 */
    if (g_play_audio != NULL) {
        audio_dev_close(g_play_audio, AUDIO_FLAG_REPLAY);
        g_play_audio = NULL;
    }

    /* 打开 I2S1 播放设备(参考 wavplay_thread) */
    g_play_audio = audio_dev_open(AUDIO_FLAG_REPLAY);
    if (g_play_audio == NULL) {
        hcn_log_error("open replay audio fail");
        return -1;
    }

    struct audio_caps caps = {0};
    caps.main_type               = AUDIO_TYPE_OUTPUT;
    caps.sub_type                = AUDIO_DSP_PARAM;
    caps.udata.config.samplerate = fmt->samplerate;
    caps.udata.config.channels   = fmt->channels;
    caps.udata.config.samplebits = fmt->samplebits;
    audio_dev_configure(g_play_audio, &caps);

    g_cur_fmt = *fmt;
#endif /* AM_REPLAY_EN */

    g_active_src = src;

#if AM_RECORD_EN
    if (src == AUDIO_SRC_RADIO) {
        /* 收音:打开收音 ES7243E 采集环回(内部含 mux 切换+消抖延时) */
        if (am_uplink_open(UPLINK_SRC_RADIO, fmt) < 0) {
            hcn_log_error("radio uplink open fail");
#if AM_REPLAY_EN
            audio_dev_close(g_play_audio, AUDIO_FLAG_REPLAY);
            g_play_audio = NULL;
#endif
            g_active_src = AUDIO_SRC_NONE;
            return -1;
        }
    }
#endif /* AM_RECORD_EN */

    /* 打开功放并应用音量。
     * AD82128B 首次 pa_start 会做芯片完整初始化(依赖 I2S 时钟已稳定),
     * 因此必须在 audio_dev_configure 之后调用。 */

#if AM_REPLAY_EN
    /* AW88082:开 PA 前先喂一帧静音,使 I2S BCLK 起振供 PLL 锁定参考
     * (AD82128B 分支为空操作)。须在 audio_dev_configure 之后,使 I2S
     * 参数已就绪。 */
    AM_PA_PRIME_BCLK();
    if (am_pa_open() < 0) {
        hcn_log_error("pa open fail, src=%d", src);
    } else {
        /* 通知功放采样率(AD82128B: 88.2/96k 需置双速位) */
        AM_PA_SR(fmt->samplerate);
    }
   am_pa_apply_volume();
#endif /* AM_REPLAY_EN */

    hcn_log_info("start src=%d sr=%d ch=%d", src, fmt->samplerate, fmt->channels);
    return 0;
}

/* ============== 蓝牙 PCM 回调 ============== */
static int am_bt_play_state_cb(BT_PLAY_STATE_E state, unsigned short samplerate, unsigned char channel)
{
    audio_format_t fmt = {0};

    hcn_log_info("bt play state %d sr %d ch %d", state, samplerate, channel);

    fmt.samplerate = samplerate;
    fmt.channels   = channel ? channel : 1;
    fmt.samplebits = 16;

    switch (state) {
    case BT_A2DP_PLAY_START:
        /* 音乐起播:am_start_locked 内部先停旧源(含收音,mux 回 MIC) */
        audio_manage_start(AUDIO_SRC_BT_MUSIC, &fmt);
        break;
    case BT_A2DP_PLAY_STOP:
        audio_manage_stop(AUDIO_SRC_BT_MUSIC);
        break;
    case BT_HFP_PLAY_START:
        /* 通话起播(优先级最高,打断音乐/收音):
         * 停收音时 mux 已恢复 MIC,上行 MIC 无需再等切换消抖 */
        audio_manage_start(AUDIO_SRC_BT_CALL, &fmt);
#if AM_RECORD_EN
        /* 开上行 MIC 推送给蓝牙通话 */
        audio_manage_uplink_start(UPLINK_SRC_MIC, &fmt);
#endif
        break;
    case BT_HFP_PLAY_STOP:
#if AM_RECORD_EN
        audio_manage_uplink_stop();
#endif
        audio_manage_stop(AUDIO_SRC_BT_CALL);
        break;
    default:
        hcn_log_warn("unknown bt play state %d", state);
        break;
    }
    return 0;
}

static int am_bt_a2dp_pcm_data_cb(unsigned char *buffer, unsigned short length)
{
#if AM_REPLAY_EN
    /* 蓝牙音乐下行:直接写入 I2S1 播放设备 */
    if (g_active_src == AUDIO_SRC_BT_MUSIC && g_play_audio && buffer && length) {
        audio_dev_write(g_play_audio, buffer, length);
    }
#endif
    (void)buffer;
    (void)length;
    return 0;
}

static int am_bt_hfp_spk_pcm_data_cb(unsigned char *buffer, unsigned short length)
{
#if AM_REPLAY_EN
    /* 蓝牙通话下行:直接写入 I2S1 播放设备(1ch PCM 由 I2S 配置处理) */
    if (g_active_src == AUDIO_SRC_BT_CALL && g_play_audio && buffer && length) {
        audio_dev_write(g_play_audio, buffer, length);
    }
#endif
    (void)buffer;
    (void)length;
    return 0;
}

/* ============== 公开 API ============== */
int audio_manage_init(void)
{
    if (g_mutex) {
        hcn_log_info("audio manage has initialized");
        return 0;
    }

    g_mutex = xSemaphoreCreateMutex();
    if (g_mutex == NULL) {
        hcn_log_error("create mutex failed");
        return -1;
    }

    g_active_src = AUDIO_SRC_NONE;

#if AM_REPLAY_EN
    /* 功放初始化:
     * - 供电 GPIO 已在 hcn_power_io_init 拉高;
     * - AD82128B 此时仅打开 I2C,芯片寄存器初始化延迟到首次
     *   am_pa_open()(要求 BCLK/LRCK 稳定后再 init 芯片)。 */
    AM_PA_INIT();
    g_volume = HCN_AUDIO_DFL_VOLUME;
    g_mute = 0;
    g_play_audio = NULL;
    g_pa_ref = 0;
#endif /* AM_REPLAY_EN */

#if AM_RECORD_EN
    g_record_audio = NULL;
    g_uplink_src = UPLINK_SRC_NONE;

    /* 切换器默认置 MIC 通道(高电平),后续收音/通话按需切换 */
    am_adc_mux_set(1);
    g_mux_is_mic = 1;
#endif /* AM_RECORD_EN */

    /* 注册蓝牙 PCM 回调(接管 fsc_bt_register_pcm_interface);
     * 各源取值在回调内已按下行/上行能力进一步裁剪。 */
    bt_sw_cfg_t bt_sw_cfg = {0};
    bt_sw_cfg.play_state_cb = am_bt_play_state_cb;
    bt_sw_cfg.a2dp_cb       = am_bt_a2dp_pcm_data_cb;
    bt_sw_cfg.hfp_spk_cb    = am_bt_hfp_spk_pcm_data_cb;
    fsc_bt_register_pcm_interface((void *)&bt_sw_cfg);

    hcn_log_info("audio manage init ok (pa=%d replay=%d record=%d)",
                 AM_REPLAY_EN ? HCN_AUDIO_PA_TYPE : 0, AM_REPLAY_EN, AM_RECORD_EN);
    return 0;
}

int audio_manage_start(audio_src_e src, const audio_format_t *fmt)
{
    int ret;

    if (fmt == NULL) {
        hcn_log_error("fmt null");
        return -1;
    }

    if (xSemaphoreTake(g_mutex, portMAX_DELAY) != pdTRUE) {
        hcn_log_error("take mutex fail");
        return -1;
    }

    ret = am_start_locked(src, fmt);

    xSemaphoreGive(g_mutex);
    return ret;
}

int audio_manage_stop(audio_src_e src)
{
    int ret;

    if (xSemaphoreTake(g_mutex, portMAX_DELAY) != pdTRUE) {
        hcn_log_error("take mutex fail");
        return -1;
    }

    ret = am_stop_locked(src);

    xSemaphoreGive(g_mutex);
    return ret;
}

#if AM_REPLAY_EN
int audio_manage_set_volume(uint8_t vol)
{
    if (xSemaphoreTake(g_mutex, portMAX_DELAY) != pdTRUE)
        return -1;
    g_volume = (vol > 100) ? 100 : vol;
    am_pa_apply_volume();
    xSemaphoreGive(g_mutex);
    hcn_log_info("set volume %d", g_volume);
    return 0;
}

int audio_manage_set_mute(int mute)
{
    if (xSemaphoreTake(g_mutex, portMAX_DELAY) != pdTRUE)
        return -1;
    g_mute = mute ? 1 : 0;
    am_pa_apply_volume();
    xSemaphoreGive(g_mutex);
    hcn_log_info("set mute %d", g_mute);
    return 0;
}
#endif /* AM_REPLAY_EN */

audio_src_e audio_manage_get_active_src(void)
{
    /* 读枚举为原子操作,免锁 */
    return g_active_src;
}

#if AM_RECORD_EN
int audio_manage_uplink_start(audio_uplink_src_e src, const audio_format_t *fmt)
{
    int ret;

    if (fmt == NULL || src == UPLINK_SRC_NONE) {
        hcn_log_error("uplink param invalid");
        return -1;
    }

    if (xSemaphoreTake(g_mutex, portMAX_DELAY) != pdTRUE)
        return -1;

    ret = am_uplink_open(src, fmt);

    xSemaphoreGive(g_mutex);
    return ret;
}

int audio_manage_uplink_stop(void)
{
    if (xSemaphoreTake(g_mutex, portMAX_DELAY) != pdTRUE)
        return -1;

    am_uplink_close();
    am_adc_mux_default();

    xSemaphoreGive(g_mutex);
    hcn_log_info("uplink stop");
    return 0;
}
#endif /* AM_RECORD_EN */

#endif /* HCN_AUDIO_MANAGE_ENABLE */