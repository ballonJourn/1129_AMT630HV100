/* 提示音(WAV)播放器核心,见 audio_tone.h。 */
#include <string.h>
#include "audio_tone.h"
#include "audio_volume.h"
#include "mw_log.h"
#include "audio_log.h"

#define TONE_CHUNK      4096        /* 每次读 / 写一块,和 qiji-hmi 一样,stop 最迟约一块的时间生效 */
#define TONE_PATH_MAX   128

/* WAV 所在目录:随 UI 资源装进 rodata(ui_builder/1024x600/assets/audio/) */
#ifndef AUDIO_TONE_DIR
#define AUDIO_TONE_DIR  "/rodata/lvgl_data/audio/"
#endif

/* ---- ID -> 文件 / 默认播放参数(取自 qiji-hmi hcn_alarm_audio.c 的 g_tone_map 与 hcn_alarm_manage.h 的 ALARM_WAV_* 说明) ---- */
typedef struct {
    uint16_t    id;
    const char *file;
    uint8_t     loops;
    uint32_t    max_ms;
    uint8_t     preemptible;
} tone_info_t;

static const tone_info_t k_tones[] = {
    { AUDIO_TONE_600_1,      "600hz_500ms_on_500ms_off.wav",   1,     0, 0 },
    { AUDIO_TONE_744_6,      "744hz_500ms_on_500ms_off.wav",   6,     0, 0 },
    { AUDIO_TONE_LONG,       "2.25hz_1s_keep_alarm.wav",       0,     0, 0 },   /* 连续,直到 stop */
    { AUDIO_TONE_SEATBELT,   "2hz_500ms_on_500ms_off.wav",     0, 30000, 0 },   /* 30s 上限 */
    { AUDIO_TONE_TURN,       "click_turn_500ms_on.wav",        1,     0, 0 },
    { AUDIO_TONE_195_6,      "1.95hz_400ms_0n_400ms_off.wav",  6,     0, 0 },
    { AUDIO_TONE_600_6,      "600hz_500ms_on_500ms_off.wav",   6,     0, 0 },
    { AUDIO_TONE_600_3,      "600hz_500ms_on_500ms_off.wav",   3,     0, 0 },
    { AUDIO_TONE_TURN_CLACK, "clack_turn_500ms_on.wav",        1,     0, 0 },
    { AUDIO_TONE_BTN_CHIME,  "car_button_chime.wav",           1,   200, 1 },   /* 按键音:占位,可被报警抢占 */
};
#define N_TONES ((int)(sizeof k_tones / sizeof k_tones[0]))

/* 路径要能当字面量拼出来:每个文件名对应一个静态缓冲,第一次用到时组装 */
static char s_paths[N_TONES][TONE_PATH_MAX];

static const tone_info_t *tone_find(uint16_t id)
{
    for (int i = 0; i < N_TONES; i++)
        if (k_tones[i].id == id) return &k_tones[i];
    return NULL;
}

const char *audio_tone_path(uint16_t id)
{
    const tone_info_t *t = tone_find(id);
    if (!t) return NULL;
    char *p = s_paths[t - k_tones];
    if (!p[0]) snprintf(p, TONE_PATH_MAX, "%s%s", AUDIO_TONE_DIR, t->file);
    return p;
}

/* ---- WAV 头解析 ---- */
static uint32_t rd32(const uint8_t *b) { return (uint32_t)b[0] | (uint32_t)b[1] << 8 | (uint32_t)b[2] << 16 | (uint32_t)b[3] << 24; }
static uint16_t rd16(const uint8_t *b) { return (uint16_t)(b[0] | b[1] << 8); }

