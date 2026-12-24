#ifndef __DEV_CONFIG_H__
#define __DEV_CONFIG_H__

#ifdef __cplusplus
extern "C" {
#endif

#include <stdint.h>
#include <stdio.h>
#include "rtconfig.h"

///< 型号相关配置
#define APP_VERSION_HEAD    "HCN_MDD7201_01_"
#define MANUFACTURER_NAME   "HCN"  
#define CUSTMOER_NAME       "HCN"
#define CAR_MODEL           "mdd7201"
#define CONFIG_PARAM_VER    "v001"
#define UI_VERSION          "V1.0.0"
#define DATA_SRC_PATH       "/data"
#define USE_CUSTOM_UI       (1)

///< 手机互联宽度和高度设置
#define CARLINK_EC_WIDTH    (1024)
#define CARLINK_EC_HEIGHT   (600)

/* BT 消息池内存区域: D133 板有 PSRAM(heap_psram_sw), D211 没有, 回退系统堆 */
#ifdef AIC_PSRAM_SW_EN
#define BT_MQ_POOL_MEM  MEM_PSRAM_SW
#else
#define BT_MQ_POOL_MEM  MEM_DEFAULT
#endif

///< 设置参数使能
#define MW_SET_PARAM_ENABLE 1

///< 里程参数使能
#define MILEAGE_PARAM_ENABLE 1

///< 里程参数 RAM 模式: 不操作 I2C/EEPROM, 参数存全局变量, 上电有效、掉电不保存
///< (无 EEPROM 的板子用, 如 D211 evb; 置 0 走 EEPROM 3分区x7槽位持久化)
#define MILEAGE_PARAM_RAM_MODE 0

#if MILEAGE_PARAM_ENABLE && defined(AIC_CHIP_D21X)
#define MILEAGE_DEV_IN_SOC  1
#endif

#if defined(RT_USING_PWM) || defined(RT_USING_EPWM)
    ///< PWM背光使能(依赖 RT_USING_PWM)
    #define MW_BL_PW_ENABLE 1
#endif

#if defined(AIC_USING_PSADC)
    ///< 光感调节使能(依赖 PSADC)
    #define MW_LIGHT_SENSOR_ENABLE 1
    ///< 电压监控使能(依赖 PSADC)
    #define MW_BATTERY_MODULE_ENABLE 1
#endif

#if MW_BL_PW_ENABLE
#ifndef AIC_PWM_BACKLIGHT_CHANNEL
#define AIC_PWM_BACKLIGHT_CHANNEL 2
#endif
#define LCD_PWM_CH  AIC_PWM_BACKLIGHT_CHANNEL
#endif

///< can功能使能
#define MW_CAN_ENABLE  1

///< UART MCU 通信使能(SOC与MCU串口协议: 车辆状态上报/下发, 详见 mw/uart_communicate)
///< 串口设备名/波特率在 mw/uart_communicate/mw_uart_common.h 配置
#define MW_UART_COMM_ENABLE 1
///< 串口按键使能由下方按键来源选择 MW_KEY_SOURCE 统一控制(依赖 MW_UART_COMM_ENABLE)
///< 解析 MCU 0x000D 上报 4 键状态(上键、mode/下键、set/确定键、返回键)
///< 收音协议子模块(依赖 MW_UART_COMM_ENABLE)
#define MW_UART_RADIO_ENABLE 0
///< RDS 收音扩展(依赖 MW_UART_RADIO_ENABLE)
#define MW_UART_RADIO_RDS_ENABLE 0
///< MCU 升级模块(依赖 MW_UART_COMM_ENABLE, 升级协议由 MW_MCU_PROTOCOL_UPDATE_ENABLE 选择)
#define MW_UART_MCU_UPDATE_ENABLE 1
///< MCU 升级新协议(MCU 端 IAP 应答协议, 依赖 MW_UART_MCU_UPDATE_ENABLE)
#define MW_MCU_PROTOCOL_UPDATE_ENABLE 1
///< MCU 升级模拟器(自模拟 MCU 应答, 测试升级流程用, 依赖 MW_UART_MCU_UPDATE_ENABLE)
#define MCU_UPDATE_SIMULATE_ENABLE 0
///< MCU 升级测试模式: 1=识别 mcu_update.bin 后只做文件头/MD5 校验并打印, 不启动真实升级;
///< 0=校验通过后真正启动串口升级流程
#define MW_MCU_UPDATE_TEST_ONLY 0

///< 按键来源选择(ADC 按键 / GPIO 按键 / CAN 按键 / 串口 GPIO 按键 互斥, 每次启动只启用一个)
///< 只需修改 MW_KEY_SOURCE 一处, 下方四个 MW_*_KEY_ENABLE 由选择结果自动推导
#define MW_KEY_SRC_ADC  (1)  ///< 电阻分压按键(adc_key.c)
#define MW_KEY_SRC_GPIO (2)  ///< 独立 GPIO 按键(gpio_key.c)
#define MW_KEY_SRC_CAN  (3)  ///< CAN 总线按键信号(can_key.c, 需 MW_CAN_ENABLE)
#define MW_KEY_SRC_UART (4)  ///< 串口 GPIO 按键: MCU 0x000D 上报 4 键状态(uart_io_key.c, 需 MW_UART_COMM_ENABLE)
#define MW_KEY_SOURCE   MW_KEY_SRC_UART

#if MW_KEY_SOURCE == MW_KEY_SRC_ADC
#define MW_ADC_KEY_ENABLE    1
#define MW_IO_KEY_ENABLE     0
#define MW_CAN_IO_KEY_ENABLE 0
#define MW_UART_IO_KEY_ENABLE 0
#elif MW_KEY_SOURCE == MW_KEY_SRC_GPIO
#define MW_ADC_KEY_ENABLE    0
#define MW_IO_KEY_ENABLE     1
#define MW_CAN_IO_KEY_ENABLE 0
#define MW_UART_IO_KEY_ENABLE 0
#elif MW_KEY_SOURCE == MW_KEY_SRC_CAN
#if !MW_CAN_ENABLE
#error "MW_KEY_SRC_CAN requires MW_CAN_ENABLE!"
#endif
#define MW_ADC_KEY_ENABLE    0
#define MW_IO_KEY_ENABLE     0
#define MW_CAN_IO_KEY_ENABLE 1
#define MW_UART_IO_KEY_ENABLE 0
#elif MW_KEY_SOURCE == MW_KEY_SRC_UART
#if !MW_UART_COMM_ENABLE
#error "MW_KEY_SRC_UART requires MW_UART_COMM_ENABLE!"
#endif
#define MW_ADC_KEY_ENABLE    0
#define MW_IO_KEY_ENABLE     0
#define MW_CAN_IO_KEY_ENABLE 0
#define MW_UART_IO_KEY_ENABLE 1
#else
#error "invalid MW_KEY_SOURCE, select MW_KEY_SRC_ADC/GPIO/CAN/UART!"
#endif

#if MW_ADC_KEY_ENABLE
#define MW_ADC_KEY_CHANNEL  (3)
#endif

///< 互斥保护: 四个按键来源同时只能启用一个
#if (MW_ADC_KEY_ENABLE + MW_IO_KEY_ENABLE + MW_CAN_IO_KEY_ENABLE + MW_UART_IO_KEY_ENABLE) > 1
#error "can not enable more than one key source!"
#endif

#if defined(RT_USING_WIFI)
    ///< 手机互联使能(亿连 ECTinyPlus)
    ///< 库按平台区分: D13x 用 third/carlink/eclink_demo/lib(RV32), D21x 用 third/carlink/GYMS01/lib(RV64),
    ///< 头文件/源码/库由 SConscript 依 AIC_CHIP_D21X 自动选择
    #if defined(AIC_CHIP_D21X)
    #define MW_BT_MODULE_ENABLE 1
    #define MW_CARLINK_EC_ENABLE 0
    #else
    #define  MW_CARLINK_EC_ENABLE 0
    #endif
    ///< 蓝牙模块使能(依赖 RT_USING_WIFI: 蓝牙控制器由 WiFi 驱动上电)
    ///< BT 栈预编译库按平台选择: D21x(RV64) 用 libgoc_btstack_d21.a,
    ///< D13x(RV32, double-float) 用 libgoc_btstack.a, 由 SConscript 自动选择
    #if defined(AIC_CHIP_D13X)
    #define MW_BT_MODULE_ENABLE 1
    #endif
    ///< WiFi 测试命令使能（wifi_join/wifi_leave，配合 iperf 使用）
    #define MW_BT_MODULE_HAS_CLASSIC 1
    #define WIFILESS_TEST_ENABLE 1
#endif

#if MW_BT_MODULE_ENABLE
    #define MW_BT_TPMS_ENABLE   1
#endif

///< io灯光使能
#define GPIO_LIGHT_ENABLE 0

#define AVG_CONSUMPTION_ENABLE 0

#define POWER_MANAGE_ENABLE 0
#if POWER_MANAGE_ENABLE
    #define POWER_LOW_SLEEP_ENABLE 0
    #define MW_POWER_SLEEP_LOG_ENABLE 0
    #define POWER_CAN_LOW_SLEEP_ENABLE 1
#endif

#define WIRELESS_UNLOCK_ENABLE 0

#define SPEED_PWM_ENABLE 0

///< CherryUSB host MSC 使能(依赖 host 驱动与 MSC class)
#if defined(LPKG_CHERRYUSB_HOST) && defined(LPKG_CHERRYUSB_HOST_MSC) && defined(AIC_USB_HOST_EHCI_DRV)
    #define MW_CHEERYUSB_ENABLE 1
#endif

///< U 盘自动升级: U 盘根目录同时存在 bootcfg.txt + 指定前缀的 .img 时,
///< 自动重启进 bootloader 走 U 盘升级流程(REBOOT_REASON_BL_UDISK_UPGRADE)。
///< 依赖: bootloader AICUPG_UDISK_ENABLE + AIC_WRI_DRV(重启原因寄存器)
///< 镜像前缀规则自动推导, 无需按板子改:
///<   mk_image.py 镜像名 = <platform>_<product>_v<version>.img
///<   其中 platform = PRJ_CHIP, product = PRJ_BOARD 的 '-' 换 '_'
///<   例: PRJ_CHIP="d21x" + PRJ_BOARD="d211dbv-nor" -> 前缀 "d21x_d211dbv_nor_"
///< 板子镜像命名特殊时可用 MW_UPGRADE_IMG_PREFIX_OVERRIDE 覆盖
#if defined(MW_CHEERYUSB_ENABLE) && defined(AIC_WRI_DRV)
    #define MW_USB_UDISK_UPGRADE_ENABLE 1
    /* 按需打开, 覆盖自动推导的前缀:
     * #define MW_UPGRADE_IMG_PREFIX_OVERRIDE  "d21x_d211dbv_nor_" */
#endif

///< U 盘触发 MCU 升级检测: U 盘挂载后检查根目录 mcu_update.bin,
///< 走文件头("mcu_update.bin" 标识) + MD5 校验流程; 依赖 USB host MSC 与 MCU 升级模块
#if defined(MW_CHEERYUSB_ENABLE) && defined(MW_UART_MCU_UPDATE_ENABLE) && MW_UART_MCU_UPDATE_ENABLE
    #define MW_USB_MCU_UPDATE_ENABLE 1
#endif

///< USB 行车记录仪（DVR）协议与预览使能(依赖 MPP 解码/GE/显示)
#if defined(AIC_VE_DRV) && defined(AIC_GE_DRV) && defined(AIC_DE_DRV)
    #define ENABLE_BD_USB_DVR_FUNC 0
#endif

///< 看门狗使能（CAN/LVGL 心跳 + 独立喂狗线程）
#define MW_WDT_ENABLE 0

///< 声音: 提示音(报警 / 按键音) + 音量, 硬件是 sound0(片上 DSPK + 功放使能脚)。
///< 移植自 qiji-hmi 的 audio_manage。依赖 RT-Thread 音频组件(RT_USING_AUDIO), 没有的配置自动关闭;
///< PC 模拟器用 -DMW_AUDIO_ENABLE=1 打开(自带假声卡)
#ifndef MW_AUDIO_ENABLE
    #if defined(RT_USING_AUDIO)
        #define MW_AUDIO_ENABLE 1
    #else
        #define MW_AUDIO_ENABLE 0
    #endif
#endif
///< 按键音: 触摸 / 实体按键按下时响一声(80ms), 不打断报警音。不要的话置 0
#ifndef MW_AUDIO_KEYTONE_ENABLE
    #define MW_AUDIO_KEYTONE_ENABLE MW_AUDIO_ENABLE
#endif

#ifdef __cplusplus
}
#endif //__cplusplus

#endif // __DEV_CONFIG_H__