/**
*
* @file hcn_can_rx.c
*
* @brief CAN 接收模块 - 对应 CAN 矩阵 V1.7 Rx signals (Motorola LSB)
*
* @ingroup PackageName
*
* @date	2026/08/21
* @author och
*
*/

#include <stdio.h>
#include <stddef.h>
#include <string.h>
#include <stdbool.h>
#include "FreeRTOS.h"
#include "task.h"
#include "board.h"
#include "chip.h"
#include "can.h"
#include "log/hcn_log.h"
#include "utils/hcn_utils.h"
#include "hal_gpio/hal_gpio.h"
#include "can_module/hcn_can_rx.h"
#include "can_module/hcn_can_sig.h"
#include "can_module/hcn_can_tx.h"
#include "uds_module/hcn_uds.h"
#include "vehicle_param/vehicle_param.h"
#include "storage_param2/hcn_mile_param.h"
#include "dashboard_state/hcn_dev_state.h"

//#define CAN_RX_DEBUG
#define CAN_RX_TIMEOUT_INTERVAL    (1000)   ///< 普通报文超时阈值 ms
#define CAN_RX_TIMEOUT_SLOW        (3000)   ///< 慢周期(1000ms)报文超时阈值 ms

///< 信号位序提取/填充见 hcn_can_sig.h(兼容 Intel/Motorola LSB/Motorola MSB)
///< 本矩阵默认使用 Motorola LSB(can_sig_get 即该约定的便捷包装)

///< 物理量转换并落地:无效值→0,否则 raw*res+offset 并钳位 [min,max]
static void can_store_phys(veh_data_e id, uint32_t raw, uint16_t bit_len,
                           uint32_t invalid, float res, float offset,
                           int32_t min, int32_t max) {
    uint32_t mask = (bit_len >= 32) ? 0xFFFFFFFFu : ((1u << bit_len) - 1u);
    uint32_t inv = invalid & mask;
    if (inv != 0 && raw == inv) {
        vehicle_set_data(id, 0);
        return;
    }
    float phys = (float)raw * res + offset;
    /* 四舍五入(>=0.5 进位): 浮点分辨率误差(如 raw4093*res=99.991989)不再被
     * 截断成 99; 截断会让所有信号系统性偏小 0.5 */
    int32_t v = (int32_t)(phys + ((phys >= 0.0f) ? 0.5f : -0.5f));
    if (v < min) v = min;
    if (v > max) v = max;
    vehicle_set_data(id, v);
}

#define CRC8_MAGIC_NUM (0x1D)

static uint8_t can_j1850_crc8(const uint8_t* data, uint8_t length) {
    uint8_t crc = 0xFF;
    for (uint8_t i = 0; i < length; i++) {
        crc ^= data[i];
        for (uint8_t j = 0; j < 8; j++) {
            if (crc & 0x80) {
                crc = (crc << 1) ^ CRC8_MAGIC_NUM;
            } else {
                crc <<= 1;
            }
        }
        crc &= 0xFF;
    }
    crc ^= 0xFF;
    return crc;
}

///< 离散量直接落地(无缩放/偏移)
static void can_store_raw(veh_data_e id, uint32_t raw) {
    vehicle_set_data(id, (int32_t)raw);
}

static bool is_can_com = false;
static can_rx_timeout rx_timeout;

static void rx_timeout_clear_108(void) {
    if (xTaskGetTickCount() - rx_timeout.rx_108 > CAN_RX_TIMEOUT_INTERVAL) {
        vehicle_set_data(VEH_SPEED_ENGINE, 0);
        vehicle_set_data(VEH_SPEED_CURRENT, 0);
        vehicle_set_data(VEH_MCUPresentSpeedValid, 1);
        vehicle_set_data(VEH_LIGHT_ECO, 0);
    }
}

static void rx_timeout_clear_0cb(void) {
    if (xTaskGetTickCount() - rx_timeout.rx_0cb > CAN_RX_TIMEOUT_INTERVAL) {
        vehicle_set_data(VEH_ACCEL_PEDAL, 0);
        vehicle_set_data(VEH_GEAR_POSITION, 0);
        vehicle_set_data(VEH_GEAR_SWITCH_STATUS, 0);
        vehicle_set_data(VEH_LIGHT_READY, 0);
        vehicle_set_data(VEH_TRAM_POWR, 0);
        vehicle_set_data(VEH_VEHICLE_OPRATING_MODE, 0);
        vehicle_set_data(VEH_EXHIBIT_MODE, 0);
        vehicle_set_data(VEH_SHIFT_GEAR_WARNING, 0);
        vehicle_set_data(VEH_MANUAL_MOVE_CAR_MODE, 0);
        vehicle_set_data(VEH_VEH_SPEED_VALID, 1);
    }
}

static void rx_timeout_clear_324(void) {
    if (xTaskGetTickCount() - rx_timeout.rx_324 > CAN_RX_TIMEOUT_INTERVAL) {
        vehicle_set_data(VEH_LIGHT_ENGINE_FAULT, 0);
        vehicle_set_data(VEH_MCU_FAILURE_RANK, 0);
        vehicle_set_data(VEH_MCU_HIGH_TEMP, 0);
    }
}

static void rx_timeout_clear_0a8(void) {
    if (xTaskGetTickCount() - rx_timeout.rx_0a8 > CAN_RX_TIMEOUT_INTERVAL) {
        vehicle_set_data(VEH_BMU_TOTAL_ENERGY, 0);
    }
}

static void rx_timeout_clear_317(void) {
    if (xTaskGetTickCount() - rx_timeout.rx_317 > CAN_RX_TIMEOUT_INTERVAL) {
        vehicle_set_data(VEH_CHARGE_STATE, 0);
        vehicle_set_data(VEH_CHARGE_COMPLETED, 0);
        vehicle_set_data(VEH_CC_CONNECT_STATUS, 0);
        vehicle_set_data(VEH_CHARGING_REMAIN_TIME, 0);
    }
}

static void rx_timeout_clear_31c(void) {
    if (xTaskGetTickCount() - rx_timeout.rx_31c > CAN_RX_TIMEOUT_INTERVAL) {
        vehicle_set_data(VEH_TRAM_REMAIN_BATTARY, 0); /* 无效标记,非合法0% */
        vehicle_set_data(VEH_BMS_FAILURE, 0);
        vehicle_set_data(VEH_BMS_FAILURE_RANK, 0);
        vehicle_set_data(VEH_INSULATION_FAULT, 0);
        vehicle_set_data(VEH_CHARGE_TEMP_LOW, 0);
        vehicle_set_data(VEH_CHARGE_TEMP_HIGH, 0);
        vehicle_set_data(VEH_HV_CIRCUIT_OPEN_WARN, 0);
        vehicle_set_data(VEH_BCU_BMU_NOT_MATCH, 0);
        vehicle_set_data(VEH_REPLACE_HV_BATTERY, 0);
        vehicle_set_data(VEH_BCU_TIPS, 0);
    }
}

