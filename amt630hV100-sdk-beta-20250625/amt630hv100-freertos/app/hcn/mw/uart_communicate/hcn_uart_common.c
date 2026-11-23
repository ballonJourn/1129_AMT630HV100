/**
*
* @file hcn_uart_common.c
*
* @brief This message displayed in Doxygen Files index
*
* @ingroup PackageName
* (note: this needs exactly one @defgroup somewhere)
*
* @date	2025/09/29 09:36
* @author och
*
*/

#include <string.h>
#include <FreeRTOS.h>
#include "uart_communicate/hcn_uart_common.h"
#include "uart_communicate/hcn_uart_parse_cmd.h"
#include "uart_communicate/hcn_uart_tx.h"
#include "uart_communicate/hcn_uart_send_cmd.h"
#include "uart_communicate/hcn_uart_radio.h"
#include "uart_mcu_update/hcn_uart_mcu_update.h"
#include "dashboard_state/hcn_dev_state.h"
#include "log/hcn_log.h"
#include "utils/hcn_utils.h"
#include "queue.h"
#include "timers.h"
#include "semphr.h"
#include "rtc.h"

#ifdef HCN_UART_COMM_ENABLE

#define UPDATE_MCU_DEBUG

#undef MCU_DATE_TIME_DEBUG

static SystemTime_t g_data_time = {0};
static bool is_mcu_req_update = false;

///< MCU消息静态池:收发共用,替代每帧malloc/free
static hcn_mcu_msg_t g_mcu_msg_pool[UART_MCU_MSG_POOL_SIZE];
static uint16_t g_mcu_msg_free_stack[UART_MCU_MSG_POOL_SIZE];
static uint16_t g_mcu_msg_free_top = 0;
static uint8_t g_mcu_msg_in_use[(UART_MCU_MSG_POOL_SIZE + 7) / 8];
static bool g_mcu_msg_pool_inited = false;

static void mcu_msg_pool_init(void) {
    memset(g_mcu_msg_in_use, 0, sizeof(g_mcu_msg_in_use));
    g_mcu_msg_free_top = 0;
    for (int i = UART_MCU_MSG_POOL_SIZE - 1; i >= 0; i--) {
        g_mcu_msg_free_stack[g_mcu_msg_free_top++] = (uint16_t)i;
    }
    g_mcu_msg_pool_inited = true;
}

hcn_mcu_msg_t *mcu_msg_pool_alloc(void) {
    hcn_mcu_msg_t *msg = NULL;

    portENTER_CRITICAL();
    if (!g_mcu_msg_pool_inited) {
        mcu_msg_pool_init();
    }
    if (g_mcu_msg_free_top > 0) {
        uint16_t idx = g_mcu_msg_free_stack[--g_mcu_msg_free_top];
        g_mcu_msg_in_use[idx / 8] |= (uint8_t)(1 << (idx % 8));
        msg = &g_mcu_msg_pool[idx];
    }
    portEXIT_CRITICAL();

    return msg;
}

void mcu_msg_pool_free(hcn_mcu_msg_t *msg) {
    if (msg == NULL) {
        return;
    }

    if ((msg < &g_mcu_msg_pool[0]) ||
        (msg >= &g_mcu_msg_pool[UART_MCU_MSG_POOL_SIZE])) {
        hcn_log_error("Invalid pool msg ptr:%p!\n", (void *)msg);
        return;
    }

    uint16_t idx = (uint16_t)(msg - g_mcu_msg_pool);
    portENTER_CRITICAL();
    if (g_mcu_msg_in_use[idx / 8] & (uint8_t)(1 << (idx % 8))) {
        g_mcu_msg_in_use[idx / 8] &= (uint8_t)~(1 << (idx % 8));
        g_mcu_msg_free_stack[g_mcu_msg_free_top++] = idx;
    } else {
        hcn_log_error("Double free pool msg idx:%d!\n", idx);
    }
    portEXIT_CRITICAL();
}

static void soc_ack_mcu_process(uint8_t *data) {
    if (!data) {
        hcn_log_error("recv null pointer!\n");
        return;
    }
}

bool mcu_req_update_state(void) {
    return is_mcu_req_update;
}

static void parse_timing_mcu_time(uint8_t *data) {
    g_data_time.tm_year = bcd_2_decimal(data[9]) *100 + bcd_2_decimal(data[10]);
    g_data_time.tm_mon = bcd_2_decimal(data[11]);
    g_data_time.tm_mday = bcd_2_decimal(data[12]);
    g_data_time.tm_hour = bcd_2_decimal(data[13]);
    g_data_time.tm_min = bcd_2_decimal(data[14]);
    g_data_time.tm_sec = bcd_2_decimal(data[15]);

#ifdef MCU_DATE_TIME_DEBUG
    hcn_log_info("date time:%04d/%02d/%02d %02d:%02d:%02d\n", g_data_time.tm_year,
           g_data_time.tm_mon, g_data_time.tm_mday, g_data_time.tm_hour,
           g_data_time.tm_min, g_data_time.tm_sec);
#endif
}

