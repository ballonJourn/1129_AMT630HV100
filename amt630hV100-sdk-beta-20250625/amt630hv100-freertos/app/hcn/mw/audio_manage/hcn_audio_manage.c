/**
*
* @file hcn_audio_manage.c
*
* @brief 音频管理中间件实现:统一管控蓝牙音乐/通话下行、通话上行 MIC 录音、
*        收音环回、报警提示音 WAV 播放。复用 audio_dev_* 高层接口、
*        fscbt_push_mic_data 上行接口、aw88082/ad82128b 功放接口。
*        硬件拓扑:I2S1 播放->AD82128B;I2S0 采集<-两颗 ES7243E
*        (MIC/收音,GPIO 硬件切换器选择,高电平 MIC/低电平收音)。
*
*        宏控制(三层,均只需确保各个开关任意组合本文件可独立编译):
*          1. HCN_AUDIO_MANAGE_ENABLE - 模块总开关;关闭时整文件为空,
*             对应头文件(hcn_audio_manage.h)的类型/接口也不导出,调用方
*             hcn_mw_init 亦被同宏保护,故无悬空引用。
*          2. AUDIO_REPLAY          - 下行播放能力(I2S1->功放;BT 音乐/通话
*             下行、收音出音、报警提示音;音量/静音/功放均在此)。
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
#include "queue.h"
#include "semphr.h"
#include "board.h"
#include "audio.h"
#include "config/hcn_config.h"
#include "hal_gpio/hal_gpio.h"
#include "log/hcn_log.h"
#include "fsc_bt.h"
#include "fscbt_interface.h"
#include "audio_manage/hcn_audio_manage.h"
#include "audio_manage/hcn_audio_mixer.h"
#include "audio_manage/hcn_audio_priority.h"
#include "audio_manage/hcn_audio_dump.h"
#include "carlink_cb/hcn_carlink_cb.h"
#include "romfile.h"
#if defined(HCN_NOR_FLASH_PARAM_ENABLE)
#include "storage_param1/hcn_usr_param.h"
#endif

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

#define AM_ULINK_BUF_COUNT   4     ///< 上行录音缓冲数(DMA 1 块 + 空闲/待处理池,留 3 帧余量)
#define AM_ULINK_FRAME_SIZE  1024  ///< 上行每帧字节(参考 wavrecord RECORD_REQ_SIZE)
/* 每缓冲实分配字节:超配(2026-11-18 FM 毛刺修复实证)。精确 1024 分配时池边缘
 * 与热写堆邻居共享 cache 行,录制路径读旧遮蔽 DMA 数据→周期性波形毛刺;
 * 4128 超配改变堆布局断开共享,功放端频率跳动/毛刺实测消失。布局敏感,勿改回。 */
#define AM_ULINK_BUF_ALLOC   (4096u + 32u)
#define AM_ULINK_STACK_SIZE  (configMINIMAL_STACK_SIZE * 3)   ///< 上行搬运任务栈
#define AM_ULINK_PRIO        (configMAX_PRIORITIES / 2)       ///< 高于 common_io,低于 BT 栈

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

/* ====== 开 PA 前的 BCLK/LRCK 预热(AW88082 与 AD82128B 均需) ======
 * I2S BCLK/LRCK 要等首次 audio_dev_write 触发 audio_replay_start->.start->
 * ark_i2s_startup 才输出,audio_dev_configure 只 set_params 不起 BCLK。
 *  - AW88082:PLL 以 BCLK 为参考时钟(aw_pa_start->aw_syspll_check 读
 *    reg0x01 bit0),am_pa_open 若在 write 前调用则 PLL 锁不上
 *    (build_log: reg0x01 恒 0x0020)。
 *  - AD82128B:datasheet/参考驱动(AD82128B_Stereo_Linux_driver_v1.6.3
 *    的 dai_prepare)要求 BCLK 与 LRCK **同时且稳定**供给后才允许做芯片
 *    I2C 初始化,故开 PA(chip_init)前必须先起 BCLK/LRCK。
 * 两类 PA 都在 am_pa_open 前先写一帧静音起振。 */
#if AM_REPLAY_EN
#define AM_PA_PRIME_BCLK()  am_prime_i2s_bclk()
/* 起振后到 I2C 初始化的稳定余量(参考驱动由 ASoC 框架保证 BCLK 已跑一段) */
#define AM_PA_BCLK_SETTLE_MS  (20)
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

/* ---- g_mutex 持有者追踪(2026-11-13 UI 滑条卡死定位) ----
 * 卡死形态: UI 线程 set_volume 永远等不到 g_mutex(200ms 重试刷屏), 元凶任务
 * 持锁不放且无任何 start/stop/tone 日志。am_mutex_take 在成功持锁时记录标签,
 * 等锁方超时打印当前持有者与持锁时长, 一次复现即可定罪。
 * timeout_ms = 0 表示永久等待; 短超时按剩余时间切分 200ms 重试。 */
static const char *g_mutex_holder = "none";
static TickType_t  g_mutex_hold_tick = 0;

static bool am_mutex_take(const char *tag, uint32_t timeout_ms)
{
    TickType_t start = xTaskGetTickCount();

    for (;;) {
        TickType_t elapsed = xTaskGetTickCount() - start;
        TickType_t wait = (timeout_ms == 0u)
                          ? pdMS_TO_TICKS(200)
                          : pdMS_TO_TICKS(timeout_ms) - elapsed;
        TickType_t took;

        if (wait > pdMS_TO_TICKS(200)) {
            wait = pdMS_TO_TICKS(200);
        }
        took = xTaskGetTickCount();
        if (xSemaphoreTake(g_mutex, wait) == pdTRUE) {
            g_mutex_holder = tag;
            g_mutex_hold_tick = took;
            return true;
        }
#if defined(HCN_UI_HANG_DIAG)
        {
            TickType_t waited = xTaskGetTickCount() - start;

            /* 每 ~1s 打一行: 谁在等 / 谁持着锁 / 持了多久。
             * 短超时调用者(a2dp/hfp 20ms)频繁失败属正常丢帧路径, 不打印
             * ——只对 >=500ms 或永久等待的等锁方打点, 防日志刷屏 */
            if ((timeout_ms == 0u || waited >= pdMS_TO_TICKS(500)) &&
                ((waited % pdMS_TO_TICKS(1000)) < pdMS_TO_TICKS(200))) {
                hcn_log_warn("mutex wait %s >%ums: holder=%s held=%ums\n",
                             tag, (unsigned)waited, g_mutex_holder,
                             (unsigned)(xTaskGetTickCount() - g_mutex_hold_tick));
            }
        }
#endif
        if ((timeout_ms != 0u) &&
            ((xTaskGetTickCount() - start) >= pdMS_TO_TICKS(timeout_ms))) {
            return false;
        }
    }
}

static void am_mutex_give(void)
{
    g_mutex_holder = "none";
    xSemaphoreGive(g_mutex);
}

/* 持锁期间推进阶段子标签(仅诊断观察用, 不改持锁计时起点):
 * am_start/am_stop 持锁区内步骤多(AT 命令/设备开关/I2C/消抖延时),
 * holder 停在哪个子标签, 卡点就在哪一步 */
static void am_mutex_stage(const char *tag)
{
    g_mutex_holder = tag;
}

#if AM_REPLAY_EN
static struct audio_device *g_play_audio = NULL; ///< I2S1 播放设备(->AD82128B,惰性 open)
static audio_format_t      g_cur_fmt = {0};
static uint8_t             g_volume = 0;
static uint8_t             g_mute = 0;
static bool                g_pa_muted = true;          ///< PA 硬件静音跟踪(anti-pop:解静音两段式,初始=静音)
static int                 g_pa_ref = 0;          ///< 功放引用计数(仅下行计入)

/* 音量掉电记忆:set_volume 只改 RAM 并打脏标记,由 audio_manage_param_poll()
 * (挂 common_io_thread)在停调 AM_VOLUME_SAVE_DELAY_MS 后统一提交 usr_param,
 * 避免旋钮连拧期间高频擦写 flash。 */
#define AM_VOLUME_SAVE_DELAY_MS  (3000)
#define AM_VOLUME_RETRY_BACKOFF_MS (5000)   ///< 提交失败后的重试退避(防每100ms刷屏)
static volatile bool       g_volume_dirty = false;     ///< 音量待持久化标记
static TickType_t          g_volume_dirty_tick = 0;    ///< 最近一次修改时刻
static TickType_t          g_volume_retry_tick = 0;    ///< 下次允许重试提交的时刻
#endif /* AM_REPLAY_EN */

#if AM_RECORD_EN
static struct audio_device *g_record_audio = NULL; ///< I2S0 录音设备(<-ES7243E)
static audio_uplink_src_e  g_uplink_src = UPLINK_SRC_NONE; ///< 当前上行源(MIC/收音互斥)
static int                 g_mux_is_mic = 1;     ///< 切换器当前通道:1=MIC 0=收音

/* 上行录音缓冲池(开录音前一次性分配,中断回调里不再 malloc)。
 * 缓冲归属:同一时刻 DMA 独占 g_ulink_dma_idx 那一块,其余在
 * g_ulink_free_q(可交给 DMA)或 g_ulink_full_q(待搬运任务处理)中。 */
static uint8_t            *g_ulink_buf[AM_ULINK_BUF_COUNT] = {NULL};
static int                 g_ulink_frame_size = 0;  ///< 每帧字节(0=未开录音)
static int                 g_ulink_dma_idx = 0;     ///< DMA 当前填充的缓冲下标
static QueueHandle_t       g_ulink_free_q = NULL;   ///< 空闲缓冲下标队列
static QueueHandle_t       g_ulink_full_q = NULL;   ///< 已录满待处理下标队列
static volatile int        g_ulink_busy = 0;        ///< 搬运任务正持有缓冲
static volatile uint32_t   g_ulink_drop = 0;        ///< 因缓冲不足丢弃的帧数
static volatile uint32_t   g_ulink_gen = 0;         ///< 录音会话代号(开关录音递增)
#endif /* AM_RECORD_EN */

/* ============== 提示音播放状态(报警蜂鸣 WAV, 仅 AUDIO_REPLAY) ============== */
#if AM_REPLAY_EN
#define AM_TONE_QUEUE_LEN    2
#define AM_TONE_BUF_SIZE     AUDIO_REPLAY_MP_BLOCK_SIZE  /* 4096, 与框架块对齐 */
#define AM_TONE_PATH_MAX     ROMFILE_NAME_MAX_LEN        /* 64, RomFileOpen 路径上限 */
#define AM_TONE_STACK_SIZE   (configMINIMAL_STACK_SIZE * 4)
#define AM_TONE_PRIO         (configMAX_PRIORITIES / 2)  /* 高于 common_io, 低于 BT 栈 */

