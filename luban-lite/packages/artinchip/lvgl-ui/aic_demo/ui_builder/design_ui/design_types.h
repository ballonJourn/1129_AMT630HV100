#ifndef DESIGN_TYPES_H
#define DESIGN_TYPES_H

/* 旧界面（view/home_view）删除后，proxy 和逻辑层仍在用的公共类型与常量。
 * 原来分散在 definition.h / signal_view.h / mode_view.h，这里集中放。 */

#include <stdint.h>
#include <stdbool.h>
#include "lvgl.h"      /* 旧头文件会带进来的 LV_LOG_* 等，proxy / logic 在用 */

#define KM_CONVERT_MILE  (0.62137f)

/* 量程常量（原 definition.h） */
#define SPEED_MAX    (150)      /* 最大速度 */
#define RPM_MAX      (199)      /* 最大转速 */
#define POWER_MAX    (52500)    /* 最大功率 */
#define POWER_MIN    (25500)    /* 最小功率 */
#define ELECTRI_MAX  (100)      /* 最大续航里程 km */
#define ANGLE_MAX    (270)      /* 最大角度 */

typedef enum {
    KM_H     ,
    MPH      ,
    UNIT_MAX ,
} unit_e;

typedef enum {
    DRV_MODE_E   ,
    DRV_MODE_N   ,
    DRV_MODE_S   ,
    DRV_MODE_MAX ,
} drv_mode_e;

/* 挡位：数值与 CAN 信号 VEH_GEAR_POSITION 的原始编码一致 */
typedef enum {
    GEAR_P   = 0,   /* raw 0: 驻车 */
    GEAR_N   = 1,   /* raw 1: 驻车另一编码 */
    GEAR_D   = 2,   /* raw 2: 前进挡 */
    GEAR_R   = 3,   /* raw 3: 倒挡 */
    GEAR_MAX ,
} gear_e;

/* 仪表信号灯下标：vehicle_get_data_signal_lamp() 的参数 */
typedef enum {
    ICON_MW            ,
    ICON_TC            ,
    ICON_TW            ,
    ICON_HIGH_BEAM     ,
    ICON_LEFT          ,
    ICON_READY         ,
    ICON_RIGHT         ,
    ICON_NEAR_BEAM     ,
    ICON_ABS           ,
    ICON_ECU           ,
    ICON_TCS           ,
    ICON_BRAKE         ,
    ICON_CC_STATUS     ,
    ICON_VCU           ,
    ICON_BATTERY       ,
    ICON_CHARGE        ,

    ICON_SIGNAL_NUM_MAX ,
} signal_e;

/* vehicle_get_data_mode_index() 的取值：0 normal / 1 eco / 2 sport */
typedef enum {
    MODE_NORMAL = 0,
    MODE_ECO,
    MODE_SPORT,
    MODE_MAX
} mode_index_e;

#endif
