/**
*
* @file hcn_uart_radio.c
*
* @brief 串口收音协议(SOC与MCU通信协议V1.1 4.7/5.6节)
*
* @ingroup PackageName
*
* @date	2026/09/20
* @author och
*
* @note  MCU上报(0x1801-0x180A)由hcn_uart_common.c::mcu_msg_type_divide分发,
*        SOC控制(0x9401-0x9409)由UI/应用层调用send_mcu_radio_xxx触发
*        V1.1(1)修订: Band仅FM1/AM1有效,预设台号1-18,TS新增Stop键
*/

#include <string.h>
#include "uart_communicate/hcn_uart_common.h"
#include "uart_communicate/hcn_uart_tx.h"
#include "uart_communicate/hcn_uart_radio.h"
#include "log/hcn_log.h"
#include "utils/hcn_utils.h"

#if defined(HCN_UART_COMM_ENABLE) && defined(HCN_UART_RADIO_ENABLE)

///< 收音信息快照(UI只读)
static uart_radio_info_t g_radio_info = {0};

const uart_radio_info_t *get_radio_info(void) { return &g_radio_info; }

/**
 * @brief 获取帧数据长度
 */
static uint16_t radio_msg_data_len(const uint8_t *data) {
    uint16_t data_len = (uint16_t)(((data[6] << 8) + data[7]));
    return data_len;
}

/**
 * @brief 波段合法性检查(V1.1(1)修订:仅FM1/AM1有效)
 */
static bool radio_band_valid(uint8_t band) {
    return (band == UART_RADIO_BAND_FM1) || (band == UART_RADIO_BAND_AM1);
}

/**
 * @brief 0x1801 Tuner当前频率等信息解析
 * @note  MCU 100ms检测一次数据变化,有变化才上报(搜索过程上报较频繁)
 */
static void radio_parse_tuner_info(uint8_t *data) {
    hcn_hex_config_data_print(__FUNCTION__, ":Recv(0x)", data, radio_msg_data_len(data) + UART_MCU_MSG_MIN_LEN);
    if (radio_msg_data_len(data) != 0x05) {
        hcn_log_error("Radio tuner info len error:%d!\n",radio_msg_data_len(data));
        return;
    }

    uint16_t freq = (uint16_t)((data[8] << 8) + data[9]);
    uint8_t band = data[10];
    uint8_t preset = data[11];
    uint8_t status = data[12];

    if (!radio_band_valid(band)) {
        hcn_log_error("Radio tuner info invalid,band:%d!\n", band);
        return;
    }

#if 0
    ///< 频率搜索过程上报频繁,仅状态变化时打印
    if (!g_radio_info.info_valid || (freq != g_radio_info.freq) ||
        (band != g_radio_info.band) || (preset != g_radio_info.preset) ||
        (status != g_radio_info.status)) {
        hcn_log_info("Radio tuner:freq=%d band=%d preset=%d status=0x%02x\n",
                     freq, band, preset, status);
    }
#endif

    g_radio_info.freq = freq;
    g_radio_info.band = band;
    g_radio_info.preset = preset;
    g_radio_info.status = status;
    g_radio_info.info_valid = true;
}

/**
 * @brief 0x1802 当前波段预设频道信息解析
 * @note  协议V1.1(1)Preset Num固定18,此处按帧长自洽校验兼容6-30
 */
static void radio_parse_preset_info(uint8_t *data) {
    uint16_t data_len = radio_msg_data_len(data);
    uint8_t preset_num = data[8];

    if ((preset_num == 0) || (preset_num > UART_RADIO_PRESET_FREQ_MAX) ||
        (data_len != (uint16_t)(1 + 2 * preset_num))) {
        hcn_log_error("Radio preset info error,num:%d len:%d!\n", preset_num,
                      data_len);
        return;
    }

    g_radio_info.preset_num = preset_num;
    for (int i = 0; i < preset_num; i++) {
        g_radio_info.preset_freq[i] =
            (uint16_t)((data[9 + 2 * i] << 8) + data[10 + 2 * i]);
    }

    hcn_log_info("Radio preset num:%d\n", preset_num);
}

/**
 * @brief 0x1803 频率范围及步进信息解析
 */