static void rx_timeout_clear_328(void) {
    if (xTaskGetTickCount() - rx_timeout.rx_328 > CAN_RX_TIMEOUT_INTERVAL) {
        vehicle_set_data(VEH_MILEAGE_ENDURANCE_A, 0);
    }
}

static void rx_timeout_clear_32b(void) {
    if (xTaskGetTickCount() - rx_timeout.rx_32b > CAN_RX_TIMEOUT_INTERVAL) {
        vehicle_set_data(VEH_AC_STATE, 0);
        vehicle_set_data(VEH_AC_PTC_RELAY, 0);
        vehicle_set_data(VEH_AC_DEFROST, 0);
        vehicle_set_data(VEH_AC_DEMIST, 0);
        vehicle_set_data(VEH_AC_INTAKE_AIR, 0);
        vehicle_set_data(VEH_AC_BLOWER_LEVEL, 0);
        vehicle_set_data(VEH_AC_WARM, 0);
    }
}

static void rx_timeout_clear_212(void) {
    if (xTaskGetTickCount() - rx_timeout.rx_212 > CAN_RX_TIMEOUT_INTERVAL) {
        vehicle_set_data(VEH_INDICATOR_TURN_LEFT, 0);
        vehicle_set_data(VEH_INDICATOR_TURN_RIGHT, 0);
        vehicle_set_data(VEH_LIGHT_HIGH_BEAM, 0);
        vehicle_set_data(VEH_LIGHT_LOW_BEAM, 0);
        vehicle_set_data(VEH_LIGHT_LOCATION, 0);
        vehicle_set_data(VEH_ALARM_INDICATOR, 0);
        vehicle_set_data(VEH_REAR_TRUNK_AJAR, 0);
        vehicle_set_data(VEH_POWER_MODE, 0);
        vehicle_set_data(VEH_POWER_MODE_VALID, 0);
        vehicle_set_data(VEH_BATT_12V_LOW, 1);
        vehicle_set_data(VEH_SUN_SENSOR, 0);
        vehicle_set_data(VEH_SCREEN_PRE_SLEEP, 0);
    }
}

static void rx_timeout_clear_331(void) {
    if (xTaskGetTickCount() - rx_timeout.rx_331 > CAN_RX_TIMEOUT_INTERVAL) {
        vehicle_set_data(VEH_UID_CLOSER_TO_STORAGE, 0);
        vehicle_set_data(VEH_RELAY_WARNING, 0);
        vehicle_set_data(VEH_RKE_LOW_BATT_WARN, 0);
        vehicle_set_data(VEH_KEY_IN_REMINDER, 0);
        vehicle_set_data(VEH_DOOR_CLOSED_NO_KEY, 0);
        vehicle_set_data(VEH_BRAKE_NO_KEY, 0);
        vehicle_set_data(VEH_DOOR_OPEN_LOCK, 0);
        vehicle_set_data(VEH_SEATBELT, 0);
        vehicle_set_data(VEH_VEHICLE_LOCK_STATE, 0);
        vehicle_set_data(VEH_REAR_MECH_SWITCH, 0);
        vehicle_set_data(VEH_BRAKE_PEDAL, 0);
        vehicle_set_data(VEH_BRAKE_PEDAL_VALID, 1);
    }
}

static void rx_timeout_clear_505(void) {
    ///< 里程备份帧为 1000ms 慢周期,用 3000ms 阈值
    if (xTaskGetTickCount() - rx_timeout.rx_505 > CAN_RX_TIMEOUT_SLOW) {
        /* 里程不主动清零,保留上次值 */
    }
}

static void rx_timeout_clear_40c(void) {
    if (xTaskGetTickCount() - rx_timeout.rx_40c > CAN_RX_TIMEOUT_INTERVAL) {
        vehicle_set_data(VEH_NM_BCM_SLEEP_CMD, 0);
    }
}

static void rx_timeout_clear_333(void) {
    if (xTaskGetTickCount() - rx_timeout.rx_333 > CAN_RX_TIMEOUT_INTERVAL) {
        vehicle_set_data(VEH_LEFT_DOOR_AJAR, 0);
        vehicle_set_data(VEH_RIGHT_DOOR_AJAR, 0);
    }
}

static void rx_timeout_clear_40f(void) {
    if (xTaskGetTickCount() - rx_timeout.rx_40f > CAN_RX_TIMEOUT_INTERVAL) {
        vehicle_set_data(VEH_NM_DCM_SLEEP_READY, 0);
    }
}

static void rx_timeout_clear_34d(void) {
    if (xTaskGetTickCount() - rx_timeout.rx_34d > CAN_RX_TIMEOUT_INTERVAL) {
        vehicle_set_data(VEH_EPS_FAULT, 0);
        vehicle_set_data(VEH_STEERING_WHEEL_ANGLE, 0);
    }
}

static void rx_timeout_clear_341(void) {
    if (xTaskGetTickCount() - rx_timeout.rx_341 > CAN_RX_TIMEOUT_INTERVAL) {
        vehicle_set_data(VEH_EPB_PARK_LAMP, 0);
        vehicle_set_data(VEH_EPB_WARNING_LAMP, 0);
        vehicle_set_data(VEH_EPB_SYSTEM_STATUS, 0);
        vehicle_set_data(VEH_EPB_EMERGENCY_PARK, 0);
        vehicle_set_data(VEH_EPB_LONG_PRESS_PARK, 0);
        vehicle_set_data(VEH_EPB_DRIVING_PARK, 0);
        vehicle_set_data(VEH_EPB_SHIFT_GEAR_WARN, 0);
    }
}

static void rx_timeout_clear_41a(void) {
    if (xTaskGetTickCount() - rx_timeout.rx_41a > CAN_RX_TIMEOUT_INTERVAL) {
        vehicle_set_data(VEH_NM_OBC_SLEEP_READY, 0);
    }
}

static void timeout_clear_can_data(void) {
    rx_timeout_clear_108();
    rx_timeout_clear_0cb();
    rx_timeout_clear_324();
    rx_timeout_clear_0a8();
    rx_timeout_clear_317();
    rx_timeout_clear_31c();
    rx_timeout_clear_328();
    rx_timeout_clear_32b();
    rx_timeout_clear_212();
    rx_timeout_clear_331();
    rx_timeout_clear_505();
    rx_timeout_clear_40c();
    rx_timeout_clear_333();
    rx_timeout_clear_40f();
    rx_timeout_clear_34d();
    rx_timeout_clear_341();
    rx_timeout_clear_41a();
}

