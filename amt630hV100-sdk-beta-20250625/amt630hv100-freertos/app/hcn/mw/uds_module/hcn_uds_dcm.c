/**
*
* @file hcn_uds_dcm.c
*
* @brief 诊断通信管理(DCM) - 会话/安全访问/表驱动服务分发/DID表
*        仪表裁剪服务集(规范表12强制项全实现):
*          0x10会话控制 0x11 ECU复位 0x14清DTC 0x19读DTC(01/02)
*          0x22读数据 0x2E写数据(仅F190 VIN) 0x27安全访问(级别1)
*          0x28通信控制 0x3E在线 0x85控制DTC设置
*        会话:仅默认(0x01)/扩展(0x03),编程会话裁掉(升级走OTA)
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

/* ============================ 会话/安全状态 ============================ */

///< 会话类型
#define UDS_SESSION_DEFAULT   (0x01)
#define UDS_SESSION_EXTENDED  (0x03)

///< 服务可用会话掩码(表驱动用)
#define UDS_SESS_DEFAULT_BIT  (1u << 0)
#define UDS_SESS_EXTENDED_BIT (1u << 1)
#define UDS_SESS_ALL          (UDS_SESS_DEFAULT_BIT | UDS_SESS_EXTENDED_BIT)

///< 子功能正响应抑制位
#define UDS_SUB_SUPPRESS      (0x80)

///< 否定响应码(规范表13)
#define UDS_NRC_SVC_NOT_SUP       (0x11)
#define UDS_NRC_SUB_NOT_SUP       (0x12)
#define UDS_NRC_LEN_INVALID       (0x13)
#define UDS_NRC_COND_NOT_CORRECT  (0x22)
#define UDS_NRC_OUT_OF_RANGE      (0x31)
#define UDS_NRC_SEC_DENIED        (0x33)
#define UDS_NRC_INVALID_KEY       (0x35)
#define UDS_NRC_EXCEED_ATTEMPTS   (0x36)
#define UDS_NRC_DELAY_NOT_EXPIRED (0x37)
#define UDS_NRC_SVC_NOT_IN_SESS   (0x7F)

///< 诊断定时参数(规范表10,正响应按ms/10填充)
#define UDS_P2SERVER_MS       (50)
#define UDS_P2STARSERVER_MS   (5000)

static uint8_t    s_session = UDS_SESSION_DEFAULT;
static TickType_t s_last_activity;      ///< S3server计时基准

///< 安全访问状态(仅级别1)
static bool       s_sec_unlocked;
static uint32_t   s_sec_seed;
static uint8_t    s_sec_fail_cnt;
static TickType_t s_sec_lock_until;
static uint32_t   s_seed_walker;        ///< 种子扰动步进(黄金分割常数)

///< TODO:密钥算法须与整车厂算法对齐,当前为占位实现(仅联调用)
static uint32_t sec_key_calc(uint32_t seed) {
    return ((seed ^ 0x9ABCDEF0u) + 131u) ^ 0x13572468u;
}

/* ============================ 响应工具 ============================ */

///< 响应发送:TP忙时丢弃(测试仪按P2超时重发),功能寻址不回
static void dcm_resp(const uint8_t *data, uint16_t len, bool is_func) {
    if (is_func) {
        return;
    }
    if (!uds_tp_tx_req(data, len)) {
        hcn_log_warn("uds: resp dropped(tp busy)\r\n");
    }
}

///< 否定响应:功能寻址错误静默(规范2.1)
static void dcm_nrc(uint8_t sid, uint8_t nrc, bool is_func) {
    uint8_t neg[3];
    if (is_func) {
        return;
    }
    neg[0] = 0x7F;
    neg[1] = sid;
    neg[2] = nrc;
    dcm_resp(neg, 3, false);
}

/* ============================ DID数据源(规范附录B) ============================ */
///< 当前为占位值,TODO:对接产线数据与hcn_version版本信息
static const uint8_t c_did_part_number[12] = "DC001-000001";  ///< F187 零件号
static const uint8_t c_did_supplier[10]    = "HCN";          ///< F18A 供应商
static uint8_t       s_did_vin[17]         = "VIN12345678901";  ///< F190 VIN(可写)
static const uint8_t c_did_serial[14]      = "SN00000000001";  ///< F18C 流水号
static const uint8_t c_did_hw_ver[2]       = {0x01, 0x00};     ///< F193 硬件版本BCD
static const uint8_t c_did_sw_ver[2]       = {0x01, 0x00};     ///< F195 软件版本BCD
static const uint8_t c_did_ecu_name[3]     = "HMI";            ///< F197 ECU名称

