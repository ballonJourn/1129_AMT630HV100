#include "vehicle_param.h"
#include <stddef.h>
#include <stdbool.h>
#include <string.h>
#include "rtthread.h"
#include "app_log.h"
#include "set_param.h"      /* REF_MILE_PACK_NUM / REF_MILE_ARR_NUM */
#include "vehicle_param.h"

#define VEH_INVALID_DATA INT32_MIN

static int32_t veh_data[VEH_DATA_END] = {0};

/* 续航参考里程数组的运行时快照 (由 ref_mileage_calc 经 UI proxy 发布) */
static uint8_t ref_mile_arr_rt[REF_MILE_PACK_NUM][REF_MILE_ARR_NUM] = {0};

static bool is_valid_id(veh_data_e id) {
    return (id < VEH_DATA_END);
}

int32_t vehicle_get_data(veh_data_e id) {
    if (is_valid_id(id)) {
        return veh_data[id];
    } else {
        rt_log_info("Attempt to retrieve data for invalid ID: %u", id);
        return VEH_INVALID_DATA;
    }
}

void vehicle_set_data(veh_data_e id, int32_t value) {
    if (!is_valid_id(id)) {
        rt_log_info("Attempt to set data for invalid ID: %u", id);
        return;
    }

    if (veh_data[id] != value) {
        veh_data[id] = value;
    }
}

void vehicle_set_ref_mile_arr_rt(uint8_t pack, const uint8_t *arr) {
    if (pack < 1 || pack > REF_MILE_PACK_NUM || arr == NULL) {
        rt_log_info("Set runtime ref mile arr invalid pack: %u", pack);
        return;
    }

    /* 读写双方都在线程上下文, 临界区保证一次读到的是同一份数组 */
    rt_enter_critical();
    memcpy(ref_mile_arr_rt[pack - 1], arr, REF_MILE_ARR_NUM);
    rt_exit_critical();
}

bool vehicle_get_ref_mile_arr_rt(uint8_t pack, uint8_t *arr) {
    if (pack < 1 || pack > REF_MILE_PACK_NUM || arr == NULL) {
        return false;
    }

    rt_enter_critical();
    memcpy(arr, ref_mile_arr_rt[pack - 1], REF_MILE_ARR_NUM);
    rt_exit_critical();

    return true;
}
