#ifndef __MW_UART_TX_H__
#define __MW_UART_TX_H__

#ifdef __cplusplus
extern "C" {
#endif

#include <stdint.h>
#include <stdbool.h>
#include <rtthread.h>
#include "mw_uart_common.h"

#ifdef MW_UART_COMM_ENABLE

int uart_mcu_tx_init(rt_device_t dev);
mw_mcu_msg_t *uart_alloc_msg(void);
void uart_mcu_free_msg(mw_mcu_msg_t *msg);
int send_mcu_msg(mw_mcu_msg_t *msg);

#endif

#ifdef __cplusplus
}
#endif //__cplusplus

#endif // __MW_UART_TX_H__
