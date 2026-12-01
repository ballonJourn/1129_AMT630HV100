#ifndef VEHICLE_OTA_H
#define VEHICLE_OTA_H

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>

/* 【PLACEHOLDER】系统信息与 OTA —— 设计稿 2.8「系统信息 / OTA / OTA-HMI升级」。
 *
 * 设计稿：OTA 页列出 HMI / ADAS / TBOX / BMS / VCU 五个升级目标；升级页显示进度（"8%"）和
 *        "升级过程中不能断电"；系统信息页显示 MCU 版本（SS522MCU_EES_28）和系统版本号（V1.1）。
 *
 * 现状（D211）：
 *   - 系统版本号：已有 veicle_get_data_version()（vehicle_data.h），不是占位。
 *   - MCU 版本 / OTA 页状态 / OTA 状态：vehicle_data.c 里有实现，但被 "#if 0 //暂未开启" 关掉，
 *     对应数据总线槽位 VEH_OTA_START_STATUS / VEH_ENTER_OTA_PAGE_STATE 和中间层 get_mcu_version() 存在。
 *   - 现有升级相关函数只有 vehicle_has_upgrade_file()、vehicle_reboot_for_upgrade()，只针对本机。
 *   - 多目标升级（ADAS/TBOX/BMS/VCU 是外部控制器）没有任何接口，要看各 ECU 的升级协议。
 * 本文件只定接口，实现恒为"不可用"。
 */
typedef enum {
    VEHICLE_OTA_TARGET_HMI = 0,
    VEHICLE_OTA_TARGET_ADAS,
    VEHICLE_OTA_TARGET_TBOX,
    VEHICLE_OTA_TARGET_BMS,
    VEHICLE_OTA_TARGET_VCU,
    VEHICLE_OTA_TARGET_NUM
} vehicle_ota_target_e;

typedef enum {
    VEHICLE_OTA_IDLE = 0,       ///< 未在升级
    VEHICLE_OTA_UPGRADING,      ///< 升级中（progress_pct 有意义）
    VEHICLE_OTA_SUCCESS,        ///< 升级成功
    VEHICLE_OTA_FAILED,         ///< 升级失败
} vehicle_ota_state_e;

typedef struct {
    bool                has_package;    ///< 是否有该目标的升级包
    vehicle_ota_state_e state;
    int32_t             progress_pct;   ///< 0~100，仅 UPGRADING 时有意义
} vehicle_ota_info_t;

/** 取某个升级目标的状态；不可用返回 false，out 清零 */
bool vehicle_ota_get(vehicle_ota_target_e target, vehicle_ota_info_t *out);

/** 开始升级某个目标；0:已受理 -1:不可用/没有升级包/参数非法 */
int vehicle_ota_start(vehicle_ota_target_e target);

/** MCU 版本字符串（如 "SS522MCU_EES_28"）；不可用返回 false，buf 置为空串 */
bool vehicle_sys_get_mcu_version(char *buf, size_t len);


/* 后端：中间层 / 各 ECU 的升级协议接上后注册（和 vehicle_bt 一样）。未注册时仍是"不可用"。 */
typedef struct {
    bool (*get)(vehicle_ota_target_e target, vehicle_ota_info_t *out);
    int  (*start)(vehicle_ota_target_e target);
    bool (*mcu_version)(char *buf, size_t len);
} vehicle_ota_backend_t;
void vehicle_ota_register_backend(const vehicle_ota_backend_t *ops);

#endif