typedef struct {
    char     path[AM_TONE_PATH_MAX];
    uint8_t  loops;     /* 0 = 循环直到 abort/max_ms */
    uint32_t max_ms;    /* 0 = 不限 */
    uint8_t  preemptible;   /* 1=占位提示音, 可被媒体/通话抢占 */
} am_tone_msg_t;

static QueueHandle_t g_tone_queue = NULL;
static volatile bool g_tone_abort   = false; /* stop/新 play 抢占当前播放 */
static volatile bool g_tone_playing = false;
static volatile uint8_t g_tone_preemptible = 0;
static uint8_t       am_tone_vol_bak = 0;    /* 播放前的全局音量(恢复用) */

static void am_tone_thread(void *param);
#endif /* AM_REPLAY_EN */

/* ============== 功放辅助(下行) ============== */
#if AM_REPLAY_EN

/* 开 PA 前先写一帧静音,触发 audio_replay_start->ark_i2s_startup,
 * 使 I2S BCLK/LRCK 起振:AW88082 的 PLL 以 BCLK 为参考时钟;
 * AD82128B 要求 BCLK/LRCK 稳定后才能做 I2C 初始化(见 AM_PA_PRIME_BCLK 注释)。
 * 即便 replay 队列为空,框架仍会发零帧并启动 DMA 持续输出 BCLK,
 * 故写一块静音即可。 */
static void am_prime_i2s_bclk(void)
{
    static uint8_t silence[AUDIO_REPLAY_MP_BLOCK_SIZE];

    if (g_play_audio == NULL) {
        return;
    }
    memset(silence, 0, sizeof(silence));
    audio_dev_write(g_play_audio, silence, sizeof(silence));
    hcn_log_info("prime i2s bclk");
}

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
        g_pa_muted = true;  /* pa_stop 已写硬件静音 */
    }
}

/* ============== 音量刻度表(0-40 格,2026-11-20 硬件实测定版) ==============
 * 整表替换为硬件逐格实测的 PA 寄存器值(《ad82128b 音量寄存器值.txt》,
 * 2026-11-20 采集),替换 2026-11-12 的声学工程师响度曲线提取版。
 * 锚点:格 1 = 0x79、格 40 = 0x14(12W 定版工作点不变)。0 = 静音(0xFF)。
 * 全表单调递减且落在钳位区间 [0x14, 0x90] 内,分源 trim 叠加后仍由既有
 * 钳位保护。底部 1→5 格步距较大(实测曲线原始设计)。 */
static const uint8_t s_vol40_reg[41] = {
    0xFF,  /* 0 = mute */
    0x79, 0x72, 0x62, 0x5B, 0x54, 0x52, 0x51, 0x4E,  /*  1- 8 */
    0x4C, 0x4A, 0x48, 0x46, 0x44, 0x42, 0x40, 0x3E,  /*  9-16 */
    0x3C, 0x3A, 0x38, 0x37, 0x35, 0x34, 0x33, 0x31,  /* 17-24 */
    0x2F, 0x2D, 0x2B, 0x29, 0x27, 0x25, 0x23, 0x21,  /* 25-32 */
    0x20, 0x1E, 0x1D, 0x1C, 0x1B, 0x1A, 0x19, 0x14,  /* 33-40 */
};

/* ---- 音量标定覆盖(CLI audio volcal, 台架工具, 2026-11-18) ----
 * 硬件逐格用万用表测输出 mV, 凑"相邻梯度<=2dB"曲线: volcal <vol> <reg>
 * 覆盖该格 PA 寄存器码并切到该格, 测准后把码值报回, 固化进 s_vol40_reg[]。
 * RAM 覆盖, 重启即失效回 ROM 表。0 = 该格无覆盖。 */
static uint8_t s_volcal_ovr[41] = {0};

/* 分源响度修正(dB,正值=该源偏响需多衰减):FM 为 0 基准,1dB=2 码(reg 域
 * 加法偏移,全行程恒定;刻度乘法会随音量漂移已否)。值待台架标定(格 16
 * 四源同格测 SPL 差),暂全 0 即与曲线一致。 */
#define AM_VOL_TRIM_CODE_PER_DB   (2)
/* 非 const: 标定期经 audio_manage_set_src_trim 在线调整, 定标后固化回这里 */
static int8_t s_src_trim_db[AUDIO_SRC_ALARM + 1] = {
    [AUDIO_SRC_NONE]     = 0,
    [AUDIO_SRC_BT_MUSIC] = 0,   /* TODO 标定 */
    [AUDIO_SRC_BT_CALL]  = 0,   /* TODO 标定 */
    [AUDIO_SRC_RADIO]    = 0,   /* 基准,恒 0 */
    [AUDIO_SRC_ALARM]    = 0,   /* TODO 标定 */
};

/* 报警安全下限:报警音即使音量格为 0(静音)也至少以格 1 响度播放,保证
 * 安全提示不随静音消失(硬件 mute 接口不豁免,仍是绝对静音)。 */
#define AM_VOL_ALARM_MIN_STEP   (1u)

/* 有效音量格:按活跃源修正(报警下限钳位);g_volume 本体永远是用户基线 */
static uint8_t am_effective_volume(void)
{
    uint8_t vol = g_volume;

    if ((g_active_src == AUDIO_SRC_ALARM) && (vol < AM_VOL_ALARM_MIN_STEP)) {
        vol = AM_VOL_ALARM_MIN_STEP;
    }
    return vol;
}

/* 提示音混音补偿增益换算(Q14)并下发 mixer:
 * PA 主音量对混音流整体生效, 车辆提示音/按键音要"固定音量格
 * HCN_AUDIO_TONE_VOLUME"必须按 当前主音量/固定格 的衰减比值补偿提示音:
 *   gain = 16384 × 10^((reg_user - reg_fixed)/40)   (每码 0.5dB)
 * 用户比固定格响(d<0):精确衰减到等响(无削波风险,不设上限钳位);
 * 用户更安静(d>0):需放大提示音,钳位 +6dB(2×)防削波——安静环境下
 * 提示音略高于媒体音量, 作为交互/安全提示可接受(混音通道物理上限)。
 * 抢占通道(报警)不受此影响:播放期整体切到固定格,gain 自动归 1.0。 */
static void am_mixer_tone_gain_update(uint32_t reg_user)
{
    int32_t fixed = (int32_t)s_vol40_reg[HCN_AUDIO_TONE_VOLUME];
    int32_t d = (int32_t)reg_user - fixed;
    uint32_t g = 16384u;
    int32_t i;

    if (d > 12)
        d = 12;                     /* +6dB 以上无意义, 减少空转迭代 */
    for (i = 0; i < d; i++)
        g = (g * 17356u) >> 14;     /* 每码 ×1.0593(Q14 17356) */
    for (i = 0; i > d; i--)
        g = (g * 15470u) >> 14;     /* 每码 ÷1.0593(Q14 15470) */
    if (g < 256u)
        g = 256u;                   /* 补偿下限 ~-36dB, 防全零 */
    audio_mixer_set_tone_gain(g);
}

static void am_pa_apply_volume(void)
{
    /* AD82128B 音量寄存器(0x03 主音量 / 0x04~0x09 通道音量)是"衰减型"
     * (datasheet Rev1.6 p42):0x00 = +12.0dB(最大),每 +1 = -0.5dB,
     * 0xE7~0xFF = -∞dB(静音)。UI 0-40 格经 s_vol40_reg[] 查表映射,
     * 叠加分源 trim(reg 域加码)后钳位 [0x14, 0x90]。
     * AW88082 方向相反(0 等效静音),维持正向线性。 */
#if defined(HCN_AUDIO_PA_TYPE) && (HCN_AUDIO_PA_TYPE == HCN_AUDIO_PA_AD82128B)
    uint32_t reg = 0xFF;                                   /* 静音/0 音量:最小(-∞dB) */
    if (!g_mute) {
        uint8_t vol = am_effective_volume();
        if (vol == 0u) {
            /* vol0 = 真·零输出(2026-11-19 需求): 0x03 写 -∞ 段 0xE7~0xFF,
             * 此前经钳位落到 0x90(-72dB), 残留 7.8mV 不满足'无数据输出';
             * 寄存器级静音, 不依赖 PD 脚 */
            reg = 0xFF;
        } else {
            int32_t r = (int32_t)(s_volcal_ovr[vol] != 0u
                                  ? s_volcal_ovr[vol]        /* 标定覆盖优先 */
                                  : s_vol40_reg[vol]) +
                        (int32_t)s_src_trim_db[g_active_src] * AM_VOL_TRIM_CODE_PER_DB;

            if (r < 0x14) {                                /* 不进 0x00~0x13 调参余量 */
                r = 0x14;
            }
            if (r > 0x90) {
                r = 0x90;
            }
            reg = (uint32_t)r;
        }
    }
#else
    uint32_t reg = 0;                                      /* AW88082:0 等效静音 */
    if (!g_mute && g_volume > 0) {
        reg = ((uint32_t)g_volume * 0xFF) / 40u;
    }
#endif
#if defined(HCN_AUDIO_PA_TYPE) && (HCN_AUDIO_PA_TYPE == HCN_AUDIO_PA_AD82128B)
    /* anti-pop 解静音两段式:PA 全程静音(chip_init/pa_start/pa_stop 均写 0x40),
     * 唯一解静音点在此——先写近 -∞ 音量再解除硬件静音,最后落目标音量
     * (芯片音量变化自带 fade),消除冷启动首播 "Pu" 声。
     * 播放中的音量调节(g_pa_muted=false)只写 0x03,不碰 0x02。 */
    if (g_mute) {
        AM_PA_MUTE(1);
        g_pa_muted = true;
    } else if (g_pa_muted) {
        AM_PA_VOL(0xE7);        /* 近 -∞,解除静音瞬间无激励 */
        AM_PA_MUTE(0);
        g_pa_muted = false;
    }
    AM_PA_VOL(reg);
    am_mixer_tone_gain_update(reg);   /* 混音提示音按新主音量重算固定格补偿 */
#else
    /* AW88082 回退类型:无独立硬件静音接口,靠 reg=0 静音 */
    AM_PA_MUTE(g_mute ? 1 : 0);
    AM_PA_VOL(reg);
#endif
}
#endif /* AM_REPLAY_EN */

