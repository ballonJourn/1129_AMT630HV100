#ifndef VEHICLE_SIGNAL_H
#define VEHICLE_SIGNAL_H

#include <stdint.h>
#define ON_PC_CACLE   0

typedef enum signal{
    /* ---- 行1 从左到右 ---- */
    VEH_BATT_LOW       ,  /* 12V 电瓶低压（黄电池） */
    VEH_BT             ,  /* 蓝牙 */
    VEH_HIGH_BEAM      ,  /* 远光 */
    VEH_LOW_BEAM       ,  /* 近光（与远光同槽互斥显示） */
    VEH_AUTO_BEAM      ,  /* 自动大灯（A 灯） */
    VEH_BRAKE          ,  /* 制动灯（绿 DD） */
    VEH_LEFT           ,  /* 左转向灯（绿 ←） */
    VEH_READY          ,  /* READY */
    VEH_RIGHT          ,  /* 右转向灯（绿 →） */
    VEH_CHARGE         ,  /* 充电枪连接 */
    VEH_HV_FAULT       ,  /* 动力电池故障（电池堆叠!） */
    VEH_BRAKE_FAULT    ,  /* 制动故障（(!)） */
    VEH_EPB_WARNING    ,  /* EPB 警告（黄P） */
    VEH_EPB_APPLIED    ,  /* 驻车已施加（红P） */
    VEH_VEHICLE_FAULT  ,  /* 整车故障（红车!） */
    VEH_ABS            ,  /* ABS */
    /* ---- 行2 从左到右 ---- */
    VEH_EPS            ,  /* EPS 故障（行2 EPS 文字，0正常/1黄/2红） */
    VEH_BELT           ,  /* 安全带未系（行2） */
    VEH_BATT_FAULT     ,  /* 充电系统故障（行2 红电池+/-） */

    VEH_SIGNAL_MAX     ,
}veh_signal_e;

/* 显示模式码：旧 view/set_view/display.h 该枚举属于数据域，
 * 迁到本数据层头（producer vehicle_data.c / consumer hcn_global.c、settings_vm.c
 * 均已包含本头）。取值与旧 display_option_e 一致（0/1/2） */
typedef enum {
    DISPLAY_AUTO_OPTION   ,
    DISPLAY_DAY_OPTION    ,
    DISPLAY_NIGHT_OPTION  ,
    DISPLAY_OPTION_MAX    ,
}display_option_e ;


int32_t vehicle_get_data_signal_lamp(veh_signal_e lamp);

int32_t vehicle_get_data_speed();

int32_t vehicle_get_data_rpm();

int32_t vehicle_get_data_gear();

int32_t vehicle_get_data_power();

int32_t vehicle_get_data_drv_mode() ;

int32_t vehicle_get_data_remain_battary();

int32_t vehicle_get_data_current_display() ;

int32_t vehicle_get_ota_state() ;

const char* veicle_get_data_version();

const char* veicle_get_data_mcu_ver();

void vehicle_set_ota_page_state(int32_t state);

#endif