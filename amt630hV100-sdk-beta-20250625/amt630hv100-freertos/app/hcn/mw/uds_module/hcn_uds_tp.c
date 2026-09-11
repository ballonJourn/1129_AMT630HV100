/**
*
* @file hcn_uds_tp.c
*
* @brief ISO-TP(CAN传输层)实现 - ISO 15765-2,轻量非阻塞版
*        收(can rx上下文):SF直通上抛;FF/CF静态缓冲重组(256B上限,SN校验,
*            N_Cr=150ms超时由poll复位),FF后回FC(CTS,BS=8)
*        发(poll状态机推进):SF请求即直发;FF请求即发首帧,随后WAIT_FC->
*            SEND_CF两态推进;流控帧单槽暂存,块间等FC(N_Bs=150ms超时放弃),
*            帧间按STmin的tick差延时;单帧发送失败(N_As)由下个tick重试一次
*        DLC恒8,未用字节填55h(规范2.2)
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

///< PCI类型(帧首字节高4bit)
#define UDS_TP_PCI_SF      (0x0u)  ///< Single Frame
#define UDS_TP_PCI_FF      (0x1u)  ///< First Frame
#define UDS_TP_PCI_CF      (0x2u)  ///< Consecutive Frame
#define UDS_TP_PCI_FC      (0x3u)  ///< Flow Control

///< 流控帧状态
#define UDS_TP_FC_FS_CTS   (0x0u)
#define UDS_TP_FC_FS_WT    (0x1u)
#define UDS_TP_FC_FS_OVFLW (0x2u)

///< 定时参数(规范表9)
#define UDS_TP_N_BS_MS     (150u)   ///< 发送方等流控帧超时
#define UDS_TP_N_CR_MS     (150u)   ///< 接收方连续帧间隔超时
#define UDS_TP_CAN_DLC     (8u)
#define UDS_TP_PAD_BYTE    (0x55u)  ///< 未用字节填充值
#define UDS_TP_CF_RETRY    (1u)     ///< 单帧发送失败重试次数(N_As兜底)
#define UDS_TP_CAN_WR_TMO_MS (50u)   ///< iCanWrite有界等待:池满/总线异常时上限(msec)
                                     ///< (iCanWrite xBlockTime=0为无界等待,会卡死调用它的can rx线程)

///< 发送状态机状态
typedef enum {
    UDS_TP_TX_IDLE = 0,     ///< 空闲
    UDS_TP_TX_WAIT_FC,      ///< 首帧已发,等流控帧
    UDS_TP_TX_SEND_CF,      ///< 连续帧发送中(块间等FC同此态)
} uds_tp_tx_state_e;

///< 接收重组状态
typedef struct {
    bool       active;
    uint16_t   total;       ///< 报文总长
    uint16_t   got;         ///< 已收字节数
    uint8_t    next_sn;     ///< 期望的连续帧序号
    TickType_t last_tick;   ///< 最近一帧时刻(N_Cr计时基准)
    uint8_t    buf[UDS_BUF_MAX];
} uds_tp_rx_t;

///< 发送状态
typedef struct {
    uds_tp_tx_state_e state;
    uint8_t    buf[UDS_BUF_MAX];
    uint16_t   len;
    uint16_t   sent;        ///< 已发字节数(含首帧捎带的6B)
    uint8_t    sn;          ///< 下一连续帧序号
    uint8_t    bs;          ///< 当前块大小(0=不限)
    uint8_t    in_block;    ///< 本块已发帧数
    uint16_t   stmin;       ///< 帧间隔ms
    TickType_t wait_start;  ///< 本次等流控帧起始时刻
    TickType_t next_tx;     ///< 下一帧最早发送时刻(STmin)
    uint8_t    retry;       ///< 单帧发送失败剩余重试
} uds_tp_tx_t;

///< 流控帧单槽(rx_feed写入,状态机消费,新帧覆盖旧帧)
typedef struct {
    bool     valid;
    uint8_t  fs;
    uint8_t  bs;
    uint16_t stmin;
} uds_tp_fc_t;

static uds_tp_rx_t  s_rx;
static uds_tp_tx_t  s_tx;
static uds_tp_fc_t  s_fc;
static CanPort_t   *s_cap;
static uds_tp_ind_t s_ind;

///< STmin编码解析:00-7Fh=ms,F1-F9h=100-900us(按1ms向上取整),其余按0
static uint16_t tp_stmin_decode(uint8_t v) {
    if (v <= 0x7F) {
        return v;
    }
    if (v >= 0xF1 && v <= 0xF9) {
        return 1;
    }
    return 0;
}

///< 裸帧发送(8字节已含填充),非阻塞
static bool tp_send_raw(const uint8_t *frame) {
    CanMsg msg;
    memset(&msg, 0, sizeof(msg));
    msg.IDE = CAN_Id_Standard;
    msg.DLC = UDS_TP_CAN_DLC;
    msg.StdId = HCN_UDS_CAN_ID_RSP;
    memcpy(msg.Data, frame, UDS_TP_CAN_DLC);
#ifdef HCN_UDS_SELF_TEST
    if (uds_selftest_absorb(&msg)) {
        return true;  ///< 自测模式:帧被自测模块捕获,不实际发送
    }
#endif
    return iCanWrite(s_cap, &msg, 1, pdMS_TO_TICKS(UDS_TP_CAN_WR_TMO_MS)) == 1;
}

///< 发送流控帧(接收方向,通知测试仪我方接收参数)
static void tp_send_fc(uint8_t fs, uint8_t bs, uint8_t stmin_raw) {
    uint8_t f[UDS_TP_CAN_DLC];
    memset(f, UDS_TP_PAD_BYTE, sizeof(f));
    f[0] = (uint8_t)(UDS_TP_PCI_FC << 4) | fs;
    f[1] = bs;
    f[2] = stmin_raw;
    (void)tp_send_raw(f);
}

///< 发送状态机复位
static void tx_reset(void) {
    s_tx.state = UDS_TP_TX_IDLE;
    s_tx.retry = 0;
}

void uds_tp_init(uds_tp_ind_t ind, CanPort_t *cap) {
    memset(&s_rx, 0, sizeof(s_rx));
    memset(&s_tx, 0, sizeof(s_tx));
    memset(&s_fc, 0, sizeof(s_fc));
    s_ind = ind;
    s_cap = cap;
}

#ifdef HCN_UDS_SELF_TEST
CanPort_t *uds_selftest_get_cap(void) {
    return s_cap;
}
#endif

bool uds_tp_tx_busy(void) {
    return s_tx.state != UDS_TP_TX_IDLE;
}

bool uds_tp_tx_req(const uint8_t *data, uint16_t len) {
    if (!s_cap || !data || len == 0 || len > UDS_BUF_MAX) {
        return false;
    }
    if (uds_tp_tx_busy()) {
        return false;  ///< 上一响应未发完,由调用方丢弃并记日志
    }

    uint8_t f[UDS_TP_CAN_DLC];

    if (len <= 7) {
        ///< 单帧:请求上下文直接发完
        memset(f, UDS_TP_PAD_BYTE, sizeof(f));
        f[0] = (uint8_t)(UDS_TP_PCI_SF << 4) | (uint8_t)len;
        memcpy(&f[1], data, len);
        (void)tp_send_raw(f);
        return true;
    }

    ///< 首帧:拷贝响应,发首帧,转等流控
    memcpy(s_tx.buf, data, len);
    s_tx.len = len;
    s_tx.sent = 6;
    s_tx.sn = 1;
    s_tx.in_block = 0;
    s_tx.retry = 0;
    memset(f, UDS_TP_PAD_BYTE, sizeof(f));
    f[0] = (uint8_t)(UDS_TP_PCI_FF << 4) | (uint8_t)((len >> 8) & 0x0F);
    f[1] = (uint8_t)(len & 0xFF);
    memcpy(&f[2], data, 6);
    if (!tp_send_raw(f)) {
        tx_reset();
        hcn_log_error("uds tp tx: ff fail\r\n");
        return true;  ///< 请求已受理(首帧丢失由测试仪N_Bs超时发现)
    }
    s_tx.state = UDS_TP_TX_WAIT_FC;
    s_tx.wait_start = xTaskGetTickCount();
    return true;
}

///< 消费单槽流控帧,返回:0=CTS 1=未到/无 2=溢出放弃
static int tx_take_fc(void) {
    if (!s_fc.valid) {
        return 1;
    }
    s_fc.valid = false;
    if (s_fc.fs == UDS_TP_FC_FS_CTS) {
        return 0;
    }
    if (s_fc.fs == UDS_TP_FC_FS_OVFLW) {
        return 2;
    }
    return 1;  ///< WAIT:继续等(N_Bs总超时兜底,规范N_WFTmax=0)
}

///< 发送状态机推进(uds_poll调用,约10ms节拍)
static void tx_poll(void) {
    TickType_t now = xTaskGetTickCount();

    if (s_tx.state == UDS_TP_TX_WAIT_FC) {
        int r = tx_take_fc();
        if (r == 2) {
            hcn_log_error("uds tp tx: fc overflow\r\n");
            tx_reset();
            return;
        }
        if (r == 1) {
            if ((uint32_t)(now - s_tx.wait_start) > UDS_TP_N_BS_MS) {
                hcn_log_error("uds tp tx: no fc(n_bs timeout)\r\n");
                tx_reset();
            }
            return;
        }
        ///< CTS:取块大小与帧间隔,转连续帧发送
        s_tx.bs = s_fc.bs;
        s_tx.stmin = s_fc.stmin;
        s_tx.in_block = 0;
        s_tx.next_tx = now;
        s_tx.state = UDS_TP_TX_SEND_CF;
    }

    if (s_tx.state != UDS_TP_TX_SEND_CF) {
        return;
    }

    ///< 连续帧:逐帧发送(帧间按STmin,块满等下一FC)
    while (s_tx.sent < s_tx.len) {
        if (s_tx.bs != 0 && s_tx.in_block >= s_tx.bs) {
            ///< 块间等流控
            int r = tx_take_fc();
            if (r == 2) {
                tx_reset();
                return;
            }
            if (r == 1) {
                if ((uint32_t)(now - s_tx.wait_start) > UDS_TP_N_BS_MS) {
                    hcn_log_error("uds tp tx: block fc timeout\r\n");
                    tx_reset();
                }
                return;
            }
            s_tx.bs = s_fc.bs;
            s_tx.stmin = s_fc.stmin;
            s_tx.in_block = 0;
            s_tx.next_tx = now;
        }
        if ((int32_t)(now - s_tx.next_tx) < 0) {
            return;  ///< STmin间隔未到,下个tick再发
        }

        uint8_t f[UDS_TP_CAN_DLC];
        memset(f, UDS_TP_PAD_BYTE, sizeof(f));
        f[0] = (uint8_t)(UDS_TP_PCI_CF << 4) | s_tx.sn;
        s_tx.sn = (s_tx.sn + 1) & 0x0F;
        uint16_t left = s_tx.len - s_tx.sent;
        uint16_t cpy = (left > 7) ? 7 : left;
        memcpy(&f[1], &s_tx.buf[s_tx.sent], cpy);

        if (!tp_send_raw(f)) {
            ///< 发送失败(N_As兜底):有限重试
            if (s_tx.retry < UDS_TP_CF_RETRY) {
                s_tx.retry++;
                s_tx.next_tx = now + 1;  ///< 下个tick重发本帧
                ///< 回退序号与已发计数(本帧未发出)
                s_tx.sn = (s_tx.sn + 15) & 0x0F;
                return;
            }
            hcn_log_error("uds tp tx: cf fail abort\r\n");
            tx_reset();
            return;
        }
        s_tx.retry = 0;
        s_tx.sent += cpy;
        s_tx.in_block++;
        s_tx.next_tx = now + s_tx.stmin;
        if (s_tx.bs != 0 && s_tx.in_block >= s_tx.bs) {
            s_tx.wait_start = now;  ///< 块末帧已发,开始等下一FC(N_Bs计时)
        }
    }

    tx_reset();  ///< 全部发完
}

///< 接收方向:重组超时复位(uds_poll调用)
static void rx_poll(void) {
    if (s_rx.active &&
        (uint32_t)(xTaskGetTickCount() - s_rx.last_tick) > UDS_TP_N_CR_MS) {
        s_rx.active = false;
        hcn_log_warn("uds tp rx: n_cr timeout, abort\r\n");
    }
}

void uds_tp_poll(void) {
    tx_poll();
    rx_poll();
}

///< 诊断ID上的帧输入(true=已消费),is_func=功能寻址(仅单帧有意义)
static bool tp_rx_handle(CanMsg *pMsg, bool is_func) {
    if (!pMsg || pMsg->IDE != CAN_Id_Standard || pMsg->DLC < 1) {
        return true;
    }
    const uint8_t *d = pMsg->Data;
    uint8_t pci = d[0] >> 4;

    ///< 功能寻址仅支持单帧
    if (is_func && pci != UDS_TP_PCI_SF) {
        return true;
    }

    switch (pci) {
    case UDS_TP_PCI_SF: {
        uint8_t len = d[0] & 0x0F;
        if (len == 0 || pMsg->DLC < (uint8_t)(len + 1)) {
            hcn_log_warn("uds tp rx: sf len err\r\n");
            return true;
        }
        if (is_func && (d[1] & 0x7F) != 0x3E) {
            ///< 功能寻址仅处理TesterPresent类全局请求,其余静默
            ///< (避免多ECU同时响应造成总线冲突)
            return true;
        }
        s_ind(&d[1], len, is_func);
        return true;
    }
    case UDS_TP_PCI_FF: {
        uint16_t total = (uint16_t)(((d[0] & 0x0F) << 8) | d[1]);
        if (total < 8 || total > UDS_BUF_MAX) {
            hcn_log_warn("uds tp rx: ff total %d over\r\n", total);
            tp_send_fc(UDS_TP_FC_FS_OVFLW, 0, 0);
            return true;
        }
        s_rx.active = true;
        s_rx.total = total;
        s_rx.got = 6;
        s_rx.next_sn = 1;
        s_rx.last_tick = xTaskGetTickCount();
        memcpy(s_rx.buf, &d[2], 6);
        ///< 首帧后回流控:CTS+我方接收参数(块大小按配置,不要求帧间隔)
        tp_send_fc(UDS_TP_FC_FS_CTS, HCN_UDS_TP_BS, 0);
        return true;
    }
    case UDS_TP_PCI_CF: {
        if (!s_rx.active) {
            return true;  ///< 无首帧,静默丢弃
        }
        if ((uint32_t)(xTaskGetTickCount() - s_rx.last_tick) > UDS_TP_N_CR_MS) {
            s_rx.active = false;
            hcn_log_warn("uds tp rx: n_cr timeout, abort\r\n");
            return true;
        }
        s_rx.last_tick = xTaskGetTickCount();
        uint8_t sn = d[0] & 0x0F;
        if (sn != s_rx.next_sn) {
            hcn_log_error("uds tp rx: sn %d!=%d, abort\r\n", sn, s_rx.next_sn);
            s_rx.active = false;
            return true;
        }
        s_rx.next_sn = (s_rx.next_sn + 1) & 0x0F;
        uint16_t room = s_rx.total - s_rx.got;
        uint16_t cpy = (room > 7) ? 7 : room;
        memcpy(&s_rx.buf[s_rx.got], &d[1], cpy);
        s_rx.got += cpy;
        if (s_rx.got >= s_rx.total) {
            s_rx.active = false;
            s_ind(s_rx.buf, s_rx.total, is_func);
        }
        return true;
    }
    case UDS_TP_PCI_FC: {
        ///< 发送方向的流控帧,单槽暂存(新帧覆盖旧帧)
        s_fc.valid = true;
        s_fc.fs = d[0] & 0x0F;
        s_fc.bs = d[1];
        s_fc.stmin = tp_stmin_decode(d[2]);
        return true;
    }
    default:
        return true;
    }
}

/* ============================ 模块入口(供hcn_uds挂接层调用) ============================ */

