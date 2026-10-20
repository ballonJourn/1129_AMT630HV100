/**
*
* @file vehicle_param.c
*
* @brief This message displayed in Doxygen Files index
*
* @ingroup PackageName
* (note: this needs exactly one @defgroup somewhere)
*
* @date	2025/09/05 10:14
* @author och
*
*/

#include <stddef.h>
#include <stdbool.h>
#include "log/hcn_log.h"
#include "vehicle_param/vehicle_param.h"

#define VEH_INVALID_DATA INT32_MIN

static int32_t veh_data[VEH_DATA_END] = {0};

static bool is_valid_id(veh_data_e id) {
    return (id < VEH_DATA_END);
}

int32_t vehicle_get_data(veh_data_e id) {
    if (is_valid_id(id)) {
        return veh_data[id];
    } else {
        hcn_log_error("Attempt to retrieve data for invalid ID: %u", id);
        return VEH_INVALID_DATA;
    }
}

/**
 * @brief  AC 工作模式判定(UI 显示用)
 *         由 RX AC_CurrentStatus/AC_WarmStatus(0x32B)四信号推导:
 *           除霜:DEMIST=1(优先级最高,安全相关)
 *           制热:WARM=1
 *           制冷:STATE=1 且 DEMIST/WARM=0
 *           通风:STATE/DEMIST/WARM=0 且 BLOWER_LEVEL>=1(此模式风速仅 1~3 级)
 *           关闭:四信号全 0
 *         注:CAN 断链超时后四信号被清 0(rx 侧 timeout_clear),自然判为关闭。
 * @return veh_ac_work_e
 */
veh_ac_work_e vehicle_get_ac_work_mode(void) {
    if (vehicle_get_data(VEH_AC_DEMIST) != 0) {
        return VEH_AC_WORK_DEFROST;
    }
    if (vehicle_get_data(VEH_AC_WARM) != 0) {
        return VEH_AC_WORK_HEATING;
    }
    if (vehicle_get_data(VEH_AC_STATE) != 0) {
        return VEH_AC_WORK_COOLING;
    }
    if (vehicle_get_data(VEH_AC_BLOWER_LEVEL) >= 1) {
        return VEH_AC_WORK_VENT;
    }
    return VEH_AC_WORK_OFF;
}

void vehicle_set_data(veh_data_e id, int32_t value) {
    if (!is_valid_id(id)) {
        hcn_log_error("Attempt to set data for invalid ID: %u", id);
        return;
    }

    if (veh_data[id] != value) {
        veh_data[id] = value;
    }
}
