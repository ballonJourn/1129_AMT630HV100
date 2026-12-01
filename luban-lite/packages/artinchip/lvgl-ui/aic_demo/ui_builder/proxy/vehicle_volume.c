#include "vehicle_volume.h"

/* PLACEHOLDER：见头文件。接入时在这里调用音频中间层。 */

bool vehicle_volume_get(vehicle_volume_ch_e ch, int32_t *level)
{
    (void)ch; (void)level;
    return false;
}

int vehicle_volume_set(vehicle_volume_ch_e ch, int32_t level)
{
    (void)ch; (void)level;
    return -1;
}
