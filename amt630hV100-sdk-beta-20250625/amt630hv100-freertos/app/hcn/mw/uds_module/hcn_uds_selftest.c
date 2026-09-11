/**
*
* @file hcn_uds_selftest.c
*
* @brief UDS板载自测驱动(免CAN工具,软件回环)
*        原理:测试任务把"测试仪"请求直接喂养 uds_can_rx_feed()(真正代码路径),
*              hcn_uds_tp.c 的 tp_send_raw 在 HCN_UDS_SELF_TEST 下把输出帧交给
*              uds_selftest_absorb() 捕获(不上总线),用例逐字节断言期望响应,
*              结果打印到串口日志。多帧流程由本驱动代测试仪回FC并推进 uds_poll()。
*        使用:烧录后串口敲 `uds selftest` 回车,看日志 PASS/FAIL 清单。
*        覆盖:L2会话/安全、L3服务(22/2E/27/14/19/85/3E)、
*              L1 TP帧层(SF/FF/CF/FC、超时/序号/溢出/填充/功能寻址)、L4 DTC链路。
*        前提:全部期望字节与 hcn_uds_dcm.c/tp.c 当前实现一一对应;
*              若改 DID 占位数据或密钥算法,须同步改本文件对应用例。
*        交付:开发期宏 HCN_UDS_SELF_TEST 常开;出样前请注释掉(config),钩子即不生效。
*
* @date	2026/08/28
* @author	och
*
*/

#include <string.h>
#include <stdio.h>
#include <stdarg.h>
#include "FreeRTOS.h"
#include "task.h"
#include "FreeRTOS_CLI.h"
#include "config/hcn_config.h"
#include "log/hcn_log.h"
#include "uds_module/hcn_uds.h"

#ifdef HCN_UDS_SELF_TEST

/* ============================ 捕获环(TP发帧钩子) ============================ */

#define UDS_ST_CAP_MAX    (32)
#define UDS_ST_TASK_STACK (2048)
#define UDS_ST_TASK_PRIO  (tskIDLE_PRIORITY + 2)

static CanMsg           s_st_ring[UDS_ST_CAP_MAX];
static volatile uint8_t s_st_wr;      ///< 写游标(仅 absorb 更新)
static uint8_t          s_st_rd;      ///< 读游标(仅测试任务更新)
static volatile bool    s_st_active;  ///< 自测进行中:absorb 生效
static volatile bool    s_st_running; ///< CLI重入保护

///< TP发帧捕获钩子(hcn_uds_tp.c::tp_send_raw 调用),SPSC环(写者=absorb,读者=测试任务)
bool uds_selftest_absorb(CanMsg *msg) {
    uint8_t next;
    if (!s_st_active || !msg) {
        return false;  ///< 非自测状态:放行真实发送
    }
    next = (uint8_t)(s_st_wr + 1);
    if ((next & (UDS_ST_CAP_MAX - 1)) == (s_st_rd & (UDS_ST_CAP_MAX - 1))) {
        return true;  ///< 环满:丢弃最新,仍算吸收
    }
    s_st_ring[s_st_wr & (UDS_ST_CAP_MAX - 1)] = *msg;
    s_st_wr = next;
    return true;
}

/* ============================ 统计/断言 ============================ */

static uint8_t s_pass;
static uint8_t s_fail;

static void st_pass(const char *name) {
    s_pass++;
    hcn_log_info("  [PASS] %s\r\n", name);
}

///< 失败输出(name可为运行时变量,故用函数而非宏,避免__VA_ARGS__拼接陷阱)
static void st_fail(const char *name, const char *fmt, ...) {
    char buf[160];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    s_fail++;
    hcn_log_error("  [FAIL] %s %s", name, buf);
}

/* ============================ 请求注入器(模拟测试仪) ============================ */

static void st_feed_raw(uint16_t stdid, const uint8_t frame8[8]) {
    CanMsg m;
    memset(&m, 0, sizeof(m));
    m.IDE = CAN_Id_Standard;
    m.DLC = 8;
    m.StdId = stdid;
    memcpy(m.Data, frame8, 8);
    (void)uds_can_rx_feed(&m);
}

