/**
*
* @file hcn_can_rx.h
*
* @brief CAN 接收模块 - 对应 CAN 矩阵 V1.7 Rx signals (Motorola LSB)
*
* @ingroup PackageName
*
* @date	2026/08/21
* @author och
*
*/
#ifndef __HCN_CAN_RX_H__
#define __HCN_CAN_RX_H__

#ifdef __cplusplus
extern "C" {
#endif

#include <stdint.h>
#include <stdbool.h>
#include "FreeRTOS.h"
#include "task.h"

///< 各 RX 报文最近一帧的接收时间(用于超时清零)
typedef struct {
    TickType_t rx_108;  ///< MCU_PresentSpeed
    TickType_t rx_0cb;  ///< MCU_StateIndication
    TickType_t rx_324;  ///< MCU_Temperature
    TickType_t rx_0a8;  ///< BCU_PowerIndicator
    TickType_t rx_317;  ///< BCU_ChargeControl
    TickType_t rx_31c;  ///< BCU_StatusIndication
    TickType_t rx_328;  ///< BCU_PowerCurrent
    TickType_t rx_32b;  ///< AC_CurrentStatus
    TickType_t rx_212;  ///< BCM_LightStatus
    TickType_t rx_331;  ///< BCM_SwitchStatus
    TickType_t rx_505;  ///< BCM_BackupTotalOdometer
    TickType_t rx_40c;  ///< BCM_NM
    TickType_t rx_333;  ///< DCM_DoorStatus
    TickType_t rx_40f;  ///< DCM_NM
    TickType_t rx_34d;  ///< EPS_StreeingWheelAngle
    TickType_t rx_341;  ///< EPB_SystemStatus
    TickType_t rx_41a;  ///< OBC_NM
} can_rx_timeout;

int can_module_init(void);
bool can_get_communication_status(void);

#ifdef __cplusplus
}
#endif //__cplusplus

#endif // __HCN_CAN_RX_H__
