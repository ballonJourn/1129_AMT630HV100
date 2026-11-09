/**
*
* @file hcn_lin_sig.c
*
* @brief LIN信号层框架实现 - Intel位序提取/填充,Rx信号落地,
*        Tx信号初始值;按键信号经hcn_lin_key识别(见lin_sig_swb_key_process)
*
* @ingroup PackageName
*
* @date	2026/08/26
* @author och
*
*/

#include <string.h>
#include "log/hcn_log.h"
#include "lin_module/hcn_lin_sig.h"
#include "lin_module/hcn_lin_diag.h"

#ifdef HCN_LIN_ENABLE
#include "key_module/hcn_lin_key.h"

///< 主发帧数据缓冲访问(master层提供,用于初始值覆写)
extern uint8_t *lin_master_tx_buf_ptr(uint8_t frame_id);

///< 诊断错误上报(diag层)
extern void lin_diag_err_notify(lin_err_e err, uint8_t frame_id, bool is_set);

/**
 * @brief Rx信号表(帧ID+起始位+位宽以矩阵为准)
 * @note  当前LDF(S01 LIN communication LDF_V1.0_20240620_Release)仅有
 *        SWB_01方向盘帧,18个按键信号无vehicle_param映射,经
 *        lin_sig_swb_key_process直喂hcn_lin_key识别,故此表保持空占位;
 *        后续若新增车况类信号(车速/电量等)按下方示例填表:
 * static const lin_sig_desc_t g_lin_sig_table[] = {
 *     ///< 帧0x10字节0 bit0-7:车速 raw*0.056,无效值0xFF
 *     {.frame_id = 0x10, .start_bit = 0,  .bit_len = 8, .invalid_raw = 0xFF,
 *      .veh_id = VEH_SPEED_CURRENT, .res = 0.056f, .offset = 0, .min = 0, .max = 240},
 * };
 */
static const lin_sig_desc_t g_lin_sig_table[] = {
    {.frame_id = LIN_SIG_FRAME_INVALID},  ///< 空表占位,新矩阵到位后填表
};

#define LIN_SIG_TABLE_LEN  (sizeof(g_lin_sig_table) / sizeof(g_lin_sig_table[0]))

/**
 * @brief Tx信号初始值表(规范5.2.1:上电初始过程发送初始值直到获取真实值)
 * @note  当前LDF中HMI主发信号(HMI_TakePictureReq/HMI_SDFormat)无承载帧,
 *        无主发帧,故此表保持空占位;后续新增主发帧后填表
 */
static const lin_tx_init_t g_lin_tx_init_table[] = {
    {.frame_id = LIN_SIG_FRAME_INVALID},  ///< 空表占位
};

///< Rx信号无效值连续错误计数/上报状态(与g_lin_sig_table一一对应)
static uint8_t s_sig_err_cnt[LIN_SIG_TABLE_LEN];
static bool    s_sig_err_reported[LIN_SIG_TABLE_LEN];

///< SWB_LIN_Response_Error(bit47)故障上报状态
static bool s_swb_resp_err_reported = false;

/**
 * @brief 从数据场提取信号原始值(Intel Standard位序)
 *        按16bit小端字节序拼出窗口值再右移/掩码
 */
uint32_t lin_sig_get(const uint8_t *data, uint16_t start_bit, uint8_t bit_len) {
    uint32_t val = 0;
    uint8_t first_byte = (uint8_t)(start_bit / 8);
    uint8_t shift = (uint8_t)(start_bit % 8);
    uint8_t need_bytes = (uint8_t)((shift + bit_len + 7) / 8);
    uint32_t mask = (bit_len >= 32) ? 0xFFFFFFFFu : ((1u << bit_len) - 1u);

    if (need_bytes > 4) {
        need_bytes = 4;
    }

    for (uint8_t i = 0; i < need_bytes; i++) {
        val |= ((uint32_t)data[first_byte + i]) << (8 * i);
    }

    return (val >> shift) & mask;
}

///< 向数据场填充信号原始值(读改写,跨字节安全)
void lin_sig_set(uint8_t *data, uint16_t start_bit, uint8_t bit_len, uint32_t val) {
    for (uint8_t b = 0; b < bit_len; b++) {
        uint16_t bit = start_bit + b;

        if (val & (1u << b)) {
            data[bit / 8] |= (uint8_t)(1u << (bit % 8));
        } else {
            data[bit / 8] &= (uint8_t)~(1u << (bit % 8));
        }
    }
}

///< 单个Rx信号落地:无效值->0并计数,有效值物理转换钳位(与can_store_phys同策略)
static void lin_sig_store(const lin_sig_desc_t *sig, uint32_t idx, uint32_t raw) {
    if ((sig->invalid_raw != 0) && (raw == sig->invalid_raw)) {
        vehicle_set_data(sig->veh_id, 0);

        ///< 无效值连续4次上报信号错误(规范6.3)
        if (s_sig_err_cnt[idx] < 0xFF) {
            s_sig_err_cnt[idx]++;
        }
        if ((s_sig_err_cnt[idx] >= LIN_SIG_ERR_MAX) && !s_sig_err_reported[idx]) {
            s_sig_err_reported[idx] = true;
            lin_diag_err_notify(LIN_ERR_SIGNAL, sig->frame_id, true);
        }
        return;
    }

    ///< 恢复通知
    if (s_sig_err_reported[idx]) {
        s_sig_err_reported[idx] = false;
        lin_diag_err_notify(LIN_ERR_SIGNAL, sig->frame_id, false);
    }
    s_sig_err_cnt[idx] = 0;

    float phys = (float)raw * sig->res + sig->offset;
    /* 四舍五入(>=0.5 进位), 与 can_store_phys 同策略 */
    int32_t v = (int32_t)(phys + ((phys >= 0.0f) ? 0.5f : -0.5f));

    if (v < sig->min) {
        v = sig->min;
    }
    if (v > sig->max) {
        v = sig->max;
    }

    vehicle_set_data(sig->veh_id, v);
}