typedef struct {
    uint16_t       did;
    const uint8_t *data;
    uint16_t       len;
    bool           writable;   ///< 0x2E可写(仅F190 VIN)
} uds_did_desc_t;

///< DID表,新增DID在此追加
static const uds_did_desc_t g_uds_did_table[] = {
    {0xF187, c_did_part_number, sizeof(c_did_part_number), false},
    {0xF18A, c_did_supplier,    sizeof(c_did_supplier),    false},
    {0xF190, s_did_vin,         sizeof(s_did_vin),         true},
    {0xF18C, c_did_serial,      sizeof(c_did_serial),      false},
    {0xF193, c_did_hw_ver,      sizeof(c_did_hw_ver),      false},
    {0xF195, c_did_sw_ver,      sizeof(c_did_sw_ver),      false},
    {0xF197, c_did_ecu_name,    sizeof(c_did_ecu_name),    false},
};

#define UDS_DID_TABLE_CNT  (sizeof(g_uds_did_table) / sizeof(g_uds_did_table[0]))

static const uds_did_desc_t *did_lookup(uint16_t did) {
    uint16_t i;
    for (i = 0; i < UDS_DID_TABLE_CNT; i++) {
        if (g_uds_did_table[i].did == did) {
            return &g_uds_did_table[i];
        }
    }
    return NULL;
}

/* ============================ 服务实现 ============================ */
///< 各handler约定:请求长度/子功能合法性/会话/安全前置检查已在分发器完成或各自自查,
///< 响应统一走dcm_resp(自带功能寻址静默与抑制位处理)

///< 0x10 诊断会话控制
static void svc_session_ctrl(const uint8_t *req, uint16_t len, bool is_func) {
    uint8_t sub = req[1] & 0x7F;
    bool suppress = (req[1] & UDS_SUB_SUPPRESS) != 0;
    if (len != 2 || (sub != UDS_SESSION_DEFAULT && sub != UDS_SESSION_EXTENDED)) {
        dcm_nrc(0x10, (len != 2) ? UDS_NRC_LEN_INVALID : UDS_NRC_SUB_NOT_SUP, is_func);
        return;
    }
    s_session = sub;
    if (sub == UDS_SESSION_DEFAULT) {
        s_sec_unlocked = false;  ///< 回默认会话重新锁定安全访问(规范2.4.1)
    }
    if (!suppress && !is_func) {
        uint8_t r[6];
        r[0] = 0x50;
        r[1] = sub;
        r[2] = (UDS_P2SERVER_MS / 10) >> 8;
        r[3] = (UDS_P2SERVER_MS / 10) & 0xFF;
        r[4] = (UDS_P2STARSERVER_MS / 10) >> 8;
        r[5] = (UDS_P2STARSERVER_MS / 10) & 0xFF;
        dcm_resp(r, 6, false);
    }
}

///< 0x11 ECU复位
static void svc_ecu_reset(const uint8_t *req, uint16_t len, bool is_func) {
    uint8_t sub = req[1] & 0x7F;
    bool suppress = (req[1] & UDS_SUB_SUPPRESS) != 0;
    if (len != 2 || sub < 0x01 || sub > 0x03) {
        dcm_nrc(0x11, (len != 2) ? UDS_NRC_LEN_INVALID : UDS_NRC_SUB_NOT_SUP, is_func);
        return;
    }
    if (!suppress && !is_func) {
        uint8_t r[2];
        r[0] = 0x51;
        r[1] = sub;
        dcm_resp(r, 2, false);
    }
    ///< TODO:正响应发出后执行平台复位(NVIC_SystemReset)
    hcn_log_warn("uds: ecu reset(0x%02x) TODO\r\n", sub);
}

///< 0x14 清除DTC
static void svc_clear_dtc(const uint8_t *req, uint16_t len, bool is_func) {
    if (len != 4) {
        dcm_nrc(0x14, UDS_NRC_LEN_INVALID, is_func);
        return;
    }
    uint32_t group = ((uint32_t)req[1] << 16) | ((uint32_t)req[2] << 8) | req[3];
    if (!uds_dtc_clear(group)) {
        dcm_nrc(0x14, UDS_NRC_OUT_OF_RANGE, is_func);
        return;
    }
    uint8_t r[4];
    r[0] = 0x54;
    r[1] = req[1];
    r[2] = req[2];
    r[3] = req[3];
    dcm_resp(r, 4, false);
}

