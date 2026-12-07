/* mw/audio_manage 的核心:WAV 解析、提示音状态机(loops / max_ms / stop / 覆盖 / 抢占规则)、音量换算。
 * 用假平台(假时钟 + 假声卡)在主机上跑,不依赖 RT-Thread。 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "audio_tone.h"
#include "audio_volume.h"

static int fails = 0;
#define CHECK(c) do { if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); fails++; } } while (0)

/* ---- 假平台 ---- */
static uint32_t g_now;
static int      g_opens, g_closes;
static size_t   g_bytes;
static uint32_t g_rate; static uint16_t g_ch;
static int      g_vol_calls; static uint8_t g_vol_last;
static uint32_t g_write_wait;         /* pcm_write 返回的等待时间(假声卡按时长模拟) */

static uint32_t p_now(void) { return g_now; }
static int p_open(uint32_t r, uint16_t c) { g_opens++; g_rate = r; g_ch = c; return 0; }
static uint32_t p_write(const void *b, size_t n) { (void)b; g_bytes += n; return g_write_wait; }
static void p_close(void) { g_closes++; }
static void p_vol(uint8_t pct) { g_vol_calls++; g_vol_last = pct; }
static const audio_platform_t PLAT = { p_now, p_open, p_write, p_close, p_vol, NULL, NULL };

static void reset(void) { g_now = 0; g_opens = g_closes = 0; g_bytes = 0; g_vol_calls = 0; g_write_wait = 0; }

/* 把播放器跑到空闲(假时钟每步 +dt);返回步数,超过上限视为卡死 */
static int run_until_idle(uint32_t dt, int max_steps)
{
    int n = 0;
    while (audio_tone_playing() && n < max_steps) { audio_tone_step(); g_now += dt; n++; }
    return n;
}

/* ---- 生成 WAV ---- */
static char g_dir[64];
static void put32(uint8_t *p, uint32_t v) { p[0] = v; p[1] = v >> 8; p[2] = v >> 16; p[3] = v >> 24; }
static void put16(uint8_t *p, uint16_t v) { p[0] = v; p[1] = v >> 8; }

/* extra_chunk: 在 fmt 和 data 之间插一个 LIST 块;declared: data 头里声明的长度(0 = 如实) */
static void make_wav(const char *name, uint32_t rate, uint16_t ch, uint16_t bits, uint16_t tag,
                     uint32_t data_len, int extra_chunk, uint32_t declared, char *path_out)
{
    uint8_t h[12 + 24 + 8], lst[8 + 6] = { 'L','I','S','T', 6,0,0,0, 'a','b','c','d','e','f' }, c8[8] = { 'd','a','t','a' };
    uint8_t *data = malloc(data_len ? data_len : 1);
    FILE *f;
    for (uint32_t i = 0; i < data_len; i++) data[i] = (uint8_t)(i * 7 + 1);
    memcpy(h, "RIFF", 4); put32(h + 4, 36 + data_len); memcpy(h + 8, "WAVE", 4);
    memcpy(h + 12, "fmt ", 4); put32(h + 16, 16);
    put16(h + 20, tag); put16(h + 22, ch); put32(h + 24, rate); put32(h + 28, rate * ch * bits / 8);
    put16(h + 32, ch * bits / 8); put16(h + 34, bits);
    snprintf(path_out, 128, "%s/%s", g_dir, name);
    f = fopen(path_out, "wb");
    fwrite(h, 1, 36, f);
    if (extra_chunk) fwrite(lst, 1, sizeof lst, f);
    put32(c8 + 4, declared ? declared : data_len);
    fwrite(c8, 1, 8, f);
    fwrite(data, 1, data_len, f);
    fclose(f);
    free(data);
}

static audio_tone_req_t req(const char *path, uint8_t loops, uint32_t max_ms, uint8_t pre)
{
    audio_tone_req_t r; r.path = path; r.loops = loops; r.max_ms = max_ms; r.preemptible = pre; return r;
}

