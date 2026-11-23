/**
*
* @file hcn_config.h
*
* @brief This message displayed in Doxygen Files index
*
* @ingroup PackageName
* (note: this needs exactly one @defgroup somewhere)
*
* @date	2025/08/27 14:57
* @author och
*
*/
#ifndef __HCN_CONFIG_H__
#define __HCN_CONFIG_H__

#ifdef __cplusplus
extern "C" {
#endif

#define HCN_SCREEN_ENABLE

/**
 * @brief 机型识别码(升级包防互刷)
 *        存于 update.bin 头部 reserved1 字段;0 = 本机不校验机型(通用)
 *        包内 reserved1 为 0 表示通用包,任何机型可升;非 0 必须与本机一致
 *        当前机型:骐骥,机器码 'QJ01' -> 小端 uint32 = 0x31304A51
 */
#define HCN_PRODUCT_ID		0x31304A51

/**
 * @brief 屏幕参数配置
 */

 ///< 屏幕类型
#define HCN_LCD_INTERFACE_TTL		(0)
#define HCN_LCD_INTERFACE_LVDS		(1)
#define HCN_LCD_INTERFACE_CPU		(2)
#define HCN_LCD_INTERFACE_MIPI		(3)

///< 屏幕分辨率
#define HCN_LCD_WIDTH	            1024
#define HCN_LCD_HEIGHT              600

///< 屏幕色深
#define HCN_LCD_BPP		            32
#define HCN_LCD_INTERFACE_TYPE		HCN_LCD_INTERFACE_LVDS

///< 屏幕参数配置
#define HCN_LCD_TIMING_VBP          23
#define HCN_LCD_TIMING_VFP		    12
#define HCN_LCD_TIMING_VSW	        2
#define HCN_LCD_TIMING_HBP          136
#define HCN_LCD_TIMING_HFP		    160
#define HCN_LCD_TIMING_HSW	        24
#define HCN_LCD_CLK_FREQ            52000000

///< 屏幕GPIO配置
#if HCN_LCD_INTERFACE_TYPE == HCN_LCD_INTERFACE_LVDS
#define HCN_LVDS_SCREEN_RST_GPIO    74
#define HCN_AVDD_PWM_CH             (2)
#define HCN_AVDD_EN_GPIO            (89)
#endif

///< 背光使能GPIO
#define HCN_LCD_BL_EN_GPIO          (86)

///< lcd屏幕供电,可控制屏幕显示
#define HCN_LCD_DISPLAY_EN_GPIO     (85)

///< 背光亮度控制使能
#define HCN_BL_PWM_ENABLE
#ifdef  HCN_BL_PWM_ENABLE
#define HCN_LCD_PWM_CH              (0)
#endif

///< OSD显示设置, UI显示大小
#define OSD_WIDTH      1024
#define OSD_HEIGHT     600

/**
 * @brief memory config 以FreeRTos + AWTK为例
 * ROM[5M] + RAM  的配置:amt630hv100-freertos\proj\amt630hv100_awtk.icf
 * Memory Regions-
 * define symbol __ICFEDIT_region_ROM_start__ = 0x20000080;
 * define symbol __ICFEDIT_region_ROM_end__   = 0x2063ffff;
 * define symbol __ICFEDIT_region_RAM_start__ = 0x20640000;
 * define symbol __ICFEDIT_region_RAM_end__   = 0x23ffffff;
 */
#define HCN_configTOTAL_HEAP_SIZE (( ( size_t ) ( (22.5) * 1024 * 1024) ) )
#define HCN_VG_HEAP_SIZE  ( (12) * 1024 * 1024)
#define HCN_AWTK_HEAP_SIZE ((20) * 1024 * 1024)

///< 背光亮度控制使能
#define HCN_BL_PWM_ENABLE

///< gpio灯光使能
//#define HCN_GPIO_LIGHT_ENABLE

///< 定义32MB spi nor flash使能
///< 骐骥项目不使用32MB,使用的是16MB,所以注释掉
//#define HCN_SPI_NOR_FLASH_32MB_ENABLE 

///< 胎压相关信息
#define HCN_TPMS_NONE        (0)
#define HCN_F433_TPMS_ENABLE (1)
#define HCN_BLE_TPMS_ENABLE  (2)
#define HCN_TPMS_TYPE        HCN_TPMS_NONE

///< wifi相关信息
#define HCN_WIFI_SUPPORT
#define HCN_WIFI_INIT_DELAY_ENABLE  ///< wifi初始化延时
#define WIFI_RESET_IO		(6)
#define WIFI_BT_PWR_GPIO    (7)

///< 蓝牙reset io
#define BT_RESET_IO        (46)
#define BT_UART_PORT       (1)  ///< bt通信串口号

///<用于解决蓝牙wifi 初始化不成功时 复位
#define WIFI_BT_SDO_CMD_GPIO   (20)
#define WIFI_BT_SDO_CLK_GPIO   (22)
#define WIFI_BT_SDO_D3_GPIO    (19)
#define WIFI_BT_SDO_D2_GPIO    (18)
#define WIFI_BT_SDO_D1_GPIO    (17)
#define WIFI_BT_SDO_D0_GPIO    (16)
#define WIFI_BT_UART_TX_GPIO   (41)
#define WIFI_BT_UART_RX_GPIO   (40)
#define WIFI_BT_UART1_CTS_GPIO (100)
#define WIFI_BT_UART1_RTS_GPIO (101)

///< 手机互联使能
#define HCN_CARLINK_ENABLE
#define HCN_LCD_EC_WIDTH        (1024)
#define HCN_LCD_EC_HEIGHT       (600)

///< 互联选型设置菜单项使能(仅控制设置菜单中"互联选型"项的显示与导航;
/// 关闭时菜单不显示该项,但CarPlay/亿连的互联与按键逻辑不受影响)
#define HCN_CARLINK_SWITCH_ENABLE

///< 天气功能使能
//#define HCN_CARLINK_WEATHER_ENABLE

///< 简易导航中的路口放大和车道引导图片使能
//#define HCN_CARLINK_ROAD_PIC_ENABLE

///< OTA功能
#ifdef HCN_SPI_NOR_FLASH_32MB_ENABLE
#define HCN_OTA_UPDATE_ENABLE
#endif

///< 音频管理使能(蓝牙音乐/通话下行、通话上行MIC、收音预留)
///< 出厂默认音量等级(0-100):用户调节后经 usr_param 掉电记忆,此值仅出厂态/参数异常时生效
#define HCN_AUDIO_DFL_VOLUME   (5)
///< 报警音/车辆提示音/按键音等 WAV 的固定音量格(0-40):不随用户音量调节,
///  抢占通道播放期整体切到此格(播完恢复), 混音通道按此格增益补偿(2026-11-20)
#define HCN_AUDIO_TONE_VOLUME  (5)
#define HCN_AUDIO_MANAGE_ENABLE
#ifdef HCN_AUDIO_MANAGE_ENABLE
///< 触摸/按键提示音(经混音叠加通道)使能; 关闭后触摸事件不播按键音(报警蜂鸣不受影响)
//#define HCN_AUDIO_KEYTONE_ENABLE
#define HCN_AUDIO_PA_AW88082   (1)
#define HCN_AUDIO_PA_AD82128B  (2)
///< 功放选型:AD82128B(寄存器表已按官方 Linux 驱动 v1.6.3 移植);回退 AW88082 改 HCN_AUDIO_PA_AW88082
#define HCN_AUDIO_PA_TYPE      HCN_AUDIO_PA_AD82128B

/* ES7243E 双 ADC 输入通道硬件切换(两颗同挂 i2c0/i2s0,由 GPIO 选择哪一颗的
 * 数据送到 SoC 采集):MIC 挂 i2c 0x10,收音挂 i2c 0x12;
 * I2S0 为采集<-ES7243E,I2S1 为播放->AD82128B */
#define HCN_AUDIO_ADC_MUX_GPIO      (99)     ///< I2S 输入源选择脚(已按原理图确认)
#define HCN_AUDIO_ADC_MUX_MIC       (1)      ///< 高电平:选 MIC 数据
#define HCN_AUDIO_ADC_MUX_RADIO     (0)      ///< 低电平:选收音数据
#define HCN_AUDIO_MUX_SETTLE_MS     (500)    ///< mux 切换后稳定延时(消抖,上限 1000ms)
#endif

#if HCN_AUDIO_PA_TYPE == HCN_AUDIO_PA_AW88082
///< AW功放供电
#define AW_88028_PWR_EN_GPIO   (23)
#else
///< AD82128B PD(掉电)引脚:datasheet pin12 PD 低有效(低=shutdown,高=工作,内部 100K 下拉),
///< 原理图网络名 MUTE 实接该 PD 脚 —— GPIO87 拉高上电,驱动 chip_init 内完成上电时序
#define AD82128B_PD_GPIO            (87)
#endif
///< CAN功能
#define CAN_MODULE_ENABLE
#define CAN_STB_GPIO        (58)
#define CAN_PWR_EN_GPIO     (24)

//#define DEBUG_CAN_INFO_ENABLE

///< BT_WIFI模块类型
#define FSC_BW121       (1)
#define GK_GOCRS440     (2)
#define BT_WIFI_MODULE_TYPE  GK_GOCRS440

///< KEY使能
//#define HCN_IO_KEY_ENABLE

//#define HCN_ADC_KEY_ENABLE   ///< ADC KEY使能

///< 手机互联名称信息配置
#define HCN_WIFI_NAME_FORMAT_ENABLE                 ///< hcn wifi名称格式化使能,否则使用默认名称
#define HCN_DEFAULT_AP_NAME             "ap63011"   ///< 默认wifi ap名称
#define HCN_CUSTOMER_NAME               "ZIP"       ///< 客户名称前缀，会改变
#define HCN_MANUFACTURER_NAME           "HCN"       ///< 制造商名称，固定不改变
#define HCN_CUSTOMER_AP_PASSWD          "88888888"  ///< wifi ap/p2p密码
#undef HCN_STRING_LOWER_ENABLE                      ///< 字符名称默认是大写

#define HCN_CARLINK_PROTOTYPE_MODE
#ifdef HCN_CARLINK_PROTOTYPE_MODE
#define HCN_CHINESE_UUID    "CARBITDC0D30226452"
#endif

///< 串口DVR使能
// #define HCN_UART_DVR_ENABLE
#ifdef HCN_UART_DVR_ENABLE
#define HCN_UART_DVR_PORT    (2)
#define HCN_UART_DVR_BAUDRATE (115200)
#endif

///< 串口通信使能,与MCU通信
#define HCN_UART_COMM_ENABLE
#ifdef HCN_UART_COMM_ENABLE
#define HCN_UART_MCU_PORT    (2)
#define HCN_UART_MCU_BAUDRATE (115200)
//#define UART_MCU_DATA_DEBUG  ///< 打开后打印每帧收发hex数据(仅调试用,严重影响吞吐)
#endif

///< mcu升级
#ifdef HCN_UART_COMM_ENABLE
#define HCN_UART_MCU_UPDATE_ENABLE
#define HCN_MCU_PROTOCOL_UPDATE_ENABLE  ///< 恒晨自身升级协议
//#define MCU_UPDATE_SIMULATE_ENABLE      ///< 模拟MCU升级
#endif

///< 串口收音协议使能(协议V1.1 4.7/5.6节,0x1801-0x180A/0x9401-0x9409)
#ifdef HCN_UART_COMM_ENABLE
#define HCN_UART_RADIO_ENABLE           ///< 收音协议总开关
//#define HCN_UART_RADIO_RDS_ENABLE     ///< RDS子协议(0x1804-0x180A/0x9408-0x9409),暂不使用
#endif

///< 里程保养使能
#define HCN_MILEAGE_MAINTENCE_ENABLE

///< 倒车使能
#define HCN_CARBACK_SUPPORT_ENABLE
#ifdef HCN_CARBACK_SUPPORT_ENABLE
#define HCN_CARBACK_OUT_X   (0)
#define HCN_CARBACK_OUT_Y   (0)
#define HCN_CARBACK_OUT_W   (HCN_LCD_WIDTH)
#define HCN_CARBACK_OUT_H   (HCN_LCD_HEIGHT - HCN_CARBACK_OUT_Y)
#endif
///< 光感使能
#define HCN_ADC_LIGHT_SENSOR_ENABLE

///< SOC IGN 使能
//#define HCN_SOC_IGN_ENABLE

///< 关机动画使能
//#define HCN_SHUTDOWN_ANIM_ENABLE

///< nor flash参数配置
#define HCN_NOR_FLASH_PARAM_ENABLE

#ifdef HCN_NOR_FLASH_PARAM_ENABLE
#define PARAM_WEAR_LEVEL_ENABLE     ///< 磨损均衡使能
#endif

///< use flash db
//#define HCN_USE_FLASH_DB_ENABLE

///< I2C 调试命令 (i2c scan/probe/rd, 注册到 FreeRTOS+CLI, 用于确认从机地址如 gt9xx 0x5D)
#define HCN_I2C_DEBUG_ENABLE

#ifdef HCN_AUDIO_MANAGE_ENABLE
///< AD82128B 功放调试命令 (ad82128 dump, 注册到 FreeRTOS+CLI, 回读功放关键状态寄存器)
#define HCN_AD82128_DEBUG_ENABLE
#endif

///< 双路音频抓盘 (audio dump <sec>: ES7243E 采集原始 + 投放功放 PCM → /usb/*.wav, FM 失真排查)
#define HCN_AUDIO_DUMP_ENABLE

///< UI 卡死诊断(音量滑条拖动后触摸无响应定位): 主循环逐段计时+2s 心跳,
///  复现时看 [UI-HB](主循环心跳)/[UI-DIAG](卡点段)。定位后可关。
#define HCN_UI_HANG_DIAG

///< 毫米波雷达使能 (BSD/CVW/RCW)
//#define HCN_MMWAVE_RADAR_ENABLE
#ifdef HCN_MMWAVE_RADAR_ENABLE
#define HCN_UART_RADAR_PORT      (3)        ///< 毫米波雷达串口号 UART3
#define HCN_UART_RADAR_BAUDRATE  (115200)   ///< 波特率115200
#endif


///< UDS诊断功能(见《骐骥_UDSOnCAN诊断需求规范V1.0》,ISO 14229/15765)
///< 依赖CAN模块:请求帧由can_module分发,初始化亦由can_module_init调用
#define HCN_UDS_ENABLE
#ifdef HCN_UDS_ENABLE
#define HCN_UDS_CAN_ID_REQ    (0x7E0)   ///< 诊断请求物理ID(TODO 按骐骥诊断数据库调整)
#define HCN_UDS_CAN_ID_RSP    (0x7E8)   ///< 诊断响应物理ID(TODO 同上,须与请求ID成对配置)
#define HCN_UDS_CAN_ID_FUNC   (0x7DF)   ///< 功能寻址请求ID(规范2.1)
#define HCN_UDS_TP_BS         (8)       ///< 流控块大小(规范表8)
#define HCN_UDS_S3SERVER_MS   (5000)    ///< S3server会话超时ms(规范表11)
#define HCN_UDS_SEC_MAX_FAIL  (3)       ///< 安全访问连续失败锁定阈值(规范2.3.2)
#define HCN_UDS_SEC_LOCK_MS   (10000)   ///< 安全访问失败锁定时长ms

///< UDS板载自测(见 plan.md):CLI 命令 `uds selftest` 触发,免CAN工具全自动跑L1~L4
///< 交付前请注释掉(开启后TP发送路径多一次钩子判断;不运行自测时行为不变)
#define HCN_UDS_SELF_TEST
#endif
///< LIN总线功能(主节点,见《骐骥_LIN总线通信需求规范_V1.0》)
///< 注意:与毫米波雷达共用UART3,两者不可同时开启
#define HCN_LIN_ENABLE

///< CAN接收调试:CAN_RX_DEBUG打开时,can_recv_msg_process每条接收帧打印
///< "can rx id=0x.. dlc=.. data=.."(含UDS诊断请求帧)。高帧率下刷屏并拖慢RX处理,仅短时调试用。
//#define CAN_RX_DEBUG
#ifdef HCN_LIN_ENABLE
#define HCN_LIN_PORT        (3)       ///< LIN串口号 UART3
#define HCN_LIN_BAUDRATE    (19200)   ///< 标称波特率(规范2.1,兼容9600/4800/2400)

///< LIN软件注入测试(CLI `lin` 命令):跳过 lin_module_init 不起 master 任务/不碰 UART3,
///< 构造 SWB_01(0x31) 数据场直接喂 lin_sig_rx_process,验证信号解码→key识别→事件分发全链路。
///< 纯软件注入闭环时开启;真实总线/串口板从节点测试时注释(让 lin_module_init 起 master)
//#define HCN_LIN_DEBUG_ENABLE

///< LIN USB串口板模拟联调:PC侧USB CDC+python往返延迟40~100ms,远超20ms响应窗口,
///< 打开后响应超时放宽至150ms/调度时隙放宽至200ms,消除DTC抖动;接真实LIN收发器勿开
//#define HCN_LIN_USB_SIM_DEBUG
#endif

///< LIN方向盘按键事件接入统一按键通路(send_key_event/key_event_e短/长按事件),
///< 短按=松手未触发长按,长按=按住达到LIN_KEY_LONG_PRESS_TIME(2000ms),
///< 阈值宏见 key_module/hcn_lin_key.h
#ifdef HCN_LIN_ENABLE
#define HCN_LIN_KEY_EVENT_ENABLE
#endif

///< 消费vehicle_param告警信号,表驱动产出{指示灯,蜂鸣WAV,消息/操作/紧急弹窗}
///< 经alarm_sinks_t回调下发;蜂鸣WAV随UI资源打包,播放依赖audio_manage
#define HCN_ALARM_MANAGE_ENABLE

#ifdef __cplusplus
}
#endif //__cplusplus

#endif // __HCN_CONFIG_H__