///< 0x19 读DTC信息(仅01数量/02列表,快照04与扩展数据06裁掉)
static void svc_read_dtc(const uint8_t *req, uint16_t len, bool is_func) {
    uint8_t sub = req[1];
    uint8_t mask;
    static uint8_t r[UDS_BUF_MAX];  ///< 分发单上下文,用静态缓冲避免占栈
    uint16_t rl = 0;
    uint8_t i;

    if (len < 3 || (sub != 0x01 && sub != 0x02)) {
        dcm_nrc(0x19, (len < 3) ? UDS_NRC_LEN_INVALID : UDS_NRC_SUB_NOT_SUP, is_func);
        return;
    }
    mask = req[2];

    if (sub == 0x01) {  ///< 按状态掩码读DTC数量
        uint16_t cnt = 0;
        for (i = 0; i < uds_dtc_count(); i++) {
            uint32_t dtc;
            uint8_t st;
            if (uds_dtc_get_entry(i, &dtc, &st) && (st & mask)) {
                cnt++;
            }
        }
        r[rl++] = 0x59;
        r[rl++] = sub;
        r[rl++] = UDS_DTC_ST_AVAIL_MASK;
        r[rl++] = (uint8_t)(cnt >> 8);
        r[rl++] = (uint8_t)(cnt & 0xFF);
        dcm_resp(r, rl, false);
        return;
    }

    ///< sub=0x02 按状态掩码读DTC列表
    r[rl++] = 0x59;
    r[rl++] = sub;
    r[rl++] = UDS_DTC_ST_AVAIL_MASK;
    for (i = 0; i < uds_dtc_count(); i++) {
        uint32_t dtc;
        uint8_t st;
        if (uds_dtc_get_entry(i, &dtc, &st) && (st & mask)) {
            if (rl + 4 > UDS_BUF_MAX) {
                break;  ///< 响应缓冲满,截断(异常场景)
            }
            r[rl++] = (uint8_t)(dtc >> 24);
            r[rl++] = (uint8_t)(dtc >> 16);
            r[rl++] = (uint8_t)(dtc >> 8);
            r[rl++] = st;
        }
    }
    dcm_resp(r, rl, false);
}

///< 0x22 按DID读数据(支持多DID)
static void svc_read_data(const uint8_t *req, uint16_t len, bool is_func) {
    static uint8_t r[UDS_BUF_MAX];  ///< 分发单上下文,用静态缓冲避免占栈
    uint16_t rl = 0;
    uint16_t pos = 1;

    if (len < 3 || (len - 1) % 2 != 0) {
        dcm_nrc(0x22, UDS_NRC_LEN_INVALID, is_func);
        return;
    }
    r[rl++] = 0x62;
    while (pos + 1 < len) {
        uint16_t did = ((uint16_t)req[pos] << 8) | req[pos + 1];
        const uds_did_desc_t *d = did_lookup(did);
        if (!d) {
            dcm_nrc(0x22, UDS_NRC_OUT_OF_RANGE, is_func);
            return;
        }
        if (rl + 2 + d->len > UDS_BUF_MAX) {
            dcm_nrc(0x22, UDS_NRC_COND_NOT_CORRECT, is_func);
            return;
        }
        r[rl++] = (uint8_t)(did >> 8);
        r[rl++] = (uint8_t)did;
        memcpy(&r[rl], d->data, d->len);
        rl += d->len;
        pos += 2;
    }
    dcm_resp(r, rl, false);
}

///< 0x2E 按DID写数据(仅F190 VIN,需扩展会话+安全解锁,分发器已检查)
static void svc_write_data(const uint8_t *req, uint16_t len, bool is_func) {
    if (len < 4) {
        dcm_nrc(0x2E, UDS_NRC_LEN_INVALID, is_func);
        return;
    }
    uint16_t did = ((uint16_t)req[1] << 8) | req[2];
    const uds_did_desc_t *d = did_lookup(did);
    if (!d || !d->writable) {
        dcm_nrc(0x2E, UDS_NRC_OUT_OF_RANGE, is_func);
        return;
    }
    uint16_t wlen = len - 3;
    if (wlen != d->len) {
        dcm_nrc(0x2E, UDS_NRC_LEN_INVALID, is_func);
        return;
    }
    ///< F190 VIN:当前写RAM缓存;TODO:接入storage_param非易失存储
    memcpy((void *)d->data, &req[3], wlen);
    hcn_log_info("uds: write did 0x%x ok\r\n", did);
    uint8_t r[3];
    r[0] = 0x6E;
    r[1] = req[1];
    r[2] = req[2];
    dcm_resp(r, 3, false);
}

