/**
 *
 * @file hcn_audio_dump.c
 *
 * @brief 双路音频抓盘(FM 失真排查工具, HCN_AUDIO_DUMP_ENABLE 守卫)。
 *
 *        两路 PCM 同时落 U 盘 WAV, 供声学离线分析:
 *          cap 路 = ES7243E ADC 原始采集(混音/软限幅之前), am_uplink_thread 喂入
 *          pa  路 = 投放 AD82128B 的数据(混音之后), RADIO 环回 + 蓝牙 a2dp/hfp 喂入
 *
 *        设计约束: 音频路径零阻塞 —— 钩子只 memcpy, 绝不等待。
 *        两种落盘模式(2026-11-12 实测 USB MSC 写速仅 ~90kB/s, 边播边写必丢帧
 *        —— run_dev: 10s 窗口仅落盘 2.8s, drop=1280):
 *          RAM 模式(默认, 分配成功时): 采集期整段攒在 DDR(每路 sec×192KB),
 *                     deadline/stop 后一次性写盘 —— USB 速度不影响抓取完整性,
 *                     写盘期打进度日志, finished 打出后才可拔盘;
 *          流式回退: RAM 分配失败时退回 64KB 环形缓冲边播边写(快盘可用,
 *                     慢盘会 drop, done 行 drop 数即缺量)。
 *        ⚠ ff_fopen(USB MSC+FAT 调用链深)不得在 CLI 任务调用 —— 会打爆 CLI 栈
 *        (实测 crash: "task CLI stack over flow", main.c 栈溢出钩子)。文件打开
 *        全部在写盘任务内完成, CLI 只投递请求。
 *
 *        判读(见 FM 失真排查记录): cap 失真 → 调谐器/模拟前端; cap 干净 pa
 *        失真 → 数字域; 都干净而功放端实测失真 → PA 模拟输出级或测量假象。
 *
 * @ingroup PackageName
 * (note: this needs exactly one @defgroup somewhere)
 *
 * @date	2026/11/12
 * @author och
 *
 */

#include <string.h>
#include "FreeRTOS.h"
#include "task.h"
#include "config/hcn_config.h"

#if defined(HCN_AUDIO_DUMP_ENABLE)

#include "audio_manage/hcn_audio_dump.h"
#include "log/hcn_log.h"
#include "ff_stdio.h"
#include "ff_file.h"

#define AM_DUMP_RING_SIZE       (64u * 1024u)      /* 回退模式环形缓冲: ~186ms @176kB/s */
#define AM_DUMP_RING_MASK       (AM_DUMP_RING_SIZE - 1u)
#define AM_DUMP_DEFAULT_SEC     (10u)
#define AM_DUMP_MAX_SEC         (120u)
#define AM_DUMP_RAM_RATE        (192000u)          /* 字节/秒/路: 48k/2ch/16bit 上界 */
#define AM_DUMP_CHUNK           (8192u)            /* 单次 ff_fwrite 上限 */
#define AM_DUMP_DRAIN_BUDGET    (AM_DUMP_RING_SIZE / 2u)  /* 回退模式单轮单路写入上限 */
#define AM_DUMP_FLUSH_CHUNK     (256u * 1024u)     /* RAM 模式落盘单块 + 进度打印粒度 */
#define AM_DUMP_TASK_STACK      (configMINIMAL_STACK_SIZE * 10)  /* 5KB: ff_fopen(MSC+FAT)深调用链 */
#define AM_DUMP_TASK_PRIO       (1u)               /* 低优先级: 不与音频任务抢 CPU */

typedef struct {
    /* 流式回退模式 */
    uint8_t  ring[AM_DUMP_RING_SIZE];
    volatile uint32_t w;
    volatile uint32_t r;
    /* 公共 */
    volatile uint32_t drops;                    /* 环满/缓冲满丢弃块数 */
    FF_FILE *fp;
    const char *path;
    uint32_t bytes;                             /* 已落数据字节(WAV 回填用) */
    unsigned header_done;
    /* RAM 模式 */
    uint8_t *lbuf;                              /* pvPortMalloc 线性整段缓存 */
    uint32_t lcap;                              /* 缓存容量 */
    volatile uint32_t lw;                       /* 已攒字节(生产者追加) */
    volatile unsigned sr;                       /* WAV 头采样率(喂入/注记时更新) */
    volatile unsigned ch;                       /* WAV 头声道数 */
    unsigned ram_rate;                          /* RAM 模式每秒估算字节 */
    volatile unsigned enable;                   /* 本次抓取是否启用本路 */
} am_dump_stream_t;