static void radio_parse_range_info(uint8_t *data) {
    if (radio_msg_data_len(data) != 0x0A) {
        hcn_log_error("Radio range info len error:%d!\n",
                      radio_msg_data_len(data));
        return;
    }

    g_radio_info.fm_min_freq = (uint16_t)((data[8] << 8) + data[9]);
    g_radio_info.fm_max_freq = (uint16_t)((data[10] << 8) + data[11]);
    g_radio_info.am_min_freq = (uint16_t)((data[12] << 8) + data[13]);
    g_radio_info.am_max_freq = (uint16_t)((data[14] << 8) + data[15]);
    g_radio_info.fm_step = data[16];
    g_radio_info.am_step = data[17];
    g_radio_info.range_valid = true;

    hcn_log_info("Radio range:FM %d-%d step %d,AM %d-%d step %d\n",
                 g_radio_info.fm_min_freq, g_radio_info.fm_max_freq,
                 g_radio_info.fm_step, g_radio_info.am_min_freq,
                 g_radio_info.am_max_freq, g_radio_info.am_step);
}

#ifdef HCN_UART_RADIO_RDS_ENABLE

///< RDS信息快照(UI只读)
static uart_radio_rds_info_t g_radio_rds_info = {0};

const uart_radio_rds_info_t *get_radio_rds_info(void) {
    return &g_radio_rds_info;
}

/**
 * @brief 0x1804 RDS功能开关设置状态解析
 */
static void radio_parse_rds_setting(uint8_t *data) {
    if (radio_msg_data_len(data) != 0x01) {
        hcn_log_error("Radio rds setting len error!\n");
        return;
    }

    g_radio_rds_info.setting = data[8];
    hcn_log_info("Radio rds setting:0x%02x\n", g_radio_rds_info.setting);
}

/**
 * @brief 0x1805 RDS PTY类型解析
 */
static void radio_parse_rds_pty(uint8_t *data) {
    if (radio_msg_data_len(data) != 0x02) {
        hcn_log_error("Radio rds pty len error!\n");
        return;
    }

    g_radio_rds_info.pty_sel = data[8];
    g_radio_rds_info.pty_type = data[9];
    hcn_log_info("Radio rds pty:sel %d type %d\n", g_radio_rds_info.pty_sel,
                 g_radio_rds_info.pty_type);
}

/**
 * @brief 0x1806 RDS PS台名解析
 */
static void radio_parse_rds_ps(uint8_t *data) {
    if (radio_msg_data_len(data) != 0x08) {
        hcn_log_error("Radio rds ps len error!\n");
        return;
    }

    memcpy(g_radio_rds_info.ps, data + 8, 8);
    g_radio_rds_info.ps[8] = '\0';
    hcn_log_info("Radio rds ps:%s\n", g_radio_rds_info.ps);
}

/**
 * @brief 0x1807 RDS PI码解析
 */
static void radio_parse_rds_pi(uint8_t *data) {
    if (radio_msg_data_len(data) != 0x02) {
        hcn_log_error("Radio rds pi len error!\n");
        return;
    }

    g_radio_rds_info.pi = (uint16_t)((data[8] << 8) + data[9]);
    hcn_log_info("Radio rds pi:0x%04x\n", g_radio_rds_info.pi);
}

/**
 * @brief 0x1808 RDS RT广播文本解析
 */
static void radio_parse_rds_rt(uint8_t *data) {
    if (radio_msg_data_len(data) != 0x40) {
        hcn_log_error("Radio rds rt len error!\n");
        return;
    }

    memcpy(g_radio_rds_info.rt, data + 8, 64);
    g_radio_rds_info.rt[64] = '\0';
    hcn_log_info("Radio rds rt:%s\n", g_radio_rds_info.rt);
}

/**
 * @brief 0x1809 RDS同步时间解析
 */
static void radio_parse_rds_ct(uint8_t *data) {
    if (radio_msg_data_len(data) != 0x02) {
        hcn_log_error("Radio rds ct len error!\n");
        return;
    }

    g_radio_rds_info.hour = data[8];
    g_radio_rds_info.minute = data[9];
    hcn_log_info("Radio rds ct:%02d:%02d\n", g_radio_rds_info.hour,
                 g_radio_rds_info.minute);
}

/**
 * @brief 0x180A RDS信息状态解析
 */
static void radio_parse_rds_info(uint8_t *data) {
    if (radio_msg_data_len(data) != 0x01) {
        hcn_log_error("Radio rds info len error!\n");
        return;
    }

    g_radio_rds_info.info = data[8];
    hcn_log_info("Radio rds info:0x%02x\n", g_radio_rds_info.info);
}

#endif ///< HCN_UART_RADIO_RDS_ENABLE