/* ============== I2S 输入源控制(上行) ==============
 * 硬件:两颗 ES7243E(MIC 挂 i2c 0x10 / 收音挂 i2c 0x12)共用 I2S0 采集通道,
 * 由 GPIO(HCN_AUDIO_ADC_MUX_GPIO=99)选择哪一颗的数据送到 SoC:
 *   高电平 = MIC 数据,低电平 = 收音数据。
 * 切换时序(与 es7243e_select 的约定一致):停录音 -> 切 GPIO 电平 ->
 * 等稳定消抖 -> 切 ES7243E 实例(重写寄存器) -> 再打开录音设备。
 * g_mux_is_mic 记录 GPIO 当前电平,既避免重复切换,也保证与硬件状态一致。 */
#if AM_RECORD_EN
static void am_adc_mux_set(int mic)
{
    hal_gpio_set_output(HCN_AUDIO_ADC_MUX_GPIO,
                        mic ? HCN_AUDIO_ADC_MUX_MIC : HCN_AUDIO_ADC_MUX_RADIO);
}

/* 把 I2S 输入源切到 src 对应通道;仅在与当前通道不同时动作。
 * settle_ms > 0 时在切完 GPIO 后等待消抖,再初始化目标 ES7243E
 * (录制前的切换必须带消抖;无录音进行时的复位可传 0)。 */
static void am_i2s_input_select(audio_uplink_src_e src, uint32_t settle_ms)
{
    int want_mic = (src == UPLINK_SRC_MIC);

    if (g_mux_is_mic == want_mic) {
        return;
    }

    /* 1. 先切 GPIO 电平,让 mux 数据通道切到目标源 */
    am_adc_mux_set(want_mic);
    g_mux_is_mic = want_mic;

    /* 2. 等 mux 稳定后再对目标 ES7243E 做 I2C 初始化 */
    if (settle_ms > 0) {
        vTaskDelay(pdMS_TO_TICKS(settle_ms));
    }

    /* 3. 切到对应的 ES7243E 实例并重走 reset/寄存器初始化 */
    AM_ADC_SELECT(want_mic ? ES7243E_IDX_MIC : ES7243E_IDX_RADIO);

    hcn_log_info("i2s input src -> %s (gpio%d=%d)", want_mic ? "mic" : "radio",
                 HCN_AUDIO_ADC_MUX_GPIO,
                 want_mic ? HCN_AUDIO_ADC_MUX_MIC : HCN_AUDIO_ADC_MUX_RADIO);
}

/* 输入源复位为默认 MIC 通道(无录音进行时调用,无需消抖) */
static void am_adc_mux_default(void)
{
    am_i2s_input_select(UPLINK_SRC_MIC, 0);
}

/* ============== 上行录音缓冲池 ==============
 * 缓冲在开录音前(任务上下文)一次性分配并常驻复用,避免中断里 malloc,
 * 也避免每次开关录音反复 malloc/free 造成堆碎片。 */

/* 等搬运任务把手上这一帧处理完并清空待处理队列(关闭录音后调用)。
 * 任务单帧处理为微秒级,正常立即返回;带超时兜底防止异常挂起。 */
static void am_ulink_wait_idle(void)
{
    int guard = 200;    /* 最多等 200ms */

    if (g_ulink_full_q == NULL) {
        return;
    }
    while (guard-- > 0) {
        if (!g_ulink_busy && uxQueueMessagesWaiting(g_ulink_full_q) == 0) {
            break;
        }
        vTaskDelay(pdMS_TO_TICKS(1));
    }
    if (g_ulink_busy || uxQueueMessagesWaiting(g_ulink_full_q) != 0) {
        hcn_log_warn("ulink wait idle timeout(busy=%d drop=%u)", g_ulink_busy, g_ulink_drop);
    }
}

/* 分配缓冲并把全部下标放入空闲队列(任务上下文;可重复调用,已分配的复用)。
 * 分配尺寸 AM_ULINK_BUF_ALLOC(4096+32 超配):2026-11-18 FM 毛刺修复实证,
 * 超配改变堆布局使缓冲池边缘 cache 行不再与热写堆邻居共享,根除录制路径
 * 边缘读旧毛刺;对同帧长实测功放端频率跳动/毛刺消失。布局敏感,勿改回精确尺寸。 */
static int am_ulink_alloc_buffers(int size)
{
    int i;

    if (g_ulink_free_q == NULL || g_ulink_full_q == NULL) {
        hcn_log_error("ulink queue not created");
        return -1;
    }

    /* 上一轮若仍在处理(如通话刚结束又起),先等任务收手,避免缓冲重复分发 */
    am_ulink_wait_idle();

    for (i = 0; i < AM_ULINK_BUF_COUNT; i++) {
        if (g_ulink_buf[i] == NULL) {
            g_ulink_buf[i] = pvPortMalloc(AM_ULINK_BUF_ALLOC);
            if (g_ulink_buf[i] == NULL) {
                hcn_log_error("ulink buf malloc fail");
                return -1;
            }
        }
    }

    g_ulink_frame_size = size;
    g_ulink_dma_idx = 0;
    g_ulink_drop = 0;
    g_ulink_gen++;      /* 新会话:上一轮的延迟归还作废 */

    xQueueReset(g_ulink_free_q);
    xQueueReset(g_ulink_full_q);
    for (i = 0; i < AM_ULINK_BUF_COUNT; i++) {
        xQueueSend(g_ulink_free_q, &i, 0);
    }

    return 0;
}

/* 停止录音后复位缓冲状态(内存保留复用) */
static void am_ulink_reset_buffers(void)
{
    g_ulink_frame_size = 0;
    g_ulink_dma_idx = 0;
    g_ulink_gen++;      /* 关闭会话:搬运任务手上的帧不再归还队列 */
    if (g_ulink_free_q) {
        xQueueReset(g_ulink_free_q);
    }
    if (g_ulink_full_q) {
        xQueueReset(g_ulink_full_q);
    }
}

/* ============== 上行数据搬运任务(非中断上下文) ==============
 * 由 am_record_callback(中断)投递满帧下标唤醒,在此完成实际分发:
 * - MIC  :fscbt_push_mic_data() 推给蓝牙通话上行;
 * - 收音 :环回写 I2S1 播放设备(经功放出声)。
 * 处理完把缓冲下标退回空闲队列,供 DMA 复用。 */
/* MIC 上行数字增益(Q15 定点):对端(手机)感知响度偏小时调节用。
 * 默认系数 = AM_MIC_UPLINK_GAIN_Q15 / 32768(1.5 倍 = 49152);运行时可用
 * audio_manage_mic_gain() / CLI `audio micgain <0.1-4.0>` 在线修改,断电后
 * 回到宏默认(调好效果后把数值固化到此宏)。语音与底噪等比放大(SNR 不变);
 * 超峰值由软限幅兜底。收音环回不经过此处理。 */
#define AM_MIC_UPLINK_GAIN_Q15   49152   ///< 默认 1.5 * 32768(2026-10-21 CLI 实测 1.5 效果好,已固化)

/* 软限幅参数:knee 以下纯线性增益(零失真),以上用二次曲线平滑压回 0dBFS 内,
 * 替代硬饱和(硬削波在峰值处把波形削平,产生可闻的爆裂失真)。
 * KNEE=24576(0.75FS);增益后峰值上限 gmax=(32767*gain)>>15 运行时计算,
 * 全部映射进 (KNEE, 32767]。曲线连续,语音大峰值仅轻微压缩,听感为"压限"。
 * 增益系数运行时可调(audio_manage_mic_gain / CLI: audio micgain),默认取宏。 */
#define AM_MIC_GAIN_KNEE        24576

static uint32_t g_mic_gain_q15 = AM_MIC_UPLINK_GAIN_Q15;   ///< MIC 上行增益(Q15),默认取宏

/* 查询/设置 MIC 上行数字增益(Q15 定点,运行时即时生效,无需重启/重编译)。
 * q15:32768=1.0 倍,42598=1.3 倍;允许范围 3277(0.1)~131072(4.0);
 * 传 -1 只查询。增益 <=1.0 时软限幅自动旁路(不可能超幅)。
 * @return 当前增益 Q15 值;参数非法返回 -1。 */
int audio_manage_mic_gain(int q15)
{
    if (q15 >= 0) {
        if ((q15 < 3277) || (q15 > 131072)) {
            return -1;
        }
        g_mic_gain_q15 = (uint32_t)q15;
    }
    return (int)g_mic_gain_q15;
}

static void am_mic_gain_apply(uint8_t *buf, uint32_t bytes)
{
    int16_t *s = (int16_t *)(void *)buf;
    uint32_t n = bytes / sizeof(int16_t);
    uint32_t i;
    int32_t gain = (int32_t)g_mic_gain_q15;
    int32_t gmax = ((int32_t)32767 * gain) >> 15;   /* 增益后峰值上限 */

    for (i = 0; i < n; i++) {
        int32_t v = ((int32_t)s[i] * gain) >> 15;
        int32_t a = (v >= 0) ? v : -v;

        if ((gmax > 32767) && (a > AM_MIC_GAIN_KNEE)) {
            /* 超出 knee:归一化超出量 t∈[0,32768],二次曲线压回
             * (仅增益 >1.0 时可达;增益 <=1.0 不会超幅,不进此分支) */
            int32_t t = (int32_t)(((int64_t)(a - AM_MIC_GAIN_KNEE) << 15) /
                                  (gmax - AM_MIC_GAIN_KNEE));
            int32_t soft = (int32_t)(((int64_t)t * t) >> 15);
            int32_t out = AM_MIC_GAIN_KNEE +
                          (int32_t)(((int64_t)(32767 - AM_MIC_GAIN_KNEE) * soft) >> 15);
            v = (v >= 0) ? out : -out;
        }
        s[i] = (int16_t)v;
    }
}