/* ============================ 报文解析 ============================ */

///< 0x108 MCU_PresentSpeed (Cycle 20ms) 含 XOR 校验和 + AliveCounter
static int parse_can_msg_108(const uint8_t *buf, uint8_t size) {
    if (get_check_self_state() < CHECK_SELF_STATE_START) {
        return 0;
    }
    if ((buf == NULL) || (size < 8)) {
        hcn_log_error("can_108 dlc[%d] or msg buff err!\r\n", size);
        return -1;
    }

    ///< CheckSum = Byte0^Byte1^...^Byte6,存于 Byte7
    uint8_t crc = 0;
    uint8_t i;
    for (i = 0; i < 7; i++) {
        crc ^= buf[i];
    }
    if (crc != buf[7]) {
        hcn_log_error("can_108 checksum err:0x%x!=0x%x\r\n", crc, buf[7]);
        return -1;
    }

    rx_timeout.rx_108 = xTaskGetTickCount();

    uint32_t raw;
    ///< MCU_MotorPresentSpeed: byte3 bit24, 16bit, res 0.25, rpm, invalid 0xFFFF
    raw = can_sig_get(buf, 24, 16);
    can_store_phys(VEH_SPEED_ENGINE, raw, 16, 0xFFFF, 0.25f, 0.0f, 0, 16383);
    ///< MCU_MotorPresentSpeedValid: byte4 bit37, 1bit (0:Valid 1:Invalid)
    can_store_raw(VEH_MCUPresentSpeedValid, can_sig_get(buf, 37, 1));
    ///< MCU_ECOLightStatus: byte4 bit38, 1bit
    can_store_raw(VEH_LIGHT_ECO, can_sig_get(buf, 38, 1));
    ///< MCU_VehicleSpeed: byte5 bit40, 12bit, res 0.02443, invalid 0xFFFF
    raw = can_sig_get(buf, 40, 12);
    can_store_phys(VEH_SPEED_CURRENT, raw, 12, 0xFFFF, 0.02443f, 0.0f, 0, 100);
    return 0;
}

///< 0x0CB MCU_StateIndication (Cycle 20ms)
static int parse_can_msg_0cb(const uint8_t *buf, uint8_t size) {
    if (get_check_self_state() < CHECK_SELF_STATE_START) {
        return 0;
    }
    if ((buf == NULL) || (size < 8)) {
        hcn_log_error("can_0cb dlc[%d] or msg buff err!\r\n", size);
        return -1;
    }
    rx_timeout.rx_0cb = xTaskGetTickCount();

    uint32_t raw;
    ///< MCU_AccelPedalPosition: byte2 bit16, 8bit, res 0.392, %, invalid 0xFF
    raw = can_sig_get(buf, 16, 8);
    can_store_phys(VEH_ACCEL_PEDAL, raw, 8, 0xFF, 0.392f, 0.0f, 0, 99);
    ///< MCU_AccelPedalPositionValid: byte3 bit24, 1bit
    can_store_raw(VEH_ACCEL_PEDAL_VALID, can_sig_get(buf, 24, 1));
    ///< MCU_ActualGearShiftPosition: byte3 bit25, 3bit (1:R 2:N 3:D 4:P)
    can_store_raw(VEH_GEAR_POSITION, can_sig_get(buf, 25, 3));
    ///< MCU_VehicleSpeedValid: byte3 bit28, 1bit
    can_store_raw(VEH_VEH_SPEED_VALID, can_sig_get(buf, 28, 1));
    ///< MCU_GearShiftSwitchStatus: byte3 bit29, 3bit
    can_store_raw(VEH_GEAR_SWITCH_STATUS, can_sig_get(buf, 29, 3));
    ///< MCU_ReadyLightStatus: byte4 bit32, 1bit
    can_store_raw(VEH_LIGHT_READY, can_sig_get(buf, 32, 1));
    ///< MCU_VehicleOpratingMode: byte4 bit33, 2bit
    can_store_raw(VEH_VEHICLE_OPRATING_MODE, can_sig_get(buf, 33, 2));
    ///< MCU_ExhibitModeStatus: byte4 bit36, 1bit
    can_store_raw(VEH_EXHIBIT_MODE, can_sig_get(buf, 36, 1));
    ///< MCU_ShiftGearWarningIndication: byte4 bit39, 1bit
    can_store_raw(VEH_SHIFT_GEAR_WARNING, can_sig_get(buf, 39, 1));
    ///< MCU_ManualMoveCarModeStatus: byte5 bit41, 1bit
    can_store_raw(VEH_MANUAL_MOVE_CAR_MODE, can_sig_get(buf, 41, 1));
    ///< MCU_CurrentActualPower: byte7 bit56, 16bit, res 0.02, offset -665, kW, invalid 0xFFFF
    raw = can_sig_get(buf, 56, 16);
    can_store_phys(VEH_TRAM_POWR, raw, 16, 0xFFFF, 0.02f, -665.0f, -665, 645);
    return 0;
}

///< 0x324 MCU_Temperature (Cycle 100ms)
static int parse_can_msg_324(const uint8_t *buf, uint8_t size) {
    if (get_check_self_state() < CHECK_SELF_STATE_START) {
        return 0;
    }
    if ((buf == NULL) || (size < 8)) {
        hcn_log_error("can_324 dlc[%d] or msg buff err!\r\n", size);
        return -1;
    }
    rx_timeout.rx_324 = xTaskGetTickCount();

    ///< MCU_SystemError: byte2 bit16, 1bit -> 发动机故障灯
    can_store_raw(VEH_LIGHT_ENGINE_FAULT, can_sig_get(buf, 16, 1));
    ///< MCU_FailureRank: byte2 bit17, 3bit
    can_store_raw(VEH_MCU_FAILURE_RANK, can_sig_get(buf, 17, 3));
    ///< MCU_Motor_ECU_HighTemIndication: byte2 bit20, 1bit
    can_store_raw(VEH_MCU_HIGH_TEMP, can_sig_get(buf, 20, 1));
    return 0;
}

///< 0x0A8 BCU_PowerIndicator (Cycle 20ms)
static int parse_can_msg_0a8(const uint8_t *buf, uint8_t size) {
    if (get_check_self_state() < CHECK_SELF_STATE_START) {
        return 0;
    }
    if ((buf == NULL) || (size < 8)) {
        hcn_log_error("can_0a8 dlc[%d] or msg buff err!\r\n", size);
        return -1;
    }
    rx_timeout.rx_0a8 = xTaskGetTickCount();

    ///< BCU_BMU_Total_Energy: byte7 bit56, 32bit, res 0.001, kWH, invalid 0xFFFFFFFF
    uint32_t raw = can_sig_get(buf, 56, 32);
    can_store_phys(VEH_BMU_TOTAL_ENERGY, raw, 32, 0xFFFFFFFFu, 0.001f, 0.0f, 0, 4294967);
    return 0;
}

