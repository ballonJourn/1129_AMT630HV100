/* PC 模拟器的假声卡:把 mw/audio_manage 的提示音播放器接到模拟器上。
 * 没有真的出声,只是按真机的节奏「消费」PCM(写一块返回这块的播放时长,模拟器主循环据此等待),
 * 所以 loops / max_ms / stop 这些和时间有关的逻辑和板上一致,日志里能看到开声卡、关声卡、写了多少字节。
 *   SIM_AUDIO_DUMP=/tmp/x.raw   把送进声卡的 PCM 原样写文件(可以用 aplay -f S16_LE -r 44100 播放听一下)
 * 板子上的实现在 mw/audio_manage/audio_manage.c(RT-Thread sound0)。 */
#include <stdio.h>
#include <stdlib.h>
#include <SDL2/SDL.h>
#include "audio_manage.h"

static size_t   g_bytes;
static uint32_t g_rate = 44100;
static uint16_t g_ch = 1;
static FILE    *g_dump;

static uint32_t sim_now(void) { return SDL_GetTicks(); }

static int sim_open(uint32_t rate, uint16_t ch)
{
    g_rate = rate; g_ch = ch; g_bytes = 0;
    fprintf(stderr, "[sim] audio pcm open rate=%u ch=%u\n", (unsigned)rate, (unsigned)ch);
    if (!g_dump && getenv("SIM_AUDIO_DUMP")) g_dump = fopen(getenv("SIM_AUDIO_DUMP"), "wb");
    return 0;
}

static uint32_t sim_write(const void *buf, size_t len)
{
    g_bytes += len;
    if (g_dump) { fwrite(buf, 1, len, g_dump); fflush(g_dump); }
    return (uint32_t)((uint64_t)len * 1000u / ((uint64_t)g_rate * g_ch * 2u));   /* 这块 PCM 的播放时长(ms) */
}

static void sim_close(void) { fprintf(stderr, "[sim] audio pcm close bytes=%zu\n", g_bytes); }
static void sim_volume(uint8_t pct) { fprintf(stderr, "[sim] audio volume pct=%u\n", (unsigned)pct); }

static const audio_platform_t k_plat = { sim_now, sim_open, sim_write, sim_close, sim_volume, NULL, NULL };

void sim_audio_init(void)
{
    if (audio_manage_attach(&k_plat) != 0) fprintf(stderr, "[sim] audio attach failed\n");
}

/* 主循环里每圈调一次:到点了才推进播放器 */
void sim_audio_pump(void)
{
    static uint32_t next;
    uint32_t now = SDL_GetTicks();
    if ((int32_t)(now - next) >= 0) next = now + audio_tone_step();
}