///< 喂单帧SF请求(len<=7),未用字节填55(规范2.2)
static void st_feed_sf(uint16_t stdid, const uint8_t *req, uint8_t len) {
    uint8_t f[8];
    memset(f, 0x55, sizeof(f));
    f[0] = (uint8_t)len;  ///< PCI(SF)+长度
    memcpy(&f[1], req, len);
    st_feed_raw(stdid, f);
}

///< 清空捕获环(丢弃此前所有帧)
static void st_clear(void) {
    s_st_rd = s_st_wr;
}

/* ============================ 断言辅助 ============================ */

///< 期望:环中恰好1个SF响应帧且payload==expect(自动跳过前导FC帧)
static bool st_expect_sf(const char *name, const uint8_t *expect, uint8_t len) {
    const CanMsg *m;
    uint8_t rd = s_st_rd;
    uint8_t n = (uint8_t)(s_st_wr - rd);

    while (n && (s_st_ring[rd & (UDS_ST_CAP_MAX - 1)].Data[0] >> 4) == 0x3) {  ///< 跳FC帧
        rd = (uint8_t)(rd + 1);
        n--;
    }
    if (n != 1) {
        s_st_rd = s_st_wr;
        st_fail(name, "expect 1 resp frame got %u\r\n", n);
        return false;
    }
    m = &s_st_ring[rd & (UDS_ST_CAP_MAX - 1)];
    if ((m->Data[0] >> 4) != 0x0 || (m->Data[0] & 0x0F) != len ||
        memcmp(&m->Data[1], expect, len) != 0) {
        s_st_rd = s_st_wr;
        st_fail(name, "sf pci=%u len=%u got=%02x%02x%02x..\r\n",
                m->Data[0] >> 4, m->Data[0] & 0x0F, m->Data[1], m->Data[2], m->Data[3]);
        return false;
    }
    s_st_rd = s_st_wr;
    st_pass(name);
    return true;
}

///< 期望:环中恰好1个裸帧且8字节逐字节一致
static bool st_expect_raw1(const char *name, const uint8_t expect8[8]) {
    uint8_t n = (uint8_t)(s_st_wr - s_st_rd);
    if (n != 1 || memcmp(s_st_ring[s_st_rd & (UDS_ST_CAP_MAX - 1)].Data, expect8, 8) != 0) {
        s_st_rd = s_st_wr;
        st_fail(name, "ring frames=%u\r\n", n);
        return false;
    }
    s_st_rd = s_st_wr;
    st_pass(name);
    return true;
}

///< 期望:环为空(功能寻址静默/非法帧丢弃/抑制位)
static bool st_expect_none(const char *name) {
    uint8_t n = (uint8_t)(s_st_wr - s_st_rd);
    s_st_rd = s_st_wr;
    if (n != 0) {
        st_fail(name, "got %u frame(s)\r\n", n);
        return false;
    }
    st_pass(name);
    return true;
}