///< 0x317 BCU_ChargeControl (Cycle 100ms)
static int parse_can_msg_317(const uint8_t *buf, uint8_t size) {
    if (get_check_self_state() < CHECK_SELF_STATE_START) {
        return 0;
    }
    if ((buf == NULL) || (size < 8)) {
        hcn_log_error("can_317 dlc[%d] or msg buff err!\r\n", size);
        return -1;
    }
    rx_timeout.rx_317 = xTaskGetTickCount();

    ///< BCU_CurrentChargeState: byte1 bit9, 2bit
    can_store_raw(VEH_CHARGE_STATE, can_sig_get(buf, 9, 2));
    ///< BCU_ChargeCompletedFlag: byte1 bit11, 1bit
    can_store_raw(VEH_CHARGE_COMPLETED, can_sig_get(buf, 11, 1));
    ///< BCU_CC_ConnectStatus: byte1 bit14, 1bit
    can_store_raw(VEH_CC_CONNECT_STATUS, can_sig_get(buf, 14, 1));
    ///< BCU_ChargingRemainTime: byte6 bit48, 16bit, min, invalid 0xFFFF
    uint32_t raw = can_sig_get(buf, 48, 16);
    can_store_phys(VEH_CHARGING_REMAIN_TIME, raw, 16, 0xFFFF, 1.0f, 0.0f, 0, 65535);
    return 0;
}

///< 0x31C BCU_StatusIndication (Cycle 100ms)
static int parse_can_msg_31c(const uint8_t *buf, uint8_t size) {
    if (get_check_self_state() < CHECK_SELF_STATE_START) {
        return 0;
    }
    if ((buf == NULL) || (size < 8)) {
        hcn_log_error("can_31c dlc[%d] or msg buff err!\r\n", size);
        return -1;
    }
    rx_timeout.rx_31c = xTaskGetTickCount();

    uint32_t raw;
    ///< BCU_StateofCharge_SOC: byte4 bit32, 8bit, res 0.4, %, invalid 0xFF
    ///< 帧内 invalid 落地 VEH_SOC_INVALID(区别于合法 0%), 供报警层屏蔽误报
    raw = can_sig_get(buf, 32, 8);
    if (raw == 0xFF) {
        vehicle_set_data(VEH_TRAM_REMAIN_BATTARY, 0);
    } else {
        can_store_phys(VEH_TRAM_REMAIN_BATTARY, raw, 8, 0xFF, 0.4f, 0.0f, 0, 100);
    }
    ///< BCU_BMSFailureIndication: byte5 bit41, 1bit
    can_store_raw(VEH_BMS_FAILURE, can_sig_get(buf, 41, 1));
    ///< BCU_BMSFailureRank: byte5 bit42, 3bit
    can_store_raw(VEH_BMS_FAILURE_RANK, can_sig_get(buf, 42, 3));
    ///< BCU_LnsulationFaultIndication: byte6 bit48, 2bit
    can_store_raw(VEH_INSULATION_FAULT, can_sig_get(buf, 48, 2));
    ///< BCU_ChargeTemperatureLowIndicate: byte6 bit51, 1bit
    can_store_raw(VEH_CHARGE_TEMP_LOW, can_sig_get(buf, 51, 1));
    ///< BCU_ChargeTemperatureTooHighIndicate: byte6 bit52, 1bit
    can_store_raw(VEH_CHARGE_TEMP_HIGH, can_sig_get(buf, 52, 1));
    ///< BCU_HighVoltageCircuitOpenWarning: byte6 bit53, 1bit
    can_store_raw(VEH_HV_CIRCUIT_OPEN_WARN, can_sig_get(buf, 53, 1));
    ///< BCU_BCU_And_BMU_NotMatchIndicate: byte6 bit54, 1bit
    can_store_raw(VEH_BCU_BMU_NOT_MATCH, can_sig_get(buf, 54, 1));
    ///< BCU_ReplaceHighVoltageBatteryStatus: byte7 bit56, 2bit
    can_store_raw(VEH_REPLACE_HV_BATTERY, can_sig_get(buf, 56, 2));
    ///< BCU_HMITips: byte7 bit58, 3bit
    can_store_raw(VEH_BCU_TIPS, can_sig_get(buf, 58, 3));
    return 0;
}

///< 0x328 BCU_PowerCurrent (Cycle 100ms)
static int parse_can_msg_328(const uint8_t *buf, uint8_t size) {
    if (get_check_self_state() < CHECK_SELF_STATE_START) {
        return 0;
    }
    if ((buf == NULL) || (size < 8)) {
        hcn_log_error("can_328 dlc[%d] or msg buff err!\r\n", size);
        return -1;
    }
    rx_timeout.rx_328 = xTaskGetTickCount();

    ///< BCU_EnduranceMileageIndication: byte0 bit0, 8bit, km, invalid 0xFF
    uint32_t raw = can_sig_get(buf, 0, 8);
    can_store_phys(VEH_MILEAGE_ENDURANCE_A, raw, 8, 0xFF, 1.0f, 0.0f, 0, 255);
    return 0;
}

///< 0x32B AC_CurrentStatus (Cycle 100ms)
static int parse_can_msg_32b(const uint8_t *buf, uint8_t size) {
    if (get_check_self_state() < CHECK_SELF_STATE_START) {
        return 0;
    }
    if ((buf == NULL) || (size < 8)) {
        hcn_log_error("can_32b dlc[%d] or msg buff err!\r\n", size);
        return -1;
    }
    rx_timeout.rx_32b = xTaskGetTickCount();

    ///< AC_AcState: byte0 bit0, 1bit
    can_store_raw(VEH_AC_STATE, can_sig_get(buf, 0, 1));
    ///< AC_PtcRelayDriveState: byte0 bit1, 1bit
    can_store_raw(VEH_AC_PTC_RELAY, can_sig_get(buf, 1, 1));
    ///< AC_DefrostState: byte0 bit2, 2bit
    can_store_raw(VEH_AC_DEFROST, can_sig_get(buf, 2, 2));
    ///< AC_DemistState: byte0 bit4, 2bit
    can_store_raw(VEH_AC_DEMIST, can_sig_get(buf, 4, 2));
    ///< AC_IntakeAirState: byte0 bit6, 2bit
    can_store_raw(VEH_AC_INTAKE_AIR, can_sig_get(buf, 6, 2));
    ///< AC_BlowerLevelState: byte1 bit8, 3bit
    can_store_raw(VEH_AC_BLOWER_LEVEL, can_sig_get(buf, 8, 3));
    ///< AC_WarmStatus: byte1 bit12, 1bit
    can_store_raw(VEH_AC_WARM, can_sig_get(buf, 12, 1));
    return 0;
}