static am_dump_stream_t s_cap = { .path = "/usb/am_dump_cap.wav", .ram_rate = AM_DUMP_RAM_RATE };
static am_dump_stream_t s_pa  = { .path = "/usb/am_dump_pa.wav",  .ram_rate = AM_DUMP_RAM_RATE };
/* 蓝牙通话上下行(AEC 分析): 16k/8k 单声道, RAM 估算 48KB/s 含余量 */
static am_dump_stream_t s_mic = { .path = "/usb/am_dump_mic.wav", .ram_rate = 48000u };
static am_dump_stream_t s_hfp = { .path = "/usb/am_dump_hfp.wav", .ram_rate = 48000u };

#define AM_DUMP_MODE_FM  0u             /* cap+pa: FM 失真排查 */
#define AM_DUMP_MODE_BT  1u             /* mic+hfp: 蓝牙通话 AEC */
static am_dump_stream_t *const s_all[4] = { &s_cap, &s_pa, &s_mic, &s_hfp };

static volatile unsigned int s_running;         /* 抓取中(喂入放行标志) */
static volatile unsigned int s_req_pending;     /* CLI 已投递请求、任务尚未接管 */
static volatile unsigned int s_stop_req;
static volatile unsigned int s_ram_mode;
static TickType_t s_start_tick;
static TickType_t s_duration_ticks;
static unsigned int s_duration_sec;

static void am_dump_put_u32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)(v);
    p[1] = (uint8_t)(v >> 8);
    p[2] = (uint8_t)(v >> 16);
    p[3] = (uint8_t)(v >> 24);
}

/* WAV 44 字节头; 数据长度先按时长估算, 落盘完成时 seek 回填实际值 */
static void am_dump_wav_header(am_dump_stream_t *s)
{
    uint8_t h[44];
    uint32_t sr = (s->sr != 0u) ? s->sr : 44100u;
    uint32_t ch = (s->ch != 0u) ? s->ch : 2u;
    uint32_t br = sr * ch * 2u;
    uint32_t est = (uint32_t)s_duration_sec * br;

    memcpy(&h[0], "RIFF", 4);
    am_dump_put_u32(&h[4], 36u + est);
    memcpy(&h[8], "WAVE", 4);
    memcpy(&h[12], "fmt ", 4);
    am_dump_put_u32(&h[16], 16u);
    h[20] = 1u;  h[21] = 0u;                    /* PCM */
    h[22] = (uint8_t)ch;  h[23] = 0u;
    am_dump_put_u32(&h[24], sr);
    am_dump_put_u32(&h[28], br);
    h[32] = (uint8_t)(ch * 2u);  h[33] = 0u;    /* block align */
    h[34] = 16u;  h[35] = 0u;                   /* bits per sample */
    memcpy(&h[36], "data", 4);
    am_dump_put_u32(&h[40], est);
    (void)ff_fwrite(h, 1, sizeof(h), s->fp);
    s->header_done = 1u;
}

/* 生产者(流式回退): 单写者; 满(或块超环容量)整块丢弃并计数, 绝不等待 */
static void am_dump_ring_put(am_dump_stream_t *s, const uint8_t *data, uint32_t len)
{
    uint32_t w = s->w;
    uint32_t used = w - s->r;
    uint32_t pos, tail;

    if ((len > AM_DUMP_RING_SIZE) || (len > (uint32_t)(AM_DUMP_RING_SIZE - used))) {
        s->drops++;
        return;
    }
    pos = w & AM_DUMP_RING_MASK;
    tail = AM_DUMP_RING_SIZE - pos;
    if (len <= tail) {
        memcpy(&s->ring[pos], data, len);
    } else {
        memcpy(&s->ring[pos], data, tail);
        memcpy(&s->ring[0], data + tail, len - tail);
    }
    s->w = w + len;                             /* 32bit 对齐单次更新 */
}

