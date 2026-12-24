#ifndef __MW_UART_COMMON_H__
#define __MW_UART_COMMON_H__

#ifdef __cplusplus
extern "C" {
#endif

#include <stdint.h>
#include <stdbool.h>
#include <rtthread.h>
#include "dev_config.h"

#ifdef MW_UART_COMM_ENABLE

/**
 * @brief MCU 通信串口设备名(RT-Thread 串口设备)
 * @note  板级引脚见 target/d21x/d211dbv-nor/pinmux.c, defconfig 需同时开对应 UART
 */
#define MW_UART_MCU_PORT_NAME   ("uart3")

/**
 * @brief MCU 通信串口索引(与 MW_UART_MCU_PORT_NAME 对应)
 * @note  RT_SERIAL_CONFIG_DEFAULT 的 uart_index 默认 0x0F(15), 而
 *        RT_DEVICE_CTRL_CONFIG 会整体覆盖驱动注册的 config, 不改回索引
 *        会导致 drv_uart_configure 报 "index parameter error(15)"、open 失败
 */
#define MW_UART_MCU_PORT_INDEX  (3)

/**
 * @brief MCU 通信波特率
 */
#define MW_UART_MCU_BAUDRATE    (115200)

/**
 * @brief 串口发送消息队列长度
 */
#define UART_MCU_QUEUE_LEN (32)

/**
 * @brief 串口接收解析消息队列长度
 * 高密集周期数据(如10ms周期)下需留足缓冲,队列满则丢弃最新消息
 */
#define UART_MCU_RX_QUEUE_LEN (32)

/**
 * @brief MCU消息静态池大小
 * 收发共用,替代每帧动态分配/释放,避免堆碎片和分配开销
 */
#define UART_MCU_MSG_POOL_SIZE (64)

/**
 * @brief 串口线程优先级(RT-Thread: 数值越小优先级越高)
 * RX组包线程需高于解析/发送线程,保证及时从驱动环形缓冲取数防止溢出丢字节
 */
#define UART_MCU_RX_TASK_PRIORITY    (14)
#define UART_MCU_PARSE_TASK_PRIORITY (16)
#define UART_MCU_TX_TASK_PRIORITY    (16)

/**
 * @brief 串口线程栈大小(字节, RV64 指针 8 字节较宽, 从宽配置)
 */
#define UART_MCU_RX_TASK_STACK    (4096)
#define UART_MCU_PARSE_TASK_STACK (4096)
#define UART_MCU_TX_TASK_STACK    (2048)

/**
 * @brief 通信协议最大最小长度
 */
#define UART_MCU_MSG_MAX_LEN (260)
#define UART_MCU_MSG_MIN_LEN (10)

/**
 * @brief 通信协议命令字地址
 */
#define UART_MCU_CMD_L_ADDR (4)
#define UART_MCU_CMD_H_ADDR (5)

/**
 * @brief 通信协议数据长度地址
 */
#define UART_MCU_DATA_LEN_L_ADDR (6)
#define UART_MCU_DATA_LEN_H_ADDR (7)

/**
 * @brief 通信协议头尾定义
 */
#define UART_MCU_MSG_HEAD_1 (0x24)  ///< $
#define UART_MCU_MSG_HEAD_2 (0x24)  ///< $
#define UART_MCU_MSG_TAIL   (0x23)  ///< #

/**
 * @brief 通用命令范围
 * 命令范围: 0x0000-0x0400
 */
#define UART_MCU_NORMAL_START_CMD (0x0000)
#define UART_MCU_NORMAL_END_CMD (0x0400)

/**
 * @brief 定时命令范围
 * 命令范围: 0x0401-0x0800
 */
#define UART_MCU_TIMING_START_CMD (0x0401)
#define UART_MCU_TIMING_END_CMD (0x0800)

/**
 * @brief MCU升级命令范围
 * 命令范围: 0x1001-0x1400
 */
#define UART_MCU_UPDATE_STAT_CMD (0x1001)
#define UART_MCU_UPDATE_END_CMD (0x1400)

/**
 * @brief SOC端请求和回复命令范围
 * 命令范围: 0x8000--0x8400
 */
#define UART_MCU_SOC_REQ_START_CMD (0x8000)
#define UART_MCU_SOC_REQ_END_CMD (0x8400)

/**
 * @brief SOC端命令定义
 */
#define UART_MCU_CMD_SHAKE_HANDS (0x8000)
#define UART_MCU_CMD_ACK_SHAKE_HANDS (0x0001)

#define UART_MCU_CMD_SET_TIME (0x8001)
#define UART_MCU_CMD_ACK_SET_TIME (0x0402)

#define UART_MCU_CMD_START_RECORD (0x8802)
#define UART_MCU_CMD_ACK_START_RECORD (0x8802)

#define UART_MCU_CMD_STOP_RECORD (0x8803)
#define UART_MCU_CMD_ACK_STOP_RECORD (0x8803)

#define UART_MCU_CMD_SHUTDOWN (0x8003)
#define UART_MCU_CMD_ACK_SHUTDOWN (0x0004)

#define UART_MCU_CMD_REQ_VER (0x8004)
#define UART_MCU_CMD_CHECKSELF (0x8005)
#define UART_MCU_CMD_CTRL_SYSTEM_MODE (0x8006)
#define UART_MCU_CMD_CLAER_SUB_MILEAGE (0x8007)
#define UART_MCU_CMD_CLAER_EEPROM (0x8008)
#define UART_MCU_CMD_AC_MODE (0x8009) ///< 0x8009 soc端发送ac模式给mcu

#define UART_MCU_CMD_SET_ODO_DATA (0x9002)
#define UART_MCU_CMD_REQUEST_ODO_DATA (0x9003)

#define UART_MCU_CMD_SET_TRIP_A_DATA (0x9004)
#define UART_MCU_CMD_SET_TRIP_B_DATA (0x9005)

#define UART_MCU_CMD_REQUEST_TRIP_DATA (0x9006)

/**
 * @brief MCU上报车辆信息相关命令
 */
#define UART_MCU_CMD_ACC_STATE (0x0002)
#define UART_MCU_CMD_VEHICLE_INFO (0x0003)

#define UART_MCU_CMD_VER_INFO (0x0006)
#define UART_MCU_CMD_ODO_INFO (0x0008)
#define UART_MCU_CMD_TRIP_INFO (0x0009)
#define UART_MCU_CMD_RPM_AND_SPEED (0x000A)
#define UART_MCU_CMD_VEHICLE_INFO1 (0x000B)
#define UART_MCU_CMD_GEAR_INFO (0x000C)
#define UART_MCU_CMD_KEY_STATE (0x000D)
#define UART_MCU_CMD_START_SRC (0x000E)
#define UART_MCU_CMD_VEH_LIGHT_INFO (0x000F)
#define UART_MCU_CMD_ABS_INFO (0x0010)
#define UART_MCU_CMD_TORQUE_INFO (0x0011)
#define UART_MCU_CMD_BLW_PLAY_STATE (0x0012)

/**
 * @brief 时间设置相关命令
 */
#define UART_MCU_CMD_REPORT_TIME_INFO (0x0401)
#define UART_MCU_CMD_ACK_TIME_SET (0x0402)

/**
 * @brief MCU升级相关命令
 */
#define UART_CONTINUE_UPDATE_MCU_CMD (0x1001)
#define UART_RESEND_MCU_MSG_CMD (0x1002)
#define UART_UPDATE_MCU_AGAIN_CMD (0x1003)

/**
 * @brief 收音协议命令范围
 * 命令范围: 0x1801-0x1C00
 */
#define UART_MCU_RADIO_START_CMD (0x1801)
#define UART_MCU_RADIO_END_CMD (0x1C00)

/**
 * @brief MCU上报收音信息命令(0x1801-0x180A)
 */
#define UART_MCU_CMD_RADIO_TUNER_INFO (0x1801)
#define UART_MCU_CMD_RADIO_PRESET_INFO (0x1802)
#define UART_MCU_CMD_RADIO_RANGE_INFO (0x1803)

///< RDS上报命令(0x1804-0x180A),受MW_UART_RADIO_RDS_ENABLE控制
#define UART_MCU_CMD_RADIO_RDS_SETTING (0x1804)
#define UART_MCU_CMD_RADIO_RDS_PTY (0x1805)
#define UART_MCU_CMD_RADIO_RDS_PS (0x1806)
#define UART_MCU_CMD_RADIO_RDS_PI (0x1807)
#define UART_MCU_CMD_RADIO_RDS_RT (0x1808)
#define UART_MCU_CMD_RADIO_RDS_CT (0x1809)
#define UART_MCU_CMD_RADIO_RDS_INFO (0x180A)

/**
 * @brief SOC端收音控制命令(0x9401-0x9409)
 */
#define UART_MCU_CMD_RADIO_SET_FREQ (0x9401)
#define UART_MCU_CMD_RADIO_TS_EVENT (0x9402)
#define UART_MCU_CMD_RADIO_SAVE_PRESET (0x9403)
#define UART_MCU_CMD_RADIO_LOAD_PRESET (0x9404)
#define UART_MCU_CMD_RADIO_GET_TUNER (0x9405)
#define UART_MCU_CMD_RADIO_GET_PRESET (0x9406)
#define UART_MCU_CMD_RADIO_GET_RANGE (0x9407)

///< RDS设置命令(0x9408-0x9409),受MW_UART_RADIO_RDS_ENABLE控制
#define UART_MCU_CMD_RADIO_SET_RDS (0x9408)
#define UART_MCU_CMD_RADIO_GET_RDS (0x9409)

/**
 * @brief 日期时间结构(MCU上报/下发时间用, 替代原工程 rtc.h 的 SystemTime_t)
 */
typedef struct {
    int tm_year;    ///< 年(完整年份, 如2026)
    int tm_mon;     ///< 月 1-12
    int tm_mday;    ///< 日 1-31
    int tm_hour;    ///< 时 0-23
    int tm_min;     ///< 分 0-59
    int tm_sec;     ///< 秒 0-59
} SystemTime_t;

/**
 * @brief MCU消息结构体
 */
typedef struct {
    uint8_t buffer[UART_MCU_MSG_MAX_LEN];
} mw_mcu_msg_t;

/**
 * @brief CRC(BCC)计算校验和
 * @param  buffer 数据缓冲区
 * @return 校验和
 */
uint8_t uart_mcu_calc_crc(uint8_t *buffer);

/**
 * @brief  从MCU消息静态池分配一条消息
 * @param  none
 * @return 成功返回消息指针,池耗尽返回NULL
 */
mw_mcu_msg_t *mcu_msg_pool_alloc(void);

/**
 * @brief  归还消息到静态池
 * @param  msg 消息指针
 * @return none
 */
void mcu_msg_pool_free(mw_mcu_msg_t *msg);

/**
 * @brief  按超时时间从串口设备读取数据(轮询实现)
 * @param  dev     串口设备句柄
 * @param  buf     接收缓冲
 * @param  len     期望读取长度
 * @param  timeout_ms 超时时间(毫秒)
 * @return 实际读取字节数(可能小于len, 超时返回已读到的部分)
 */
rt_size_t uart_read_timeout(rt_device_t dev, uint8_t *buf, rt_size_t len,
                            int timeout_ms);

/**
 * @brief  初始化MCU串口通信
 * @param  none
 * @return 0:成功 -1:失败
 */
int uart_mcu_init(void);

#endif

#ifdef __cplusplus
}
#endif //__cplusplus

#endif // __MW_UART_COMMON_H__
