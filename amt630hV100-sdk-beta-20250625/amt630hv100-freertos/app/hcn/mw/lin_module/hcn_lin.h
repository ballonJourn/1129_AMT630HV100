/**
*
* @file hcn_lin.h
*
* @brief LIN主节点模块 - 基于《骐骥_LIN总线通信需求规范_V1.0》
*        物理层UART3 19200bps,数据链路层无条件帧+诊断帧,
*        应用层调度表轮询,网络管理睡眠/唤醒
*
* @ingroup PackageName
*
* @date	2026/08/26
* @author och
*
*/
#ifndef __HCN_LIN_H__
#define __HCN_LIN_H__

#ifdef __cplusplus
extern "C" {
#endif

#include <stdint.h>
#include <stdbool.h>
#include "config/hcn_config.h"

#ifdef HCN_LIN_ENABLE

/**
 * @brief LIN帧数据场最大长度
 */
#define LIN_FRAME_DATA_MAX  (8)

/**
 * @brief LIN报文标识符(6bit)及诊断帧ID
 */
#define LIN_FRAM_ID_MASK    (0x3F)
#define LIN_FRAM_ID_MASTER_REQ (0x3C)  ///< 诊断主请求帧
#define LIN_FRAM_ID_SLAVE_RSP  (0x3D)  ///< 诊断从响应帧
#define LIN_FRAM_ID_SLEEP      (LIN_FRAM_ID_MASTER_REQ)

/**
 * @brief 调度表无效哨兵:帧ID为6bit,0xFF表示占位符(矩阵提供前的空表)
 */
#define LIN_SCHED_FRAME_INVALID  (0xFF)

/**
 * @brief 响应场方向
 */
typedef enum {
    LIN_DIR_MASTER_TX = 0,  ///< 主节点发送响应场(主发帧)
    LIN_DIR_SLAVE_RX  = 1,  ///< 从节点发送响应场,主节点接收(从发帧)
} lin_dir_e;

/**
 * @brief 调度表条目,帧时隙须为基时整数倍
 */
typedef struct {
    uint8_t  frame_id;   ///< 报文标识符(6bit,不带奇偶位)
    uint8_t  len;        ///< 数据场长度1-8
    uint8_t  dir;        ///< 响应场方向 @ref lin_dir_e
    uint16_t slot_ms;    ///< 帧时隙ms(含本帧占用时间,为基时整数倍)
} lin_sched_entry_t;

/**
 * @brief 从发帧接收回调(调度任务上下文,勿阻塞)
 * @param frame_id 报文标识符(6bit)
 * @param data 数据场指针(回调返回后失效)
 * @param len 数据场长度
 */
typedef void (*lin_rx_cb_t)(uint8_t frame_id, const uint8_t *data, uint8_t len);

/**
 * @brief 错误类型回调
 */
typedef enum {
    LIN_ERR_RESPONSE = 0,   ///< 从节点响应场校验失败/超时(连续4次报DTC,见规范6.2)
    LIN_ERR_BUS      = 1,   ///< 网络无通信(3.5倍调度周期无成功接收,见规范6.4)
    LIN_ERR_SIGNAL   = 2,   ///< 信号无效值连续4次(见规范6.3,可选监测)
} lin_err_e;

/**
 * @brief 错误回调(调度任务上下文,勿阻塞)
 * @param err 错误类型
 * @param frame_id 相关帧ID(LIN_ERR_BUS时为0)
 * @param is_set 1=故障置位 0=故障恢复
 */
typedef void (*lin_err_cb_t)(lin_err_e err, uint8_t frame_id, bool is_set);

/**
 * @brief LIN模块初始化并启动调度任务
 * @return 0成功 -1失败
 */
int lin_module_init(void);

/**
 * @brief 注册从发帧接收回调(信号落地之后调用,收到的是原始数据场)
 */
void lin_register_rx_cb(lin_rx_cb_t cb);

/**
 * @brief 注册错误回调(诊断层上报之后调用)
 */
void lin_register_err_cb(lin_err_cb_t cb);

/**
 * @brief 设置主发帧数据场(下一调度周期生效,直接覆写整帧)
 * @param frame_id 主发帧ID(须在调度表中)
 * @param data 数据场
 * @param len 长度(超出调度表定义长度将被截断)
 * @return 0成功 -1帧不在调度表/参数错误
 */
int lin_set_tx_data(uint8_t frame_id, const uint8_t *data, uint8_t len);

/**
 * @brief 按信号方式设置主发帧数据(与lin_set_tx_data二选一)
 * @param frame_id 主发帧ID
 * @param start_bit 起始位(Intel Standard位序)
 * @param bit_len 位宽
 * @param val 原始值
 * @return 0成功 -1帧不在调度表
 */
int lin_set_tx_sig(uint8_t frame_id, uint16_t start_bit, uint8_t bit_len, uint32_t val);

/**
 * @brief 暂停调度(不影响总线睡眠状态)
 * @return 0成功 -1未初始化
 */
int lin_master_stop(void);

/**
 * @brief 恢复调度
 * @return 0成功 -1未初始化/睡眠态
 */
int lin_master_start(void);

/**
 * @brief 发送睡眠命令(Go-to-Sleep,0x3C)并停止调度
 * @return 0成功 -1失败
 */
int lin_goto_sleep(void);

/**
 * @brief 发送唤醒信号(500us显性+150ms静默)并恢复调度
 * @return 0成功 -1失败
 */
int lin_wakeup(void);

/**
 * @brief 网络是否处于唤醒(运行)状态
 */
bool lin_is_awake(void);

#endif ///< HCN_LIN_ENABLE

#ifdef __cplusplus
}
#endif

#endif ///< __HCN_LIN_H__
