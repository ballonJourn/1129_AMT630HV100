/* 音量档位 <-> 硬件百分比、三路各自的档位,见 audio_volume.h */
#include "audio_volume.h"
#include "audio_tone.h"
#include "audio_log.h"

/* 每档 3dB,10 档 = 100%:round(100 * 10^(-(10-n)*3/20)) */
static const uint8_t k_pct[AUDIO_VOL_MAX + 1] = { 0, 4, 6, 9, 13, 18, 25, 35, 50, 71, 100 };
static const char *const k_names[AUDIO_CH_NUM] = { "nav", "phone", "media" };

static int     s_level[AUDIO_CH_NUM] = { AUDIO_VOL_DEFAULT, AUDIO_VOL_DEFAULT, AUDIO_VOL_DEFAULT };
static uint8_t s_active_src = AUDIO_SRC_DEFAULT;

uint8_t audio_volume_level_to_pct(int level)
{
    if (level < 0) level = 0;
    if (level > AUDIO_VOL_MAX) level = AUDIO_VOL_MAX;
    return k_pct[level];
}

const char *audio_volume_ch_name(audio_ch_e ch)
{
    return (ch >= 0 && ch < AUDIO_CH_NUM) ? k_names[ch] : "?";
}

audio_ch_e audio_volume_src_to_ch(uint8_t src)
{
    if (src >= AUDIO_SRC_NAV && src <= AUDIO_SRC_MEDIA) return (audio_ch_e)(src - AUDIO_SRC_NAV);
    return AUDIO_TONE_FOLLOWS_CH;
}

int audio_volume_get_ch(audio_ch_e ch)
{
    return (ch >= 0 && ch < AUDIO_CH_NUM) ? s_level[ch] : -1;
}

static void apply_active(void)
{
    const audio_platform_t *p = audio_tone_platform();
    if (p && p->set_volume)
        p->set_volume(audio_volume_level_to_pct(s_level[audio_volume_src_to_ch(s_active_src)]));
}

int audio_volume_set_ch(audio_ch_e ch, int level)
{
    if (ch < 0 || ch >= AUDIO_CH_NUM) return -1;
    if (level < 0 || level > AUDIO_VOL_MAX) {
        AUDIO_LOG(1, "volume %s %d out of range [0, %d]", audio_volume_ch_name(ch), level, AUDIO_VOL_MAX);
        return -1;
    }
    s_level[ch] = level;
    if (audio_volume_src_to_ch(s_active_src) == ch) apply_active();   /* 正在发声的就是这一路:立刻生效 */
    AUDIO_LOG(1, "volume %s %d/%d (hardware %u%%)", audio_volume_ch_name(ch), level, AUDIO_VOL_MAX,
              (unsigned)audio_volume_level_to_pct(level));
    return 0;
}

int audio_volume_set_all(int level)
{
    if (level < 0 || level > AUDIO_VOL_MAX) return -1;
    for (int c = 0; c < AUDIO_CH_NUM; c++) audio_volume_set_ch((audio_ch_e)c, level);
    return 0;
}

void audio_volume_activate(uint8_t src)
{
    s_active_src = src;
    apply_active();
}

void audio_volume_deactivate(void)
{
    s_active_src = AUDIO_SRC_DEFAULT;
}