/* 消费者(仅写盘任务调用, 流式回退): 每轮每路最多写 DRAIN_BUDGET 字节 */
static void am_dump_drain(am_dump_stream_t *s)
{
    uint32_t budget = AM_DUMP_DRAIN_BUDGET;

    if (s->fp == NULL) {
        return;
    }
    if (s->header_done == 0u) {
        if ((s->sr == 0u) || (s->w == s->r)) {
            return;                             /* 等格式注记/等首块数据 */
        }
        am_dump_wav_header(s);
    }
    while (budget != 0u) {
        uint32_t avail = s->w - s->r;
        uint32_t chunk, pos, tail, wtn;

        if (avail == 0u) {
            break;
        }
        chunk = (avail < budget) ? avail : budget;
        chunk = (chunk < AM_DUMP_CHUNK) ? chunk : AM_DUMP_CHUNK;
        pos = s->r & AM_DUMP_RING_MASK;
        tail = AM_DUMP_RING_SIZE - pos;
        if (chunk <= tail) {
            wtn = (uint32_t)ff_fwrite(&s->ring[pos], 1, chunk, s->fp);
        } else {
            wtn  = (uint32_t)ff_fwrite(&s->ring[pos], 1, tail, s->fp);
            wtn += (uint32_t)ff_fwrite(&s->ring[0], 1, chunk - tail, s->fp);
        }
        if ((wtn != chunk) || (wtn == 0u)) {
            hcn_log_error("audio dump %s write fail, abort\r\n", s->path);
            s_stop_req = 1u;
            return;
        }
        s->r += chunk;
        s->bytes += chunk;
        budget -= chunk;
    }
}

/* 生产者(RAM 模式): 线性追加; 超容量(格式上界估算不足)丢弃并计数 */
static void am_dump_linear_put(am_dump_stream_t *s, const uint8_t *data, uint32_t len)
{
    if ((s->lw + len) > s->lcap) {
        s->drops++;
        return;
    }
    memcpy(s->lbuf + s->lw, data, len);
    s->lw += len;
}

/* RAM 模式落盘: 整段线性缓存顺序写 U 盘(无实时约束, 只求完整), 打进度日志 */
static void am_dump_flush_ram(am_dump_stream_t *s)
{
    uint32_t off = 0;

    if ((s->fp == NULL) || (s->lbuf == NULL) || (s->lw == 0u)) {
        return;
    }
    if (s->header_done == 0u) {
        am_dump_wav_header(s);
    }
    while (off < s->lw) {
        uint32_t chunk = s->lw - off;
        uint32_t wtn;

        if (chunk > AM_DUMP_FLUSH_CHUNK) {
            chunk = AM_DUMP_FLUSH_CHUNK;
        }
        wtn = (uint32_t)ff_fwrite(s->lbuf + off, 1, chunk, s->fp);
        if ((wtn != chunk) || (wtn == 0u)) {
            hcn_log_error("audio dump %s flush fail at %u\r\n", s->path, (unsigned int)off);
            break;
        }
        off += chunk;
        s->bytes = off;
        if ((off % (512u * 1024u)) == 0u) {
            hcn_log_info("audio dump %s flush %u/%u\r\n",
                         s->path, (unsigned int)off, (unsigned int)s->lw);
        }
    }
}

static void am_dump_finalize(am_dump_stream_t *s)
{
    if (s->fp != NULL) {
        if (s->header_done != 0u) {
            uint32_t riff = 36u + s->bytes;
            uint32_t data = s->bytes;

            (void)ff_fseek(s->fp, 4, FF_SEEK_SET);
            (void)ff_fwrite(&riff, 1, 4, s->fp);
            (void)ff_fseek(s->fp, 40, FF_SEEK_SET);
            (void)ff_fwrite(&data, 1, 4, s->fp);
        }
        (void)ff_fclose(s->fp);
        hcn_log_info("audio dump %s done: %u bytes, drop=%u\r\n",
                     s->path, (unsigned int)s->bytes, (unsigned int)s->drops);
    }
    s->fp = NULL;
}