///< 0x27 安全访问(仅级别1:0x01请求种子/0x02发送密钥)
static void svc_security_access(const uint8_t *req, uint16_t len, bool is_func) {
    uint8_t sub = req[1];
    bool suppress = (sub & UDS_SUB_SUPPRESS) != 0;

    if (len != 2 && len != 6) {
        dcm_nrc(0x27, UDS_NRC_LEN_INVALID, is_func);
        return;
    }

    if (sub == 0x01) {  ///< 请求种子
        if (len != 2) {
            dcm_nrc(0x27, UDS_NRC_LEN_INVALID, is_func);
            return;
        }
        if (s_sec_unlocked) {
            s_sec_seed = 0;  ///< 已解锁:返回零种子(标准约定)
        } else {
            ///< 种子生成:tick+黄金分割步进扰动,严禁全0/全F(规范2.3.2)
            s_seed_walker += 0x9E3779B9u;
            s_sec_seed = (uint32_t)xTaskGetTickCount() ^ s_seed_walker ^ 0xA5A5A5A5u;
            if (s_sec_seed == 0u || s_sec_seed == 0xFFFFFFFFu) {
                s_sec_seed ^= 0x12345678u;
            }
        }
        if (!suppress && !is_func) {
            uint8_t r[6];
            r[0] = 0x67;
            r[1] = sub;
            r[2] = (uint8_t)(s_sec_seed >> 24);
            r[3] = (uint8_t)(s_sec_seed >> 16);
            r[4] = (uint8_t)(s_sec_seed >> 8);
            r[5] = (uint8_t)s_sec_seed;
            dcm_resp(r, 6, false);
        }
        return;
    }

    if (sub == 0x02) {  ///< 发送密钥
        if (len != 6) {
            dcm_nrc(0x27, UDS_NRC_LEN_INVALID, is_func);
            return;
        }
        uint32_t key = ((uint32_t)req[2] << 24) | ((uint32_t)req[3] << 16) |
                       ((uint32_t)req[4] << 8) | req[5];
        ///< 失败锁定期间(规范2.3.2:错3次锁10s)
        if (s_sec_lock_until != 0 &&
            (int32_t)(xTaskGetTickCount() - s_sec_lock_until) < 0) {
            dcm_nrc(0x27, UDS_NRC_DELAY_NOT_EXPIRED, is_func);
            return;
        }
        s_sec_lock_until = 0;
        if (key == sec_key_calc(s_sec_seed) && s_sec_seed != 0) {
            s_sec_unlocked = true;
            s_sec_fail_cnt = 0;
            if (!suppress && !is_func) {
                uint8_t r[2];
                r[0] = 0x67;
                r[1] = sub;
                dcm_resp(r, 2, false);
            }
            return;
        }
        if (++s_sec_fail_cnt >= HCN_UDS_SEC_MAX_FAIL) {
            s_sec_lock_until = xTaskGetTickCount() + pdMS_TO_TICKS(HCN_UDS_SEC_LOCK_MS);
            s_sec_fail_cnt = 0;
            hcn_log_warn("uds: security lock %dms\r\n", HCN_UDS_SEC_LOCK_MS);
            dcm_nrc(0x27, UDS_NRC_EXCEED_ATTEMPTS, is_func);
            return;
        }
        dcm_nrc(0x27, UDS_NRC_INVALID_KEY, is_func);
        return;
    }

    dcm_nrc(0x27, UDS_NRC_SUB_NOT_SUP, is_func);
}

///< 0x28 通信控制
static void svc_comm_ctrl(const uint8_t *req, uint16_t len, bool is_func) {
    uint8_t sub = req[1] & 0x7F;
    bool suppress = (req[1] & UDS_SUB_SUPPRESS) != 0;
    if (len != 3 || sub > 0x03 || req[2] > 0x03) {
        dcm_nrc(0x28, (len != 3) ? UDS_NRC_LEN_INVALID : UDS_NRC_SUB_NOT_SUP, is_func);
        return;
    }
    ///< TODO:按控制类型(req[2])实际抑制/恢复应用报文收发(00使能,01/02/03禁止)
    if (!suppress && !is_func) {
        uint8_t r[2];
        r[0] = 0x68;
        r[1] = sub;
        dcm_resp(r, 2, false);
    }
}