///< 多帧响应引导:代测试仪按 bs/stmin 回FC,收满全部CF载荷;返回载荷长,-1=超时
///< 调用前:st_clear() 清环,再喂会触发多帧响应的请求(FF已同步捕获入环)
static int st_mf_collect(uint8_t bs, uint8_t stmin, uint8_t *dst, int dstcap) {
    int total = -1;
    int datalen = 0;
    int cf_since = 0;
    bool need_fc = true;
    uint32_t waited = 0;

    for (;;) {
        while ((uint8_t)(s_st_wr - s_st_rd) != 0) {
            const CanMsg *m = &s_st_ring[(s_st_rd++) & (UDS_ST_CAP_MAX - 1)];
            uint8_t pc = m->Data[0] >> 4;
            if (pc == 0x1) {               ///< FF
                total = ((int)(m->Data[0] & 0x0F) << 8) | m->Data[1];
                if (total > dstcap) {
                    return -1;
                }
                datalen = (total > 6) ? 6 : total;
                memcpy(dst, &m->Data[2], (size_t)datalen);
                need_fc = true;
            } else if (pc == 0x2) {         ///< CF
                uint16_t left;
                uint16_t cpy;
                if (total < 0) {
                    return -1;
                }
                left = (uint16_t)(total - datalen);
                cpy = (left > 7) ? 7 : left;
                memcpy(&dst[datalen], &m->Data[1], cpy);
                datalen += cpy;
                cf_since++;
                if (bs != 0 && cf_since >= bs) {
                    cf_since = 0;
                    need_fc = true;         ///< 块末:须再回一次FC
                }
            }
        }
        if (total >= 0 && datalen >= total) {
            return total;
        }
        if (need_fc && total >= 0) {
            uint8_t fc[8];
            memset(fc, 0x55, sizeof(fc));
            fc[0] = 0x30;                   ///< FC CTS
            fc[1] = bs;
            fc[2] = stmin;
            st_feed_raw(HCN_UDS_CAN_ID_REQ, fc);
            need_fc = false;
        }
        uds_poll();
        vTaskDelay(pdMS_TO_TICKS(10));
        waited += 10;
        if (waited > 2000) {
            return -1;
        }
    }
}

/* ============================ 安全访问辅助 ============================ */

///< 与 hcn_uds_dcm.c 占位算法保持一致的密钥计算(正式算法到位须同步修改)
static uint32_t st_sec_key(uint32_t seed) {
    return ((seed ^ 0x9ABCDEF0u) + 131u) ^ 0x13572468u;
}

///< 构造 27 02 密钥请求,发送
static void st_send_key(uint32_t seed) {
    uint8_t k[6];
    uint32_t key = st_sec_key(seed);
    k[0] = 0x27;
    k[1] = 0x02;
    k[2] = (uint8_t)(key >> 24);
    k[3] = (uint8_t)(key >> 16);
    k[4] = (uint8_t)(key >> 8);
    k[5] = (uint8_t)key;
    st_feed_sf(HCN_UDS_CAN_ID_REQ, k, 6);
}

///< 发 27 01 并取回种子(带合法性检查);失败返回false
static bool st_get_seed(uint32_t *out_seed, bool expect_zero) {
    const CanMsg *m;
    uint32_t seed;
    static const uint8_t req_2701[2] = {0x27, 0x01};

    st_clear();
    st_feed_sf(HCN_UDS_CAN_ID_REQ, req_2701, 2);
    if ((uint8_t)(s_st_wr - s_st_rd) != 1) {
        st_fail("27 01 seed", "ring=%u\r\n", (uint8_t)(s_st_wr - s_st_rd));
        return false;
    }
    m = &s_st_ring[s_st_rd & (UDS_ST_CAP_MAX - 1)];
    s_st_rd = s_st_wr;
    if (m->Data[0] != 0x06 || m->Data[1] != 0x67 || m->Data[2] != 0x01) {
        st_fail("27 01 seed", "resp %02x %02x %02x\r\n", m->Data[0], m->Data[1], m->Data[2]);
        return false;
    }
    seed = ((uint32_t)m->Data[3] << 24) | ((uint32_t)m->Data[4] << 16) |
           ((uint32_t)m->Data[5] << 8) | m->Data[6];
    if (expect_zero) {
        if (seed == 0) {
            st_pass("27 01 unlocked->zero seed");
        } else {
            st_fail("27 01 unlocked->zero seed", "seed=%08lx\r\n", (unsigned long)seed);
        }
        return seed == 0;
    }
    if (seed == 0 || seed == 0xFFFFFFFFu) {
        st_fail("27 01 seed valid", "bad seed=%08lx\r\n", (unsigned long)seed);
        return false;
    }
    st_pass("27 01 seed valid");
    *out_seed = seed;
    return true;
}

/* ============================ 用例分组 ============================ */

///< 写VIN用17字节固定值
static const uint8_t s_vin[17] = {
    'T','E','S','T','V','I','N',
    '0','0','0','0','0','0','0','0',
    '1','2'
};

