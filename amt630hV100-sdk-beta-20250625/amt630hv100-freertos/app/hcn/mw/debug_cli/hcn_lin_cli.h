/**
 * @file hcn_lin_cli.h
 * @brief LIN 软件注入调试命令 - 注册到 FreeRTOS+CLI 框架
 *
 * 构造 SWB_01(0x31) 数据场直接喂 lin_sig_rx_process(),无需 LIN 总线硬件,
 * 跑通"信号解码→key识别→事件分发"全链路。需 HCN_LIN_DEBUG_ENABLE。
 *
 * 支持命令(串口终端输入):
 *   lin raw on|off        注册/卸载 slot4 日志回调,打印 [linkey] 事件
 *   lin inject <key>       构造 SWB_01 帧,指定按键 2bit 置 1 后注入信号层
 *   lin release           注入全 0 帧,触发所有按下键的 RELEASE
 *   lin sig <id> <val>     跳过解码,直接喂 hcn_lin_key_on_signal()
 *   lin frame <8 hex>      喂任意 8 字节 0x31 帧
 *   lin state              打印 key 框架各键 pressed/toggle 状态
 *
 * @date 2026/09/16
 */
#ifndef __HCN_LIN_CLI_H__
#define __HCN_LIN_CLI_H__

#ifdef __cplusplus
extern "C" {
#endif

#include "config/hcn_config.h"

#ifdef HCN_LIN_DEBUG_ENABLE

/**
 * @brief 注册 LIN 软件注入调试命令到 FreeRTOS+CLI
 * @return 0:成功
 */
int hcn_lin_cli_init(void);

#endif /* HCN_LIN_DEBUG_ENABLE */

#ifdef __cplusplus
}
#endif

#endif /* __HCN_LIN_CLI_H__ */
