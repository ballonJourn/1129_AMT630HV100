#include "vehicle_volume_audio.h"
#include "vehicle_volume.h"
#include "audio_manage.h"

#if MW_AUDIO_ENABLE

_Static_assert(VEHICLE_VOLUME_MAX == AUDIO_VOL_MAX, "界面音量档数要和 audio_volume 一致");
_Static_assert((int)VEHICLE_VOLUME_NAV == (int)AUDIO_CH_NAV && (int)VEHICLE_VOLUME_PHONE == (int)AUDIO_CH_PHONE &&
               (int)VEHICLE_VOLUME_MEDIA == (int)AUDIO_CH_MEDIA && (int)VEHICLE_VOLUME_CH_NUM == (int)AUDIO_CH_NUM,
               "三路的顺序要和 audio_ch_e 一致");

static bool be_get(vehicle_volume_ch_e ch, int32_t *level)
{
    if (!level || ch < 0 || ch >= VEHICLE_VOLUME_CH_NUM || !audio_manage_ready())
        return false;
    *level = audio_volume_get_ch((audio_ch_e)ch);
    return true;
}

static int be_set(vehicle_volume_ch_e ch, int32_t level)
{
    if (ch < 0 || ch >= VEHICLE_VOLUME_CH_NUM || !audio_manage_ready())
        return -1;
    if (audio_volume_set_ch((audio_ch_e)ch, (int)level) != 0)
        return -1;
    audio_manage_volume_preview((audio_ch_e)ch);      /* 用这一路的音量响一声示例音 */
    return 0;
}

static const vehicle_volume_backend_t BE = { be_get, be_set };

void vehicle_volume_audio_register(void)
{
    vehicle_volume_register_backend(&BE);
}

#else

void vehicle_volume_audio_register(void) { }

#endif