static void t_session(void) {
    static const uint8_t req_1001[2] = {0x10, 0x01};
    static const uint8_t req_1003[2] = {0x10, 0x03};
    static const uint8_t req_1002[2] = {0x10, 0x02};
    static const uint8_t req_2701[2] = {0x27, 0x01};
    static const uint8_t e_1001[6] = {0x50, 0x01, 0x00, 0x05, 0x01, 0xF4};
    static const uint8_t e_1003[6] = {0x50, 0x03, 0x00, 0x05, 0x01, 0xF4};
    static const uint8_t e_1002[3] = {0x7F, 0x10, 0x12};
    static const uint8_t e_2701_7f[3] = {0x7F, 0x27, 0x7F};

    /* 回到默认会话(确定性基线) */
    st_clear();
    st_feed_sf(HCN_UDS_CAN_ID_REQ, req_1001, 2);
    st_expect_sf("T2.1 10 01->50 01 (default)", e_1001, 6);

    /* 默认会话下 27 01 不允许 */
    st_feed_sf(HCN_UDS_CAN_ID_REQ, req_2701, 2);
    st_expect_sf("T2.4 27 01 in default->7F 27 7F", e_2701_7f, 3);

    /* 进扩展会话 */
    st_feed_sf(HCN_UDS_CAN_ID_REQ, req_1003, 2);
    st_expect_sf("T2.1 10 03->50 03 (extended)", e_1003, 6);

    /* 编程会话已裁剪 */
    st_feed_sf(HCN_UDS_CAN_ID_REQ, req_1002, 2);
    st_expect_sf("T2.2 10 02->7F 10 12 (trimmed)", e_1002, 3);
}

static void t_security(void) {
    static const uint8_t req_1003[2] = {0x10, 0x03};
    static const uint8_t req_2701[2] = {0x27, 0x01};
    uint32_t seed1 = 0;
    uint32_t s2 = 0;
    uint32_t s3 = 0;

    /* 前置:扩展会话 */
    st_feed_sf(HCN_UDS_CAN_ID_REQ, req_1003, 2);
    st_clear();  ///< 丢弃响应,仅作状态转移

    /* 取种子(合法,非0/非全F) */
    if (!st_get_seed(&seed1, false)) {
        st_fail("T2.3 27 01->67 01 seed", "cannot get seed\r\n");
        return;
    }

    /* 错误密钥 3 次 -> 35/35/36(锁定) */
    s2 = seed1 + 1;
    st_send_key(s2);
    st_expect_sf("T2.5 wrong key->7F 27 35", (const uint8_t[]){0x7F, 0x27, 0x35}, 3);
    st_send_key(seed1 + 7);
    st_expect_sf("T2.6 2nd wrong key->35", (const uint8_t[]){0x7F, 0x27, 0x35}, 3);
    st_send_key(seed1 + 131);
    st_expect_sf("T2.6 3rd wrong key->7F 27 36 lock", (const uint8_t[]){0x7F, 0x27, 0x36}, 3);

    /* 锁定期间:重取种子,正确密钥也被拒(37) */
    if (st_get_seed(&s2, false)) {
        st_send_key(s2);
        st_expect_sf("T2.7 lock: correct key->7F 27 37", (const uint8_t[]){0x7F, 0x27, 0x37}, 3);
    } else {
        (void)s2;
    }

    /* 等锁定过期(10s);期间扩展会话被 S3(5s)踢回默认,顺带验证回退 */
    hcn_log_warn("  [warn] security lock wait %d ms ...\r\n", (int)HCN_UDS_SEC_LOCK_MS);
    vTaskDelay(pdMS_TO_TICKS(HCN_UDS_SEC_LOCK_MS + 300));

    /* 已被 S3 踢回默认:27 01 应被拒 */
    st_feed_sf(HCN_UDS_CAN_ID_REQ, req_2701, 2);
    st_expect_sf("T2.10 S3 timeout->default, 27 01 denied", (const uint8_t[]){0x7F, 0x27, 0x7F}, 3);

    /* 重新进扩展会话并解锁 */
    st_feed_sf(HCN_UDS_CAN_ID_REQ, req_1003, 2);
    st_clear();
    if (st_get_seed(&s3, false)) {
        st_send_key(s3);
        st_expect_sf("T2.8 correct key->67 02 (unlock)", (const uint8_t[]){0x67, 0x02}, 2);
    }

    /* 已解锁后 27 01 -> 零种子 */
    (void)st_get_seed(&s3, true);
}

