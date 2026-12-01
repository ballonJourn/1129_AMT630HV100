#include "vehicle_carlink.h"

/* PLACEHOLDER：见头文件。 */

static bool empty(char *buf, size_t len)
{
    if (buf && len > 0)
        buf[0] = '\0';
    return false;
}

bool vehicle_carlink_get_device_name(char *buf, size_t len)  { return empty(buf, len); }
bool vehicle_carlink_get_qr_payload(char *buf, size_t len)   { return empty(buf, len); }