int audio_wav_parse(FILE *f, audio_wav_t *out)
{
    uint8_t h[12], c[8], fmt[16];
    bool have_fmt = false;
    long file_end;

    if (!f || !out) return -1;
    if (fseek(f, 0, SEEK_END) != 0) return -1;
    file_end = ftell(f);
    if (file_end < 44 || fseek(f, 0, SEEK_SET) != 0) return -1;
    if (fread(h, 1, 12, f) != 12 || memcmp(h, "RIFF", 4) || memcmp(h + 8, "WAVE", 4)) return -1;

    memset(out, 0, sizeof *out);
    while (fread(c, 1, 8, f) == 8) {
        uint32_t sz = rd32(c + 4);
        long body = ftell(f);
        if (!memcmp(c, "fmt ", 4)) {
            if (sz < 16 || fread(fmt, 1, 16, f) != 16) return -1;
            if (rd16(fmt) != 1) return -1;                      /* 只收 PCM */
            out->channels   = rd16(fmt + 2);
            out->samplerate = rd32(fmt + 4);
            out->bits       = rd16(fmt + 14);
            have_fmt = true;
        } else if (!memcmp(c, "data", 4)) {
            if (!have_fmt) return -1;
            if (out->bits != 16 || out->channels < 1 || out->channels > 2 || out->samplerate < 8000 || out->samplerate > 96000)
                return -1;
            if ((long)sz > file_end - body) sz = (uint32_t)(file_end - body);   /* 头里的长度写大了,按文件实际大小 */
            sz -= sz % ((uint32_t)out->channels * 2u);                          /* 只要整帧 */
            if (sz == 0) return -1;
            out->data_offset = body;
            out->data_size   = sz;
            return 0;
        }
        if (fseek(f, body + (long)sz + (long)(sz & 1u), SEEK_SET) != 0) return -1;
    }
    return -1;
}

/* ---- 播放状态机 ---- */
typedef struct {
    char     path[TONE_PATH_MAX];
    uint8_t  loops;
    uint32_t max_ms;
    uint8_t  preemptible;
    uint8_t  src;
} req_t;

static audio_platform_t P;
static bool             s_inited;

int g_audio_log_level = AUDIO_LOG_DEFAULT;
void audio_log_set_level(int level) { g_audio_log_level = level < 0 ? 0 : (level > 2 ? 2 : level); }
int  audio_log_get_level(void)      { return g_audio_log_level; }

static const char *base_name(const char *path)
{
    const char *s = strrchr(path, '/');
    return s ? s + 1 : path;
}

static req_t            s_pending;
static volatile bool    s_has_pending;
static volatile bool    s_abort;            /* play()/stop() 置位,step() 里终止当前播放 */

static volatile bool    s_playing;
static volatile uint8_t s_cur_pre;
static FILE            *s_fp;
static audio_wav_t      s_wav;
static uint32_t         s_left;
static uint8_t          s_loops, s_done;
static uint32_t         s_max_ms, s_t0, s_bytes;
static bool             s_pcm_open;
static uint32_t         s_pcm_rate;
static uint16_t         s_pcm_ch;
static uint8_t          s_buf[TONE_CHUNK];

static void lock(void)   { if (P.lock)   P.lock(); }
static void unlock(void) { if (P.unlock) P.unlock(); }

void audio_tone_init(const audio_platform_t *p)
{
    if (!p || !p->now_ms || !p->pcm_open || !p->pcm_write || !p->pcm_close) return;
    P = *p;
    s_has_pending = false; s_abort = false; s_playing = false; s_pcm_open = false; s_fp = NULL;
    s_inited = true;
}

const audio_platform_t *audio_tone_platform(void) { return s_inited ? &P : NULL; }

static void drop_pcm(void)
{
    if (s_pcm_open) { P.pcm_close(); s_pcm_open = false; }
}

/* 只结束这一个提示音(关文件),声卡保持打开 —— 被新请求覆盖时用,新请求格式相同就直接接着用,
 * 不用关了再开一遍功放(板上每次开功放要等 200ms)。 */
static void finish_keep_pcm(void)
{
    if (s_playing) AUDIO_LOG(2, "tone end (%u bytes)", (unsigned)s_bytes);
    if (s_fp) { fclose(s_fp); s_fp = NULL; }
    audio_volume_deactivate();
    s_playing = false;
}

static void finish(void)
{
    finish_keep_pcm();
    drop_pcm();
}

static void start(const req_t *r)
{
    FILE *f = fopen(r->path, "rb");
    if (!f) { mw_loge("tone: cannot open %s", r->path); drop_pcm(); return; }
    if (audio_wav_parse(f, &s_wav) != 0) { mw_loge("tone: bad wav %s", r->path); fclose(f); drop_pcm(); return; }
    if (fseek(f, s_wav.data_offset, SEEK_SET) != 0) { fclose(f); drop_pcm(); return; }

    if (s_pcm_open && (s_pcm_rate != s_wav.samplerate || s_pcm_ch != s_wav.channels)) {
        P.pcm_close(); s_pcm_open = false;
    }
    if (!s_pcm_open) {
        if (P.pcm_open(s_wav.samplerate, s_wav.channels) != 0) {
            mw_loge("tone: pcm open failed (%u Hz, %u ch)", (unsigned)s_wav.samplerate, (unsigned)s_wav.channels);
            fclose(f);
            return;
        }
        s_pcm_open = true; s_pcm_rate = s_wav.samplerate; s_pcm_ch = s_wav.channels;
        AUDIO_LOG(2, "pcm open %u Hz %u ch", (unsigned)s_pcm_rate, (unsigned)s_pcm_ch);
    }
    audio_volume_activate(r->src);            /* 记下发声来源,把这一路的音量下发给声卡(声卡每次打开 / 换来源都要重新下发) */
    s_fp = f;
    s_left = s_wav.data_size; s_bytes = 0;
    s_loops = r->loops; s_done = 0; s_max_ms = r->max_ms; s_cur_pre = r->preemptible;
    s_t0 = P.now_ms();                        /* 计时从功放稳定、真正开始播放算起 */
    s_playing = true;
}