static void t_vin(void) {
    static const uint8_t req_1001[2] = {0x10, 0x01};
    static const uint8_t req_2290[3] = {0x22, 0xF1, 0x90};
    uint8_t mf_ff[8];
    uint8_t mf_cf1[8];
    uint8_t mf_cf2[8];
    uint8_t payload[64];
    int total;

    /* 前置经 t_security 已在扩展会话+已解锁 */

    /* 多帧写VIN:FF 触发后校验ECU回FC */
    st_clear();
    memset(mf_ff, 0x55, sizeof(mf_ff));
    mf_ff[0] = 0x10; mf_ff[1] = 0x14;                    ///< FF, total=20
    mf_ff[2] = 0x2E; mf_ff[3] = 0xF1; mf_ff[4] = 0x90;   ///< 2E F1 90
    mf_ff[5] = s_vin[0]; mf_ff[6] = s_vin[1]; mf_ff[7] = s_vin[2];
    st_feed_raw(HCN_UDS_CAN_ID_REQ, mf_ff);
    st_expect_raw1("T1.8 FF->FC 30 08 00",
                   (const uint8_t[]){0x30, 0x08, 0x00, 0x55, 0x55, 0x55, 0x55, 0x55});

    /* 续发CF(载荷=17字节VIN,第4..10/第11..17字节) */
    memset(mf_cf1, 0x55, sizeof(mf_cf1));
    mf_cf1[0] = 0x21;                                    ///< CF SN=1
    memcpy(&mf_cf1[1], &s_vin[3], 7);
    memset(mf_cf2, 0x55, sizeof(mf_cf2));
    mf_cf2[0] = 0x22;                                    ///< CF SN=2
    memcpy(&mf_cf2[1], &s_vin[10], 7);
    st_feed_raw(HCN_UDS_CAN_ID_REQ, mf_cf1);
    st_feed_raw(HCN_UDS_CAN_ID_REQ, mf_cf2);
    st_expect_sf("T3.9 write VIN->6E F1 90", (const uint8_t[]){0x6E, 0xF1, 0x90}, 3);

    /* 读回VIN:20B多帧响应 */
    st_clear();
    st_feed_sf(HCN_UDS_CAN_ID_REQ, req_2290, 3);
    total = st_mf_collect(8, 0, payload, sizeof(payload));
    if (total == 20 && memcmp(payload, (const uint8_t[]){0x62, 0xF1, 0x90}, 3) == 0 &&
        memcmp(&payload[3], s_vin, 17) == 0) {
        st_pass("T3.10 read back VIN 20B");
    } else {
        st_fail("T3.10 read back VIN 20B", "total=%d\r\n", total);
    }

    /* F187 不可写 */
    st_clear();
    st_feed_sf(HCN_UDS_CAN_ID_REQ, (const uint8_t[]){0x2E, 0xF1, 0x87, 0x44, 0x43, 0x30, 0x30}, 7);
    st_expect_sf("T3.11 write F187->7F 2E 31", (const uint8_t[]){0x7F, 0x2E, 0x31}, 3);

    /* 回默认会话 */
    st_feed_sf(HCN_UDS_CAN_ID_REQ, req_1001, 2);
    st_clear();
}