void uart_mcu_radio_msg_process(uint8_t *data) {
    if (!data) {
        return;
    }

    uint16_t cmd = (uint16_t)((data[4] << 8) + data[5]);
    switch (cmd) {
        case UART_MCU_CMD_RADIO_TUNER_INFO:
            radio_parse_tuner_info(data);
            break;

        case UART_MCU_CMD_RADIO_PRESET_INFO:
            radio_parse_preset_info(data);
            break;

        case UART_MCU_CMD_RADIO_RANGE_INFO:
            radio_parse_range_info(data);
            break;

#ifdef HCN_UART_RADIO_RDS_ENABLE
        case UART_MCU_CMD_RADIO_RDS_SETTING:
            radio_parse_rds_setting(data);
            break;

        case UART_MCU_CMD_RADIO_RDS_PTY:
            radio_parse_rds_pty(data);
            break;

        case UART_MCU_CMD_RADIO_RDS_PS:
            radio_parse_rds_ps(data);
            break;

        case UART_MCU_CMD_RADIO_RDS_PI:
            radio_parse_rds_pi(data);
            break;

        case UART_MCU_CMD_RADIO_RDS_RT:
            radio_parse_rds_rt(data);
            break;

        case UART_MCU_CMD_RADIO_RDS_CT:
            radio_parse_rds_ct(data);
            break;

        case UART_MCU_CMD_RADIO_RDS_INFO:
            radio_parse_rds_info(data);
            break;
#endif ///< HCN_UART_RADIO_RDS_ENABLE

        default:
            break;
    }
}

/**
 * @brief 预设台号合法性检查(1-18,V1.1(1)修订原1-6)
 */
static bool radio_preset_valid(uint8_t preset) {
    if ((preset < 1) || (preset > UART_RADIO_PRESET_NUM_MAX)) {
        hcn_log_error("Invalid radio preset num:%d!\n", preset);
        return false;
    }

    return true;
}

int send_mcu_radio_set_freq(uint16_t freq) {
    hcn_mcu_msg_t *msg = uart_alloc_msg();
    if (msg != NULL) {
        msg->buffer[2] = 0x00;
        msg->buffer[3] = 0x01;
        msg->buffer[4] = (UART_MCU_CMD_RADIO_SET_FREQ >> 8) & 0xff;
        msg->buffer[5] = (UART_MCU_CMD_RADIO_SET_FREQ & 0xff);
        msg->buffer[6] = 0x00;
        msg->buffer[7] = 0x02;
        msg->buffer[8] = (uint8_t)((freq >> 8) & 0xff);
        msg->buffer[9] = (uint8_t)(freq & 0xff);
        msg->buffer[10] = uart_mcu_calc_crc(msg->buffer);
        msg->buffer[11] = UART_MCU_MSG_TAIL;
        return send_mcu_msg(msg);
    }

    return -1;
}

int send_mcu_radio_ts_event(uint8_t key) {
    hcn_mcu_msg_t *msg = uart_alloc_msg();
    if (msg != NULL) {
        msg->buffer[2] = 0x00;
        msg->buffer[3] = 0x01;
        msg->buffer[4] = (UART_MCU_CMD_RADIO_TS_EVENT >> 8) & 0xff;
        msg->buffer[5] = (UART_MCU_CMD_RADIO_TS_EVENT & 0xff);
        msg->buffer[6] = 0x00;
        msg->buffer[7] = 0x01;
        msg->buffer[8] = key;
        msg->buffer[9] = uart_mcu_calc_crc(msg->buffer);
        msg->buffer[10] = UART_MCU_MSG_TAIL;
        return send_mcu_msg(msg);
    }

    return -1;
}

int send_mcu_radio_save_preset(uint8_t preset) {
    if (!radio_preset_valid(preset)) {
        return -1;
    }

    hcn_mcu_msg_t *msg = uart_alloc_msg();
    if (msg != NULL) {
        msg->buffer[2] = 0x00;
        msg->buffer[3] = 0x01;
        msg->buffer[4] = (UART_MCU_CMD_RADIO_SAVE_PRESET >> 8) & 0xff;
        msg->buffer[5] = (UART_MCU_CMD_RADIO_SAVE_PRESET & 0xff);
        msg->buffer[6] = 0x00;
        msg->buffer[7] = 0x01;
        msg->buffer[8] = preset;
        msg->buffer[9] = uart_mcu_calc_crc(msg->buffer);
        msg->buffer[10] = UART_MCU_MSG_TAIL;
        return send_mcu_msg(msg);
    }

    return -1;
}

int send_mcu_radio_load_preset(uint8_t preset) {
    if (!radio_preset_valid(preset)) {
        return -1;
    }

    hcn_mcu_msg_t *msg = uart_alloc_msg();
    if (msg != NULL) {
        msg->buffer[2] = 0x00;
        msg->buffer[3] = 0x01;
        msg->buffer[4] = (UART_MCU_CMD_RADIO_LOAD_PRESET >> 8) & 0xff;
        msg->buffer[5] = (UART_MCU_CMD_RADIO_LOAD_PRESET & 0xff);
        msg->buffer[6] = 0x00;
        msg->buffer[7] = 0x01;
        msg->buffer[8] = preset;
        msg->buffer[9] = uart_mcu_calc_crc(msg->buffer);
        msg->buffer[10] = UART_MCU_MSG_TAIL;
        return send_mcu_msg(msg);
    }

    return -1;
}