/**
 * @brief SWB_01(0x31)方向盘帧按键信号识别
 * @note  位定义取自LDF Frames{SWB_01},信号为2bit瞬态状态
 *        (0=No Press,1=Press,2=Reserved,3=Error,后两者按释放处理);
 *        编号与功能对应见《方向盘按键功能定义.xlsx》,
 *        2-5=上/下/左/右,6=确认,7/9=切歌,8/10=接听/挂断,
 *        11=右滚轮(上滑/下滑/按压三信号),12=远近光,13=空调,
 *        14=返回,15=媒体,16=Home,17=静音
 */
static void lin_sig_swb_key_process(const uint8_t *data, uint8_t len) {
    if (len < 6) {
        hcn_log_error("lin swb frame len %d err!\n", len);
        return;
    }

    hcn_lin_key_on_signal(LIN_SIG_DIR_UP,        (uint8_t)lin_sig_get(data, 6, 2));
    hcn_lin_key_on_signal(LIN_SIG_DIR_DOWN,      (uint8_t)lin_sig_get(data, 0, 2));
    hcn_lin_key_on_signal(LIN_SIG_DIR_LEFT,      (uint8_t)lin_sig_get(data, 4, 2));
    hcn_lin_key_on_signal(LIN_SIG_DIR_RIGHT,     (uint8_t)lin_sig_get(data, 2, 2));
    hcn_lin_key_on_signal(LIN_SIG_CONFIRM,       (uint8_t)lin_sig_get(data, 12, 2));
    hcn_lin_key_on_signal(LIN_SIG_PREV_TRACK,    (uint8_t)lin_sig_get(data, 20, 2));
    hcn_lin_key_on_signal(LIN_SIG_PHONE_ANSWER,  (uint8_t)lin_sig_get(data, 16, 2));
    hcn_lin_key_on_signal(LIN_SIG_NEXT_TRACK,    (uint8_t)lin_sig_get(data, 22, 2));
    hcn_lin_key_on_signal(LIN_SIG_PHONE_HANGUP,  (uint8_t)lin_sig_get(data, 18, 2));
    hcn_lin_key_on_signal(LIN_SIG_SCROLL_UP,     (uint8_t)lin_sig_get(data, 24, 2));
    hcn_lin_key_on_signal(LIN_SIG_SCROLL_DOWN,   (uint8_t)lin_sig_get(data, 26, 2));
    hcn_lin_key_on_signal(LIN_SIG_SCROLL_OK,     (uint8_t)lin_sig_get(data, 28, 2));
    hcn_lin_key_on_signal(LIN_SIG_HIGH_LOW_BEAM, (uint8_t)lin_sig_get(data, 32, 2));
    hcn_lin_key_on_signal(LIN_SIG_AC,            (uint8_t)lin_sig_get(data, 34, 2));
    hcn_lin_key_on_signal(LIN_SIG_BACK,          (uint8_t)lin_sig_get(data, 36, 2));
    hcn_lin_key_on_signal(LIN_SIG_MEDIA,         (uint8_t)lin_sig_get(data, 40, 2));
    hcn_lin_key_on_signal(LIN_SIG_HOME,          (uint8_t)lin_sig_get(data, 42, 2));
    hcn_lin_key_on_signal(LIN_SIG_MUTE,          (uint8_t)lin_sig_get(data, 44, 2));
}

void lin_sig_rx_process(uint8_t frame_id, const uint8_t *data, uint8_t len) {
    if ((!data) || (len == 0)) {
        return;
    }

    for (uint32_t i = 0; i < LIN_SIG_TABLE_LEN; i++) {
        const lin_sig_desc_t *sig = &g_lin_sig_table[i];

        if (sig->frame_id != frame_id) {
            continue;
        }

        ///< 边界保护:信号超出一帧数据场长度则跳过(表配置错误)
        if ((uint16_t)(sig->start_bit + sig->bit_len) > (uint16_t)(len * 8)) {
            hcn_log_error("lin sig tbl err, frame:0x%02x start:%d len:%d\n",
                          frame_id, sig->start_bit, sig->bit_len);
            continue;
        }

        lin_sig_store(sig, i, lin_sig_get(data, sig->start_bit, sig->bit_len));
    }

    ///< SWB_01方向盘帧:按键信号识别 + 从节点响应错误监测
    if (frame_id == 0x31) {
        lin_sig_swb_key_process(data, len);

        uint32_t resp_err = lin_sig_get(data, 47, 1);
        if ((resp_err != 0) != s_swb_resp_err_reported) {
            s_swb_resp_err_reported = (resp_err != 0);
            lin_diag_err_notify(LIN_ERR_RESPONSE, 0x31, s_swb_resp_err_reported);
        }
    }
}

void lin_sig_tx_init(void) {
    for (uint32_t i = 0; i < sizeof(g_lin_tx_init_table) / sizeof(g_lin_tx_init_table[0]); i++) {
        const lin_tx_init_t *init = &g_lin_tx_init_table[i];

        if (init->frame_id == LIN_SIG_FRAME_INVALID) {
            continue;
        }

        uint8_t *tx_buf = lin_master_tx_buf_ptr(init->frame_id);
        if (!tx_buf) {
            hcn_log_error("lin tx init, frame 0x%02x not in sched!\n", init->frame_id);
            continue;
        }

        lin_sig_set(tx_buf, init->start_bit, init->bit_len, init->init_raw);
    }
}

#endif ///< HCN_LIN_ENABLE
