#include <rtthread.h>
#include "mw_uart_tx.h"
#include "common/log/app_log.h"
#include "common/utils/usr_utils.h"

#ifdef MW_UART_COMM_ENABLE

static rt_mq_t queue_uart_mcu = NULL;

void uart_mcu_free_msg(mw_mcu_msg_t *msg) {
    mcu_msg_pool_free(msg);
}

int send_mcu_msg(mw_mcu_msg_t *msg) {
    if (queue_uart_mcu == NULL ||
        rt_mq_send_wait(queue_uart_mcu, &msg, sizeof(msg),
                        rt_tick_from_millisecond(100)) != RT_EOK) {
        uart_mcu_free_msg(msg);
        rt_log_error("Send mcu msg error!\n");
        return -1;
    }

    return 0;
}

mw_mcu_msg_t *uart_alloc_msg(void) {
    mw_mcu_msg_t *msg = mcu_msg_pool_alloc();
    if (!msg) {
        rt_log_error("Alloc mcu msg from pool error.\n");
        return NULL;
    }

    msg->buffer[0] = UART_MCU_MSG_HEAD_1;
    msg->buffer[1] = UART_MCU_MSG_HEAD_2;

    return msg;
}

static void uart_mcu_tx_thread(void *param) {
    rt_device_t dev = (rt_device_t)param;
    mw_mcu_msg_t *msg;
    int rtn;

    if (!dev) {
        rt_log_error("Uart %s is not open\n", MW_UART_MCU_PORT_NAME);
        rt_mq_delete(queue_uart_mcu);
        queue_uart_mcu = NULL;
        return;
    }

    for (;;) {
        if (rt_mq_recv(queue_uart_mcu, &msg, sizeof(msg),
                       RT_WAITING_FOREVER) != RT_EOK) {
            rt_log_error("rt_mq_recv send msg task error.\n");
            continue;
        }

        uint16_t data_len = ((msg->buffer[6] << 8) + msg->buffer[7]);

#ifdef UART_MCU_DATA_DEBUG
        uint16_t cmd = ((msg->buffer[4] << 8) + msg->buffer[5]);
        if ((cmd != UART_MCU_CMD_SET_ODO_DATA)
            && (cmd != UART_MCU_CMD_SET_TRIP_A_DATA)
            && (cmd != UART_MCU_CMD_SET_TRIP_B_DATA)) {
            hex_config_data_print("Soc", ":send(0x)", msg->buffer,
                                data_len + UART_MCU_MSG_MIN_LEN);
        }
#endif

        rtn = (int)rt_device_write(dev, 0, msg->buffer,
                                   data_len + UART_MCU_MSG_MIN_LEN);
        uart_mcu_free_msg(msg);  // must release, otherwise memory leak.
        if (rtn != data_len + UART_MCU_MSG_MIN_LEN) {
            rt_log_error("Soc send mcu msg error.\n");
            continue;
        }
    }
}

int uart_mcu_tx_init(rt_device_t dev) {
    if (!dev) {
        rt_log_error("Uart is not open!\n");
        return -1;
    }

    queue_uart_mcu = rt_mq_create("mcu_tx", sizeof(mw_mcu_msg_t *),
                                  UART_MCU_QUEUE_LEN, RT_IPC_FLAG_PRIO);
    if (queue_uart_mcu == NULL) {
        rt_log_error("Create queue_uart_mcu failed!\n");
        return -1;
    }

    rt_thread_t tid = rt_thread_create("mcu_tx", uart_mcu_tx_thread, dev,
                                       UART_MCU_TX_TASK_STACK,
                                       UART_MCU_TX_TASK_PRIORITY, 10);
    if (tid == RT_NULL) {
        rt_mq_delete(queue_uart_mcu);
        queue_uart_mcu = NULL;
        return -1;
    }
    rt_thread_startup(tid);

    return 0;
}

#endif
