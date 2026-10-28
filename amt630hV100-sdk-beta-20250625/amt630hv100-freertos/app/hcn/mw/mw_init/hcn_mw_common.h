/**
*
* @file hcn_mw_common.h
*
* @brief This message displayed in Doxygen Files index
*
* @ingroup PackageName
* (note: this needs exactly one @defgroup somewhere)
*
* @date	2025/10/18 12:20
* @author och
*
*/
#ifndef __HCN_MW_COMMON_H__
#define __HCN_MW_COMMON_H__

#ifdef __cplusplus
extern "C" {
#endif

#include <stdint.h>
#include <stdbool.h>
#include "rtc.h"

void mw_common_init(void);

/* ---------- BW1.2 USB 供电/模式切换(GPIO79=bc_pwr, GPIO80=bc_mode_switch) ----------
 * 模式真值表(2026-10-26 需求; 原文 io88 为 io80 笔误):
 *   充电模式(HCN_USB_MODE_CHARGE_ONLY): 79=低 80=高, 仅充电, 不支持 U 盘识别(上电默认)
 *   U 盘模式(HCN_USB_MODE_UDISK):       79=低 80=低, U 盘识别打开, 充电保持
 *   关闭(HCN_USB_MODE_OFF):             79=高 80=低, 充电和 U 盘都不支持
 * 上电复位 GPIO 默认双低, hcn_usb_mode_init() 在 hcn_mw_init 中立即置为充电模式。
 * 真值表以硬件实测为准, 如与 BC1.2 切换芯片手册不符请反馈调整。 */

typedef enum {
    HCN_USB_MODE_CHARGE_ONLY = 0,   /*!< 仅充电 */
    HCN_USB_MODE_UDISK,             /*!< U 盘识别(充电保持) */
    HCN_USB_MODE_OFF,               /*!< 全部关闭 */
} hcn_usb_mode_e;

/* 上电默认: 置为充电模式(79=低, 80=高)。hcn_mw_init 调用 */
void hcn_usb_mode_init(void);
/* 切换模式(重复设置同模式为 no-op) */
void hcn_usb_mode_set(hcn_usb_mode_e mode);
/* 当前模式查询 */
hcn_usb_mode_e hcn_usb_mode_get(void);

/**
 * @brief  设置系统时间（区分mcu时间和630内部时间）
 * @param  none
 * @return no
 */
void set_os_date_time(SystemTime_t date_time);

/**
 * @brief  获取系统时间（区分mcu时间和630内部时间）
 * @param  none
 * @return 系统时间
 */
SystemTime_t get_os_date_time(void);

#ifdef __cplusplus
}
#endif //__cplusplus

#endif // __HCN_MW_COMMON_H__