SystemTime_t get_mcu_time(void) { return g_data_time; }

static void timing_info_process(uint8_t *data) {
    if (!data) {
        hcn_log_error("recv null pointer!\n");
        return;
    }

    uint16_t cmd_code = ((data[4] << 8) + data[5]);
    switch (cmd_code) {
        case UART_MCU_CMD_REPORT_TIME_INFO:
            parse_timing_mcu_time(data);
            break;

        case UART_MCU_CMD_ACK_TIME_SET:
            break;

        default:
            break;
    }
}

static void mcu_update_process(uint8_t *data) {
    if (!data) {
        hcn_log_error("recv null pointer!\n");
        return;
    }

#ifdef UPDATE_MCU_DEBUG
    uint16_t data_len_tmp = ((data[6] << 8) + data[7]);
    hcn_hex_config_data_print(__FUNCTION__, ":Recv(0x)", data,
                                    data_len_tmp + UART_MCU_MSG_MIN_LEN);
#endif

    if (!get_check_self_state()) {
        return;
    }    

    uint16_t cmd_code = ((data[4] << 8) + data[5]);

    extern bool get_handshake_state(void);
    if (!get_handshake_state()) {
        uint8_t ack_code_temp = data[8];
        if (cmd_code == MSG_CMD_MCU_ACK_STATE 
            && ack_code_temp == ACK_MCU_IAP_IS_READY && !is_mcu_req_update) {
            is_mcu_req_update = true;
        }
    }

    uint8_t type = get_mcu_update_type();
    if (type || is_mcu_req_update) {
#ifndef HCN_MCU_PROTOCOL_UPDATE_ENABLE
        switch (cmd_code) {
            case UART_CONTINUE_UPDATE_MCU_CMD:
                mcu_update_msg_continue();
                break;

            case UART_RESEND_MCU_MSG_CMD:
                mcu_update_msg_resend();
                break;

            case UART_UPDATE_MCU_AGAIN_CMD:
                mcu_update_msg_data_fail();
                break;

            default:
                break;
        }
#else
        if (cmd_code == MSG_CMD_MCU_ACK_STATE) {
            uint8_t ack_code = data[8];
            parse_mcu_update_msg(ack_code);
        }
#endif
    }
}

static void mcu_msg_type_divide(uint8_t *data) {
    if (!data) {
        hcn_log_error("recv null pointer!\n");
        return;
    }

    uint16_t cmd_type = ((data[UART_MCU_CMD_L_ADDR] << 8) + 
                        data[UART_MCU_CMD_H_ADDR]);
    if (cmd_type <= UART_MCU_NORMAL_END_CMD) {
        uart_mcu_parse_add_task(data);
    } else if (cmd_type >= UART_MCU_TIMING_START_CMD &&
               cmd_type <= UART_MCU_TIMING_END_CMD) {
        timing_info_process(data);
    } else if (cmd_type >= UART_MCU_UPDATE_STAT_CMD &&
               cmd_type <= UART_MCU_UPDATE_END_CMD) {
#ifdef HCN_UART_MCU_UPDATE_ENABLE
        mcu_update_process(data);
#endif
    } else if (cmd_type >= UART_MCU_RADIO_START_CMD &&
               cmd_type <= UART_MCU_RADIO_END_CMD) {
#ifdef HCN_UART_RADIO_ENABLE
        uart_mcu_radio_msg_process(data);
#endif
    } else if (cmd_type >= UART_MCU_SOC_REQ_START_CMD &&
               cmd_type <= UART_MCU_SOC_REQ_END_CMD) {
        soc_ack_mcu_process(data);
    }
}

uint8_t uart_mcu_calc_crc(uint8_t *buffer) {
    int i = 0;
    uint8_t calc_crc = 0;
    uint16_t data_len = ((buffer[6] << 8) + buffer[7]);
    /* 加固(2026-11-11): 线上长度字段未校验会造成读越界, 与 rx 线程帧长校验同源 */
    if (data_len > UART_MCU_MSG_MAX_LEN - UART_MCU_MSG_MIN_LEN) {
        data_len = UART_MCU_MSG_MAX_LEN - UART_MCU_MSG_MIN_LEN;
    }

    if (buffer) {
        for (i = 0; i <= data_len + UART_MCU_MSG_MIN_LEN - 3; i++) {
            calc_crc ^= buffer[i];
        }
    }

    return calc_crc;
}

