#include "audio_manage.h"

#if MW_AUDIO_ENABLE

#include <string.h>
#include "mw_log.h"

static bool s_ready;

bool audio_manage_ready(void) { return s_ready; }

int audio_manage_attach(const audio_platform_t *p)
{
    audio_tone_init(p);
    if (!audio_tone_platform()) return -1;
    s_ready = true;
    return 0;
}

void audio_manage_key_chime(void)
{
    if (s_ready) audio_tone_play_id(AUDIO_TONE_BTN_CHIME);
}

int audio_manage_tone(uint16_t id)    { return s_ready ? audio_tone_play_id(id) : -1; }
int audio_manage_tone_src(uint16_t id, uint8_t src) { return s_ready ? audio_tone_play_id_src(id, src) : -1; }
int audio_manage_tone_stop(void)      { return s_ready ? audio_tone_stop() : -1; }

int audio_manage_volume_preview(audio_ch_e ch)
{
    if (!s_ready || ch < 0 || ch >= AUDIO_CH_NUM) return -1;
    return audio_tone_play_id_src(AUDIO_TONE_BTN_CHIME, (uint8_t)(AUDIO_SRC_NAV + ch));
}

/* ---------------- D211 板子:RT-Thread sound0(片上 DSPK + 功放使能脚) ---------------- */
#if defined(KERNEL_RTTHREAD) && defined(RT_USING_AUDIO)

#include <rtthread.h>
#include <rtdevice.h>

#define SOUND_DEVICE_NAME   "sound0"
#define PA_SETTLE_MS        200     /* 功放稳定时间:SDK aplay 的经验值(写在注释里的 "experience value") */
#define TAIL_SILENCE_BYTES  8192    /* 收尾补静音,免得最后一块被 close 截断成爆音 */

static rt_device_t s_snd;
static bool        s_opened;
static uint8_t     s_pct = 80;      /* 先记住,声卡打开后再下发:没打开时对 audio 设备 control 不安全 */
static struct rt_mutex s_lock;
static const uint8_t s_zeros[2048];

static uint32_t rtt_now_ms(void) { return (uint32_t)((uint64_t)rt_tick_get() * 1000u / RT_TICK_PER_SECOND); }
static void rtt_lock(void)   { rt_mutex_take(&s_lock, RT_WAITING_FOREVER); }
static void rtt_unlock(void) { rt_mutex_release(&s_lock); }

static void apply_volume(uint8_t pct)
{
    struct rt_audio_caps caps;
    memset(&caps, 0, sizeof caps);
    caps.main_type   = AUDIO_TYPE_MIXER;
    caps.sub_type    = AUDIO_MIXER_VOLUME;
    caps.udata.value = pct;
    rt_device_control(s_snd, AUDIO_CTL_CONFIGURE, &caps);
}

static void rtt_set_volume(uint8_t pct)
{
    s_pct = pct;
    if (s_opened) apply_volume(pct);
}

static int rtt_pcm_open(uint32_t rate, uint16_t ch)
{
    struct rt_audio_caps caps;
    int stream;

    s_snd = rt_device_find(SOUND_DEVICE_NAME);
    if (!s_snd) { mw_loge("audio: device %s not found", SOUND_DEVICE_NAME); return -1; }
    if (rt_device_open(s_snd, RT_DEVICE_OFLAG_WRONLY) != RT_EOK) { mw_loge("audio: open %s failed", SOUND_DEVICE_NAME); return -1; }

    memset(&caps, 0, sizeof caps);
    caps.main_type               = AUDIO_TYPE_OUTPUT;
    caps.sub_type                = AUDIO_DSP_PARAM;
    caps.udata.config.samplerate = rate;
    caps.udata.config.channels   = ch;
    caps.udata.config.samplebits = 16;
    rt_device_control(s_snd, AUDIO_CTL_CONFIGURE, &caps);

    stream = AUDIO_STREAM_REPLAY;                       /* 开始回放,这一步会打开功放 */
    rt_device_control(s_snd, AUDIO_CTL_START, &stream);
    rt_thread_mdelay(PA_SETTLE_MS);

    s_opened = true;
    apply_volume(s_pct);
    return 0;
}

static uint32_t rtt_pcm_write(const void *buf, size_t len)
{
    if (s_opened) rt_device_write(s_snd, 0, buf, len);   /* 阻塞到数据进了 DMA 缓冲,自带节拍 */
    return 0;
}

static void rtt_pcm_close(void)
{
    size_t left = TAIL_SILENCE_BYTES;
    if (!s_opened) return;
    while (left) {
        size_t n = left < sizeof s_zeros ? left : sizeof s_zeros;
        rt_device_write(s_snd, 0, s_zeros, n);
        left -= n;
    }
    rt_device_close(s_snd);
    s_opened = false;
}

static const audio_platform_t k_rtt_platform = {
    rtt_now_ms, rtt_pcm_open, rtt_pcm_write, rtt_pcm_close, rtt_set_volume, rtt_lock, rtt_unlock
};

static void audio_thread(void *arg)
{
    (void)arg;
    for (;;) {
        uint32_t ms = audio_tone_step();
        if (ms) rt_thread_mdelay(ms);
    }
}

int audio_manage_init(void)
{
    rt_thread_t tid;

    rt_mutex_init(&s_lock, "audio", RT_IPC_FLAG_PRIO);
    if (audio_manage_attach(&k_rtt_platform) != 0) return -1;
    tid = rt_thread_create("audio", audio_thread, RT_NULL, 4096, 22, 10);
    if (!tid) { mw_loge("audio: create thread failed"); return -1; }
    rt_thread_startup(tid);
    rt_kprintf("audio: ready (sound0, volume nav %d phone %d media %d of %d)\n", audio_volume_get_ch(AUDIO_CH_NAV),
               audio_volume_get_ch(AUDIO_CH_PHONE), audio_volume_get_ch(AUDIO_CH_MEDIA), AUDIO_VOL_MAX);
    return 0;
}

#else   /* 没有 RT-Thread 音频组件(别的配置 / PC 模拟器):用 audio_manage_attach 装自己的平台 */

int audio_manage_init(void)
{
    mw_loge("audio: no sound device in this build");
    return -1;
}

#endif /* KERNEL_RTTHREAD && RT_USING_AUDIO */
#endif /* MW_AUDIO_ENABLE */
