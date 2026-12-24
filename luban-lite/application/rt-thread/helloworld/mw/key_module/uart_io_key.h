#ifndef __UART_IO_KEY_H__
#define __UART_IO_KEY_H__

#ifdef __cplusplus
extern "C" {
#endif

#include <stdint.h>
#include "dev_config.h"

#if defined(MW_UART_COMM_ENABLE) && MW_UART_IO_KEY_ENABLE

///< 0x000D 命令数据长度(字节)
#define UART_IO_KEY_DATA_LEN (4)

///< 0x000D 命令数据字节顺序(up,mode,set,back), 每字节: 0=松开 1=按下
#define UART_IO_KEY_IDX_UP   (0)  ///< 上键
#define UART_IO_KEY_IDX_MODE (1)  ///< mode 键(下键)
#define UART_IO_KEY_IDX_SET  (2)  ///< set 键(确定键)
#define UART_IO_KEY_IDX_BACK (3)  ///< 返回键

///< 按键状态消息队列长度(50ms 周期上报, 16 条约 800ms 缓冲)
#define UART_IO_KEY_QUEUE_LEN (16)

///< 按键处理线程栈大小与优先级(与 gpio_key/can_key 一致)
#define UART_IO_KEY_TASK_STACK    (2048)
#define UART_IO_KEY_TASK_PRIORITY (20)

/**
 * @brief  串口按键模块初始化: 创建消息队列与按键处理线程
 * @param  none
 * @return 0:成功 -1:失败
 */
int uart_io_key_init(void);

/**
 * @brief  投递一帧 0x000D 按键状态数据到按键处理线程(不阻塞串口解析线程)
 * @param  key_data 指向命令数据区(帧内偏移 8)
 * @param  len      命令数据长度, 需 >= UART_IO_KEY_DATA_LEN
 * @return none
 */
void uart_io_key_add_task(const uint8_t *key_data, uint16_t len);

#endif

#ifdef __cplusplus
}
#endif

#endif /* __UART_IO_KEY_H__ */