static void t_dtc(void) {
    static const uint8_t req_1901[3] = {0x19, 0x01, 0xFF};
    static const uint8_t req_1902[3] = {0x19, 0x02, 0xFF};
    static const uint8_t req_14[4]   = {0x14, 0xFF, 0xFF, 0xFF};
    static const uint8_t req_8502[2] = {0x85, 0x02};
    static const uint8_t req_8501[2] = {0x85, 0x01};
    static const uint8_t e_1901_0[5] = {0x59, 0x01, 0xFF, 0x00, 0x00};
    static const uint8_t e_1901_1[5] = {0x59, 0x01, 0xFF, 0x00, 0x01};
    static const uint8_t e_1901_2[5] = {0x59, 0x01, 0xFF, 0x00, 0x02};
    static const uint8_t e_1902_1[7] = {0x59, 0x02, 0xFF, 0x00, 0xD2, 0x03, 0x2F};
    static const uint8_t e_1902_r[7] = {0x59, 0x02, 0xFF, 0x00, 0xD2, 0x03, 0x50};
    static const uint8_t e_14ok[4]   = {0x54, 0xFF, 0xFF, 0xFF};
    uint8_t payload[64];
    int total;

    /* 空表 */
    st_feed_sf(HCN_UDS_CAN_ID_REQ, req_1901, 3);
    st_expect_sf("T3.12 19 01 FF no DTC->0x0000", e_1901_0, 5);

    /* 注入U1203活动故障 */
    uds_dtc_report(UDS_DTC_LIN_NO_COMM, true);
    st_feed_sf(HCN_UDS_CAN_ID_REQ, req_1901, 3);
    st_expect_sf("T3.13 19 01 FF->0x0001", e_1901_1, 5);
    st_feed_sf(HCN_UDS_CAN_ID_REQ, req_1902, 3);
    st_expect_sf("T3.14 19 02 FF->U1203 st=0x2F", e_1902_1, 7);

    /* 活动故障不可清 */
    st_feed_sf(HCN_UDS_CAN_ID_REQ, req_14, 4);
    st_expect_sf("T3.15 clear active->7F 14 31", (const uint8_t[]){0x7F, 0x14, 0x31}, 3);

    /* 恢复后清除成功 */
    uds_dtc_report(UDS_DTC_LIN_NO_COMM, false);
    st_feed_sf(HCN_UDS_CAN_ID_REQ, req_14, 4);
    st_expect_sf("T3.16 clear recovered->54", e_14ok, 4);
    st_feed_sf(HCN_UDS_CAN_ID_REQ, req_1902, 3);
    st_expect_sf("T3.17 status after clear->0x50", e_1902_r, 7);

    /* 冻结(85 02)期间新故障不记录 */
    st_feed_sf(HCN_UDS_CAN_ID_REQ, req_8502, 2);
    st_expect_sf("T3.19 85 02->C5 02", (const uint8_t[]){0xC5, 0x02}, 2);
    uds_dtc_report(UDS_DTC_CAN_NO_COMM, true);
    st_feed_sf(HCN_UDS_CAN_ID_REQ, req_1902, 3);
    st_expect_sf("T3.18 frozen: 19 02 unchanged", e_1902_r, 7);

    /* 恢复记录,再注入U1204 -> 2条(11B多帧) */
    st_feed_sf(HCN_UDS_CAN_ID_REQ, req_8501, 2);
    st_expect_sf("T3.19 85 01->C5 01", (const uint8_t[]){0xC5, 0x01}, 2);
    uds_dtc_report(UDS_DTC_CAN_NO_COMM, true);
    st_clear();
    st_feed_sf(HCN_UDS_CAN_ID_REQ, req_1902, 3);
    {
        static const uint8_t e_two[11] = {
            0x59, 0x02, 0xFF, 0x00, 0xD2, 0x03, 0x50, 0x00, 0xD2, 0x04, 0x2F
        };
        total = st_mf_collect(8, 0, payload, sizeof(payload));
        if (total == 11 && memcmp(payload, e_two, 11) == 0) {
            st_pass("T-DTC two entries 11B MF");
        } else {
            st_fail("T-DTC two entries 11B MF", "total=%d\r\n", total);
        }
    }

    /* 恢复+全部清除(活动不可清,U1204已恢复故可清) */
    uds_dtc_report(UDS_DTC_CAN_NO_COMM, false);
    st_feed_sf(HCN_UDS_CAN_ID_REQ, req_14, 4);
    st_expect_sf("T-DTC clear recovered x2->54", e_14ok, 4);

    /* 清除后条目仍驻留(状态0x50/0x50):数量=2(ISO语义,14h后仍统计) */
    st_feed_sf(HCN_UDS_CAN_ID_REQ, req_1901, 3);
    st_expect_sf("T-DTC 19 01 FF counted 2 after clear", e_1901_2, 5);
}

