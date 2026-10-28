#ifndef VEHICLE_SIGNAL_H
#define VEHICLE_SIGNAL_H

#include <stdint.h>

#ifndef ON_PC_CACLE
#define ON_PC_CACLE   1 //
#endif

/* 
 * 消费方（eval/active 函数）需识别它做"视同 0"处理 */
#define VEH_INVALID_VALUE INT32_MIN
typedef enum {
    SIG_MCU_ReadyLight,                     /*Ready状态 */
    SIG_BCM_12V_LowBattery,                 /*蓄电池故障 */
    SIG_BCU_CC_Connect,                     /*充电连接 */
    SIG_BCU_StateofCharge,                  /*充电提醒（SOC 0-100） */
    SIG_BCU_HighVoltageCircuitOpenWarning,  /*高压系统断开 */
    SIG_MCU_Motor_ECU_HighTem,              /*电机过热 */
    SIG_MCU_FailureRank,                    /*系统故障（等级1-5） */
    SIG_BCU_FailureRank,                    /*合成源：BCU 故障等级 */
    SIG_MCU_FailureRank_Limp,               /*降功率运行（同源 rank，阈值 2/3/4） */
    SIG_EPB_WarningLamp,                    /*EPB系统故障 0正常/1故障/2故障且严重 */
    SIG_EPS_Fault,                          /*EPS系统故障 0/1黄/2红 */
    SIG_BCM_RelayWarning,                   /*电源继电器故障（蜂鸣器期外，无灯） */
    SIG_BCM_SunSensor,                      /*阳光传感器故障（=3 故障） */
    SIG_Brake_FluidLow,                     /*制动液位低（硬线，0xFF 未接） */
    SIG_BCU_CurrentCharge,                  /*充电状态（本期占位） */
    SIG_BCM_SeatbeltBuckle,                 /*安全带未系 */
    SIG_BCM_TurnIndicatorLeft,              /*左转向灯 */
    SIG_BCM_TurnIndicatorRight,             /*右转向灯 */
    SIG_BCM_PositionLight,                  /*位置灯 */
    SIG_BCM_HighBeam,                       /*远光灯 */
    SIG_EPB_ParkLamp,                       /*驻车制动 0/1/2(闪) */
    SIG_DCM_LeftDoorAjar,                   /*左门开启 */
    SIG_DCM_RightDoorAjar,                  /*右门开启 */
    SIG_BCM_RearTrunkAjar,                  /*后背门开启 */
    SIG_BCM_Warning_RKE_LOW_BATT,           /*钥匙低电量 */
    SIG_BCM_Indication_UID_CloserToStorage, /*启用IMMO备用通讯 */
    SIG_BCM_WarningBrakeNoKeyFound,         /*踩下制动踏板后未找到钥匙 */
    SIG_BCM_Warning_keyInReminder,          /*锁车时车内有钥匙报警 */
    SIG_BCM_DoorOpenLock,                   /*及时落锁提示 */
    SIG_BCM_WarningDoorClosedNokeyFound,    /*钥匙已不在车内 */
    SIG_MCU_ShiftGearWarning,               /*档位误操作提示（蜂鸣器期外） */
    SIG_EPB_ShiftGearWarning,               /*P档误操作提示（蜂鸣器期外） */
    SIG_EPB_LongPressToPark,                /*驻车请长按P档 */
    SIG_EPB_DrivingParkBrake,               /*驻车制动已启动 */
    /* ---- 保留项（既有 UI 灯） ---- */
    SIG_BT_Connected,                       /* 蓝牙连接 */
    SIG_BCM_LowBeam,                        /* 近光（与远光同槽互斥显示） */
    SIG_BCM_AutoHeadlight,                  /* 自动大灯（A 灯） */
    SIG_BCM_BrakeLight,                     /* 制动灯（tb_hazard 让位位置灯后无灯预留） */
    SIG_ABS_Lamp,                           /* ABS */
    SIG_SIGNAL_MAX,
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

/* 续航里程 km（VEH_MILEAGE_ENDURANCE_A，0-ELECTRI_MAX(255)，越界钳到 ELECTRI_MAX） */
int32_t vehicle_get_data_endurance();

int32_t vehicle_get_data_current_display() ;

int32_t vehicle_get_ota_state() ;

const char* veicle_get_data_sn();  //暂时用蓝牙mac地址代替，后续可改为硬件版本号
const char* veicle_get_data_version();
const char* veicle_get_data_mcu_ver();


void vehicle_set_ota_page_state(int32_t state);

/* ===== 空调状态（掉电记忆 usr_param，对应 CAN 0x348 请求；PC 桩返回默认值） ===== */
uint8_t vehicle_get_param_ac_mode(void);       /* 0:关闭 1:制冷 2:制热 3:除霜 4:除雾 5:通风 */
uint8_t vehicle_get_param_blower_level(void);  /* 风机等级 0:Off 1~3:Level1~3 */
uint8_t vehicle_get_param_intake_air(void);    /* 进气循环 0:Fresh外循环 1:Recirc内循环 */

/* ===== PC 模拟注入（仅 ON_PC_CACLE 有定义，板端勿调用） ===== */
void vehicle_sim_set_speed(int32_t v);   /* 车速 km/h */
void vehicle_sim_set_gear(int32_t raw);  /* 档位协议值 0x01=R 0x02=N 0x03=D 0x04=P */

#endif