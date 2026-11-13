/**
*
* @file hcn_mw_common.c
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

#include <FreeRTOS.h>
#include <string.h>
#include "task.h"
#include "config/hcn_config.h"
#include "hal_gpio/hal_gpio.h"
#include "mw_init/hcn_mw_common.h"
#include "mw_init/hcn_mw_init.h"    
#include "log/hcn_log.h"
#include "uart_communicate/hcn_uart_send_cmd.h"
#include "dashboard_state/hcn_dev_state.h"
#include "backlight/hcn_backlight.h"
#include "storage_param1/hcn_usr_param.h"
#include "ota_manage/hcn_ota_start_sta.h"
#ifdef HCN_CARBACK_SUPPORT_ENABLE
#include "board.h"
#include "vehicle_param/vehicle_param.h"
#endif

#define VEHICLE_THREAD_PERIOD  pdMS_TO_TICKS(100)

#define SYS_PADCTL1_ADDR    (0x000000C4U)
#define SYS_PADCTL0_ADDR    (0x000000C0U)

#if 0
static void read_reg(void) {
    uint32_t reg_val = *((volatile uint32_t *)(REGS_SYSCTL_BASE + SYS_PADCTL1_ADDR));
    hcn_log_info("pad ctrl value = 0x%08X\n", reg_val);
}
#endif

/* ---------- BW1.2 USB 供电/模式切换(真值表见 hcn_mw_common.h) ---------- */
static hcn_usb_mode_e s_usb_mode = HCN_USB_MODE_CHARGE_ONLY;

void hcn_usb_mode_init(void)
{
    /* 上电复位 GPIO 默认双低; 按需求立即置为充电模式(79=低, 80=高) */
    hal_gpio_set_output(79, 0);
    hal_gpio_set_output(80, 1);
    s_usb_mode = HCN_USB_MODE_CHARGE_ONLY;
}

void hcn_usb_mode_set(hcn_usb_mode_e mode)
{
    if (mode == s_usb_mode)
        return;                     /* 同模式 no-op */

    switch (mode) {
    case HCN_USB_MODE_CHARGE_ONLY:  /* 充电模式: 79=低, 80=高 */
        hal_gpio_set_output(79, 0);
        hal_gpio_set_output(80, 1);
        break;
    case HCN_USB_MODE_UDISK:        /* U 盘模式: 79=低, 80=低 */
        hal_gpio_set_output(79, 0);
        hal_gpio_set_output(80, 0);
        break;
    case HCN_USB_MODE_OFF:          /* 关闭: 79=高, 80=低 */
        hal_gpio_set_output(79, 1);
        hal_gpio_set_output(80, 0);
        break;
    default:
        return;
    }
    s_usb_mode = mode;
    hcn_log_info("usb mode -> %d", (int)mode);
}

hcn_usb_mode_e hcn_usb_mode_get(void)
{
    return s_usb_mode;
}

void set_os_date_time(SystemTime_t date_time) {
#ifdef HCN_UART_COMM_ENABLE
    send_mcu_set_time(date_time);
#else
    vSetLocalTime(&date_time);
#endif
}

SystemTime_t get_os_date_time(void) {
#ifdef HCN_UART_COMM_ENABLE
    return get_mcu_time();
#else
    SystemTime_t sys_time;
    memset(sys_time, 0, sizeof(SystemTime_t));

    iGetLocalTime(&sys_time);

    return sys_time;
#endif
}

#if 0
static void test_backlight(void) {
    if (get_check_self_state() >= CHECK_SELF_STATE_SUCCESS) {
        static uint8_t backlight_level = 5;
        static bool is_end = false;
        if (backlight_level >= 2 && (!is_end)) {
            backlight_level--;
            if (backlight_level == 1) {
                is_end = true;
            }
            set_backlight_level(backlight_level);
            return;
        }

        if (backlight_level <= 4 && is_end) { 
            backlight_level++;
            if (backlight_level == 5) {
                is_end = false;
            }
        }
        set_backlight_level(backlight_level);
    }
}

