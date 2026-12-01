#include "vehicle_ota.h"
#include <string.h>

/* PLACEHOLDER：见头文件。
 * 接入 MCU 版本：把 vehicle_data.c 里 "#if 0" 的 veicle_get_data_mcu_ver() 打开并在这里调用（先确认 get_mcu_version() 在 D211 上有定义）。 */

bool vehicle_ota_get(vehicle_ota_target_e target, vehicle_ota_info_t *out)
{
    (void)target;
    if (out)
        memset(out, 0, sizeof *out);
    return false;
}

int vehicle_ota_start(vehicle_ota_target_e target)
{
    (void)target;
    return -1;
}

bool vehicle_sys_get_mcu_version(char *buf, size_t len)
{
    if (buf && len > 0)
        buf[0] = '\0';
    return false;
}
