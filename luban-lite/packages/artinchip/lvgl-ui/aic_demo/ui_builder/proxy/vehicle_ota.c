#include "vehicle_ota.h"
#include <string.h>
#include "dev_config.h"
#if MW_UART_COMM_ENABLE
#include "mw_uart_parse_cmd.h"
#endif

/* 接口见头文件。没有后端时不可用；接入 MCU 版本：把 vehicle_data.c 里 "#if 0" 的 veicle_get_data_mcu_ver() 打开，
 * 并在后端的 mcu_version 里调用（先确认 get_mcu_version() 在 D211 上有定义）。 */
static const vehicle_ota_backend_t *be;

void vehicle_ota_register_backend(const vehicle_ota_backend_t *ops)
{
    be = ops;
}

bool vehicle_ota_get(vehicle_ota_target_e target, vehicle_ota_info_t *out)
{
    if (out)
        memset(out, 0, sizeof *out);
    if (!be || !be->get || target < 0 || target >= VEHICLE_OTA_TARGET_NUM || !out)
        return false;
    return be->get(target, out);
}

int vehicle_ota_start(vehicle_ota_target_e target)
{
    if (!be || !be->start || target < 0 || target >= VEHICLE_OTA_TARGET_NUM)
        return -1;
    return be->start(target);
}

bool vehicle_sys_get_mcu_version(char *buf, size_t len)
{
    if (buf && len > 0)
        buf[0] = '\0';
    if (!buf || len == 0)
        return false;
    if (be && be->mcu_version && be->mcu_version(buf, len) && buf[0])
        return true;
#if MW_UART_COMM_ENABLE
    {
        const char *ver = get_mcu_version();
        if (ver && ver[0]) {
            strncpy(buf, ver, len - 1);
            buf[len - 1] = '\0';
            return buf[0] != '\0';
        }
    }
#endif
    return false;
}