static void am_dump_task(void *param)
{
    am_dump_stream_t *act[4];               /* 本次启用的流 */
    unsigned n_act = 0u;
    unsigned ram_mode = 0u;
    unsigned i;
    unsigned all_open = 1u;

    (void)param;

    s_req_pending = 0u;

    /* 收集本次启用的流(btdump=mic/hfp, dump=cap/pa) */
    for (i = 0u; i < 4u; i++) {
        if (s_all[i]->enable != 0u) {
            act[n_act++] = s_all[i];
        }
    }
    if (n_act == 0u) {
        hcn_log_error("audio dump no stream enabled\r\n");
        vTaskDelete(NULL);
        return;
    }

    /* RAM 整段缓存优先(每路 sec×速率上界); 失败退回流式 */
    {
        unsigned ok = 1u;
        for (i = 0u; i < n_act; i++) {
            uint32_t need = (uint32_t)s_duration_sec * act[i]->ram_rate + 64u;

            act[i]->lbuf = (uint8_t *)pvPortMalloc(need);
            if (act[i]->lbuf == NULL) {
                ok = 0u;
                break;
            }
            act[i]->lcap = need;
            act[i]->lw = 0u;
        }
        if (ok) {
            ram_mode = 1u;
            s_ram_mode = 1u;
            hcn_log_info("audio dump ram mode: %u streams x %us\r\n",
                         n_act, s_duration_sec);
        } else {
            for (i = 0u; i < n_act; i++) {
                if (act[i]->lbuf != NULL) { vPortFree(act[i]->lbuf); act[i]->lbuf = NULL; }
                act[i]->w = 0u;  act[i]->r = 0u;
            }
            s_ram_mode = 0u;
            hcn_log_warn("audio dump ram alloc fail, fallback streaming (slow usb may drop)\r\n");
        }
    }
    for (i = 0u; i < n_act; i++) {
        act[i]->drops = 0u;  act[i]->bytes = 0u;  act[i]->header_done = 0u;
    }
    s_stop_req = 0u;

    /* 文件打开在本任务完成(CLI 任务栈浅, ff_fopen(MSC+FAT)深调用链) */
    for (i = 0u; i < n_act; i++) {
        act[i]->fp = ff_fopen(act[i]->path, "wb");
        if (act[i]->fp == NULL) {
            all_open = 0u;
        }
    }
    if (all_open == 0u) {
        hcn_log_error("audio dump open /usb fail (stick inserted?)\r\n");
        for (i = 0u; i < n_act; i++) {
            am_dump_finalize(act[i]);
            if (act[i]->lbuf != NULL) { vPortFree(act[i]->lbuf); act[i]->lbuf = NULL; }
        }
        vTaskDelete(NULL);
        return;
    }

    s_start_tick = xTaskGetTickCount();
    s_duration_ticks = pdMS_TO_TICKS(s_duration_sec * 1000u);
    s_running = 1u;
    hcn_log_info("audio dump start %us, %u streams (%s)\r\n",
                 s_duration_sec, n_act, ram_mode ? "ram" : "streaming");

    /* ---- 采集期 ---- */
    if (ram_mode != 0u) {
        while ((s_stop_req == 0u) &&
               ((xTaskGetTickCount() - s_start_tick) < s_duration_ticks)) {
            vTaskDelay(pdMS_TO_TICKS(20));      /* 数据已整段攒 RAM, 无需搬运 */
        }
    } else {
        while ((s_stop_req == 0u) &&
               ((xTaskGetTickCount() - s_start_tick) < s_duration_ticks)) {
            vTaskDelay(pdMS_TO_TICKS(5));
            for (i = 0u; i < n_act; i++) {
                am_dump_drain(act[i]);
            }
        }
        vTaskDelay(pdMS_TO_TICKS(5));
        for (i = 0u; i < n_act; i++) {
            am_dump_drain(act[i]);              /* 尾水放干 */
        }
    }

    /* ---- 落盘期(结束抓取后执行, 不再受实时约束) ---- */
    s_running = 0u;                             /* 先停喂入, 数据已各自保全 */
    if (ram_mode != 0u) {
        hcn_log_info("audio dump flush to usb...\r\n");
        for (i = 0u; i < n_act; i++) {
            am_dump_flush_ram(act[i]);
        }
    }
    for (i = 0u; i < n_act; i++) {
        am_dump_finalize(act[i]);
        if (act[i]->lbuf != NULL) { vPortFree(act[i]->lbuf); act[i]->lbuf = NULL; }
    }
    s_ram_mode = 0u;
    hcn_log_info("audio dump finished\r\n");
    vTaskDelete(NULL);
}

