#include "vehicle_volume.h"

/* 接口见头文件。没有后端时不可用（取值 false、设置 -1）；中间层接上音频后调用 vehicle_volume_register_backend()。 */
static const vehicle_volume_backend_t *be;

void vehicle_volume_register_backend(const vehicle_volume_backend_t *ops)
{
    be = ops;
}

bool vehicle_volume_get(vehicle_volume_ch_e ch, int32_t *level)
{
    if (!be || !be->get || ch < 0 || ch >= VEHICLE_VOLUME_CH_NUM)
        return false;
    return be->get(ch, level);
}

int vehicle_volume_set(vehicle_volume_ch_e ch, int32_t level)
{
    if (!be || !be->set || ch < 0 || ch >= VEHICLE_VOLUME_CH_NUM || level < 0 || level > VEHICLE_VOLUME_MAX)
        return -1;
    return be->set(ch, level);
}