static void test_display_mode(void) {
    if (get_check_self_state() >= CHECK_SELF_STATE_SUCCESS) {
        static bool is_first_set = true;
        uint8_t display_mode = 2;
        if (is_first_set) {
            is_first_set = false;
            set_hcn_usr_param(HCN_PARAM_THEME, &display_mode);
        }
    }
}

static void test_shake_hand(void) {
    send_mcu_heartbeat();
}

static void test_odo_data(void) {
    static uint32_t time_cnt = 0;
    if (get_check_self_state() >= CHECK_SELF_STATE_SUCCESS) {
        if ((time_cnt % 10) == 0) {
            send_mcu_request_odo();
            //send_mcu_request_trip(0);
        } 
        time_cnt++;
    }
}

#endif

extern void ota_mcu_process(void);
#ifndef HCN_AUDIO_MANAGE_ENABLE
extern void amp_off_timer_callback(void);
#else
extern void audio_manage_param_poll(void);  ///< 音量掉电记忆延迟提交(见 audio_manage)
#endif
#ifdef HCN_CARBACK_SUPPORT_ENABLE
/* 倒车触发: VEH_GEAR_POSITION 为 R 档进入倒车, 其余档位退出。协议值 0x01:R 0x02:N 0x03:D 0x04:P 0x07:无效 */
#define VEH_GEAR_R_VALUE    0x01
static void carback_trigger_poll(void)
{
    static int in_carback = 0;
    static int last_gear = -1;
    int gear = vehicle_get_data(VEH_GEAR_POSITION);
    int is_r = (gear == VEH_GEAR_R_VALUE);

    /* [CARBACK] debug: log gear transitions to verify trigger/exit */
    if (gear != last_gear) {
        last_gear = gear;
        hcn_log_info("[CARBACK] gear=%d (R=%d)", gear, VEH_GEAR_R_VALUE);
    }

    /* 自检门控(2026-11-13): 自检未完成(SUCCESS 前)不进倒车界面——
     * 上电即挂 R 档时, 挂档信号可能在自检/开机动画期就到, 此处不触发,
     * 自检结束后下一轮询拍 is_r 仍成立即自动进入。
     * 退出路径不受此限(已在倒车中则随时响应退出, 安全优先)。 */
    if (!in_carback && get_check_self_state() < CHECK_SELF_STATE_SUCCESS) {
        return;
    }

    if (is_r && !in_carback) {
        in_carback = 1;
        notify_enter_carback();
    } else if (!is_r && in_carback) {
        in_carback = 0;
        notify_exit_carback();
    }
}
#endif
static void common_io_thread(void *param) {
    #ifdef HCN_GPIO_LIGHT_ENABLE
    light_gpio_init(VEHICLE_THREAD_PERIOD);
    #endif
    for (;;) {
        vTaskDelay(VEHICLE_THREAD_PERIOD);
#ifdef HCN_CARBACK_SUPPORT_ENABLE
        carback_trigger_poll();
#endif
        #ifdef HCN_GPIO_LIGHT_ENABLE
        scan_frame_light();
        #endif
        
#if CARLINK_EC    
        wifi_mode_switching();
#endif

        ota_mcu_process();
#ifndef HCN_AUDIO_MANAGE_ENABLE
        amp_off_timer_callback();
#endif
#ifdef HCN_ALARM_MANAGE_ENABLE
        alarm_manage_poll();
#endif
#ifdef HCN_AUDIO_MANAGE_ENABLE
        audio_manage_param_poll();  ///< 音量停调 3s 后持久化到 usr_param
#endif
    }
}

void mw_common_init(void) {
    if (xTaskCreate(common_io_thread, "common_io_thread", configMINIMAL_STACK_SIZE*5,
                    NULL, configMAX_PRIORITIES / 4, NULL) != pdPASS) {
        hcn_log_error("create common io task fail.\n");
        return;
    }
}
