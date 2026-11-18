/**
*
* @file vehicle_param.h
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
#ifndef __VEHICLE_PARAM_H__
#define __VEHICLE_PARAM_H__

#ifdef __cplusplus
extern "C" {
#endif

#include <stdio.h>
#include <stdint.h>
#include <stdbool.h>

///< 动力电池 SOC 无效标记: 0x31C 报文超时/帧内 invalid(0xFF) 时落地此值,
///< 区别于合法的 0%; 消费方(alarm_manage R4)以此屏蔽开机/断链误报
#define VEH_SOC_INVALID  0xFF

typedef enum {
    ///< Battery and Fuel Data
    VEH_VOLTAGE_BATTERY = 0x00,    ///< Battery voltage, precision 0.1
    VEH_FUEL_CONSUMPTION_A,        ///< Fuel consumption A, precision 0.1
    VEH_FUEL_CONSUMPTION_B,        ///< Fuel consumption B, precision 0.1
    VEH_FUEL_CONSUMPTION_INSTANT,  ///< Instant fuel consumption, precision 0.001

    ///< Speed Data
    VEH_SPEED_AVG_A,    ///< Average speed A (km/h), precision 0.1
    VEH_SPEED_AVG_B,    ///< Average speed B (km/h), precision 0.1
    VEH_SPEED_CURRENT,  ///< Current vehicle speed (km/h)
    VEH_SPEED_ENGINE,   ///< Engine speed （rpm）

    ///< Power
    VEH_TRAM_POWR,              ///< Tram powr, unit:KW
    VEH_TRAM_REMAIN_BATTARY,    ///< Tram remain,percentage(0-100)

    ///< Mileage Data
    VEH_MILEAGE_ENDURANCE_A,    ///< Endurance mileage A, uint:km
    VEH_MILEAGE_ENDURANCE_B,    ///< Endurance mileage B, uint:km
    VEG_AVG_FUEL_CONSUMPTION_A, ///< Average fuel consumption A, precision 0.1
    VEG_AVG_FUEL_CONSUMPTION_B, ///<Average fuel consumption B, precision 0.1
    VEH_MILEAGE_TOTAL,          ///< Total mileage (m),precision 1
    VEH_MILEAGE_SUB_A,          ///< Subtotal mileage A (km), precision 0.1
    VEH_MILEAGE_SUB_B,          ///< Subtotal mileage B (km), precision 0.1

    ///< Temperature Data
    VEH_TEMP_WATER,        ///< Water temperature (℃ ), precision 0.1
    VEH_TEMP_WATER_LEVEL,  ///< Coolant temperature level, 0-5 levels, 0:open circuit
    VEH_TEMP_ENGINE_TEMP,  ///< engine temp(℃),precision 0.1

    ///< Light and Indicator Status
    VEH_LIGHT_HIGH_BEAM,        ///< High beam, 0: off, 1: on
    VEH_LIGHT_LOW_BEAM,         ///< Low beam, 0: off, 1: on
    VEH_INDICATOR_TURN_LEFT,    ///< Left turn signal, 0: off, 1: on
    VEH_INDICATOR_TURN_RIGHT,   ///< Right turn signal, 0: off, 1: on
    VEH_LIGHT_LOCATION,         ///< Location LED status, 0: off, 1: on
    VEH_LIGHT_OIL_PRESSURE,     ///< Oil pressure lamp, 0: off, 1: on
    VEH_LIGHT_ENGINE_FAULT,     ///< Engine fault light, 0: off, 1: on
    VEH_LIGHT_TIRE,             ///< Tire alarm 0: off, 1: on
    VEH_LIGHT_AUTO_START_STOP,  ///< 0: off, 1: on
    VEH_LIGHT_ABS,              ///< 0: off, no show , 1: ABS on
    VEH_LIGHT_WIFI,             ///< 0: off, 1: on
    VEH_AUTO_HEADLIGH,          ///< 0：off, 1:on
    VEH_LIGHT_BRAKE,            ///< 0：off, 1:on
    VEH_LIGHT_READY,            ///< 0：off, 1:on
    VEH_LIGHT_GPS,             ///< 0：off, 1:on

    VEH_CAR_ACTIVE,         ///< car active status, 0: off, 1: on
    
    ///< Gear and Oil Data
    VEH_GEAR_POSITION,  ///< Gear position, 0x0:Reserved, 0x01:R, 0x2:N  0x3:D 0x4:P 0x7:Invalid 
    VEH_OIL_LEVEL,      ///< Oil level, scale value: 0-5
    VEH_OIL_RESISTANCE,  ///< Oil resistance 0x0:short circuit  0xFFF:open circuit;

    ///< Ignition and Side Stand Status
    VEH_IGNITION_SIGNAL,  ///< Ignition electric signal, 0: OFF, 1: ON
    VEH_IGNITION_STATUS,  ///< Ignition status, 0: OFF, 1: ON
    VEH_TILT_SWITCH,      ///< Veh tilt switch 0: OFF, 1: ON
    VEH_SIDE_STAND,       ///< Side stand status, 0: not deployed, 1: deployed

    ///< Maintenance Reminder
    VEH_MAINT_REMINDER,  ///< Maintenance reminder, 0: hidden, 1: required

    ///< WIFI
    VEH_CARLINK_CONNECTED,  ///< 0:disconnect  1:connect
    VEH_CARLINK_URL_STATUS,  ///< carlink url status 0: no url 1: has url
    VEH_CARLINK_CP_STATUS, ///< carplay status 0: no connect 1: connect 2:exit carplay page but connected
    VEH_CARLINK_CP_PHONE_DEV_STATUS, ///< carplay phone status 0: not open 1: open
    VEH_CARLINK_AA_STATUS, ///< AA status 0: no connect 1: connect

    ///< Bluetooth and Phone Status
    VEH_BT_DEV_STATE,  ///< Bluetooth device state, >=1: powered on and working
    VEH_BT_SWITCH_STATUS,     ///< Bluetooth switch status, 0: off, 1: on
    VEH_BT_CONNECTED_STATUS,  ///< Bluetooth connection status, 0: disconnected,
                              ///< 1: connected
    VEH_BT_CONECTED_REMOTE_DEV, ///< Bluetooth connection remote bt dev: 0: disconnected, 1: connected
    VEH_BT_PHONEBOOK_STATE,  ///< Phonebook state, 0: not downloaded, 1:
                             ///< downloading, 2: completed
    VEH_BT_PHONEBOOK_COUNT,  ///< Phonebook contact count
    VEH_BT_CALLLOG_STATE,  ///< Call log state, 0: not downloaded, 1: downloading,
                           ///< 2: completed
    VEH_BT_CALLLOG_COUNT,  ///< Call log count
    VEH_BT_CALL_STATE,     ///< Bluetooth call state, 0: unsupported, 1-6: various
                           ///< states
    VEH_BT_PHONE_SIGNAL,   ///< Phone signal level, 0-5
    VEH_BT_PHONE_BATTERY,  ///< Phone battery level, 0-5

    ///< Weather and Navigation
    VEH_QUETY_WEATHER_STATUS, ///< Query weather status 0: no 1: yes
    VEH_WEATHER_TYPE,  ///< Weather type, 0: none, 1-7: various weather types
    VEH_ENV_TEMP,   ///< Environmental temperature (℃)
    VEH_NAV_MODE,      ///< Navigation mode, 0: none, 1: basic, 2: full screen
    VEH_EASY_NAV_STATUS,    ///< Navigation status, 0: easy navi off, 1: easy navi on

    ///< Miscellaneous
    VEH_LICENSE_AUTH_STATUS,  ///< License authentication status, 0: not registered, 1:
                            ///< registered
    VEH_ACC_OFF_STATUS,  ///< ACC off status, 0: connected, 1: disconnected

    ///< Traction Control System (TCS)
    VEH_TCS_ENABLED,  ///< TCS allow status, 0: not allowed, 1: allowed
    VEH_TCS_MODE,     ///< TCS mode, 0:3 levels 0x01:2 levles 0x02：1 level 0x03：0FF
    VEH_TCS_SLASH_WARING, ///< TCS slash warning lamp 0x00:off 1:on
    VEH_TCS_WARNING,   ///< TCS warning lamp, 0: OFF, 1: ON
    VEH_TCS_SYS_STATE,  ///< TCS system state 0x0:init 0x01:Normal 0x02:Fault 0x03：Diagnostic

    ///< ABS
    VEH_ABS_MODE,       ///< 0:3 levels 0x01:2 levles 0x02：1 level 0x03：0FF
    VEH_ABS_ENALE,      ///< abs allow status, 0: not allowed, 1: allowed
    VEH_DRIVE_MODE,     ///< drive mode:0x0:normal 0x01:eco 0x02:sport

    ///< Launch Control
    VEH_LAUNCH_CONTROL_STATUS,  ///< Launch control status, 0: OFF, 1: ON
    VEH_LAUNCH_CONTROL_SWITCH,  ///< Launch control switch, 0: OFF, 1: ON

    ///< altitude and compass
    VEH_ALTITUDE_INFO,          ///< Altitude unit:m  precision 0.1
    VEH_COMPASS,                ///< 0:north 1:west 2:south 3：east
    VEH_COMPASS_COURSE,         ///< angle  precision 0.1

    ///< clean odo status
    VEH_CLEAR_ODO,             ///< clear odo status:0:no  1:yes
    VEH_TBOX_SET_MILE,         ///< Tbox set odo or trip: 0:No 1:yes

    ///< display info
    VEH_CUR_DISPALY_MODE,    ///< auto display mode  0：day 1:night

    ///< Cruise infp
    VEH_CRUISE_MAIN_SWITCH, ///< Cruise main switch 0: OFF, 1: ON
    VEH_CRUISE_STATUS,      ///< Cruise status 0: OFF, 1: ON
    VEH_CRUISE_CONTROL_SPEED, ///< Cruise control speed Km/h

    ///< enter ota page state
    VEH_ENTER_OTA_PAGE_STATE,  ///< 0:not enter  1:enter ota page  2:exit ota page
    VEH_OTA_START_STATUS,      ///< 0:not start  1:starting  2:Startup successful

    VEH_MILEAGE_CHANGE_MSG, ///< 0:not change, 1:tip a 2:trip b 3:odo

    ///<DVR
    VEH_DVR_LOAD,   ///< 0:not TFCard has been load 1:TFCard has been load
    VEH_DVR_RECORDING, ///< 0:DVR is not recording 1:DVR is recording
    VEH_DVR_MODE, ///< 0:USB has been closed 1:UVC Mode 2:MSDC Mode
    VEH_DRV_TIME, ///< 1: Record time 1 minute 2: Record time is 2 minutes 3: Record time is 3 minutes


    ///< mmWave Radar (BSD/CVW/RCW)
    VEH_RADAR_STATUS,           ///< 雷达状态 0:离线 1:在线
    VEH_RADAR_BSD_LEFT,         ///< BSD左侧预警 0:无 1:报警
    VEH_RADAR_BSD_RIGHT,        ///< BSD右侧预警 0:无 1:报警
    VEH_RADAR_CVW_LEFT,         ///< CVW左侧来车预警 0:无 1:报警
    VEH_RADAR_CVW_RIGHT,        ///< CVW右侧来车预警 0:无 1:报警
    VEH_RADAR_RCW,              ///< RCW后方碰撞预警 0:无 1:报警
    VEH_RADAR_LEFT_DISTANCE,    ///< 左侧最近预警目标距离 (m)
    VEH_RADAR_RIGHT_DISTANCE,   ///< 右侧最近预警目标距离 (m)
    VEH_RADAR_REAR_DISTANCE,    ///< 后侧预警目标距离 (m)
    VEH_RADAR_LEFT_SPEED,       ///< 左侧最近预警目标速度 (km/h)
    VEH_RADAR_RIGHT_SPEED,      ///< 右侧最近预警目标速度 (km/h)
    VEH_RADAR_REAR_SPEED,       ///< 后侧最近预警目标速度 (km/h)
    VEH_RADAR_CURRENT_SPEED,    ///< 雷达上报的当前车速 (km/h)
    VEH_RADAR_BSD_START_SPEED,  ///< BSD启动速度 (km/h)
    VEH_BT_NAME_READY,         ///< 蓝牙设备名称就绪 0:未就绪 1:已改名完成

    ///< CAN Matrix V1.7 新增信号(末尾追加,不改动既有索引)
    ///< MCU_PresentSpeed 0x108
    VEH_MCUPresentSpeedValid,  ///< 0:Valid 1:Invalid
    VEH_LIGHT_ECO,             ///< ECO 指示灯 0:off 1:on
    ///< MCU_StateIndication 0x0CB
    VEH_ACCEL_PEDAL,           ///< 加速踏板开度 % precision 0.392
    VEH_ACCEL_PEDAL_VALID,     ///< 加速踏板失效 0:Valid 1:Invalid
    VEH_VEH_SPEED_VALID,       ///< 车速有效标志 0:Valid 1:Invalid
    VEH_GEAR_SWITCH_STATUS,    ///< 档位开关状态 0:OFF 1:R 2:N 3:D 4:P
    VEH_VEHICLE_OPRATING_MODE, ///< 运行模式 0:Stop 1:Driving 2:OnBoardCharging
    VEH_EXHIBIT_MODE,          ///< 展车模式 0:Inactive 1:Active
    VEH_SHIFT_GEAR_WARNING,    ///< 换挡警告 0:Inactive 1:Active
    VEH_MANUAL_MOVE_CAR_MODE, ///< 手推车模式 0:Inactive 1:Active
    ///< MCU_Temperature 0x324
    VEH_MCU_FAILURE_RANK,      ///< MCU 故障等级 0:Normal 1-5
    VEH_MCU_HIGH_TEMP,         ///< 电机/ECU 高温指示 0:Normal 1:Failure
    ///< BCU_PowerIndicator 0x0A8
    VEH_BMU_TOTAL_ENERGY,      ///< 累计放电千瓦时 precision 0.001 kWH
    ///< BCU_ChargeControl 0x317
    VEH_CHARGE_STATE,          ///< 充电状态 0:Ready 1:Charging 2:Finish
    VEH_CHARGE_COMPLETED,      ///< 充电完成标志 0:Uncompleted 1:Completed
    VEH_CC_CONNECT_STATUS,     ///< CC 连接状态 0:Disconnect 1:Connect
    VEH_CHARGING_REMAIN_TIME,  ///< 充电剩余时间 min
    ///< BCU_StatusIndication 0x31C
    VEH_BMS_FAILURE,           ///< BMS 系统故障 0:Normal 1:Failure
    VEH_BMS_FAILURE_RANK,      ///< BMS 故障等级 0:Normal 1-5
    VEH_INSULATION_FAULT,      ///< 绝缘故障 0:Normal 1:L1 2:L2
    VEH_CHARGE_TEMP_LOW,       ///< 充电温度过低 0:Inactive 1:Active
    VEH_CHARGE_TEMP_HIGH,      ///< 充电温度过高 0:Inactive 1:Active
    VEH_HV_CIRCUIT_OPEN_WARN,  ///< 高压回路断开警告 0:NoWarning 1:Warning
    VEH_BCU_BMU_NOT_MATCH,     ///< BCU 与 BMU 不匹配 0:Inactive 1:Active
    VEH_REPLACE_HV_BATTERY,    ///< 更换高压电池状态 0:NoAction 1:Replacing
    VEH_BCU_TIPS,              ///< BCU 提示 0:Normal 1-5 各类故障
    ///< AC_CurrentStatus 0x32B
    VEH_AC_STATE,              ///< AC 状态 0:Off 1:On
    VEH_AC_PTC_RELAY,          ///< PTC 继电器 0:Open 1:Closed
    VEH_AC_DEFROST,            ///< 除霜 0:Off 1:On
    VEH_AC_DEMIST,             ///< 除雾 0:Off 1:On
    VEH_AC_INTAKE_AIR,         ///< 进气循环 0:Fresh 外循环 1:Recirc内循环
    VEH_AC_BLOWER_LEVEL,      ///< 鼓风机档位 0:Off 1-3
    VEH_AC_WARM,               ///< 暖风 0:Off 1:On
    VEH_BLW_PLAY_STATE,        ///< 空调风机播放状态 0:未运行 1:运行中

    ///< BCM_LightStatus 0x212
    VEH_ALARM_INDICATOR,       ///< 防盗指示灯 0:Disarm 1:Remind 2:Prearm 3:Armed 4:Alarm
    VEH_REAR_TRUNK_AJAR,       ///< 后备箱 0:Closed 1:Ajar
    VEH_POWER_MODE,            ///< 电源模式 0:OFF 1:ACC 2:ON
    VEH_POWER_MODE_VALID,      ///< 电源模式有效 0:NotAvailable 1:Invalid 2:Valid
    VEH_BATT_12V_LOW,          ///< 12V 电瓶低压故障 0:Normal 1:Failure
    VEH_SUN_SENSOR,            ///< 光照传感器 0:LampOff 1:LampOn 3:Invalid
    VEH_SCREEN_PRE_SLEEP,      ///< 下电屏幕预睡 0:Inactive 1:Active
    ///< BCM_SwitchStatus 0x331
    VEH_UID_CLOSER_TO_STORAGE, ///< 钥匙靠近存储提醒 0:NoWarning 1:Warning
    VEH_RELAY_WARNING,         ///< 电源继电器警告 0:NoWarning 1:Warning
    VEH_RKE_LOW_BATT_WARN,     ///< RKE 钥匙低电量 0:NoWarning 1:Warning
    VEH_KEY_IN_REMINDER,       ///< 钥匙在提醒 0:NoWarning 1:Warning
    VEH_DOOR_CLOSED_NO_KEY,    ///< 门关未发现钥匙 0:NoWarning 1:Warning
    VEH_BRAKE_NO_KEY,          ///< 刹车未发现钥匙 0:NoWarning 1:Warning
    VEH_DOOR_OPEN_LOCK,        ///< 门开锁指示 0:Inactive 1:Active
    VEH_SEATBELT,              ///< 安全带 0:Tied 1:NotTied
    VEH_VEHICLE_LOCK_STATE,    ///< 车辆锁状态 0:Unlock 1:Lock
    VEH_REAR_MECH_SWITCH,      ///< 后备箱机械开关 0:Inactive 1:Active
    VEH_BRAKE_PEDAL,           ///< 刹车踏板 0:Inactive 1:Active
    VEH_BRAKE_PEDAL_VALID,     ///< 刹车踏板失效 0:Valid 1:Invalid
    ///< BCM_NM 0x40C / DCM_NM 0x40F / OBC_NM 0x41A
    VEH_NM_BCM_SLEEP_CMD,      ///< BCM 睡眠指令 0:Inactive 1:Active
    VEH_NM_DCM_SLEEP_READY,    ///< DCM 睡眠条件就绪 0:Inactive 1:Active
    VEH_NM_OBC_SLEEP_READY,    ///< OBC 睡眠条件就绪 0:Inactive 1:Active
    ///< DCM_DoorStatus 0x333
    VEH_LEFT_DOOR_AJAR,        ///< 左门 0:Closed 1:Ajar
    VEH_RIGHT_DOOR_AJAR,       ///< 右门 0:Closed 1:Ajar
    ///< EPS_StreeingWheelAngle 0x34D
    VEH_EPS_FAULT,             ///< EPS 故障 0:Normal 1:Yellow 2:Red
    VEH_STEERING_WHEEL_ANGLE,  ///< 方向盘角度 deg,offset -740
    ///< EPB_SystemStatus 0x341
    VEH_EPB_PARK_LAMP,         ///< EPB 驻车灯 0:Off 1:On 2:Flash
    VEH_EPB_WARNING_LAMP,      ///< EPB 警告灯 0:Off 1:On 2:Flash
    VEH_EPB_SYSTEM_STATUS,     ///< EPB 系统状态 0:Released 1:Applied 2:Releasing 4:Applying
    VEH_EPB_EMERGENCY_PARK,    ///< EPB 紧急驻车 0:Inactive 1:Active
    VEH_EPB_LONG_PRESS_PARK,   ///< EPB 长按驻车指示 0:Inactive 1:Active
    VEH_EPB_DRIVING_PARK,      ///< EPB 行车驻车 0:Inactive 1:Active
    VEH_EPB_SHIFT_GEAR_WARN,   ///< EPB 换挡警告 0:Inactive 1:Active    
    VEH_DATA_END,
} veh_data_e;

/**
 * @brief AC 工作模式判定(由 0x32B RX 四信号推导,UI 显示用)
 *        判定优先级:除霜 > 制热 > 制冷 > 通风 > 关闭;
 *        CAN 断链超时清零后自然判为关闭。
 */
typedef enum {
    VEH_AC_WORK_OFF = 0,       ///< 关闭:STATE/DEMIST/WARM=0 且 BLOWER=0
    VEH_AC_WORK_COOLING,       ///< 制冷:STATE=1 且 DEMIST/WARM=0
    VEH_AC_WORK_HEATING,       ///< 制热:WARM=1
    VEH_AC_WORK_DEFROST,       ///< 除霜:DEMIST=1
    VEH_AC_WORK_DEMIST,        ///< 除雾:STATE=1 先占位，不参与工作模式判断
    VEH_AC_WORK_VENT,          ///< 通风:STATE/DEMIST/WARM=0 且 BLOWER>=1(风速仅 1~3 级)
} veh_ac_work_e;

void vehicle_set_data(veh_data_e id, int32_t value);
int32_t vehicle_get_data(veh_data_e id);
veh_ac_work_e vehicle_get_ac_work_mode(void);

#ifdef __cplusplus
}
#endif //__cplusplus

#endif // __VEHICLE_PARAM_H__
