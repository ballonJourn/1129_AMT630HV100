#ifndef __MCU_UPDATE_SIMULATE_H__
#define __MCU_UPDATE_SIMULATE_H__

#ifdef __cplusplus
extern "C" {
#endif

#include <stdint.h>
#include <stdio.h>
#include "dev_config.h"
#include "mw_uart_common.h"

#if MCU_UPDATE_SIMULATE_ENABLE

int mcu_simulate_init(void);
int send_mcu_simulate_msg(mw_mcu_msg_t *msg);

#endif

#ifdef __cplusplus
}
#endif //__cplusplus

#endif // __MCU_UPDATE_SIMULATE_H__