///< 0x212 BCM_LightStatus (Cycle 50ms)
static int parse_can_msg_212(const uint8_t *buf, uint8_t size) {
    if (get_check_self_state() < CHECK_SELF_STATE_START) {
        return 0;
    }
    if ((buf == NULL) || (size < 8)) {
        hcn_log_error("can_212 dlc[%d] or msg buff err!\r\n", size);
        return -1;
    }
    rx_timeout.rx_212 = xTaskGetTickCount();

    ///< BCM_TurnIndicatorLeft: byte0 bit0, 1bit
    can_store_raw(VEH_INDICATOR_TURN_LEFT, can_sig_get(buf, 0, 1));
    ///< BCM_TurnIndicatorRight: byte0 bit1, 1bit
    can_store_raw(VEH_INDICATOR_TURN_RIGHT, can_sig_get(buf, 1, 1));
    ///< BCM_HighBeamStatus: byte0 bit2, 1bit
    can_store_raw(VEH_LIGHT_HIGH_BEAM, can_sig_get(buf, 2, 1));
    ///< BCM_LowBeamStatus: byte0 bit3, 1bit
    can_store_raw(VEH_LIGHT_LOW_BEAM, can_sig_get(buf, 3, 1));
    ///< BCM_PositionLightStatus: byte0 bit4, 1bit
    can_store_raw(VEH_LIGHT_LOCATION, can_sig_get(buf, 4, 1));
    ///< BCM_AlarmIndicatorLightStatus: byte0 bit5, 3bit
    can_store_raw(VEH_ALARM_INDICATOR, can_sig_get(buf, 5, 3));
    ///< BCM_RearTrunkAjarStatus: byte1 bit8, 1bit
    can_store_raw(VEH_REAR_TRUNK_AJAR, can_sig_get(buf, 8, 1));
    ///< BCM_PowerMode: byte1 bit9, 3bit
    can_store_raw(VEH_POWER_MODE, can_sig_get(buf, 9, 3));
    ///< BCM_PowerModeValid: byte1 bit12, 2bit
    can_store_raw(VEH_POWER_MODE_VALID, can_sig_get(buf, 12, 2));
    ///< BCM_12V_LowBatteryFailure: byte2 bit16, 1bit
    can_store_raw(VEH_BATT_12V_LOW, can_sig_get(buf, 16, 1));
    ///< BCM_SunSensorStatus: byte2 bit17, 2bit
    can_store_raw(VEH_SUN_SENSOR, can_sig_get(buf, 17, 2));
    ///< BCM_PowerOffScreenPreSleepstatus: byte2 bit22, 1bit
    can_store_raw(VEH_SCREEN_PRE_SLEEP, can_sig_get(buf, 22, 1));
    return 0;
}

///< 0x331 BCM_SwitchStatus (Cycle 100ms)
static int parse_can_msg_331(const uint8_t *buf, uint8_t size) {
    if (get_check_self_state() < CHECK_SELF_STATE_START) {
        return 0;
    }
    if ((buf == NULL) || (size < 8)) {
        hcn_log_error("can_331 dlc[%d] or msg buff err!\r\n", size);
        return -1;
    }
    rx_timeout.rx_331 = xTaskGetTickCount();

    ///< BCM_Indication_UID_CloserToStorage: byte0 bit0, 1bit
    can_store_raw(VEH_UID_CLOSER_TO_STORAGE, can_sig_get(buf, 0, 1));
    ///< BCM_RelayWarning: byte0 bit1, 1bit
    can_store_raw(VEH_RELAY_WARNING, can_sig_get(buf, 1, 1));
    ///< BCM_Warning_RKE_LOW_BATT: byte0 bit3, 1bit
    can_store_raw(VEH_RKE_LOW_BATT_WARN, can_sig_get(buf, 3, 1));
    ///< BCM_Warning_keyInReminder: byte0 bit4, 1bit
    can_store_raw(VEH_KEY_IN_REMINDER, can_sig_get(buf, 4, 1));
    ///< BCM_WarningDoorClosedNokeyFound: byte0 bit5, 1bit
    can_store_raw(VEH_DOOR_CLOSED_NO_KEY, can_sig_get(buf, 5, 1));
    ///< BCM_WarningBrakeNoKeyFound: byte0 bit6, 1bit
    can_store_raw(VEH_BRAKE_NO_KEY, can_sig_get(buf, 6, 1));
    ///< BCM_DoorOpenLockIndication: byte0 bit7, 1bit
    can_store_raw(VEH_DOOR_OPEN_LOCK, can_sig_get(buf, 7, 1));
    ///< BCM_SeatbeltBuckleStatus: byte3 bit27, 1bit
    can_store_raw(VEH_SEATBELT, can_sig_get(buf, 27, 1));
    ///< BCM_VehicleLockState: byte3 bit28, 1bit
    can_store_raw(VEH_VEHICLE_LOCK_STATE, can_sig_get(buf, 28, 1));
    ///< BCM_RearMechanicalSwitchState: byte3 bit31, 1bit
    can_store_raw(VEH_REAR_MECH_SWITCH, can_sig_get(buf, 31, 1));
    ///< BCM_BrakePedalSwitchStatus: byte3 bit32, 1bit
    can_store_raw(VEH_BRAKE_PEDAL, can_sig_get(buf, 32, 1));
    ///< BCM_BrakePedalSwitchValid: byte3 bit33, 1bit
    can_store_raw(VEH_BRAKE_PEDAL_VALID, can_sig_get(buf, 33, 1));
    return 0;
}

///< 0x505 BCM_BackupTotalOdometer (Cycle 1000ms) - 里程备份,需自检成功
static int parse_can_msg_505(const uint8_t *buf, uint8_t size) {
    if (get_check_self_state() < CHECK_SELF_STATE_SUCCESS) {
        return 0;
    }
    if ((buf == NULL) || (size < 8)) {
        hcn_log_error("can_505 dlc[%d] or msg buff err!\r\n", size);
        return -1;
    }
    rx_timeout.rx_505 = xTaskGetTickCount();

    ///< BCM_BackupTotalOdometer: byte2 bit16, 24bit, km, invalid 0xFFFFFF
    uint32_t raw = can_sig_get(buf, 16, 24);
    uint32_t mask = (1u << 24) - 1u;
    if ((raw & mask) == (0xFFFFFFu & mask)) {
        return 0;  ///< 无效值,不更新
    }
    uint32_t odo = raw;
    uint32_t tmp = 0;
    if (!get_hcn_mile_param(HCN_MILE_PARAM_ODO, &tmp)) {
        hcn_log_error("Get HCN_MILE_PARAM_ODO error!\r\n");
        return -1;
    }
    if (odo != tmp) {
        set_hcn_mile_param(HCN_MILE_PARAM_ODO, &odo);
        vehicle_set_data(VEH_MILEAGE_CHANGE_MSG, 3);
    }
    return 0;
}

