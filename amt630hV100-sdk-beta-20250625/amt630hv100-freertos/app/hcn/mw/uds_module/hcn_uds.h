/**
*
* @file hcn_uds.h
*
* @brief 轻量级UDS诊断框架(仪表裁剪版) - 见《骐骥_UDSOnCAN诊断需求规范_V1.0》
*        基于 ISO 14229-1 / ISO 15765-2,常规寻址(11bit),仪表作UDS服务器
*
* 裁剪决策(仪表定位):
*   - 仅 默认(0x01)/扩展(0x03) 两种会话;编程会话裁掉(固件升级走update.img/OTA)
*   - 安全访问仅级别1(0x01/0x02子功能)
*   - 34/36/37编程下载链/2A周期读/2C动态DID/31例程 均不实现
*
* 文件构成(本目录):
*   hcn_uds_tp.c    ISO-TP收发(收:SF/FF/CF重组;发:非阻塞状态机)
*   hcn_uds_dcm.c   会话/S3/安全访问/表驱动服务分发/DID表
*   hcn_uds_dtc.c   DTC存储(3字节DTC+8bit状态字节,容量10条)
*
* 运行模型:无新增任务/零动态分配。uds_can_rx_feed()挂在can_recv_msg_process
*          头部;uds_poll()挂在can_rxdemo_thread主循环(约10ms节拍)推进
*          发送状态机与S3/N_Cr超时
*
* @date	2026/08/26
* @author	och
*
*/
#ifndef __HCN_UDS_H__
#define __HCN_UDS_H__

#ifdef __cplusplus
extern "C" {
#endif

#include <stdint.h>
#include <stdbool.h>
#include "FreeRTOS.h"
#include "semphr.h"   ///< can.h使用了Semaphore/Queue句柄但非自包含,须先引入
#include "can.h"

///< 报文缓冲上限(仪表最长报文:2E写VIN约20B/22多DID响应<100B,256余量充足)
#define UDS_BUF_MAX       (256)

/* ============================ DTC接口(供外部模块上报) ============================ */

///< DTC存储容量(规范3.1:非易失存储不少于10条)
#define UDS_DTC_STORE_MAX   (10)

///< 故障状态字节位定义(规范3.2.2)
#define UDS_DTC_ST_TEST_FAILED               (1u << 0)  ///< 当前故障
#define UDS_DTC_ST_TEST_FAILED_THIS_CYCLE    (1u << 1)  ///< 本操作周期曾故障
#define UDS_DTC_ST_PENDING                   (1u << 2)  ///< 待定故障
#define UDS_DTC_ST_CONFIRMED                 (1u << 3)  ///< 确认故障(历史)
#define UDS_DTC_ST_NOT_COMPLETED_SINCE_CLEAR (1u << 4)  ///< 清除后未完成自检
#define UDS_DTC_ST_FAILED_SINCE_CLEAR        (1u << 5)  ///< 清除后曾故障
#define UDS_DTC_ST_RESULT_NOT_VALID          (1u << 6)  ///< 结果无效
#define UDS_DTC_ST_WARNING_INDICATOR         (1u << 7)  ///< 警告指示请求
#define UDS_DTC_ST_AVAIL_MASK                (0xFFu)    ///< 支持的状态位掩码

///< 常用DTC码(规范附录C,3字节码左移8bit存放,如U1203 -> 0x00D20300)
#define UDS_DTC_LIN_NO_COMM      (0x00D20300u)  ///< U1203 LIN网络上无通信
#define UDS_DTC_CAN_NO_COMM      (0x00D20400u)  ///< U1204 CAN网络上无通信

/**
 * @brief 故障状态上报(lin_module/uart_communicate等诊断源调用)
 * @param dtc 3字节DTC码(如 UDS_DTC_LIN_NO_COMM)
 * @param failed true=故障出现 false=故障恢复
 * @note 恢复仅清当前故障位,confirmed历史位保留至14h清除
 */
void uds_dtc_report(uint32_t dtc, bool failed);

/* ============================ 模块接口(can_module调用) ============================ */

/**
 * @brief UDS模块初始化(由can_module_init调用,CAN句柄不可二次打开)
 * @return 0成功,负值失败
 */
int uds_module_init(CanPort_t *cap);

/**
 * @brief CAN帧分发挂接(由can_recv_msg_process头部调用)
 * @return true=诊断帧已消费,不再走应用报文解析
 */
bool uds_can_rx_feed(CanMsg *pMsg);

/**
 * @brief 周期推进(由can_rxdemo_thread主循环调用,约10ms节拍):
 *        TP发送状态机/S3server超时/TP接收N_Cr超时
 */
void uds_poll(void);

/* ==================== 内部接口(uds_module各文件间,外部勿用) ==================== */

///< TP层完整报文上抛回调(can rx任务上下文)
typedef void (*uds_tp_ind_t)(const uint8_t *data, uint16_t len, bool is_func);

///< TP层初始化(uds_module_init内部调用)
void uds_tp_init(uds_tp_ind_t ind, CanPort_t *cap);

///< TP层周期推进(TX状态机/RX超时,uds_poll内部调用)
void uds_tp_poll(void);

///< DCM层周期推进(S3server超时,uds_poll内部调用)
void uds_dcm_poll(void);

/**
 * @brief 请求响应发送(非阻塞启动:SF直发,FF发首帧后由poll状态机续发)
 * @return false=上一响应尚未发完(新响应被丢弃)
 */
bool uds_tp_tx_req(const uint8_t *data, uint16_t len);

///< TP响应发送是否仍在进行(新请求到达时应丢弃并记日志)
bool uds_tp_tx_busy(void);

///< DCM请求分发入口(TP重组完成后回调,can rx任务上下文)
void uds_dcm_dispatch(const uint8_t *req, uint16_t len, bool is_func);

///< DTC存储内部接口(0x14/0x19/0x85服务用)
uint8_t uds_dtc_count(void);
bool uds_dtc_get_entry(uint8_t index, uint32_t *dtc, uint8_t *status);
bool uds_dtc_clear(uint32_t group);   ///< 0xFFFFFF=全部,否则按高16bit组匹配
void uds_dtc_set_ctrl(bool on);       ///< 85服务:false=冻结状态更新

#ifdef HCN_UDS_SELF_TEST
/**
 * @brief TP发帧捕获钩子(自测专用,由 hcn_uds_tp.c 的 tp_send_raw 调用)
 * @return true=帧被自测模块吸收(不上总线) false=非自测状态,正常发帧
 * @note 与 uds_selftest_init/uds_selftest_gate 配对,交付前关闭 HCN_UDS_SELF_TEST
 */
bool uds_selftest_absorb(CanMsg *msg);

///< 自测用:取CAN句柄(恢复模块初始状态用)
CanPort_t *uds_selftest_get_cap(void);

///< 自测用:清空DTC内存表并复位冻结控制(测试用例DTC前置)
void uds_dtc_reset_all(void);

///< 自测初始化:注册FreeRTOS CLI命令(由 hcn_mw_init 调用,仅自测宏下)
void uds_selftest_init(void);
#endif /* HCN_UDS_SELF_TEST */

#ifdef __cplusplus
}
#endif //__cplusplus

#endif // __HCN_UDS_H__