static void am_dump_start_common(unsigned int seconds, unsigned int bt_mode)
{
    if (seconds == 0u) {
        seconds = AM_DUMP_DEFAULT_SEC;
    }
    if (seconds > AM_DUMP_MAX_SEC) {
        seconds = AM_DUMP_MAX_SEC;
    }
    if ((s_running != 0u) || (s_req_pending != 0u)) {
        hcn_log_warn("audio dump already running\r\n");
        return;
    }

    s_cap.enable  = (bt_mode == AM_DUMP_MODE_FM) ? 1u : 0u;
    s_pa.enable   = s_cap.enable;
    s_mic.enable  = (bt_mode == AM_DUMP_MODE_BT) ? 1u : 0u;
    s_hfp.enable  = s_mic.enable;
    s_duration_sec = seconds;
    s_stop_req = 0u;   /* start 内复位: 防 stop 与任务接管之间的窗口丢 stop */
    s_req_pending = 1u;                         /* 先置位防任务创建失败窗口 */
    if (xTaskCreate(am_dump_task, "am_dump", AM_DUMP_TASK_STACK, NULL,
                    AM_DUMP_TASK_PRIO, NULL) != pdPASS) {
        hcn_log_error("audio dump task create fail\r\n");
        s_req_pending = 0u;
        return;
    }
    /* 文件打开与起停日志由 am_dump_task 完成(本函数可能运行在浅栈的 CLI 任务) */
}

void hcn_audio_dump_start(unsigned int seconds)
{
    am_dump_start_common(seconds, AM_DUMP_MODE_FM);
}

void hcn_audio_dump_start_bt(unsigned int seconds)
{
    am_dump_start_common(seconds, AM_DUMP_MODE_BT);
}

void hcn_audio_dump_stop(void)
{
    if (s_running != 0u) {
        s_stop_req = 1u;
    }
}

void hcn_audio_dump_note_format(unsigned int sr, unsigned int ch)
{
    s_cap.sr = sr;  s_cap.ch = ch;
    s_pa.sr = sr;   s_pa.ch = ch;
}

void hcn_audio_dump_feed_cap(const void *data, unsigned int len)
{
    if ((s_running != 0u) && (s_cap.enable != 0u) && (data != NULL) && (len != 0u)) {
        if (s_ram_mode != 0u) {
            am_dump_linear_put(&s_cap, (const uint8_t *)data, len);
        } else {
            am_dump_ring_put(&s_cap, (const uint8_t *)data, len);
        }
    }
}

void hcn_audio_dump_feed_pa(const void *data, unsigned int len)
{
    if ((s_running != 0u) && (s_pa.enable != 0u) && (data != NULL) && (len != 0u)) {
        if (s_ram_mode != 0u) {
            am_dump_linear_put(&s_pa, (const uint8_t *)data, len);
        } else {
            am_dump_ring_put(&s_pa, (const uint8_t *)data, len);
        }
    }
}

/* 蓝牙通话上下行(AEC): 带格式, 首帧更新 WAV 头参数; 两路同一命令起抓, 时间对齐 */
void hcn_audio_dump_feed_mic(const void *data, unsigned int len,
                             unsigned int sr, unsigned int ch)
{
    if ((s_running != 0u) && (s_mic.enable != 0u) && (data != NULL) && (len != 0u)) {
        s_mic.sr = sr;
        s_mic.ch = ch;
        if (s_ram_mode != 0u) {
            am_dump_linear_put(&s_mic, (const uint8_t *)data, len);
        } else {
            am_dump_ring_put(&s_mic, (const uint8_t *)data, len);
        }
    }
}

void hcn_audio_dump_feed_hfp(const void *data, unsigned int len,
                             unsigned int sr, unsigned int ch)
{
    if ((s_running != 0u) && (s_hfp.enable != 0u) && (data != NULL) && (len != 0u)) {
        s_hfp.sr = sr;
        s_hfp.ch = ch;
        if (s_ram_mode != 0u) {
            am_dump_linear_put(&s_hfp, (const uint8_t *)data, len);
        } else {
            am_dump_ring_put(&s_hfp, (const uint8_t *)data, len);
        }
    }
}

#endif /* HCN_AUDIO_DUMP_ENABLE */