///< 0x40C BCM_NM (Cycle 100ms)
static int parse_can_msg_40c(const uint8_t *buf, uint8_t size) {
    if (get_check_self_state() < CHECK_SELF_STATE_START) {
        return 0;
    }
    if ((buf == NULL) || (size < 8)) {
        return -1;
    }
    rx_timeout.rx_40c = xTaskGetTickCount();
    ///< BCM_SleepCommand: byte0 bit0, 1bit
    can_store_raw(VEH_NM_BCM_SLEEP_CMD, can_sig_get(buf, 0, 1));
    return 0;
}

///< 0x333 DCM_DoorStatus (CE 100ms)
static int parse_can_msg_333(const uint8_t *buf, uint8_t size) {
    if (get_check_self_state() < CHECK_SELF_STATE_START) {
        return 0;
    }
    if ((buf == NULL) || (size < 8)) {
        hcn_log_error("can_333 dlc[%d] or msg buff err!\r\n", size);
        return -1;
    }
    rx_timeout.rx_333 = xTaskGetTickCount();
    ///< DCM_LeftDoorAjarStatus: byte0 bit0, 2bit
    can_store_raw(VEH_LEFT_DOOR_AJAR, can_sig_get(buf, 0, 2));
    ///< DCM_RightDoorAjarStatus: byte0 bit2, 2bit
    can_store_raw(VEH_RIGHT_DOOR_AJAR, can_sig_get(buf, 2, 2));
    return 0;
}

///< 0x40F DCM_NM (Cycle 100ms)
static int parse_can_msg_40f(const uint8_t *buf, uint8_t size) {
    if (get_check_self_state() < CHECK_SELF_STATE_START) {
        return 0;
    }
    if ((buf == NULL) || (size < 8)) {
        return -1;
    }
    rx_timeout.rx_40f = xTaskGetTickCount();
    ///< DCM_SleepConditionsReady: byte0 bit0, 1bit
    can_store_raw(VEH_NM_DCM_SLEEP_READY, can_sig_get(buf, 0, 1));
    return 0;
}

///< 0x34D EPS_StreeingWheelAngle (Cycle 100ms)
static int parse_can_msg_34d(const uint8_t *buf, uint8_t size) {
    if (get_check_self_state() < CHECK_SELF_STATE_START) {
        return 0;
    }
    if ((buf == NULL) || (size < 8)) {
        hcn_log_error("can_34d dlc[%d] or msg buff err!\r\n", size);
        return -1;
    }
    rx_timeout.rx_34d = xTaskGetTickCount();
    ///< EPS_Fault: byte0 bit0, 2bit
    can_store_raw(VEH_EPS_FAULT, can_sig_get(buf, 0, 2));
    ///< EPS_StreeingWheelAngle: byte3 bit24, 16bit, offset -740, deg, invalid 0xFFFF
    uint32_t raw = can_sig_get(buf, 24, 16);
    can_store_phys(VEH_STEERING_WHEEL_ANGLE, raw, 16, 0xFFFF, 1.0f, -740.0f, -740, 739);
    return 0;
}

///< 0x341 EPB_SystemStatus (Cycle 100ms)
static int parse_can_msg_341(const uint8_t *buf, uint8_t size) {
    if (get_check_self_state() < CHECK_SELF_STATE_START) {
        return 0;
    }
    if ((buf == NULL) || (size < 8)) {
        hcn_log_error("can_341 dlc[%d] or msg buff err!\r\n", size);
        return -1;
    }
    rx_timeout.rx_341 = xTaskGetTickCount();
    ///< EPB_ParkLampState: byte0 bit0, 2bit
    can_store_raw(VEH_EPB_PARK_LAMP, can_sig_get(buf, 0, 2));
    ///< EPB_WarningLampState: byte0 bit2, 2bit
    can_store_raw(VEH_EPB_WARNING_LAMP, can_sig_get(buf, 2, 2));
    ///< EPB_SystemStatus: byte1 bit8, 3bit
    can_store_raw(VEH_EPB_SYSTEM_STATUS, can_sig_get(buf, 8, 3));
    ///< EPB_EmergencyParkBrake: byte1 bit12, 1bit
    can_store_raw(VEH_EPB_EMERGENCY_PARK, can_sig_get(buf, 12, 1));
    ///< EPB_LongPressToParkIndicator: byte1 bit13, 1bit
    can_store_raw(VEH_EPB_LONG_PRESS_PARK, can_sig_get(buf, 13, 1));
    ///< EPB_DrivingParkBrakeState: byte1 bit14, 1bit
    can_store_raw(VEH_EPB_DRIVING_PARK, can_sig_get(buf, 14, 1));
    ///< EPB_ShiftGearWarningIndication: byte1 bit15, 1bit
    can_store_raw(VEH_EPB_SHIFT_GEAR_WARN, can_sig_get(buf, 15, 1));
    return 0;
}

///< 0x41A OBC_NM (Cycle 100ms)
static int parse_can_msg_41a(const uint8_t *buf, uint8_t size) {
    if (get_check_self_state() < CHECK_SELF_STATE_START) {
        return 0;
    }
    if ((buf == NULL) || (size < 8)) {
        return -1;
    }
    rx_timeout.rx_41a = xTaskGetTickCount();
    ///< OBC_SleepConditionsReady: byte0 bit0, 1bit
    can_store_raw(VEH_NM_OBC_SLEEP_READY, can_sig_get(buf, 0, 1));
    return 0;
}