int main(void)
{
    char a[128], b[128], st[128], lst[128], big[128], bad8[128], badfmt[128], odd[128], tiny[128];
    audio_wav_t w;
    FILE *f;
    audio_tone_req_t r;

    snprintf(g_dir, sizeof g_dir, "/tmp/audio_test_XXXXXX");
    if (!mkdtemp(g_dir)) { printf("mkdtemp failed\n"); return 1; }

    make_wav("a.wav",   44100, 1, 16, 1, 10000, 0, 0, a);        /* 10000B = 3 块(4096+4096+1808) */
    make_wav("b.wav",   22050, 2, 16, 1, 8000,  0, 0, b);
    make_wav("st.wav",  48000, 2, 16, 1, 4000,  0, 0, st);
    make_wav("lst.wav", 44100, 1, 16, 1, 2000,  1, 0, lst);      /* data 前面有 LIST 块 */
    make_wav("big.wav", 44100, 1, 16, 1, 2000,  0, 999999, big); /* 头里把 data 长度写大了 */
    make_wav("bad8.wav",44100, 1, 8,  1, 2000,  0, 0, bad8);
    make_wav("fmt3.wav",44100, 1, 16, 3, 2000,  0, 0, badfmt);   /* 非 PCM */
    make_wav("odd.wav", 44100, 2, 16, 1, 2002,  0, 0, odd);      /* 2002B,不是整帧(4B)的倍数 */
    make_wav("tiny.wav",44100, 1, 16, 1, 0,     0, 0, tiny);

    /* ---- WAV 解析 ---- */
    f = fopen(a, "rb"); CHECK(f && audio_wav_parse(f, &w) == 0); fclose(f);
    CHECK(w.samplerate == 44100 && w.channels == 1 && w.bits == 16 && w.data_size == 10000 && w.data_offset == 44);
    f = fopen(lst, "rb"); CHECK(f && audio_wav_parse(f, &w) == 0); fclose(f);
    CHECK(w.data_size == 2000 && w.data_offset == 44 + 14);                       /* 跳过了 LIST 块 */
    f = fopen(big, "rb"); CHECK(f && audio_wav_parse(f, &w) == 0); fclose(f);
    CHECK(w.data_size == 2000);                                                   /* 按文件实际大小截断 */
    f = fopen(odd, "rb"); CHECK(f && audio_wav_parse(f, &w) == 0); fclose(f);
    CHECK(w.data_size == 2000);                                                   /* 只要整帧 */
    f = fopen(bad8, "rb");  CHECK(f && audio_wav_parse(f, &w) != 0); fclose(f);   /* 8 位拒收 */
    f = fopen(badfmt, "rb");CHECK(f && audio_wav_parse(f, &w) != 0); fclose(f);   /* 非 PCM 拒收 */
    f = fopen(tiny, "rb");  CHECK(f && audio_wav_parse(f, &w) != 0); fclose(f);   /* 没有数据拒收 */
    CHECK(audio_wav_parse(NULL, &w) != 0);

    /* ---- 未初始化时的保护 ---- */
    r = req(a, 1, 0, 0);
    CHECK(audio_tone_play(&r) == -1);
    CHECK(!audio_tone_playing());
    audio_tone_init(&PLAT);
    audio_log_set_level(0);                       /* 单测不打日志(出错的 mw_loge 照常) */
    CHECK(audio_log_get_level() == 0);
    audio_log_set_level(9);  CHECK(audio_log_get_level() == 2);                    /* 钳位 */
    audio_log_set_level(-3); CHECK(audio_log_get_level() == 0);
    audio_log_set_level(0);

    /* ---- 参数非法 ---- */
    CHECK(audio_tone_play(NULL) == -1);
    r = req("", 1, 0, 0); CHECK(audio_tone_play(&r) == -1);
    r = req(NULL, 1, 0, 0); CHECK(audio_tone_play(&r) == -1);

    /* ---- 播一遍 ---- */
    reset();
    r = req(a, 1, 0, 0); CHECK(audio_tone_play(&r) == 0);
    CHECK(audio_tone_playing());
    CHECK(run_until_idle(10, 100) < 100);
    CHECK(g_bytes == 10000 && g_opens == 1 && g_closes == 1 && g_rate == 44100 && g_ch == 1);
    CHECK(!audio_tone_playing());
    CHECK(audio_tone_step() == AUDIO_TONE_IDLE_MS);

    /* ---- 播 3 遍 ---- */
    reset(); r = req(a, 3, 0, 0); audio_tone_play(&r); run_until_idle(10, 200);
    CHECK(g_bytes == 30000 && g_opens == 1 && g_closes == 1);

    /* ---- 立体声 + 别的采样率 ---- */
    reset(); r = req(b, 1, 0, 0); audio_tone_play(&r); run_until_idle(10, 100);
    CHECK(g_bytes == 8000 && g_rate == 22050 && g_ch == 2);

    /* ---- 声卡每次打开后要下发音量 ---- */
    reset(); audio_volume_set_ch(AUDIO_CH_MEDIA, 5); g_vol_calls = 0;       /* 本地提示音默认跟「媒体」那一路 */
    r = req(a, 1, 0, 0); audio_tone_play(&r); run_until_idle(10, 100);
    CHECK(g_vol_calls == 1 && g_vol_last == audio_volume_level_to_pct(5));

    /* ---- loops=0 + max_ms:到时间停 ---- */
    reset(); g_write_wait = 46;       /* 每块 ~46ms,和真声卡一样 */
    r = req(a, 0, 200, 0); audio_tone_play(&r);
    { int n = 0; while (audio_tone_playing() && n < 1000) { uint32_t w = audio_tone_step(); g_now += w ? w : 1; n++; } CHECK(n < 1000); }
    CHECK(g_bytes > 0 && g_bytes < 10 * 4096 && g_closes == 1 && g_now >= 200 && g_now < 200 + 2 * 46 + 10);

    /* ---- loops=0 无上限:一直播直到 stop,stop 最迟一块后生效 ---- */
    reset(); g_write_wait = 0;
    r = req(a, 0, 0, 0); audio_tone_play(&r);
    for (int i = 0; i < 50; i++) audio_tone_step();
    CHECK(audio_tone_playing() && g_bytes > 10000);
    size_t before = g_bytes;
    audio_tone_stop();
    audio_tone_step();
    CHECK(!audio_tone_playing() && g_closes == 1 && g_bytes == before);          /* stop 之后不再写 */
    audio_tone_stop();                                                            /* 没在播时 stop 是空操作 */
    CHECK(audio_tone_step() == AUDIO_TONE_IDLE_MS && g_closes == 1);

    /* ---- 请求排队后在 step 之前 stop:不播 ---- */
    reset(); r = req(a, 1, 0, 0); audio_tone_play(&r); audio_tone_stop();
    CHECK(!audio_tone_playing()); audio_tone_step(); CHECK(g_opens == 0);

    /* ---- 覆盖:排队中的请求被新请求覆盖,只播最后一个 ---- */
    reset(); r = req(a, 1, 0, 0); audio_tone_play(&r); r = req(b, 1, 0, 0); audio_tone_play(&r);
    run_until_idle(10, 100);
    CHECK(g_bytes == 8000 && g_opens == 1);

    /* ---- 覆盖:播放中来新请求,旧的让位 ---- */
    reset(); r = req(a, 0, 0, 0); audio_tone_play(&r);
    for (int i = 0; i < 5; i++) audio_tone_step();
    r = req(st, 1, 0, 0); audio_tone_play(&r);
    run_until_idle(10, 100);
    CHECK(g_closes == 2 && g_opens == 2 && g_rate == 48000 && g_ch == 2);       /* 格式变了:关了重开 */

    /* ---- 同格式连续播放:声卡 close 再 open(每个提示音独立开关功放) ---- */
    reset(); r = req(a, 1, 0, 0); audio_tone_play(&r); run_until_idle(10, 100);
    r = req(a, 1, 0, 0); audio_tone_play(&r); run_until_idle(10, 100);
    CHECK(g_opens == 2 && g_closes == 2 && g_bytes == 20000);

    /* ---- 按键音(可抢占)不能打断报警音(不可抢占) ---- */
    reset(); r = req(a, 0, 0, 0); audio_tone_play(&r);
    for (int i = 0; i < 3; i++) audio_tone_step();
    r = req(b, 1, 0, 1); CHECK(audio_tone_play(&r) == 0);                          /* 受理但丢弃 */
    for (int i = 0; i < 5; i++) audio_tone_step();
    CHECK(g_rate == 44100 && g_opens == 1);                                         /* 还是报警音,没换成按键音 */
    audio_tone_stop(); audio_tone_step();

    /* ---- 按键音之间 / 报警音打断按键音:允许 ---- */
    reset(); r = req(a, 0, 0, 1); audio_tone_play(&r);
    for (int i = 0; i < 3; i++) audio_tone_step();
    r = req(b, 1, 0, 0); audio_tone_play(&r);                                       /* 报警音抢占按键音 */
    run_until_idle(10, 100);
    CHECK(g_rate == 22050 && g_opens == 2);

    /* ---- 文件不存在 / 坏文件:不开声卡,不卡死 ---- */
    reset(); r = req("/nonexistent/x.wav", 1, 0, 0); CHECK(audio_tone_play(&r) == 0);
    audio_tone_step(); CHECK(g_opens == 0 && !audio_tone_playing());
    r = req(bad8, 1, 0, 0); audio_tone_play(&r); audio_tone_step();
    CHECK(g_opens == 0 && !audio_tone_playing());

    /* ---- 奇数字节的 data:只写整帧 ---- */
    reset(); r = req(odd, 1, 0, 0); audio_tone_play(&r); run_until_idle(10, 100);
    CHECK(g_bytes == 2000);

    /* ---- ID 表 ---- */
    CHECK(audio_tone_path(AUDIO_TONE_NONE) == NULL && audio_tone_path(99) == NULL);
    for (uint16_t id = AUDIO_TONE_600_1; id <= AUDIO_TONE_BTN_CHIME; id++) {
        const char *p = audio_tone_path(id);
        CHECK(p && strstr(p, ".wav") && strncmp(p, "/rodata/lvgl_data/audio/", 24) == 0);
    }
    CHECK(audio_tone_play_id(99) == -1);

    /* ---- 音量换算 ---- */
    CHECK(audio_volume_level_to_pct(0) == 0 && audio_volume_level_to_pct(AUDIO_VOL_MAX) == 100);
    for (int l = 1; l <= AUDIO_VOL_MAX; l++) CHECK(audio_volume_level_to_pct(l) > audio_volume_level_to_pct(l - 1));   /* 严格递增 */
    CHECK(audio_volume_level_to_pct(-5) == 0 && audio_volume_level_to_pct(99) == 100);                                    /* 钳位 */
    CHECK(audio_volume_level_to_pct(AUDIO_VOL_DEFAULT) == 50);
    /* ---- 三路各自独立 ---- */
    audio_volume_set_all(AUDIO_VOL_DEFAULT);
    CHECK(audio_volume_get_ch(AUDIO_CH_NAV) == 8 && audio_volume_get_ch(AUDIO_CH_PHONE) == 8 && audio_volume_get_ch(AUDIO_CH_MEDIA) == 8);
    CHECK(audio_volume_set_ch(AUDIO_CH_NAV, 3) == 0);
    CHECK(audio_volume_get_ch(AUDIO_CH_NAV) == 3 && audio_volume_get_ch(AUDIO_CH_PHONE) == 8 && audio_volume_get_ch(AUDIO_CH_MEDIA) == 8);   /* 只动了导航 */
    CHECK(audio_volume_set_ch(AUDIO_CH_PHONE, 0) == 0 && audio_volume_get_ch(AUDIO_CH_PHONE) == 0 && audio_volume_get_ch(AUDIO_CH_NAV) == 3);
    CHECK(audio_volume_set_ch((audio_ch_e)AUDIO_CH_NUM, 5) == -1 && audio_volume_set_ch((audio_ch_e)-1, 5) == -1);                            /* 通路越界 */
    CHECK(audio_volume_set_ch(AUDIO_CH_MEDIA, -1) == -1 && audio_volume_set_ch(AUDIO_CH_MEDIA, AUDIO_VOL_MAX + 1) == -1);                  /* 档位越界 */
    CHECK(audio_volume_get_ch(AUDIO_CH_MEDIA) == 8);                                                                                         /* 越界不改 */
    CHECK(audio_volume_get_ch((audio_ch_e)AUDIO_CH_NUM) == -1);
    CHECK(audio_volume_set_all(AUDIO_VOL_MAX + 1) == -1 && audio_volume_set_all(6) == 0);
    CHECK(audio_volume_get_ch(AUDIO_CH_NAV) == 6 && audio_volume_get_ch(AUDIO_CH_PHONE) == 6 && audio_volume_get_ch(AUDIO_CH_MEDIA) == 6);

    /* ---- 发声来源 -> 用哪一路的音量 ---- */
    CHECK(audio_volume_src_to_ch(AUDIO_SRC_DEFAULT) == AUDIO_TONE_FOLLOWS_CH && AUDIO_TONE_FOLLOWS_CH == AUDIO_CH_MEDIA);
    CHECK(audio_volume_src_to_ch(AUDIO_SRC_NAV) == AUDIO_CH_NAV && audio_volume_src_to_ch(AUDIO_SRC_PHONE) == AUDIO_CH_PHONE &&
          audio_volume_src_to_ch(AUDIO_SRC_MEDIA) == AUDIO_CH_MEDIA && audio_volume_src_to_ch(99) == AUDIO_TONE_FOLLOWS_CH);
    audio_volume_set_ch(AUDIO_CH_NAV, 2); audio_volume_set_ch(AUDIO_CH_PHONE, 5); audio_volume_set_ch(AUDIO_CH_MEDIA, 9);
    {
        const uint8_t src[4] = { AUDIO_SRC_DEFAULT, AUDIO_SRC_NAV, AUDIO_SRC_PHONE, AUDIO_SRC_MEDIA };
        const int     lvl[4] = { 9, 2, 5, 9 };                                  /* 默认跟媒体 */
        for (int i = 0; i < 4; i++) {
            reset();
            audio_tone_req_t q = req(a, 1, 0, 0); q.src = src[i];
            audio_tone_play(&q); run_until_idle(10, 100);
            CHECK(g_vol_calls == 1 && g_vol_last == audio_volume_level_to_pct(lvl[i]));
        }
    }

    /* ---- 播放中调「正在发声的那一路」立刻生效;调别的路不下发 ---- */
    reset(); g_write_wait = 0;
    { audio_tone_req_t q = req(a, 0, 0, 0); q.src = AUDIO_SRC_NAV; audio_tone_play(&q); }
    for (int i = 0; i < 3; i++) audio_tone_step();
    CHECK(g_vol_calls == 1 && g_vol_last == audio_volume_level_to_pct(2));
    audio_volume_set_ch(AUDIO_CH_PHONE, 7);                                       /* 别的路:不动硬件 */
    CHECK(g_vol_calls == 1);
    audio_volume_set_ch(AUDIO_CH_NAV, 4);                                         /* 就是这一路:立刻生效 */
    CHECK(g_vol_calls == 2 && g_vol_last == audio_volume_level_to_pct(4));
    audio_tone_stop(); audio_tone_step();
    audio_volume_set_ch(AUDIO_CH_NAV, 1);                                         /* 没在播:回到默认来源(媒体),调导航不动硬件 */
    CHECK(g_vol_calls == 2);
    audio_volume_set_ch(AUDIO_CH_MEDIA, 9);

    /* ---- 被覆盖时声卡保持打开(同格式),换来源就换音量 ---- */
    reset(); g_write_wait = 0;
    { audio_tone_req_t q = req(a, 0, 0, 0); q.src = AUDIO_SRC_NAV; audio_tone_play(&q); }
    for (int i = 0; i < 3; i++) audio_tone_step();
    { audio_tone_req_t q = req(a, 1, 0, 0); q.src = AUDIO_SRC_MEDIA; audio_tone_play(&q); }
    run_until_idle(10, 100);
    CHECK(g_opens == 1 && g_closes == 1);                                         /* 同格式覆盖:没有关了再开 */
    CHECK(g_vol_calls == 2 && g_vol_last == audio_volume_level_to_pct(9));        /* 新来源的音量 */
    reset();
    { audio_tone_req_t q = req(a, 0, 0, 0); audio_tone_play(&q); }
    for (int i = 0; i < 3; i++) audio_tone_step();
    { audio_tone_req_t q = req(st, 1, 0, 0); audio_tone_play(&q); }               /* 格式不同:必须重开 */
    run_until_idle(10, 100);
    CHECK(g_opens == 2 && g_closes == 2);
    /* 覆盖时新文件打不开:声卡不能一直开着 */
    reset();
    { audio_tone_req_t q = req(a, 0, 0, 0); audio_tone_play(&q); }
    for (int i = 0; i < 3; i++) audio_tone_step();
    { audio_tone_req_t q = req("/nonexistent/y.wav", 1, 0, 0); audio_tone_play(&q); }
    audio_tone_step();
    CHECK(!audio_tone_playing() && g_opens == 1 && g_closes == 1);

    /* ---- 档位 <-> 百分比 ---- */
    CHECK(audio_volume_level_to_pct(0) == 0 && audio_volume_level_to_pct(AUDIO_VOL_MAX) == 100);
    for (int l = 1; l <= AUDIO_VOL_MAX; l++) CHECK(audio_volume_level_to_pct(l) > audio_volume_level_to_pct(l - 1));   /* 严格递增 */
    CHECK(audio_volume_level_to_pct(-5) == 0 && audio_volume_level_to_pct(99) == 100);                                    /* 钳位 */
    CHECK(audio_volume_level_to_pct(AUDIO_VOL_DEFAULT) == 50);
    CHECK(!strcmp(audio_volume_ch_name(AUDIO_CH_NAV), "nav") && !strcmp(audio_volume_ch_name(AUDIO_CH_PHONE), "phone") &&
          !strcmp(audio_volume_ch_name(AUDIO_CH_MEDIA), "media") && !strcmp(audio_volume_ch_name((audio_ch_e)9), "?"));

    { char cmd[160]; snprintf(cmd, sizeof cmd, "rm -rf %s", g_dir); if (system(cmd)) {} }
    if (fails) { printf("%d FAILED (audio_tone)\n", fails); return 1; }
    printf("ALL TESTS PASSED (audio_tone)\n");
    return 0;
}
