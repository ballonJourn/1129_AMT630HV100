// src/model/dashboard_model.h
#ifndef DASHBOARD_MODEL_H
#define DASHBOARD_MODEL_H

#include "MVVM/core/emitter.h"
#include "proxy/vehicle_data.h"
#include <stdbool.h>
#include <stdint.h>

BEGIN_C_DECLS

typedef enum {
    DASHBOARD_GEAR_PARK = 0,
    DASHBOARD_GEAR_NEUTRAL,
    DASHBOARD_GEAR_DRIVE,
    DASHBOARD_GEAR_REVERSE,
    DASHBOARD_GEAR_INVALID,
} dashboard_gear_e;

// 数据领域枚举归属 model 层；VM 层通过 include model.h 即可拿到。
typedef enum {
    DASHBOARD_FIELD_SPEED = 0,
    DASHBOARD_FIELD_RPM,
    DASHBOARD_FIELD_GEAR,
    DASHBOARD_FIELD_POWER,
    DASHBOARD_FIELD_BATTERY,
    DASHBOARD_FIELD_RANGE,
    DASHBOARD_FIELD_SIGNALS,
    DASHBOARD_FIELD_MAX,
} dashboard_field_e;

typedef struct {
    int32_t          speed;
    int32_t          rpm;
    dashboard_gear_e gear;        // semantic, mapped from raw in model
    int32_t          power;
    int32_t          battery;     /* 电量百分比 0-100（VEH_TRAM_REMAIN_BATTARY）：顶栏 tb_pack_low */
    int32_t          range;       /* 续航里程 km 0-ELECTRI_MAX(255)（VEH_MILEAGE_ENDURANCE_A）：底栏 bb_batt_xx */
    int32_t          signals[SIG_SIGNAL_MAX];   /* 多态原始值：0/1/2、SOC 0-100、rank 0-5；
                                                   PC 仿真下为 VEH_INVALID_VALUE（消费方须视同 0 处理，） */
} dashboard_model_t;

/* MCU/BCU FailureRank 合成  "MCU_FailureRank或BCU_FailureRank"）：
 * 消费方：top_bar_view eval_sys_fault/eval_limp（已接入）、alarm_model active 接入） */
static inline int32_t dashboard_rank_combined(const dashboard_model_t* m) {
    int32_t mcu = m->signals[SIG_MCU_FailureRank];
    int32_t bcu = m->signals[SIG_BCU_FailureRank];
    if (mcu == VEH_INVALID_VALUE) mcu = 0;
    if (bcu == VEH_INVALID_VALUE) bcu = 0;
    return mcu > bcu ? mcu : bcu;
}

ret_t                  dashboard_model_init(void);
void                   dashboard_model_deinit(void);

void                   dashboard_model_poll_once(void);

mvvm_emitter_t*        dashboard_model_get_emitter(void);
const dashboard_model_t* dashboard_model_get_data(void);
ret_t                  dashboard_model_set(dashboard_field_e field,
                                           const void* value);

END_C_DECLS
#endif