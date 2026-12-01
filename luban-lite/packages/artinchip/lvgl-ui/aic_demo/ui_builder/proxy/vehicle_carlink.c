#include "vehicle_carlink.h"
#include "vehicle_param.h"

/* PLACEHOLDER：见头文件。 */

static bool empty(char *buf, size_t len)
{
    if (buf && len > 0)
        buf[0] = '\0';
    return false;
}

static const vehicle_carlink_backend_t *be;

void vehicle_carlink_register_backend(const vehicle_carlink_backend_t *ops)
{
    be = ops;
}

bool vehicle_carlink_get_device_name(char *buf, size_t len)
{
    empty(buf, len);
    return be && be->get_device_name && buf && len > 0 && be->get_device_name(buf, len);
}

bool vehicle_carlink_get_qr_payload(char *buf, size_t len)
{
    empty(buf, len);
    return be && be->get_qr_payload && buf && len > 0 && be->get_qr_payload(buf, len);
}

/* 数据总线 VEH_CARLINK_CONNECTED（carlink 模块在连接 / 断开时写 1 / 0） */
bool vehicle_carlink_is_connected(void)
{
    return vehicle_get_data(VEH_CARLINK_CONNECTED) == 1;
}