int audio_tone_play(const audio_tone_req_t *r)
{
    if (!s_inited || !r || !r->path || !r->path[0]) return -1;
    if (strlen(r->path) >= TONE_PATH_MAX) return -1;
    lock();
    if (r->preemptible && s_playing && !s_cur_pre) {      /* 报警蜂鸣中不叠加按键音 */
        unlock();
        AUDIO_LOG(2, "tone %s dropped (alarm tone playing)", base_name(r->path));
        return 0;
    }
    strcpy(s_pending.path, r->path);
    s_pending.loops = r->loops; s_pending.max_ms = r->max_ms; s_pending.preemptible = r->preemptible; s_pending.src = r->src;
    s_has_pending = true;
    s_abort = true;                                       /* 覆盖式:当前播放让位 */
    unlock();
    AUDIO_LOG(r->preemptible ? 2 : 1, "tone %s loops=%u max_ms=%u volume=%s", base_name(r->path), (unsigned)r->loops, (unsigned)r->max_ms,
              audio_volume_ch_name(audio_volume_src_to_ch(r->src)));
    return 0;
}

int audio_tone_play_id(uint16_t id)
{
    const tone_info_t *t = tone_find(id);
    audio_tone_req_t r;
    if (!t) return -1;
    r.path = audio_tone_path(id); r.loops = t->loops; r.max_ms = t->max_ms; r.preemptible = t->preemptible; r.src = AUDIO_SRC_DEFAULT;
    return audio_tone_play(&r);
}

int audio_tone_play_id_src(uint16_t id, uint8_t src)
{
    const tone_info_t *t = tone_find(id);
    audio_tone_req_t r;
    if (!t) return -1;
    r.path = audio_tone_path(id); r.loops = t->loops; r.max_ms = t->max_ms; r.preemptible = t->preemptible; r.src = src;
    return audio_tone_play(&r);
}

int audio_tone_stop(void)
{
    if (!s_inited) return -1;
    lock();
    s_has_pending = false;
    s_abort = true;
    unlock();
    return 0;
}

bool audio_tone_playing(void) { return s_playing || s_has_pending; }

uint32_t audio_tone_step(void)
{
    req_t r;
    bool ab, hp;
    size_t want, n;
    uint32_t wait;

    if (!s_inited) return AUDIO_TONE_IDLE_MS;

    lock();
    ab = s_abort; s_abort = false;
    hp = s_has_pending;
    if (hp) { r = s_pending; s_has_pending = false; }
    unlock();

    if (s_playing && ab) { if (hp) finish_keep_pcm(); else finish(); }   /* 被新请求覆盖:声卡留着给它用 */
    if (hp) start(&r);
    if (!s_playing) return AUDIO_TONE_IDLE_MS;

    if (s_max_ms && (uint32_t)(P.now_ms() - s_t0) >= s_max_ms) { finish(); return AUDIO_TONE_IDLE_MS; }

    want = s_left < TONE_CHUNK ? s_left : TONE_CHUNK;
    n = want ? fread(s_buf, 1, want, s_fp) : 0;
    n -= n % ((size_t)s_wav.channels * 2u);
    if (n == 0) {                                          /* 这一遍播完 */
        s_done++;
        if ((s_loops && s_done >= s_loops) || fseek(s_fp, s_wav.data_offset, SEEK_SET) != 0) {
            finish();
            return AUDIO_TONE_IDLE_MS;
        }
        s_left = s_wav.data_size;
        return 0;
    }
    wait = P.pcm_write(s_buf, n);
    s_left -= (uint32_t)n; s_bytes += (uint32_t)n;
    return wait;
}
