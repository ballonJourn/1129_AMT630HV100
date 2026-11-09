/**
*
* @file hcn_mw_init.c
*
* @brief This message displayed in Doxygen Files index
*
* @ingroup PackageName
* (note: this needs exactly one @defgroup somewhere)
*
* @date	2025/09/08 14:45
* @author och
*
*/

#include <FreeRTOS.h>
#include <stdbool.h>
#include "mw_init/hcn_mw_init.h"
#include "config/hcn_config.h"
#ifdef HCN_UDS_SELF_TEST
#include "uds_module/hcn_uds.h"
#endif
#ifdef HCN_LIN_ENABLE
#include "key_module/hcn_lin_key.h"
#endif
#ifdef HCN_LIN_DEBUG_ENABLE
#include "debug_cli/hcn_lin_cli.h"
#endif
#include "backlight/hcn_backlight.h"
#include "debug_cli/hcn_debug_cli.h"
#if defined(HCN_ALARM_MANAGE_ENABLE) && defined(HCN_AUDIO_MANAGE_ENABLE)
#include "mw_init/hcn_alarm_audio.h"
#endif
#include "version/hcn_version.h"
#include "log/hcn_log.h"
#include "amt630hv100.h"
#include "board.h"
#include "task.h"

static void hcn_power_io_init(void) {
    hal_gpio_set_output(97, 1);
    hal_gpio_set_output(77, 0);
    vTaskDelay(10);
    hal_gpio_set_output(77, 1);
    vTaskDelay(100);
}

void hcn_mw_init(void) {
    hcn_usb_mode_init();    /* BW1.2: 上电即置充电模式(79=低, 80=高) */
    soc_version_init();
    init_backlight_pwm();
    hcn_usb_mode_set(HCN_USB_MODE_UDISK);

#ifdef HCN_NOR_FLASH_PARAM_ENABLE
    usr_param_init();
#endif

#ifdef HCN_UART_COMM_ENABLE
    uart_mcu_init();
#endif

    bt_module_init();

    mw_common_init();

#ifdef CAN_MODULE_ENABLE
    can_module_init();
#endif

#ifdef HCN_LIN_ENABLE
#ifndef HCN_LIN_DEBUG_ENABLE
    lin_module_init();   ///< 真实总线调度(需LIN从节点硬件)
#endif
    hcn_lin_key_init();  ///< LIN方向盘按键识别(信号由hcn_lin_sig收链路喂入)
#endif

#ifdef HCN_LIN_DEBUG_ENABLE
    hcn_lin_cli_init();  ///< 注册 `lin` CLI 软件注入命令(跳过 master 任务,不碰 UART3)
#endif

#ifdef HCN_UDS_SELF_TEST
    uds_selftest_init();  ///< 注册 `uds selftest` CLI命令(见 uds_module/plan.md)
#endif

    dev_state_init();

#ifdef HCN_ALARM_MANAGE_ENABLE
    alarm_manage_init();  ///< 报警规则引擎(依赖vehicle_param数据流,can/dev_state之后)
#endif

#ifdef HCN_ADC_KEY_ENABLE
    hcn_keypad_msg_init();
#endif

#ifdef HCN_GPIO_KEY_ENABLE
    gpio_key_init();
#endif

#ifdef HCN_ADC_LIGHT_SENSOR_ENABLE
    display_mode_init();
#endif

#if HCN_AUDIO_PA_TYPE == HCN_AUDIO_PA_AW88082
    hal_audio_init();
#endif

#ifdef HCN_AUDIO_MANAGE_ENABLE
    audio_manage_init();
#endif

#if defined(HCN_ALARM_MANAGE_ENABLE) && defined(HCN_AUDIO_MANAGE_ENABLE)
    alarm_tone_adapter_register();  ///< 报警蜂鸣 sink -> audio_manage(须在两模块 init 之后)
#endif

    carlink_cb_init();  

    mw_msg_manage_init();

#ifdef HCN_UART_DVR_ENABLE
    uart_dvr_init();
#endif

#ifdef HCN_MMWAVE_RADAR_ENABLE
    mmwave_radar_init();
    debug_cli_init();
#endif

#ifdef HCN_I2C_DEBUG_ENABLE
    hcn_i2c_cli_init();  ///< 注册 `i2c scan/probe/rd` CLI命令(移植自 lib/i2c-tools)
#endif
}
