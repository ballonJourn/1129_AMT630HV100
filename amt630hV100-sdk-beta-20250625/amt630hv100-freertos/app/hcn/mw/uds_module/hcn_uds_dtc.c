/**
*
* @file hcn_uds_dtc.c
*
* @brief DTC存储实现 - 3字节DTC+8bit状态字节,容量10条(规范下限)
*        RAM缓存表+非易失落地钩子(规范3.1:断电不丢,TODO接storage_param)
*        85服务02冻结期间不更新状态
*
* @date	2026/08/26
* @author	och
*
*/

#include <string.h>
#include "FreeRTOS.h"
#include "task.h"
#include "config/hcn_config.h"
#include "log/hcn_log.h"
#include "uds_module/hcn_uds.h"

#ifdef HCN_UDS_ENABLE

typedef struct {
    uint32_t dtc;      ///< 3字节DTC码(左移8bit存放,如0x00D20300)
    uint8_t  status;   ///< 故障状态字节
} uds_dtc_entry_t;

static uds_dtc_entry_t s_dtc_tbl[UDS_DTC_STORE_MAX];
static uint8_t s_dtc_num;
static bool    s_dtc_ctrl_on = true;   ///< 85服务控制(01开/02冻结)

///< TODO:非易失存储钩子,接入storage_param后:report/clear时落盘,上电时恢复
static void uds_dtc_nvm_flush(void) {
    ///< TODO: 写入nor flash参数区
}

///< 查找既有项,无则新建(表满时覆盖首个无当前故障的项)
static uds_dtc_entry_t *dtc_find_or_create(uint32_t dtc) {
    uint8_t i;
    for (i = 0; i < s_dtc_num; i++) {
        if (s_dtc_tbl[i].dtc == dtc) {
            return &s_dtc_tbl[i];
        }
    }
    if (s_dtc_num < UDS_DTC_STORE_MAX) {
        s_dtc_tbl[s_dtc_num].dtc = dtc;
        s_dtc_tbl[s_dtc_num].status = 0;
        return &s_dtc_tbl[s_dtc_num++];
    }
    ///< 表满:挤掉一个已恢复项(无当前故障位者)
    for (i = 0; i < s_dtc_num; i++) {
        if ((s_dtc_tbl[i].status & UDS_DTC_ST_TEST_FAILED) == 0) {
            s_dtc_tbl[i].dtc = dtc;
            s_dtc_tbl[i].status = 0;
            return &s_dtc_tbl[i];
        }
    }
    return NULL;  ///< 全部为活动故障,丢弃新DTC
}

void uds_dtc_report(uint32_t dtc, bool failed) {
    if (!s_dtc_ctrl_on) {
        return;  ///< 85服务02:冻结DTC状态更新
    }
    uds_dtc_entry_t *e = dtc_find_or_create(dtc);
    if (!e) {
        hcn_log_error("uds dtc: tbl full, drop 0x%06x\r\n", (unsigned)(dtc >> 8));
        return;
    }
    if (failed) {
        if ((e->status & UDS_DTC_ST_TEST_FAILED) == 0) {
            hcn_log_warn("uds dtc: 0x%06x set\r\n", (unsigned)(dtc >> 8));
        }
        ///< 置位:当前/本周期/待定/确认/清除后曾故障,清"清除后未自检"
        e->status |= UDS_DTC_ST_TEST_FAILED |
                     UDS_DTC_ST_TEST_FAILED_THIS_CYCLE |
                     UDS_DTC_ST_PENDING |
                     UDS_DTC_ST_CONFIRMED |
                     UDS_DTC_ST_FAILED_SINCE_CLEAR;
        e->status &= (uint8_t)~UDS_DTC_ST_NOT_COMPLETED_SINCE_CLEAR;
    } else {
        if (e->status & UDS_DTC_ST_TEST_FAILED) {
            hcn_log_info("uds dtc: 0x%06x recovered\r\n", (unsigned)(dtc >> 8));
        }
        ///< 恢复:仅清当前故障位,confirmed历史位保留至14h清除(规范3.2.2)
        e->status &= (uint8_t)~UDS_DTC_ST_TEST_FAILED;
    }
    uds_dtc_nvm_flush();
}

uint8_t uds_dtc_count(void) {
    return s_dtc_num;
}

bool uds_dtc_get_entry(uint8_t index, uint32_t *dtc, uint8_t *status) {
    if (index >= s_dtc_num || !dtc || !status) {
        return false;
    }
    *dtc = s_dtc_tbl[index].dtc;
    *status = s_dtc_tbl[index].status;
    return true;
}

bool uds_dtc_clear(uint32_t group) {
    bool matched = false;
    uint8_t i;
    for (i = 0; i < s_dtc_num; i++) {
        uint32_t high = s_dtc_tbl[i].dtc & 0xFFFF0000u;
        if (group == 0xFFFFFFu || high == (group << 8)) {
            if (s_dtc_tbl[i].status & UDS_DTC_ST_TEST_FAILED) {
                continue;  ///< 规范3.3:活动故障不可清除
            }
            ///< 清除后状态:清除后未自检+结果无效
            s_dtc_tbl[i].status = UDS_DTC_ST_NOT_COMPLETED_SINCE_CLEAR |
                                  UDS_DTC_ST_RESULT_NOT_VALID;
            matched = true;
        }
    }
    if (matched) {
        uds_dtc_nvm_flush();
        hcn_log_info("uds dtc: clear group 0x%x\r\n", (unsigned)group);
    }
    return matched;
}

void uds_dtc_set_ctrl(bool on) {
    s_dtc_ctrl_on = on;
}

#ifdef HCN_UDS_SELF_TEST
void uds_dtc_reset_all(void) {
    s_dtc_num = 0;
    s_dtc_ctrl_on = true;
}
#endif /* HCN_UDS_SELF_TEST */

#endif /* HCN_UDS_ENABLE */
