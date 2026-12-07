#include "vehicle_volume_audio.h"
#include "vehicle_volume.h"
#include "audio_manage.h"

#if MW_AUDIO_ENABLE

_Static_assert(VEHICLE_VOLUME_MAX == AUDIO_VOL_MAX, "界面音量档数要和 audio_volume 一致");

static bool be_get(vehicle_volume_ch_e ch, int32_t *level)
{
    if (!level || ch < 0 || ch >= VEHICLE_VOLUME_CH_NUM || !audio_manage_ready())
        return false;
    *level = audio_volume_get();
    return true;
}

static int be_set(vehicle_volume_ch_e ch, int32_t level)
{
    if (ch < 0 || ch >= VEHICLE_VOLUME_CH_NUM || !audio_manage_ready())
        return -1;
    return audio_volume_set((int)level);
}

static const vehicle_volume_backend_t BE = { be_get, be_set };

void vehicle_volume_audio_register(void)
{
    vehicle_volume_register_backend(&BE);
}

#else

void vehicle_volume_audio_register(void) { }

#endif