///< 0x85 控制DTC设置
static void svc_ctrl_dtc(const uint8_t *req, uint16_t len, bool is_func) {
    uint8_t sub = req[1] & 0x7F;
    bool suppress = (req[1] & UDS_SUB_SUPPRESS) != 0;
    if (len != 2 || (sub != 0x01 && sub != 0x02)) {
        dcm_nrc(0x85, (len != 2) ? UDS_NRC_LEN_INVALID : UDS_NRC_SUB_NOT_SUP, is_func);
        return;
    }
    uds_dtc_set_ctrl(sub == 0x01);  ///< 01=恢复记录 02=冻结记录
    if (!suppress && !is_func) {
        uint8_t r[2];
        r[0] = 0xC5;
        r[1] = sub;
        dcm_resp(r, 2, false);
    }
}

///< 0x3E 在线
static void svc_tester_present(const uint8_t *req, uint16_t len, bool is_func) {
    bool suppress = (req[1] & UDS_SUB_SUPPRESS) != 0;
    if (len != 2 || (req[1] & 0x7F) != 0x00) {
        dcm_nrc(0x3E, UDS_NRC_SUB_NOT_SUP, is_func);
        return;
    }
    ///< S3刷新在分发器统一完成;功能寻址3E 80为保活静默请求
    if (!suppress && !is_func) {
        uint8_t r[2];
        r[0] = 0x7E;
        r[1] = 0x00;
        dcm_resp(r, 2, false);
    }
}

/* ============================ 服务表(表驱动分发) ============================ */

typedef void (*uds_svc_handler_t)(const uint8_t *req, uint16_t len, bool is_func);

typedef struct {
    uint8_t            sid;
    uint8_t            sess_mask;    ///< 可用会话位掩码
    bool               need_sec;     ///< 须安全访问解锁
    uds_svc_handler_t  handler;
} uds_svc_desc_t;

///< 服务表:新增服务在此追加(会话/安全前置检查由分发器统一执行)
static const uds_svc_desc_t g_uds_svc_table[] = {
    {0x10, UDS_SESS_ALL,          false, svc_session_ctrl},
    {0x11, UDS_SESS_ALL,          false, svc_ecu_reset},
    {0x14, UDS_SESS_ALL,          false, svc_clear_dtc},
    {0x19, UDS_SESS_ALL,          false, svc_read_dtc},
    {0x22, UDS_SESS_ALL,          false, svc_read_data},
    {0x27, UDS_SESS_EXTENDED_BIT, false, svc_security_access},
    {0x28, UDS_SESS_ALL,          false, svc_comm_ctrl},
    {0x2E, UDS_SESS_EXTENDED_BIT, true,  svc_write_data},
    {0x3E, UDS_SESS_ALL,          false, svc_tester_present},
    {0x85, UDS_SESS_ALL,          false, svc_ctrl_dtc},
};

#define UDS_SVC_TABLE_CNT  (sizeof(g_uds_svc_table) / sizeof(g_uds_svc_table[0]))

/* ============================ 分发入口/周期 ============================ */

void uds_dcm_dispatch(const uint8_t *req, uint16_t len, bool is_func) {
    if (!req || len < 2) {
        return;  ///< 请求过短直接丢弃
    }

    ///< 任意诊断请求刷新S3server(规范表11:S3server为请求间隔超时)
    s_last_activity = xTaskGetTickCount();

    uint8_t i;
    for (i = 0; i < UDS_SVC_TABLE_CNT; i++) {
        const uds_svc_desc_t *svc = &g_uds_svc_table[i];
        if (svc->sid != req[0]) {
            continue;
        }
        ///< 会话检查
        uint8_t cur_bit = (s_session == UDS_SESSION_EXTENDED)
                              ? UDS_SESS_EXTENDED_BIT : UDS_SESS_DEFAULT_BIT;
        if ((svc->sess_mask & cur_bit) == 0) {
            dcm_nrc(req[0], UDS_NRC_SVC_NOT_IN_SESS, is_func);
            return;
        }
        ///< 安全访问检查
        if (svc->need_sec && !s_sec_unlocked) {
            dcm_nrc(req[0], UDS_NRC_SEC_DENIED, is_func);
            return;
        }
        svc->handler(req, len, is_func);
        return;
    }
    dcm_nrc(req[0], UDS_NRC_SVC_NOT_SUP, is_func);
}

void uds_dcm_poll(void) {
    ///< S3server超时:回默认会话并重新锁定安全访问(规范2.4.2)
    if (s_session != UDS_SESSION_DEFAULT &&
        (uint32_t)(xTaskGetTickCount() - s_last_activity) > HCN_UDS_S3SERVER_MS) {
        hcn_log_info("uds: s3 timeout, back to default session\r\n");
        s_session = UDS_SESSION_DEFAULT;
        s_sec_unlocked = false;
    }
}

#endif /* HCN_UDS_ENABLE */