static void uart_mcu_rx_thread(void *param) {
    UartPort_t *uap = xUartOpen(HCN_UART_MCU_PORT);
    if (!uap) {
        hcn_log_error("open uart %d fail.\n", HCN_UART_MCU_PORT);
        vTaskDelete(NULL);
        return;
    }

    vUartInit(uap, HCN_UART_MCU_BAUDRATE, 0);

    if (uart_mcu_tx_init(uap) != 0) {
        hcn_log_error("Create uart mcu tx thead failed!\n");
        vUartClose(uap);
        vTaskDelete(NULL);
        return;
    }

    /* 加固(2026-11-11): 移出任务栈(栈仅 MINIMAL*2, 260B 数组已占其半); 单 rx 线程独占 */
    static uint8_t uart_rx[UART_MCU_MSG_MAX_LEN];
    int uart_rx_pos = 0;
    int need_min_len = 0;
    int read_len = 0;
    int head_err_cnt = 0;   /* 失步滑动计数: 不逐条打印, 对齐后汇总一条 */

    ///< Send mcu heart beat
    vTaskDelay(pdMS_TO_TICKS(100));
    send_mcu_heartbeat();

    extern void start_handshake_timer(void);
    start_handshake_timer();

    need_min_len = UART_MCU_MSG_MIN_LEN;

    for (;;) {
        read_len = iUartRead(uap, uart_rx + uart_rx_pos, need_min_len,
                             pdMS_TO_TICKS(200));
        uart_rx_pos += read_len;
        if (uart_rx_pos < UART_MCU_MSG_MIN_LEN) {
            need_min_len -= read_len;
            continue;
        }

        if ((uart_rx[0] != UART_MCU_MSG_HEAD_1) ||
            (uart_rx[1] != UART_MCU_MSG_HEAD_2)) {
            memmove(uart_rx, uart_rx + 1, UART_MCU_MSG_MIN_LEN - 1);
            uart_rx_pos -= 1;
            need_min_len = 1;
            /* 失步滑动不逐条打印(升级重启/ACC 上电窗口可刷十几条), 计数,
             * 对齐后汇总一条(见帧头匹配处) */
            head_err_cnt++;
            continue;
        }

        if (head_err_cnt > 0) {
            hcn_log_error("Uart mcu resynced after %d head errors.\n",
                          head_err_cnt);
            head_err_cnt = 0;
        }

        uint16_t data_len = ((uart_rx[6] << 8) + uart_rx[7]);
        if (data_len > UART_MCU_MSG_MAX_LEN - UART_MCU_MSG_MIN_LEN) {
            /* 加固(2026-11-11): 回退版本崩溃.log Data Abort 根因 —— 失步垃圾流中
             * 撞上"24 24 + 超长长度字段"时, iUartRead 按该长度往栈上 260B 数组灌数
             * 据导致栈溢出/野地址崩溃. 非法长度按失步处理: 滑动丢一字节重新找帧头 */
            memmove(uart_rx, uart_rx + 1, uart_rx_pos - 1);
            uart_rx_pos -= 1;
            need_min_len = 1;
            hcn_log_error("Uart mcu frame len %u invalid!\n", data_len);
            continue;
        }
        need_min_len = data_len;
        uint8_t count = 0;

        for (;;) {
            count++;
            if (count > 3) {
                break;
            }

            read_len = iUartRead(uap, uart_rx + uart_rx_pos, need_min_len,
                                 pdMS_TO_TICKS(200));
            uart_rx_pos += read_len;
            if (uart_rx_pos < UART_MCU_MSG_MIN_LEN + data_len) {
                need_min_len -= read_len;
                continue;
            }
            break;
        }

        if (count > 3) {
            uart_rx_pos = 0;
            need_min_len = UART_MCU_MSG_MIN_LEN;
            continue;
        }

        uint8_t crc = uart_rx[uart_rx_pos - 2];
        uint8_t tail = uart_rx[uart_rx_pos - 1];
        uint16_t cmd = ((uart_rx[4] << 8) + uart_rx[5]);

        if ((uart_mcu_calc_crc(uart_rx) == crc) && tail == UART_MCU_MSG_TAIL) {
            if (cmd != UART_MCU_TIMING_START_CMD) {
#ifdef UART_MCU_DATA_DEBUG
                uint16_t data_len_tmp = ((uart_rx[6] << 8) + uart_rx[7]);
                hcn_hex_config_data_print(__FUNCTION__, ":Recv(0x)", uart_rx,
                                     data_len_tmp + UART_MCU_MSG_MIN_LEN);
#endif
            }
            mcu_msg_type_divide(uart_rx);
        } else {
            hcn_log_error("Cmd:0x%04x, Verify crc error!\n", cmd);
            /* 帧内容 hex dump: 定位上电/复位毛刺字节特征
             * (MCU TX 毛刺乱码 vs 本端丢字节的合法帧截断) */
            hcn_hex_config_data_print(__FUNCTION__, ":CrcErr(0x)", uart_rx,
                                  uart_rx_pos);
        }

        uart_rx_pos = 0;
        need_min_len = UART_MCU_MSG_MIN_LEN;
    }
}

int uart_mcu_init(void) {

    ///< 串口命令解析任务初始化
    uart_mcu_parse_task_init();

    if (xTaskCreate(uart_mcu_rx_thread, "uart_rx_thead",
                    configMINIMAL_STACK_SIZE * 2, NULL,
                    UART_MCU_RX_TASK_PRIORITY, NULL) != pdPASS) {
        hcn_log_error("Create uart mcu rx thread failed!\n");
        return -1;
    }

    return 0;
}

#endif