/**
*
* @file hcn_can_tx.h
*
* @brief CAN 发送模块 - 对应 CAN 矩阵 V1.7 Tx signals (Motorola LSB)
*        提供 HMI 按键/状态 → CAN 发送的 setter API
*
* @ingroup PackageName
*
* @date	2026/08/21
* @author och
*
*/
#ifndef __HCN_CAN_TX_H__
#define __HCN_CAN_TX_H__

#ifdef __cplusplus
extern "C" {
#endif

#include <stdint.h>
#include <stdbool.h>
#include "semphr.h"
#include "can.h"

///< 初始化发送任务(由 can_module_init 调用)
int can_msg_tx_msg_init(CanPort_t *cap);

/* ===== HMI_ControlCommand 0x348 setter ===== */
///< HMI_LightKeyState (3bit): 0=Off 1=Position 2=LowBeam 3=Auto
void can_tx_set_light_key(uint8_t val);

/* ===== AC 空调控制 API(UI 设置模块调用) =====
 * 三个接口均:写 0x348 发送镜像 + 同步持久化到 usr_param(掉电记忆),
 * 上电由 TX 周期任务按存储状态自动恢复并发送空调控制请求。 */
///< AC 模式: 0:关闭 1:制冷 2:制热 3:除霜 4:除雾 5:通风
///< (矩阵 AcKeyState 仅 0~4;5=通风映射发 AcKeyState=0,仅风机工作)
void can_tx_set_ac_mode(uint8_t mode);
///< 当前 AC 模式镜像值(串口握手后经 send_mcu_ac_mode 上报 MCU 用)
uint8_t can_tx_get_ac_mode(void);
///< AC 状态是否已落定(上电 usr_param 恢复完成或被显式设置, 无 NOR 参数区恒 1)。
///< 串口握手与恢复路径用它互斥上报, 保证 MCU 启动期恰好收到一帧 AC 状态
uint8_t can_tx_ac_state_ready(void);
///< 风机等级: 0:Off 1~3:Level1~3(矩阵 HMI_BlowerLevelKey)
///< 注:通风模式(ac_mode=5)下仅允许 1~3 级,设 0 被拒绝(关风机须经模式切出)
void can_tx_set_blower_level(uint8_t val);
///< 进气循环: 0:Fresh外循环 1:Recirculation内循环(矩阵 HMI_IntakeAirKey)
void can_tx_set_intake_air(uint8_t val);
///< HMI_ShutDownPowerSupplyCommand (2bit,一次性发3帧后回0): 0=NoReq 1=ShutDown
void can_tx_set_shut_down_req(uint8_t val);
///< HMI_EPB_ParkButtonState (1bit): 0=NoPress 1=Pressed
void can_tx_set_epb_park_button(uint8_t val);
///< HMI_LocalLockCommand (2bit,一次性发3帧后回0): 0=No 1=Lock 2=Unlock
void can_tx_set_local_lock(uint8_t val);
///< HMI_InteriorLight_Command (2bit,一次性发3帧后回0): 0=No 1=On 2=Off
void can_tx_set_interior_light(uint8_t val);
///< HMI_MCU_ECOMode (2bit): 0=Inactive 1=20km/h 2=25km/h
void can_tx_set_eco_mode(uint8_t val);
///< HMI_BCM_LockHorn (2bit): 0=Off 1=SoundLow 2=SoundHigh
void can_tx_set_lock_horn(uint8_t val);
///< HMI_BCM_AutoLockMode (1bit): 0=Off 1=ON
void can_tx_set_autolock(uint8_t val);
///< HMI_MCU_RegenLevel (2bit): 0=level1 1=level2
void can_tx_set_mcu_regen_level(uint8_t val);

/* ===== HMI_NM 0x411 setter ===== */
void can_tx_set_nm_sleep_ready(uint8_t on);
void can_tx_set_nm_stayawake(uint8_t power_on, uint8_t ota,
                             uint8_t sys_reset, uint8_t regular_wake);

/* ===== HMI_Diagnosis1 0x611 setter ===== */
///< 诊断故障位掩码:bit0..31 对应 byte0..3 的线性 LSB-first 位(B100100..B101100/U00xx87 等)
void can_tx_set_diag_fault_mask(uint32_t mask);
void can_tx_set_software_version(uint16_t ver);
void can_tx_set_hardware_version(uint8_t ver);

#ifdef __cplusplus
}
#endif //__cplusplus

#endif // __HCN_CAN_TX_H__
