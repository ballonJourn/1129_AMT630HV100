/* 音量档位 <-> 硬件百分比,见 audio_volume.h */
#include "audio_volume.h"
#include "audio_tone.h"
#include "audio_log.h"

/* 每档 3dB,10 档 = 100%:round(100 * 10^(-(10-n)*3/20)) */
static const uint8_t k_pct[AUDIO_VOL_MAX + 1] = { 0, 4, 6, 9, 13, 18, 25, 35, 50, 71, 100 };

static int s_level = AUDIO_VOL_DEFAULT;

uint8_t audio_volume_level_to_pct(int level)
{
    if (level < 0) level = 0;
    if (level > AUDIO_VOL_MAX) level = AUDIO_VOL_MAX;
    return k_pct[level];
}

int audio_volume_get(void) { return s_level; }

void audio_volume_apply(void)
{
    const audio_platform_t *p = audio_tone_platform();
    if (p && p->set_volume) p->set_volume(audio_volume_level_to_pct(s_level));
}

int audio_volume_set(int level)
{
    if (level < 0 || level > AUDIO_VOL_MAX) { AUDIO_LOG(1, "volume %d out of range [0, %d]", level, AUDIO_VOL_MAX); return -1; }
    s_level = level;
    audio_volume_apply();
    AUDIO_LOG(1, "volume %d/%d (hardware %u%%)", level, AUDIO_VOL_MAX, (unsigned)audio_volume_level_to_pct(level));
    return 0;
}
