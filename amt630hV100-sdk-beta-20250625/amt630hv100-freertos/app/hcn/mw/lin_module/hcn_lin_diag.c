/**
*
* @file hcn_lin_diag.c
*
* @brief LIN诊断框架实现 - 帧到节点/DTC映射与故障状态维护,
*        DTC存储接入点为lin_dtc_report(已接UDS诊断上报)
*
* @ingroup PackageName
*
* @date	2026/08/26
* @author och
*
*/

#include "log/hcn_log.h"
#include "lin_module/hcn_lin_diag.h"

#ifdef HCN_UDS_ENABLE
#include "uds_module/hcn_uds.h"
#endif

#ifdef HCN_LIN_ENABLE

/**
 * @brief 帧-节点-DTC映射表(每个被监测从节点一条)
 * @note  依据《S01 LIN communication LDF_V1.0_20240620_Release》:
 *        唯一从节点SWB(方向盘,帧SWB_01=0x31);
 *        DTC码待《骐骥_UDSOnCAN诊断需求规范》提供后填充,0=仅状态跟踪不上报UDS
 */
static const lin_node_map_t g_lin_node_map[] = {
    {.frame_id = 0x31, .node_name = "swb", .dtc_code = 0},
};

#define LIN_NODE_MAP_LEN  (sizeof(g_lin_node_map) / sizeof(g_lin_node_map[0]))

///< 节点故障状态(与g_lin_node_map一一对应,按位记录各错误源)
static uint8_t s_node_fault[LIN_NODE_MAP_LEN];

///< 网络级DTC(U1203)上报悬挂跟踪:BUS置位上报后,若恢复由其它错误源的clear触发
///< (BUS位已先清),该clear路径不上报UDS,此标志保证节点全恢复时统一清除,
///< 避免U1203悬挂至下个故障周期
static bool s_node_uds_reported[LIN_NODE_MAP_LEN];

///< 错误源到故障位掩码
#define LIN_FAULT_BIT_RESPONSE   (1 << 0)
#define LIN_FAULT_BIT_SIGNAL     (1 << 1)
#define LIN_FAULT_BIT_BUS        (1 << 2)

/**
 * @brief DTC上报/恢复接入点
 * @note  网络级故障(LIN无通信)上报网络 DTC U1203(UDS_DTC_LIN_NO_COMM);
 *        节点级响应/信号故障上报该节点自身 DTC(待诊断需求规范提供后生效)。
 *        仅 UDS 使能时上报;节点 DTC 未映射(0x00)时跳过。
 */
static void lin_dtc_report(const lin_node_map_t *node, lin_err_e err, bool is_set) {
    const char *err_name[] = {"response", "bus", "signal"};

    hcn_log_info("lin dtc %s: node=%s frame=0x%02x dtc=0x%06x src=%s\n",
                 is_set ? "set" : "clear", node->node_name, node->frame_id,
                 node->dtc_code,
                 (err <= LIN_ERR_SIGNAL) ? err_name[err] : "unknow");

#ifdef HCN_UDS_ENABLE
    if (err == LIN_ERR_BUS) {
        /* LIN 总线无通信 -> 网络级 DTC U1203(UDS_DTC_LIN_NO_COMM) */
        uds_dtc_report(UDS_DTC_LIN_NO_COMM, is_set);
    } else if (node->dtc_code != 0) {
        /* 节点级响应/信号故障 -> 该节点自身 DTC(与 UDS 同样为低位24bit 码,直接上报) */
        uds_dtc_report(node->dtc_code, is_set);
    }
#endif
}

///< 按帧ID查映射表,未映射返回NULL
static const lin_node_map_t *lin_diag_find(uint8_t frame_id) {
    for (uint32_t i = 0; i < LIN_NODE_MAP_LEN; i++) {
        if (g_lin_node_map[i].frame_id == frame_id) {
            return &g_lin_node_map[i];
        }
    }

    return NULL;
}

///< 单节点错误源置位/恢复(源状态变化才上报,避免重复刷DTC)
static void lin_diag_apply(uint32_t idx, lin_err_e err, bool is_set) {
    uint8_t bit = (err == LIN_ERR_RESPONSE) ? LIN_FAULT_BIT_RESPONSE :
                  (err == LIN_ERR_SIGNAL)   ? LIN_FAULT_BIT_SIGNAL :
                                              LIN_FAULT_BIT_BUS;
    const lin_node_map_t *node = &g_lin_node_map[idx];
    bool was_fault = (s_node_fault[idx] != 0);

    if (is_set) {
        s_node_fault[idx] |= bit;
    } else {
        s_node_fault[idx] &= (uint8_t)~bit;
    }

    bool in_fault = (s_node_fault[idx] != 0);

    ///< 节点故障状态翻转时上报DTC(多错误源聚合,全恢复才清DTC)
    if (was_fault != in_fault) {
        lin_dtc_report(node, err, in_fault);
    }

#ifdef HCN_UDS_ENABLE
    ///< BUS错误源首次置位故障时lin_dtc_report已上报U1203,记录在案;
    ///< 节点全恢复时统一清除U1203:修复BUS先于RESPONSE/SIGNAL位恢复时,
    ///< 最终恢复clear走非BUS路径不上报UDS,导致U1203悬挂一个故障周期
    if ((err == LIN_ERR_BUS) && is_set && !was_fault) {
        s_node_uds_reported[idx] = true;
    }
    if (!in_fault && s_node_uds_reported[idx]) {
        uds_dtc_report(UDS_DTC_LIN_NO_COMM, false);
        s_node_uds_reported[idx] = false;
    }
#endif
}

void lin_diag_err_notify(lin_err_e err, uint8_t frame_id, bool is_set) {
    if (err == LIN_ERR_BUS) {
        ///< 网络级故障:对所有已映射节点上报/恢复(规范6.4.1)
        for (uint32_t i = 0; i < LIN_NODE_MAP_LEN; i++) {
            if (g_lin_node_map[i].frame_id == LIN_DIAG_FRAME_INVALID) {
                continue;
            }
            lin_diag_apply(i, err, is_set);
        }
        return;
    }

    ///< 节点级故障:响应错误(6.2)/信号无效值(6.3)
    for (uint32_t i = 0; i < LIN_NODE_MAP_LEN; i++) {
        if (g_lin_node_map[i].frame_id == LIN_DIAG_FRAME_INVALID) {
            continue;
        }
        if ((err == LIN_ERR_RESPONSE) || (err == LIN_ERR_SIGNAL)) {
            if (g_lin_node_map[i].frame_id == frame_id) {
                lin_diag_apply(i, err, is_set);
            }
        }
    }
}

bool lin_diag_node_in_fault(uint8_t frame_id) {
    const lin_node_map_t *node = lin_diag_find(frame_id);

    if (!node) {
        return false;
    }

    return (s_node_fault[node - g_lin_node_map] != 0);
}

#endif ///< HCN_LIN_ENABLE