static int parse_can_msg_776(uint8_t* buf, uint8_t size) {
    if (get_check_self_state() < CHECK_SELF_STATE_SUCCESS) {
        return 0;
    }

    if ((buf == NULL) || (size < 8)) {
        hcn_log_error("can_ecu_776 dlc[%d] or msg buff err!\r\n", size);
        return -1;
    }

    uint8_t crc_chceck;
    static uint8_t rx_cnt = 0;
    static uint8_t rx_buf[8] = {0};
#if 0
     hcn_hex_config_data_print("can", "recv(0x):", buf, 8);
#endif

    crc_chceck = can_j1850_crc8(buf, 7);
    if (crc_chceck != buf[7]) {
        hcn_log_error("can_ecu_776 Error checksum = 0x%x, buf[7] = 0x%x !\r\n",
                      crc_chceck, buf[7]);
        return -1;
    }

    if (rx_cnt == 0) {
        memcpy(rx_buf, buf, 8);
        rx_cnt++;
    } else if (rx_cnt == 1) {
        if (memcmp(rx_buf, buf, 8) == 0) {
            rx_cnt++;
        } else {
            memcpy(rx_buf, buf, 8);
            rx_cnt = 1;
        }
    } else if (rx_cnt == 2) {
        if (memcmp(rx_buf, buf, 8) == 0) {
            rx_cnt++;
        } else {
            memcpy(rx_buf, buf, 8);
            rx_cnt = 1;
        }
    }

    if (rx_cnt == 3) {
        rx_cnt = 0;
        uint32_t trip_a;
        uint32_t tmp = 0;

        if (!get_hcn_mile_param(HCN_MILE_PARAM_TRIP_A, &tmp)) {
            hcn_log_error("Get HCN_MILE_PARAM_TRIP_A error!\r\n");
            return -1;
        }

        trip_a = (((uint32_t)buf[0]) << 24) | (((uint32_t)buf[1]) << 16) |
                 (((uint32_t)buf[2]) << 8) | (((uint32_t)buf[3]) << 0);
        if (trip_a != tmp) {
            hcn_log_info("trip_a change: %lum -> %lum\r\n", (unsigned long)tmp, (unsigned long)trip_a);
            set_hcn_mile_param(HCN_MILE_PARAM_TRIP_A, &trip_a);
            vehicle_set_data(VEH_MILEAGE_CHANGE_MSG, 1);
        }
    }

    return 0;
}

static int parse_can_msg_777(uint8_t* buf, uint8_t size) {
    if (get_check_self_state() < CHECK_SELF_STATE_SUCCESS) {
        return 0;
    }

    if ((buf == NULL) || (size < 8)) {
        hcn_log_error("can_ecu_777 dlc[%d] or msg buff err!\r\n", size);
        return -1;
    }

    uint8_t crc_chceck;
    static uint8_t rx_cnt = 0;
    static uint8_t rx_buf[8] = {0};
#if 0
     hcn_hex_config_data_print("can", "recv(0x):", buf, 8);
#endif

    crc_chceck = can_j1850_crc8(buf, 7);
    if (crc_chceck != buf[7]) {
        hcn_log_error("can_ecu_777 Error checksum = 0x%x, buf[7] = 0x%x !\r\n",
                      crc_chceck, buf[7]);
        return -1;
    }

    if (rx_cnt == 0) {
        memcpy(rx_buf, buf, 8);
        rx_cnt++;
    } else if (rx_cnt == 1) {
        if (memcmp(rx_buf, buf, 8) == 0) {
            rx_cnt++;
        } else {
            memcpy(rx_buf, buf, 8);
            rx_cnt = 1;
        }
    } else if (rx_cnt == 2) {
        if (memcmp(rx_buf, buf, 8) == 0) {
            rx_cnt++;
        } else {
            memcpy(rx_buf, buf, 8);
            rx_cnt = 1;
        }
    }

    if (rx_cnt == 3) {
        rx_cnt = 0;
        uint32_t trip_b;
        uint32_t tmp = 0;

        if (!get_hcn_mile_param(HCN_MILE_PARAM_TRIP_B, &tmp)) {
            hcn_log_error("Get HCN_MILE_PARAM_TRIP_B error!\r\n");
            return -1;
        }

        trip_b = (((uint32_t)buf[0]) << 24) | (((uint32_t)buf[1]) << 16) |
                 (((uint32_t)buf[2]) << 8) | (((uint32_t)buf[3]) << 0);
        if (trip_b != tmp) {
            set_hcn_mile_param(HCN_MILE_PARAM_TRIP_B, &trip_b);
            vehicle_set_data(VEH_MILEAGE_CHANGE_MSG, 2);
        }
    }

    return 0;
}

static int parse_can_msg_778(uint8_t* buf, uint8_t size) {
    if (get_check_self_state() < CHECK_SELF_STATE_SUCCESS) {
        return 0;
    }

    if ((buf == NULL) || (size < 8)) {
        hcn_log_error("can_ecu_778 dlc[%d] or msg buff err!\r\n", size);
        return -1;
    }

    uint8_t crc_chceck;
    static uint8_t rx_cnt = 0;
    static uint8_t rx_buf[8] = {0};
#if 0
     hcn_hex_config_data_print("can", "recv(0x):", buf, 8);
#endif

    crc_chceck = can_j1850_crc8(buf, 7);
    if (crc_chceck != buf[7]) {
        hcn_log_error("can_ecu_778 Error checksum = 0x%x, buf[7] = 0x%x !\r\n",
                      crc_chceck, buf[7]);
        return -1;
    }

    if (rx_cnt == 0) {
        memcpy(rx_buf, buf, 8);
        rx_cnt++;
    } else if (rx_cnt == 1) {
        if (memcmp(rx_buf, buf, 8) == 0) {
            rx_cnt++;
        } else {
            memcpy(rx_buf, buf, 8);
            rx_cnt = 1;
        }
    } else if (rx_cnt == 2) {
        if (memcmp(rx_buf, buf, 8) == 0) {
            rx_cnt++;
        } else {
            memcpy(rx_buf, buf, 8);
            rx_cnt = 1;
        }
    }

    if (rx_cnt == 3) {
        rx_cnt = 0;
        uint32_t odo;
        uint32_t tmp = 0;

        if (!get_hcn_mile_param(HCN_MILE_PARAM_ODO, &tmp)) {
            hcn_log_error("Get HCN_MILE_PARAM_ODO error!\r\n");
            return -1;
        }

        odo = (((uint32_t)buf[0]) << 24) | (((uint32_t)buf[1]) << 16) |
              (((uint32_t)buf[2]) << 8) | (((uint32_t)buf[3]) << 0);
        if (odo != tmp) {
            hcn_log_info("odo change: %lum -> %lum\r\n", (unsigned long)tmp, (unsigned long)odo);
            set_hcn_mile_param(HCN_MILE_PARAM_ODO, &odo);
            vehicle_set_data(VEH_MILEAGE_CHANGE_MSG, 3);
        }
    }

    return 0;
}