/* ---------- FM 收音数字电平观测(实验A,排查 FM 失真) ----------
 * 在混音/软限幅之前扫描原始采集样本,累计:
 *   clip = 满幅样本数(|s|>=32767,含 -32768;硬削波平顶特征——软限幅输出
 *          最小只到 -32767,故 -32768 只能来自 ES7243E 数字削波);
 *   knee = 超 AM_OBS_LEVEL_KNEE(0.75FS,与 hcn_audio_mixer.c 的
 *          AMX_LIMIT_KNEE 同值)样本数——软限幅压缩工作区占比;
 *   pk   = 峰值绝对值(报告后清零)。
 * 判读:clip 高 = ES7243E 数字削波(降 PGA,CLI es7243e gain 在线扫档);
 *       clip≈0 而 knee 高 = mixer 软限幅常驻压缩(FM 跳过限幅);
 *       两者都低仍失真 = 数字域排除,转硬件测 PGA 后模拟点/I2S0 SD 线。 */
#define AM_OBS_LEVEL_KNEE        24576
static volatile uint32_t   s_obs_clip = 0;         ///< 满幅样本数(累计)
static volatile uint32_t   s_obs_knee = 0;         ///< 超 knee 样本数(累计)
static volatile int32_t    s_obs_pk = 0;           ///< 峰值绝对值(报告后清零)
static uint32_t            s_obs_clip_rep = 0;     ///< 上次已报告的 clip 值
static uint32_t            s_obs_knee_rep = 0;     ///< 上次已报告的 knee 值

static void am_radio_level_scan(const uint8_t *buf, uint32_t bytes)
{
    const int16_t *s = (const int16_t *)(const void *)buf;
    uint32_t n = bytes / sizeof(int16_t);
    uint32_t i;

    for (i = 0; i < n; i++) {
        int32_t v = s[i];
        int32_t a = (v >= 0) ? v : -v;

        if (a > AM_OBS_LEVEL_KNEE) {
            s_obs_knee++;
        }
        if (a >= 32767) {
            s_obs_clip++;
        }
        if (a > s_obs_pk) {
            s_obs_pk = a;
        }
    }
}

static void am_uplink_thread(void *param)
{
    int idx;
    uint32_t gen;

    (void)param;
    for (;;) {
        if (xQueueReceive(g_ulink_full_q, &idx, portMAX_DELAY) != pdTRUE) {
            continue;
        }
        if (idx < 0 || idx >= AM_ULINK_BUF_COUNT || g_ulink_buf[idx] == NULL) {
            continue;
        }

        gen = g_ulink_gen;      /* 记录取件时的会话,归还时校验 */
        g_ulink_busy = 1;
        if (g_uplink_src == UPLINK_SRC_RADIO) {
            /* 收音环回:录满帧直接写播放设备(需下行已启且有播放设备) */
#if AM_REPLAY_EN
            if (g_active_src == AUDIO_SRC_RADIO && g_play_audio) {
                /* 实验A:先扫原始采集电平(混音/软限幅之前),obs 行出数 */
                am_radio_level_scan(g_ulink_buf[idx], (uint32_t)g_ulink_frame_size);
                /* FM 失真排查: 采集原始 PCM 落盘(ES7243E ADC 输出, 混音前) */
                hcn_audio_dump_note_format((unsigned int)g_cur_fmt.samplerate,
                                           (unsigned int)g_cur_fmt.channels);
                hcn_audio_dump_feed_cap(g_ulink_buf[idx],
                                        (unsigned int)g_ulink_frame_size);
                /* [CARBACK] 矩阵: 多媒体(FM)×提示音=混音播放 */
                audio_mixer_mix_into((int16_t *)g_ulink_buf[idx],
                                     (uint32_t)g_ulink_frame_size,
                                     (uint32_t)g_cur_fmt.samplerate,
                                     (uint32_t)g_cur_fmt.channels);
                /* FM 失真排查: 投放功放 PCM 落盘(混音后, 与 cap 路同源对比) */
                hcn_audio_dump_feed_pa(g_ulink_buf[idx],
                                       (unsigned int)g_ulink_frame_size);
                audio_dev_write(g_play_audio, g_ulink_buf[idx],
                                (unsigned short)g_ulink_frame_size);
            }
#endif
        } else if (g_uplink_src == UPLINK_SRC_MIC) {
            /* 通话 MIC:推给蓝牙上行(源已停时 g_uplink_src=NONE,丢弃在途帧);
             * 推送前做数字增益(块归属本任务,DMA 不会并发访问) */
            am_mic_gain_apply(g_ulink_buf[idx], g_ulink_frame_size);
            hcn_audio_dump_feed_mic(g_ulink_buf[idx],
                                    (unsigned int)g_ulink_frame_size,
                                    (unsigned int)g_cur_fmt.samplerate,
                                    (unsigned int)g_cur_fmt.channels);
            fscbt_push_mic_data(g_ulink_buf[idx], (unsigned short)g_ulink_frame_size);
        }
        g_ulink_busy = 0;

        /* 会话未变才归还:若期间已 close/open,该下标已由新一轮重新分发,
         * 再归还会造成重复入队(同一缓冲被 DMA 连用两次) */
        if (gen == g_ulink_gen) {
            xQueueSend(g_ulink_free_q, &idx, 0);
        }
    }
}

/* ============== 上行录音回调(**中断上下文**) ==============
 * 由 I2S DMA 完成中断链调用(dma_int_handler -> ark_i2s_dma_rx_callback ->
 * audio_rx_complete -> 本回调),故这里只允许中断安全操作:
 *   - 不做 pvPortMalloc(缓冲已由 am_ulink_alloc_buffers 预分配);
 *   - 不直接调 fscbt_push_mic_data / audio_dev_write(内部有非 ISR 版本的
 *     信号量/队列操作),改为把满帧下标投递 g_ulink_full_q,由
 *     am_uplink_thread 任务完成实际推送;
 *   - 只给 DMA 换一块空闲缓冲(xQueueReceiveFromISR,非阻塞)。
 * 空闲缓冲取不到时丢弃本帧并让 DMA 继续用当前块(不中断采集、不越界)。 */
static int am_record_callback(struct audio_device *audio)
{
    int filled, next = -1;
    BaseType_t woken = pdFALSE;

    if (!audio || !audio->record) {
        return -1;
    }

    if (audio->record->buf_info.total_size <= 0 || g_ulink_frame_size <= 0) {
        hcn_log_warn("record invalid size:%d", audio->record->buf_info.total_size);
        return -1;
    }

    filled = g_ulink_dma_idx;

    /* 1. 先取一块空闲缓冲给下一帧;取不到说明任务没跟上,丢帧并继续用当前块 */
    if (xQueueReceiveFromISR(g_ulink_free_q, &next, NULL) != pdTRUE) {
        g_ulink_drop++;
        audio_dev_record_set_param(audio, g_ulink_buf[filled], g_ulink_frame_size);
        return 0;
    }

    /* 2. 把刚录满的块交给搬运任务(空闲队列有余量时本队列必定可入队) */
    if (xQueueSendFromISR(g_ulink_full_q, &filled, &woken) != pdTRUE) {
        g_ulink_drop++;
        xQueueSendFromISR(g_ulink_free_q, &next, NULL);
        audio_dev_record_set_param(audio, g_ulink_buf[filled], g_ulink_frame_size);
        return 0;
    }

    /* 3. 新块交给 DMA 继续接收 */
    g_ulink_dma_idx = next;
    audio_dev_record_set_param(audio, g_ulink_buf[next], g_ulink_frame_size);

    portYIELD_FROM_ISR(woken);
    return 0;
}