///< TP重组完成回调:直接进DCM分发(can rx任务上下文,处理非阻塞)
static void tp_ind(const uint8_t *data, uint16_t len, bool is_func) {
    uds_dcm_dispatch(data, len, is_func);
}

int uds_module_init(CanPort_t *cap) {
    if (!cap) {
        hcn_log_error("uds: can port null!\r\n");
        return -1;
    }
    uds_tp_init(tp_ind, cap);
    hcn_log_info("uds module init ok! req=0x%x rsp=0x%x\r\n",
                 HCN_UDS_CAN_ID_REQ, HCN_UDS_CAN_ID_RSP);
    return 0;
}

bool uds_can_rx_feed(CanMsg *pMsg) {
    if (!pMsg || pMsg->IDE != CAN_Id_Standard) {
        return false;
    }
    if (pMsg->StdId == HCN_UDS_CAN_ID_REQ) {
        return tp_rx_handle(pMsg, false);  ///< 物理寻址(含发送方向的FC帧)
    }
    if (pMsg->StdId == HCN_UDS_CAN_ID_FUNC) {
        return tp_rx_handle(pMsg, true);   ///< 功能寻址(仅单帧)
    }
    return false;
}

void uds_poll(void) {
    uds_tp_poll();
    uds_dcm_poll();
}

#endif /* HCN_UDS_ENABLE */