static void t_tp_edge(void) {
    static const uint8_t req_3e00[2]  = {0x3E, 0x00};
    static const uint8_t req_3e80[2]  = {0x3E, 0x80};
    static const uint8_t req_22f187[3] = {0x22, 0xF1, 0x87};
    static const uint8_t resp_7e00[2] = {0x7E, 0x00};
    static const uint8_t e_f187[15] = {
        0x62, 0xF1, 0x87, 0x44, 0x43, 0x30, 0x30, 0x31,
        0x2D, 0x30, 0x30, 0x30, 0x30, 0x30, 0x31
    };
    uint8_t f[8];
    uint8_t n;
    uint8_t payload[64];
    int total;

    /* 功能寻址:3E保活静默,其他服务静默 */
    st_feed_sf(HCN_UDS_CAN_ID_FUNC, req_3e80, 2);
    st_expect_none("T3.23 func 3E 80 silent");
    st_feed_sf(HCN_UDS_CAN_ID_FUNC, req_22f187, 3);
    st_expect_none("T3.24 func 22 F1 87 silent");

    /* 物理寻址带抑制位:3E 80 静默 */
    st_feed_sf(HCN_UDS_CAN_ID_REQ, req_3e80, 2);
    st_expect_none("T3.25 3E 80 suppress silent");

    /* 非法SF长度 */
    memset(f, 0x55, sizeof(f));
    f[0] = 0x00; f[1] = 0x3E; f[2] = 0x00;   ///< SF len=0
    st_feed_raw(HCN_UDS_CAN_ID_REQ, f);
    st_expect_none("T1.2 SF len=0 dropped");
    memset(f, 0x55, sizeof(f));
    f[0] = 0x0A; f[1] = 0x22; f[2] = 0xF1;   ///< SF len=10>7
    st_feed_raw(HCN_UDS_CAN_ID_REQ, f);
    st_expect_none("T1.3 SF len>DLC dropped");

    /* FF总长>256 -> OVFLW流控 */
    memset(f, 0x55, sizeof(f));
    f[0] = 0x11; f[1] = 0x01;               ///< total=0x101=257>256
    st_feed_raw(HCN_UDS_CAN_ID_REQ, f);
    st_expect_raw1("T1.12 FF total>256->OVFLW",
                   (const uint8_t[]){0x32, 0x00, 0x00, 0x55, 0x55, 0x55, 0x55, 0x55});

    /* 多帧请求序号错:应放弃重组且可恢复 */
    st_clear();
    memset(f, 0x55, sizeof(f));
    f[0] = 0x10; f[1] = 0x14;               ///< 写VIN首帧
    f[2] = 0x2E; f[3] = 0xF1; f[4] = 0x90;
    st_feed_raw(HCN_UDS_CAN_ID_REQ, f);
    st_clear();
    memset(f, 0x55, sizeof(f));
    f[0] = 0x23; f[1] = 0x54; f[2] = 0x56;  ///< CF但序号=3(应=1)
    st_feed_raw(HCN_UDS_CAN_ID_REQ, f);
    st_expect_none("T1.11 CF SN mismatch dropped");
    st_feed_sf(HCN_UDS_CAN_ID_REQ, req_3e00, 2);
    st_expect_sf("T1.11 recover after SN err", resp_7e00, 2);

    /* 多帧响应:不回FC -> N_Bs超时放弃(无CF发出),且可恢复 */
    st_clear();
    st_feed_sf(HCN_UDS_CAN_ID_REQ, req_22f187, 3);
    vTaskDelay(pdMS_TO_TICKS(300));   ///< N_Bs=150ms,推进由uds_poll完成(本测试任务也调)
    n = (uint8_t)(s_st_wr - s_st_rd);
    if (n == 1 && (s_st_ring[s_st_rd & (UDS_ST_CAP_MAX - 1)].Data[0] >> 4) == 0x1) {
        st_pass("T1.13 no FC->N_Bs timeout, only FF");
    } else {
        st_fail("T1.13 no FC->N_Bs timeout, only FF", "frames=%u\r\n", n);
    }
    s_st_rd = s_st_wr;
    st_feed_sf(HCN_UDS_CAN_ID_REQ, req_3e00, 2);
    st_expect_sf("T1.13 recover after N_Bs", resp_7e00, 2);

    /* 多帧响应:BS=1 逐帧回FC */
    st_clear();
    st_feed_sf(HCN_UDS_CAN_ID_REQ, req_22f187, 3);
    total = st_mf_collect(1, 0, payload, sizeof(payload));
    if (total == 15 && memcmp(payload, e_f187, 15) == 0) {
        st_pass("T1.7 BS=1 block-FC full F187");
    } else {
        st_fail("T1.7 BS=1 block-FC full F187", "total=%d\r\n", total);
    }

    /* 单帧直通 */
    st_feed_sf(HCN_UDS_CAN_ID_REQ, req_3e00, 2);
    st_expect_sf("T1.1 SF passthrough 3E 00", resp_7e00, 2);

    /* 多帧响应默认BS=8:一次回FC收满 */
    st_clear();
    st_feed_sf(HCN_UDS_CAN_ID_REQ, req_22f187, 3);
    total = st_mf_collect(8, 0, payload, sizeof(payload));
    if (total == 15 && memcmp(payload, e_f187, 15) == 0) {
        st_pass("T1.5 default BS multi-frame F187");
    } else {
        st_fail("T1.5 default BS multi-frame F187", "total=%d\r\n", total);
    }
}