static int parse_can_msg_779(uint8_t* buf, uint8_t size) {
    if (get_check_self_state() < CHECK_SELF_STATE_SUCCESS) {
        return 0;
    }

    if ((buf == NULL) || (size < 8)) {
        hcn_log_error("can_ecu_779 dlc[%d] or msg buff err!\r\n", size);
        return -1;
    }

    uint8_t crc_chceck;
    static uint8_t rx_cnt = 0;
    static uint8_t rx_buf[8] = {0};
#if 0
     hcn_hex_config_data_print("can", "recv(0x):", buf, 8);
#endif

    crc_chceck = can_j1850_crc8(buf, 7);
    if (crc_chceck != buf[7]) {
        hcn_log_error("can_ecu_779 Error checksum = 0x%x, buf[7] = 0x%x !\r\n",
                      crc_chceck, buf[7]);
        return -1;
    }

    if (rx_cnt == 0) {
        memcpy(rx_buf, buf, 8);
        rx_cnt++;
    } else if (rx_cnt == 1) {
        if (memcmp(rx_buf, buf, 8) == 0) {
            rx_cnt++;
        } else {
            memcpy(rx_buf, buf, 8);
            rx_cnt = 1;
        }
    } else if (rx_cnt == 2) {
        if (memcmp(rx_buf, buf, 8) == 0) {
            rx_cnt++;
        } else {
            memcpy(rx_buf, buf, 8);
            rx_cnt = 1;
        }
    }

    if (rx_cnt == 3) {
        if ((buf[0] == 0xa1) && (buf[1] == 0xb1) && (buf[2] == 0xc1) &&
            (buf[3] == 0xd1) && (buf[4] == 0xe1) && (buf[5] == 0xf1) &&
            (buf[6] == 0xee)) {
            extern void clean_eeprom_operate(void);
            clean_eeprom_operate();
            vTaskDelay(pdMS_TO_TICKS(1000));
            send_mcu_clear_eeprom();
            hcn_log_info("clear eerpom, os will reboot...\r\n");
        }
    }

    return 0;
}

static void can_recv_msg_process(CanMsg *pMsg) {
    if (!pMsg) {
        return;
    }

#ifdef CAN_RX_DEBUG
    ///< 打印所有接收帧(ID+DLC+8字节数据),放在uds分发**之前**以同时看到诊断请求帧
    ///< 注意:高帧率下刷屏并拖慢RX处理,仅短时调试用;验证完即关闭宏
        hcn_log_info("can rx id=0x%03X dlc=%u data=%02x %02x %02x %02x %02x %02x %02x %02x\r\n",
                 (unsigned)pMsg->StdId, pMsg->DLC,
                 pMsg->Data[0], pMsg->Data[1], pMsg->Data[2], pMsg->Data[3],
                 pMsg->Data[4], pMsg->Data[5], pMsg->Data[6], pMsg->Data[7]);
#endif

#ifdef HCN_UDS_ENABLE
    ///< UDS诊断帧优先分发,消费后不再走应用报文解析
    if (uds_can_rx_feed(pMsg)) {
        return;
    }
#endif

    switch (pMsg->StdId) {
        case 0x108: parse_can_msg_108(pMsg->Data, pMsg->DLC); break;
        case 0x0CB: parse_can_msg_0cb(pMsg->Data, pMsg->DLC); break;
        case 0x324: parse_can_msg_324(pMsg->Data, pMsg->DLC); break;
        case 0x0A8: parse_can_msg_0a8(pMsg->Data, pMsg->DLC); break;
        case 0x317: parse_can_msg_317(pMsg->Data, pMsg->DLC); break;
        case 0x31C: parse_can_msg_31c(pMsg->Data, pMsg->DLC); break;
        case 0x328: parse_can_msg_328(pMsg->Data, pMsg->DLC); break;
        case 0x32B: parse_can_msg_32b(pMsg->Data, pMsg->DLC); break;
        case 0x212: parse_can_msg_212(pMsg->Data, pMsg->DLC); break;
        case 0x331: parse_can_msg_331(pMsg->Data, pMsg->DLC); break;
        //case 0x505: parse_can_msg_505(pMsg->Data, pMsg->DLC); break;
        case 0x40C: parse_can_msg_40c(pMsg->Data, pMsg->DLC); break;
        case 0x333: parse_can_msg_333(pMsg->Data, pMsg->DLC); break;
        case 0x40F: parse_can_msg_40f(pMsg->Data, pMsg->DLC); break;
        case 0x34D: parse_can_msg_34d(pMsg->Data, pMsg->DLC); break;
        case 0x341: parse_can_msg_341(pMsg->Data, pMsg->DLC); break;
        case 0x41A: parse_can_msg_41a(pMsg->Data, pMsg->DLC); break;
        case 0x776: parse_can_msg_776(pMsg->Data, pMsg->DLC); break;
        case 0x777: parse_can_msg_777(pMsg->Data, pMsg->DLC); break;
        case 0x778: parse_can_msg_778(pMsg->Data, pMsg->DLC); break;
        case 0x779: parse_can_msg_779(pMsg->Data, pMsg->DLC); break;
        default: break;
    }
}

bool can_get_communication_status(void) {
    return is_can_com;
}

static void can_rxdemo_thread(void *param) {
    CanPort_t *cap = param;
    CanMsg rxmsg[8] = {0};
    int recv_len = 0;
    int i = 0;
    uint32_t comm_timer = 0;

    for (;;) {
        if ((recv_len = iCanRead(cap, rxmsg, 8, pdMS_TO_TICKS(10))) > 0) {
            comm_timer = xTaskGetTickCount();
            for (i = 0; i < recv_len; i++) {
                can_recv_msg_process(&rxmsg[i]);
            }
        }

        timeout_clear_can_data();

#ifdef HCN_UDS_ENABLE
        uds_poll();  ///< UDS诊断周期推进(TX状态机/S3/N_Cr超时)
#endif

        if (xTaskGetTickCount() - comm_timer > 3000) {
            is_can_com = false;
        } else {
            is_can_com = true;
        }
    }
}

int can_module_init(void) {
    CanPort_t *cap = xCanOpen(CAN_ID1);
    if (!cap) {
        hcn_log_error("open can %d failed!\n", CAN_ID1);
        return -1;
    }

    vTaskDelay(pdMS_TO_TICKS(2));
    hal_gpio_set_output(CAN_STB_GPIO, 0);
    vCanInit(cap, CAN500kBaud, CAN_MODE_NORMAL);

    ///< ABS 不在新矩阵中,沿用初始默认显示(保持既有 UI 行为)
    vehicle_set_data(VEH_LIGHT_ABS, 1);
    vehicle_set_data(VEH_BATT_12V_LOW, 1);
    ///< 上电 SOC 未知,初值即无效标记(区别于合法 0%),等首帧 0x31C 更新
    vehicle_set_data(VEH_TRAM_REMAIN_BATTARY, 0);

    if (xTaskCreate(can_rxdemo_thread, "canrx", configMINIMAL_STACK_SIZE * 4, cap,
                    configMAX_PRIORITIES / 3, NULL) != pdPASS) {
        hcn_log_error("create can rxdemo task fail.\n");
        return -1;
    }

    can_msg_tx_msg_init(cap);

#ifdef HCN_UDS_ENABLE
    uds_module_init(cap);  ///< CAN驱动句柄不可二次打开,由can模块传入
#endif

    hcn_log_info("can moudle init ok!\r\n");

    return 0;
}