/* ============== 上行开关(内部,调用方持 g_mutex) ============== */
static int am_uplink_open(audio_uplink_src_e src, const audio_format_t *fmt)
{
    /* 已在录,先停 */
    if (g_record_audio) {
        audio_dev_record_stop(g_record_audio);
        audio_dev_close(g_record_audio, AUDIO_FLAG_RECORD);
        g_record_audio = NULL;
    }

    /* 切 I2S 输入源(GPIO99 电平 + 对应 ES7243E 实例),录制前切换需带消抖;
     * 已在目标通道时内部直接返回,通话起播不会白白延迟 500ms */
    am_i2s_input_select(src, HCN_AUDIO_MUX_SETTLE_MS);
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

    /* 预分配上行缓冲并把首块交给 DMA(任务上下文;中断回调里不再 malloc) */
    if (am_ulink_alloc_buffers(AM_ULINK_FRAME_SIZE) < 0 ||
        xQueueReceive(g_ulink_free_q, &g_ulink_dma_idx, 0) != pdTRUE ||
        audio_dev_record_set_param(g_record_audio, g_ulink_buf[g_ulink_dma_idx],
                                   AM_ULINK_FRAME_SIZE) != 0) {
        hcn_log_error("record buf/param fail");
        audio_dev_close(g_record_audio, AUDIO_FLAG_RECORD);
        g_record_audio = NULL;
        g_uplink_src = UPLINK_SRC_NONE;
        am_ulink_reset_buffers();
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
    /* 先置空上行源,让搬运任务把在途帧丢弃,再等其收手并复位缓冲状态
     * (缓冲内存保留复用,下次开录音直接重新分发) */
    g_uplink_src = UPLINK_SRC_NONE;
    am_ulink_wait_idle();
    am_ulink_reset_buffers();
}
#endif /* AM_RECORD_EN */

/* ============== 下行开关(内部,调用方持 g_mutex) ============== */
static int am_stop_locked(audio_src_e src)
{
    if (g_active_src != src) {
        hcn_log_warn("stop src=%d not active(active=%d)", src, g_active_src);
        return 0;
    }

#if AM_RECORD_EN
    if (src == AUDIO_SRC_RADIO) {
        /* 收音停:先释放上行环回采集,断掉回放队列的数据源——
         * 队列排空后关回放设备时 audio_replay_stop 的完成通知立即到达;
         * 若后关,环回自喂会让其 xQueueReceive(cmp, 2000) 每次吃满超时 */
        am_mutex_stage("am_stop:uplink_close");
        am_uplink_close();
    }
#endif

#if AM_REPLAY_EN
    if (g_play_audio) {
        /* 先清所有者再关设备: 所有者守卫只放行 owner==NULL 的 close */
        am_mutex_stage("am_stop:dev_close");
        audio_dev_set_replay_owner(g_play_audio, NULL);
        audio_dev_close(g_play_audio, AUDIO_FLAG_REPLAY);
        g_play_audio = NULL;
    }
#endif

    if (src == AUDIO_SRC_RADIO) {
        /* 切换器恢复默认 MIC */
#if AM_RECORD_EN
        am_mutex_stage("am_stop:mux");
        am_adc_mux_default();
#endif
    }

#if AM_REPLAY_EN
    am_mutex_stage("am_stop:pa_close");
    am_pa_close();
#endif
    g_active_src = AUDIO_SRC_NONE;

    hcn_log_info("stop src=%d", src);
    return 0;
}

static int am_start_locked(audio_src_e src, const audio_format_t *fmt)
{
    /* 幂等:同源已在播,直接成功——避免 CLI/UI 重复触发把当前源
     * stop+restart 一轮(收音环回场景 audio_replay_stop 等队列排空,
     * 听感即"播 2s、停 1s、再重播") */
    /* 幂等:同源且格式一致直接成功。同源但格式不同(如 UI 以标称 44.1k
     * 起播蓝牙音乐、栈回调上报真实 48k)则放行,走停旧起新重配格式 */
    if (g_active_src == src &&
        fmt->samplerate == g_cur_fmt.samplerate &&
        fmt->channels == g_cur_fmt.channels &&
        fmt->samplebits == g_cur_fmt.samplebits) {
        return 0;
    }

    /* 音源优先级(策略表见 hcn_audio_priority.c,源:《音源优先级(更新版).xlsx》):
     * 多媒体×多媒体=后输入优先(FM↔蓝牙音乐互打);电话/报警进行中忽略多媒体;
     * 报警/蓝牙电话抢占多媒体。同源重复启动已由上方幂等保护先行返回。 */
    if (audio_priority_check(src) != AUDIO_PRIORITY_SWITCH) {
        hcn_log_warn("src=%d start ignored by audio priority (active=%d)",
                     src, g_active_src);
        return -1;
    }

    /* 报警抢占多媒体: 记录被抢占源, 报警结束后由 tone 线程触发恢复
     * (优先级矩阵"多媒体音频静音, 报警提示音结束后恢复") */
    if ((src == AUDIO_SRC_ALARM || src == AUDIO_SRC_BT_CALL) &&
        (g_active_src == AUDIO_SRC_BT_MUSIC || g_active_src == AUDIO_SRC_RADIO)) {
        /* 矩阵: 报警/蓝牙电话抢占多媒体: 保存被抢占源, 结束后恢复
         * (报警期由 param_poll 按 2s 静默期恢复; 电话结束 rearm 后同路径) */
        audio_priority_save_for_resume(g_active_src, &g_cur_fmt);
    }

    /* 离开蓝牙音乐前通知模组/手机暂停(AVRCP AT+PAUSE):否则切源后
     * A2DP 音频流与歌词/进度持续上报——本机靠 g_active_src 门控静音丢弃,
     * 但手机仍在播放,听感/UI 都像"还在播"。模组仅在状态变化时上报,
     * 对已暂停手机 PAUSE 是 no-op,不会形成上报回路;同源格式重配
     * (src==BT_MUSIC)不暂停,否则重配后无人恢复播放。 */
    if (g_active_src == AUDIO_SRC_BT_MUSIC && src != AUDIO_SRC_BT_MUSIC) {
        am_mutex_stage("am_start:pause_cmd");
        hcn_send_music_cmd(BT_MUSIC_CMD_PAUSE);
    }

    /* 互斥:停旧源(收音被停时其上行采集与 mux 一并释放) */
    if (g_active_src != AUDIO_SRC_NONE) {
        am_mutex_stage("am_start:stopold");
        am_stop_locked(g_active_src);
    }

#if AM_REPLAY_EN
    /* 播放设备若已开,先关再按新格式重配 */
    if (g_play_audio != NULL) {
        am_mutex_stage("am_start:close");
        audio_dev_set_replay_owner(g_play_audio, NULL);
        audio_dev_close(g_play_audio, AUDIO_FLAG_REPLAY);
        g_play_audio = NULL;
    }

    /* 打开 I2S1 播放设备(参考 wavplay_thread) */
    am_mutex_stage("am_start:open");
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
    am_mutex_stage("am_start:cfg");
    audio_dev_configure(g_play_audio, &caps);

    g_cur_fmt = *fmt;
#endif /* AM_REPLAY_EN */

    g_active_src = src;

#if AM_REPLAY_EN
    /* 标记本会话为回放设备所有者: 期间 BT 栈内 A2DP 播放器的静默超时
     * audio_dev_close 被忽略(报警/通话/FM 占用设备时栈不知情) */
    audio_dev_set_replay_owner(g_play_audio, &g_active_src);
#endif

#if AM_RECORD_EN
    if (src == AUDIO_SRC_RADIO) {
        /* 收音:打开收音 ES7243E 采集环回(内部含 mux 切换+消抖延时) */
        am_mutex_stage("am_start:uplink");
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
    /* 开 PA 前先喂一帧静音,使 I2S BCLK/LRCK 起振并稳定:
     *  - AW88082:供 PLL 锁定参考时钟;
     *  - AD82128B:chip_init 内的 I2C 初始化要求 BCLK/LRCK 已稳定。
     * 须在 audio_dev_configure 之后,使 I2S 参数已就绪。 */
    am_mutex_stage("am_start:prime");
    AM_PA_PRIME_BCLK();
    vTaskDelay(pdMS_TO_TICKS(AM_PA_BCLK_SETTLE_MS));  /* 等 BCLK/LRCK 稳定后再碰 I2C */
    am_mutex_stage("am_start:paopen");
    if (am_pa_open() < 0) {
        hcn_log_error("pa open fail, src=%d", src);
    } else {
        /* 通知功放采样率(AD82128B: 88.2/96k 需置双速位) */
        AM_PA_SR(fmt->samplerate);
    }
    g_pa_muted = true;  /* pa_start 后芯片保持静音(0x40),解静音交给 apply_volume */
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
        /* 音乐起播:走音源优先级"多媒体后入优先"切换——FM 播放中自动
         * 停收音(上行释放/mux 回 MIC)切蓝牙音乐;被电话/报警占用则忽略 */
        (void)audio_priority_multimedia_switch(AUDIO_SRC_BT_MUSIC, &fmt);
        break;
    case BT_A2DP_PLAY_STOP:
        audio_manage_stop(AUDIO_SRC_BT_MUSIC);
        break;
    case BT_HFP_PLAY_START:
        /* 通话起播(优先级最高,打断音乐/收音/报警):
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
        /* [CARBACK] 矩阵: 多媒体音频暂停, 蓝牙电话结束后恢复。
         * 不在此直接恢复: 通话结束时报警条件可能仍在(alarm_manage 下拍
         * 重发报警再抢占), 直接恢复会"音乐闪现一瞬又被打断"+手机
         * PLAY/PAUSE 抖动; rearm 只刷新恢复静默期计时, 与报警恢复共用
         * param_poll 的 2s 防乒乓路径 */
        audio_priority_resume_rearm();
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
    /* 蓝牙音乐下行:直接写入 I2S1 播放设备。
     * 写设备必须与源切换(open/close)互斥: 抢占瞬间(如报警打断音乐)设备
     * 关闭时 BT 回调可能正持旧指针写入——replay 内存池状态被写坏, 后继源
     * 全程失真 + "wait mempool free timeout"(run_dev 2026-11-05 实证)。
     * 手机 PAUSE 上报有 ~1s 滞后, 该竞态窗口必现。拿不到锁=切换进行中,
     * 本块丢弃(切换期媒体数据本就应丢弃, 且 BT 栈不可长阻塞)。 */
    if (!am_mutex_take("a2dp_cb", 20))
        return 0;
    if (g_active_src == AUDIO_SRC_BT_MUSIC && g_play_audio && buffer && length) {
        /* [矩阵] 多媒体×按键/车辆提示音=混音播放(44.1k/48k 由 mixer 重采样) */
        audio_mixer_mix_into((int16_t *)buffer, (uint32_t)length,
                             (uint32_t)g_cur_fmt.samplerate,
                             (uint32_t)g_cur_fmt.channels);
        hcn_audio_dump_note_format((unsigned int)g_cur_fmt.samplerate,
                                   (unsigned int)g_cur_fmt.channels);
        hcn_audio_dump_feed_pa(buffer, (unsigned int)length);
        audio_dev_write(g_play_audio, buffer, length);
    }
    am_mutex_give();
#endif
    (void)buffer;
    (void)length;
    return 0;
}

static int am_bt_hfp_spk_pcm_data_cb(unsigned char *buffer, unsigned short length)
{
#if AM_REPLAY_EN
    /* 蓝牙通话下行:直接写入 I2S1 播放设备(1ch PCM 由 I2S 配置处理)。
     * 写设备与源切换互斥, 同 a2dp 回调(竞态机理见彼处注释) */
    if (!am_mutex_take("hfp_cb", 20))
        return 0;
    if (g_active_src == AUDIO_SRC_BT_CALL && g_play_audio && buffer && length) {
        /* [CARBACK] 矩阵: 蓝牙电话×按键/车辆提示音=混音播放(8k/16k 由 mixer 重采样) */
        audio_mixer_mix_into((int16_t *)buffer, (uint32_t)length,
                             (uint32_t)g_cur_fmt.samplerate,
                             (uint32_t)g_cur_fmt.channels);
        hcn_audio_dump_note_format((unsigned int)g_cur_fmt.samplerate,
                                   (unsigned int)g_cur_fmt.channels);
        hcn_audio_dump_feed_hfp(buffer, (unsigned int)length,
                         (unsigned int)g_cur_fmt.samplerate,
                         (unsigned int)g_cur_fmt.channels);
        hcn_audio_dump_feed_pa(buffer, (unsigned int)length);
        audio_dev_write(g_play_audio, buffer, length);
    }
    am_mutex_give();
#endif
    (void)buffer;
    (void)length;
    return 0;
}

/* ============== 公开 API ============== */
#if AM_REPLAY_EN
/* 音量/静音异步应用(设计说明见 set_volume 段 am_volapply_task 处注释):
 * 应用任务优先级必须高于 bt_main(=MAX/3), give 唤醒时才能抢占接管互斥量 */
#define AM_VOLAPPLY_TASK_PRIORITY  (configMAX_PRIORITIES / 3 + 1)  /* > bt_main(=MAX/3) */
static SemaphoreHandle_t g_vol_apply_sem = NULL;
static volatile uint8_t  g_vol_apply_req = 0;      ///< 待应用请求(非 0 即需 apply_volume)
static void am_volapply_task(void *param);   /* 定义在 set_volume 段, init 里创建 */
#endif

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
     * - AD82128B 此时仅打开 I2C 适配器(不碰芯片寄存器),芯片寄存器初始化
     *   延迟到首次 am_pa_open()(要求 BCLK/LRCK 稳定后再 init 芯片)。 */
    AM_PA_INIT();
    /* 音量先给出厂默认值;用户上次调节值的恢复延迟到 am_tone_thread 启动时做
     * (usr_param 由异步线程读取就绪,不宜在 init 里阻塞等待开机),
     * 见 am_volume_restore_from_param()。 */
    g_volume = HCN_AUDIO_DFL_VOLUME;
    g_mute = 0;
    g_play_audio = NULL;
    g_pa_ref = 0;

    /* 音量/静音异步应用任务(见 g_vol_apply_req 处注释) */
    g_vol_apply_sem = xSemaphoreCreateCounting(8, 0);
    if (g_vol_apply_sem == NULL ||
        xTaskCreate(am_volapply_task, "am_volapply", configMINIMAL_STACK_SIZE * 3,
                    NULL, AM_VOLAPPLY_TASK_PRIORITY, NULL) != pdPASS) {
        hcn_log_error("volapply task create fail (volume apply degraded)");
    }
#endif /* AM_REPLAY_EN */

#if AM_RECORD_EN
    g_record_audio = NULL;
    g_uplink_src = UPLINK_SRC_NONE;

    /* 上行缓冲队列 + 搬运任务:录音回调在 DMA 中断里,实际推送(BT/环回)
     * 全部搬到本任务完成,保证中断里只做队列投递。 */
    g_ulink_free_q = xQueueCreate(AM_ULINK_BUF_COUNT, sizeof(int));
    g_ulink_full_q = xQueueCreate(AM_ULINK_BUF_COUNT, sizeof(int));
    if (g_ulink_free_q == NULL || g_ulink_full_q == NULL ||
        xTaskCreate(am_uplink_thread, "am_ulink", AM_ULINK_STACK_SIZE,
                    NULL, AM_ULINK_PRIO, NULL) != pdPASS) {
        hcn_log_error("create ulink thread fail");
    }

    /* 上电强制把 I2S 输入源置为 MIC 通道(GPIO 高电平)。
     * 这里必须直写 GPIO 而不能走 am_i2s_input_select:后者按状态去重,
     * 而 g_mux_is_mic 的静态初值已是 1,会跳过本次驱动导致引脚电平未定。
     * ES7243E 实例默认即为 MIC(probe 时选中),无需再切。 */
    am_adc_mux_set(1);
    g_mux_is_mic = 1;
    hcn_log_info("i2s input src -> mic (default, gpio%d=%d)",
                 HCN_AUDIO_ADC_MUX_GPIO, HCN_AUDIO_ADC_MUX_MIC);
#endif /* AM_RECORD_EN */

#if AM_REPLAY_EN
    /* 提示音播放任务(事件驱动, 常驻等待请求; 见 am_tone_thread) */
    g_tone_queue = xQueueCreate(AM_TONE_QUEUE_LEN, sizeof(am_tone_msg_t));
    if (g_tone_queue == NULL ||
        xTaskCreate(am_tone_thread, "am_tone", AM_TONE_STACK_SIZE,
                    NULL, AM_TONE_PRIO, NULL) != pdPASS) {
        hcn_log_error("create tone thread fail");
    }
#endif /* AM_REPLAY_EN */

    /* 提示音混音通道(按键音在媒体/通话播放中经 mix_into 叠加): 供给任务
     * 不初始化则 mixer 全部接口静默返回 -1, 媒体期按键音全无声
     * (2026-11-02 run_dev 实证此调用丢失=蓝牙音乐中按键音不响) */
    if (audio_mixer_init() != 0)
        hcn_log_warn("audio mixer init fail (keytone mix disabled)\n");

    /* 注册蓝牙 PCM 回调(接管 fsc_bt_register_pcm_interface);
     * 各源取值在回调内已按下行/上行能力进一步裁剪。 */
    bt_sw_cfg_t bt_sw_cfg = {0};
    bt_sw_cfg.play_state_cb = am_bt_play_state_cb;
    bt_sw_cfg.a2dp_cb       = am_bt_a2dp_pcm_data_cb;
    bt_sw_cfg.hfp_spk_cb    = am_bt_hfp_spk_pcm_data_cb;
    fsc_bt_register_pcm_interface((void *)&bt_sw_cfg);

    hcn_log_info("audio manage init ok (pa=%d replay=%d record=%d)\n",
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

    if (!am_mutex_take("am_start", 0)) {
        hcn_log_error("take mutex fail\n");
        return -1;
    }

    ret = am_start_locked(src, fmt);

    am_mutex_give();
    return ret;
}

int audio_manage_stop(audio_src_e src)
{
    int ret;

    if (!am_mutex_take("am_stop", 0)) {
        hcn_log_error("take mutex fail\n");
        return -1;
    }

    ret = am_stop_locked(src);

    am_mutex_give();
    return ret;
}

#if AM_REPLAY_EN
/* ============== 音量/静音异步应用(UI 滑条卡死修复, 2026-11-13) ==============
 * UI 线程优先级(3)低于 BT 栈任务 bt_main(=configMAX_PRIORITIES/3=10,
 * a2dp_cb 在其上每 ~23ms 取还 g_mutex 一次)。拖动滑条时 set_volume 在
 * UI 线程直抢 g_mutex 会被 barging 饿死: FreeRTOS 互斥量的优先级继承只
 * 保护"持有者", 不保护"等待者"——give 唤醒低优先级等待者后, give 者继续
 * 运行并在等待者被调度前重新 take(计数>0 直接成功不排队), 等待者永远
 * 轮空(2026-11-13 日志实证: holder=a2dp_cb held=0~14ms 持续 26s+, UI
 * 一轮未胜, set_volume 卡死 26s+)。
 * 修复: set_volume/set_mute 只更新变量并投递请求, 立即返回(UI 零阻塞);
 * 由本任务拿锁应用——其优先级高于 bt_main, give 唤醒它时立即抢占接管
 * 互斥量, 确定性胜出。 */
static void am_volapply_task(void *param)
{
    (void)param;
    for (;;) {
        /* 事件驱动 + 500ms 兜底轮询(偶发丢信号量也能补应用) */
        xSemaphoreTake(g_vol_apply_sem, pdMS_TO_TICKS(500));
        if (g_vol_apply_req) {
            g_vol_apply_req = 0;
            if (am_mutex_take("volapply", 0)) {
                am_pa_apply_volume();              /* g_volume/g_mute 已由 API 更新 */
                am_mutex_give();
            } else {
                g_vol_apply_req = 1;               /* 拿锁失败: 下轮兜底补应用 */
            }
        }
    }
}

int audio_manage_set_volume(uint8_t vol)
{
    g_volume = (vol > 40) ? 40 : vol;                      /* 2026-11-12 重刻度 0-40 */
    /* 异步应用(UI 线程不再直抢 g_mutex, 见 am_volapply_task 处注释) */
    g_vol_apply_req = 1;
    if (g_vol_apply_sem != NULL)
        xSemaphoreGive(g_vol_apply_sem);
    /* 打脏标记,由 audio_manage_param_poll() 停调 3s 后统一持久化 */
    g_volume_dirty = true;
    g_volume_dirty_tick = xTaskGetTickCount();
    hcn_log_info("set volume %d\n", g_volume);
    return 0;
}

int audio_manage_set_mute(int mute)
{
    g_mute = mute ? 1 : 0;
    g_vol_apply_req = 1;
    if (g_vol_apply_sem != NULL)
        xSemaphoreGive(g_vol_apply_sem);
    hcn_log_info("set mute %d\r\n", g_mute);
    return 0;
}

/* ============== 分源响度 trim 在线标定(2026-11-16) ==============
 * UI 同一格各音源响度不齐的修正量: 正值=该源偏响需多衰减, 负值=偏弱需
 * 增益, 单位 dB(apply_volume 内 1dB=2 码加进 reg, clamp [0x14,0x90])。
 * FM 为 0 基准。标定流程: CLI audio trim 在线调 → 听感/SPL 对齐 → 固化。 */
int audio_manage_set_src_trim(int src, int db)
{
    if ((src <= AUDIO_SRC_NONE) || (src > AUDIO_SRC_ALARM) ||
        (db < -24) || (db > 24)) {
        return -1;
    }
    s_src_trim_db[src] = (int8_t)db;
    /* 经异步应用任务立即生效(拿不到锁由任务兜底重试) */
    g_vol_apply_req = 1;
    if (g_vol_apply_sem != NULL)
        xSemaphoreGive(g_vol_apply_sem);
    hcn_log_info("set src trim %d -> %d dB\n", src, db);
    return 0;
}

int audio_manage_get_src_trim(int src)
{
    if ((src < AUDIO_SRC_NONE) || (src > AUDIO_SRC_ALARM)) {
        return 0;
    }
    return s_src_trim_db[src];
}
#endif /* AM_REPLAY_EN */

audio_src_e audio_manage_get_active_src(void)
{
    /* 读枚举为原子操作,免锁 */
    return g_active_src;
}

/* ============== 音量掉电记忆提交(挂 common_io_thread 周期调用) ==============
 * set_volume 只改 RAM 并打脏标记;本接口在停调 AM_VOLUME_SAVE_DELAY_MS 后
 * 把 g_volume 提交到 usr_param(HCN_PARAM_VOLUME,set 命中即同步擦写 flash)。
 * 旋钮连拧期间零 flash 写入;提交失败保持脏标记,下轮重试。 */
void audio_manage_param_poll(void)
{
    /* 报警结束后恢复被抢占的多媒体: 报警通道静默 >=2s(无新抢占)才执行,
     * 连续短报警(转向灯等)期间 save 时间戳不断刷新, 不会满足静默期 */
    if (audio_priority_resume_pending())
        audio_priority_resume_if_pending();
#if AM_REPLAY_EN
    /* 音频丢帧观测(2s 一次,仅活跃源存在时打印):
     * underrun  = 回放饿死次数(队列空发零帧,听感断续的直接指标);
     * ulink_drop= 采集侧丢帧(中断里取不到空闲缓冲被丢弃)。 */
    if (g_active_src != AUDIO_SRC_NONE) {
        static TickType_t s_obs_tick = 0;
        TickType_t now = xTaskGetTickCount();

        if ((now - s_obs_tick) >= pdMS_TO_TICKS(2000)) {
            s_obs_tick = now;
#if AM_RECORD_EN
            if (g_active_src == AUDIO_SRC_RADIO) {
                /* 实验A:FM 数字电平观测(含义见 am_radio_level_scan 处注释),
                 * clip/knee 为上期以来增量,pk 为本期峰值(绝对值) */
                uint32_t clip = s_obs_clip - s_obs_clip_rep;
                uint32_t knee = s_obs_knee - s_obs_knee_rep;
                int32_t pk = s_obs_pk;

                s_obs_clip_rep = s_obs_clip;
                s_obs_knee_rep = s_obs_knee;
                s_obs_pk = 0;
                hcn_log_info("[audio obs] src=%d underrun=%u ulink_drop=%u "
                             "clip=%u knee=%u pk=%d snddrop=%u\n",
                             g_active_src,
                             ulAudioGetReplayUnderrun(AUDIO_REPLAY_I2S),
                             g_ulink_drop, clip, knee, pk,
                             ulAudioGetReplaySendDrop(AUDIO_REPLAY_I2S));
            } else {
                hcn_log_info("[audio obs] src=%d underrun=%u ulink_drop=%u snddrop=%u\n",
                             g_active_src,
                             ulAudioGetReplayUnderrun(AUDIO_REPLAY_I2S),
                             g_ulink_drop,
                             ulAudioGetReplaySendDrop(AUDIO_REPLAY_I2S));
            }
#else
            hcn_log_info("[audio obs] src=%d underrun=%u\n",
                         g_active_src, ulAudioGetReplayUnderrun(AUDIO_REPLAY_I2S));
#endif
        }
    }
#endif

#if AM_REPLAY_EN && defined(HCN_NOR_FLASH_PARAM_ENABLE)
    if (!g_volume_dirty ||
        (xTaskGetTickCount() - g_volume_dirty_tick) < pdMS_TO_TICKS(AM_VOLUME_SAVE_DELAY_MS) ||
        (xTaskGetTickCount() - g_volume_retry_tick) < pdMS_TO_TICKS(AM_VOLUME_RETRY_BACKOFF_MS)) {
        return;
    }

    {
        uint32_t vol = g_volume;
        g_volume_dirty = false;
        if (!set_hcn_usr_param(HCN_PARAM_VOLUME, &vol)) {
            /* 提交失败:保留脏标记,按退避周期重试(常见根因是 usr_param
             * 读取线程早退导致 is_recovery_usr_param 恒为 false,或 flash
             * 擦写失败——两者都会在上游打印具体错误,此处只做节流) */
            g_volume_dirty = true;
            g_volume_retry_tick = xTaskGetTickCount();
            hcn_log_error("volume param save fail(retry in %dms)\n",
                          AM_VOLUME_RETRY_BACKOFF_MS);
        }
    }
#endif
}

/* ============== 音量状态格式化(CLI "ad82128 dump" 附加打印) ==============
 * 输出软件侧音量状态,与寄存器行(0x03=PA master vol)对照核对:
 *   cur=RAM当前音量 mute=静音 src=活跃下行源 dirty=待持久化标记
 *   stored=usr_param 存储值(未就绪/未开参数区显示 n/a) */
void audio_manage_volume_dump(char *buf, int buflen)
{
    char stored_str[16] = "n/a";

    if ((buf == NULL) || (buflen <= 0)) {
        return;
    }

#if AM_REPLAY_EN
#if defined(HCN_NOR_FLASH_PARAM_ENABLE)
    {
        uint32_t stored = 0;
        if (get_recovery_usr_param() &&
            get_hcn_usr_param(HCN_PARAM_VOLUME, &stored)) {
            snprintf(stored_str, sizeof(stored_str), "%lu", (unsigned long)stored);
        }
    }
#endif
    snprintf(buf, buflen, "vol cur=%u mute=%u src=%d dirty=%u stored=%s un=%u\n",
             g_volume, g_mute, (int)g_active_src,
             g_volume_dirty ? 1 : 0, stored_str,
             ulAudioGetReplayUnderrun(AUDIO_REPLAY_I2S));
#else
    snprintf(buf, buflen, "vol n/a (replay disabled)");
#endif
}

/* ============== 提示音播放实现(仅 AUDIO_REPLAY) ==============
 * 事件驱动常驻任务: 等待播放请求(RomFS 内 WAV 路径), 经
 * audio_manage_start(AUDIO_SRC_ALARM) 走标准下行时序(设备/PA/BCLK),
 * 循环 audio_dev_write 送 PCM。loops 在同一设备会话内循环回读文件,
 * 不重启源(避免 AW88082 的 PA 重试时序落在静音间隙)。
 * 抢占语义: audio_manage_tone_stop() 与 audio_manage_tone_play() 都置
 * g_tone_abort, 当前遍至迟一个块(≈50ms)内退出; abort 仅在取到新请求
 * 开始播放时清除, 保证"同拍先 stop 后 play"时旧音必然先停。 */
#if AM_REPLAY_EN

/* WAV 头解析所需结构(参考 main_lvgl.c wavplay 范式, 仅 RomFile 路径) */
struct am_tone_wave_format {
    uint16_t FormatTag;
    uint16_t Channels;
    uint32_t SamplesPerSec;
    uint32_t AvgBytesPerSec;
    uint16_t BlockAlign;
    uint16_t BitsPerSample;
};

struct am_tone_wav_info {
    uint16_t samplerate;
    uint16_t channels;
    uint32_t data_size;
};

/* 解析 RIFF/fmt/data 头, 成功后文件定位于 data 块起始; 返回 0 / -1 */
static int am_tone_parse_header(RomFile *file, struct am_tone_wav_info *info)
{
    struct {
        char     riff_id[4];
        uint32_t riff_size;
        char     riff_format[4];
    } riff;
    struct {
        char                       fmt_id[4];
        uint32_t                   fmt_size;
        struct am_tone_wave_format wav_format;
    } fmt;
    struct {
        char     data_id[4];
        uint32_t data_size;
    } data;
    int max_sub_chunk = 8;

    if (RomFileRead(file, &riff, sizeof(riff)) <= 0)
        goto __exit;
    if (memcmp(riff.riff_id, "RIFF", 4) != 0 ||
        memcmp(riff.riff_format, "WAVE", 4) != 0)
        goto __exit;

    while (1) {
        if (RomFileRead(file, &fmt, sizeof(fmt)) <= 0)
            goto __exit;
        if (memcmp(fmt.fmt_id, "fmt ", 4) == 0)
            break;
        /* 非 fmt 子块: 跳过内容 */
        RomFileSeek(file, (int)(fmt.fmt_size - sizeof(struct am_tone_wave_format)), SEEK_CUR);
        if (max_sub_chunk-- <= 0)
            goto __exit;
    }
    if (fmt.fmt_size > sizeof(struct am_tone_wave_format))
        RomFileSeek(file, (int)(fmt.fmt_size - sizeof(struct am_tone_wave_format)), SEEK_CUR);

    max_sub_chunk = 8;
    while (1) {
        if (RomFileRead(file, &data, sizeof(data)) <= 0)
            goto __exit;
        if (memcmp(data.data_id, "data", 4) == 0)
            break;
        RomFileSeek(file, (int)data.data_size, SEEK_CUR);
        if (max_sub_chunk-- <= 0)
            goto __exit;
    }

    info->samplerate = fmt.wav_format.SamplesPerSec;
    info->channels   = fmt.wav_format.Channels;
    info->data_size  = data.data_size;
    return 0;
__exit:
    return -1;
}

/* 单遍数据流: 把 data 块写入播放设备; 返回 0=播完 1=外部中止 -1=IO错误 */
static int am_tone_stream_file(RomFile *file, uint32_t data_size, uint32_t *elapsed_ms)
{
    static uint8_t buf[AM_TONE_BUF_SIZE];   /* 本任务独占, static 免栈 */
    TickType_t last = xTaskGetTickCount();

    while (data_size > 0) {
        if (g_tone_abort ||
            audio_manage_get_active_src() != AUDIO_SRC_ALARM ||
            g_play_audio == NULL)
            return 1;
        TickType_t now = xTaskGetTickCount();
        *elapsed_ms += (uint32_t)(now - last) * portTICK_PERIOD_MS;
        last = now;

        size_t want = (data_size > sizeof(buf)) ? sizeof(buf) : (size_t)data_size;
        int len = RomFileRead(file, buf, want);
        if (len <= 0)
            return -1;
        /* 写设备与源切换互斥(同 a2dp/hfp 回调); 拿不到锁=正被更高优先级源
         * 抢占, 丢本块(锁内复核活跃源, 防把本源数据写进抢占者的新设备) */
        if (!am_mutex_take("tone_write", 50))
            return 1;
        if (audio_manage_get_active_src() != AUDIO_SRC_ALARM || g_play_audio == NULL) {
            am_mutex_give();
            return 1;
        }
        audio_dev_write(g_play_audio, buf, len);
        am_mutex_give();
        data_size -= len;
    }
    return 0;
}

/* 音量掉电记忆恢复(am_tone_thread 启动时调用一次,不在 init 阻塞):
 * usr_param 由异步线程读取,就绪以 get_recovery_usr_param() 置位为准。
 * 就绪后取存储值;等待期间用户已调节过(g_volume_dirty)则以用户值为准;
 * 超时(2s)/出厂态/异常值(>100)保持出厂默认等级。
 * 2026-11-12 刻度迁移:存储值 41~100 视为旧 0-100 刻度,响度保持折算
 * (v<50 归格 1,50..100 线性铺到 1..40);<=40 视为新刻度直用。
 * UI 侧读数迁移见 vehicle_get_param_volume(两处公式须一致)。 */
static void am_volume_restore_from_param(void)
{
#if defined(HCN_NOR_FLASH_PARAM_ENABLE)
    uint32_t stored = 0;
    int wait = 100;    /* 最多等 2s(20ms/次),防 NOR 异常久拖 */

    while (!get_recovery_usr_param() && wait-- > 0) {
        vTaskDelay(pdMS_TO_TICKS(20));
    }

    if (!am_mutex_take("vol_restore", 0))
        return;
    if (!g_volume_dirty &&
        get_hcn_usr_param(HCN_PARAM_VOLUME, &stored) && stored <= 100) {
        if (stored > 40) {
            stored = (stored < 50) ? 1u : 1u + ((stored - 50u) * 39u + 25u) / 50u;
        }
        g_volume = (uint8_t)stored;
        am_pa_apply_volume();
        hcn_log_info("restore volume %d from param\n", g_volume);
    } else if (!g_volume_dirty) {
        hcn_log_warn("usr param not ready or invalid, keep default volume\n");
    }
    am_mutex_give();
#endif
}

/* 内部音量写入(持锁,不打脏标记/不触发持久化):
 * 仅供报警提示音播放期临时覆盖全局音量使用——覆盖值是临时的,
 * 若走 audio_manage_set_volume 会被误当成用户调节持久化下来。 */
static void am_volume_set_nosave(uint8_t vol)
{
    if (!am_mutex_take("setvol_nosave", 0))
        return;
    g_volume = (vol > 40) ? 40 : vol;
    am_pa_apply_volume();
    am_mutex_give();
}

/* 提示音播放任务: 取请求 -> 解析 WAV -> start(ALARM) -> 循环写入 -> stop */
static void am_tone_thread(void *param)
{
    am_tone_msg_t msg;

    (void)param;

    /* 延迟恢复用户音量:usr_param 异步就绪,避免在 audio_manage_init 里阻塞 */
    am_volume_restore_from_param();

    for (;;) {
        if (xQueueReceive(g_tone_queue, &msg, portMAX_DELAY) != pdTRUE)
            continue;

        g_tone_abort   = false;   /* 新请求开始播放时才清除抢占标志 */
        g_tone_playing = true;
        g_tone_preemptible = msg.preemptible;

        RomFile *file = RomFileOpen(msg.path);
        struct am_tone_wav_info info = {0};
        if (file == NULL) {
            hcn_log_error("tone open fail: %s\n", msg.path);
            g_tone_playing = false;
            continue;
        }
        if (am_tone_parse_header(file, &info) < 0) {
            hcn_log_error("tone parse header fail: %s\n", msg.path);
            RomFileClose(file);
            g_tone_playing = false;
            continue;
        }

        audio_format_t fmt = {0};
        fmt.samplerate = info.samplerate;
        fmt.channels   = info.channels ? info.channels : 1;
        fmt.samplebits = 16;

        /* 占位提示音(按键音回退通道)让位: 请求时无主源才走本通道, 若
         * 排队期间媒体/通话已起播, 此时抢占会打断刚起播的主源(其恢复
         * 要等 2s 静默期), 静默跳过本提示音代价最小 */
        if (msg.preemptible && audio_manage_get_active_src() != AUDIO_SRC_NONE) {
            hcn_log_info("tone skip (preemptible, active=%d)\n",
                         audio_manage_get_active_src());
            g_tone_playing = false;
            continue;
        }

        uint32_t elapsed = 0;
        uint32_t done    = 0;
        if (audio_manage_start(AUDIO_SRC_ALARM, &fmt) == 0) {
            hcn_log_info("tone start %s sr=%d ch=%d loops=%u max_ms=%u\n",
                         msg.path, fmt.samplerate, fmt.channels, msg.loops, msg.max_ms);
#if defined(HCN_AUDIO_TONE_VOLUME)
            /* 报警音专用音量: 播放期临时覆盖全局音量, 播完恢复(报警需高于媒体) */
            am_tone_vol_bak = g_volume;
            if (g_volume != HCN_AUDIO_TONE_VOLUME)
                am_volume_set_nosave(HCN_AUDIO_TONE_VOLUME);
#endif
            while (!g_tone_abort
                   && (msg.loops == 0 || done < msg.loops)
                   && (msg.max_ms == 0 || elapsed < msg.max_ms)
                   && audio_manage_get_active_src() == AUDIO_SRC_ALARM) {
                if (am_tone_stream_file(file, info.data_size, &elapsed) != 0)
                    break;      /* 外部中止/被抢占/IO错误 */
                done++;
                if (msg.loops != 0 && done >= msg.loops)
                    break;      /* 次数播完, 无需重开文件 */
                /* 下一遍: 重开文件回到 data 起点 */
                RomFileClose(file);
                file = RomFileOpen(msg.path);
                if (file == NULL || am_tone_parse_header(file, &info) < 0) {
                    hcn_log_error("tone reopen fail: %s\n", msg.path);
                    if (file)
                        RomFileClose(file);
                    file = NULL;
                    break;
                }
            }
        } else {
            hcn_log_error("tone start fail (call active?)\n");
        }

        if (file)
            RomFileClose(file);
#if defined(HCN_AUDIO_TONE_VOLUME)
        /* 恢复全局音量: PA 仍开着则立即写回; 已被通话抢占则只还原数值
         * (下次 am_start_locked 会用 g_volume 重新应用) */
        if (g_volume != am_tone_vol_bak) {
            if (audio_manage_get_active_src() == AUDIO_SRC_ALARM)
                am_volume_set_nosave(am_tone_vol_bak);
            else
                g_volume = am_tone_vol_bak;
        }
#endif
        /* 仅当报警仍是活跃源时才 stop(被通话抢占时设备已由 start 重建) */
        if (audio_manage_get_active_src() == AUDIO_SRC_ALARM)
            audio_manage_stop(AUDIO_SRC_ALARM);
        /* 恢复不在此处立即执行: 连续短报警(如转向灯每秒一次)会形成
         * 恢复/再抢占乒乓; 改由 audio_manage_param_poll 按 2s 静默期触发 */
        hcn_log_info("tone done %s done=%u elapsed=%ums\n", msg.path, done, elapsed);
        g_tone_playing = false;
        g_tone_preemptible = 0;
    }
}

int audio_manage_tone_play(const audio_tone_req_t *req)
{
    am_tone_msg_t msg = {0};

    if (req == NULL || req->path == NULL) {
        hcn_log_error("tone req invalid");
        return -1;
    }
    if (g_tone_queue == NULL) {
        hcn_log_error("tone not initialized");
        return -1;
    }

    strncpy(msg.path, req->path, sizeof(msg.path) - 1);
    msg.path[sizeof(msg.path) - 1] = '\0';
    msg.loops  = req->loops;
    msg.max_ms = req->max_ms;
    msg.preemptible = req->preemptible;   /* 2026-11-02: 此前漏拷, 按键音占位
                                             标志恒 0, chime 期媒体/通话被误拒 */

    /* 真报警新请求: 报警序列仍在进行, 刷新待恢复多媒体的静默期计时——
     * save_for_resume 只在抢占"正在播放的"多媒体时打时间戳, 连续短报警
     * (转向灯每秒一声)第一声后 active=NONE, 后续各声不再刷新计时,
     * 2s 一到即误恢复 -> 下一声再抢占, 每 ~2.8s 一轮 PLAY/PAUSE 乒乓,
     * 手机持续上报 PLAYSTAT/TRACKINFO(2026-11-02 run_dev 12:10 段实证) */
    if (!req->preemptible)
        audio_priority_resume_postpone();

    /* 覆盖式: 抢占当前播放, 新请求随后入队 */
    g_tone_abort = true;

    if (uxQueueMessagesWaiting(g_tone_queue) >= AM_TONE_QUEUE_LEN) {
        am_tone_msg_t drop;
        xQueueReceive(g_tone_queue, &drop, 0);
        hcn_log_warn("tone req dropped: %s\n", drop.path);
    }
    if (xQueueSend(g_tone_queue, &msg, 0) != pdTRUE) {
        hcn_log_error("tone req send fail\n");
        return -1;
    }
    return 0;
}

int audio_manage_tone_stop(void)
{
    g_tone_abort = true;
    g_tone_preemptible = 0;
    return 0;
}

bool audio_manage_tone_playing(void)
{
    return g_tone_playing;
}

bool audio_manage_tone_preemptible(void)
{
    return g_tone_preemptible != 0;
}

/* ============== 音量标定覆盖(CLI audio volcal, 台架工具) ============== */
int audio_manage_volcal_set(uint8_t vol, uint8_t reg)
{
    if (vol > 40u || reg == 0u) {
        return -1;
    }
    if (!am_mutex_take("volcal", 0)) {
        return -2;
    }
    s_volcal_ovr[vol] = reg;
    g_volume = vol;                     /* 切到该格, 便于逐格测量 */
    am_pa_apply_volume();
    am_mutex_give();
    return 0;
}

int audio_manage_volcal_clear(uint8_t vol)          /* 0xFF = 清全部 */
{
    int ret = 0;

    if (!am_mutex_take("volcal", 0)) {
        return -2;
    }
    if (vol == 0xFFu) {
        memset(s_volcal_ovr, 0, sizeof(s_volcal_ovr));
    } else if (vol <= 40u) {
        s_volcal_ovr[vol] = 0;
    } else {
        ret = -1;
    }
    if (ret == 0) {
        am_pa_apply_volume();
    }
    am_mutex_give();
    return ret;
}

void audio_manage_volcal_dump(char *buf, int buflen, int from, int to)
{
    int n = 0;
    int i;

    if (from < 0) {
        from = 0;
    }
    if (to > 40) {
        to = 40;
    }

    for (i = from; i <= to; i++) {
        if (i == 0) {
            n += snprintf(buf + n, buflen - n, "%3d  0xFF  --  0xFF(-inf mute)\r\n");
            continue;
        }
        int32_t r = (s_volcal_ovr[i] != 0u) ? (int32_t)s_volcal_ovr[i]
                                            : (int32_t)s_vol40_reg[i];
        r += (int32_t)s_src_trim_db[g_active_src] * AM_VOL_TRIM_CODE_PER_DB;
        if (r < 0x14) {
            r = 0x14;
        }
        if (r > 0x90) {
            r = 0x90;
        }
        n += snprintf(buf + n, buflen - n, "%3d  0x%02X  %s  0x%02X\r\n",
                      i, s_vol40_reg[i],
                      (s_volcal_ovr[i] != 0u) ? "OVR" : " --",
                      (unsigned)r);
        if (n >= buflen) {
            break;
        }
    }
}
#endif /* AM_REPLAY_EN */

#if AM_RECORD_EN
int audio_manage_uplink_start(audio_uplink_src_e src, const audio_format_t *fmt)
{
    int ret;

    if (fmt == NULL || src == UPLINK_SRC_NONE) {
        hcn_log_error("uplink param invalid\n");
        return -1;
    }

    if (!am_mutex_take("uplink_start", 0))
        return -1;

    ret = am_uplink_open(src, fmt);

    am_mutex_give();
    return ret;
}

int audio_manage_uplink_stop(void)
{
    if (!am_mutex_take("uplink_stop", 0))
        return -1;

    am_uplink_close();
    am_adc_mux_default();

    am_mutex_give();
    hcn_log_info("uplink stop\n");
    return 0;
}
#endif /* AM_RECORD_EN */

#endif /* HCN_AUDIO_MANAGE_ENABLE */