int send_mcu_radio_get_tuner_info(void) {
    hcn_mcu_msg_t *msg = uart_alloc_msg();
    if (msg != NULL) {
        msg->buffer[2] = 0x00;
        msg->buffer[3] = 0x01;
        msg->buffer[4] = (UART_MCU_CMD_RADIO_GET_TUNER >> 8) & 0xff;
        msg->buffer[5] = (UART_MCU_CMD_RADIO_GET_TUNER & 0xff);
        msg->buffer[6] = 0x00;
        msg->buffer[7] = 0x00;
        msg->buffer[8] = uart_mcu_calc_crc(msg->buffer);
        msg->buffer[9] = UART_MCU_MSG_TAIL;
        return send_mcu_msg(msg);
    }

    return -1;
}

int send_mcu_radio_get_preset_info(void) {
    hcn_mcu_msg_t *msg = uart_alloc_msg();
    if (msg != NULL) {
        msg->buffer[2] = 0x00;
        msg->buffer[3] = 0x01;
        msg->buffer[4] = (UART_MCU_CMD_RADIO_GET_PRESET >> 8) & 0xff;
        msg->buffer[5] = (UART_MCU_CMD_RADIO_GET_PRESET & 0xff);
        msg->buffer[6] = 0x00;
        msg->buffer[7] = 0x00;
        msg->buffer[8] = uart_mcu_calc_crc(msg->buffer);
        msg->buffer[9] = UART_MCU_MSG_TAIL;
        return send_mcu_msg(msg);
    }

    return -1;
}

int send_mcu_radio_get_range_info(void) {
    hcn_mcu_msg_t *msg = uart_alloc_msg();
    if (msg != NULL) {
        msg->buffer[2] = 0x00;
        msg->buffer[3] = 0x01;
        msg->buffer[4] = (UART_MCU_CMD_RADIO_GET_RANGE >> 8) & 0xff;
        msg->buffer[5] = (UART_MCU_CMD_RADIO_GET_RANGE & 0xff);
        msg->buffer[6] = 0x00;
        msg->buffer[7] = 0x00;
        msg->buffer[8] = uart_mcu_calc_crc(msg->buffer);
        msg->buffer[9] = UART_MCU_MSG_TAIL;
        return send_mcu_msg(msg);
    }

    return -1;
}

#ifdef HCN_UART_RADIO_RDS_ENABLE

int send_mcu_radio_set_rds_setting(uint8_t item, uint8_t value) {
    if ((item > UART_RADIO_RDS_ITEM_PTY) ||
        ((item != UART_RADIO_RDS_ITEM_PTY) && (value > 1))) {
        hcn_log_error("Invalid rds setting item:%d value:%d!\n", item, value);
        return -1;
    }

    hcn_mcu_msg_t *msg = uart_alloc_msg();
    if (msg != NULL) {
        msg->buffer[2] = 0x00;
        msg->buffer[3] = 0x01;
        msg->buffer[4] = (UART_MCU_CMD_RADIO_SET_RDS >> 8) & 0xff;
        msg->buffer[5] = (UART_MCU_CMD_RADIO_SET_RDS & 0xff);
        msg->buffer[6] = 0x00;
        msg->buffer[7] = 0x02;
        msg->buffer[8] = item;
        msg->buffer[9] = value;
        msg->buffer[10] = uart_mcu_calc_crc(msg->buffer);
        msg->buffer[11] = UART_MCU_MSG_TAIL;
        return send_mcu_msg(msg);
    }

    return -1;
}

int send_mcu_radio_get_rds_setting(void) {
    hcn_mcu_msg_t *msg = uart_alloc_msg();
    if (msg != NULL) {
        msg->buffer[2] = 0x00;
        msg->buffer[3] = 0x01;
        msg->buffer[4] = (UART_MCU_CMD_RADIO_GET_RDS >> 8) & 0xff;
        msg->buffer[5] = (UART_MCU_CMD_RADIO_GET_RDS & 0xff);
        msg->buffer[6] = 0x00;
        msg->buffer[7] = 0x00;
        msg->buffer[8] = uart_mcu_calc_crc(msg->buffer);
        msg->buffer[9] = UART_MCU_MSG_TAIL;
        return send_mcu_msg(msg);
    }

    return -1;
}

#endif ///< HCN_UART_RADIO_RDS_ENABLE

#endif ///< HCN_UART_COMM_ENABLE && HCN_UART_RADIO_ENABLE
