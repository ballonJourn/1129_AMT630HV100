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
    DASHBOARD_FIELD_SIGNALS,
    DASHBOARD_FIELD_MAX,
} dashboard_field_e;

typedef struct {
    int32_t          speed;
    int32_t          rpm;
    dashboard_gear_e gear;        // semantic, mapped from raw in model
    int32_t          power;
    int32_t          battery;
    bool_t           signals[VEH_SIGNAL_MAX];
} dashboard_model_t;

ret_t                  dashboard_model_init(void);
void                   dashboard_model_deinit(void);

void                   dashboard_model_poll_once(void);

mvvm_emitter_t*        dashboard_model_get_emitter(void);
const dashboard_model_t* dashboard_model_get_data(void);
ret_t                  dashboard_model_set(dashboard_field_e field,
                                           const void* value);

END_C_DECLS
#endif