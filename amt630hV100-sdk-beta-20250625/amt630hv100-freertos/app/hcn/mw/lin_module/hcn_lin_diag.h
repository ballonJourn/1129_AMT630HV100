/**
*
* @file hcn_lin_diag.h
*
* @brief LIN诊断框架 - 帧/节点映射与错误上报接口(规范6.2/6.3/6.4),
*        DTC码待车和家诊断需求规范提供后填充
*
* @ingroup PackageName
*
* @date	2026/08/26
* @author och
*
*/
#ifndef __HCN_LIN_DIAG_H__
#define __HCN_LIN_DIAG_H__

#ifdef __cplusplus
extern "C" {
#endif

#include <stdint.h>
#include <stdbool.h>
#include "lin_module/hcn_lin.h"

#ifdef HCN_LIN_ENABLE

/**
 * @brief 表项无效哨兵(帧ID为6bit,0xFF表示占位符)
 */
#define LIN_DIAG_FRAME_INVALID  (0xFF)

/**
 * @brief 帧-节点-DTC映射表条目
 * @note  规范6.4.2:从节点发多条报文时主节点只监测一条(须经车和家同意)
 */
typedef struct {
    uint8_t     frame_id;    ///< 被监测帧ID(6bit)
    const char *node_name;   ///< 从节点名称(日志/排查用)
    uint32_t    dtc_code;    ///< 对应DTC码(待诊断需求规范定义)
} lin_node_map_t;

/**
 * @brief LIN错误上报入口(主节点调度任务调用,勿在其他上下文调用)
 *        - LIN_ERR_RESPONSE/LIN_ERR_SIGNAL: 定位对应节点上报/恢复该节点DTC
 *        - LIN_ERR_BUS: 网络级故障,对所有已映射节点上报/恢复
 * @param err 错误类型
 * @param frame_id 相关帧ID(LIN_ERR_BUS时忽略)
 * @param is_set 1=故障置位 0=故障恢复
 */
void lin_diag_err_notify(lin_err_e err, uint8_t frame_id, bool is_set);

/**
 * @brief 查询某帧所属节点是否处于故障状态
 * @return true=故障中 false=正常/帧未映射
 */
bool lin_diag_node_in_fault(uint8_t frame_id);

#endif ///< HCN_LIN_ENABLE

#ifdef __cplusplus
}
#endif

#endif ///< __HCN_LIN_DIAG_H__