static void uds_selftest_task(void *p) {
    (void)p;
    CanPort_t *cap = uds_selftest_get_cap();

    hcn_log_info("\r\n========== UDS self-test START ==========\r\n");

    /* 干净起点:清DTC表/冻结,重置TP收发状态 */
    uds_dtc_reset_all();
    if (cap) {
        uds_module_init(cap);
    }
    s_st_active = true;
    st_clear();
    s_pass = 0;
    s_fail = 0;

    t_session();
    t_security();
    t_vin();
    t_dtc();
    t_tp_edge();

    hcn_log_info("========== UDS self-test done: %u pass / %u fail ==========\r\n",
                 s_pass, s_fail);
    s_st_active = false;
    s_st_running = false;
    vTaskDelete(NULL);
}

/* ============================ CLI 注册 ============================ */

static BaseType_t prvUdsCommand(char *pcWriteBuffer, size_t xWriteBufferLen,
                                const char *pcCommandString) {
    (void)pcCommandString;
    if (s_st_running) {
        snprintf(pcWriteBuffer, xWriteBufferLen, "\r\nUDS self-test already running\r\n");
        return pdFALSE;
    }
    s_st_running = true;
    if (xTaskCreate(uds_selftest_task, "uds_selftest", UDS_ST_TASK_STACK,
                    NULL, UDS_ST_TASK_PRIO, NULL) != pdPASS) {
        s_st_running = false;
        snprintf(pcWriteBuffer, xWriteBufferLen,
                 "\r\nUDS self-test: task create FAILED\r\n");
        return pdFALSE;
    }
    snprintf(pcWriteBuffer, xWriteBufferLen,
             "\r\nUDS self-test started, watch UART log for PASS/FAIL ...\r\n");
    return pdFALSE;
}

static const CLI_Command_Definition_t xUdsCommand = {
    "uds",
    "\r\nuds <selftest>:\r\n"
    "  uds selftest  板载UDS自测(免CAN工具,结果打印到串口日志)\r\n",
    prvUdsCommand,
    -1
};

void uds_selftest_init(void) {
    FreeRTOS_CLIRegisterCommand(&xUdsCommand);
    hcn_log_info("uds selftest: CLI registered, type 'uds selftest'\r\n");
}

#endif /* HCN_UDS_SELF_TEST */